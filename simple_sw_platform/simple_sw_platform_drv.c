/*
 * simple_sw_platform_drv.c
 *
 * This is a software-only platform driver example.
 *
 * "Software-only" means:
 *
 *      No real hardware
 *      No GPIO
 *      No I2C
 *      No SPI
 *      No register address
 *      No DTS / Device Tree
 *
 * The purpose of this example is simple:
 *
 *      Understand the basic Linux platform driver probe/remove model first.
 *
 * ------------------------------------------------------------
 *
 * This module does two things:
 *
 *      1. Register a platform_driver.
 *      2. Register a software platform_device.
 *
 * When the platform_device name matches the platform_driver name,
 * the kernel platform bus calls the driver's probe() function.
 *
 * When the module is unloaded, the kernel calls the driver's remove()
 * function.
 *
 * ------------------------------------------------------------
 *
 * Sysfs path created by this example:
 *
 *      /sys/bus/platform/devices/simple_sw_platform.0/
 *
 * The following attributes will be created under this path:
 *
 *      value
 *      enabled
 *      counter
 *      reset
 *      info
 *
 * Examples:
 *
 *      cat /sys/bus/platform/devices/simple_sw_platform.0/info
 *      cat /sys/bus/platform/devices/simple_sw_platform.0/value
 *      echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
 *      echo 1   | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
 *      echo 1   | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
 *
 * ------------------------------------------------------------
 *
 * Difference between a simple module and a platform driver:
 *
 * Simple module:
 *
 *      module_init()
 *          Directly initializes everything.
 *
 * Platform driver:
 *
 *      module_init()
 *          Usually only registers the driver and/or device.
 *
 *      probe()
 *          Initializes data for a specific matched device instance.
 *
 *      remove()
 *          Cleans up data for a specific device instance when it is removed.
 *
 * ------------------------------------------------------------
 *
 * A real peripheral platform driver usually becomes:
 *
 *      platform_driver_register()
 *          ↓
 *      Device Tree creates a platform_device
 *          ↓
 *      compatible string matches the driver
 *          ↓
 *      probe()
 *          ↓
 *      Get GPIO / IRQ / memory resource
 *
 * This version does not use DTS yet.
 *
 * Instead, we manually create a software device by using:
 *
 *      platform_device_register_simple()
 */

#include <linux/module.h>           /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>           /* pr_info, pr_err */
#include <linux/init.h>             /* __init, __exit */
#include <linux/platform_device.h>  /* platform_device, platform_driver */
#include <linux/device.h>           /* struct device, dev_get_drvdata */
#include <linux/slab.h>             /* devm_kzalloc */
#include <linux/mutex.h>            /* mutex_init, mutex_lock, mutex_unlock */
#include <linux/string.h>           /* sysfs_streq */
#include <linux/version.h>          /* LINUX_VERSION_CODE, KERNEL_VERSION */
#include <linux/types.h>            /* bool */

/*
 * DRIVER_NAME
 *
 * This name is very important.
 *
 * The software platform_device name will be:
 *
 *      simple_sw_platform
 *
 * The platform_driver's driver.name will also be:
 *
 *      simple_sw_platform
 *
 * The platform bus uses this name to match the device and the driver.
 *
 * After the names match successfully, the kernel calls probe().
 */
#define DRIVER_NAME "simple_sw_platform"

/*
 * struct simple_sw_platform_data
 *
 * This is the private data for each platform device instance.
 *
 * A real driver usually has a similar private data structure.
 *
 * For example:
 *
 *      struct xxx_device {
 *          struct device *dev;
 *          void __iomem *base;
 *          int irq;
 *          struct gpio_desc *reset_gpio;
 *          struct mutex lock;
 *          ...
 *      };
 *
 * This example has no hardware, so we only keep some software state.
 */
struct simple_sw_platform_data {
    /*
     * dev points to the struct device of this platform device.
     *
     * With dev, we can later use:
     *
     *      dev_info(dev, ...)
     *      dev_err(dev, ...)
     *
     * to print device-related log messages.
     */
    struct device *dev;

