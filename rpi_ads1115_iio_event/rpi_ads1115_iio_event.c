// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_ads1115_iio_event.c
 *
 * Raspberry Pi + ADS1115 IIO threshold-event learning driver.
 *
 * Learning goals:
 *
 *   1. Expose ADS1115 AIN0 through the Linux IIO subsystem.
 *   2. Configure the ADS1115 digital comparator in traditional mode.
 *   3. Expose rising and falling threshold controls through standard
 *      IIO event sysfs attributes.
 *   4. Convert the ADS1115 ALERT/RDY output into a GPIO IRQ.
 *   5. Push timestamped threshold events into the IIO event queue.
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
 *   Comparator:
 *
 *       Traditional comparator mode
 *       Active-low ALERT/RDY output
 *       Non-latching operation
 *       Assert after one conversion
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
 * Event model:
 *
 *   AIN0 rises above rising threshold
 *              |
 *              v
 *   ADS1115 comparator asserts ALERT/RDY low
 *              |
 *              v
 *   GPIO23 IRQ
 *              |
 *              v
 *   IIO rising threshold event
 *
 *   AIN0 later falls below falling threshold
 *              |
 *              v
 *   ADS1115 comparator deasserts ALERT/RDY high
 *              |
 *              v
 *   GPIO23 IRQ
 *              |
 *              v
 *   IIO falling threshold event
 *
 * Standard IIO event controls:
 *
 *   /sys/bus/iio/devices/iio:deviceX/events/
 *       in_voltage0_thresh_rising_value
 *       in_voltage0_thresh_rising_en
 *       in_voltage0_thresh_falling_value
 *       in_voltage0_thresh_falling_en
 *
 * Threshold values use raw ADS1115 ADC codes.
 *
 * With the fixed +/-4.096V range:
 *
 *   voltage_mV = raw * 4096 / 32768
 *
 * Examples:
 *
 *   raw 8192  = approximately 1.024V
 *   raw 16384 = approximately 2.048V
 *
 * Scope of this project:
 *
 *   This driver intentionally supports only:
 *
 *       AIN0 single-ended input
 *       Fixed +/-4.096V range
 *       Fixed 128-SPS data rate
 *       Rising threshold event
 *       Falling threshold event
 *
 *   It intentionally does not implement:
 *
 *       IIO triggered buffer
 *       Runtime PM
 *       Multiple channels
 *       Programmable gain
 *       Programmable sample rate
 *       Window-comparator mode
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/bitops.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>

#include <linux/iio/iio.h>
#include <linux/iio/events.h>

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
 * Start one AIN0 single-shot conversion with comparator disabled.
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
 * Single-shot power-down state with comparator disabled.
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
 * Continuous AIN0 conversion with the traditional comparator enabled.
 *
 *   MUX       = AIN0 against GND
 *   PGA       = +/-4.096V
 *   MODE      = continuous conversion
 *   DR        = 128 SPS
 *   COMP_MODE = traditional comparator
 *   COMP_POL  = active low
 *   COMP_LAT  = non-latching
 *   COMP_QUE  = assert after one conversion
 *
 * Result:
 *
 *   0x4280
 */
#define ADS1115_CONFIG_AIN0_CONTINUOUS_EVENT \
	(ADS1115_CONFIG_MUX_AIN0 |              \
	 ADS1115_CONFIG_PGA_4_096V |            \
	 ADS1115_CONFIG_MODE_CONTINUOUS |       \
	 ADS1115_CONFIG_DR_128_SPS |            \
	 ADS1115_CONFIG_COMP_TRADITIONAL |      \
	 ADS1115_CONFIG_COMP_ACTIVE_LOW |       \
	 ADS1115_CONFIG_COMP_NONLATCHING |      \
	 ADS1115_CONFIG_COMP_ASSERT_1)

#define ADS1115_SAMPLE_RATE_HZ              128
#define ADS1115_CONVERSION_DELAY_MS         10

/*
 * Scale:
 *
 *   4096 / 2^15 mV/count
 */
#define ADS1115_SCALE_MV_NUM                4096
#define ADS1115_SCALE_LOG2_DEN              15

#define ADS1115_SINGLE_ENDED_MIN_RAW        0
#define ADS1115_SINGLE_ENDED_MAX_RAW        32767

