// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_joy_rgb_cycle.c
 *
 * Raspberry Pi + ADS1115 + Joystick + RGB LED driver
 *
 * Function:
 *
 *   Initial color:
 *       Red
 *
 *   Each valid joystick movement:
 *       Red -> Green -> Blue -> Red -> ...
 *
 * Valid movement means:
 *
 *   1. Joystick starts from center
 *   2. Joystick is pushed away from center beyond deadzone
 *   3. Driver changes RGB color once
 *   4. Joystick must return to center before next color change
 *
 * Hardware connection:
 *
 *   ADS1115:
 *
 *       VDD   -> Raspberry Pi 3.3V
 *       GND   -> Raspberry Pi GND
 *       SDA   -> Raspberry Pi GPIO2 / Pin 3
 *       SCL   -> Raspberry Pi GPIO3 / Pin 5
 *       ADDR  -> GND
 *       ALERT -> not connected
 *
 *   Joystick:
 *
 *       VCC / +5V -> Raspberry Pi 3.3V
 *       GND       -> Raspberry Pi GND
 *       VRx       -> ADS1115 A0
 *       VRy       -> ADS1115 A1
 *
 *   RGB LED:
 *
 *       R  -> GPIO17 / physical pin 11
 *       G  -> GPIO27 / physical pin 13
 *       B  -> GPIO22 / physical pin 15
 *       -  -> GND
 *
 * Driver architecture:
 *
 *   I2C client driver
 *        ↓
 *   ADS1115 read A0 / A1
 *        ↓
 *   delayed_work polling
 *        ↓
 *   joystick center / deadzone state machine
 *        ↓
 *   RGB LED GPIO output
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/slab.h>
#include <linux/bitops.h>
#include <linux/swab.h>

/*
 * ADS1115 register addresses.
 */
#define ADS1115_REG_CONVERSION          0x00
#define ADS1115_REG_CONFIG              0x01

/*
 * ADS1115 config register bits.
 *
 * bit 15:
 *   OS = 1 starts a single conversion.
 *
 * bit 14:12:
 *   MUX selects input channel.
 *
 * bit 11:9:
 *   PGA selects full-scale voltage range.
 *
 * bit 8:
 *   MODE = 1 means single-shot mode.
 *
 * bit 7:5:
 *   DR selects data rate.
 *
 * bit 1:0:
 *   COMP_QUE = 11 disables comparator.
 */
#define ADS1115_CFG_OS_SINGLE           BIT(15)

#define ADS1115_CFG_MUX_AIN0            (0x4 << 12)
#define ADS1115_CFG_MUX_AIN1            (0x5 << 12)
#define ADS1115_CFG_MUX_AIN2            (0x6 << 12)
#define ADS1115_CFG_MUX_AIN3            (0x7 << 12)

#define ADS1115_CFG_PGA_4_096V          (0x1 << 9)
#define ADS1115_CFG_MODE_SINGLE         BIT(8)
#define ADS1115_CFG_DR_128SPS           (0x4 << 5)
#define ADS1115_CFG_COMP_DISABLE        0x0003

/*
 * At 128 samples per second:
 *
 *   one conversion ~= 7.8 ms
 *
 * So 10 ms is a safe wait time.
 */
#define ADS1115_CONVERSION_DELAY_MS     10

#define RPI_JOY_DEFAULT_POLL_MS         50
#define RPI_JOY_MIN_POLL_MS             20
#define RPI_JOY_MAX_POLL_MS             1000

#define RPI_JOY_DEFAULT_DEADZONE        2500
#define RPI_JOY_MIN_DEADZONE            100
#define RPI_JOY_MAX_DEADZONE            20000

#define RPI_JOY_DEFAULT_CAL_SAMPLES     8
#define RPI_JOY_MIN_CAL_SAMPLES         1
#define RPI_JOY_MAX_CAL_SAMPLES         32

/*
 * RGB color index.
 */
enum rpi_joy_rgb_color {
	RPI_JOY_RGB_RED = 0,
	RPI_JOY_RGB_GREEN,
	RPI_JOY_RGB_BLUE,
	RPI_JOY_RGB_MAX,
};

