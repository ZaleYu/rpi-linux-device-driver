// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_iio_buffer.c
 *
 * Raspberry Pi + ADS1115 IIO triggered-buffer learning driver.
 *
 * Learning goals:
 *
 *   1. Extend a direct-mode IIO ADC driver with buffered capture.
 *   2. Configure ADS1115 continuous-conversion mode.
 *   3. Use ADS1115 ALERT/RDY as a conversion-ready interrupt.
 *   4. Register a hardware-backed IIO trigger.
 *   5. Use devm_iio_triggered_buffer_setup().
 *   6. Push ADC samples and timestamps into an IIO kfifo buffer.
 *   7. Prevent direct raw reads while the buffer is active.
 *
 * Supported hardware configuration:
 *
 *   ADS1115 I2C address:
 *
 *       ADDR -> GND -> 0x48
 *
 *   Analog input:
 *
 *       AIN0 single-ended only
 *
 *   PGA range:
 *
 *       +/-4.096V
 *
 *   Data rate:
 *
 *       128 samples per second
 *
 *   ALERT/RDY:
 *
 *       Conversion-ready output
 *       Active low
 *       Connected to Raspberry Pi GPIO23
 *
 * Hardware connection:
 *
 *   ADS1115:
 *
 *       VDD       -> Raspberry Pi 3.3V
 *       GND       -> Raspberry Pi GND
 *       SDA       -> GPIO2 / physical pin 3
 *       SCL       -> GPIO3 / physical pin 5
 *       ADDR      -> GND
 *       ALERT/RDY -> GPIO23 / physical pin 16
 *       A0        -> analog sensor output
 *
 * Driver architecture:
 *
 *   ADS1115 continuous conversion
 *              |
 *              v
 *   ALERT/RDY falling edge on GPIO23
 *              |
 *              v
 *   Physical GPIO IRQ handler
 *              |
 *              v
 *   IIO hardware trigger
 *              |
 *              v
 *   IIO poll-function top half
 *       saves timestamp
 *              |
 *              v
 *   IIO poll-function thread
 *       reads conversion register through I2C
 *              |
 *              v
 *   iio_push_to_buffers_with_timestamp()
 *              |
 *              v
 *   /dev/iio:deviceX
 *
 * Direct-mode interface:
 *
 *   /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
 *   /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
 *   /sys/bus/iio/devices/iio:deviceX/in_voltage_sampling_frequency
 *
 * Buffer interface:
 *
 *   /sys/bus/iio/devices/iio:deviceX/scan_elements/
 *   /sys/bus/iio/devices/iio:deviceX/buffer/
 *   /sys/bus/iio/devices/iio:deviceX/trigger/current_trigger
 *   /dev/iio:deviceX
 *
 * Scope of this project:
 *
 *   This driver intentionally supports only:
 *
 *       AIN0 single-ended
 *       Fixed +/-4.096V range
 *       Fixed 128 SPS data rate
 *       One conversion-ready triggered buffer
 *
 *   It intentionally does not implement:
 *
 *       AIN1 / AIN2 / AIN3
 *       Differential channels
 *       Programmable gain
 *       Programmable sample rate
 *       Comparator threshold events
 *       Runtime PM
 *
 *   Comparator threshold events are kept for a separate learning project
 *   because ADS1115 uses the same ALERT/RDY pin for conversion-ready and
 *   comparator-event operation.
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/bitops.h>
#include <linux/interrupt.h>
#include <linux/err.h>

#include <linux/iio/iio.h>
#include <linux/iio/buffer.h>
#include <linux/iio/trigger.h>
#include <linux/iio/trigger_consumer.h>
#include <linux/iio/triggered_buffer.h>

/*
 * ADS1115 register addresses.
 */
#define ADS1115_REG_CONVERSION              0x00
#define ADS1115_REG_CONFIG                  0x01
#define ADS1115_REG_LO_THRESH               0x02
#define ADS1115_REG_HI_THRESH               0x03