/*
 * Default hysteresis thresholds.
 *
 *   Falling threshold: approximately 1.024V
 *   Rising threshold:  approximately 2.048V
 */
#define ADS1115_DEFAULT_FALLING_THRESHOLD   8192
#define ADS1115_DEFAULT_RISING_THRESHOLD    16384

/*
 * Private data for one ADS1115 device.
 */
struct rpi_ads1115_iio_event {
	struct device *dev;
	struct i2c_client *client;

	/*
	 * ALERT/RDY GPIO.
	 *
	 * Device Tree marks it GPIO_ACTIVE_LOW:
	 *
	 *   logical 1 = physical low  = comparator asserted
	 *   logical 0 = physical high = comparator released
	 */
	struct gpio_desc *alert_gpiod;
	int irq;

	/*
	 * Protect register access, thresholds, and event state.
	 */
	struct mutex lock;

	u16 rising_threshold;
	u16 falling_threshold;

	bool rising_enabled;
	bool falling_enabled;
};

/*
 * Standard IIO threshold events for AIN0.
 */
static const struct iio_event_spec rpi_ads1115_iio_event_specs[] = {
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_RISING,
		.mask_separate = BIT(IIO_EV_INFO_VALUE) |
				 BIT(IIO_EV_INFO_ENABLE),
	},
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_FALLING,
		.mask_separate = BIT(IIO_EV_INFO_VALUE) |
				 BIT(IIO_EV_INFO_ENABLE),
	},
};

/*
 * One voltage channel:
 *
 *   in_voltage0_raw
 *   in_voltage0_scale
 *   in_voltage_sampling_frequency
 *
 * Event attributes:
 *
 *   events/in_voltage0_thresh_rising_value
 *   events/in_voltage0_thresh_rising_en
 *   events/in_voltage0_thresh_falling_value
 *   events/in_voltage0_thresh_falling_en
 */
static const struct iio_chan_spec rpi_ads1115_iio_event_channels[] = {
	{
		.type = IIO_VOLTAGE,
		.indexed = 1,
		.channel = 0,

		.info_mask_separate =
			BIT(IIO_CHAN_INFO_RAW) |
			BIT(IIO_CHAN_INFO_SCALE),

		.info_mask_shared_by_type =
			BIT(IIO_CHAN_INFO_SAMP_FREQ),

		.event_spec = rpi_ads1115_iio_event_specs,
		.num_event_specs =
			ARRAY_SIZE(rpi_ads1115_iio_event_specs),
	},
};

/*
 * The caller must hold ads->lock.
 */
static bool rpi_ads1115_events_active(
			struct rpi_ads1115_iio_event *ads)
{
	return ads->rising_enabled || ads->falling_enabled;
}

/*
 * Write one ADS1115 16-bit register.
 *
 * ADS1115 register values are big-endian.
 */
static int rpi_ads1115_write_reg(
			struct rpi_ads1115_iio_event *ads,
			u8 reg,
			u16 value)
{
	int ret;

	ret = i2c_smbus_write_word_swapped(
		ads->client,
		reg,
		value
	);

	if (ret < 0)
		dev_err(ads->dev,
			"failed to write register 0x%02x: %d\n",
			reg,
			ret);

	return ret;
}

/*
 * Read the signed conversion register.
 *
 * Small negative values in single-ended mode are clamped to zero.
 */
static int rpi_ads1115_read_conversion(
			struct rpi_ads1115_iio_event *ads,
			s16 *raw)
{
	int ret;
	s16 value;

	ret = i2c_smbus_read_word_swapped(
		ads->client,
		ADS1115_REG_CONVERSION
	);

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
 * Perform one direct AIN0 conversion.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_read_ain0_single(
			struct rpi_ads1115_iio_event *ads,
			s16 *raw)
{
	int ret;

	ret = rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_CONFIG,
		ADS1115_CONFIG_AIN0_SINGLE
	);

	if (ret)
		return ret;

	msleep(ADS1115_CONVERSION_DELAY_MS);

	return rpi_ads1115_read_conversion(ads, raw);
}

