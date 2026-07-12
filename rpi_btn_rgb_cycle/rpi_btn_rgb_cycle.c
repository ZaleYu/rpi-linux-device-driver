// SPDX-License-Identifier: GPL-2.0
/*
 * rpi_btn_rgb_cycle.c
 *
 * Raspberry Pi Button + RGB LED driver example
 *
 * Function:
 *
 *   Initial state:
 *       Red LED on
 *
 *   Each button press:
 *       Red -> Green -> Blue -> Red -> ...
 *
 * Hardware connection:
 *
 *   RGB LED module:
 *
 *       R  -> GPIO17 / physical pin 11
 *       G  -> GPIO27 / physical pin 13
 *       B  -> GPIO22 / physical pin 15
 *       -  -> GND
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
 *   Button GPIO IRQ
 *        ↓
 *   delayed_work software debounce
 *        ↓
 *   RGB LED GPIO output control
 *
 * This driver does not create:
 *
 *   /dev/input/eventX
 *   /sys/class/leds/*
 *
 * Because this version focuses on:
 *
 *   GPIO input interrupt controls GPIO output directly.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/slab.h>

/*
 * Color index used by this driver.
 */
enum rpi_rgb_color {
	RPI_RGB_RED = 0,
	RPI_RGB_GREEN,
	RPI_RGB_BLUE,
	RPI_RGB_MAX,
};

/*
 * Private driver data.
 *
 * One instance of this structure represents one hardware device:
 *
 *   one button + one RGB LED
 */
struct rpi_btn_rgb {
	struct device *dev;

	/*
	 * RGB LED GPIO descriptors.
	 *
	 * These GPIOs are outputs.
	 */
	struct gpio_desc *red_gpiod;
	struct gpio_desc *green_gpiod;
	struct gpio_desc *blue_gpiod;

	/*
	 * Button GPIO descriptor.
	 *
	 * This GPIO is input.
	 */
	struct gpio_desc *button_gpiod;

	/*
	 * IRQ number converted from button GPIO.
	 */
	int irq;

	/*
	 * Software debounce work.
	 *
	 * IRQ handler only schedules this delayed work.
	 * The delayed work reads the button state after debounce delay.
	 */
	struct delayed_work debounce_work;

	/*
	 * Debounce delay in jiffies.
	 *
	 * DTS property:
	 *
	 *   debounce-ms = <20>;
	 */
	unsigned long debounce_delay;

	/*
	 * Last stable logical button state.
	 *
	 * Because GPIO descriptor API handles GPIO_ACTIVE_LOW /
	 * GPIO_ACTIVE_HIGH, we can treat:
	 *
	 *   1 = pressed
	 *   0 = released
	 */
	int last_pressed;

	/*
	 * Current RGB color.
	 *
	 *   0 = Red
	 *   1 = Green
	 *   2 = Blue
	 */
	int color_index;
};

/*
 * Convert color enum to readable string.
 *
 * This is only for dmesg log.
 */
static const char *rpi_btn_rgb_color_name(int color)
{
	switch (color) {
	case RPI_RGB_RED:
		return "red";
	case RPI_RGB_GREEN:
		return "green";
	case RPI_RGB_BLUE:
		return "blue";
	default:
		return "unknown";
	}
}

/*
 * Set RGB LED color.
 *
 * This function directly controls three GPIO outputs.
 *
 * For common-cathode RGB LED:
 *
 *   RGB common pin "-" connects to GND.
 *   GPIO logical 1 means LED on.
 *
 * DTS should use:
 *
 *   GPIO_ACTIVE_HIGH
 *
 * For common-anode RGB LED:
 *
 *   RGB common pin "+" connects to 3.3V.
 *   GPIO logical 1 still means "LED on" from driver point of view,
 *   but GPIO descriptor API will invert the physical output if DTS uses:
 *
 *   GPIO_ACTIVE_LOW
 *
 * Therefore this driver does not need to care about common-cathode
 * or common-anode. DTS handles the polarity.
 */
