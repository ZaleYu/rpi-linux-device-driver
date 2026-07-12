// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_button_input_delay_work.c
 *
 * Raspberry Pi GPIO button input delayed_work driver example
 *
 * Version 2 adds:
 *
 *   software debounce + delayed_work
 *
 * Hardware connection:
 *
 *   HW-483 Button module:
 *
 *       S / OUT  -> GPIO23 / physical pin 16
 *       + / VCC  -> 3.3V   / physical pin 17
 *       - / GND  -> GND    / physical pin 20
 *
 * Driver architecture:
 *
 *   Device Tree Overlay
 *        ↓
 *   Platform Driver
 *        ↓
 *   GPIO Descriptor API
 *        ↓
 *   GPIO IRQ
 *        ↓
 *   delayed_work software debounce
 *        ↓
 *   Input Subsystem
 *        ↓
 *   /dev/input/eventX
 *
 * Test:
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
#include <linux/workqueue.h>
#include <linux/jiffies.h>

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
	 * After input_register_device() succeeds, Linux creates:
	 *
	 *   /dev/input/eventX
	 */
	struct input_dev *input;

	/*
	 * Software debounce work.
	 *
	 * When GPIO IRQ happens, we do not report the key immediately.
	 * Instead, we schedule this delayed_work.
	 *
	 * After debounce time has passed, the work function reads GPIO again.
	 * If the state is stable and different from the previous state,
	 * then it reports KEY_ENTER.
	 */
	struct delayed_work debounce_work;

	/*
	 * Debounce delay in jiffies.
	 *
	 * Example:
	 *
	 *   debounce-ms = <20>;
	 *
	 * means 20 ms.
	 */
	unsigned long debounce_delay;

	/*
	 * Last stable logical button state.
	 *
	 * Because Device Tree uses GPIO_ACTIVE_LOW or GPIO_ACTIVE_HIGH,
	 * the GPIO descriptor API returns logical value:
	 *
	 *   1 = pressed
	 *   0 = released
	 */
	int last_pressed;
};

/*
 * delayed_work handler.
 *
 * This runs in process context, not hard IRQ context.
 *
 * Therefore it is safe to call:
 *
 *   gpiod_get_value_cansleep()
 *
 * This function is the real debounce logic.
 */
static void rpi_button_debounce_work(struct work_struct *work)
{
	struct delayed_work *dwork;
	struct rpi_button *button;
	int pressed;

	/*
	 * Convert normal work_struct pointer back to delayed_work pointer.
	 */
	dwork = to_delayed_work(work);

	/*
	 * Get our parent struct rpi_button from debounce_work.
	 */
	button = container_of(dwork, struct rpi_button, debounce_work);

	/*
	 * Read logical GPIO state after debounce delay.
	 *
	 * If DTS says GPIO_ACTIVE_LOW:
	 *
	 *   physical low  -> logical 1 -> pressed
	 *   physical high -> logical 0 -> released
	 *
	 * If DTS says GPIO_ACTIVE_HIGH:
	 *
	 *   physical high -> logical 1 -> pressed
	 *   physical low  -> logical 0 -> released
	 */
	pressed = gpiod_get_value_cansleep(button->button_gpiod);
	if (pressed < 0) {
		dev_err(button->dev, "failed to read button GPIO: %d\n", pressed);
		return;
	}

	pressed = !!pressed;

	/*
	 * If the stable state is the same as before, do nothing.
	 *
	 * This filters out bouncing signals.
	 *
	 * Example:
	 *
	 *   IRQ happens many times during mechanical bouncing.
	 *   But after 20 ms, the final stable state may still be unchanged.
	 *   Then we should not report duplicate key events.
	 */
	if (pressed == button->last_pressed) {
		dev_dbg(button->dev, "button state unchanged: %d\n", pressed);
		return;
	}

	/*
	 * Save new stable state.
	 */
	button->last_pressed = pressed;

	/*
	 * Report key event to Linux input subsystem.
	 *
	 * User space will see:
	 *
	 *   EV_KEY KEY_ENTER 1   // pressed
	 *   EV_KEY KEY_ENTER 0   // released
	 */
	input_report_key(button->input, KEY_ENTER, pressed);
	input_sync(button->input);

	dev_info(button->dev, "button %s\n", pressed ? "pressed" : "released");
}

/*
 * IRQ handler.
 *
 * Version 1 used a threaded IRQ handler and reported the key directly.
 *
 * Version 2 changes the logic:
 *
 *   IRQ handler only schedules delayed_work.
 *
 * It does not read GPIO.
 * It does not call input_report_key().
 *
 * This keeps IRQ handling short and lets delayed_work do debounce.
 */
static irqreturn_t rpi_button_irq_handler(int irq, void *data)
{
	struct rpi_button *button = data;

	/*
	 * mod_delayed_work() schedules delayed work.
	 *
	 * If the work is already scheduled, it modifies the timer.
	 *
	 * This is perfect for debounce:
	 *
	 *   bounce edge 1 -> schedule work after 20 ms
	 *   bounce edge 2 -> restart 20 ms timer
	 *   bounce edge 3 -> restart 20 ms timer
	 *
	 * Only after the signal is quiet for 20 ms will the work run.
	 */
	mod_delayed_work(system_wq,
			 &button->debounce_work,
			 button->debounce_delay);

	return IRQ_HANDLED;
}