/*
 * Disable the comparator and leave ADS1115 in power-down state.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_enter_idle(
			struct rpi_ads1115_iio_event *ads)
{
	return rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_CONFIG,
		ADS1115_CONFIG_AIN0_IDLE
	);
}

/*
 * Program both threshold registers, then start continuous conversion.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_enable_event_mode(
			struct rpi_ads1115_iio_event *ads)
{
	int ret;

	ret = rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_LO_THRESH,
		ads->falling_threshold
	);

	if (ret)
		return ret;

	ret = rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_HI_THRESH,
		ads->rising_threshold
	);

	if (ret)
		return ret;

	return rpi_ads1115_write_reg(
		ads,
		ADS1115_REG_CONFIG,
		ADS1115_CONFIG_AIN0_CONTINUOUS_EVENT
	);
}

/*
 * Apply active or idle hardware mode.
 *
 * The caller must hold ads->lock.
 */
static int rpi_ads1115_apply_event_mode_locked(
			struct rpi_ads1115_iio_event *ads)
{
	if (rpi_ads1115_events_active(ads))
		return rpi_ads1115_enable_event_mode(ads);

	return rpi_ads1115_enter_idle(ads);
}

/*
 * IIO direct read callback.
 */
static int rpi_ads1115_iio_event_read_raw(
			struct iio_dev *indio_dev,
			const struct iio_chan_spec *chan,
			int *val,
			int *val2,
			long mask)
{
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);
	s16 raw;
	int ret;

	if (chan->type != IIO_VOLTAGE ||
	    chan->channel != 0)
		return -EINVAL;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		mutex_lock(&ads->lock);

		/*
		 * Event mode already performs continuous conversions.
		 *
		 * Do not write single-shot configuration here because that
		 * would disable the comparator.
		 */
		if (rpi_ads1115_events_active(ads))
			ret = rpi_ads1115_read_conversion(ads, &raw);
		else
			ret = rpi_ads1115_read_ain0_single(ads, &raw);

		mutex_unlock(&ads->lock);

		if (ret)
			return ret;

		*val = raw;

		return IIO_VAL_INT;

	case IIO_CHAN_INFO_SCALE:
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
 * Read a rising or falling threshold.
 */
static int rpi_ads1115_read_event_value(
			struct iio_dev *indio_dev,
			const struct iio_chan_spec *chan,
			enum iio_event_type type,
			enum iio_event_direction dir,
			enum iio_event_info info,
			int *val,
			int *val2)
{
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);

	if (chan->type != IIO_VOLTAGE ||
	    chan->channel != 0)
		return -EINVAL;

	if (type != IIO_EV_TYPE_THRESH ||
	    info != IIO_EV_INFO_VALUE)
		return -EINVAL;

	mutex_lock(&ads->lock);

	switch (dir) {
	case IIO_EV_DIR_RISING:
		*val = ads->rising_threshold;
		break;

	case IIO_EV_DIR_FALLING:
		*val = ads->falling_threshold;
		break;

	default:
		mutex_unlock(&ads->lock);
		return -EINVAL;
	}

	mutex_unlock(&ads->lock);

	*val2 = 0;

	return IIO_VAL_INT;
}

/*
 * Change a rising or falling threshold.
 *
 * Validation:
 *
 *   0 <= falling threshold < rising threshold <= 32767
 */
