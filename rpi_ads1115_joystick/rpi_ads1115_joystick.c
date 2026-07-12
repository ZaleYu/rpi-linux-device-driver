// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_joystick.c
 *
 * Raspberry Pi + ADS1115 + Joystick Linux driver example
 *
 * Version 1:
 *
 *   I2C client driver + sysfs attributes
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
 *   /sys/bus/i2c/devices/1-0048/x_raw
 *   /sys/bus/i2c/devices/1-0048/y_raw
 *   /sys/bus/i2c/devices/1-0048/sw
 *
 * Example:
 *
 *   cat /sys/bus/i2c/devices/1-0048/x_raw
 *   cat /sys/bus/i2c/devices/1-0048/y_raw
 *   cat /sys/bus/i2c/devices/1-0048/sw
 *
 * Notes:
 *
 *   This is an educational driver.
 *   A formal Linux joystick driver should eventually use input subsystem:
 *
 *       ABS_X
 *       ABS_Y
 *       BTN_TRIGGER / BTN_THUMB
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/byteorder/generic.h>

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
 * Important fields:
 *
 *   bit 15     OS
 *              1 = start single conversion
 *
 *   bit 14:12  MUX
 *              100 = AIN0 single-ended
 *              101 = AIN1 single-ended
 *              110 = AIN2 single-ended
 *              111 = AIN3 single-ended
 *
 *   bit 11:9   PGA
 *              001 = +/-4.096V full scale
 *
 *   bit 8      MODE
 *              1 = single-shot mode
 *
 *   bit 7:5    DR
 *              100 = 128 samples per second
 *
 *   bit 1:0    COMP_QUE
 *              11 = disable comparator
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
 * ADS1115 conversion time.
 *
 * At 128 SPS:
 *
 *   1 / 128 = 7.8125 ms
 *
 * So sleeping 10 ms is enough for one conversion.
 */
#define ADS1115_CONVERSION_DELAY_MS	10

/*
 * Private data for this joystick driver.
 */
struct rpi_ads1115_joystick {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * Joystick SW button GPIO.
	 *
	 * Logical value:
	 *
	 *   1 = pressed
	 *   0 = released
	 *
	 * This depends on DTS GPIO_ACTIVE_LOW / GPIO_ACTIVE_HIGH.
	 */
	struct gpio_desc *sw_gpiod;

	/*
	 * Protect ADS1115 config + conversion read.
	 *
	 * ADS1115 has one config register and one conversion register.
	 * If x_raw and y_raw are read at the same time, they must not
	 * overwrite each other's config.
	 */
	struct mutex lock;
};

/*
 * Build ADS1115 config for one single-ended channel.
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
 * Return value:
 *
 *   raw ADC value through *value
 *
 * With PGA +/-4.096V:
 *
 *   1 LSB = 4.096V / 32768 = 125 uV
 *
 * If joystick and ADS1115 are powered by 3.3V:
 *
 *   joystick raw value is usually around:
 *
 *       0V     -> near 0
 *       1.65V  -> around 13200
 *       3.3V   -> around 26400
 *
 * Not exactly 32767, because input voltage only reaches about 3.3V
 * while the selected full scale is 4.096V.
 */
static int rpi_ads1115_read_channel(struct rpi_ads1115_joystick *joy,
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
	 * ADS1115 uses big-endian register data.
	 *
	 * i2c_smbus_write_word_data() sends SMBus word data in little-endian
	 * order. Therefore we use swab16() before writing.
	 */
	ret = i2c_smbus_write_word_data(client,
					ADS1115_REG_CONFIG,
					swab16(config));
	if (ret < 0) {
		dev_err(joy->dev,
			"failed to write ADS1115 config for channel %d: %d\n",
			channel, ret);
		goto out_unlock;
	}

	/*
	 * Wait until conversion is finished.
	 */
	msleep(ADS1115_CONVERSION_DELAY_MS);

	/*
	 * Read conversion register.
	 *
	 * i2c_smbus_read_word_data() returns SMBus word data.
	 * ADS1115 register is big-endian, so swab16() is needed.
	 */
	raw = i2c_smbus_read_word_data(client, ADS1115_REG_CONVERSION);
	if (raw < 0) {
		dev_err(joy->dev,
			"failed to read ADS1115 conversion for channel %d: %d\n",
			channel, raw);
		ret = raw;
		goto out_unlock;
	}

	/*
	 * ADS1115 output is signed 16-bit.
	 *
	 * For single-ended input, value should normally be >= 0.
	 */
	*value = (s16)swab16((u16)raw);
	ret = 0;

out_unlock:
	mutex_unlock(&joy->lock);
	return ret;
}

/*
 * x_raw sysfs show function.
 *
 * Read joystick X-axis from ADS1115 A0.
 */
