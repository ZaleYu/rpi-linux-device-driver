// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_hwmon.c
 *
 * Raspberry Pi + ADS1115 simplified hwmon driver example
 *
 * Function:
 *
 *   Expose ADS1115 AIN0 as one hwmon voltage input.
 *
 * Supported:
 *
 *   - ADS1115 I2C address 0x48
 *   - Single-ended AIN0 only
 *   - Single-shot conversion mode
 *   - Fixed PGA range: +/-4.096V
 *   - Fixed data rate: 128 SPS
 *   - hwmon sysfs attributes:
 *
 *       /sys/class/hwmon/hwmonX/name
 *       /sys/class/hwmon/hwmonX/in0_input
 *       /sys/class/hwmon/hwmonX/in0_label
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
 *   Analog input:
 *
 *       Analog output -> ADS1115 A0
 *
 * Example usage:
 *
 *   cat /sys/class/hwmon/hwmonX/name
 *   cat /sys/class/hwmon/hwmonX/in0_label
 *   cat /sys/class/hwmon/hwmonX/in0_input
 *
 * Expected:
 *
 *   name:
 *       rpi_ads1115_hwmon
 *
 *   in0_label:
 *       ads1115_ain0
 *
 *   in0_input:
 *       voltage in millivolt
 *
 * Notes:
 *
 *   This is an educational hwmon driver.
 *
 *   It intentionally supports only AIN0.
 *   It does not support:
 *
 *       AIN1 / AIN2 / AIN3
 *       differential input
 *       programmable gain
 *       programmable sample rate
 *       continuous conversion mode
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/bitops.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/hwmon-sysfs.h>

/*
 * ADS1115 register addresses.
 */
#define ADS1115_REG_CONVERSION          0x00
#define ADS1115_REG_CONFIG              0x01

/*
 * ADS1115 config register bits.
 *
 * ADS1115 config register is 16-bit.
 *
 * bit 15:
 *   OS = 1
 *   Start one single-shot conversion.
 *
 * bit 14:12:
 *   MUX = 100
 *   AIN0 single-ended input.
 *
 * bit 11:9:
 *   PGA = 001
 *   Full-scale range is +/-4.096V.
 *
 * bit 8:
 *   MODE = 1
 *   Single-shot mode.
 *
 * bit 7:5:
 *   DR = 100
 *   128 samples per second.
 *
 * bit 1:0:
 *   COMP_QUE = 11
 *   Disable comparator.
 *
 * Final config:
 *
 *   OS       = 1
 *   MUX      = 100
 *   PGA      = 001
 *   MODE     = 1
 *   DR       = 100
 *   COMP_QUE = 11
 *
 * Binary fields become:
 *
 *   1100 0011 1000 0011 = 0xC383
 */
#define ADS1115_CONFIG_AIN0_SINGLE      0xC383

/*
 * At 128 samples per second:
 *
 *   conversion time = 1 / 128 = 7.8125 ms
 *
 * Use 10 ms for simplicity.
 */
#define ADS1115_CONVERSION_DELAY_MS     10

/*
 * PGA full-scale range.
 *
 * We use +/-4.096V.
 *
 * For single-ended input:
 *
 *   raw ADC value normally represents 0V ~ +4.096V.
 *
 * hwmon voltage input unit is millivolt.
 */
#define ADS1115_FULL_SCALE_MV           4096
#define ADS1115_ADC_COUNTS              32768

/*
 * Private data for this hwmon driver.
 */
struct rpi_ads1115_hwmon {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * Protect ADS1115 config register and conversion register.
	 *
	 * Even though this first version only exposes AIN0,
	 * keeping a mutex is still good practice.
	 */
	struct mutex lock;
};

/*
 * Read ADS1115 AIN0 raw ADC value.
 *
 * Flow:
 *
 *   1. Write ADS1115 config register.
 *   2. Start single-shot conversion.
 *   3. Wait conversion time.
 *   4. Read conversion register.
 *   5. Return raw ADC value.
 *
 * Return:
 *
 *   >= 0 : raw ADC value
 *   < 0  : Linux error code
 */