static int rpi_ads1115_write_event_value(
			struct iio_dev *indio_dev,
			const struct iio_chan_spec *chan,
			enum iio_event_type type,
			enum iio_event_direction dir,
			enum iio_event_info info,
			int val,
			int val2)
{
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);
	u16 old_value;
	int ret = 0;

	if (chan->type != IIO_VOLTAGE ||
	    chan->channel != 0)
		return -EINVAL;

	if (type != IIO_EV_TYPE_THRESH ||
	    info != IIO_EV_INFO_VALUE)
		return -EINVAL;

	if (val2 != 0)
		return -EINVAL;

	if (val < ADS1115_SINGLE_ENDED_MIN_RAW ||
	    val > ADS1115_SINGLE_ENDED_MAX_RAW)
		return -ERANGE;

	mutex_lock(&ads->lock);

	switch (dir) {
	case IIO_EV_DIR_RISING:
		/*
		 * Rising threshold must remain above the falling threshold.
		 */
		if (val <= ads->falling_threshold) {
			ret = -EINVAL;
			break;
		}

		old_value = ads->rising_threshold;
		ads->rising_threshold = val;

		/*
		 * If comparator mode is already active, update hardware
		 * immediately.
		 */
		if (rpi_ads1115_events_active(ads)) {
			ret = rpi_ads1115_write_reg(
				ads,
				ADS1115_REG_HI_THRESH,
				ads->rising_threshold
			);

			if (ret)
				ads->rising_threshold = old_value;
		}
		break;

	case IIO_EV_DIR_FALLING:
		/*
		 * Falling threshold must remain below the rising threshold.
		 */
		if (val >= ads->rising_threshold) {
			ret = -EINVAL;
			break;
		}

		old_value = ads->falling_threshold;
		ads->falling_threshold = val;

		if (rpi_ads1115_events_active(ads)) {
			ret = rpi_ads1115_write_reg(
				ads,
				ADS1115_REG_LO_THRESH,
				ads->falling_threshold
			);

			if (ret)
				ads->falling_threshold = old_value;
		}
		break;

	default:
		ret = -EINVAL;
		break;
	}

	mutex_unlock(&ads->lock);

	return ret;
}

/*
 * Read the enable state of one event direction.
 */
static int rpi_ads1115_read_event_config(
			struct iio_dev *indio_dev,
			const struct iio_chan_spec *chan,
			enum iio_event_type type,
			enum iio_event_direction dir)
{
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);
	bool enabled;

	if (chan->type != IIO_VOLTAGE ||
	    chan->channel != 0)
		return -EINVAL;

	if (type != IIO_EV_TYPE_THRESH)
		return -EINVAL;

	mutex_lock(&ads->lock);

	switch (dir) {
	case IIO_EV_DIR_RISING:
		enabled = ads->rising_enabled;
		break;

	case IIO_EV_DIR_FALLING:
		enabled = ads->falling_enabled;
		break;

	default:
		mutex_unlock(&ads->lock);
		return -EINVAL;
	}

	mutex_unlock(&ads->lock);

	return enabled ? 1 : 0;
}

/*
 * Enable or disable one event direction.
 *
 * ADS1115 uses the two threshold registers as one hysteresis pair.
 *
 * Hardware comparator mode remains active while either direction is
 * enabled. The IRQ handler only pushes directions enabled by user space.
 */
static int rpi_ads1115_write_event_config(
			struct iio_dev *indio_dev,
			const struct iio_chan_spec *chan,
			enum iio_event_type type,
			enum iio_event_direction dir,
			bool state)
{
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);
	bool old_rising_enabled;
	bool old_falling_enabled;
	bool old_active;
	bool new_active;
	bool enable = !!state;
	int ret = 0;

	if (chan->type != IIO_VOLTAGE ||
	    chan->channel != 0)
		return -EINVAL;

	if (type != IIO_EV_TYPE_THRESH)
		return -EINVAL;

	mutex_lock(&ads->lock);

	old_rising_enabled = ads->rising_enabled;
	old_falling_enabled = ads->falling_enabled;

	old_active =
		old_rising_enabled || old_falling_enabled;

	switch (dir) {
	case IIO_EV_DIR_RISING:
		if (ads->rising_enabled == enable) {
			mutex_unlock(&ads->lock);
			return 0;
		}

		ads->rising_enabled = enable;
		break;

	case IIO_EV_DIR_FALLING:
		if (ads->falling_enabled == enable) {
			mutex_unlock(&ads->lock);
			return 0;
		}

		ads->falling_enabled = enable;
		break;

	default:
		mutex_unlock(&ads->lock);
		return -EINVAL;
	}

	new_active = rpi_ads1115_events_active(ads);

	/*
	 * Only switch hardware mode when changing between:
	 *
	 *   no event enabled
	 *
	 * And:
	 *
	 *   at least one event enabled
	 *
	 * Enabling the second software direction does not need to restart
	 * the comparator.
	 */
	if (old_active != new_active)
		ret = rpi_ads1115_apply_event_mode_locked(ads);

	if (ret) {
		ads->rising_enabled = old_rising_enabled;
		ads->falling_enabled = old_falling_enabled;
	}

	mutex_unlock(&ads->lock);

	return ret;
}

