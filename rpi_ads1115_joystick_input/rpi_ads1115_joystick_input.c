// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_joystick_input.c
 *
 * Raspberry Pi + ADS1115 + Joystick Linux input driver example
 *
 * Version 2:
 *
 *   I2C client driver + Linux input subsystem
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
 *       SW        -> Raspberry Pi GPIO24 / Pin 18
 *
 * User interface:
 *
 *   /dev/input/eventX
 *
 * Test:
 *
 *   sudo apt install evtest
 *   sudo evtest
 *
 * Expected events:
 *
 *   EV_ABS ABS_X
 *   EV_ABS ABS_Y
 *   EV_KEY BTN_THUMB
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/slab.h>
#include <linux/bitops.h>
#include <linux/swab.h>
#include <linux/compiler.h>

/*
 * ADS1115 register addresses.
 */
#define ADS1115_REG_CONVERSION		0x00
#define ADS1115_REG_CONFIG		0x01

/*
 * ADS1115 config register bits.
 *
 * ADS1115 config register is 16-bit.
 *
 * bit 15:
 *   OS = 1 means start a single conversion.
 *
 * bit 14:12:
 *   MUX selects input channel.
 *
 * bit 11:9:
 *   PGA selects full-scale voltage range.
 *
 * bit 8:
 *   MODE = 1 means single-shot conversion mode.
 *
 * bit 7:5:
 *   DR selects data rate.
 *
 * bit 1:0:
 *   COMP_QUE = 11 disables comparator.
 */
#define ADS1115_CFG_OS_SINGLE		BIT(15)

#define ADS1115_CFG_MUX_AIN0		(0x4 << 12)
#define ADS1115_CFG_MUX_AIN1		(0x5 << 12)
#define ADS1115_CFG_MUX_AIN2		(0x6 << 12)
#define ADS1115_CFG_MUX_AIN3		(0x7 << 12)

#define ADS1115_CFG_PGA_4_096V		(0x1 << 9)
#define ADS1115_CFG_MODE_SINGLE		BIT(8)
#define ADS1115_CFG_DR_128SPS		(0x4 << 5)
#define ADS1115_CFG_COMP_DISABLE	0x0003

/*
 * At 128 samples per second:
 *
 *   one conversion ~= 7.8 ms
 *
 * So 10 ms is a safe wait time for each conversion.
 */
#define ADS1115_CONVERSION_DELAY_MS	10

/*
 * Input axis range.
 *
 * ADS1115 is a signed 16-bit ADC.
 *
 * In single-ended mode, useful range is normally:
 *
 *   0 ~ 32767
 *
 * Because joystick and ADS1115 are powered by 3.3V, and we choose
 * +/-4.096V full-scale range, the real maximum is usually around:
 *
 *   3.3 / 4.096 * 32768 ~= 26400
 *
 * But reporting 0 ~ 32767 to input subsystem is still fine.
 */
#define RPI_JOY_ABS_MIN			0
#define RPI_JOY_ABS_MAX			32767

/*
 * These values are input-subsystem hints.
 *
 * fuzz:
 *   Small noise tolerance.
 *
 * flat:
 *   Dead-zone hint around center.
 *
 * They do not modify raw values in this driver.
 * They tell user space that small movement around center may be ignored.
 */
#define RPI_JOY_ABS_FUZZ		32
#define RPI_JOY_ABS_FLAT		512

/*
 * Default polling interval.
 *
 * Every 50 ms:
 *
 *   read ADS1115 A0
 *   read ADS1115 A1
 *   read joystick SW GPIO
 *   report input event
 */
#define RPI_JOY_DEFAULT_POLL_MS		50
#define RPI_JOY_MIN_POLL_MS		20
#define RPI_JOY_MAX_POLL_MS		1000

/*
 * Private data for ADS1115 joystick input driver.
 */
struct rpi_ads1115_joy_input {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * Linux input device.
	 *
	 * After input_register_device(), Linux creates:
	 *
	 *   /dev/input/eventX
	 */
	struct input_dev *input;

	/*
	 * Joystick push switch GPIO.
	 *
	 * Logical value:
	 *
	 *   1 = pressed
	 *   0 = released
	 *
	 * DTS controls active-high / active-low polarity.
	 */
	struct gpio_desc *sw_gpiod;

	/*
	 * Protect ADS1115 config register and conversion register.
	 *
	 * ADS1115 has only one config register and one conversion register.
	 * We must not let two reads overlap.
	 */
	struct mutex lock;

	/*
	 * Polling work.
	 *
	 * This work periodically reads X/Y/SW and reports input events.
	 */
	struct delayed_work poll_work;
	unsigned long poll_delay;

	/*
	 * Used when driver is being removed.
	 *
	 * The work function checks this flag before scheduling itself again.
	 */
	bool stopping;
};