/*
 * ADS1115 config-register fields.
 *
 * Config register bit layout:
 *
 *   bit 15       OS
 *   bits 14:12   MUX
 *   bits 11:9    PGA
 *   bit 8        MODE
 *   bits 7:5     DR
 *   bit 4        COMP_MODE
 *   bit 3        COMP_POL
 *   bit 2        COMP_LAT
 *   bits 1:0     COMP_QUE
 */
#define ADS1115_CONFIG_OS_START             BIT(15)
#define ADS1115_CONFIG_MUX_AIN0             (4U << 12)
#define ADS1115_CONFIG_PGA_4_096V           (1U << 9)
#define ADS1115_CONFIG_MODE_SINGLE_SHOT     BIT(8)
#define ADS1115_CONFIG_MODE_CONTINUOUS      0
#define ADS1115_CONFIG_DR_128_SPS           (4U << 5)
#define ADS1115_CONFIG_COMP_TRADITIONAL     0
#define ADS1115_CONFIG_COMP_ACTIVE_LOW      0
#define ADS1115_CONFIG_COMP_NONLATCHING     0
#define ADS1115_CONFIG_COMP_ASSERT_1        0
#define ADS1115_CONFIG_COMP_DISABLE         3U

/*
 * Single-shot conversion used by in_voltage0_raw.
 *
 *   OS       = 1: start conversion
 *   MUX      = 100: AIN0 against GND
 *   PGA      = 001: +/-4.096V
 *   MODE     = 1: single-shot
 *   DR       = 100: 128 SPS
 *   COMP_QUE = 11: comparator disabled
 *
 * Result:
 *
 *   0xC383
 */
#define ADS1115_CONFIG_AIN0_SINGLE          \
	(ADS1115_CONFIG_OS_START |             \
	 ADS1115_CONFIG_MUX_AIN0 |             \
	 ADS1115_CONFIG_PGA_4_096V |           \
	 ADS1115_CONFIG_MODE_SINGLE_SHOT |     \
	 ADS1115_CONFIG_DR_128_SPS |           \
	 ADS1115_CONFIG_COMP_DISABLE)

/*
 * Idle power-down configuration.
 *
 * MODE remains single-shot, but OS is not written as 1, so no new
 * conversion is started. The comparator is disabled.
 *
 * Result:
 *
 *   0x4383
 */
#define ADS1115_CONFIG_AIN0_IDLE            \
	(ADS1115_CONFIG_MUX_AIN0 |             \
	 ADS1115_CONFIG_PGA_4_096V |           \
	 ADS1115_CONFIG_MODE_SINGLE_SHOT |     \
	 ADS1115_CONFIG_DR_128_SPS |           \
	 ADS1115_CONFIG_COMP_DISABLE)

/*
 * Continuous conversion with conversion-ready output enabled.
 *
 *   MUX      = 100: AIN0 against GND
 *   PGA      = 001: +/-4.096V
 *   MODE     = 0: continuous conversion
 *   DR       = 100: 128 SPS
 *   COMP_POL = 0: ALERT/RDY active low
 *   COMP_LAT = 0: non-latching
 *   COMP_QUE = 00: assert after one conversion
 *
 * Result:
 *
 *   0x4280
 */
#define ADS1115_CONFIG_AIN0_CONTINUOUS_RDY  \
	(ADS1115_CONFIG_MUX_AIN0 |             \
	 ADS1115_CONFIG_PGA_4_096V |           \
	 ADS1115_CONFIG_MODE_CONTINUOUS |      \
	 ADS1115_CONFIG_DR_128_SPS |           \
	 ADS1115_CONFIG_COMP_TRADITIONAL |     \
	 ADS1115_CONFIG_COMP_ACTIVE_LOW |      \
	 ADS1115_CONFIG_COMP_NONLATCHING |     \
	 ADS1115_CONFIG_COMP_ASSERT_1)

