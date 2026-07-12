/*
 * simple_poll_drv.c
 *
 * This is a very basic Linux char driver + poll example.
 *
 * Learning goals:
 *
 * 1. Create a char device:
 *
 *      /dev/simple_poll
 *
 * 2. Allow a user-space application to call poll() and wait until
 *    the driver has data available for reading.
 *
 * 3. Let the driver's .poll function tell user space:
 *
 *      Is this device currently readable?
 *
 * 4. After poll() wakes up the user-space application, the application
 *    calls read() to get the data from the driver.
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
 *
 * ------------------------------------------------------------
 *
 * poll is commonly used in event-based drivers.
 *
 * Examples:
 *
 * - UART driver:
 *      Notify the app when received data is available.
 *
 * - Sensor driver:
 *      Notify the app when a sensor event is ready.
 *
 * - Button driver:
 *      Notify the app when a button event happens.
 *
 * - Custom char driver:
 *      Notify the app when new data is available.
 *
 * ------------------------------------------------------------
 *
 * Basic poll flow:
 *
 *      user-space app
 *          ↓
 *      poll()
 *          ↓
 *      driver .poll()
 *          ↓
 *      poll_wait()
 *          ↓
 *      app sleeps if no data is available
 *          ↓
 *      another process writes data to the driver
 *          ↓
 *      driver write() calls wake_up_interruptible()
 *          ↓
 *      poll() wakes up
 *          ↓
 *      app calls read()
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/mutex.h>       /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/wait.h>        /* wait_queue_head_t, DECLARE_WAIT_QUEUE_HEAD, wake_up_interruptible */
#include <linux/poll.h>        /* poll_table, poll_wait, EPOLLIN, EPOLLRDNORM */
#include <linux/string.h>      /* memset, memcpy */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it will create:
 *
 *      /dev/simple_poll
 */
#define DEVICE_NAME "simple_poll"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_poll_class/
 */
#define CLASS_NAME "simple_poll_class"

/*
 * DRIVER_BUFFER_SIZE is the size of the driver's internal buffer.
 *
 * This example uses a fixed-size static buffer.
 *
 * For beginners, it is better to avoid kmalloc() and circular buffers
 * at this stage so we can focus on the poll mechanism itself.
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
 * simple_poll_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 *
 * After cdev_add(), user-space file operations can be routed to
 * this driver's open/read/write/poll/release functions.
 */
static struct cdev simple_poll_cdev;

/*
 * simple_poll_class represents:
 *
 *      /sys/class/simple_poll_class
 *
 * It is used together with device_create().
 *
 * With udev, this helps automatically create:
 *
 *      /dev/simple_poll
 */
static struct class *simple_poll_class;

/*
 * simple_poll_device represents the actual device object created
 * by device_create().
 *
 * It corresponds to:
 *
 *      /dev/simple_poll
 */
static struct device *simple_poll_device;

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
 * If data_len is 0, it usually means there is no data available.
 */
static size_t data_len;

/*
 * data_available indicates whether the driver currently has data
 * available for read().
 *
 * false:
 *
 *      No data is available.
 *      poll() should not report the device as readable.
 *
 * true:
 *
 *      Data is available.
 *      poll() should report the device as readable.
 */
static bool data_available;

/*
 * buffer_lock protects:
 *
 *      kernel_buffer
 *      data_len
 *      data_available
 *
 * Why do we need a lock?
 *
 * Because multiple processes may operate on the device at the same time.
 *
 * For example:
 *
 *      Process A is calling poll().
 *      Process B is calling write().
 *      Process C is calling read().
 *
 * Without a lock, these shared variables may have race conditions.
 */
static DEFINE_MUTEX(buffer_lock);

/*
 * poll_queue is a wait queue.
 *
 * You can think of a wait queue as:
 *
 *      A list of processes waiting for a condition to become true.
 *
 * In this example, the waiting condition is:
 *
 *      data_available == true
 *
 * poll() uses poll_wait() to attach the current process to this wait queue.
 *
 * After write() writes new data, it calls wake_up_interruptible()
 * to wake up processes waiting on this queue.
 */
static DECLARE_WAIT_QUEUE_HEAD(poll_queue);

