/*
 * simple_ioctl_drv.c
 *
 * This is a minimal Linux char driver + ioctl example.
 *
 * Learning goals:
 *
 * 1. Create a device node:
 *
 *      /dev/simple_ioctl
 *
 * 2. Allow a user-space application to open this device.
 *
 * 3. Allow a user-space application to set an internal driver value
 *    through ioctl.
 *
 * 4. Allow a user-space application to get the internal driver value
 *    through ioctl.
 *
 * 5. Allow a user-space application to reset the internal driver value
 *    through ioctl.
 *
 * ------------------------------------------------------------
 *
 * What is ioctl?
 *
 * ioctl means:
 *
 *      input/output control
 *
 * In Linux drivers, ioctl is commonly used for commands that do not fit
 * well into normal read() and write() behavior.
 *
 * For example:
 *
 *      set configuration
 *      get configuration
 *      reset device state
 *      trigger a special operation
 *
 * In this example, ioctl is used to control one integer value stored
 * inside the driver.
 *
 * ------------------------------------------------------------
 *
 * This driver is a software-only driver.
 *
 * It does not need:
 *
 * - Raspberry Pi GPIO
 * - I2C
 * - SPI
 * - interrupt
 * - DTS
 * - overlay
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/mutex.h>       /* struct mutex, mutex_init, mutex_lock, mutex_unlock */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

#include "simple_ioctl.h"      /* ioctl command definitions shared by driver and app */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it creates:
 *
 *      /dev/simple_ioctl
 */
#define DEVICE_NAME "simple_ioctl"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_ioctl_class/
 *
 * This class is used together with device_create().
 *
 * It allows the kernel to notify udev to create:
 *
 *      /dev/simple_ioctl
 */
#define CLASS_NAME "simple_ioctl_class"

/*
 * dev_number stores the major number and minor number.
 *
 * A Linux device number has two parts:
 *
 *      major:
 *          Identifies which driver handles this device.
 *
 *      minor:
 *          Identifies which device under the same driver is being used.
 *
 * This example creates only one device, so the minor number is 0.
 */
static dev_t dev_number;

/*
 * simple_cdev is the core char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 *
 * After cdev_add(), user-space operations on /dev/simple_ioctl can be
 * routed to this driver's open/release/ioctl functions.
 */
static struct cdev simple_cdev;

/*
 * device_class is used to create:
 *
 *      /sys/class/simple_ioctl_class
 *
 * It is also used by device_create() to help create:
 *
 *      /dev/simple_ioctl
 */
static struct class *device_class;

/*
 * device_object represents the actual device object.
 *
 * In this example, it corresponds to:
 *
 *      /dev/simple_ioctl
 */
static struct device *device_object;

/*
 * driver_value is the internal software state stored by this driver.
 *
 * The user-space application can:
 *
 *      set it   by using SIMPLE_IOCTL_SET_VALUE
 *      get it   by using SIMPLE_IOCTL_GET_VALUE
 *      reset it by using SIMPLE_IOCTL_RESET
 */
static int driver_value;

/*
 * lock protects driver_value.
 *
 * Why do we need a lock?
 *
 * Because multiple user-space processes may open /dev/simple_ioctl
 * at the same time and call ioctl at the same time.
 *
 * Without a lock, driver_value may have race conditions.
 *
 * A mutex is suitable here because ioctl runs in process context,
 * and process context is allowed to sleep.
 */
static DEFINE_MUTEX(lock);

/*
 * simple_ioctl_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_ioctl", O_RDWR)
 */