/*
 * Conversion-ready threshold-register values.
 *
 * ADS1115 enables conversion-ready mode when:
 *
 *   HI_THRESH most-significant bit = 1
 *   LO_THRESH most-significant bit = 0
 */
#define ADS1115_RDY_LO_THRESH               0x0000
#define ADS1115_RDY_HI_THRESH               0x8000

/*
 * Fixed data rate used by this learning driver.
 */
#define ADS1115_SAMPLE_RATE_HZ              128

/*
 * At 128 samples per second:
 *
 *   conversion time = 1 / 128
 *                   = 7.8125 ms
 *
 * Use 10 ms for a simple direct-mode single-shot read.
 */
#define ADS1115_CONVERSION_DELAY_MS         10

/*
 * Scale for PGA +/-4.096V.
 *
 *   4096 mV / 32768 counts
 *   = 0.125 mV/count
 *
 * IIO_VAL_FRACTIONAL_LOG2 means:
 *
 *   scale = val / 2^val2
 */
#define ADS1115_SCALE_MV_NUM                4096
#define ADS1115_SCALE_LOG2_DEN              15

/*
 * One buffered scan contains:
 *
 *   16-bit ADC sample
 *   alignment padding
 *   64-bit timestamp
 *
 * The timestamp member is aligned to 8 bytes because the IIO core stores
 * timestamps at an aligned 64-bit position in the scan.
 */
struct rpi_ads1115_iio_buffer_scan {
	s16 sample;
	s64 timestamp __aligned(8);
};

/*
 * Private data for one ADS1115 instance.
 */
struct rpi_ads1115_iio_buffer {
	struct device *dev;
	struct i2c_client *client;
	struct iio_trigger *trigger;

	/*
	 * Protect ADS1115 register access and trigger state.
	 *
	 * Both direct reads and the triggered-buffer poll thread access the
	 * same I2C registers.
	 */
	struct mutex lock;

	/*
	 * True while the physical ALERT/RDY IRQ and continuous-conversion
	 * mode are enabled for buffered capture.
	 */
	bool trigger_enabled;
};

/*
 * Available scan masks.
 *
 * BIT(0): enable AIN0 in the scan.
 *
 * The terminating zero marks the end of the mask list.
 */
static const unsigned long rpi_ads1115_iio_buffer_scan_masks[] = {
	BIT(0),
	0,
};

/*
 * IIO channel table.
 *
 * Channel 0:
 *
 *   AIN0 voltage sample
 *
 * Channel 1:
 *
 *   software timestamp added by the IIO core
 */
static const struct iio_chan_spec rpi_ads1115_iio_buffer_channels[] = {
	{
		.type = IIO_VOLTAGE,
		.indexed = 1,
		.channel = 0,

		/*
		 * Direct-mode attributes:
		 *
		 *   in_voltage0_raw
		 *   in_voltage0_scale
		 */
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |
				      BIT(IIO_CHAN_INFO_SCALE),

		/*
		 * Fixed device-wide sample rate:
		 *
		 *   in_voltage_sampling_frequency
		 */
		.info_mask_shared_by_type =
			BIT(IIO_CHAN_INFO_SAMP_FREQ),

		/*
		 * Buffered scan layout.
		 */
		.scan_index = 0,
		.scan_type = {
			.sign = 's',
			.realbits = 16,
			.storagebits = 16,
			.shift = 0,
			.endianness = IIO_CPU,
		},
	},

	IIO_CHAN_SOFT_TIMESTAMP(1),
};

/*
 * Write one 16-bit ADS1115 register.
 *
 * ADS1115 uses big-endian register byte order.
 * i2c_smbus_write_word_swapped() swaps the host SMBus word order into the
 * byte order required by ADS1115.
 */
