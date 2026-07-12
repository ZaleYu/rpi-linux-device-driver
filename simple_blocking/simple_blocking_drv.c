/*
 * simple_blocking_drv.c
 *
 * This is a very basic Linux char driver + blocking read example.
 *
 * Learning goals:
 *
 * 1. Create a char device:
 *
 *      /dev/simple_blocking
 *
 * 2. When user space calls read():
 *
 *      If the driver has no data, read() goes to sleep and waits.
 *
 * 3. When user space calls write():
 *
 *      The driver stores the data and wakes up any process waiting
 *      inside read().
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
 * Blocking read is a concept used by many real drivers.
 *
 * Examples:
 *
 * - UART driver:
 *      If no received data is available, read() waits.
 *
 * - Sensor event driver:
 *      If no sensor event is available, read() waits.
 *
 * - Button driver:
 *      If no button event is available, read() waits.
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/mutex.h>       /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/wait.h>        /* wait_queue_head_t, DECLARE_WAIT_QUEUE_HEAD, wait_event_interruptible */
#include <linux/fcntl.h>       /* O_NONBLOCK */
#include <linux/string.h>      /* memset */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it creates:
 *
 *      /dev/simple_blocking
 */
#define DEVICE_NAME "simple_blocking"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_blocking_class/
 */
#define CLASS_NAME "simple_blocking_class"

/*
 * DRIVER_BUFFER_SIZE is the size of the driver's internal buffer.
 *
 * This example uses a fixed-size static buffer.
 *
 * For beginners, a static buffer is easier to understand than:
 *
 *      kmalloc()
 *      circular buffer
 *      linked list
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
 * simple_blocking_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 */
static struct cdev simple_blocking_cdev;

/*
 * simple_blocking_class represents:
 *
 *      /sys/class/simple_blocking_class
 *
 * It is used together with device_create().
 *
 * With udev, this helps automatically create:
 *
 *      /dev/simple_blocking
 */
static struct class *simple_blocking_class;

/*
 * simple_blocking_device represents the actual device object.
 *
 * In this example, it corresponds to:
 *
 *      /dev/simple_blocking
 */
static struct device *simple_blocking_device;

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
 * If data_len is 0, it usually means there is no data to read.
 */
static size_t data_len;

/*
 * data_available indicates whether data is currently available.
 *
 * false:
 *
 *      read() needs to sleep and wait.
 *
 * true:
 *
 *      read() can copy data to user space immediately.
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
 * Because multiple processes may operate on /dev/simple_blocking
 * at the same time.
 *
 * Example:
 *
 *      Process A is reading.
 *      Process B is writing.
 *      Process C is also reading.
 *
 * Without a lock, these shared variables may have race conditions.
 */
static DEFINE_MUTEX(buffer_lock);

/*
 * read_queue is a wait queue.
 *
 * You can think of a wait queue as:
 *
 *      A list of processes waiting for a condition to become true.
 *
 * In this example, the waiting condition is:
 *
 *      data_available == true
 *
 * If read() finds no data, the process sleeps on read_queue.
 *
 * After write() stores new data, write() wakes up the processes
 * sleeping on read_queue.
 */
static DECLARE_WAIT_QUEUE_HEAD(read_queue);

/*
 * simple_blocking_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_blocking", O_RDWR)
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_blocking_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     *
     * The void casts make it clear that these parameters are
     * intentionally unused.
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
    pr_info("simple_blocking: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_blocking_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_blocking_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_blocking: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_blocking_read()
 *
 * This function is called when user space runs:
 *
 *      read(fd, user_buffer, count)
 *
 * Main idea:
 *
 *      If no data is available, the read path blocks and sleeps.
 *      If data is available, it copies the data to user space.
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_blocking file.
 *
 * user_buffer:
 *      The user-space destination buffer.
 *
 * count:
 *      The number of bytes user space wants to read.
 *
 * ppos:
 *      File position.
 *      This simplified driver does not use offset-based reading.
 *
 * Return value:
 *
 *      > 0 : number of bytes actually read
 *      = 0 : EOF
 *      < 0 : error code
 */