static int simple_ioctl_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * pr_info() prints a message to the kernel log.
     *
     * You can observe it with:
     *
     *      dmesg
     *      dmesg -w
     */
    pr_info("simple_ioctl: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_ioctl_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 *
 * It is also called when the process exits and the file descriptor
 * is closed automatically.
 */
static int simple_ioctl_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a close log.
     *
     * This helps you observe the open/close flow.
     */
    pr_info("simple_ioctl: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_ioctl_cmd()
 *
 * This is the most important function in this example.
 *
 * This function is called when user space runs:
 *
 *      ioctl(fd, command, argument)
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_ioctl file.
 *
 * cmd:
 *      The ioctl command passed from the user-space application.
 *
 * arg:
 *      The argument passed from the user-space application.
 *
 * Important:
 *
 * arg is unsigned long in the kernel.
 *
 * If the user-space application passes a pointer, the driver must convert
 * arg to a user pointer type and then use:
 *
 *      copy_from_user()
 *      copy_to_user()
 *
 * The driver must not directly dereference a user-space pointer.
 */
static long simple_ioctl_cmd(struct file *file, unsigned int cmd, unsigned long arg)
{
    /*
     * temp_value is a temporary variable.
     *
     * SET_VALUE:
     *
     *      copy the value from user space into temp_value
     *      then store temp_value into driver_value
     *
     * GET_VALUE:
     *
     *      copy driver_value into temp_value
     *      then copy temp_value back to user space
     */
    int temp_value;

    /*
     * This example does not use file directly.
     */
    (void)file;

    /*
     * First, check whether the magic number is correct.
     *
     * _IOC_TYPE(cmd) extracts the magic number from the ioctl command.
     *
     * If the magic number is not SIMPLE_IOCTL_MAGIC, this command does
     * not belong to this driver.
     */
    if (_IOC_TYPE(cmd) != SIMPLE_IOCTL_MAGIC) {
        pr_err("simple_ioctl: invalid ioctl magic\n");
        return -ENOTTY;
    }

    /*
     * Enter the critical section.
     *
     * This prevents multiple processes from modifying driver_value
     * at the same time.
     */
    mutex_lock(&lock);

    /*
     * Handle different ioctl commands.
     */
    switch (cmd) {

    case SIMPLE_IOCTL_SET_VALUE:
        /*
         * SIMPLE_IOCTL_SET_VALUE:
         *
         * The user-space application passes one int value to the driver.
         *
         * In this case, arg is a user-space pointer.
         *
         * Do not do this:
         *
         *      temp_value = *(int *)arg;
         *
         * That would directly dereference a user-space pointer in
         * kernel space, which is unsafe and incorrect.
         *
         * Correct method:
         *
         *      copy_from_user()
         */
        if (copy_from_user(&temp_value, (int __user *)arg, sizeof(temp_value))) {
            /*
             * copy_from_user() failure usually means the user pointer
             * is invalid.
             */
            mutex_unlock(&lock);
            return -EFAULT;
        }

        /*
         * Store the value received from user space into the internal
         * driver state.
         */
        driver_value = temp_value;

        /*
         * Print a log for observation.
         */
        pr_info("simple_ioctl: SET_VALUE = %d\n", driver_value);

        /*
         * break means this command has been handled.
         */
        break;

    case SIMPLE_IOCTL_GET_VALUE:
        /*
         * SIMPLE_IOCTL_GET_VALUE:
         *
         * The user-space application wants to read one int value
         * from the driver.
         */
        temp_value = driver_value;

        /*
         * Copy temp_value from kernel space back to user space.
         *
         * Important:
         *
         * The driver must not directly write to the user-space pointer.
         *
         * Correct method:
         *
         *      copy_to_user()
         */
        if (copy_to_user((int __user *)arg, &temp_value, sizeof(temp_value))) {
            /*
             * copy_to_user() failure usually means the user buffer
             * is invalid.
             */
            mutex_unlock(&lock);
            return -EFAULT;
        }

        /*
         * Print a log to observe whether GET_VALUE was called.
         */
        pr_info("simple_ioctl: GET_VALUE = %d\n", temp_value);

        /*
         * break means this command has been handled.
         */
        break;

    case SIMPLE_IOCTL_RESET:
        /*
         * SIMPLE_IOCTL_RESET:
         *
         * This command does not need user data.
         *
         * It only resets driver_value to 0.
         */
        driver_value = 0;

        /*
         * Print a log to observe whether reset happened.
         */
        pr_info("simple_ioctl: RESET value to 0\n");

        /*
         * break means this command has been handled.
         */
        break;

    default:
        /*
         * If cmd is not supported by this driver, return -ENOTTY.
         *
         * -ENOTTY is commonly used by ioctl.
         *
         * It means:
         *
         *      Inappropriate ioctl for device
         */
        mutex_unlock(&lock);
        return -ENOTTY;
    }

    /*
     * Leave the critical section.
     */
    mutex_unlock(&lock);

    /*
     * Return 0 to indicate ioctl success.
     */
    return 0;
}

/*
 * simple_fops
 *
 * file_operations is the bridge between the Linux VFS and this char driver.
 *
 * When user space calls:
 *
 *      open()
 *      ioctl()
 *      close()
 *
 * the kernel uses this table to call the corresponding driver function.
 */
static const struct file_operations simple_fops = {
    /*
     * owner is set to THIS_MODULE.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_ioctl", ...)
     * calls simple_ioctl_open().
     */
    .open = simple_ioctl_open,

    /*
     * close(fd)
     * calls simple_ioctl_release().
     */
    .release = simple_ioctl_release,

    /*
     * ioctl(fd, cmd, arg)
     * calls simple_ioctl_cmd().
     *
     * Modern Linux kernels usually use unlocked_ioctl.
     */
    .unlocked_ioctl = simple_ioctl_cmd,
};

/*
 * simple_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Allocate a major/minor device number.
 * 2. Initialize cdev.
 * 3. Add cdev to the kernel.
 * 4. Create a class.
 * 5. Create a device node.
 *
 * After this function succeeds, user space should see:
 *
 *      /dev/simple_ioctl
 */
static int __init simple_init(void)
{
    /*
     * ret stores the return value of kernel APIs.
     *
     * Common Linux kernel convention:
     *
     *      ret == 0 : success
     *      ret < 0  : failure
     */
    int ret;

    /*
     * Initialize driver_value.
     *
     * When the module is first loaded, the default value is 0.
     */
    driver_value = 0;

    /*
     * alloc_chrdev_region() dynamically allocates a device number.
     *
     * Parameter explanation:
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
        pr_err("simple_ioctl: failed to allocate char device number\n");
        return ret;
    }

    /*
     * cdev_init() initializes cdev.
     *
     * The second argument is file_operations.
     *
     * This step only initializes the structure.
     * It has not registered the device into the kernel yet.
     */
    cdev_init(&simple_cdev, &simple_fops);

    /*
     * Set the cdev owner.
     */
    simple_cdev.owner = THIS_MODULE;

    /*
     * cdev_add() adds cdev into the kernel.
     *
     * From this point, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_ioctl: failed to add cdev\n");
        unregister_chrdev_region(dev_number, 1);
        return ret;
    }

    /*
     * class_create() creates a device class.
     *
     * Note:
     *
     * The class_create() API changed after Linux kernel 6.4.
     *
     * Old API:
     *
     *      class_create(THIS_MODULE, name)
     *
     * New API:
     *
     *      class_create(name)
     *
     * Raspberry Pi OS may use different kernel versions, so this example
     * uses LINUX_VERSION_CODE for compatibility.
     */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    device_class = class_create(CLASS_NAME);
#else
    device_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * IS_ERR() checks whether class_create() failed.
     *
     * Some kernel APIs do not return NULL on failure.
     * Instead, they return an encoded error pointer.
     */
    if (IS_ERR(device_class)) {
        pr_err("simple_ioctl: failed to create class\n");
        cdev_del(&simple_cdev);
        unregister_chrdev_region(dev_number, 1);
        return PTR_ERR(device_class);
    }

    /*
     * device_create() creates the device object.
     *
     * This usually makes udev automatically create:
     *
     *      /dev/simple_ioctl
     */
    device_object = device_create(device_class, NULL, dev_number, NULL, DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(device_object)) {
        pr_err("simple_ioctl: failed to create device\n");
        class_destroy(device_class);
        cdev_del(&simple_cdev);
        unregister_chrdev_region(dev_number, 1);
        return PTR_ERR(device_object);
    }

    /*
     * Print success messages.
     *
     * MAJOR(dev_number) extracts the major number.
     * MINOR(dev_number) extracts the minor number.
     */
    pr_info("simple_ioctl: module loaded\n");
    pr_info("simple_ioctl: created /dev/%s\n", DEVICE_NAME);
    pr_info("simple_ioctl: major=%d minor=%d\n",
            MAJOR(dev_number), MINOR(dev_number));

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * The cleanup order is usually the reverse of the init order:
 *
 * 1. Remove the device node.
 * 2. Remove the class.
 * 3. Remove cdev.
 * 4. Release the major/minor device number.
 */
static void __exit simple_exit(void)
{
    /*
     * Remove:
     *
     *      /dev/simple_ioctl
     */
    device_destroy(device_class, dev_number);

    /*
     * Remove:
     *
     *      /sys/class/simple_ioctl_class
     */
    class_destroy(device_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_cdev);

    /*
     * Release the device number allocated by alloc_chrdev_region().
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unloaded message.
     */
    pr_info("simple_ioctl: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_init() when insmod is used.
 */
module_init(simple_init);

/*
 * Tell the kernel to execute simple_exit() when rmmod is used.
 */
module_exit(simple_exit);

/*
 * Declare the module license.
 *
 * If this is not GPL-compatible, the kernel may mark itself as tainted.
 */
MODULE_LICENSE("GPL");

/*
 * Declare the module author.
 */
MODULE_AUTHOR("Zale Study Example");

/*
 * Declare the module description.
 */
MODULE_DESCRIPTION("Simple char driver with ioctl for Raspberry Pi 5 study");