/*
 * Cleanup action for delayed_work.
 *
 * Because IRQ may schedule delayed_work, we must cancel pending work
 * when the driver is removed.
 *
 * This function is registered by devm_add_action_or_reset().
 */
static void rpi_button_cancel_work(void *data)
{
	struct rpi_button *button = data;

	cancel_delayed_work_sync(&button->debounce_work);
}

/*
 * probe()
 *
 * Called when the Device Tree node compatible string matches this driver.
 *
 * DTS:
 *
 *   compatible = "zale,rpi-button-input-delay-work";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-button-input-delay-work"
 */
static int rpi_button_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_button *button;
	u32 debounce_ms = 20;
	int initial_state;
	int ret;

	dev_info(dev, "Raspberry Pi GPIO button delayed_work driver probe start\n");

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
	 * Read optional debounce-ms property from Device Tree.
	 *
	 * If the DTS does not provide debounce-ms, default is 20 ms.
	 */
	of_property_read_u32(dev->of_node, "debounce-ms", &debounce_ms);

	/*
	 * Avoid unreasonable values.
	 */
	if (debounce_ms < 1)
		debounce_ms = 1;

	if (debounce_ms > 200)
		debounce_ms = 200;

	button->debounce_delay = msecs_to_jiffies(debounce_ms);

	dev_info(dev, "software debounce = %u ms\n", debounce_ms);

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
	 * Optional hardware debounce.
	 *
	 * This asks GPIO controller to debounce for debounce_ms.
	 *
	 * Raspberry Pi GPIO may not support hardware debounce.
	 * That is fine because this driver already has software debounce.
	 *
	 * Therefore failure here is only a warning.
	 */
	ret = gpiod_set_debounce(button->button_gpiod, debounce_ms * 1000);
	if (ret)
		dev_warn(dev, "GPIO hardware debounce not supported, ret=%d\n", ret);

	/*
	 * Read initial stable state.
	 *
	 * We need this so that the first IRQ does not report a fake event
	 * if the state has not really changed.
	 */
	initial_state = gpiod_get_value_cansleep(button->button_gpiod);
	if (initial_state < 0) {
		dev_err(dev, "failed to read initial button state: %d\n",
			initial_state);
		return initial_state;
	}

	button->last_pressed = !!initial_state;

	dev_info(dev, "initial button state = %s\n",
		 button->last_pressed ? "pressed" : "released");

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
	button->input->id.product = 0x0002;
	button->input->id.version = 0x0200;

	/*
	 * Tell input subsystem this device can generate KEY_ENTER.
	 */
	input_set_capability(button->input, EV_KEY, KEY_ENTER);

	/*
	 * Register input device.
	 *
	 * After this succeeds, Linux input core creates:
	 *
	 *   /dev/input/eventX
	 */
	ret = input_register_device(button->input);
	if (ret) {
		dev_err(dev, "failed to register input device: %d\n", ret);
		return ret;
	}

	/*
	 * Initialize delayed work.
	 *
	 * The work function will run after debounce delay.
	 */
	INIT_DELAYED_WORK(&button->debounce_work, rpi_button_debounce_work);

	/*
	 * Register cleanup action for delayed_work.
	 *
	 * This action is intentionally registered before devm_request_irq().
	 *
	 * devm resources are released in reverse order.
	 * Therefore, on driver removal:
	 *
	 *   1. IRQ is freed first
	 *   2. delayed_work is cancelled after IRQ is gone
	 *
	 * This prevents new IRQs from scheduling work while we are cancelling.
	 */
	ret = devm_add_action_or_reset(dev, rpi_button_cancel_work, button);
	if (ret) {
		dev_err(dev, "failed to add work cleanup action: %d\n", ret);
		return ret;
	}

	/*
	 * Request GPIO IRQ.
	 *
	 * IRQF_TRIGGER_RISING:
	 *   interrupt when GPIO changes from low to high
	 *
	 * IRQF_TRIGGER_FALLING:
	 *   interrupt when GPIO changes from high to low
	 *
	 * We need both edges because we want:
	 *
	 *   press event
	 *   release event
	 *
	 * This version does not use threaded IRQ.
	 * The IRQ handler only schedules delayed_work.
	 */
	ret = devm_request_irq(dev,
			       button->irq,
			       rpi_button_irq_handler,
			       IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
			       dev_name(dev),
			       button);
	if (ret) {
		dev_err(dev, "failed to request IRQ: %d\n", ret);
		return ret;
	}

	dev_info(dev, "Raspberry Pi GPIO button delayed_work driver probe done\n");

	return 0;
}

/*
 * remove()
 *
 * Raspberry Pi kernel 6.18 uses:
 *
 *   void (*remove)(struct platform_device *)
 *
 * So this remove function must return void.
 *
 * Most cleanup is handled by devm_* resources.
 */
static void rpi_button_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_info(dev, "Raspberry Pi GPIO button delayed_work driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_button_of_match[] = {
	{
		.compatible = "zale,rpi-button-input-delay-work",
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
		.name = "rpi_button_input_delay_work",
		.of_match_table = rpi_button_of_match,
	},
};

module_platform_driver(rpi_button_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi GPIO button input driver with software debounce and delayed_work");