static ssize_t simple_blocking_read(struct file *file,
                                    char __user *user_buffer,
                                    size_t count,
                                    loff_t *ppos)
{
    /*
     * ret stores the return value of wait_event_interruptible().
     */
    int ret;

    /*
     * bytes_to_read means how many bytes will actually be copied
     * to user space in this read() call.
     */
    size_t bytes_to_read;

    /*
     * ppos is not used in this simplified example.
     *
     * This driver's data model is:
     *
     *      Each write() creates one message.
     *      Each read() consumes one message.
     *
     * Therefore, this driver does not behave like a normal file
     * with offset-based reading.
     */
    (void)ppos;

    /*
     * If user space wants to read 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * This for loop keeps waiting until data_available becomes true.
     *
     * Why not use only one if statement?
     *
     * Because multiple readers may be woken up at the same time.
     *
     * The first reader may consume the data.
     * When the second reader gets CPU time, the data may already be gone.
     *
     * Therefore, after waking up, the reader must check the condition again.
     */
    for (;;) {
        /*
         * Lock first and check whether the driver already has data.
         */
        mutex_lock(&buffer_lock);

        /*
         * If data_available is true, data can be read.
         *
         * After break, the mutex is still locked.
         *
         * This is intentional because the code below will safely read
         * kernel_buffer while holding the lock.
         */
        if (data_available)
            break;

        /*
         * If there is no data, unlock first.
         *
         * Very important:
         *
         * Do not sleep while holding the mutex.
         *
         * Otherwise, the writer may not be able to acquire the lock,
         * so the writer cannot write new data and wake up the reader.
         */
        mutex_unlock(&buffer_lock);

        /*
         * If user space opened the device with O_NONBLOCK,
         * read() must not sleep.
         *
         * In that case, if no data is available, return -EAGAIN directly.
         *
         * Example:
         *
         *      open("/dev/simple_blocking", O_RDONLY | O_NONBLOCK)
         */
        if (file->f_flags & O_NONBLOCK) {
            pr_info("simple_blocking: no data, non-blocking read returns -EAGAIN\n");
            return -EAGAIN;
        }

        /*
         * Reaching here means:
         *
         *      1. There is currently no data.
         *      2. User space did not open the device with O_NONBLOCK.
         *
         * Therefore, read() should sleep and wait for data.
         */
        pr_info("simple_blocking: no data, reader goes to sleep\n");

        /*
         * wait_event_interruptible()
         *
         * This makes the current process sleep on read_queue.
         *
         * The process sleeps until this condition becomes true:
         *
         *      READ_ONCE(data_available) == true
         *
         * Why use READ_ONCE?
         *
         * data_available is modified by the writer.
         * The wait condition is checked without holding buffer_lock.
         *
         * READ_ONCE helps prevent the compiler from applying unsuitable
         * optimizations to this shared flag access.
         *
         * "interruptible" means:
         *
         *      This sleep can be interrupted by a signal.
         *
         * For example, the user may press Ctrl+C to stop a program
         * that is blocked inside read().
         */
        ret = wait_event_interruptible(read_queue, READ_ONCE(data_available));

        /*
         * If the sleep is interrupted by a signal,
         * wait_event_interruptible() returns a non-zero value.
         *
         * Common case:
         *
         *      Terminal 1 runs a blocking read.
         *      The user presses Ctrl+C.
         *
         * The driver should return the error back to user space.
         */
        if (ret)
            return ret;

        /*
         * If ret == 0, the process was woken up and the condition
         * became true at least once.
         *
         * However, the code still returns to the beginning of the loop
         * and checks the condition again while holding buffer_lock.
         *
         * This is the safer pattern.
         */
    }

    /*
     * Reaching here means:
     *
     *      1. buffer_lock is still locked.
     *      2. data_available is true.
     *      3. kernel_buffer contains valid data.
     */

    /*
     * This read operation can copy at most:
     *
     *      1. count bytes requested by user space
     *      2. data_len bytes currently stored in the driver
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
     * This simplified driver uses this design:
     *
     *      One successful read() consumes one message.
     *
     * Therefore, after read() succeeds, data_available becomes false.
     *
     * Important:
     *
     * If user-space count is smaller than data_len, this example reads
     * only count bytes and drops the remaining data.
     *
     * This is intentional to keep the blocking read mechanism simple.
     *
     * If you want a complete stream-style buffer, the next exercise can
     * implement a circular buffer.
     */
    data_available = false;

    /*
     * Clear data_len to indicate that the driver currently has no data.
     */
    data_len = 0;

    /*
     * Clear the buffer.
     *
     * This is not strictly required, but it makes debugging easier
     * for beginners.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * Print how many bytes were read.
     */
    pr_info("simple_blocking: read %zu bytes, buffer becomes empty\n",
            bytes_to_read);

    /*
     * Unlock after finishing the shared state update.
     */
    mutex_unlock(&buffer_lock);

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_blocking_write()
 *
 * This function is called when user space runs:
 *
 *      write(fd, user_buffer, count)
 *
 * Main tasks:
 *
 * 1. Use copy_from_user() to copy user data into kernel memory.
 * 2. Set data_available = true.
 * 3. Call wake_up_interruptible() to wake up blocking read().
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_blocking file.
 *
 * user_buffer:
 *      The user-space source buffer.
 *
 * count:
 *      The number of bytes user space wants to write.
 *
 * ppos:
 *      File position.
 *      This example does not use it.
 *
 * Return value:
 *
 *      > 0 : number of bytes actually written
 *      < 0 : error code
 */
static ssize_t simple_blocking_write(struct file *file,
                                     const char __user *user_buffer,
                                     size_t count,
                                     loff_t *ppos)
{
    /*
     * temp_buffer is a temporary buffer.
     *
     * First, copy user-space data into temp_buffer.
     * Then, acquire the lock and update the global kernel_buffer.
     *
     * This keeps the buffer_lock holding time shorter.
     */
    char temp_buffer[DRIVER_BUFFER_SIZE];

    /*
     * bytes_to_write means how many bytes will actually be copied
     * from user space into the driver.
     */
    size_t bytes_to_write;

    /*
     * file and ppos are not used in this simplified version.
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
     * Clear temp_buffer first.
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
     * Lock before updating the driver's shared state.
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
     * Set data_available to true.
     *
     * Purpose of WRITE_ONCE:
     *
     *      wait_event_interruptible() uses READ_ONCE to check this value.
     *
     * Using WRITE_ONCE / READ_ONCE helps prevent the compiler from applying
     * unsuitable optimizations to this shared flag access.
     */
    WRITE_ONCE(data_available, true);

    /*
     * Print a write log.
     */
    pr_info("simple_blocking: wrote %zu bytes, waking up readers\n",
            bytes_to_write);

    /*
     * Unlock before waking up readers.
     */
    mutex_unlock(&buffer_lock);

    /*
     * Wake up processes sleeping on read_queue.
     *
     * In other words, this wakes up user-space processes currently
     * blocked inside read().
     *
     * It is safe to call wake_up_interruptible() even if nobody is
     * currently sleeping on the wait queue.
     */
    wake_up_interruptible(&read_queue);

    /*
     * Return the number of bytes actually written.
     */
    return bytes_to_write;
}

/*
 * simple_blocking_fops
 *
 * file_operations is the mapping table between the char driver
 * and the Linux VFS.
 *
 * When user space calls open/read/write/close, the kernel uses
 * this table to call the corresponding driver function.
 */
static const struct file_operations simple_blocking_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_blocking", ...)
     * calls simple_blocking_open().
     */
    .open = simple_blocking_open,

    /*
     * close(fd)
     * calls simple_blocking_release().
     */
    .release = simple_blocking_release,

    /*
     * read(fd, buffer, count)
     * calls simple_blocking_read().
     */
    .read = simple_blocking_read,

    /*
     * write(fd, buffer, count)
     * calls simple_blocking_write().
     */
    .write = simple_blocking_write,
};

