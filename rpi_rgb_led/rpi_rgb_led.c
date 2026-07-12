// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_rgb_led.c
 *
 * Raspberry Pi RGB LED Linux driver example
 *
 * Hardware assumption:
 *
 *   RGB LED module:
 *
 *       R  -> GPIO17 / physical pin 11
 *       G  -> GPIO27 / physical pin 13
 *       B  -> GPIO22 / physical pin 15
 *       -  -> GND
 *
 * This driver demonstrates:
 *
 *   1. Platform driver
 *   2. Device Tree matching by compatible string
 *   3. GPIO descriptor API
 *   4. LED subsystem
 *   5. sysfs control via /sys/class/leds/
 *
 * After loading the overlay and this driver, you should see:
 *
 *   /sys/class/leds/rpi_rgb:red/brightness
 *   /sys/class/leds/rpi_rgb:green/brightness
 *   /sys/class/leds/rpi_rgb:blue/brightness
 *
 * Example:
 *
 *   echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
 *   echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/leds.h>
#include <linux/slab.h>

/*
 * One RGB LED is actually three LEDs:
 *
 *   red
 *   green
 *   blue
 *
 * Each color is controlled by one GPIO.
 */
struct rpi_rgb_led_channel {
	/*
	 * GPIO descriptor.
	 *
	 * This is not an old-style GPIO number.
	 * It is a kernel object returned by devm_gpiod_get().
	 */
	struct gpio_desc *gpiod;

	/*
	 * LED subsystem object.
	 *
	 * After registration, Linux LED core creates:
	 *
	 *   /sys/class/leds/<name>/
	 */
	struct led_classdev cdev;
};

/*
 * Private data for the whole RGB LED device.
 *
 * This driver controls three LED channels:
 *
 *   channel[0] = red
 *   channel[1] = green
 *   channel[2] = blue
 */
struct rpi_rgb_led {
	struct device *dev;
	struct rpi_rgb_led_channel channels[3];
};

/*
 * Configuration table.
 *
 * gpio_name:
 *   Used by devm_gpiod_get(dev, gpio_name, ...)
 *
 *   If gpio_name is "red", the Device Tree property must be:
 *
 *       red-gpios = <...>;
 *
 * led_name:
 *   The name shown in /sys/class/leds/
 */
struct rpi_rgb_led_config {
	const char *gpio_name;
	const char *led_name;
};

static const struct rpi_rgb_led_config rpi_rgb_led_configs[] = {
	{
		.gpio_name = "red",
		.led_name = "rpi_rgb:red",
	},
	{
		.gpio_name = "green",
		.led_name = "rpi_rgb:green",
	},
	{
		.gpio_name = "blue",
		.led_name = "rpi_rgb:blue",
	},
};

/*
 * LED brightness callback.
 *
 * This function is called when user space writes:
 *
 *   echo 1 > /sys/class/leds/rpi_rgb:red/brightness
 *   echo 0 > /sys/class/leds/rpi_rgb:red/brightness
 *
 * Because this driver is GPIO based, we only support:
 *
 *   0 = off
 *   1 = on
 *
 * The LED subsystem passes brightness as enum led_brightness.
 */
static int rpi_rgb_led_set_brightness(struct led_classdev *cdev,
				      enum led_brightness brightness)
{
	struct rpi_rgb_led_channel *channel;

	/*
	 * container_of() is a very common Linux kernel macro.
	 *
	 * We only receive a pointer to led_classdev.
	 * But led_classdev is embedded inside struct rpi_rgb_led_channel.
	 *
	 * container_of() gives us the parent structure address.
	 */
	channel = container_of(cdev, struct rpi_rgb_led_channel, cdev);

	/*
	 * gpiod_set_value_cansleep() sets the GPIO logical value.
	 *
	 * Logical value means:
	 *
	 *   If Device Tree says GPIO_ACTIVE_HIGH:
	 *       logical 1 -> physical high
	 *       logical 0 -> physical low
	 *
	 *   If Device Tree says GPIO_ACTIVE_LOW:
	 *       logical 1 -> physical low
	 *       logical 0 -> physical high
	 *
	 * This is why the driver does not need to know whether the LED is
	 * common-cathode or common-anode. Device Tree handles that.
	 */
	gpiod_set_value_cansleep(channel->gpiod, brightness ? 1 : 0);

	return 0;
}

