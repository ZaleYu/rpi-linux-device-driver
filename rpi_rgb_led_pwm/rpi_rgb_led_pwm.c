
// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_rgb_led_pwm.c
 *
 * Raspberry Pi 5 RGB LED driver using the Linux PWM and LED subsystems.
 *
 * Learning goals:
 *
 *   1. Obtain PWM consumer channels from Device Tree.
 *   2. Convert LED brightness values into PWM duty cycles.
 *   3. Apply period, duty cycle, polarity, and enable state atomically.
 *   4. Register one LED class device for each RGB color channel.
 *   5. Disable PWM outputs safely during suspend, removal, and failures.
 *
 * Hardware connection for a common-cathode RGB LED module:
 *
 *   Red pin     -> GPIO12 / physical pin 32 / RP1 PWM0 channel 0
 *   Green pin   -> GPIO13 / physical pin 33 / RP1 PWM0 channel 1
 *   Blue pin    -> GPIO18 / physical pin 12 / RP1 PWM0 channel 2
 *   Common pin  -> GND
 *
 * Important:
 *
 *   The RGB module must include a suitable current-limiting resistor for
 *   every color channel. A bare RGB LED requires external resistors.
 *
 * User-space interface:
 *
 *   /sys/class/leds/rpi_rgb_pwm:red/brightness
 *   /sys/class/leds/rpi_rgb_pwm:green/brightness
 *   /sys/class/leds/rpi_rgb_pwm:blue/brightness
 *
 * Brightness range:
 *
 *   0   = off
 *   255 = maximum configured brightness
 *
 * Example:
 *
 *   echo 64  | sudo tee /sys/class/leds/rpi_rgb_pwm:red/brightness
 *   echo 128 | sudo tee /sys/class/leds/rpi_rgb_pwm:green/brightness
 *   echo 255 | sudo tee /sys/class/leds/rpi_rgb_pwm:blue/brightness
 *
 * PWM flow:
 *
 *   LED brightness 0..255
 *              |
 *              v
 *   pwm_set_relative_duty_cycle()
 *              |
 *              v
 *   PWM duty cycle 0..period
 *              |
 *              v
 *   pwm_apply_might_sleep()
 *              |
 *              v
 *   RP1 PWM output on GPIO12 / GPIO13 / GPIO18
 *
 * Scope of this project:
 *
 *   This project intentionally exposes three independent LED class devices.
 *   It does not implement the Linux multicolor LED subsystem, color mixing,
 *   breathing animation, timers, workqueues, or rotary-encoder control.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/pwm.h>
#include <linux/leds.h>
#include <linux/mutex.h>
#include <linux/slab.h>

#define RPI_RGB_LED_PWM_CHANNELS     3
#define RPI_RGB_LED_MAX_BRIGHTNESS   255

/*
 * Static configuration for one RGB color channel.
 *
 * pwm_name:
 *
 *   Passed to devm_pwm_get().
 *
 *   For example, "red" maps to the entry named "red" in pwm-names.
 *
 * led_name:
 *
 *   Name exported through /sys/class/leds/.
 */
struct rpi_rgb_led_pwm_config {
	const char *pwm_name;
	const char *led_name;
};

static const struct rpi_rgb_led_pwm_config rpi_rgb_led_pwm_configs[] = {
	{
		.pwm_name = "red",
		.led_name = "rpi_rgb_pwm:red",
	},
	{
		.pwm_name = "green",
		.led_name = "rpi_rgb_pwm:green",
	},
	{
		.pwm_name = "blue",
		.led_name = "rpi_rgb_pwm:blue",
	},
};

/*
 * Runtime state for one PWM-controlled LED channel.
 */
struct rpi_rgb_led_pwm_channel {
	struct device *dev;
	struct pwm_device *pwm;
	struct pwm_state state;
	struct led_classdev cdev;
	struct mutex lock;
	const char *pwm_name;
};

/*
 * Private data for the complete RGB LED device.
 */
struct rpi_rgb_led_pwm {
	struct device *dev;
	struct rpi_rgb_led_pwm_channel channels[RPI_RGB_LED_PWM_CHANNELS];
};