    /*
     * value is a software value.
     *
     * User space can read and write it through sysfs:
     *
     *      cat value
     *      echo 123 > value
     */
    int value;

    /*
     * enabled indicates whether this software device is enabled.
     *
     * User space can read and write it through sysfs:
     *
     *      cat enabled
     *      echo 1 > enabled
     *      echo 0 > enabled
     */
    bool enabled;

    /*
     * counter records how many times the sysfs attributes are accessed.
     *
     * This is only for observation.
     * It is not required for a real hardware driver.
     */
    unsigned long counter;

    /*
     * lock protects value, enabled, and counter.
     *
     * sysfs show/store callbacks may be called by different processes
     * at the same time.
     *
     * Therefore, shared data should be protected by a lock.
     */
    struct mutex lock;
};

/*
 * simple_pdev
 *
 * This pointer stores the software platform_device that we manually create.
 *
 * During module exit, we must call:
 *
 *      platform_device_unregister(simple_pdev)
 *
 * to remove this software device.
 */
static struct platform_device *simple_pdev;

/*
 * value_show()
 *
 * When user space runs:
 *
 *      cat /sys/bus/platform/devices/simple_sw_platform.0/value
 *
 * the kernel calls this function.
 *
 * The sysfs show function format is usually:
 *
 *      static ssize_t xxx_show(struct device *dev,
 *                              struct device_attribute *attr,
 *                              char *buf)
 *
 * Return value:
 *
 *      Number of bytes written into buf.
 */
static ssize_t value_show(struct device *dev,
                          struct device_attribute *attr,
                          char *buf)
{
    /*
     * Get back the private data saved during probe().
     *
     * In probe(), the driver calls:
     *
     *      platform_set_drvdata(pdev, data)
     *
     * Therefore, here we can use:
     *
     *      dev_get_drvdata(dev)
     *
     * to get the same data back.
     */
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);

    /*
     * value_copy stores a snapshot of value.
     *
     * We do not directly read data->value inside scnprintf().
     *
     * This keeps the lock scope clear and easy to understand.
     */
    int value_copy;

    /*
     * attr is not used in this example.
     */
    (void)attr;

    /*
     * Lock to protect shared data.
     */
    mutex_lock(&data->lock);

    /*
     * Increase the counter by 1.
     *
     * This means one sysfs access happened.
     */
    data->counter++;

    /*
     * Copy the value.
     */
    value_copy = data->value;

    /*
     * Unlock after reading the shared data.
     */
    mutex_unlock(&data->lock);

    /*
     * A sysfs show function usually outputs text ending with a newline.
     */
    return scnprintf(buf, PAGE_SIZE, "%d\n", value_copy);
}

/*
 * value_store()
 *
 * When user space runs:
 *
 *      echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
 *
 * the kernel calls this function.
 *
 * The sysfs store function format is usually:
 *
 *      static ssize_t xxx_store(struct device *dev,
 *                               struct device_attribute *attr,
 *                               const char *buf,
 *                               size_t count)
 *
 * Return value:
 *
 *      On success, usually return count.
 *      On failure, return a negative error code.
 */
static ssize_t value_store(struct device *dev,
                           struct device_attribute *attr,
                           const char *buf,
                           size_t count)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);

    /*
     * new_value stores the new value passed from user space.
     */
    int new_value;

    /*
     * ret stores the return value of kstrtoint().
     */
    int ret;

    /*
     * attr is not used in this example.
     */
    (void)attr;

    /*
     * kstrtoint()
     *
     * Convert the user-space input string into an integer.
     *
     * For example:
     *
     *      "123\n" -> 123
     *
     * The second parameter, 10, means base 10.
     */
    ret = kstrtoint(buf, 10, &new_value);
    if (ret)
        return ret;

    /*
     * Lock before updating value.
     */
    mutex_lock(&data->lock);

    data->value = new_value;
    data->counter++;

    mutex_unlock(&data->lock);

    /*
     * dev_info() prints a log message with device information.
     *
     * You can see it by using dmesg.
     */
    dev_info(dev, "value updated to %d\n", new_value);

    /*
     * Return count on success.
     */
    return count;
}

