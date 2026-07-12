// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_button_input.c
 *
 * Raspberry Pi GPIO button input driver example.
 *
 * Hardware connection:
 *
 *   HW-483 Button module:
 *
 *       S / OUT  -> GPIO23 / physical pin 16
 *       + / VCC  -> 3.3V   / physical pin 17
 *       - / GND  -> GND    / physical pin 20
 *
 * This driver demonstrates:
 *
 *   1. Platform driver
 *   2. Device Tree matching
 *   3. GPIO descriptor API
 *   4. GPIO to IRQ
 *   5. Threaded IRQ handler
 *   6. Linux input subsystem
 *
 * After loading overlay and driver, user space can observe button events from:
 *
 *   /dev/input/eventX
 *
 * Test tool:
 *
 *   sudo apt install evtest
 *   sudo evtest
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/input.h>
#include <linux/slab.h>

/*
 * Private data for this button driver.
 *
 * One driver instance controls one GPIO button.
 */
struct rpi_button {
	struct device *dev;

	/*
	 * GPIO descriptor for the button.
	 *
	 * This is returned by devm_gpiod_get().
	 * It is not the old integer GPIO number.
	 */
	struct gpio_desc *button_gpiod;

	/*
	 * IRQ number converted from GPIO.
	 */
	int irq;

	/*
	 * Linux input device.
	 *
	 * After input_register_device() succeeds, Linux creates
	 * an input event device, usually:
	 *
	 *   /dev/input/eventX
	 */
	struct input_dev *input;
};

/*
 * Threaded IRQ handler.
 *
 * This function is called when the button GPIO changes state.
 *
 * We use a threaded IRQ handler because:
 *
 *   gpiod_get_value_cansleep()
 *
 * may sleep on some GPIO controllers.
 *
 * In a hard IRQ handler, sleeping is not allowed.
 * In a threaded IRQ handler, sleeping is allowed.
 */
static irqreturn_t rpi_button_irq_thread(int irq, void *data)
{
	struct rpi_button *button = data;
	int pressed;

	/*
	 * Get logical GPIO value.
	 *
	 * Important:
	 *
	 *   gpiod_get_value_cansleep() returns logical value.
	 *
	 * If Device Tree says GPIO_ACTIVE_LOW:
	 *
	 *   physical low  -> logical 1
	 *   physical high -> logical 0
	 *
	 * That means the driver can simply treat:
	 *
	 *   1 = pressed
	 *   0 = released
	 */
	pressed = gpiod_get_value_cansleep(button->button_gpiod);
	if (pressed < 0) {
		dev_err(button->dev, "failed to read button GPIO: %d\n", pressed);
		return IRQ_HANDLED;
	}

	/*
	 * Report key event to Linux input subsystem.
	 *
	 * KEY_ENTER is used here only as an example.
	 *
	 * User space will see:
	 *
	 *   EV_KEY KEY_ENTER 1   // pressed
	 *   EV_KEY KEY_ENTER 0   // released
	 */
	input_report_key(button->input, KEY_ENTER, pressed);

	/*
	 * input_sync() tells input subsystem:
	 *
	 *   "This event report is complete."
	 *
	 * Without input_sync(), user space may not receive the event properly.
	 */
	input_sync(button->input);

	dev_info(button->dev, "button %s\n", pressed ? "pressed" : "released");

	return IRQ_HANDLED;
}

/*
 * probe()
 *
 * Called when the Device Tree node compatible string matches this driver.
 *
 * DTS:
 *
 *   compatible = "zale,rpi-button-input";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-button-input"
 */