/*
 * probe()
 *
 * Called when the kernel finds a Device Tree node whose compatible string
 * matches this driver.
 *
 * In our overlay:
 *
 *   compatible = "zale,rpi-rgb-led";
 *
 * In this driver:
 *
 *   .compatible = "zale,rpi-rgb-led"
 *
 * When both match, probe() runs.
 */
static int rpi_rgb_led_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_rgb_led *rgb;
	int i;
	int ret;

	dev_info(dev, "Raspberry Pi RGB LED driver probe start\n");

	/*
	 * Allocate private driver data.
	 *
	 * devm_kzalloc() is device-managed memory allocation.
	 * The memory is automatically released when the device is removed.
	 */
	rgb = devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
	if (!rgb)
		return -ENOMEM;

	rgb->dev = dev;

	/*
	 * Save private data into platform device.
	 * Later, remove() or other functions can get it back.
	 */
	platform_set_drvdata(pdev, rgb);

	/*
	 * Register three LED channels:
	 *
	 *   red
	 *   green
	 *   blue
	 */
	for (i = 0; i < ARRAY_SIZE(rpi_rgb_led_configs); i++) {
		struct rpi_rgb_led_channel *channel = &rgb->channels[i];
		const struct rpi_rgb_led_config *config = &rpi_rgb_led_configs[i];

		/*
		 * Get GPIO from Device Tree.
		 *
		 * If config->gpio_name is "red", this function searches for:
		 *
		 *   red-gpios
		 *
		 * in the Device Tree node.
		 *
		 * GPIOD_OUT_LOW means:
		 *
		 *   Configure the GPIO as output.
		 *   Initial logical value is 0.
		 *   Therefore LED is off initially.
		 */
		channel->gpiod = devm_gpiod_get(dev,
						config->gpio_name,
						GPIOD_OUT_LOW);
		if (IS_ERR(channel->gpiod)) {
			ret = PTR_ERR(channel->gpiod);
			dev_err(dev, "failed to get %s-gpios: %d\n",
				config->gpio_name, ret);
			return ret;
		}

		/*
		 * Fill LED class device information.
		 */
		channel->cdev.name = config->led_name;

		/*
		 * This example only supports on/off.
		 *
		 * So brightness range is:
		 *
		 *   0 = off
		 *   1 = on
		 */
		channel->cdev.max_brightness = 1;

		/*
		 * Use brightness_set_blocking because GPIO operations may sleep.
		 */
		channel->cdev.brightness_set_blocking =
			rpi_rgb_led_set_brightness;

		/*
		 * Make LED turn off during suspend and restore during resume.
		 * This is optional, but it is a common LED driver setting.
		 */
		channel->cdev.flags = LED_CORE_SUSPENDRESUME;

		/*
		 * Register this LED channel to Linux LED subsystem.
		 *
		 * After this succeeds, sysfs node appears:
		 *
		 *   /sys/class/leds/rpi_rgb:red/
		 */
		ret = devm_led_classdev_register(dev, &channel->cdev);
		if (ret) {
			dev_err(dev, "failed to register LED %s: %d\n",
				config->led_name, ret);
			return ret;
		}

		dev_info(dev, "registered LED: %s\n", config->led_name);
	}

	dev_info(dev, "Raspberry Pi RGB LED driver probe done\n");

	return 0;
}

/*
 * remove()
 *
 * Because this driver uses devm_* APIs, most resources are automatically
 * released by the kernel.
 */
static void rpi_rgb_led_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_info(dev, "Raspberry Pi RGB LED driver removed\n");
}

/*
 * Device Tree match table.
 *
 * This must match the compatible string in rpi-rgb-led-overlay.dts.
 */
static const struct of_device_id rpi_rgb_led_of_match[] = {
	{
		.compatible = "zale,rpi-rgb-led",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_rgb_led_of_match);

/*
 * Platform driver structure.
 */
static struct platform_driver rpi_rgb_led_driver = {
	.probe = rpi_rgb_led_probe,
	.remove = rpi_rgb_led_remove,
	.driver = {
		.name = "rpi_rgb_led",
		.of_match_table = rpi_rgb_led_of_match,
	},
};

/*
 * module_platform_driver() expands to module_init() and module_exit().
 */
module_platform_driver(rpi_rgb_led_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi RGB LED platform driver using GPIO descriptor and LED subsystem");
