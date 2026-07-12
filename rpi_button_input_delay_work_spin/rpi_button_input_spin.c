// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_button_input_spin.c
 *
 * Raspberry Pi GPIO button input driver example - spinlock version
 *
 * This version is based on the delayed_work debounce version.
 *
 * New learning goal:
 *
 *   Practice spinlock usage between:
 *
 *     1. hard IRQ context
 *     2. delayed_work / workqueue context
 *     3. sysfs read/write context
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
 *   GPIO IRQ top half
 *        ↓
 *   spinlock-protected statistics update
 *        ↓
 *   delayed_work software debounce
 *        ↓
 *   spinlock-protected stable state update
 *        ↓
 *   Input Subsystem
 *        ↓
 *   /dev/input/eventX
 *
 * User interfaces:
 *
 *   Input event:
 *
 *       /dev/input/eventX
 *
 *   Driver statistics:
 *
 *       /sys/bus/platform/devices/rpi-button-spin/stats
 *       /sys/bus/platform/devices/rpi-button-spin/clear_stats
 *
 * Test:
 *
 *   sudo apt install evtest
 *   sudo evtest
 *
 *   cat /sys/bus/platform/devices/rpi-button-spin/stats
 *   echo 1 | sudo tee /sys/bus/platform/devices/rpi-button-spin/clear_stats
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
#include <linux/spinlock.h>
#include <linux/device.h>
#include <linux/sysfs.h>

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
	 * IRQ handler only schedules this delayed work.
	 * The delayed work reads the GPIO after debounce delay.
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
	 * Spinlock protects the shared state below.
	 *
	 * Why spinlock?
	 *
	 * These fields are accessed from different contexts:
	 *
	 *   1. IRQ handler context:
	 *        irq_count
	 *        last_irq_jiffies
	 *
	 *   2. delayed_work context:
	 *        work_count
	 *        stable_pressed
	 *        press_count
	 *        release_count
	 *        duplicate_count
	 *        last_event_jiffies
	 *
	 *   3. sysfs context:
	 *        reads all statistics
	 *        clears statistics
	 *
	 * Because IRQ handler can run while sysfs or workqueue code is running,
	 * these shared fields must be protected.
	 */
	spinlock_t lock;

	/*
	 * Last stable logical button state.
	 *
	 * Because Device Tree uses GPIO_ACTIVE_LOW or GPIO_ACTIVE_HIGH,
	 * the GPIO descriptor API returns logical value:
	 *
	 *   1 = pressed
	 *   0 = released
	 *
	 * This field is protected by lock.
	 */
	int stable_pressed;

	/*
	 * Statistics protected by lock.
	 */
	unsigned long irq_count;
	unsigned long work_count;
	unsigned long press_count;
	unsigned long release_count;
	unsigned long duplicate_count;
	unsigned long last_irq_jiffies;
	unsigned long last_event_jiffies;
};

/*
 * stats_show()
 *
 * This sysfs file shows driver internal statistics.
 *
 * User space:
 *
 *   cat /sys/bus/platform/devices/rpi-button-spin/stats
 *
 * Important:
 *
 *   sysfs show runs in process context.
 *   IRQ handler may update the same counters at the same time.
 *   Therefore we use spin_lock_irqsave().
 */
static ssize_t stats_show(struct device *dev,
			  struct device_attribute *attr,
			  char *buf)
{
	struct rpi_button *button = dev_get_drvdata(dev);
	unsigned long flags;
	unsigned long irq_count;
	unsigned long work_count;
	unsigned long press_count;
	unsigned long release_count;
	unsigned long duplicate_count;
	unsigned long last_irq_jiffies;
	unsigned long last_event_jiffies;
	unsigned long now;
	unsigned int last_irq_age_ms;
	unsigned int last_event_age_ms;
	int stable_pressed;

	now = jiffies;

	spin_lock_irqsave(&button->lock, flags);

	irq_count = button->irq_count;
	work_count = button->work_count;
	press_count = button->press_count;
	release_count = button->release_count;
	duplicate_count = button->duplicate_count;
	last_irq_jiffies = button->last_irq_jiffies;
	last_event_jiffies = button->last_event_jiffies;
	stable_pressed = button->stable_pressed;

	spin_unlock_irqrestore(&button->lock, flags);

	if (last_irq_jiffies)
		last_irq_age_ms = jiffies_to_msecs(now - last_irq_jiffies);
	else
		last_irq_age_ms = 0;

	if (last_event_jiffies)
		last_event_age_ms = jiffies_to_msecs(now - last_event_jiffies);
	else
		last_event_age_ms = 0;

	return sysfs_emit(buf,
			  "irq_count=%lu\n"
			  "work_count=%lu\n"
			  "press_count=%lu\n"
			  "release_count=%lu\n"
			  "duplicate_count=%lu\n"
			  "stable_pressed=%d\n"
			  "last_irq_jiffies=%lu\n"
			  "last_event_jiffies=%lu\n"
			  "last_irq_age_ms=%u\n"
			  "last_event_age_ms=%u\n",
			  irq_count,
			  work_count,
			  press_count,
			  release_count,
			  duplicate_count,
			  stable_pressed,
			  last_irq_jiffies,
			  last_event_jiffies,
			  last_irq_age_ms,
			  last_event_age_ms);
}