static const struct iio_info rpi_ads1115_iio_event_info = {
	.read_raw = rpi_ads1115_iio_event_read_raw,

	.read_event_value =
		rpi_ads1115_read_event_value,

	.write_event_value =
		rpi_ads1115_write_event_value,

	.read_event_config =
		rpi_ads1115_read_event_config,

	.write_event_config =
		rpi_ads1115_write_event_config,
};

/*
 * Threaded ALERT/RDY IRQ handler.
 *
 * GPIO_ACTIVE_LOW means:
 *
 *   asserted == 1
 *       Physical ALERT/RDY is low.
 *       AIN0 crossed above high threshold.
 *
 *   asserted == 0
 *       Physical ALERT/RDY is high.
 *       AIN0 crossed below low threshold.
 */
static irqreturn_t rpi_ads1115_event_irq_thread(
			int irq,
			void *private)
{
	struct iio_dev *indio_dev = private;
	struct rpi_ads1115_iio_event *ads = iio_priv(indio_dev);
	enum iio_event_direction dir;
	bool enabled;
	int asserted;

	asserted =
		gpiod_get_value_cansleep(ads->alert_gpiod);

	if (asserted < 0) {
		dev_err_ratelimited(
			ads->dev,
			"failed to read ALERT/RDY GPIO: %d\n",
			asserted
		);

		return IRQ_HANDLED;
	}

	if (asserted)
		dir = IIO_EV_DIR_RISING;
	else
		dir = IIO_EV_DIR_FALLING;

	mutex_lock(&ads->lock);

	if (dir == IIO_EV_DIR_RISING)
		enabled = ads->rising_enabled;
	else
		enabled = ads->falling_enabled;

	mutex_unlock(&ads->lock);

	/*
	 * Hardware comparator may still produce both transitions.
	 *
	 * Only push the direction enabled through IIO sysfs.
	 */
	if (!enabled)
		return IRQ_HANDLED;

	iio_push_event(
		indio_dev,
		IIO_UNMOD_EVENT_CODE(
			IIO_VOLTAGE,
			0,
			IIO_EV_TYPE_THRESH,
			dir
		),
		iio_get_time_ns(indio_dev)
	);

	return IRQ_HANDLED;
}

/*
 * Probe flow:
 *
 *   1. Check SMBus word-data capability.
 *   2. Allocate IIO device and private data.
 *   3. Obtain ALERT/RDY GPIO.
 *   4. Convert GPIO to IRQ.
 *   5. Initialize thresholds and idle state.
 *   6. Request both-edge threaded IRQ.
 *   7. Register the IIO device.
 */