static void rpi_btn_rgb_set_color(struct rpi_btn_rgb *rgb, int color)
{
	int red = 0;
	int green = 0;
	int blue = 0;

	switch (color) {
	case RPI_RGB_RED:
		red = 1;
		break;

	case RPI_RGB_GREEN:
		green = 1;
		break;

	case RPI_RGB_BLUE:
		blue = 1;
		break;

	default:
		dev_warn(rgb->dev, "invalid color index %d, force red\n", color);
		color = RPI_RGB_RED;
		red = 1;
		break;
	}

	/*
	 * gpiod_set_value_cansleep() sets logical GPIO value.
	 *
	 * logical 1 = LED on
	 * logical 0 = LED off
	 *
	 * Actual physical high/low depends on DTS GPIO_ACTIVE_HIGH /
	 * GPIO_ACTIVE_LOW.
	 */
	gpiod_set_value_cansleep(rgb->red_gpiod, red);
	gpiod_set_value_cansleep(rgb->green_gpiod, green);
	gpiod_set_value_cansleep(rgb->blue_gpiod, blue);

	dev_info(rgb->dev, "RGB color = %s\n",
		 rpi_btn_rgb_color_name(color));
}

/*
 * Switch to next RGB color.
 *
 * Current sequence:
 *
 *   Red -> Green -> Blue -> Red
 */
static void rpi_btn_rgb_next_color(struct rpi_btn_rgb *rgb)
{
	rgb->color_index++;

	if (rgb->color_index >= RPI_RGB_MAX)
		rgb->color_index = RPI_RGB_RED;

	rpi_btn_rgb_set_color(rgb, rgb->color_index);
}

/*
 * delayed_work handler for software debounce.
 *
 * This function runs after debounce delay.
 *
 * Example:
 *
 *   1. Button signal bounces.
 *   2. GPIO IRQ fires many times.
 *   3. IRQ handler keeps restarting delayed_work timer.
 *   4. After signal is stable for debounce-ms, this function runs.
 *   5. It reads final stable GPIO state.
 */
static void rpi_btn_rgb_debounce_work(struct work_struct *work)
{
	struct delayed_work *dwork;
	struct rpi_btn_rgb *rgb;
	int pressed;

	dwork = to_delayed_work(work);
	rgb = container_of(dwork, struct rpi_btn_rgb, debounce_work);

	/*
	 * Read logical button state.
	 *
	 * If DTS says button-gpios is GPIO_ACTIVE_LOW:
	 *
	 *   physical low  -> logical 1 -> pressed
	 *   physical high -> logical 0 -> released
	 */
	pressed = gpiod_get_value_cansleep(rgb->button_gpiod);
	if (pressed < 0) {
		dev_err(rgb->dev, "failed to read button GPIO: %d\n", pressed);
		return;
	}

	pressed = !!pressed;

	/*
	 * If stable state did not change, ignore it.
	 *
	 * This filters duplicate events caused by bounce.
	 */
	if (pressed == rgb->last_pressed) {
		dev_dbg(rgb->dev, "button state unchanged: %d\n", pressed);
		return;
	}

	/*
	 * Save new stable state.
	 */
	rgb->last_pressed = pressed;

	if (pressed) {
		/*
		 * Only change color on press event.
		 *
		 * Do not change color on release event.
		 *
		 * Otherwise one physical press would change color twice:
		 *
		 *   press   -> change
		 *   release -> change again
		 */
		dev_info(rgb->dev, "button pressed\n");
		rpi_btn_rgb_next_color(rgb);
	} else {
		dev_info(rgb->dev, "button released\n");
	}
}

/*
 * GPIO IRQ handler.
 *
 * This function runs when button GPIO changes state.
 *
 * Important:
 *
 *   This handler does not read GPIO.
 *   This handler does not control LED.
 *
 * It only schedules delayed_work.
 *
 * This keeps IRQ handler short and simple.
 */
static irqreturn_t rpi_btn_rgb_irq_handler(int irq, void *data)
{
	struct rpi_btn_rgb *rgb = data;

	/*
	 * mod_delayed_work() is useful for debounce.
	 *
	 * If work is not pending:
	 *
	 *   schedule it after debounce_delay.
	 *
	 * If work is already pending:
	 *
	 *   restart the delay timer.
	 *
	 * Therefore several bounce edges will become only one final check.
	 */
	mod_delayed_work(system_wq,
			 &rgb->debounce_work,
			 rgb->debounce_delay);

	return IRQ_HANDLED;
}

