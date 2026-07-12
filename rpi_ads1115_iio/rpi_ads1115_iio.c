// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_iio.c
 *
 * Raspberry Pi + ADS1115 simplified IIO driver example
 *
 * Function:
 *
 *   Expose ADS1115 AIN0 as one IIO voltage channel.
 *
 * Supported:
 *
 *   - ADS1115 I2C device at address 0x48
 *   - Single-ended AIN0 only
 *   - Single-shot conversion mode
 *   - Fixed PGA range: +/-4.096V
 *   - Fixed data rate: 128 SPS
 *   - IIO sysfs attributes:
 *
 *       /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
 *       /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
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
 *   Analog sensor:
 *
 *       Sensor analog output -> ADS1115 A0
 *
 * Example sensor:
 *
 *       KY-013 analog temperature sensor
 *       Joystick VRx
 *       Light sensor analog output
 *
 * Driver architecture:
 *
 *   Device Tree Overlay
 *        ↓
 *   I2C client device at 0x48
 *        ↓
 *   I2C driver
 *        ↓
 *   ADS1115 config register / conversion register
 *        ↓
 *   IIO subsystem
 *        ↓
 *   in_voltage0_raw / in_voltage0_scale
 *
 * Notes:
 *
 *   This is a simplified learning driver.
 *
 *   It intentionally supports only AIN0.
 *   It does not support:
 *
 *       AIN1 / AIN2 / AIN3
 *       differential mode
 *       programmable gain selection
 *       programmable sample rate
 *       continuous conversion mode
 *       buffered IIO capture
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/bitops.h>
#include <linux/err.h>

#include <linux/iio/iio.h>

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
 * bit 4:0:
 *   Comparator disabled.
 *
 * Final config value:
 *
 *   OS       = 1       -> bit 15
 *   MUX      = 100     -> bits 14:12
 *   PGA      = 001     -> bits 11:9
 *   MODE     = 1       -> bit 8
 *   DR       = 100     -> bits 7:5
 *   COMP     = 00011   -> comparator disabled
 *
 *   0xC383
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
 * ADS1115 scale calculation.
 *
 * PGA range:
 *
 *   +/-4.096V
 *
 * ADS1115 output:
 *
 *   signed 16-bit
 *   useful positive range for single-ended input:
 *
 *       0 ~ 32767
 *
 * Scale:
 *
 *   4096 mV / 32768 counts
 *   = 0.125 mV/count
 *
 * In IIO, IIO_VAL_FRACTIONAL_LOG2 means:
 *
 *   scale = val / 2^val2
 *
 * So:
 *
 *   val  = 4096
 *   val2 = 15
 *
 * User space voltage calculation:
 *
 *   voltage_mV = raw * scale
 *              = raw * 4096 / 32768
 */
#define ADS1115_SCALE_MV_NUM            4096
#define ADS1115_SCALE_LOG2_DEN          15

/*
 * Private data for this driver.
 */
struct rpi_ads1115_iio {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * Protect ADS1115 config register and conversion register.
	 *
	 * Even though this simplified driver only exposes one channel,
	 * keeping a mutex is still good driver practice.
	 */
	struct mutex lock;
};

/*
 * IIO channel table.
 *
 * This driver exposes one voltage channel:
 *
 *   in_voltage0_raw
 *   in_voltage0_scale
 *
 * Meaning:
 *
 *   type = IIO_VOLTAGE
 *   indexed = 1
 *   channel = 0
 */
static const struct iio_chan_spec rpi_ads1115_iio_channels[] = {
	{
		.type = IIO_VOLTAGE,
		.indexed = 1,
		.channel = 0,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |
				      BIT(IIO_CHAN_INFO_SCALE),
	},
};

/*
 * Read ADS1115 AIN0 once.
 *
 * Flow:
 *
 *   1. Write config register to start single-shot conversion.
 *   2. Wait conversion time.
 *   3. Read conversion register.
 *   4. Return raw ADC value.
 *
 * Return:
 *
 *   >= 0 : raw ADC value
 *   < 0  : Linux error code
 */
static int rpi_ads1115_iio_read_ain0(struct rpi_ads1115_iio *ads)
{
	struct i2c_client *client = ads->client;
	int ret;
	s16 raw;

	/*
	 * ADS1115 register data is big-endian.
	 *
	 * i2c_smbus_write_word_swapped() is used here so that the
	 * 16-bit value is sent in the byte order ADS1115 expects.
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
	 * For this simplified learning driver, clamp it to 0.
	 */
	if (raw < 0)
		raw = 0;

	return raw;
}