/*
 * rpi_rgb_led_pwm_apply_brightness()
 *
 * Convert one LED subsystem brightness value into a PWM duty cycle.
 *
 * Runtime behavior:
 *
 *   brightness = 0
 *       -> duty cycle = 0%
 *
 *   brightness = 128
 *       -> duty cycle is approximately 50%
 *
 *   brightness = 255
 *       -> duty cycle = 100%
 *
 * Why keep PWM enabled when brightness is zero?
 *
 *   The generic PWM API does not guarantee the electrical output level of
 *   every PWM controller while the PWM is disabled. Keeping the PWM enabled
 *   with a zero duty cycle gives the LED an explicit inactive waveform.
 *
 * During LED-core suspend, LED_SUSPENDED is set. In that case the PWM is
 * disabled so the PWM controller is allowed to participate in system
 * suspend.
 */
static int rpi_rgb_led_pwm_apply_brightness(
			struct led_classdev *cdev,
			enum led_brightness brightness)
{
	struct rpi_rgb_led_pwm_channel *channel;
	bool suspended;
	int ret;

	channel = container_of(cdev,
			       struct rpi_rgb_led_pwm_channel,
			       cdev);

	mutex_lock(&channel->lock);

	/*
	 * Convert brightness/max_brightness into duty_cycle/period.
	 *
	 * The helper performs the required 64-bit calculation and rounding.
	 */
	ret = pwm_set_relative_duty_cycle(
		&channel->state,
		brightness,
		cdev->max_brightness
	);
	if (ret)
		goto out_unlock;

	suspended = !!(cdev->flags & LED_SUSPENDED);

	/*
	 * Normal runtime:
	 *
	 *   Keep the PWM enabled, including at zero brightness.
	 *
	 * System suspend:
	 *
	 *   Disable the PWM channel.
	 */
	channel->state.enabled = !suspended;

	ret = pwm_apply_might_sleep(channel->pwm,
				    &channel->state);
	if (ret)
		dev_err(channel->dev,
			"failed to apply %s PWM brightness %u: %d\n",
			channel->pwm_name,
			brightness,
			ret);

out_unlock:
	mutex_unlock(&channel->lock);

	return ret;
}

/*
 * rpi_rgb_led_pwm_disable_all()
 *
 * Device-managed cleanup action.
 *
 * This action runs after LED class devices are unregistered but before the
 * device-managed PWM references are released.
 */
static void rpi_rgb_led_pwm_disable_all(void *data)
{
	struct rpi_rgb_led_pwm *rgb = data;
	int i;

	for (i = 0; i < RPI_RGB_LED_PWM_CHANNELS; i++) {
		struct rpi_rgb_led_pwm_channel *channel =
			&rgb->channels[i];
		int ret;

		if (!channel->pwm)
			continue;

		mutex_lock(&channel->lock);

		channel->state.duty_cycle = 0;
		channel->state.enabled = false;

		ret = pwm_apply_might_sleep(channel->pwm,
					    &channel->state);
		if (ret)
			dev_warn(rgb->dev,
				 "failed to disable %s PWM during cleanup: %d\n",
				 channel->pwm_name,
				 ret);

		mutex_unlock(&channel->lock);
	}
}

/*
 * rpi_rgb_led_pwm_probe()
 *
 * Initialization flow:
 *
 *   1. Allocate private data.
 *   2. Obtain red, green, and blue PWM consumer channels.
 *   3. Initialize every channel from its Device Tree PWM arguments.
 *   4. Place all channels into a disabled and zero-duty state.
 *   5. Register cleanup that disables all PWM outputs.
 *   6. Register three LED class devices.
 *   7. Apply zero brightness to each LED.
 */