static int rpi_ads1115_write_reg(struct rpi_ads1115_iio_buffer *ads,
				 u8 reg, u16 value)
{
	int ret;

	ret = i2c_smbus_write_word_swapped(ads->client, reg, value);
	if (ret < 0)
		dev_err(ads->dev,
			"failed to write register 0x%02x: %d\n",
			reg, ret);

	return ret;
}

/*
 * Read the ADS1115 conversion register.
 *
 * The conversion register is signed 16-bit.
 *
 * In single-ended mode, a negative result should not normally occur.
 * Small negative values can still appear near ground because of noise and
 * offset, so this educational driver clamps them to zero.
 */
static int rpi_ads1115_read_conversion(struct rpi_ads1115_iio_buffer *ads,
				       s16 *raw)
{
	int ret;
	s16 value;

	ret = i2c_smbus_read_word_swapped(ads->client,
					 ADS1115_REG_CONVERSION);
	if (ret < 0) {
		dev_err(ads->dev,
			"failed to read conversion register: %d\n",
			ret);
		return ret;
	}

	value = (s16)ret;

	if (value < 0)
		value = 0;

	*raw = value;

	return 0;
}

/*
 * Perform one direct-mode AIN0 conversion.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_read_ain0_single(
				struct rpi_ads1115_iio_buffer *ads,
				s16 *raw)
{
	int ret;

	/*
	 * Start one single-shot conversion.
	 */
	ret = rpi_ads1115_write_reg(ads,
				      ADS1115_REG_CONFIG,
				      ADS1115_CONFIG_AIN0_SINGLE);
	if (ret)
		return ret;

	/*
	 * Wait longer than one 128-SPS conversion period.
	 */
	msleep(ADS1115_CONVERSION_DELAY_MS);

	return rpi_ads1115_read_conversion(ads, raw);
}

/*
 * Configure ADS1115 for conversion-ready triggered capture.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_enable_conversion_ready(
				struct rpi_ads1115_iio_buffer *ads)
{
	int ret;

	/*
	 * Program threshold-register MSBs for conversion-ready mode.
	 */
	ret = rpi_ads1115_write_reg(ads,
				      ADS1115_REG_LO_THRESH,
				      ADS1115_RDY_LO_THRESH);
	if (ret)
		return ret;

	ret = rpi_ads1115_write_reg(ads,
				      ADS1115_REG_HI_THRESH,
				      ADS1115_RDY_HI_THRESH);
	if (ret)
		return ret;

	/*
	 * Start continuous AIN0 conversion at 128 SPS.
	 */
	return rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_CONFIG,
		ADS1115_CONFIG_AIN0_CONTINUOUS_RDY
	);
}

/*
 * Return ADS1115 to single-shot power-down state.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_enter_idle(
				struct rpi_ads1115_iio_buffer *ads)
{
	return rpi_ads1115_write_reg(ads,
				       ADS1115_REG_CONFIG,
				       ADS1115_CONFIG_AIN0_IDLE);
}

/*
 * IIO direct-mode read callback.
 *
 * This function handles:
 *
 *   in_voltage0_raw
 *   in_voltage0_scale
 *   in_voltage_sampling_frequency
 */