/*
 * simple_poll_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_poll", O_RDWR)
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_poll_open(struct inode *inode, struct file *file)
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
    pr_info("simple_poll: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_poll_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_poll_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_poll: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_poll_read()
 *
 * This function is called when user space runs:
 *
 *      read(fd, user_buffer, count)
 *
 * In this example:
 *
 *      poll() only waits until data is readable.
 *      read() actually copies the data to user space.
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_poll file.
 *
 * user_buffer:
 *      The user-space destination buffer.
 *
 * count:
 *      The number of bytes user space wants to read.
 *
 * ppos:
 *      The file position.
 *      This example does not use it because this driver behaves like
 *      a simple message buffer.
 *
 * Return value:
 *
 *      > 0 : number of bytes actually read
 *      = 0 : no data is currently available
 *      < 0 : error code
 */
static ssize_t simple_poll_read(struct file *file,
                                char __user *user_buffer,
                                size_t count,
                                loff_t *ppos)
{
    /*
     * bytes_to_read means how many bytes will actually be copied
     * to user space in this read() call.
     */
    size_t bytes_to_read;

    /*
     * This example does not use file or ppos.
     *
     * This driver uses a message-like design:
     *
     *      write() creates one message.
     *      read() consumes one message.
     */
    (void)file;
    (void)ppos;

    /*
     * If user space wants to read 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Enter the critical section.
     *
     * Protect shared driver state.
     */
    mutex_lock(&buffer_lock);

    /*
     * If no data is currently available, read() returns 0.
     *
     * Note:
     *
     * This version of read() does not perform blocking wait by itself.
     *
     * The blocking wait is handled by user-space poll().
     *
     * Normal usage flow:
     *
     *      poll() waits until the device is readable.
     *      read() reads the data.
     */
    if (!data_available) {
        mutex_unlock(&buffer_lock);
        pr_info("simple_poll: read called but no data\n");
        return 0;
    }

    /*
     * This read operation can copy at most:
     *
     * 1. count bytes requested by user space
     * 2. data_len bytes currently stored in the driver
     *
     * So we take the smaller value.
     */
    bytes_to_read = min(count, data_len);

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
    if (copy_to_user(user_buffer, kernel_buffer, bytes_to_read)) {
        /*
         * copy_to_user() failure usually means user_buffer is invalid.
         */
        mutex_unlock(&buffer_lock);
        return -EFAULT;
    }

    /*
     * This example is designed so that:
     *
     *      After read() succeeds, the data is consumed.
     *
     * Therefore, the next poll() will wait for a new write().
     */
    data_available = false;

    /*
     * Clear data_len.
     */
    data_len = 0;

    /*
     * Clear kernel_buffer.
     *
     * This is not strictly required, but it makes debugging easier
     * for beginners.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * Print a read log.
     */
    pr_info("simple_poll: read %zu bytes, data consumed\n", bytes_to_read);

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
 * simple_poll_write()
 *
 * This function is called when user space runs:
 *
 *      write(fd, user_buffer, count)
 *
 * Main tasks:
 *
 * 1. Use copy_from_user() to copy user data into kernel memory.
 * 2. Set data_available = true.
 * 3. Call wake_up_interruptible() to wake up processes waiting in poll().
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_poll file.
 *
 * user_buffer:
 *      The user-space source buffer.
 *
 * count:
 *      The number of bytes user space wants to write.
 *
 * ppos:
 *      The file position.
 *      This example does not use it.
 *
 * Return value:
 *
 *      > 0 : number of bytes actually written
 *      < 0 : error code
 */
static ssize_t simple_poll_write(struct file *file,
                                 const char __user *user_buffer,
                                 size_t count,
                                 loff_t *ppos)
{
    /*
     * temp_buffer is a temporary buffer.
     *
     * We first copy user-space data into temp_buffer.
     * Then we take the mutex and update the global kernel_buffer.
     *
     * This helps keep the mutex lock time shorter.
     */
    char temp_buffer[DRIVER_BUFFER_SIZE];

    /*
     * bytes_to_write means how many bytes will actually be copied
     * from user space into the driver.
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
     * Write at most DRIVER_BUFFER_SIZE bytes.
     *
     * If user space writes more than 256 bytes, this example only keeps
     * the first 256 bytes.
     */
    bytes_to_write = min(count, (size_t)DRIVER_BUFFER_SIZE);

    /*
     * Clear temp_buffer.
     *
     * This is not strictly required, but it makes debugging easier
     * for beginners.
     */
    memset(temp_buffer, 0, sizeof(temp_buffer));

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
     *      memcpy(temp_buffer, user_buffer, bytes_to_write);
     *
     * Correct:
     *
     *      copy_from_user(temp_buffer, user_buffer, bytes_to_write);
     */
    if (copy_from_user(temp_buffer, user_buffer, bytes_to_write))
        return -EFAULT;

    /*
     * Enter the critical section.
     *
     * Update shared driver state.
     */
    mutex_lock(&buffer_lock);

    /*
     * Clear the driver's internal buffer.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * Copy temp_buffer into the driver's internal buffer.
     */
    memcpy(kernel_buffer, temp_buffer, bytes_to_write);

    /*
     * Update the valid data length.
     */
    data_len = bytes_to_write;

    /*
     * Mark data as available.
     *
     * When poll() sees data_available == true, it reports:
     *
     *      EPOLLIN
     *      EPOLLRDNORM
     *
     * This tells user space that read() can be called.
     */
    WRITE_ONCE(data_available, true);

    /*
     * Print a write log.
     */
    pr_info("simple_poll: wrote %zu bytes, wake up poll waiters\n",
            bytes_to_write);

    /*
     * Leave the critical section.
     */
    mutex_unlock(&buffer_lock);

    /*
     * Wake up processes sleeping on poll_queue.
     *
     * In other words, this wakes up user-space applications currently
     * waiting inside poll().
     *
     * It is safe to call wake_up_interruptible() even if no process
     * is currently waiting.
     */
    wake_up_interruptible(&poll_queue);

    /*
     * Return the number of bytes actually written.
     */
    return bytes_to_write;
}

/*
 * simple_poll_poll()
 *
 * This function is called through file_operations .poll when user space runs:
 *
 *      poll(&pfd, 1, timeout)
 *
 * It may also be used by select() or epoll_wait().
 *
 * Important concept:
 *
 *      poll() does not read data.
 *
 * poll() only asks the driver:
 *
 *      Which events are ready for this fd right now?
 *
 * Common events:
 *
 *      EPOLLIN:
 *          The device can be read.
 *
 *      EPOLLRDNORM:
 *          Normal data can be read.
 *
 *      EPOLLOUT:
 *          The device can be written.
 *
 *      EPOLLWRNORM:
 *          Normal data can be written.
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_poll file.
 *
 * wait:
 *      The poll table.
 *      The kernel uses this to attach the current process to a wait queue.
 *
 * Return value:
 *
 *      Event mask.
 *
 * For example:
 *
 *      EPOLLIN | EPOLLRDNORM
 *
 * means the device currently has data available for read().
 */
static __poll_t simple_poll_poll(struct file *file, poll_table *wait)
{
    /*
     * mask stores the event flags returned to user space.
     *
     * It starts from 0, meaning no event is ready.
     */
    __poll_t mask = 0;

    /*
     * available_copy stores a snapshot of data_available.
     */
    bool available_copy;

    /*
     * This example does not use file directly.
     */
    (void)file;

    /*
     * poll_wait() is the key API for poll support in a driver.
     *
     * Its purpose:
     *
     *      Attach the current process that called poll() to the driver's
     *      wait queue.
     *
     * Important:
     *
     * poll_wait() does not always put the process to sleep immediately.
     *
     * It only tells the poll framework:
     *
     *      If this process needs to sleep later, sleep on poll_queue.
     *
     * The actual sleep decision is made by the poll system call framework.
     */
    poll_wait(file, &poll_queue, wait);

    /*
     * Check whether data is currently available for reading.
     *
     * Use the mutex to protect data_available.
     */
    mutex_lock(&buffer_lock);

    /*
     * Copy data_available into a local variable.
     */
    available_copy = data_available;

    /*
     * Unlock after reading the shared state.
     */
    mutex_unlock(&buffer_lock);

    /*
     * If data is available, report:
     *
     *      EPOLLIN
     *      EPOLLRDNORM
     *
     * After user-space poll() receives these flags, it knows that
     * read() can be called.
     */
    if (available_copy)
        mask |= EPOLLIN | EPOLLRDNORM;

    /*
     * This example always allows write().
     *
     * Therefore, report:
     *
     *      EPOLLOUT
     *      EPOLLWRNORM
     *
     * This means user space can write data to the device.
     *
     * However, the test application mainly cares about POLLIN.
     */
    mask |= EPOLLOUT | EPOLLWRNORM;

    /*
     * Print a log for observation.
     *
     * Note:
     *
     * In real drivers, .poll may be called very frequently.
     *
     * Therefore, it is usually not a good idea to print pr_info()
     * every time .poll is called.
     *
     * This example keeps the log only for learning.
     */
    pr_info("simple_poll: poll called, mask=0x%x\n", mask);

    /*
     * Return the currently ready event mask.
     */
    return mask;
}

/*
 * simple_poll_fops
 *
 * file_operations is the mapping table between the char driver
 * and the Linux VFS.
 *
 * When user space calls open/read/write/poll/close, the kernel uses
 * this table to call the corresponding driver function.
 */
static const struct file_operations simple_poll_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_poll", ...)
     * calls simple_poll_open().
     */
    .open = simple_poll_open,

    /*
     * close(fd)
     * calls simple_poll_release().
     */
    .release = simple_poll_release,

    /*
     * read(fd, buffer, count)
     * calls simple_poll_read().
     */
    .read = simple_poll_read,

    /*
     * write(fd, buffer, count)
     * calls simple_poll_write().
     */
    .write = simple_poll_write,

    /*
     * poll(fd, ...)
     * calls simple_poll_poll().
     */
    .poll = simple_poll_poll,
};