/*
 * IIO read_raw callback.
 *
 * This function is called when user space reads:
 *
 *   in_voltage0_raw
 *   in_voltage0_scale
 */
static int rpi_ads1115_iio_read_raw(struct iio_dev *indio_dev,
				    struct iio_chan_spec const *chan,
				    int *val,
				    int *val2,
				    long mask)
{
	struct rpi_ads1115_iio *ads = iio_priv(indio_dev);
	int ret;

	/*
	 * This simplified driver only supports channel 0.
	 */
	if (chan->channel != 0)
		return -EINVAL;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		mutex_lock(&ads->lock);
		ret = rpi_ads1115_iio_read_ain0(ads);
		mutex_unlock(&ads->lock);

		if (ret < 0)
			return ret;

		*val = ret;
		return IIO_VAL_INT;

	case IIO_CHAN_INFO_SCALE:
		/*
		 * scale = 4096 / 2^15 mV/count
		 *       = 0.125 mV/count
		 */
		*val = ADS1115_SCALE_MV_NUM;
		*val2 = ADS1115_SCALE_LOG2_DEN;
		return IIO_VAL_FRACTIONAL_LOG2;

	default:
		return -EINVAL;
	}
}

/*
 * IIO device operations.
 */
static const struct iio_info rpi_ads1115_iio_info = {
	.read_raw = rpi_ads1115_iio_read_raw,
};

/*
 * probe()
 *
 * Called when Device Tree creates an I2C device whose compatible string
 * matches this driver.
 *
 * DTS:
 *
 *   compatible = "zale,rpi-ads1115-iio";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-ads1115-iio"
 */
static int rpi_ads1115_iio_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct rpi_ads1115_iio *ads;

	dev_info(dev, "Raspberry Pi ADS1115 IIO driver probe start\n");

	/*
	 * This driver uses:
	 *
	 *   i2c_smbus_write_word_swapped()
	 *   i2c_smbus_read_word_swapped()
	 *
	 * So the adapter must support SMBus word data operation.
	 */
	if (!i2c_check_functionality(client->adapter,
				     I2C_FUNC_SMBUS_WORD_DATA)) {
		dev_err(dev, "I2C adapter does not support SMBus word data\n");
		return -EOPNOTSUPP;
	}

	/*
	 * Allocate IIO device plus private data.
	 *
	 * Memory layout:
	 *
	 *   struct iio_dev
	 *   private data: struct rpi_ads1115_iio
	 *
	 * iio_priv(indio_dev) returns the private data pointer.
	 */
	indio_dev = devm_iio_device_alloc(dev, sizeof(*ads));
	if (!indio_dev)
		return -ENOMEM;

	ads = iio_priv(indio_dev);
	ads->dev = dev;
	ads->client = client;
	mutex_init(&ads->lock);

	i2c_set_clientdata(client, indio_dev);

	/*
	 * Fill IIO device information.
	 */
	indio_dev->dev.parent = dev;
	indio_dev->name = "rpi_ads1115_iio";
	indio_dev->info = &rpi_ads1115_iio_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->channels = rpi_ads1115_iio_channels;
	indio_dev->num_channels = ARRAY_SIZE(rpi_ads1115_iio_channels);

	/*
	 * Register IIO device.
	 *
	 * After this succeeds, user space should see:
	 *
	 *   /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
	 *   /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
	 */
	dev_info(dev, "registering IIO device\n");

	return devm_iio_device_register(dev, indio_dev);
}

static void rpi_ads1115_iio_remove(struct i2c_client *client)
{
	dev_info(&client->dev, "Raspberry Pi ADS1115 IIO driver removed\n");
}

/*
 * Device Tree match table.
 *
 * Must match overlay:
 *
 *   compatible = "zale,rpi-ads1115-iio";
 */
static const struct of_device_id rpi_ads1115_iio_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-iio",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_ads1115_iio_of_match);

/*
 * I2C device ID table.
 */
static const struct i2c_device_id rpi_ads1115_iio_id[] = {
	{
		.name = "rpi_ads1115_iio",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(i2c, rpi_ads1115_iio_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_ads1115_iio_driver = {
	.driver = {
		.name = "rpi_ads1115_iio",
		.of_match_table = rpi_ads1115_iio_of_match,
	},
	.probe = rpi_ads1115_iio_probe,
	.remove = rpi_ads1115_iio_remove,
	.id_table = rpi_ads1115_iio_id,
};

module_i2c_driver(rpi_ads1115_iio_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi simplified ADS1115 IIO driver: AIN0 raw and scale");
