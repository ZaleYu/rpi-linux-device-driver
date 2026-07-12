/*
 * simple_sysfs_drv.c
 *
 * This is a basic Linux char driver + sysfs example.
 *
 * Learning goals:
 *
 * 1. Create a char device:
 *
 *      /dev/simple_sysfs
 *
 * 2. Create sysfs attributes:
 *
 *      /sys/class/simple_sysfs_class/simple_sysfs/value
 *      /sys/class/simple_sysfs_class/simple_sysfs/enable
 *      /sys/class/simple_sysfs_class/simple_sysfs/counter
 *      /sys/class/simple_sysfs_class/simple_sysfs/reset
 *
 * 3. User space can use cat and echo to read or modify driver state.
 *
 * This is a software-only driver.
 *
 * It does not need:
 *
 * - Raspberry Pi GPIO
 * - I2C
 * - SPI
 * - interrupt
 * - DTS
 * - overlay
 *
 * The main point of this example is not /dev read/write.
 *
 * The main point is to demonstrate how to expose internal driver
 * state to user space through sysfs.
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_create_file */
#include <linux/mutex.h>       /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it will create:
 *
 *      /dev/simple_sysfs
 */
#define DEVICE_NAME "simple_sysfs"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_sysfs_class/
 */
#define CLASS_NAME "simple_sysfs_class"

/*
 * struct simple_sysfs_data
 *
 * This structure stores the internal state of this driver.
 *
 * Because this is a software-only driver, we use a few variables
 * to simulate internal driver state that can be observed and controlled.
 */
struct simple_sysfs_data {
    /*
     * value is a normal integer variable.
     *
     * User space can read and write it through sysfs:
     *
     *      cat value
     *      echo 123 > value
     */
    int value;

    /*
     * enable is an on/off state.
     *
     * User space can read and write it through sysfs:
     *
     *      cat enable
     *      echo 1 > enable
     *      echo 0 > enable
     */
    bool enable;

    /*
     * counter records how many times a sysfs store function has been called.
     *
     * Each time user space writes to value, enable, or reset,
     * this counter is increased by 1.
     *
     * User space can only read counter.
     * It cannot directly write counter.
     */
    unsigned long counter;

    /*
     * lock protects value, enable, and counter.
     *
     * Why do we need a lock?
     *
     * Because multiple user-space processes may access sysfs at the same time:
     *
     *      echo 1 > value
     *      echo 0 > enable
     *      cat counter
     *
     * Without a lock, these accesses may cause race conditions.
     */
    struct mutex lock;
};

/*
 * dev_number stores the major number and minor number.
 *
 * major number:
 *      Identifies which driver handles this device.
 *
 * minor number:
 *      Identifies which device under the same driver is being used.
 *
 * This example creates only one device, so the minor number is 0.
 */
static dev_t dev_number;

/*
 * simple_sysfs_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 */
static struct cdev simple_sysfs_cdev;

/*
 * simple_sysfs_class represents:
 *
 *      /sys/class/simple_sysfs_class
 *
 * It is used together with device_create().
 */
static struct class *simple_sysfs_class;

/*
 * simple_sysfs_device represents the actual device object created
 * by device_create().
 *
 * It corresponds to:
 *
 *      /dev/simple_sysfs
 *
 * It also corresponds to:
 *
 *      /sys/class/simple_sysfs_class/simple_sysfs/
 */
static struct device *simple_sysfs_device;

/*
 * g_data is the global state of this driver.
 *
 * Because this example creates only one device, one global structure
 * is enough.
 *
 * If a driver supports multiple devices, a common design is to allocate
 * one private data structure for each device.
 */
static struct simple_sysfs_data g_data;