static int rpi_ads1115_iio_buffer_read_raw(
				struct iio_dev *indio_dev,
				struct iio_chan_spec const *chan,
				int *val,
				int *val2,
				long mask)
{
	struct rpi_ads1115_iio_buffer *ads = iio_priv(indio_dev);
	s16 raw;
	int ret;

	if (chan->type != IIO_VOLTAGE || chan->channel != 0)
		return -EINVAL;

	switch (mask) {
    case IIO_CHAN_INFO_RAW:
        /*
        * Prevent a direct sysfs read from changing ADS1115 operating
        * mode while the triggered buffer is active.
        *
        * Linux 6.18:
        *
        *   iio_device_claim_direct() returns true on success.
        */
        if (!iio_device_claim_direct(indio_dev))
            return -EBUSY;

        mutex_lock(&ads->lock);

        ret = rpi_ads1115_read_ain0_single(ads, &raw);

        mutex_unlock(&ads->lock);

        iio_device_release_direct(indio_dev);

        if (ret)
            return ret;

        *val = raw;

        return IIO_VAL_INT;

	case IIO_CHAN_INFO_SCALE:
		/*
		 * scale = 4096 / 2^15 mV/count
		 */
		*val = ADS1115_SCALE_MV_NUM;
		*val2 = ADS1115_SCALE_LOG2_DEN;
		return IIO_VAL_FRACTIONAL_LOG2;

	case IIO_CHAN_INFO_SAMP_FREQ:
		*val = ADS1115_SAMPLE_RATE_HZ;
		return IIO_VAL_INT;

	default:
		return -EINVAL;
	}
}

/*
 * IIO information callbacks.
 */
static const struct iio_info rpi_ads1115_iio_buffer_info = {
	.read_raw = rpi_ads1115_iio_buffer_read_raw,
};

/*
 * Enable or disable the hardware-backed IIO trigger.
 *
 * This callback is invoked by the IIO trigger core when the buffer begins
 * or ends using this trigger.
 *
 * Enable flow:
 *
 *   Configure threshold registers for conversion-ready mode
 *       |
 *       v
 *   Start continuous conversion
 *       |
 *       v
 *   Enable GPIO23 IRQ
 *
 * Disable flow:
 *
 *   Disable GPIO23 IRQ
 *       |
 *       v
 *   Return ADS1115 to single-shot power-down mode
 */
static int rpi_ads1115_trigger_set_state(struct iio_trigger *trigger,
					 bool state)
{
	struct iio_dev *indio_dev;
	struct rpi_ads1115_iio_buffer *ads;
	int ret = 0;

	indio_dev = iio_trigger_get_drvdata(trigger);
	ads = iio_priv(indio_dev);

	if (state) {
		mutex_lock(&ads->lock);

		if (ads->trigger_enabled) {
			mutex_unlock(&ads->lock);
			return 0;
		}

		ret = rpi_ads1115_enable_conversion_ready(ads);
		if (!ret)
			ads->trigger_enabled = true;

		mutex_unlock(&ads->lock);

		if (ret)
			return ret;

		/*
		 * The IRQ was requested with IRQF_NO_AUTOEN.
		 */
		enable_irq(ads->client->irq);

		dev_dbg(ads->dev,
			"conversion-ready trigger enabled\n");
	} else {
		mutex_lock(&ads->lock);

		if (!ads->trigger_enabled) {
			mutex_unlock(&ads->lock);
			return 0;
		}

		ads->trigger_enabled = false;

		mutex_unlock(&ads->lock);

		/*
		 * Stop new physical trigger events and wait for the physical
		 * IRQ handler to finish.
		 */
		disable_irq(ads->client->irq);

		mutex_lock(&ads->lock);
		ret = rpi_ads1115_enter_idle(ads);
		mutex_unlock(&ads->lock);

		if (ret)
			return ret;

		dev_dbg(ads->dev,
			"conversion-ready trigger disabled\n");
	}

	return 0;
}

/*
 * Trigger operations.
 *
 * validate_device ensures that this trigger can only be attached to the
 * IIO device that owns it.
 */
static const struct iio_trigger_ops rpi_ads1115_trigger_ops = {
	.set_trigger_state = rpi_ads1115_trigger_set_state,
	.validate_device = iio_trigger_validate_own_device,
};

/*
 * Triggered-buffer poll-function thread.
 *
 * The top half is the IIO helper iio_pollfunc_store_time(), which stores a
 * timestamp as close as possible to the trigger event.
 *
 * This thread performs the sleepable I2C register read and pushes one scan
 * into the IIO buffer.
 */
