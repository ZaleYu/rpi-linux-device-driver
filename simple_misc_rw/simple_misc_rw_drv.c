/*
 * simple_misc_rw_drv.c
 *
 * This is a very basic Linux misc device + read/write example.
 *
 * A misc device is still a type of char device.
 *
 * The difference is:
 *
 *      The misc framework simplifies many common char driver steps.
 *
 * ------------------------------------------------------------
 *
 * Normal char driver flow:
 *
 *      alloc_chrdev_region()
 *      cdev_init()
 *      cdev_add()
 *      class_create()
 *      device_create()
 *
 * Misc device flow:
 *
 *      misc_register()
 *
 * Therefore, if you only want to create a simple device node like:
 *
 *      /dev/simple_misc_rw
 *
 * a misc device is much simpler than a full char driver.
 *
 * ------------------------------------------------------------
 *
 * Learning goals:
 *
 * 1. Create a misc device after insmod:
 *
 *      /dev/simple_misc_rw
 *
 * 2. Allow user space to write data to the driver:
 *
 *      echo "hello misc" | sudo tee /dev/simple_misc_rw
 *
 * 3. Allow user space to read data back from the driver:
 *
 *      cat /dev/simple_misc_rw
 *
 * 4. Understand that a misc device still uses file_operations:
 *
 *      open()
 *      read()
 *      write()
 *      release()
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
 * - platform driver
 */

#include <linux/module.h>       /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>       /* pr_info, pr_err */
#include <linux/init.h>         /* __init, __exit */
#include <linux/fs.h>           /* struct file_operations */
#include <linux/miscdevice.h>   /* struct miscdevice, misc_register, misc_deregister */
#include <linux/uaccess.h>      /* copy_to_user, copy_from_user */
#include <linux/mutex.h>        /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/string.h>       /* memset */

/*
 * DEVICE_NAME is the device node name under /dev.
 *
 * After misc_register() succeeds, the kernel creates:
 *
 *      /dev/simple_misc_rw
 */
#define DEVICE_NAME "simple_misc_rw"

/*
 * DRIVER_BUFFER_SIZE is the size of the driver's internal buffer.
 *
 * This buffer stores data written from user space.
 *
 * For beginners, this example uses a fixed-size static buffer.
 *
 * It does not use:
 *
 *      kmalloc()
 *      ring buffer
 *      linked list
 */
#define DRIVER_BUFFER_SIZE 256

/*
 * kernel_buffer is the driver's internal data buffer.
 *
 * Write flow:
 *
 *      user buffer -> kernel_buffer
 *
 * Read flow:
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
 *      echo "hello" | sudo tee /dev/simple_misc_rw
 *
 * echo usually also writes a newline character '\n'.
 *
 * Therefore, data_len may become 6.
 */
static size_t data_len;

/*
 * buffer_lock protects:
 *
 *      kernel_buffer
 *      data_len
 *
 * Why do we need a lock?
 *
 * Because multiple processes may access the device at the same time.
 *
 * For example:
 *
 *      Process A is writing data.
 *      Process B is reading data.
 *
 * Without a lock, read() and write() may access the same data
 * at the same time and cause race conditions.
 */
static DEFINE_MUTEX(buffer_lock);

/*
 * simple_misc_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_misc_rw", O_RDWR)
 *
 * This example does not need special initialization during open().
 *
 * Therefore, this function only prints a log message.
 */