static int rpi_ads1115_iio_event_probe(
			struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct rpi_ads1115_iio_event *ads;
	int ret;

	dev_info(
		dev,
		"Raspberry Pi ADS1115 IIO event driver probe start\n"
	);

	if (!i2c_check_functionality(
			client->adapter,
			I2C_FUNC_SMBUS_WORD_DATA)) {
		dev_err(
			dev,
			"I2C adapter does not support SMBus word data\n"
		);

		return -EOPNOTSUPP;
	}

	indio_dev =
		devm_iio_device_alloc(dev, sizeof(*ads));

	if (!indio_dev)
		return -ENOMEM;

	ads = iio_priv(indio_dev);

	ads->dev = dev;
	ads->client = client;

	mutex_init(&ads->lock);

	ads->falling_threshold =
		ADS1115_DEFAULT_FALLING_THRESHOLD;

	ads->rising_threshold =
		ADS1115_DEFAULT_RISING_THRESHOLD;

	i2c_set_clientdata(client, indio_dev);

	/*
	 * Driver connection name:
	 *
	 *   "alert"
	 *
	 * Device Tree property:
	 *
	 *   alert-gpios
	 */
	ads->alert_gpiod =
		devm_gpiod_get(dev, "alert", GPIOD_IN);

	if (IS_ERR(ads->alert_gpiod))
		return dev_err_probe(
			dev,
			PTR_ERR(ads->alert_gpiod),
			"failed to get ALERT/RDY GPIO\n"
		);

	ads->irq = gpiod_to_irq(ads->alert_gpiod);

	if (ads->irq < 0)
		return dev_err_probe(
			dev,
			ads->irq,
			"failed to convert ALERT/RDY GPIO to IRQ\n"
		);

	indio_dev->name =
		"rpi_ads1115_iio_event";

	indio_dev->info =
		&rpi_ads1115_iio_event_info;

	indio_dev->modes =
		INDIO_DIRECT_MODE;

	indio_dev->channels =
		rpi_ads1115_iio_event_channels;

	indio_dev->num_channels =
		ARRAY_SIZE(rpi_ads1115_iio_event_channels);

	/*
	 * Do not start continuous conversion until an event is enabled.
	 */
	mutex_lock(&ads->lock);

	ret = rpi_ads1115_enter_idle(ads);

	mutex_unlock(&ads->lock);

	if (ret)
		return dev_err_probe(
			dev,
			ret,
			"failed to initialize ADS1115 idle state\n"
		);

	/*
	 * Physical GPIO edges:
	 *
	 *   falling:
	 *       comparator asserted
	 *       IIO rising threshold
	 *
	 *   rising:
	 *       comparator released
	 *       IIO falling threshold
	 */
	ret = devm_request_threaded_irq(
		dev,
		ads->irq,
		NULL,
		rpi_ads1115_event_irq_thread,
		IRQF_TRIGGER_RISING |
		IRQF_TRIGGER_FALLING |
		IRQF_ONESHOT,
		dev_name(dev),
		indio_dev
	);

	if (ret)
		return dev_err_probe(
			dev,
			ret,
			"failed to request ALERT/RDY IRQ\n"
		);

	ret = devm_iio_device_register(
		dev,
		indio_dev
	);

	if (ret)
		return dev_err_probe(
			dev,
			ret,
			"failed to register IIO device\n"
		);

	dev_info(
		dev,
		"probe done: address=0x%02x, IRQ=%d, "
		"falling threshold=%u, rising threshold=%u\n",
		client->addr,
		ads->irq,
		ads->falling_threshold,
		ads->rising_threshold
	);

	return 0;
}

/*
 * Disable comparator operation before releasing resources.
 */
static void rpi_ads1115_iio_event_remove(
			struct i2c_client *client)
{
	struct iio_dev *indio_dev =
		i2c_get_clientdata(client);

	struct rpi_ads1115_iio_event *ads =
		iio_priv(indio_dev);

	/*
	 * Stop new ALERT/RDY callbacks before changing comparator state.
	 */
	disable_irq(ads->irq);

	mutex_lock(&ads->lock);

	ads->rising_enabled = false;
	ads->falling_enabled = false;

	if (rpi_ads1115_enter_idle(ads))
		dev_warn(
			ads->dev,
			"failed to place ADS1115 in idle state during removal\n"
		);

	mutex_unlock(&ads->lock);

	dev_info(
		&client->dev,
		"Raspberry Pi ADS1115 IIO event driver removed\n"
	);
}

static const struct of_device_id
rpi_ads1115_iio_event_of_match[] = {
	{
		.compatible = "zale,rpi-ads1115-iio-event",
	},
	{
		/* sentinel */
	}
};
MODULE_DEVICE_TABLE(
	of,
	rpi_ads1115_iio_event_of_match
);

static const struct i2c_device_id
rpi_ads1115_iio_event_id[] = {
	{
		.name = "rpi_ads1115_evt",
		.driver_data = 0,
	},
	{
		/* sentinel */
	}
};
MODULE_DEVICE_TABLE(
	i2c,
	rpi_ads1115_iio_event_id
);

static struct i2c_driver
rpi_ads1115_iio_event_driver = {
	.driver = {
		.name = "rpi_ads1115_iio_event",
		.of_match_table =
			rpi_ads1115_iio_event_of_match,
	},

	.probe = rpi_ads1115_iio_event_probe,
	.remove = rpi_ads1115_iio_event_remove,
	.id_table = rpi_ads1115_iio_event_id,
};

module_i2c_driver(
	rpi_ads1115_iio_event_driver
);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION(
	"Raspberry Pi ADS1115 IIO rising and falling threshold-event driver"
);
MODULE_VERSION("1.0");
