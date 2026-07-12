/*
 * simple_rw_drv.c
 *
 * This is a very basic Linux char driver + read/write example.
 *
 * Learning goals:
 *
 * 1. Create a char device after insmod:
 *
 *      /dev/simple_rw
 *
 * 2. Allow user space to write data into the driver.
 *
 * 3. Allow user space to read data back from the driver.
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
 *
 * ------------------------------------------------------------
 *
 * Basic test examples:
 *
 *      echo "hello" | sudo tee /dev/simple_rw
 *      cat /dev/simple_rw
 *
 * User-space write flow:
 *
 *      user buffer
 *          ↓
 *      copy_from_user()
 *          ↓
 *      kernel_buffer
 *
 * User-space read flow:
 *
 *      kernel_buffer
 *          ↓
 *      copy_to_user()
 *          ↓
 *      user buffer
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/mutex.h>       /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it will create:
 *
 *      /dev/simple_rw
 */
#define DEVICE_NAME "simple_rw"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * This class is mainly used with device_create().
 *
 * With udev, it helps automatically create:
 *
 *      /dev/simple_rw
 */
#define CLASS_NAME "simple_rw_class"

/*
 * DRIVER_BUFFER_SIZE is the size of the driver's internal buffer.
 *
 * This example does not use kmalloc().
 *
 * Instead, it uses a fixed-size static buffer.
 *
 * This is easier for beginners to understand.
 */
#define DRIVER_BUFFER_SIZE 256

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
 * simple_rw_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 *
 * After cdev_add(), user-space file operations can be routed to
 * this driver's open/read/write/release functions.
 */
static struct cdev simple_rw_cdev;

/*
 * simple_rw_class represents:
 *
 *      /sys/class/simple_rw_class
 *
 * It is used together with device_create().
 *
 * With udev, this helps automatically create:
 *
 *      /dev/simple_rw
 */
static struct class *simple_rw_class;

/*
 * simple_rw_device represents the actual device object created
 * by device_create().
 *
 * It corresponds to:
 *
 *      /dev/simple_rw
 */
static struct device *simple_rw_device;

/*
 * kernel_buffer is the driver's internal data buffer.
 *
 * When user space writes data to the driver:
 *
 *      user buffer -> kernel_buffer
 *
 * When user space reads data from the driver:
 *
 *      kernel_buffer -> user buffer
 */
static char kernel_buffer[DRIVER_BUFFER_SIZE];

/*
 * data_len records how many valid bytes are currently stored
 * in kernel_buffer.
 *
 * For example:
 *
 *      echo "hello" > /dev/simple_rw
 *
 * data_len may become 6 because echo usually also writes '\n'.
 */
static size_t data_len;

/*
 * rw_lock protects:
 *
 *      kernel_buffer
 *      data_len
 *
 * Why do we need a lock?
 *
 * Because multiple user-space processes may access /dev/simple_rw
 * at the same time.
 *
 * For example:
 *
 *      Process A is writing data.
 *      Process B is reading data.
 *
 * Without a lock, one process may read the buffer while another process
 * is modifying it.
 */
static DEFINE_MUTEX(rw_lock);