static int rpi_button_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_button *button;
	int ret;

	dev_info(dev, "Raspberry Pi GPIO button input driver probe start\n");

	/*
	 * Allocate private data.
	 *
	 * devm_kzalloc() is device-managed allocation.
	 * The memory is automatically released when the device is removed.
	 */
	button = devm_kzalloc(dev, sizeof(*button), GFP_KERNEL);
	if (!button)
		return -ENOMEM;

	button->dev = dev;

	/*
	 * Save private data into platform device.
	 */
	platform_set_drvdata(pdev, button);

	/*
	 * Get button GPIO from Device Tree.
	 *
	 * Because the driver asks for "button",
	 * the DTS property name must be:
	 *
	 *   button-gpios
	 *
	 * GPIOD_IN means configure this GPIO as input.
	 */
	button->button_gpiod = devm_gpiod_get(dev, "button", GPIOD_IN);
	if (IS_ERR(button->button_gpiod)) {
		ret = PTR_ERR(button->button_gpiod);
		dev_err(dev, "failed to get button-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Optional debounce.
	 *
	 * Mechanical buttons usually bounce.
	 * This asks the GPIO controller to debounce for 20 ms.
	 *
	 * Not all GPIO controllers support hardware debounce.
	 * Raspberry Pi GPIO may return an error here.
	 *
	 * This is not fatal, so we only print a warning.
	 */
	ret = gpiod_set_debounce(button->button_gpiod, 20000);
	if (ret)
		dev_warn(dev, "GPIO debounce not supported, ret=%d\n", ret);

	/*
	 * Convert GPIO to IRQ.
	 *
	 * This allows the driver to receive interrupt when the button changes.
	 */
	button->irq = gpiod_to_irq(button->button_gpiod);
	if (button->irq < 0) {
		dev_err(dev, "failed to convert GPIO to IRQ: %d\n", button->irq);
		return button->irq;
	}

	dev_info(dev, "button IRQ number = %d\n", button->irq);

	/*
	 * Allocate input device.
	 */
	button->input = devm_input_allocate_device(dev);
	if (!button->input) {
		dev_err(dev, "failed to allocate input device\n");
		return -ENOMEM;
	}

	/*
	 * Set input device information.
	 *
	 * This name will appear in:
	 *
	 *   cat /proc/bus/input/devices
	 *   sudo evtest
	 */
	button->input->name = "Raspberry Pi GPIO Button";
	button->input->phys = "rpi-button/input0";
	button->input->id.bustype = BUS_HOST;
	button->input->id.vendor  = 0x0001;
	button->input->id.product = 0x0001;
	button->input->id.version = 0x0100;

	/*
	 * Tell input subsystem this device can generate KEY_ENTER.
	 *
	 * Equivalent idea:
	 *
	 *   This button behaves like an ENTER key.
	 */
	input_set_capability(button->input, EV_KEY, KEY_ENTER);

	/*
	 * Register input device.
	 *
	 * After this succeeds, Linux input core creates /dev/input/eventX.
	 */
	ret = input_register_device(button->input);
	if (ret) {
		dev_err(dev, "failed to register input device: %d\n", ret);
		return ret;
	}

	/*
	 * Request threaded IRQ.
	 *
	 * IRQF_TRIGGER_RISING:
	 *   interrupt when GPIO changes from low to high
	 *
	 * IRQF_TRIGGER_FALLING:
	 *   interrupt when GPIO changes from high to low
	 *
	 * We need both, because we want:
	 *
	 *   press event
	 *   release event
	 *
	 * IRQF_ONESHOT:
	 *   while the threaded handler is running, keep this IRQ masked.
	 *   This is commonly used with threaded IRQ handlers.
	 */
	ret = devm_request_threaded_irq(dev,
					button->irq,
					NULL,
					rpi_button_irq_thread,
					IRQF_TRIGGER_RISING |
					IRQF_TRIGGER_FALLING |
					IRQF_ONESHOT,
					dev_name(dev),
					button);
	if (ret) {
		dev_err(dev, "failed to request IRQ: %d\n", ret);
		return ret;
	}

	dev_info(dev, "Raspberry Pi GPIO button input driver probe done\n");

	return 0;
}

/*
 * remove()
 *
 * Your Raspberry Pi kernel 6.18 uses:
 *
 *   void (*remove)(struct platform_device *)
 *
 * So this remove function must return void.
 *
 * Because this driver uses devm_* APIs, resources are automatically released:
 *
 *   devm_kzalloc()
 *   devm_gpiod_get()
 *   devm_input_allocate_device()
 *   devm_request_threaded_irq()
 */
static void rpi_button_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_info(dev, "Raspberry Pi GPIO button input driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_button_of_match[] = {
	{
		.compatible = "zale,rpi-button-input",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_button_of_match);

/*
 * Platform driver object.
 */
static struct platform_driver rpi_button_driver = {
	.probe = rpi_button_probe,
	.remove = rpi_button_remove,
	.driver = {
		.name = "rpi_button_input",
		.of_match_table = rpi_button_of_match,
	},
};

/*
 * module_platform_driver() automatically creates:
 *
 *   module_init()
 *   module_exit()
 */
module_platform_driver(rpi_button_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi GPIO button input driver using GPIO IRQ and input subsystem");