/*
 * Cleanup function for delayed_work.
 *
 * On driver removal, we must cancel pending delayed work.
 *
 * Otherwise the work function might run after the driver data is gone.
 */
static void rpi_btn_rgb_cancel_work(void *data)
{
	struct rpi_btn_rgb *rgb = data;

	cancel_delayed_work_sync(&rgb->debounce_work);
}

/*
 * probe()
 *
 * Called when Device Tree compatible string matches this driver.
 *
 * DTS:
 *
 *   compatible = "zale,rpi-btn-rgb-cycle";
 *
 * Driver:
 *
 *   .compatible = "zale,rpi-btn-rgb-cycle"
 */
static int rpi_btn_rgb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rpi_btn_rgb *rgb;
	u32 debounce_ms = 20;
	int initial_pressed;
	int ret;

	dev_info(dev, "Raspberry Pi Button + RGB cycle driver probe start\n");

	/*
	 * Allocate private driver data.
	 *
	 * devm_kzalloc() memory is automatically freed when device is removed.
	 */
	rgb = devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
	if (!rgb)
		return -ENOMEM;

	rgb->dev = dev;
	platform_set_drvdata(pdev, rgb);

	/*
	 * Read optional debounce-ms property from Device Tree.
	 *
	 * If DTS does not define debounce-ms, default value is 20 ms.
	 */
	of_property_read_u32(dev->of_node, "debounce-ms", &debounce_ms);

	/*
	 * Clamp debounce value to avoid unreasonable settings.
	 */
	if (debounce_ms < 1)
		debounce_ms = 1;

	if (debounce_ms > 200)
		debounce_ms = 200;

	rgb->debounce_delay = msecs_to_jiffies(debounce_ms);

	dev_info(dev, "software debounce = %u ms\n", debounce_ms);

	/*
	 * Get RGB LED GPIOs from Device Tree.
	 *
	 * Driver asks for:
	 *
	 *   "red"   -> DTS property red-gpios
	 *   "green" -> DTS property green-gpios
	 *   "blue"  -> DTS property blue-gpios
	 *
	 * GPIOD_OUT_LOW:
	 *
	 *   configure as output
	 *   initial logical value = 0
	 *   LED off initially
	 */
	rgb->red_gpiod = devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
	if (IS_ERR(rgb->red_gpiod)) {
		ret = PTR_ERR(rgb->red_gpiod);
		dev_err(dev, "failed to get red-gpios: %d\n", ret);
		return ret;
	}

	rgb->green_gpiod = devm_gpiod_get(dev, "green", GPIOD_OUT_LOW);
	if (IS_ERR(rgb->green_gpiod)) {
		ret = PTR_ERR(rgb->green_gpiod);
		dev_err(dev, "failed to get green-gpios: %d\n", ret);
		return ret;
	}

	rgb->blue_gpiod = devm_gpiod_get(dev, "blue", GPIOD_OUT_LOW);
	if (IS_ERR(rgb->blue_gpiod)) {
		ret = PTR_ERR(rgb->blue_gpiod);
		dev_err(dev, "failed to get blue-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Get button GPIO from Device Tree.
	 *
	 * Driver asks for:
	 *
	 *   "button"
	 *
	 * DTS property must be:
	 *
	 *   button-gpios
	 */
	rgb->button_gpiod = devm_gpiod_get(dev, "button", GPIOD_IN);
	if (IS_ERR(rgb->button_gpiod)) {
		ret = PTR_ERR(rgb->button_gpiod);
		dev_err(dev, "failed to get button-gpios: %d\n", ret);
		return ret;
	}

	/*
	 * Optional hardware debounce.
	 *
	 * Raspberry Pi GPIO controller may not support this.
	 * That is fine because this driver already implements software debounce.
	 */
	ret = gpiod_set_debounce(rgb->button_gpiod, debounce_ms * 1000);
	if (ret)
		dev_warn(dev, "GPIO hardware debounce not supported, ret=%d\n", ret);

	/*
	 * Read initial button state.
	 *
	 * This prevents the first IRQ from being treated as a fake state change.
	 */
	initial_pressed = gpiod_get_value_cansleep(rgb->button_gpiod);
	if (initial_pressed < 0) {
		dev_err(dev, "failed to read initial button state: %d\n",
			initial_pressed);
		return initial_pressed;
	}

	rgb->last_pressed = !!initial_pressed;

	dev_info(dev, "initial button state = %s\n",
		 rgb->last_pressed ? "pressed" : "released");

	/*
	 * Convert button GPIO to IRQ number.
	 */
	rgb->irq = gpiod_to_irq(rgb->button_gpiod);
	if (rgb->irq < 0) {
		dev_err(dev, "failed to convert button GPIO to IRQ: %d\n",
		 rgb->irq);
		return rgb->irq;
	}

	dev_info(dev, "button IRQ number = %d\n", rgb->irq);

	/*
	 * Initialize delayed work.
	 */
	INIT_DELAYED_WORK(&rgb->debounce_work, rpi_btn_rgb_debounce_work);

	/*
	 * Register cleanup action for delayed_work.
	 *
	 * devm resources are released in reverse order.
	 *
	 * We register cancel_work before request_irq.
	 * Then during removal:
	 *
	 *   1. IRQ is freed first
	 *   2. delayed work is cancelled after IRQ is already disabled
	 *
	 * This avoids new IRQ scheduling new work while we are removing.
	 */
	ret = devm_add_action_or_reset(dev, rpi_btn_rgb_cancel_work, rgb);
	if (ret) {
		dev_err(dev, "failed to add delayed_work cleanup action: %d\n",
			ret);
		return ret;
	}

	/*
	 * Request button GPIO interrupt.
	 *
	 * We need both edges:
	 *
	 *   rising  edge -> press or release
	 *   falling edge -> press or release
	 *
	 * Which edge is press depends on hardware polarity.
	 * Because we use both edges, the driver can detect both press and release.
	 */
	ret = devm_request_irq(dev,
			       rgb->irq,
			       rpi_btn_rgb_irq_handler,
			       IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
			       dev_name(dev),
			       rgb);
	if (ret) {
		dev_err(dev, "failed to request button IRQ: %d\n", ret);
		return ret;
	}

	/*
	 * Initial LED state.
	 *
	 * Driver loaded successfully -> Red on.
	 */
	rgb->color_index = RPI_RGB_RED;
	rpi_btn_rgb_set_color(rgb, rgb->color_index);

	dev_info(dev, "Raspberry Pi Button + RGB cycle driver probe done\n");

	return 0;
}

/*
 * remove()
 *
 * Raspberry Pi kernel 6.18 platform_driver.remove is:
 *
 *   void (*remove)(struct platform_device *)
 *
 * So this function must return void.
 */
static void rpi_btn_rgb_remove(struct platform_device *pdev)
{
	struct rpi_btn_rgb *rgb = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;

	/*
	 * Turn off LED when driver is removed.
	 *
	 * This is not strictly required, but it is nice for testing.
	 */
	if (rgb) {
		gpiod_set_value_cansleep(rgb->red_gpiod, 0);
		gpiod_set_value_cansleep(rgb->green_gpiod, 0);
		gpiod_set_value_cansleep(rgb->blue_gpiod, 0);
	}

	dev_info(dev, "Raspberry Pi Button + RGB cycle driver removed\n");
}

/*
 * Device Tree match table.
 */
static const struct of_device_id rpi_btn_rgb_of_match[] = {
	{
		.compatible = "zale,rpi-btn-rgb-cycle",
	},
	{
		/* sentinel */
	}
};

MODULE_DEVICE_TABLE(of, rpi_btn_rgb_of_match);

/*
 * Platform driver object.
 */
static struct platform_driver rpi_btn_rgb_driver = {
	.probe = rpi_btn_rgb_probe,
	.remove = rpi_btn_rgb_remove,
	.driver = {
		.name = "rpi_btn_rgb_cycle",
		.of_match_table = rpi_btn_rgb_of_match,
	},
};

module_platform_driver(rpi_btn_rgb_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Zale Yu");
MODULE_DESCRIPTION("Raspberry Pi button controlled RGB LED cycle driver with software debounce");