static irqreturn_t rpi_ads1115_trigger_handler(int irq, void *private)
{
	struct iio_poll_func *pollfunc = private;
	struct iio_dev *indio_dev = pollfunc->indio_dev;
	struct rpi_ads1115_iio_buffer *ads = iio_priv(indio_dev);
	struct rpi_ads1115_iio_buffer_scan scan = { };
	s16 raw;
	int ret;

	mutex_lock(&ads->lock);
	ret = rpi_ads1115_read_conversion(ads, &raw);
	mutex_unlock(&ads->lock);

	if (ret) {
		dev_err_ratelimited(ads->dev,
			"buffer sample read failed: %d\n",
			ret);
		goto notify_done;
	}

	scan.sample = raw;

	ret = iio_push_to_buffers_with_timestamp(
		indio_dev,
		&scan,
		pollfunc->timestamp
	);

	if (ret)
		dev_err_ratelimited(ads->dev,
			"failed to push sample into IIO buffer: %d\n",
			ret);

notify_done:
	/*
	 * Every trigger poll must be completed with a matching notify_done().
	 */
	iio_trigger_notify_done(indio_dev->trig);

	return IRQ_HANDLED;
}

/*
 * probe()
 *
 * Initialization flow:
 *
 *   1. Verify SMBus word-data support.
 *   2. Verify that Device Tree supplied an ALERT/RDY IRQ.
 *   3. Allocate the IIO device and private data.
 *   4. Configure ADS1115 idle state.
 *   5. Allocate and register the IIO trigger.
 *   6. Request the GPIO IRQ in initially-disabled state.
 *   7. Make the trigger immutable for this IIO device.
 *   8. Set up the triggered buffer and poll function.
 *   9. Register the IIO device.
 */
static int rpi_ads1115_iio_buffer_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct rpi_ads1115_iio_buffer *ads;
	int ret;

	dev_info(dev,
		 "Raspberry Pi ADS1115 IIO buffer driver probe start\n");

	/*
	 * This driver uses SMBus word-data operations for 16-bit ADS1115
	 * registers.
	 */
	if (!i2c_check_functionality(client->adapter,
				     I2C_FUNC_SMBUS_WORD_DATA)) {
		dev_err(dev,
			"I2C adapter does not support SMBus word data\n");
		return -EOPNOTSUPP;
	}

	/*
	 * client->irq comes from the Device Tree interrupt property.
	 */
	if (client->irq <= 0) {
		dev_err(dev,
			"ALERT/RDY interrupt is missing from Device Tree\n");
		return -EINVAL;
	}

	/*
	 * Allocate the IIO device and private data.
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
	 * Configure top-level IIO device information before setting up the
	 * triggered buffer.
	 */
	indio_dev->name = "rpi_ads1115_iio_buffer";
	indio_dev->info = &rpi_ads1115_iio_buffer_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->channels = rpi_ads1115_iio_buffer_channels;
	indio_dev->num_channels =
		ARRAY_SIZE(rpi_ads1115_iio_buffer_channels);
	indio_dev->available_scan_masks =
		rpi_ads1115_iio_buffer_scan_masks;

	/*
	 * Leave the ADC in a known low-power idle state before registration.
	 */
	mutex_lock(&ads->lock);
	ret = rpi_ads1115_enter_idle(ads);
	mutex_unlock(&ads->lock);

	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to initialize ADS1115 idle state\n");

	/*
	 * Allocate the hardware-backed IIO trigger.
	 *
	 * Example name:
	 *
	 *   1-0048-conversion-ready
	 */
	ads->trigger = devm_iio_trigger_alloc(
		dev,
		"%s-conversion-ready",
		dev_name(dev)
	);

	if (!ads->trigger)
		return -ENOMEM;

	ads->trigger->ops = &rpi_ads1115_trigger_ops;
	iio_trigger_set_drvdata(ads->trigger, indio_dev);

	/*
	 * Request the physical ALERT/RDY IRQ.
	 *
	 * ADS1115 ALERT/RDY is active low, so conversion-ready events are
	 * detected on the falling edge.
	 *
	 * IRQF_NO_AUTOEN keeps the IRQ disabled until the IIO buffer enables
	 * the trigger through set_trigger_state(true).
	 */
	ret = devm_request_irq(
		dev,
		client->irq,
		iio_trigger_generic_data_rdy_poll,
		IRQF_TRIGGER_FALLING | IRQF_NO_AUTOEN,
		dev_name(dev),
		ads->trigger
	);

	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to request ALERT/RDY IRQ\n");

	/*
	 * Register the trigger before attaching it to the IIO device.
	 */
	ret = devm_iio_trigger_register(dev, ads->trigger);
	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to register IIO trigger\n");

	/*
	 * This learning driver always uses its own ALERT/RDY trigger.
	 * User space cannot replace it with another trigger.
	 */
	ret = iio_trigger_set_immutable(indio_dev, ads->trigger);
	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to assign immutable IIO trigger\n");

	/*
	 * Set up the IIO kfifo buffer and poll-function pair.
	 *
	 * Top half:
	 *
	 *   iio_pollfunc_store_time
	 *
	 * Threaded bottom half:
	 *
	 *   rpi_ads1115_trigger_handler
	 */
	ret = devm_iio_triggered_buffer_setup(
		dev,
		indio_dev,
		iio_pollfunc_store_time,
		rpi_ads1115_trigger_handler,
		NULL
	);

	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to set up IIO triggered buffer\n");

	/*
	 * Register the IIO device last.
	 */
	ret = devm_iio_device_register(dev, indio_dev);
	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to register IIO device\n");

	dev_info(dev,
		 "probe done: I2C address=0x%02x, IRQ=%d, "
		 "AIN0, +/-4.096V, %d SPS\n",
		 client->addr,
		 client->irq,
		 ADS1115_SAMPLE_RATE_HZ);

	return 0;
}