/*
 * Clamp raw ADC value to input subsystem range.
 */
static int rpi_joy_clamp_abs(int value)
{
	if (value < RPI_JOY_ABS_MIN)
		return RPI_JOY_ABS_MIN;

	if (value > RPI_JOY_ABS_MAX)
		return RPI_JOY_ABS_MAX;

	return value;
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
 * This function performs one single-shot conversion:
 *
 *   1. write config register
 *   2. wait for conversion
 *   3. read conversion register
 *
 * ADS1115 register data is big-endian.
 * SMBus word access on Linux swaps byte order, so we use swab16().
 */
static int rpi_ads1115_read_channel(struct rpi_ads1115_joy_input *joy,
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
	 * Convert from big-endian register data to signed 16-bit value.
	 *
	 * In single-ended mode, negative values are not expected unless
	 * something is wrong or input is out of range.
	 */
	*value = (s16)swab16((u16)raw);
	ret = 0;

out_unlock:
	mutex_unlock(&joy->lock);
	return ret;
}

/*
 * Polling work function.
 *
 * This function runs in process context, so it may sleep.
 *
 * It does three things:
 *
 *   1. read joystick X from ADS1115 A0
 *   2. read joystick Y from ADS1115 A1
 *   3. read joystick SW from GPIO24
 *
 * Then it reports all data to Linux input subsystem.
 */
static void rpi_ads1115_joy_poll_work(struct work_struct *work)
{
	struct delayed_work *dwork;
	struct rpi_ads1115_joy_input *joy;
	int x;
	int y;
	int sw;
	int ret;

	dwork = to_delayed_work(work);
	joy = container_of(dwork, struct rpi_ads1115_joy_input, poll_work);

	if (READ_ONCE(joy->stopping))
		return;

	ret = rpi_ads1115_read_channel(joy, 0, &x);
	if (ret) {
		dev_warn_ratelimited(joy->dev,
				     "failed to read joystick X: %d\n", ret);
		goto reschedule;
	}

	ret = rpi_ads1115_read_channel(joy, 1, &y);
	if (ret) {
		dev_warn_ratelimited(joy->dev,
				     "failed to read joystick Y: %d\n", ret);
		goto reschedule;
	}

	sw = gpiod_get_value_cansleep(joy->sw_gpiod);
	if (sw < 0) {
		dev_warn_ratelimited(joy->dev,
				     "failed to read joystick SW: %d\n", sw);
		goto reschedule;
	}

	x = rpi_joy_clamp_abs(x);
	y = rpi_joy_clamp_abs(y);
	sw = !!sw;

	/*
	 * Report X/Y as absolute axes.
	 *
	 * User space sees:
	 *
	 *   EV_ABS ABS_X value
	 *   EV_ABS ABS_Y value
	 */
	input_report_abs(joy->input, ABS_X, x);
	input_report_abs(joy->input, ABS_Y, y);

	/*
	 * Report joystick push switch as a key.
	 *
	 * User space sees:
	 *
	 *   EV_KEY BTN_THUMB 1
	 *   EV_KEY BTN_THUMB 0
	 */
	input_report_key(joy->input, BTN_THUMB, sw);

	/*
	 * Tell input subsystem this report is complete.
	 */
	input_sync(joy->input);

reschedule:
	if (!READ_ONCE(joy->stopping))
		schedule_delayed_work(&joy->poll_work, joy->poll_delay);
}

/*
 * Cleanup action for polling work.
 *
 * This is called automatically when the device is removed.
 */
static void rpi_ads1115_joy_cancel_work(void *data)
{
	struct rpi_ads1115_joy_input *joy = data;

	WRITE_ONCE(joy->stopping, true);
	cancel_delayed_work_sync(&joy->poll_work);
}

/*
 * probe()
 *
 * Called when Device Tree creates an I2C device whose compatible string
 * matches this driver.
 */
static int rpi_ads1115_joy_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct rpi_ads1115_joy_input *joy;
	u32 poll_ms = RPI_JOY_DEFAULT_POLL_MS;
	int ret;

	dev_info(dev, "Raspberry Pi ADS1115 joystick input driver probe start\n");

	/*
	 * We use:
	 *
	 *   i2c_smbus_write_word_data()
	 *   i2c_smbus_read_word_data()
	 *
	 * So the adapter must support SMBus word data operations.
	 */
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
	 * Read optional polling interval from Device Tree.
	 *
	 * DTS:
	 *
	 *   poll-interval-ms = <50>;
	 */
	of_property_read_u32(dev->of_node, "poll-interval-ms", &poll_ms);

	if (poll_ms < RPI_JOY_MIN_POLL_MS)
		poll_ms = RPI_JOY_MIN_POLL_MS;

	if (poll_ms > RPI_JOY_MAX_POLL_MS)
		poll_ms = RPI_JOY_MAX_POLL_MS;

	joy->poll_delay = msecs_to_jiffies(poll_ms);

	dev_info(dev, "poll interval = %u ms\n", poll_ms);

	/*
	 * Get joystick SW GPIO from Device Tree.
	 *
	 * Driver asks for:
	 *
	 *   "sw"
	 *
	 * DTS property must be:
	 *
	 *   sw-gpios
	 */
	joy->sw_gpiod = devm_gpiod_get(dev, "sw", GPIOD_IN);
	if (IS_ERR(joy->sw_gpiod)) {
		ret = PTR_ERR(joy->sw_gpiod);
		dev_err(dev, "failed to get sw-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Allocate input device.
	 */
	joy->input = devm_input_allocate_device(dev);
	if (!joy->input) {
		dev_err(dev, "failed to allocate input device\n");
		return -ENOMEM;
	}

	/*
	 * Input device identity.
	 *
	 * These values are simple educational values.
	 * Real products should use meaningful vendor/product IDs.
	 */
	joy->input->name = "Raspberry Pi ADS1115 Joystick";
	joy->input->phys = "rpi-ads1115-joystick/input0";
	joy->input->id.bustype = BUS_I2C;
	joy->input->id.vendor  = 0x0001;
	joy->input->id.product = 0x0002;
	joy->input->id.version = 0x0200;

	/*
	 * Tell input subsystem this device supports two absolute axes:
	 *
	 *   ABS_X
	 *   ABS_Y
	 *
	 * Range:
	 *
	 *   0 ~ 32767
	 */
	input_set_abs_params(joy->input,
			     ABS_X,
			     RPI_JOY_ABS_MIN,
			     RPI_JOY_ABS_MAX,
			     RPI_JOY_ABS_FUZZ,
			     RPI_JOY_ABS_FLAT);

	input_set_abs_params(joy->input,
			     ABS_Y,
			     RPI_JOY_ABS_MIN,
			     RPI_JOY_ABS_MAX,
			     RPI_JOY_ABS_FUZZ,
			     RPI_JOY_ABS_FLAT);

	/*
	 * Tell input subsystem this device supports one button:
	 *
	 *   BTN_THUMB
	 *
	 * Joystick SW will report this key.
	 */
	input_set_capability(joy->input, EV_KEY, BTN_THUMB);

	/*
	 * Register input device.
	 *
	 * After this succeeds, Linux creates:
	 *
	 *   /dev/input/eventX
	 */
	ret = input_register_device(joy->input);
	if (ret) {
		dev_err(dev, "failed to register input device: %d\n", ret);
		return ret;
	}

	/*
	 * Initialize polling work.
	 */
	INIT_DELAYED_WORK(&joy->poll_work, rpi_ads1115_joy_poll_work);

	/*
	 * Register cleanup action.
	 *
	 * devm resources are released in reverse order.
	 *
	 * Because this action is registered after input device allocation,
	 * the polling work will be cancelled before the input device is freed.
	 */
	ret = devm_add_action_or_reset(dev, rpi_ads1115_joy_cancel_work, joy);
	if (ret) {
		dev_err(dev, "failed to register work cleanup action: %d\n", ret);
		return ret;
	}

	/*
	 * Start polling immediately.
	 */
	schedule_delayed_work(&joy->poll_work, 0);

	dev_info(dev, "input device ready: ABS_X, ABS_Y, BTN_THUMB\n");
	dev_info(dev, "Raspberry Pi ADS1115 joystick input driver probe done\n");

	return 0;
}

static void rpi_ads1115_joy_remove(struct i2c_client *client)
{
	dev_info(&client->dev,
		 "Raspberry Pi ADS1115 joystick input driver removed\n");
}

/*
 * Device Tree match table.
 *
 * Must match overlay:
 *
 *   compatible = "zale,rpi-ads1115-joystick-input";
 */
static const struct of_device_id rpi_ads1115_joy_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-joystick-input",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_ads1115_joy_of_match);

/*
 * I2C device ID table.
 */
static const struct i2c_device_id rpi_ads1115_joy_id[] = {
	{
		.name = "rpi_ads1115_joystick_input",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(i2c, rpi_ads1115_joy_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_ads1115_joy_driver = {
	.driver = {
		.name = "rpi_ads1115_joystick_input",
		.of_match_table = rpi_ads1115_joy_of_match,
	},
	.probe = rpi_ads1115_joy_probe,
	.remove = rpi_ads1115_joy_remove,
	.id_table = rpi_ads1115_joy_id,
};

module_i2c_driver(rpi_ads1115_joy_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi ADS1115 joystick input subsystem driver");