/*
 * clear_stats_store()
 *
 * User space:
 *
 *   echo 1 | sudo tee /sys/bus/platform/devices/rpi-button-spin/clear_stats
 *
 * This clears statistics only.
 * It does not change stable_pressed.
 */
static ssize_t clear_stats_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf,
				 size_t count)
{
	struct rpi_button *button = dev_get_drvdata(dev);
	unsigned long flags;

	if (!sysfs_streq(buf, "1") && !sysfs_streq(buf, "reset"))
		return -EINVAL;

	spin_lock_irqsave(&button->lock, flags);

	button->irq_count = 0;
	button->work_count = 0;
	button->press_count = 0;
	button->release_count = 0;
	button->duplicate_count = 0;
	button->last_irq_jiffies = 0;
	button->last_event_jiffies = 0;

	spin_unlock_irqrestore(&button->lock, flags);

	dev_info(button->dev, "button statistics cleared\n");

	return count;
}

static DEVICE_ATTR_RO(stats);
static DEVICE_ATTR_WO(clear_stats);

static struct attribute *rpi_button_attrs[] = {
	&dev_attr_stats.attr,
	&dev_attr_clear_stats.attr,
	NULL,
};

static const struct attribute_group rpi_button_attr_group = {
	.attrs = rpi_button_attrs,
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
 * Spinlock rule:
 *
 *   Do not hold spinlock while calling gpiod_get_value_cansleep().
 *
 * Why?
 *
 *   gpiod_get_value_cansleep() may sleep.
 *   Holding a spinlock while sleeping is illegal.
 */
static void rpi_button_debounce_work(struct work_struct *work)
{
	struct delayed_work *dwork;
	struct rpi_button *button;
	unsigned long flags;
	int pressed;
	bool state_changed = false;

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
	 * This can sleep, so it must stay outside spinlock.
	 */
	pressed = gpiod_get_value_cansleep(button->button_gpiod);
	if (pressed < 0) {
		dev_err(button->dev, "failed to read button GPIO: %d\n", pressed);
		return;
	}

	pressed = !!pressed;

	/*
	 * Protect shared state with spinlock.
	 *
	 * delayed_work runs in process context, but IRQ handler can interrupt it.
	 * Therefore use spin_lock_irqsave().
	 */
	spin_lock_irqsave(&button->lock, flags);

	button->work_count++;

	if (pressed == button->stable_pressed) {
		/*
		 * No stable state change.
		 *
		 * This usually means debounce filtered out bouncing,
		 * or the signal ended up in the same state as before.
		 */
		button->duplicate_count++;
		state_changed = false;
	} else {
		/*
		 * Stable state changed.
		 */
		button->stable_pressed = pressed;
		button->last_event_jiffies = jiffies;
		state_changed = true;

		if (pressed)
			button->press_count++;
		else
			button->release_count++;
	}

	spin_unlock_irqrestore(&button->lock, flags);

	if (!state_changed) {
		dev_dbg(button->dev, "button state unchanged: %d\n", pressed);
		return;
	}

	/*
	 * Report key event to Linux input subsystem.
	 *
	 * Important:
	 *
	 *   This is intentionally outside spinlock.
	 *
	 * Spinlock should only protect short critical sections.
	 * Do not keep spinlock while calling subsystem APIs unless required.
	 */
	input_report_key(button->input, KEY_ENTER, pressed);
	input_sync(button->input);

	dev_info(button->dev, "button %s\n", pressed ? "pressed" : "released");
}

/*
 * IRQ handler.
 *
 * This is the interrupt top half.
 *
 * It should be short:
 *
 *   1. update IRQ statistics under spinlock
 *   2. schedule delayed_work
 *   3. return
 *
 * It does not read GPIO.
 * It does not report input event.
 * It does not sleep.
 */
static irqreturn_t rpi_button_irq_handler(int irq, void *data)
{
	struct rpi_button *button = data;
	unsigned long flags;

	/*
	 * Update statistics shared with delayed_work and sysfs.
	 *
	 * This handler runs in IRQ context, so use spin_lock_irqsave().
	 */
	spin_lock_irqsave(&button->lock, flags);

	button->irq_count++;
	button->last_irq_jiffies = jiffies;

	spin_unlock_irqrestore(&button->lock, flags);

	/*
	 * mod_delayed_work() schedules delayed work.
	 *
	 * If the work is already scheduled, it modifies the timer.
	 *
	 * This is useful for debounce:
	 *
	 *   bounce edge 1 -> schedule work after 20 ms
	 *   bounce edge 2 -> restart 20 ms timer
	 *   bounce edge 3 -> restart 20 ms timer
	 *
	 * Only after the signal is quiet for debounce time will the work run.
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
 *   compatible = "zale,rpi-button-input-spin";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-button-input-spin"
 */
static int rpi_button_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_button *button;
	u32 debounce_ms = 20;
	int initial_state;
	int ret;

	dev_info(dev, "Raspberry Pi GPIO button input spin driver probe start\n");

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
	 * Initialize spinlock before any shared state can be accessed.
	 */
	spin_lock_init(&button->lock);

	/*
	 * Save private data into platform device.
	 *
	 * sysfs show/store can later retrieve it by dev_get_drvdata().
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
	 * Raspberry Pi GPIO may not support hardware debounce.
	 * That is fine because this driver already has software debounce.
	 */
	ret = gpiod_set_debounce(button->button_gpiod, debounce_ms * 1000);
	if (ret)
		dev_warn(dev, "GPIO hardware debounce not supported, ret=%d\n", ret);

	/*
	 * Read initial stable state.
	 *
	 * This can sleep, so do it before IRQ is requested.
	 */
	initial_state = gpiod_get_value_cansleep(button->button_gpiod);
	if (initial_state < 0) {
		dev_err(dev, "failed to read initial button state: %d\n",
			initial_state);
		return initial_state;
	}

	button->stable_pressed = !!initial_state;

	dev_info(dev, "initial button state = %s\n",
		 button->stable_pressed ? "pressed" : "released");

	/*
	 * Convert GPIO to IRQ.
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
	button->input->name = "Raspberry Pi GPIO Button Spin";
	button->input->phys = "rpi-button-spin/input0";
	button->input->id.bustype = BUS_HOST;
	button->input->id.vendor  = 0x0001;
	button->input->id.product = 0x0003;
	button->input->id.version = 0x0300;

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
	 * Create sysfs attributes:
	 *
	 *   stats
	 *   clear_stats
	 */
	ret = devm_device_add_group(dev, &rpi_button_attr_group);
	if (ret) {
		dev_err(dev, "failed to create sysfs group: %d\n", ret);
		return ret;
	}

	/*
	 * Initialize delayed work.
	 */
	INIT_DELAYED_WORK(&button->debounce_work, rpi_button_debounce_work);

	/*
	 * Register cleanup action for delayed_work.
	 *
	 * This action is registered before devm_request_irq().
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
	 * This version does not use threaded IRQ.
	 * The IRQ handler only updates spinlock-protected statistics
	 * and schedules delayed_work.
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

	dev_info(dev, "Raspberry Pi GPIO button input spin driver probe done\n");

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

	dev_info(dev, "Raspberry Pi GPIO button input spin driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_button_of_match[] = {
	{
		.compatible = "zale,rpi-button-input-spin",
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
		.name = "rpi_button_input_spin",
		.of_match_table = rpi_button_of_match,
	},
};

module_platform_driver(rpi_button_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi GPIO button input driver with spinlock statistics and delayed_work debounce");