/*
 * Private driver data.
 */
struct rpi_joy_rgb {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * RGB LED GPIO outputs.
	 */
	struct gpio_desc *red_gpiod;
	struct gpio_desc *green_gpiod;
	struct gpio_desc *blue_gpiod;

	/*
	 * Protect ADS1115 config + conversion read.
	 *
	 * ADS1115 has one config register and one conversion register.
	 * X and Y reads must not overlap.
	 */
	struct mutex lock;

	/*
	 * Polling work.
	 */
	struct delayed_work poll_work;
	unsigned long poll_delay;
	bool stopping;

	/*
	 * Joystick calibration and movement detection.
	 */
	int x_center;
	int y_center;
	int deadzone;
	int release_deadzone;

	/*
	 * Joystick state machine.
	 *
	 * false:
	 *   joystick is considered centered.
	 *   next movement can trigger color change.
	 *
	 * true:
	 *   joystick has already triggered color change.
	 *   wait until joystick returns to center.
	 */
	bool joystick_active;

	/*
	 * Current RGB color.
	 */
	int color_index;
};

static const char *rpi_joy_rgb_color_name(int color)
{
	switch (color) {
	case RPI_JOY_RGB_RED:
		return "red";
	case RPI_JOY_RGB_GREEN:
		return "green";
	case RPI_JOY_RGB_BLUE:
		return "blue";
	default:
		return "unknown";
	}
}

/*
 * Set RGB LED color.
 *
 * The values passed to gpiod_set_value_cansleep() are logical values.
 *
 * If DTS uses GPIO_ACTIVE_HIGH:
 *
 *   logical 1 -> physical high
 *
 * If DTS uses GPIO_ACTIVE_LOW:
 *
 *   logical 1 -> physical low
 *
 * Therefore DTS controls LED polarity.
 */
static void rpi_joy_rgb_set_color(struct rpi_joy_rgb *joy, int color)
{
	int red = 0;
	int green = 0;
	int blue = 0;

	switch (color) {
	case RPI_JOY_RGB_RED:
		red = 1;
		break;

	case RPI_JOY_RGB_GREEN:
		green = 1;
		break;

	case RPI_JOY_RGB_BLUE:
		blue = 1;
		break;

	default:
		dev_warn(joy->dev, "invalid color %d, force red\n", color);
		color = RPI_JOY_RGB_RED;
		red = 1;
		break;
	}

	gpiod_set_value_cansleep(joy->red_gpiod, red);
	gpiod_set_value_cansleep(joy->green_gpiod, green);
	gpiod_set_value_cansleep(joy->blue_gpiod, blue);

	dev_info(joy->dev, "RGB color = %s\n",
		 rpi_joy_rgb_color_name(color));
}

/*
 * Switch to next color:
 *
 *   Red -> Green -> Blue -> Red
 */
static void rpi_joy_rgb_next_color(struct rpi_joy_rgb *joy)
{
	joy->color_index++;

	if (joy->color_index >= RPI_JOY_RGB_MAX)
		joy->color_index = RPI_JOY_RGB_RED;

	rpi_joy_rgb_set_color(joy, joy->color_index);
}

/*
 * Build ADS1115 config register for one single-ended channel.
 *
 * channel:
 *
 *   0 -> AIN0
 *   1 -> AIN1
 *   2 -> AIN2
 *   3 -> AIN3
 */
static int rpi_ads1115_build_config(int channel, u16 *config)
{
	u16 mux;

	switch (channel) {
	case 0:
		mux = ADS1115_CFG_MUX_AIN0;
		break;
	case 1:
		mux = ADS1115_CFG_MUX_AIN1;
		break;
	case 2:
		mux = ADS1115_CFG_MUX_AIN2;
		break;
	case 3:
		mux = ADS1115_CFG_MUX_AIN3;
		break;
	default:
		return -EINVAL;
	}

	*config = ADS1115_CFG_OS_SINGLE |
		  mux |
		  ADS1115_CFG_PGA_4_096V |
		  ADS1115_CFG_MODE_SINGLE |
		  ADS1115_CFG_DR_128SPS |
		  ADS1115_CFG_COMP_DISABLE;

	return 0;
}