/*
 * simple_blocking_init()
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
 *      /dev/simple_blocking
 */
static int __init simple_blocking_init(void)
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
     * Initialize the driver buffer.
     */
    memset(kernel_buffer, 0, sizeof(kernel_buffer));

    /*
     * At the beginning, there is no valid data.
     */
    data_len = 0;

    /*
     * At the beginning, read() should block, so data_available is false.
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
        pr_err("simple_blocking: failed to allocate device number\n");
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     */
    cdev_init(&simple_blocking_cdev, &simple_blocking_fops);

    /*
     * Set the cdev owner.
     */
    simple_blocking_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     *
     * After this succeeds, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_blocking_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_blocking: failed to add cdev\n");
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
    simple_blocking_class = class_create(CLASS_NAME);
#else
    simple_blocking_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * Check whether class_create() failed.
     */
    if (IS_ERR(simple_blocking_class)) {
        pr_err("simple_blocking: failed to create class\n");
        ret = PTR_ERR(simple_blocking_class);
        goto err_cdev_del;
    }

    /*
     * Create the device.
     *
     * After this succeeds, udev usually creates:
     *
     *      /dev/simple_blocking
     */
    simple_blocking_device = device_create(simple_blocking_class,
                                           NULL,
                                           dev_number,
                                           NULL,
                                           DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_blocking_device)) {
        pr_err("simple_blocking: failed to create device\n");
        ret = PTR_ERR(simple_blocking_device);
        goto err_class_destroy;
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_blocking: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_blocking: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print major and minor numbers.
     */
    pr_info("simple_blocking: major=%d minor=%d\n",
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
    class_destroy(simple_blocking_class);

err_cdev_del:
    cdev_del(&simple_blocking_cdev);
    unregister_chrdev_region(dev_number, 1);

    /*
     * Return the error code to tell insmod that module loading failed.
     */
    return ret;
}

/*
 * simple_blocking_exit()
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
static void __exit simple_blocking_exit(void)
{
    /*
     * Remove /dev/simple_blocking.
     */
    device_destroy(simple_blocking_class, dev_number);

    /*
     * Remove /sys/class/simple_blocking_class.
     */
    class_destroy(simple_blocking_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_blocking_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unload message.
     */
    pr_info("simple_blocking: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_blocking_init() when insmod is used.
 */
module_init(simple_blocking_init);

/*
 * Tell the kernel to execute simple_blocking_exit() when rmmod is used.
 */
module_exit(simple_blocking_exit);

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
MODULE_DESCRIPTION("Simple char driver with blocking read for Raspberry Pi 5 study");