static int simple_misc_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     *
     * The void casts avoid compiler warnings and also make it clear
     * that these parameters are intentionally unused.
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
    pr_info("simple_misc_rw: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_misc_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_misc_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a close log.
     */
    pr_info("simple_misc_rw: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_misc_read()
 *
 * This function is called when user space runs:
 *
 *      read(fd, user_buffer, count)
 *
 * It is also called when user space runs:
 *
 *      cat /dev/simple_misc_rw
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_misc_rw file.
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
static ssize_t simple_misc_read(struct file *file,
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
     */
    size_t bytes_to_read;

    /*
     * This example does not use file.
     */
    (void)file;

    /*
     * If user space wants to read 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Enter the critical section.
     *
     * Protect kernel_buffer and data_len.
     */
    mutex_lock(&buffer_lock);

    /*
     * If the current file position is already greater than or equal
     * to data_len, it means all data has already been read.
     *
     * Return 0 to indicate EOF.
     *
     * This is important for cat.
     *
     * cat keeps calling read() until read() returns 0.
     *
     * If this driver never returns 0, cat may keep reading forever.
     */
    if (*ppos >= data_len) {
        mutex_unlock(&buffer_lock);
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
         * copy_to_user() failure usually means user_buffer is invalid.
         */
        mutex_unlock(&buffer_lock);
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
     * Print a read log.
     */
    pr_info("simple_misc_rw: read %zu bytes\n", bytes_to_read);

    /*
     * Leave the critical section.
     */
    mutex_unlock(&buffer_lock);

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_misc_write()
 *
 * This function is called when user space runs:
 *
 *      write(fd, user_buffer, count)
 *
 * It is also called when user space runs:
 *
 *      echo "hello" | sudo tee /dev/simple_misc_rw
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
static ssize_t simple_misc_write(struct file *file,
                                 const char __user *user_buffer,
                                 size_t count,
                                 loff_t *ppos)
{
    /*
     * bytes_to_write means how many bytes will actually be copied
     * from user space into the driver buffer.
     */
    size_t bytes_to_write;

    /*
     * This example does not use file or ppos.
     */
    (void)file;
    (void)ppos;

    /*
     * If user space wants to write 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Reserve one byte for the string terminator '\0'.
     *
     * This example accepts at most:
     *
     *      DRIVER_BUFFER_SIZE - 1
     *
     * bytes.
     *
     * read/write are byte-stream operations and do not require '\0'
     * in real drivers.
     *
     * However, this beginner example keeps '\0' available because
     * it makes dmesg debugging with "%s" easier.
     */
    if (count >= DRIVER_BUFFER_SIZE) {
        pr_err("simple_misc_rw: input too large, max=%d bytes\n",
               DRIVER_BUFFER_SIZE - 1);
        return -EINVAL;
    }

    /*
     * Because the previous check guarantees:
     *
     *      count < DRIVER_BUFFER_SIZE
     *
     * this write operation will copy exactly count bytes.
     */
    bytes_to_write = count;

    /*
     * Enter the critical section.
     *
     * We are going to modify the driver's internal buffer.
     */
    mutex_lock(&buffer_lock);

    /*
     * Clear the whole kernel_buffer first.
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
         * copy_from_user() failure usually means user_buffer is invalid.
         */
        mutex_unlock(&buffer_lock);
        return -EFAULT;
    }

    /*
     * Update the valid data length.
     */
    data_len = bytes_to_write;

    /*
     * Print a write log.
     *
     * kernel_buffer is a char array.
     *
     * Because we cleared it with memset() before copy_from_user(),
     * there is a '\0' after the copied string data.
     *
     * Therefore, using "%s" is convenient for this string-based
     * learning example.
     *
     * Note:
     *
     * If user space writes binary data, "%s" is not suitable.
     */
    pr_info("simple_misc_rw: wrote %zu bytes, data=\"%s\"\n",
            bytes_to_write, kernel_buffer);

    /*
     * Leave the critical section.
     */
    mutex_unlock(&buffer_lock);

    /*
     * Return the number of bytes actually written.
     */
    return bytes_to_write;
}

/*
 * simple_misc_fops
 *
 * file_operations is the mapping table between user-space system calls
 * and driver functions.
 *
 * When user space calls:
 *
 *      open()
 *      read()
 *      write()
 *      close()
 *
 * the kernel uses this table to call the corresponding driver function.
 *
 * Even though this driver uses a misc device, it still needs to provide
 * file_operations.
 */
static const struct file_operations simple_misc_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_misc_rw", ...)
     * calls simple_misc_open().
     */
    .open = simple_misc_open,

    /*
     * close(fd)
     * calls simple_misc_release().
     */
    .release = simple_misc_release,

    /*
     * read(fd, buffer, count)
     * calls simple_misc_read().
     */
    .read = simple_misc_read,

    /*
     * write(fd, buffer, count)
     * calls simple_misc_write().
     */
    .write = simple_misc_write,
};

/*
 * simple_misc_device
 *
 * This is the core data structure of the misc device.
 *
 * misc_register() uses this structure to create:
 *
 *      /dev/simple_misc_rw
 */
static struct miscdevice simple_misc_device = {
    /*
     * Set minor to MISC_DYNAMIC_MINOR.
     *
     * This means:
     *
     *      Ask the misc framework to automatically allocate a minor number.
     *
     * This is the most common usage for misc devices.
     */
    .minor = MISC_DYNAMIC_MINOR,

    /*
     * name becomes the device node name under /dev.
     *
     * Therefore, this creates:
     *
     *      /dev/simple_misc_rw
     */
    .name = DEVICE_NAME,

    /*
     * fops points to our file_operations.
     *
     * When user space reads from or writes to /dev/simple_misc_rw,
     * the kernel calls the matching function in simple_misc_fops.
     */
    .fops = &simple_misc_fops,

    /*
     * mode sets the permission of /dev/simple_misc_rw.
     *
     * 0666 means:
     *
     *      Everyone can read and write this device node.
     *
     * This is convenient for a learning example.
     *
     * For a real product driver, permissions should be decided based on
     * security requirements.
     */
    .mode = 0666,
};

/*
 * simple_misc_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * For a misc device, initialization is simple:
 *
 *      misc_register()
 *
 * The driver does not need to manually call:
 *
 *      alloc_chrdev_region()
 *      cdev_add()
 *      class_create()
 *      device_create()
 */
static int __init simple_misc_init(void)
{
    /*
     * ret stores the return value of kernel APIs.
     */
    int ret;

    /*
     * Initialize the driver buffer.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * At the beginning, there is no valid data.
     */
    data_len = 0;

    /*
     * Register the misc device.
     *
     * After success, this creates:
     *
     *      /dev/simple_misc_rw
     */
    ret = misc_register(&simple_misc_device);
    if (ret) {
        pr_err("simple_misc_rw: failed to register misc device, ret=%d\n",
               ret);
        return ret;
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_misc_rw: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_misc_rw: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print the misc minor number.
     *
     * Because this driver uses MISC_DYNAMIC_MINOR,
     * the actual minor number is allocated by the kernel during
     * misc_register().
     */
    pr_info("simple_misc_rw: misc minor=%d\n", simple_misc_device.minor);

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_misc_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * For a misc device, cleanup is also simple:
 *
 *      misc_deregister()
 *
 * The driver does not need to manually call:
 *
 *      device_destroy()
 *      class_destroy()
 *      cdev_del()
 *      unregister_chrdev_region()
 */
static void __exit simple_misc_exit(void)
{
    /*
     * Unregister the misc device.
     *
     * This removes:
     *
     *      /dev/simple_misc_rw
     */
    misc_deregister(&simple_misc_device);

    /*
     * Print module unload message.
     */
    pr_info("simple_misc_rw: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_misc_init() when insmod is used.
 */
module_init(simple_misc_init);

/*
 * Tell the kernel to execute simple_misc_exit() when rmmod is used.
 */
module_exit(simple_misc_exit);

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
MODULE_DESCRIPTION("Simple misc device with read/write for Raspberry Pi 5 study");