/*
 * Read one ADS1115 single-ended channel.
 *
 * ADS1115 register data is big-endian.
 * SMBus word access on Linux needs byte swap here.
 */
static int rpi_ads1115_read_channel(struct rpi_joy_rgb *joy,
				    int channel,
				    int *value)
{
	struct i2c_client *client = joy->client;
	u16 config;
	int ret;
	int raw;

	ret = rpi_ads1115_build_config(channel, &config);
	if (ret)
		return ret;

	mutex_lock(&joy->lock);

	/*
	 * Write ADS1115 config register.
	 *
	 * i2c_smbus_write_word_data() sends word data in SMBus order,
	 * but ADS1115 expects big-endian register data.
	 * Therefore swab16() is used.
	 */
	ret = i2c_smbus_write_word_data(client,
					ADS1115_REG_CONFIG,
					swab16(config));
	if (ret < 0) {
		dev_err(joy->dev,
			"failed to write ADS1115 config channel %d: %d\n",
			channel, ret);
		goto out_unlock;
	}

	msleep(ADS1115_CONVERSION_DELAY_MS);

	raw = i2c_smbus_read_word_data(client, ADS1115_REG_CONVERSION);
	if (raw < 0) {
		dev_err(joy->dev,
			"failed to read ADS1115 conversion channel %d: %d\n",
			channel, raw);
		ret = raw;
		goto out_unlock;
	}

	/*
	 * ADS1115 output is signed 16-bit.
	 * In single-ended mode, useful value should normally be >= 0.
	 */
	*value = (s16)swab16((u16)raw);
	ret = 0;

out_unlock:
	mutex_unlock(&joy->lock);
	return ret;
}

/*
 * Read X/Y once.
 *
 * X = ADS1115 A0
 * Y = ADS1115 A1
 */
static int rpi_joy_rgb_read_xy(struct rpi_joy_rgb *joy, int *x, int *y)
{
	int ret;

	ret = rpi_ads1115_read_channel(joy, 0, x);
	if (ret)
		return ret;

	ret = rpi_ads1115_read_channel(joy, 1, y);
	if (ret)
		return ret;

	return 0;
}

/*
 * Calibrate joystick center.
 *
 * During driver probe, keep joystick untouched.
 *
 * This function reads several X/Y samples and uses the average value
 * as center.
 */
static int rpi_joy_rgb_calibrate_center(struct rpi_joy_rgb *joy,
					int samples)
{
	int i;
	int ret;
	int x;
	int y;
	long x_sum = 0;
	long y_sum = 0;

	dev_info(joy->dev,
		 "calibrating joystick center, keep joystick released\n");

	for (i = 0; i < samples; i++) {
		ret = rpi_joy_rgb_read_xy(joy, &x, &y);
		if (ret)
			return ret;

		x_sum += x;
		y_sum += y;

		msleep(5);
	}

	joy->x_center = x_sum / samples;
	joy->y_center = y_sum / samples;

	dev_info(joy->dev, "joystick center: x=%d y=%d\n",
		 joy->x_center, joy->y_center);

	return 0;
}

/*
 * Return absolute value for int.
 */
static int rpi_abs_int(int value)
{
	return value < 0 ? -value : value;
}

/*
 * Polling work function.
 *
 * Every poll interval:
 *
 *   1. Read X/Y from ADS1115.
 *   2. Compare with center.
 *   3. If joystick changes from CENTER to MOVED, switch RGB color.
 *   4. If joystick returns to CENTER, re-arm next movement.
 */