/*
 * enabled_show()
 *
 * Read the enabled state.
 *
 *      cat enabled
 *
 * The output will be:
 *
 *      0
 *
 * or:
 *
 *      1
 */
static ssize_t enabled_show(struct device *dev,
                            struct device_attribute *attr,
                            char *buf)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);
    bool enabled_copy;

    (void)attr;

    mutex_lock(&data->lock);

    data->counter++;
    enabled_copy = data->enabled;

    mutex_unlock(&data->lock);

    return scnprintf(buf, PAGE_SIZE, "%d\n", enabled_copy ? 1 : 0);
}

/*
 * enabled_store()
 *
 * Set the enabled state.
 *
 * Common boolean input formats are supported:
 *
 *      echo 1     > enabled
 *      echo 0     > enabled
 *      echo true  > enabled
 *      echo false > enabled
 *      echo yes   > enabled
 *      echo no    > enabled
 */
static ssize_t enabled_store(struct device *dev,
                             struct device_attribute *attr,
                             const char *buf,
                             size_t count)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);
    bool new_enabled;
    int ret;

    (void)attr;

    /*
     * kstrtobool()
     *
     * Convert the user-space input string into a boolean value.
     */
    ret = kstrtobool(buf, &new_enabled);
    if (ret)
        return ret;

    mutex_lock(&data->lock);

    data->enabled = new_enabled;
    data->counter++;

    mutex_unlock(&data->lock);

    dev_info(dev, "enabled updated to %d\n", new_enabled ? 1 : 0);

    return count;
}

/*
 * counter_show()
 *
 * Show the current counter value.
 *
 * This counter helps us observe how many times sysfs attributes
 * have been accessed.
 */
static ssize_t counter_show(struct device *dev,
                            struct device_attribute *attr,
                            char *buf)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);
    unsigned long counter_copy;

    (void)attr;

    mutex_lock(&data->lock);

    /*
     * Do not increase counter here.
     *
     * Otherwise, every time user space runs:
     *
     *      cat counter
     *
     * the counter value would change.
     *
     * That would make beginner testing more confusing.
     */
    counter_copy = data->counter;

    mutex_unlock(&data->lock);

    return scnprintf(buf, PAGE_SIZE, "%lu\n", counter_copy);
}

/*
 * reset_store()
 *
 * reset is a write-only attribute.
 *
 * Usage:
 *
 *      echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
 *
 * or:
 *
 *      echo reset | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
 *
 * It resets value, enabled, and counter to their initial states.
 */
static ssize_t reset_store(struct device *dev,
                           struct device_attribute *attr,
                           const char *buf,
                           size_t count)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);

    (void)attr;

    /*
     * sysfs_streq()
     *
     * Compare a sysfs input string with an expected string.
     *
     * It automatically handles the trailing newline.
     *
     * For example:
     *
     *      echo 1 > reset
     *
     * buf may actually be "1\n",
     * but sysfs_streq(buf, "1") still returns true.
     */
    if (!sysfs_streq(buf, "1") && !sysfs_streq(buf, "reset"))
        return -EINVAL;

    mutex_lock(&data->lock);

    data->value = 0;
    data->enabled = false;
    data->counter = 0;

    mutex_unlock(&data->lock);

    dev_info(dev, "software state reset\n");

    return count;
}

/*
 * info_show()
 *
 * Show overall information about this software platform device.
 *
 * This attribute helps you confirm:
 *
 *      Whether probe() succeeded
 *      Whether private data is saved correctly
 *      What dev_name(dev) is
 *      What the platform_device name/id is
 */