static int rpi_rgb_led_pwm_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_rgb_led_pwm *rgb;
	int i;
	int ret;

	dev_info(dev,
		 "Raspberry Pi RGB LED PWM driver probe start\n");

	rgb = devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
	if (!rgb)
		return -ENOMEM;

	rgb->dev = dev;
	platform_set_drvdata(pdev, rgb);

	/*
	 * First obtain and initialize all PWM channels.
	 *
	 * Device Tree mapping:
	 *
	 *   pwm-names = "red", "green", "blue";
	 *
	 *   devm_pwm_get(dev, "red")
	 *       -> first PWM specifier
	 *
	 *   devm_pwm_get(dev, "green")
	 *       -> second PWM specifier
	 *
	 *   devm_pwm_get(dev, "blue")
	 *       -> third PWM specifier
	 */
	for (i = 0; i < RPI_RGB_LED_PWM_CHANNELS; i++) {
		struct rpi_rgb_led_pwm_channel *channel =
			&rgb->channels[i];
		const struct rpi_rgb_led_pwm_config *config =
			&rpi_rgb_led_pwm_configs[i];

		channel->dev = dev;
		channel->pwm_name = config->pwm_name;
		mutex_init(&channel->lock);

		channel->pwm = devm_pwm_get(dev, config->pwm_name);
		if (IS_ERR(channel->pwm))
			return dev_err_probe(
				dev,
				PTR_ERR(channel->pwm),
				"failed to get %s PWM\n",
				config->pwm_name
			);

		/*
		 * pwm_init_state() copies the reference period and polarity from
		 * the Device Tree PWM specifier.
		 */
		pwm_init_state(channel->pwm, &channel->state);

		if (!channel->state.period) {
			dev_err(dev,
				"%s PWM has no valid period\n",
				config->pwm_name);
			return -EINVAL;
		}

		/*
		 * Start from an electrically quiet state while probe continues.
		 */
		channel->state.duty_cycle = 0;
		channel->state.enabled = false;

		ret = pwm_apply_might_sleep(channel->pwm,
					    &channel->state);
		if (ret)
			return dev_err_probe(
				dev,
				ret,
				"failed to initialize %s PWM\n",
				config->pwm_name
			);

		dev_info(dev,
			 "%s PWM acquired: period=%llu ns, polarity=%s\n",
			 config->pwm_name,
			 (unsigned long long)channel->state.period,
			 channel->state.polarity == PWM_POLARITY_NORMAL ?
				"normal" : "inversed");
	}

	/*
	 * Cleanup ordering:
	 *
	 *   LED class devices are registered after this action.
	 *
	 * Device-managed cleanup runs in reverse order:
	 *
	 *   1. LED class devices are unregistered.
	 *   2. This action disables all PWM outputs.
	 *   3. PWM consumer references are released.
	 */
	ret = devm_add_action_or_reset(dev,
				       rpi_rgb_led_pwm_disable_all,
				       rgb);
	if (ret)
		return dev_err_probe(dev,
				     ret,
				     "failed to register PWM cleanup\n");

	/*
	 * Register one LED class device for each PWM channel.
	 */
	for (i = 0; i < RPI_RGB_LED_PWM_CHANNELS; i++) {
		struct rpi_rgb_led_pwm_channel *channel =
			&rgb->channels[i];
		const struct rpi_rgb_led_pwm_config *config =
			&rpi_rgb_led_pwm_configs[i];

		channel->cdev.name = config->led_name;
		channel->cdev.max_brightness =
			RPI_RGB_LED_MAX_BRIGHTNESS;
		channel->cdev.brightness = LED_OFF;
		channel->cdev.brightness_set_blocking =
			rpi_rgb_led_pwm_apply_brightness;

		/*
		 * LED core turns the channel off for system suspend and restores
		 * its previous brightness after resume.
		 */
		channel->cdev.flags = LED_CORE_SUSPENDRESUME;

		ret = devm_led_classdev_register(dev, &channel->cdev);
		if (ret)
			return dev_err_probe(
				dev,
				ret,
				"failed to register LED %s\n",
				config->led_name
			);

		/*
		 * Explicitly apply LED_OFF after registration.
		 *
		 * At runtime this means:
		 *
		 *   enabled = true
		 *   duty_cycle = 0
		 */
		ret = rpi_rgb_led_pwm_apply_brightness(
			&channel->cdev,
			LED_OFF
		);
		if (ret)
			return ret;

		dev_info(dev,
			 "registered PWM LED: %s\n",
			 config->led_name);
	}

	dev_info(dev,
		 "Raspberry Pi RGB LED PWM driver probe done\n");

	return 0;
}

/*
 * remove()
 *
 * Device-managed cleanup unregisters the LED class devices, disables all
 * PWM outputs, and releases all PWM consumer references.
 */
static void rpi_rgb_led_pwm_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev,
		 "Raspberry Pi RGB LED PWM driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_rgb_led_pwm_of_match[] = {
	{
		.compatible = "zale,rpi-rgb-led-pwm",
	},
	{
		/* sentinel */
	}
};
MODULE_DEVICE_TABLE(of, rpi_rgb_led_pwm_of_match);

/*
 * Platform driver object.
 */
static struct platform_driver rpi_rgb_led_pwm_driver = {
	.probe = rpi_rgb_led_pwm_probe,
	.remove = rpi_rgb_led_pwm_remove,
	.driver = {
		.name = "rpi_rgb_led_pwm",
		.of_match_table = rpi_rgb_led_pwm_of_match,
	},
};

module_platform_driver(rpi_rgb_led_pwm_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION(
	"Raspberry Pi 5 RGB LED driver using PWM and LED subsystems"
);
MODULE_VERSION("1.0");