static void rpi_joy_rgb_poll_work(struct work_struct *work)
{
	struct delayed_work *dwork;
	struct rpi_joy_rgb *joy;
	int x;
	int y;
	int dx;
	int dy;
	bool moved;
	bool returned_center;
	int ret;

	dwork = to_delayed_work(work);
	joy = container_of(dwork, struct rpi_joy_rgb, poll_work);

	if (READ_ONCE(joy->stopping))
		return;

	ret = rpi_joy_rgb_read_xy(joy, &x, &y);
	if (ret) {
		dev_warn_ratelimited(joy->dev,
				     "failed to read joystick XY: %d\n", ret);
		goto reschedule;
	}

	dx = rpi_abs_int(x - joy->x_center);
	dy = rpi_abs_int(y - joy->y_center);

	/*
	 * Two thresholds are used:
	 *
	 *   deadzone:
	 *     Used to detect CENTER -> MOVED.
	 *
	 *   release_deadzone:
	 *     Used to detect MOVED -> CENTER.
	 *
	 * release_deadzone is smaller than deadzone.
	 * This prevents jitter around the threshold from causing repeated
	 * state changes.
	 */
	moved = (dx >= joy->deadzone) || (dy >= joy->deadzone);

	returned_center = (dx <= joy->release_deadzone) &&
			  (dy <= joy->release_deadzone);

	if (!joy->joystick_active) {
		if (moved) {
			joy->joystick_active = true;

			dev_info(joy->dev,
				 "joystick moved: x=%d y=%d dx=%d dy=%d\n",
				 x, y, dx, dy);

			rpi_joy_rgb_next_color(joy);
		}
	} else {
		if (returned_center) {
			joy->joystick_active = false;

			dev_info(joy->dev,
				 "joystick returned center: x=%d y=%d dx=%d dy=%d\n",
				 x, y, dx, dy);
		}
	}

reschedule:
	if (!READ_ONCE(joy->stopping))
		schedule_delayed_work(&joy->poll_work, joy->poll_delay);
}

/*
 * Cleanup action for polling work.
 */
static void rpi_joy_rgb_cancel_work(void *data)
{
	struct rpi_joy_rgb *joy = data;

	WRITE_ONCE(joy->stopping, true);
	cancel_delayed_work_sync(&joy->poll_work);
}

/*
 * probe()
 *
 * Called when Device Tree creates an I2C device whose compatible string
 * matches this driver.
 */