static ssize_t info_show(struct device *dev,
                         struct device_attribute *attr,
                         char *buf)
{
    struct simple_sw_platform_data *data = dev_get_drvdata(dev);

    /*
     * to_platform_device()
     *
     * This dev is actually the dev member inside a platform_device.
     *
     * Therefore, we can use to_platform_device() to convert it back
     * to struct platform_device.
     */
    struct platform_device *pdev = to_platform_device(dev);

    int value_copy;
    bool enabled_copy;
    unsigned long counter_copy;

    (void)attr;

    mutex_lock(&data->lock);

    data->counter++;

    value_copy = data->value;
    enabled_copy = data->enabled;
    counter_copy = data->counter;

    mutex_unlock(&data->lock);

    return scnprintf(buf, PAGE_SIZE,
                     "simple software platform device\n"
                     "--------------------------------\n"
                     "device name : %s\n"
                     "driver name : %s\n"
                     "pdev name   : %s\n"
                     "pdev id     : %d\n"
                     "value       : %d\n"
                     "enabled     : %d\n"
                     "counter     : %lu\n",
                     dev_name(dev),
                     DRIVER_NAME,
                     pdev->name,
                     pdev->id,
                     value_copy,
                     enabled_copy ? 1 : 0,
                     counter_copy);
}

/*
 * DEVICE_ATTR_RW(value)
 *
 * This macro creates:
 *
 *      value_show()
 *      value_store()
 *
 * The sysfs attribute name will be:
 *
 *      value
 *
 * The permission is roughly:
 *
 *      owner read/write
 *      group read
 *      others read
 */
static DEVICE_ATTR_RW(value);

/*
 * Create the read/write attribute:
 *
 *      enabled
 */
static DEVICE_ATTR_RW(enabled);

/*
 * Create the read-only attribute:
 *
 *      counter
 */
static DEVICE_ATTR_RO(counter);

/*
 * Create the write-only attribute:
 *
 *      reset
 */
static DEVICE_ATTR_WO(reset);

/*
 * Create the read-only attribute:
 *
 *      info
 */
static DEVICE_ATTR_RO(info);

/*
 * simple_sw_platform_attrs
 *
 * Collect all sysfs attributes that should be created into one array.
 */
static struct attribute *simple_sw_platform_attrs[] = {
    &dev_attr_value.attr,
    &dev_attr_enabled.attr,
    &dev_attr_counter.attr,
    &dev_attr_reset.attr,
    &dev_attr_info.attr,
    NULL,
};

/*
 * simple_sw_platform_attr_group
 *
 * sysfs_create_group() uses this group to create a set of attributes.
 */
static const struct attribute_group simple_sw_platform_attr_group = {
    .attrs = simple_sw_platform_attrs,
};

/*
 * simple_sw_platform_probe()
 *
 * This is the most important function in a platform driver.
 *
 * After a platform_device and platform_driver match successfully,
 * the kernel platform bus calls probe().
 *
 * In a real hardware driver, probe() usually does:
 *
 *      1. Allocate driver private data.
 *      2. Get memory resources.
 *      3. ioremap the register base.
 *      4. Get IRQ.
 *      5. Get GPIO.
 *      6. Initialize hardware.
 *      7. Register a subsystem device, such as input/hwmon/iio.
 *
 * This software-only example only does:
 *
 *      1. Allocate private data.
 *      2. Initialize software state.
 *      3. Call platform_set_drvdata().
 *      4. Create sysfs attributes.
 */