static int rpi_ads1115_hwmon_read_raw_ain0(struct rpi_ads1115_hwmon *ads)
{
	struct i2c_client *client = ads->client;
	int ret;
	s16 raw;

	/*
	 * ADS1115 register data is big-endian.
	 *
	 * i2c_smbus_write_word_swapped() writes a 16-bit value with
	 * byte order suitable for devices like ADS1115.
	 */
	ret = i2c_smbus_write_word_swapped(client,
					   ADS1115_REG_CONFIG,
					   ADS1115_CONFIG_AIN0_SINGLE);
	if (ret < 0) {
		dev_err(ads->dev,
			"failed to write ADS1115 config register: %d\n",
			ret);
		return ret;
	}

	/*
	 * Wait for conversion completion.
	 */
	msleep(ADS1115_CONVERSION_DELAY_MS);

	/*
	 * Read conversion register.
	 *
	 * ADS1115 conversion register is signed 16-bit.
	 */
	ret = i2c_smbus_read_word_swapped(client, ADS1115_REG_CONVERSION);
	if (ret < 0) {
		dev_err(ads->dev,
			"failed to read ADS1115 conversion register: %d\n",
			ret);
		return ret;
	}

	raw = (s16)ret;

	/*
	 * In single-ended mode, negative value should not normally happen.
	 *
	 * For this simplified learning driver, clamp negative raw value to 0.
	 */
	if (raw < 0)
		raw = 0;

	return raw;
}

/*
 * Convert ADS1115 raw ADC value to millivolt.
 *
 * PGA is fixed to +/-4.096V.
 *
 * Formula:
 *
 *   voltage_mV = raw * 4096 / 32768
 *
 * Example:
 *
 *   raw = 13200
 *
 *   voltage_mV = 13200 * 4096 / 32768
 *              = 1650 mV
 */
static long rpi_ads1115_raw_to_mv(int raw)
{
	return raw * ADS1115_FULL_SCALE_MV / ADS1115_ADC_COUNTS;
}

/*
 * Read ADS1115 AIN0 voltage in millivolt.
 */
static int rpi_ads1115_hwmon_read_mv(struct rpi_ads1115_hwmon *ads,
				     long *val)
{
	int raw;

	mutex_lock(&ads->lock);

	raw = rpi_ads1115_hwmon_read_raw_ain0(ads);

	mutex_unlock(&ads->lock);

	if (raw < 0)
		return raw;

	*val = rpi_ads1115_raw_to_mv(raw);

	return 0;
}

/*
 * hwmon is_visible callback.
 *
 * This tells hwmon core which attributes are visible and their permission.
 *
 * We support:
 *
 *   in0_input : read-only
 *   in0_label : read-only
 */
static umode_t rpi_ads1115_hwmon_is_visible(const void *data,
					    enum hwmon_sensor_types type,
					    u32 attr,
					    int channel)
{
	if (type != hwmon_in)
		return 0;

	if (channel != 0)
		return 0;

	switch (attr) {
	case hwmon_in_input:
	case hwmon_in_label:
		return 0444;
	default:
		return 0;
	}
}

/*
 * hwmon read callback.
 *
 * Called when user space reads:
 *
 *   /sys/class/hwmon/hwmonX/in0_input
 *
 * hwmon voltage input unit:
 *
 *   millivolt
 */
static int rpi_ads1115_hwmon_read(struct device *dev,
				  enum hwmon_sensor_types type,
				  u32 attr,
				  int channel,
				  long *val)
{
	struct rpi_ads1115_hwmon *ads = dev_get_drvdata(dev);

	if (type != hwmon_in)
		return -EOPNOTSUPP;

	if (channel != 0)
		return -EOPNOTSUPP;

	switch (attr) {
	case hwmon_in_input:
		return rpi_ads1115_hwmon_read_mv(ads, val);

	default:
		return -EOPNOTSUPP;
	}
}

/*
 * hwmon read_string callback.
 *
 * Called when user space reads:
 *
 *   /sys/class/hwmon/hwmonX/in0_label
 */
static int rpi_ads1115_hwmon_read_string(struct device *dev,
					 enum hwmon_sensor_types type,
					 u32 attr,
					 int channel,
					 const char **str)
{
	if (type != hwmon_in)
		return -EOPNOTSUPP;

	if (channel != 0)
		return -EOPNOTSUPP;

	switch (attr) {
	case hwmon_in_label:
		*str = "ads1115_ain0";
		return 0;

	default:
		return -EOPNOTSUPP;
	}
}