/*
 * simple_sysfs_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_sysfs", O_RDWR)
 *
 * This example focuses on sysfs, so open only prints a log message.
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_sysfs_open(struct inode *inode, struct file *file)
{
    /*
     * pr_info() prints a message to the kernel log.
     *
     * You can view it with:
     *
     *      dmesg
     *      dmesg -w
     */
    pr_info("simple_sysfs: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_sysfs_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_sysfs_release(struct inode *inode, struct file *file)
{
    /*
     * Print a close log.
     *
     * This helps us observe the open/close flow.
     */
    pr_info("simple_sysfs: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_sysfs_fops
 *
 * file_operations is the mapping table between the char driver and VFS.
 *
 * When user space calls open or close, the kernel uses this table
 * to call the corresponding driver function.
 *
 * This example focuses on sysfs, so read/write/ioctl are not implemented
 * for the /dev node.
 */
static const struct file_operations simple_sysfs_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_sysfs", ...)
     * calls simple_sysfs_open().
     */
    .open = simple_sysfs_open,

    /*
     * close(fd)
     * calls simple_sysfs_release().
     */
    .release = simple_sysfs_release,
};

/*
 * value_show()
 *
 * This function handles sysfs read for the value attribute.
 *
 * When user space runs:
 *
 *      cat /sys/class/simple_sysfs_class/simple_sysfs/value
 *
 * the kernel calls this function.
 *
 * Parameter explanation:
 *
 * dev:
 *      The device that owns this sysfs attribute.
 *
 * attr:
 *      The attribute being read.
 *
 * buf:
 *      The output buffer provided by the kernel.
 *
 * Return value:
 *
 *      The number of bytes written into buf.
 */
static ssize_t value_show(struct device *dev,
                          struct device_attribute *attr,
                          char *buf)
{
    /*
     * data points to this driver's private data.
     *
     * dev_get_drvdata(dev) gets back the data that was previously
     * attached to this device by dev_set_drvdata().
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * value_copy is a temporary copy of value.
     *
     * Why not directly read data->value inside sysfs_emit()?
     *
     * Because we want to read data->value while holding the lock,
     * then release the lock before formatting the output.
     */
    int value_copy;

    /*
     * Lock before reading value.
     */
    mutex_lock(&data->lock);

    /*
     * Copy the current value.
     */
    value_copy = data->value;

    /*
     * Unlock after reading value.
     */
    mutex_unlock(&data->lock);

    /*
     * sysfs_emit() is the recommended output helper for sysfs show functions.
     *
     * It is similar to snprintf(), but it is designed for sysfs output.
     *
     * Sysfs convention:
     *
     *      Each attribute output should usually end with '\n'.
     */
    return sysfs_emit(buf, "%d\n", value_copy);
}

/*
 * value_store()
 *
 * This function handles sysfs write for the value attribute.
 *
 * When user space runs:
 *
 *      echo 123 > /sys/class/simple_sysfs_class/simple_sysfs/value
 *
 * the kernel calls this function.
 *
 * Parameter explanation:
 *
 * dev:
 *      The device that owns this sysfs attribute.
 *
 * attr:
 *      The attribute being written.
 *
 * buf:
 *      The string written from user space.
 *
 * count:
 *      The number of bytes written from user space.
 *
 * Return value:
 *
 *      On success, sysfs store functions usually return count.
 *      This means the input data has been accepted.
 */
static ssize_t value_store(struct device *dev,
                           struct device_attribute *attr,
                           const char *buf,
                           size_t count)
{
    /*
     * Get the driver private data.
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * new_value stores the converted integer value.
     */
    int new_value;

    /*
     * ret stores the return value of kstrtoint().
     */
    int ret;

    /*
     * Sysfs input is a string, not an int.
     *
     * For example:
     *
     *      echo 123 > value
     *
     * The driver receives a string similar to:
     *
     *      "123\n"
     *
     * Therefore, we must use kstrtoint() to convert the string to int.
     *
     * The second parameter, 10, means base 10.
     */
    ret = kstrtoint(buf, 10, &new_value);
    if (ret < 0) {
        /*
         * If user space writes an invalid integer, for example:
         *
         *      echo abc > value
         *
         * kstrtoint() fails and returns an error code.
         */
        return ret;
    }

    /*
     * Lock before modifying driver state.
     */
    mutex_lock(&data->lock);

    /*
     * Update value.
     */
    data->value = new_value;

    /*
     * Increase counter by 1.
     *
     * This records that a sysfs store function was called.
     */
    data->counter++;

    /*
     * Unlock after updating driver state.
     */
    mutex_unlock(&data->lock);

    /*
     * Print a kernel log for observation.
     */
    pr_info("simple_sysfs: value set to %d\n", new_value);

    /*
     * Return count on success.
     */
    return count;
}

/*
 * DEVICE_ATTR_RW(value)
 *
 * This macro creates a read/write sysfs attribute.
 *
 * The attribute name will be:
 *
 *      value
 *
 * The kernel automatically looks for:
 *
 *      value_show()
 *      value_store()
 *
 * Therefore, the function names must follow this pattern:
 *
 *      <attribute_name>_show
 *      <attribute_name>_store
 */
static DEVICE_ATTR_RW(value);

/*
 * enable_show()
 *
 * This function handles:
 *
 *      cat /sys/class/simple_sysfs_class/simple_sysfs/enable
 *
 * This attribute is used to read the driver's enable state.
 */
static ssize_t enable_show(struct device *dev,
                           struct device_attribute *attr,
                           char *buf)
{
    /*
     * Get the driver private data.
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * enable_copy is a temporary copy of enable.
     */
    bool enable_copy;

    /*
     * Lock before reading enable.
     */
    mutex_lock(&data->lock);

    /*
     * Copy the enable state.
     */
    enable_copy = data->enable;

    /*
     * Unlock after reading enable.
     */
    mutex_unlock(&data->lock);

    /*
     * Output 1 or 0.
     *
     * enable_copy ? 1 : 0
     *
     * true  outputs 1
     * false outputs 0
     */
    return sysfs_emit(buf, "%d\n", enable_copy ? 1 : 0);
}

/*
 * enable_store()
 *
 * This function handles:
 *
 *      echo 1 > /sys/class/simple_sysfs_class/simple_sysfs/enable
 *      echo 0 > /sys/class/simple_sysfs_class/simple_sysfs/enable
 *
 * This attribute is used to modify the driver's enable state.
 */
static ssize_t enable_store(struct device *dev,
                            struct device_attribute *attr,
                            const char *buf,
                            size_t count)
{
    /*
     * Get the driver private data.
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * new_enable stores the converted boolean value.
     */
    bool new_enable;

    /*
     * ret stores the return value of kstrtobool().
     */
    int ret;

    /*
     * kstrtobool() converts the string written from user space
     * into a boolean value.
     *
     * Common accepted formats include:
     *
     *      echo 1 > enable
     *      echo 0 > enable
     *      echo y > enable
     *      echo n > enable
     *      echo true > enable
     *      echo false > enable
     */
    ret = kstrtobool(buf, &new_enable);
    if (ret < 0) {
        /*
         * If user space writes invalid content, for example:
         *
         *      echo abc > enable
         *
         * return an error.
         */
        return ret;
    }

    /*
     * Lock before modifying enable.
     */
    mutex_lock(&data->lock);

    /*
     * Update enable.
     */
    data->enable = new_enable;

    /*
     * Increase counter by 1.
     */
    data->counter++;

    /*
     * Unlock after updating enable.
     */
    mutex_unlock(&data->lock);

    /*
     * Print a kernel log.
     */
    pr_info("simple_sysfs: enable set to %d\n", new_enable ? 1 : 0);

    /*
     * Return count on success.
     */
    return count;
}

/*
 * Create a read/write sysfs attribute:
 *
 *      enable
 */
static DEVICE_ATTR_RW(enable);

/*
 * counter_show()
 *
 * This function handles:
 *
 *      cat /sys/class/simple_sysfs_class/simple_sysfs/counter
 *
 * This attribute is read-only.
 *
 * User space can read counter, but cannot write to counter.
 */
static ssize_t counter_show(struct device *dev,
                            struct device_attribute *attr,
                            char *buf)
{
    /*
     * Get the driver private data.
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * counter_copy is a temporary copy of counter.
     */
    unsigned long counter_copy;

    /*
     * Lock before reading counter.
     */
    mutex_lock(&data->lock);

    /*
     * Copy counter.
     */
    counter_copy = data->counter;

    /*
     * Unlock after reading counter.
     */
    mutex_unlock(&data->lock);

    /*
     * Output counter.
     */
    return sysfs_emit(buf, "%lu\n", counter_copy);
}

/*
 * DEVICE_ATTR_RO(counter)
 *
 * This macro creates a read-only sysfs attribute.
 *
 * The attribute name is:
 *
 *      counter
 *
 * The kernel automatically looks for:
 *
 *      counter_show()
 *
 * Because this attribute is read-only, counter_store() is not needed.
 */
static DEVICE_ATTR_RO(counter);

/*
 * reset_store()
 *
 * This function handles:
 *
 *      echo 1 > /sys/class/simple_sysfs_class/simple_sysfs/reset
 *
 * reset is a write-only attribute.
 *
 * Its purpose is to let user space trigger an action:
 *
 *      Set value to 0
 *      Set enable to false
 *      Increase counter by 1
 *
 * Note:
 *
 * This is a common sysfs design:
 *
 *      show          : read status
 *      store         : write configuration
 *      write-only    : trigger an action
 */
static ssize_t reset_store(struct device *dev,
                           struct device_attribute *attr,
                           const char *buf,
                           size_t count)
{
    /*
     * Get the driver private data.
     */
    struct simple_sysfs_data *data = dev_get_drvdata(dev);

    /*
     * do_reset stores whether user space really wants to reset.
     *
     * In this example:
     *
     *      echo 1 > reset    triggers reset
     *      echo 0 > reset    does nothing
     */
    bool do_reset;

    /*
     * ret stores the return value of kstrtobool().
     */
    int ret;

    /*
     * Convert the input string into a boolean value.
     */
    ret = kstrtobool(buf, &do_reset);
    if (ret < 0) {
        /*
         * If user space writes an invalid boolean value, return an error.
         */
        return ret;
    }

    /*
     * Only reset when do_reset is true.
     */
    if (do_reset) {
        /*
         * Lock before modifying multiple driver states.
         */
        mutex_lock(&data->lock);

        /*
         * Clear value to 0.
         */
        data->value = 0;

        /*
         * Clear enable to false.
         */
        data->enable = false;

        /*
         * Increase counter by 1.
         */
        data->counter++;

        /*
         * Unlock after modifying driver state.
         */
        mutex_unlock(&data->lock);

        /*
         * Print a kernel log.
         */
        pr_info("simple_sysfs: reset triggered\n");
    }

    /*
     * Return count on success.
     */
    return count;
}

/*
 * DEVICE_ATTR_WO(reset)
 *
 * This macro creates a write-only sysfs attribute.
 *
 * The attribute name is:
 *
 *      reset
 *
 * The kernel automatically looks for:
 *
 *      reset_store()
 *
 * Because this attribute is write-only, reset_show() is not needed.
 */
static DEVICE_ATTR_WO(reset);

/*
 * simple_sysfs_create_files()
 *
 * This helper function creates the sysfs files.
 *
 * Keeping this logic in a helper function makes simple_sysfs_init()
 * easier to read.
 */
static int simple_sysfs_create_files(struct device *dev)
{
    /*
     * ret stores the return value of device_create_file().
     */
    int ret;

    /*
     * Create the value attribute.
     *
     * After success, this file appears:
     *
     *      /sys/class/simple_sysfs_class/simple_sysfs/value
     */
    ret = device_create_file(dev, &dev_attr_value);
    if (ret < 0)
        return ret;

    /*
     * Create the enable attribute.
     */
    ret = device_create_file(dev, &dev_attr_enable);
    if (ret < 0)
        goto remove_value;

    /*
     * Create the counter attribute.
     */
    ret = device_create_file(dev, &dev_attr_counter);
    if (ret < 0)
        goto remove_enable;

    /*
     * Create the reset attribute.
     */
    ret = device_create_file(dev, &dev_attr_reset);
    if (ret < 0)
        goto remove_counter;

    /*
     * All attributes were created successfully.
     */
    return 0;

/*
 * If one step fails, remove the attributes that were already created.
 *
 * This is an important Linux driver error-handling concept:
 *
 *      If init fails halfway, clean up the resources that were
 *      already created.
 */
remove_counter:
    device_remove_file(dev, &dev_attr_counter);

remove_enable:
    device_remove_file(dev, &dev_attr_enable);

remove_value:
    device_remove_file(dev, &dev_attr_value);

    /*
     * Return the error code.
     */
    return ret;
}

/*
 * simple_sysfs_remove_files()
 *
 * This helper function removes the sysfs files.
 *
 * It must be called during module unload.
 */
static void simple_sysfs_remove_files(struct device *dev)
{
    /*
     * Remove the reset attribute.
     */
    device_remove_file(dev, &dev_attr_reset);

    /*
     * Remove the counter attribute.
     */
    device_remove_file(dev, &dev_attr_counter);

    /*
     * Remove the enable attribute.
     */
    device_remove_file(dev, &dev_attr_enable);

    /*
     * Remove the value attribute.
     */
    device_remove_file(dev, &dev_attr_value);
}

/*
 * simple_sysfs_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize driver state
 * 2. Allocate major/minor device number
 * 3. Initialize cdev
 * 4. Register cdev
 * 5. Create class
 * 6. Create device
 * 7. Attach driver private data to the device
 * 8. Create sysfs attributes
 */
static int __init simple_sysfs_init(void)
{
    /*
     * ret stores the return value of kernel APIs.
     */
    int ret;

    /*
     * Initialize driver state.
     */
    g_data.value = 0;

    /*
     * The default enable state is false.
     */
    g_data.enable = false;

    /*
     * The default counter value is 0.
     */
    g_data.counter = 0;

    /*
     * Initialize the mutex.
     */
    mutex_init(&g_data.lock);

    /*
     * Dynamically allocate a char device number.
     *
     * Parameters:
     *
     * &dev_number:
     *      Receives the allocated major/minor number.
     *
     * 0:
     *      The first minor number.
     *
     * 1:
     *      Create only one device.
     *
     * DEVICE_NAME:
     *      The name shown in /proc/devices.
     */
    ret = alloc_chrdev_region(&dev_number, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("simple_sysfs: failed to allocate device number\n");
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     */
    cdev_init(&simple_sysfs_cdev, &simple_sysfs_fops);

    /*
     * Set the cdev owner.
     */
    simple_sysfs_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     */
    ret = cdev_add(&simple_sysfs_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_sysfs: failed to add cdev\n");
        unregister_chrdev_region(dev_number, 1);
        return ret;
    }

    /*
     * Create a device class.
     *
     * The class_create() API changed after Linux kernel 6.4.
     *
     * Old API:
     *
     *      class_create(THIS_MODULE, CLASS_NAME)
     *
     * New API:
     *
     *      class_create(CLASS_NAME)
     */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    simple_sysfs_class = class_create(CLASS_NAME);
#else
    simple_sysfs_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * Check whether class_create() failed.
     */
    if (IS_ERR(simple_sysfs_class)) {
        pr_err("simple_sysfs: failed to create class\n");
        ret = PTR_ERR(simple_sysfs_class);
        goto err_cdev_del;
    }

    /*
     * Create the device.
     *
     * After success, this usually creates:
     *
     *      /dev/simple_sysfs
     *
     * It also creates:
     *
     *      /sys/class/simple_sysfs_class/simple_sysfs/
     */
    simple_sysfs_device = device_create(simple_sysfs_class,
                                        NULL,
                                        dev_number,
                                        NULL,
                                        DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_sysfs_device)) {
        pr_err("simple_sysfs: failed to create device\n");
        ret = PTR_ERR(simple_sysfs_device);
        goto err_class_destroy;
    }

    /*
     * Attach driver private data to the device.
     *
     * Later, inside value_show(), value_store(), enable_show(), and
     * other sysfs callbacks, we can use dev_get_drvdata(dev) to get
     * this data back.
     */
    dev_set_drvdata(simple_sysfs_device, &g_data);

    /*
     * Create sysfs attribute files.
     */
    ret = simple_sysfs_create_files(simple_sysfs_device);
    if (ret < 0) {
        pr_err("simple_sysfs: failed to create sysfs files\n");
        goto err_device_destroy;
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_sysfs: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_sysfs: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print the sysfs path.
     */
    pr_info("simple_sysfs: sysfs path /sys/class/%s/%s/\n",
            CLASS_NAME, DEVICE_NAME);

    /*
     * Print major and minor numbers.
     */
    pr_info("simple_sysfs: major=%d minor=%d\n",
            MAJOR(dev_number), MINOR(dev_number));

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;

/*
 * Error handling section.
 *
 * Common Linux driver init pattern:
 *
 * If one initialization step fails, jump to the correct label and release
 * the resources that were already created.
 */
err_device_destroy:
    device_destroy(simple_sysfs_class, dev_number);

err_class_destroy:
    class_destroy(simple_sysfs_class);

err_cdev_del:
    cdev_del(&simple_sysfs_cdev);
    unregister_chrdev_region(dev_number, 1);

    /*
     * Return the error code to tell insmod that module loading failed.
     */
    return ret;
}

/*
 * simple_sysfs_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * The cleanup order is usually the reverse of the init order:
 *
 * 1. Remove sysfs attributes
 * 2. Destroy device
 * 3. Destroy class
 * 4. Delete cdev
 * 5. Release device number
 */
static void __exit simple_sysfs_exit(void)
{
    /*
     * Remove sysfs files.
     */
    simple_sysfs_remove_files(simple_sysfs_device);

    /*
     * Remove /dev/simple_sysfs.
     */
    device_destroy(simple_sysfs_class, dev_number);

    /*
     * Remove /sys/class/simple_sysfs_class.
     */
    class_destroy(simple_sysfs_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_sysfs_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unload message.
     */
    pr_info("simple_sysfs: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_sysfs_init() when insmod is used.
 */
module_init(simple_sysfs_init);

/*
 * Tell the kernel to execute simple_sysfs_exit() when rmmod is used.
 */
module_exit(simple_sysfs_exit);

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
MODULE_DESCRIPTION("Simple char driver with sysfs attributes for Raspberry Pi 5 study");