/*
 * simple_rw_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_rw", O_RDWR)
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_rw_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     *
     * You can observe it with:
     *
     *      dmesg
     *      dmesg -w
     */
    pr_info("simple_rw: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_rw_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_rw_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_rw: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_rw_read()
 *
 * This function is called when user space runs:
 *
 *      read(fd, user_buffer, count)
 *
 * It is also called when user space runs:
 *
 *      cat /dev/simple_rw
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_rw file.
 *
 * user_buffer:
 *      The user-space destination buffer.
 *
 * count:
 *      The number of bytes user space wants to read.
 *
 * ppos:
 *      The current file position.
 *
 * Return value:
 *
 *      > 0 : number of bytes actually read
 *      = 0 : EOF, no more data to read
 *      < 0 : error code
 */
static ssize_t simple_rw_read(struct file *file,
                              char __user *user_buffer,
                              size_t count,
                              loff_t *ppos)
{
    /*
     * bytes_available means how many bytes are still available
     * starting from the current file position.
     */
    size_t bytes_available;

    /*
     * bytes_to_read means how many bytes will actually be copied
     * to user space in this read() call.
     *
     * It may be smaller than count.
     *
     * For example:
     *
     *      User space wants to read 1000 bytes.
     *      But the driver only has 10 bytes.
     *
     * In that case, this read() should only return 10 bytes.
     */
    size_t bytes_to_read;

    /*
     * This example does not use file.
     */
    (void)file;

    /*
     * Enter the critical section.
     *
     * Protect kernel_buffer and data_len.
     */
    mutex_lock(&rw_lock);

    /*
     * If the current file position is already greater than or equal
     * to data_len, it means all data has already been read.
     *
     * Returning 0 means EOF.
     *
     * This is important.
     *
     * Without this check, commands such as:
     *
     *      cat /dev/simple_rw
     *
     * may not stop correctly.
     */
    if (*ppos >= data_len) {
        mutex_unlock(&rw_lock);
        return 0;
    }

    /*
     * Calculate how many bytes are still available.
     *
     * Example:
     *
     *      data_len = 20
     *      *ppos    = 5
     *
     * Then:
     *
     *      bytes_available = 15
     */
    bytes_available = data_len - *ppos;

    /*
     * This read operation can copy at most:
     *
     * 1. count bytes requested by user space
     * 2. bytes_available bytes remaining in the driver buffer
     *
     * So we take the smaller value.
     */
    bytes_to_read = min(count, bytes_available);

    /*
     * copy_to_user() copies data from a kernel buffer to a user-space buffer.
     *
     * Note:
     *
     * The kernel must not directly write to user_buffer.
     *
     * Wrong:
     *
     *      memcpy(user_buffer, kernel_buffer, bytes_to_read);
     *
     * Correct:
     *
     *      copy_to_user(user_buffer, kernel_buffer, bytes_to_read);
     */
    if (copy_to_user(user_buffer, kernel_buffer + *ppos, bytes_to_read)) {
        /*
         * If user_buffer is an invalid user-space pointer,
         * copy_to_user() may fail.
         *
         * Return -EFAULT to report a bad memory access.
         */
        mutex_unlock(&rw_lock);
        return -EFAULT;
    }

    /*
     * Update the file position.
     *
     * If we do not update *ppos, consecutive read() calls may keep
     * reading the same data again and again.
     */
    *ppos += bytes_to_read;

    /*
     * Print the number of bytes read this time.
     */
    pr_info("simple_rw: read %zu bytes\n", bytes_to_read);

    /*
     * Leave the critical section.
     */
    mutex_unlock(&rw_lock);

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_rw_write()
 *
 * This function is called when user space runs:
 *
 *      write(fd, user_buffer, count)
 *
 * It is also called when user space runs:
 *
 *      echo "hello" > /dev/simple_rw
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_rw file.
 *
 * user_buffer:
 *      The user-space source buffer.
 *
 * count:
 *      The number of bytes user space wants to write.
 *
 * ppos:
 *      The current file position.
 *
 * Behavior of this simple example:
 *
 *      Every write replaces the old driver buffer content.
 *
 * For example:
 *
 *      First write : "hello"
 *      Second write: "abc"
 *
 * The next read returns:
 *
 *      "abc"
 *
 * not:
 *
 *      "helloabc"
 */
static ssize_t simple_rw_write(struct file *file,
                               const char __user *user_buffer,
                               size_t count,
                               loff_t *ppos)
{
    /*
     * bytes_to_write means how many bytes will actually be copied
     * from user space into the driver buffer.
     *
     * If user space writes more than DRIVER_BUFFER_SIZE bytes,
     * this driver keeps only the first DRIVER_BUFFER_SIZE bytes.
     */
    size_t bytes_to_write;

    /*
     * This example does not use file.
     */
    (void)file;

    /*
     * If user space writes 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * This write operation can copy at most DRIVER_BUFFER_SIZE bytes.
     *
     * min() returns the smaller value between:
     *
     *      count
     *      DRIVER_BUFFER_SIZE
     */
    bytes_to_write = min(count, (size_t)DRIVER_BUFFER_SIZE);

    /*
     * Enter the critical section.
     *
     * Protect kernel_buffer and data_len.
     */
    mutex_lock(&rw_lock);

    /*
     * Clear the whole kernel_buffer before writing new data.
     *
     * This is not strictly required.
     *
     * However, it makes beginner debugging easier because old data
     * will not remain in the buffer.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * copy_from_user() copies data from a user-space buffer into
     * a kernel buffer.
     *
     * Note:
     *
     * The kernel must not directly read user_buffer.
     *
     * Wrong:
     *
     *      memcpy(kernel_buffer, user_buffer, bytes_to_write);
     *
     * Correct:
     *
     *      copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
     */
    if (copy_from_user(kernel_buffer, user_buffer, bytes_to_write)) {
        /*
         * If user_buffer is an invalid user-space pointer,
         * copy_from_user() may fail.
         */
        mutex_unlock(&rw_lock);
        return -EFAULT;
    }

    /*
     * Update the valid data length in the driver buffer.
     */
    data_len = bytes_to_write;

    /*
     * Reset the file position to 0.
     *
     * In this simple example, every write replaces the old buffer content.
     *
     * Resetting the file position makes the behavior easier to understand:
     *
     *      write new data
     *      then read from the beginning
     */
    *ppos = 0;

    /*
     * Print the number of bytes written this time.
     */
    pr_info("simple_rw: wrote %zu bytes\n", bytes_to_write);

    /*
     * Leave the critical section.
     */
    mutex_unlock(&rw_lock);

    /*
     * Return the number of bytes actually written.
     *
     * User-space write() receives this return value.
     */
    return bytes_to_write;
}

/*
 * simple_rw_fops
 *
 * file_operations is the mapping table between the char driver
 * and the Linux VFS.
 *
 * When user space calls open/read/write/close, the kernel uses this table
 * to call the corresponding driver function.
 */
static const struct file_operations simple_rw_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_rw", ...)
     * calls simple_rw_open().
     */
    .open = simple_rw_open,

    /*
     * close(fd)
     * calls simple_rw_release().
     */
    .release = simple_rw_release,

    /*
     * read(fd, buffer, count)
     * calls simple_rw_read().
     */
    .read = simple_rw_read,

    /*
     * write(fd, buffer, count)
     * calls simple_rw_write().
     */
    .write = simple_rw_write,
};

/*
 * simple_rw_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize the internal driver buffer.
 * 2. Allocate major/minor device numbers.
 * 3. Initialize cdev.
 * 4. Register cdev.
 * 5. Create class.
 * 6. Create device node.
 *
 * After this function succeeds, user space should see:
 *
 *      /dev/simple_rw
 */
static int __init simple_rw_init(void)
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
     * Initialize the driver's internal buffer.
     *
     * At module load time, clear the buffer to 0.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * At the beginning, there is no valid data in the buffer.
     */
    data_len = 0;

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
        pr_err("simple_rw: failed to allocate device number\n");
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     *
     * This step only initializes the cdev object.
     *
     * The device is not fully registered into the kernel until cdev_add()
     * succeeds.
     */
    cdev_init(&simple_rw_cdev, &simple_rw_fops);

    /*
     * Set the cdev owner.
     */
    simple_rw_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     *
     * After this succeeds, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_rw_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_rw: failed to add cdev\n");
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
     *
     * Raspberry Pi OS may use different kernel versions, so this example
     * uses LINUX_VERSION_CODE for compatibility.
     */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    simple_rw_class = class_create(CLASS_NAME);
#else
    simple_rw_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * class_create() returns an error pointer when it fails.
     *
     * Therefore, use IS_ERR() to check the result.
     */
    if (IS_ERR(simple_rw_class)) {
        pr_err("simple_rw: failed to create class\n");
        cdev_del(&simple_rw_cdev);
        unregister_chrdev_region(dev_number, 1);
        return PTR_ERR(simple_rw_class);
    }

    /*
     * Create the device.
     *
     * After this succeeds, udev usually creates:
     *
     *      /dev/simple_rw
     */
    simple_rw_device = device_create(simple_rw_class,
                                     NULL,
                                     dev_number,
                                     NULL,
                                     DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_rw_device)) {
        pr_err("simple_rw: failed to create device\n");
        class_destroy(simple_rw_class);
        cdev_del(&simple_rw_cdev);
        unregister_chrdev_region(dev_number, 1);
        return PTR_ERR(simple_rw_device);
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_rw: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_rw: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print major and minor numbers.
     *
     * This helps beginners understand the char device number.
     */
    pr_info("simple_rw: major=%d minor=%d\n",
            MAJOR(dev_number), MINOR(dev_number));

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_rw_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * The cleanup order is usually the reverse of the init order:
 *
 * 1. Destroy the device.
 * 2. Destroy the class.
 * 3. Delete cdev.
 * 4. Release the device number.
 */
static void __exit simple_rw_exit(void)
{
    /*
     * Remove /dev/simple_rw.
     */
    device_destroy(simple_rw_class, dev_number);

    /*
     * Remove /sys/class/simple_rw_class.
     */
    class_destroy(simple_rw_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_rw_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unload message.
     */
    pr_info("simple_rw: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_rw_init() when insmod is used.
 */
module_init(simple_rw_init);

/*
 * Tell the kernel to execute simple_rw_exit() when rmmod is used.
 */
module_exit(simple_rw_exit);

/*
 * Declare the module license.
 *
 * GPL is commonly used for Linux kernel modules.
 *
 * It also avoids some proprietary module warnings and allows access
 * to GPL-only kernel symbols.
 */
MODULE_LICENSE("GPL");

/*
 * Declare the module author.
 */
MODULE_AUTHOR("Zale Study Example");

/*
 * Declare the module description.
 */
MODULE_DESCRIPTION("Simple char driver with read/write for Raspberry Pi 5 study");