static int simple_sw_platform_probe(struct platform_device *pdev)
{
    /*
     * data is the private data for this platform device instance.
     */
    struct simple_sw_platform_data *data;

    /*
     * ret stores the return value of sysfs_create_group().
     */
    int ret;

    /*
     * dev_info()
     *
     * Similar to pr_info(), but dev_info() also includes device information.
     */
    dev_info(&pdev->dev, "probe called\n");

    /*
     * devm_kzalloc()
     *
     * This is device-managed memory allocation.
     *
     * kzalloc:
     *      Allocate memory and clear it to zero.
     *
     * devm:
     *      The allocated memory is attached to this device.
     *      When the device is removed, the kernel automatically frees it.
     *
     * Therefore, remove() does not need to manually call kfree(data).
     *
     * devm_kzalloc() is commonly used in real drivers.
     */
    data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
    if (!data)
        return -ENOMEM;

    /*
     * Initialize private data.
     */
    data->dev = &pdev->dev;
    data->value = 0;
    data->enabled = false;
    data->counter = 0;

    /*
     * Initialize the mutex.
     */
    mutex_init(&data->lock);

    /*
     * platform_set_drvdata()
     *
     * Attach the private data to the platform_device.
     *
     * Later, the driver can get this data back by using:
     *
     *      platform_get_drvdata(pdev)
     *
     * or:
     *
     *      dev_get_drvdata(&pdev->dev)
     *
     * This is similar to the file->private_data concept:
     *
     *      file->private_data:
     *          State for each opened file.
     *
     *      platform_set_drvdata:
     *          State for each device instance.
     */
    platform_set_drvdata(pdev, data);

    /*
     * Create the sysfs attribute group.
     *
     * After success, the following files appear:
     *
     *      /sys/bus/platform/devices/simple_sw_platform.0/value
     *      /sys/bus/platform/devices/simple_sw_platform.0/enabled
     *      /sys/bus/platform/devices/simple_sw_platform.0/counter
     *      /sys/bus/platform/devices/simple_sw_platform.0/reset
     *      /sys/bus/platform/devices/simple_sw_platform.0/info
     */
    ret = sysfs_create_group(&pdev->dev.kobj,
                             &simple_sw_platform_attr_group);
    if (ret) {
        dev_err(&pdev->dev, "failed to create sysfs group, ret=%d\n", ret);
        return ret;
    }

    dev_info(&pdev->dev, "probe completed successfully\n");

    return 0;
}

/*
 * simple_sw_platform_remove()
 *
 * When the device is removed, the kernel calls remove().
 *
 * During module exit, the driver calls:
 *
 *      platform_device_unregister(simple_pdev)
 *
 * This causes the platform bus to call this remove() function.
 *
 * ------------------------------------------------------------
 *
 * Note:
 *
 * Newer and older Linux kernels use different return types for
 * platform_driver.remove.
 *
 * Older kernel:
 *
 *      int remove(struct platform_device *pdev)
 *
 * Newer kernel:
 *
 *      void remove(struct platform_device *pdev)
 *
 * Therefore, this example uses LINUX_VERSION_CODE for compatibility.
 */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
static void simple_sw_platform_remove(struct platform_device *pdev)
#else
static int simple_sw_platform_remove(struct platform_device *pdev)
#endif
{
    /*
     * Get back the private data saved during probe().
     *
     * This is only for demonstration.
     *
     * Because data was allocated by devm_kzalloc(),
     * we do not need to manually call kfree().
     */
    struct simple_sw_platform_data *data = platform_get_drvdata(pdev);

    dev_info(&pdev->dev, "remove called\n");

    /*
     * Remove sysfs attributes.
     *
     * If probe() calls sysfs_create_group(),
     * remove() should call sysfs_remove_group().
     */
    sysfs_remove_group(&pdev->dev.kobj,
                       &simple_sw_platform_attr_group);

    /*
     * Print the final software state.
     */
    if (data) {
        mutex_lock(&data->lock);

        dev_info(&pdev->dev,
                 "final state: value=%d enabled=%d counter=%lu\n",
                 data->value,
                 data->enabled ? 1 : 0,
                 data->counter);

        mutex_unlock(&data->lock);
    }

    /*
     * Data allocated by devm_kzalloc() does not need manual kfree().
     *
     * After device remove is complete, devm resources are automatically freed.
     */

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 11, 0)
    /*
     * Older kernel remove() needs to return int.
     */
    return 0;
#endif
}

/*
 * simple_sw_platform_driver
 *
 * This is the platform_driver structure.
 *
 * The core of a platform driver is this structure.
 */
static struct platform_driver simple_sw_platform_driver = {
    /*
     * probe:
     *
     * Called after the device and driver match successfully.
     */
    .probe = simple_sw_platform_probe,

    /*
     * remove:
     *
     * Called when the device is removed.
     */
    .remove = simple_sw_platform_remove,