/*
 * hwmon operations.
 */
static const struct hwmon_ops rpi_ads1115_hwmon_ops = {
	.is_visible = rpi_ads1115_hwmon_is_visible,
	.read = rpi_ads1115_hwmon_read,
	.read_string = rpi_ads1115_hwmon_read_string,
};

/*
 * hwmon channel definition.
 *
 * HWMON_CHANNEL_INFO(in, ...)
 *
 * means this driver exposes voltage input channel attributes.
 *
 * This creates:
 *
 *   in0_input
 *   in0_label
 */
static const struct hwmon_channel_info * const rpi_ads1115_hwmon_info[] = {
	HWMON_CHANNEL_INFO(in,
			   HWMON_I_INPUT | HWMON_I_LABEL),
	NULL
};

/*
 * hwmon chip info.
 */
static const struct hwmon_chip_info rpi_ads1115_hwmon_chip_info = {
	.ops = &rpi_ads1115_hwmon_ops,
	.info = rpi_ads1115_hwmon_info,
};

/*
 * probe()
 *
 * Called when Device Tree creates an I2C device whose compatible string
 * matches this driver.
 *
 * DTS:
 *
 *   compatible = "zale,rpi-ads1115-hwmon";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-ads1115-hwmon"
 */
static int rpi_ads1115_hwmon_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct rpi_ads1115_hwmon *ads;
	struct device *hwmon_dev;

	dev_info(dev, "Raspberry Pi ADS1115 hwmon driver probe start\n");

	/*
	 * This driver uses:
	 *
	 *   i2c_smbus_write_word_swapped()
	 *   i2c_smbus_read_word_swapped()
	 *
	 * So the I2C adapter must support SMBus word data operation.
	 */
	if (!i2c_check_functionality(client->adapter,
				     I2C_FUNC_SMBUS_WORD_DATA)) {
		dev_err(dev, "I2C adapter does not support SMBus word data\n");
		return -EOPNOTSUPP;
	}

	/*
	 * Allocate private data.
	 */
	ads = devm_kzalloc(dev, sizeof(*ads), GFP_KERNEL);
	if (!ads)
		return -ENOMEM;

	ads->dev = dev;
	ads->client = client;
	mutex_init(&ads->lock);

	i2c_set_clientdata(client, ads);

	/*
	 * Register hwmon device.
	 *
	 * After this succeeds, user space should see:
	 *
	 *   /sys/class/hwmon/hwmonX/name
	 *   /sys/class/hwmon/hwmonX/in0_input
	 *   /sys/class/hwmon/hwmonX/in0_label
	 */
	hwmon_dev = devm_hwmon_device_register_with_info(dev,
							 "rpi_ads1115_hwmon",
							 ads,
							 &rpi_ads1115_hwmon_chip_info,
							 NULL);
	if (IS_ERR(hwmon_dev)) {
		dev_err(dev, "failed to register hwmon device: %ld\n",
			PTR_ERR(hwmon_dev));
		return PTR_ERR(hwmon_dev);
	}

	dev_info(dev, "hwmon registered: name, in0_input, in0_label\n");
	dev_info(dev, "Raspberry Pi ADS1115 hwmon driver probe done\n");

	return 0;
}

static void rpi_ads1115_hwmon_remove(struct i2c_client *client)
{
	dev_info(&client->dev, "Raspberry Pi ADS1115 hwmon driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_ads1115_hwmon_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-hwmon",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_ads1115_hwmon_of_match);

/*
 * I2C device ID table.
 */
static const struct i2c_device_id rpi_ads1115_hwmon_id[] = {
	{
		.name = "rpi_ads1115_hwmon",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(i2c, rpi_ads1115_hwmon_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_ads1115_hwmon_driver = {
	.driver = {
		.name = "rpi_ads1115_hwmon",
		.of_match_table = rpi_ads1115_hwmon_of_match,
	},
	.probe = rpi_ads1115_hwmon_probe,
	.remove = rpi_ads1115_hwmon_remove,
	.id_table = rpi_ads1115_hwmon_id,
};

module_i2c_driver(rpi_ads1115_hwmon_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi simplified ADS1115 hwmon driver: AIN0 voltage input");