/*
 * remove()
 *
 * Main resources are device-managed:
 *
 *   devm_iio_device_alloc()
 *   devm_request_irq()
 *   devm_iio_trigger_alloc()
 *   devm_iio_trigger_register()
 *   devm_iio_triggered_buffer_setup()
 *   devm_iio_device_register()
 *
 * The IIO core disables an active buffer before releasing trigger and IRQ
 * resources.
 */
static void rpi_ads1115_iio_buffer_remove(struct i2c_client *client)
{
	dev_info(&client->dev,
		 "Raspberry Pi ADS1115 IIO buffer driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_ads1115_iio_buffer_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-iio-buffer",
	},
	{
		/* sentinel */
	}
};
MODULE_DEVICE_TABLE(of, rpi_ads1115_iio_buffer_of_match);

/*
 * I2C device ID table.
 *
 * I2C_NAME_SIZE is shorter than the module filename, so this ID uses a
 * compact name. Device Tree binding still uses the full compatible string.
 */
static const struct i2c_device_id rpi_ads1115_iio_buffer_id[] = {
	{
		.name = "rpi_ads1115_buf",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};
MODULE_DEVICE_TABLE(i2c, rpi_ads1115_iio_buffer_id);

/*
 * I2C driver object.
 */
static struct i2c_driver rpi_ads1115_iio_buffer_driver = {
	.driver = {
		.name = "rpi_ads1115_iio_buffer",
		.of_match_table = rpi_ads1115_iio_buffer_of_match,
	},
	.probe = rpi_ads1115_iio_buffer_probe,
	.remove = rpi_ads1115_iio_buffer_remove,
	.id_table = rpi_ads1115_iio_buffer_id,
};

module_i2c_driver(rpi_ads1115_iio_buffer_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION(
	"Raspberry Pi ADS1115 IIO conversion-ready triggered-buffer driver"
);
MODULE_VERSION("1.0");