    /*
     * driver:
     *
     * Generic device driver information is stored here.
     */
    .driver = {
        /*
         * name is important.
         *
         * This name must match the platform_device name.
         *
         * In this example, the platform_device name is also:
         *
         *      simple_sw_platform
         *
         * Therefore, the platform bus can match them.
         */
        .name = DRIVER_NAME,

        /*
         * owner points to THIS_MODULE.
         */
        .owner = THIS_MODULE,
    },
};

/*
 * simple_sw_platform_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * It does two things:
 *
 *      1. platform_driver_register()
 *      2. platform_device_register_simple()
 *
 * Order:
 *
 *      Register the driver first.
 *      Register the device second.
 *
 * After the device is registered, the platform bus finds that the
 * driver name matches the device name, so it calls probe().
 */
static int __init simple_sw_platform_init(void)
{
    int ret;

    pr_info("simple_sw_platform: module init\n");

    /*
     * Register the platform driver.
     *
     * Note:
     *
     * This step only attaches the driver to the platform bus.
     * It does not always call probe() immediately.
     *
     * probe() is called only when a matching platform_device appears.
     */
    ret = platform_driver_register(&simple_sw_platform_driver);
    if (ret) {
        pr_err("simple_sw_platform: failed to register platform driver, ret=%d\n",
               ret);
        return ret;
    }

    /*
     * Manually create a software platform_device.
     *
     * platform_device_register_simple(name, id, resources, num_resources)
     *
     * name:
     *      Device name.
     *      It must match platform_driver.driver.name.
     *
     * id:
     *      Device ID.
     *      Here we use 0, so the sysfs device name becomes:
     *
     *          simple_sw_platform.0
     *
     * resources:
     *      Hardware resources of this device.
     *      For example, memory address or IRQ.
     *
     *      This software-only example has no hardware resource,
     *      so we pass NULL.
     *
     * num_resources:
     *      Number of resources.
     *      There is no resource, so we pass 0.
     */
    simple_pdev = platform_device_register_simple(DRIVER_NAME,
                                                  0,
                                                  NULL,
                                                  0);
    if (IS_ERR(simple_pdev)) {
        ret = PTR_ERR(simple_pdev);

        pr_err("simple_sw_platform: failed to register platform device, ret=%d\n",
               ret);

        /*
         * If device creation fails, unregister the driver that was
         * already registered earlier.
         */
        platform_driver_unregister(&simple_sw_platform_driver);

        simple_pdev = NULL;

        return ret;
    }

    pr_info("simple_sw_platform: module loaded\n");
    pr_info("simple_sw_platform: sysfs path: /sys/bus/platform/devices/%s.0/\n",
            DRIVER_NAME);

    return 0;
}

/*
 * simple_sw_platform_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Cleanup order:
 *
 *      1. platform_device_unregister()
 *      2. platform_driver_unregister()
 *
 * Why unregister the device first?
 *
 * Because unregistering the device triggers driver remove().
 *
 * After remove() finishes, unregister the driver.
 */
static void __exit simple_sw_platform_exit(void)
{
    pr_info("simple_sw_platform: module exit\n");

    /*
     * Remove the software platform_device.
     *
     * This triggers simple_sw_platform_remove().
     */
    if (simple_pdev) {
        platform_device_unregister(simple_pdev);
        simple_pdev = NULL;
    }

    /*
     * Remove the platform driver.
     */
    platform_driver_unregister(&simple_sw_platform_driver);

    pr_info("simple_sw_platform: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_sw_platform_init() when insmod is used.
 */
module_init(simple_sw_platform_init);

/*
 * Tell the kernel to execute simple_sw_platform_exit() when rmmod is used.
 */
module_exit(simple_sw_platform_exit);

/*
 * Declare the module license.
 */
MODULE_LICENSE("GPL");

/*
 * Declare the module author.
 */
MODULE_AUTHOR("Zale Study Example");

/*
 * Declare the module description.
 */
MODULE_DESCRIPTION("Software-only platform driver example for Linux driver study");