/*
 * simple_poll_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize driver state.
 * 2. Allocate major/minor device numbers.
 * 3. Initialize cdev.
 * 4. Register cdev.
 * 5. Create class.
 * 6. Create device node.
 *
 * After this function succeeds, user space should see:
 *
 *      /dev/simple_poll
 */
static int __init simple_poll_init(void)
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
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * At the beginning, there is no valid data.
     */
    data_len = 0;

    /*
     * At the beginning, poll() should not report the device as readable.
     */
    data_available = false;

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
        pr_err("simple_poll: failed to allocate device number\n");
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     */
    cdev_init(&simple_poll_cdev, &simple_poll_fops);

    /*
     * Set the cdev owner.
     */
    simple_poll_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     *
     * After this succeeds, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_poll_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_poll: failed to add cdev\n");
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
    simple_poll_class = class_create(CLASS_NAME);
#else
    simple_poll_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * class_create() returns an error pointer when it fails.
     *
     * Therefore, use IS_ERR() to check the result.
     */
    if (IS_ERR(simple_poll_class)) {
        pr_err("simple_poll: failed to create class\n");
        ret = PTR_ERR(simple_poll_class);
        goto err_cdev_del;
    }

    /*
     * Create the device.
     *
     * After this succeeds, udev usually creates:
     *
     *      /dev/simple_poll
     */
    simple_poll_device = device_create(simple_poll_class,
                                       NULL,
                                       dev_number,
                                       NULL,
                                       DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_poll_device)) {
        pr_err("simple_poll: failed to create device\n");
        ret = PTR_ERR(simple_poll_device);
        goto err_class_destroy;
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_poll: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_poll: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print major and minor numbers.
     */
    pr_info("simple_poll: major=%d minor=%d\n",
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
 *
 * The cleanup order should usually be the reverse of the creation order.
 */
err_class_destroy:
    class_destroy(simple_poll_class);

err_cdev_del:
    cdev_del(&simple_poll_cdev);
    unregister_chrdev_region(dev_number, 1);

    /*
     * Return the error code to tell insmod that module loading failed.
     */
    return ret;
}

/*
 * simple_poll_exit()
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
static void __exit simple_poll_exit(void)
{
    /*
     * Remove /dev/simple_poll.
     */
    device_destroy(simple_poll_class, dev_number);

    /*
     * Remove /sys/class/simple_poll_class.
     */
    class_destroy(simple_poll_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_poll_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unload message.
     */
    pr_info("simple_poll: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_poll_init() when insmod is used.
 */
module_init(simple_poll_init);

/*
 * Tell the kernel to execute simple_poll_exit() when rmmod is used.
 */
module_exit(simple_poll_exit);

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
MODULE_DESCRIPTION("Simple char driver with poll for Raspberry Pi 5 study");