static ssize_t x_raw_show(struct device *dev,
			  struct device_attribute *attr,
			  char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct rpi_ads1115_joystick *joy = i2c_get_clientdata(client);
	int value;
	int ret;

	ret = rpi_ads1115_read_channel(joy, 0, &value);
	if (ret)
		return ret;

	return sysfs_emit(buf, "%d\n", value);
}

/*
 * y_raw sysfs show function.
 *
 * Read joystick Y-axis from ADS1115 A1.
 */
static ssize_t y_raw_show(struct device *dev,
			  struct device_attribute *attr,
			  char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct rpi_ads1115_joystick *joy = i2c_get_clientdata(client);
	int value;
	int ret;

	ret = rpi_ads1115_read_channel(joy, 1, &value);
	if (ret)
		return ret;

	return sysfs_emit(buf, "%d\n", value);
}

/*
 * sw sysfs show function.
 *
 * Read joystick push button.
 *
 * With DTS:
 *
 *   sw-gpios = <&gpio 24 1>;
 *
 * GPIO_ACTIVE_LOW means:
 *
 *   physical low  -> logical 1 -> pressed
 *   physical high -> logical 0 -> released
 *
 * So this file returns:
 *
 *   1 = pressed
 *   0 = released
 */
static ssize_t sw_show(struct device *dev,
		       struct device_attribute *attr,
		       char *buf)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct rpi_ads1115_joystick *joy = i2c_get_clientdata(client);
	int pressed;

	pressed = gpiod_get_value_cansleep(joy->sw_gpiod);
	if (pressed < 0)
		return pressed;

	return sysfs_emit(buf, "%d\n", !!pressed);
}

static DEVICE_ATTR_RO(x_raw);
static DEVICE_ATTR_RO(y_raw);
static DEVICE_ATTR_RO(sw);

static struct attribute *rpi_ads1115_joystick_attrs[] = {
	&dev_attr_x_raw.attr,
	&dev_attr_y_raw.attr,
	&dev_attr_sw.attr,
	NULL,
};

static const struct attribute_group rpi_ads1115_joystick_attr_group = {
	.attrs = rpi_ads1115_joystick_attrs,
};

/*
 * probe()
 *
 * Called when an I2C device node in Device Tree matches this driver.
 */
static int rpi_ads1115_joystick_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct rpi_ads1115_joystick *joy;
	int ret;

	dev_info(dev, "Raspberry Pi ADS1115 joystick driver probe start\n");

	/*
	 * Make sure I2C adapter supports SMBus word operations.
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
	 * Get joystick SW GPIO from Device Tree.
	 *
	 * Driver asks for:
	 *
	 *   "sw"
	 *
	 * DTS must provide:
	 *
	 *   sw-gpios = <...>;
	 */
	joy->sw_gpiod = devm_gpiod_get(dev, "sw", GPIOD_IN);
	if (IS_ERR(joy->sw_gpiod)) {
		ret = PTR_ERR(joy->sw_gpiod);
		dev_err(dev, "failed to get sw-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Create sysfs attributes:
	 *
	 *   x_raw
	 *   y_raw
	 *   sw
	 *
	 * devm_device_add_group() automatically removes them when device
	 * is removed.
	 */
	ret = devm_device_add_group(dev, &rpi_ads1115_joystick_attr_group);
	if (ret) {
		dev_err(dev, "failed to create sysfs group: %d\n", ret);
		return ret;
	}

	dev_info(dev, "sysfs ready: x_raw, y_raw, sw\n");
	dev_info(dev, "Raspberry Pi ADS1115 joystick driver probe done\n");

	return 0;
}

static void rpi_ads1115_joystick_remove(struct i2c_client *client)
{
	dev_info(&client->dev, "Raspberry Pi ADS1115 joystick driver removed\n");
}

/*
 * Device Tree match table.
 *
 * Must match overlay:
 *
 *   compatible = "zale,rpi-ads1115-joystick";
 */
static const struct of_device_id rpi_ads1115_joystick_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-joystick",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_ads1115_joystick_of_match);

/*
 * I2C device ID table.
 */
static const struct i2c_device_id rpi_ads1115_joystick_id[] = {
	{
		.name = "rpi_ads1115_joystick",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(i2c, rpi_ads1115_joystick_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_ads1115_joystick_driver = {
	.driver = {
		.name = "rpi_ads1115_joystick",
		.of_match_table = rpi_ads1115_joystick_of_match,
	},
	.probe = rpi_ads1115_joystick_probe,
	.remove = rpi_ads1115_joystick_remove,
	.id_table = rpi_ads1115_joystick_id,
};

module_i2c_driver(rpi_ads1115_joystick_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi ADS1115 joystick I2C driver with sysfs x_raw/y_raw/sw");