static int rpi_joy_rgb_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct rpi_joy_rgb *joy;
	u32 poll_ms = RPI_JOY_DEFAULT_POLL_MS;
	u32 deadzone = RPI_JOY_DEFAULT_DEADZONE;
	u32 cal_samples = RPI_JOY_DEFAULT_CAL_SAMPLES;
	int ret;

	dev_info(dev, "Raspberry Pi ADS1115 joystick RGB cycle driver probe start\n");

	if (!i2c_check_functionality(client->adapter,
				     I2C_FUNC_SMBUS_WORD_DATA)) {
		dev_err(dev, "I2C adapter does not support SMBus word data\n");
		return -EOPNOTSUPP;
	}

	joy = devm_kzalloc(dev, sizeof(*joy), GFP_KERNEL);
	if (!joy)
		return -ENOMEM;

	joy->dev = dev;
	joy->client = client;
	mutex_init(&joy->lock);

	i2c_set_clientdata(client, joy);

	/*
	 * Read optional properties from Device Tree.
	 */
	of_property_read_u32(dev->of_node, "poll-interval-ms", &poll_ms);
	of_property_read_u32(dev->of_node, "deadzone", &deadzone);
	of_property_read_u32(dev->of_node, "calibration-samples", &cal_samples);

	if (poll_ms < RPI_JOY_MIN_POLL_MS)
		poll_ms = RPI_JOY_MIN_POLL_MS;
	if (poll_ms > RPI_JOY_MAX_POLL_MS)
		poll_ms = RPI_JOY_MAX_POLL_MS;

	if (deadzone < RPI_JOY_MIN_DEADZONE)
		deadzone = RPI_JOY_MIN_DEADZONE;
	if (deadzone > RPI_JOY_MAX_DEADZONE)
		deadzone = RPI_JOY_MAX_DEADZONE;

	if (cal_samples < RPI_JOY_MIN_CAL_SAMPLES)
		cal_samples = RPI_JOY_MIN_CAL_SAMPLES;
	if (cal_samples > RPI_JOY_MAX_CAL_SAMPLES)
		cal_samples = RPI_JOY_MAX_CAL_SAMPLES;

	joy->poll_delay = msecs_to_jiffies(poll_ms);
	joy->deadzone = deadzone;
	joy->release_deadzone = deadzone / 2;

	dev_info(dev, "poll interval = %u ms\n", poll_ms);
	dev_info(dev, "deadzone = %d, release_deadzone = %d\n",
		 joy->deadzone, joy->release_deadzone);
	dev_info(dev, "calibration samples = %u\n", cal_samples);

	/*
	 * Get RGB LED GPIOs from Device Tree.
	 *
	 * Driver asks for:
	 *
	 *   "red"   -> red-gpios
	 *   "green" -> green-gpios
	 *   "blue"  -> blue-gpios
	 */
	joy->red_gpiod = devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
	if (IS_ERR(joy->red_gpiod)) {
		ret = PTR_ERR(joy->red_gpiod);
		dev_err(dev, "failed to get red-gpios: %d\n", ret);
		return ret;
	}

	joy->green_gpiod = devm_gpiod_get(dev, "green", GPIOD_OUT_LOW);
	if (IS_ERR(joy->green_gpiod)) {
		ret = PTR_ERR(joy->green_gpiod);
		dev_err(dev, "failed to get green-gpios: %d\n", ret);
		return ret;
	}

	joy->blue_gpiod = devm_gpiod_get(dev, "blue", GPIOD_OUT_LOW);
	if (IS_ERR(joy->blue_gpiod)) {
		ret = PTR_ERR(joy->blue_gpiod);
		dev_err(dev, "failed to get blue-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Calibrate joystick center.
	 *
	 * Important:
	 * Do not touch joystick while insmod is running.
	 */
	ret = rpi_joy_rgb_calibrate_center(joy, cal_samples);
	if (ret) {
		dev_err(dev, "failed to calibrate joystick center: %d\n", ret);
		return ret;
	}

	/*
	 * Initial LED color is Red.
	 */
	joy->color_index = RPI_JOY_RGB_RED;
	joy->joystick_active = false;
	rpi_joy_rgb_set_color(joy, joy->color_index);

	/*
	 * Initialize and start polling work.
	 */
	INIT_DELAYED_WORK(&joy->poll_work, rpi_joy_rgb_poll_work);

	ret = devm_add_action_or_reset(dev, rpi_joy_rgb_cancel_work, joy);
	if (ret) {
		dev_err(dev, "failed to register work cleanup action: %d\n", ret);
		return ret;
	}

	schedule_delayed_work(&joy->poll_work, joy->poll_delay);

	dev_info(dev, "Raspberry Pi ADS1115 joystick RGB cycle driver probe done\n");

	return 0;
}

static void rpi_joy_rgb_remove(struct i2c_client *client)
{
	struct rpi_joy_rgb *joy = i2c_get_clientdata(client);

	if (joy) {
		/*
		 * Turn off RGB LED when driver is removed.
		 */
		gpiod_set_value_cansleep(joy->red_gpiod, 0);
		gpiod_set_value_cansleep(joy->green_gpiod, 0);
		gpiod_set_value_cansleep(joy->blue_gpiod, 0);
	}

	dev_info(&client->dev,
		 "Raspberry Pi ADS1115 joystick RGB cycle driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_joy_rgb_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-joy-rgb-cycle",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_joy_rgb_of_match);

/*
 * I2C device ID table.
 */
static const struct i2c_device_id rpi_joy_rgb_id[] = {
	{
		.name = "rpi_ads1115_joy_rgb_cycle",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(i2c, rpi_joy_rgb_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_joy_rgb_driver = {
	.driver = {
		.name = "rpi_ads1115_joy_rgb_cycle",
		.of_match_table = rpi_joy_rgb_of_match,
	},
	.probe = rpi_joy_rgb_probe,
	.remove = rpi_joy_rgb_remove,
	.id_table = rpi_joy_rgb_id,
};

module_i2c_driver(rpi_joy_rgb_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi ADS1115 joystick controls RGB LED color cycle");
