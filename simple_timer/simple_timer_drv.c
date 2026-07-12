/*
 * simple_timer_drv.c
 *
 * This is a very basic Linux char driver + kernel timer example.
 *
 * Learning goals:
 *
 * 1. Create a char device:
 *
 *      /dev/simple_timer
 *
 * 2. Create a kernel timer:
 *
 *      struct timer_list simple_timer;
 *
 * 3. The timer triggers its callback once every 1 second.
 *
 * 4. Every time the timer callback is called:
 *
 *      tick_count++
 *
 * 5. User space can read the current tick_count by using:
 *
 *      cat /dev/simple_timer
 *
 * 6. User space can control the timer by using echo commands:
 *
 *      echo reset > /dev/simple_timer
 *      echo stop  > /dev/simple_timer
 *      echo start > /dev/simple_timer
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
 * Important timer concept:
 *
 * A Linux kernel timer callback does not run in process context.
 *
 * It usually runs in softirq context.
 *
 * Therefore, a timer callback must not do operations that may sleep,
 * for example:
 *
 * - Do not call mutex_lock()
 * - Do not call copy_to_user()
 * - Do not do blocking I/O
 *
 * That is why this example only does very simple operations inside
 * the timer callback:
 *
 * - atomic64_inc_return()
 * - pr_info()
 * - mod_timer()
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err, scnprintf */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/timer.h>       /* struct timer_list, timer_setup, mod_timer, timer_delete_sync */
#include <linux/jiffies.h>     /* jiffies, msecs_to_jiffies */
#include <linux/atomic.h>      /* atomic_t, atomic64_t */
#include <linux/string.h>      /* memset, strcmp, strim */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it will create:
 *
 *      /dev/simple_timer
 */
#define DEVICE_NAME "simple_timer"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_timer_class/
 */
#define CLASS_NAME "simple_timer_class"

/*
 * TIMER_PERIOD_MS is the timer period.
 *
 * Here it is set to 1000 ms, which means 1 second.
 *
 * Note:
 *
 * A kernel timer is based on jiffies.
 * It is not a high-precision real-time timer.
 *
 * If you need very accurate high-resolution timing, the next topic
 * to study would be hrtimer.
 */
#define TIMER_PERIOD_MS 1000

/*
 * READ_BUFFER_SIZE is the temporary output buffer size used by read().
 *
 * When user space runs:
 *
 *      cat /dev/simple_timer
 *
 * the driver formats the current timer status into this buffer first.
 */
#define READ_BUFFER_SIZE 256

/*
 * WRITE_BUFFER_SIZE is the temporary command buffer size used by write().
 *
 * For example:
 *
 *      echo reset > /dev/simple_timer
 *
 * The driver receives a string similar to:
 *
 *      "reset\n"
 */
#define WRITE_BUFFER_SIZE 32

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
 * simple_timer_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that registers file_operations into the VFS.
 */
static struct cdev simple_timer_cdev;

/*
 * simple_timer_class represents:
 *
 *      /sys/class/simple_timer_class
 *
 * It is used together with device_create().
 *
 * With udev, this helps automatically create:
 *
 *      /dev/simple_timer
 */
static struct class *simple_timer_class;

/*
 * simple_timer_device represents the actual device object created
 * by device_create().
 *
 * It corresponds to:
 *
 *      /dev/simple_timer
 */
static struct device *simple_timer_device;

/*
 * simple_timer is the kernel timer object.
 *
 * It is initialized during module init.
 *
 * When the timer expires, the kernel calls the callback function
 * assigned by timer_setup().
 */
static struct timer_list simple_timer;

/*
 * tick_count records how many times the timer callback has been called.
 *
 * Why use atomic64_t?
 *
 * Because tick_count is accessed from two different contexts:
 *
 * 1. Timer callback context:
 *
 *      tick_count++
 *
 * 2. User process context:
 *
 *      cat /dev/simple_timer
 *      echo reset > /dev/simple_timer
 *
 * atomic64_t helps avoid race conditions for this simple counter.
 */
static atomic64_t tick_count;

/*
 * timer_running indicates whether the timer is currently running.
 *
 * 1: timer is running
 * 0: timer is stopped
 *
 * Why use atomic_t?
 *
 * Because both the timer callback and user write() may read or write
 * this flag.
 */
static atomic_t timer_running;

/*
 * simple_timer_callback()
 *
 * This function is called by the kernel when the timer expires.
 *
 * Important:
 *
 * A timer callback usually runs in softirq context.
 *
 * Therefore, this function must not use APIs that may sleep.
 *
 * Do not do the following here:
 *
 * - mutex_lock()
 * - copy_to_user()
 * - blocking I/O
 *
 * This function only does:
 *
 * - tick_count++
 * - print a log
 * - if timer_running is still 1, restart the timer for the next tick
 */
static void simple_timer_callback(struct timer_list *timer)
{
    /*
     * new_count stores the new value after tick_count is incremented.
     *
     * atomic64_inc_return() does:
     *
     *      tick_count++
     *      return tick_count
     */
    s64 new_count;

    /*
     * This example does not use the timer parameter directly.
     *
     * A timer_list callback receives struct timer_list *.
     *
     * If a driver has multiple timers, this parameter can help identify
     * which timer has expired.
     */
    (void)timer;

    /*
     * Increase the timer tick counter by 1.
     */
    new_count = atomic64_inc_return(&tick_count);

    /*
     * Print a timer tick log.
     *
     * Note:
     *
     * This is for learning and debugging.
     *
     * In a real driver, printing once per second is usually acceptable.
     * However, if the timer fires very frequently, for example once every
     * 1 ms, you should not call pr_info() on every timer tick.
     */
    pr_info("simple_timer: timer callback, tick_count=%lld\n", new_count);

    /*
     * If timer_running is still 1, the timer should keep running
     * periodically.
     *
     * A kernel timer is one-shot by default.
     *
     * This means:
     *
     *      After the timer expires once, it does not automatically
     *      start again.
     *
     * If we want a periodic timer, we must call mod_timer() again
     * inside the callback.
     */
    if (atomic_read(&timer_running)) {
        /*
         * mod_timer() sets the next expiration time of the timer.
         *
         * jiffies is the kernel system tick counter.
         *
         * msecs_to_jiffies(TIMER_PERIOD_MS) converts milliseconds
         * into jiffies.
         *
         * Therefore, the following code means:
         *
         *      Fire the timer again after TIMER_PERIOD_MS milliseconds
         *      from now.
         */
        mod_timer(&simple_timer,
                  jiffies + msecs_to_jiffies(TIMER_PERIOD_MS));
    }
}

/*
 * simple_timer_start()
 *
 * Start the timer.
 *
 * This helper is used in two places:
 *
 * 1. During module init, to start the timer automatically.
 * 2. When user space runs:
 *
 *      echo start > /dev/simple_timer
 */
static void simple_timer_start(void)
{
    /*
     * Set timer_running to 1.
     */
    atomic_set(&timer_running, 1);

    /*
     * Set the next timer expiration time.
     *
     * This does not execute the callback immediately.
     *
     * It schedules the callback to run after 1 second.
     */
    mod_timer(&simple_timer,
              jiffies + msecs_to_jiffies(TIMER_PERIOD_MS));

    /*
     * Print a log for observation.
     */
    pr_info("simple_timer: timer started\n");
}

/*
 * simple_timer_stop()
 *
 * Stop the timer.
 *
 * This helper is used in two places:
 *
 * 1. When user space runs:
 *
 *      echo stop > /dev/simple_timer
 *
 * 2. During module exit, to stop the timer safely.
 */
static void simple_timer_stop(void)
{
    /*
     * Set timer_running to 0 first.
     *
     * If the timer callback is currently running, it will see
     * timer_running == 0 and will not call mod_timer() again.
     */
    atomic_set(&timer_running, 0);

    /*
     * timer_delete_sync() is used to delete the timer safely.
     *
     * "sync" means:
     *
     *      If the timer callback is currently running on another CPU,
     *      timer_delete_sync() waits until the callback finishes.
     *
     * During module exit, we must stop the timer safely.
     *
     * Otherwise, after the module code is unloaded, the timer callback
     * may still be called and cause a kernel crash.
     */
    timer_delete_sync(&simple_timer);

    /*
     * Print a log.
     */
    pr_info("simple_timer: timer stopped\n");
}

/*
 * simple_timer_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_timer", O_RDWR)
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_timer_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_timer: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_timer_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_timer_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_timer: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_timer_read()
 *
 * This function is called when user space runs:
 *
 *      cat /dev/simple_timer
 *
 * or:
 *
 *      read(fd, buffer, count)
 *
 * In this example, read() outputs the current timer status:
 *
 *      simple_timer status
 *      -------------------
 *      running   : 1
 *      period_ms : 1000
 *      tick_count: 5
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_timer file.
 *
 * user_buffer:
 *      The user-space destination buffer.
 *
 * count:
 *      The number of bytes user space wants to read.
 *
 * ppos:
 *      The file position.
 *
 * Why do we need to handle ppos?
 *
 * Because cat keeps calling read() until read() returns 0.
 *
 * If we do not handle ppos, cat may keep reading the same data forever.
 */
static ssize_t simple_timer_read(struct file *file,
                                 char __user *user_buffer,
                                 size_t count,
                                 loff_t *ppos)
{
    /*
     * kbuf is a temporary kernel buffer.
     *
     * The driver first formats the timer status into kbuf,
     * then copies it to user space by using copy_to_user().
     */
    char kbuf[READ_BUFFER_SIZE];

    /*
     * len is the valid string length inside kbuf.
     */
    int len;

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
     * ticks is a snapshot of the current tick_count.
     */
    s64 ticks;

    /*
     * running is a snapshot of the current timer_running flag.
     */
    int running;

    /*
     * This example does not use file.
     */
    (void)file;

    /*
     * Read the atomic states first.
     *
     * atomic64_read() reads tick_count.
     * atomic_read() reads timer_running.
     */
    ticks = atomic64_read(&tick_count);
    running = atomic_read(&timer_running);

    /*
     * scnprintf() is similar to snprintf().
     *
     * scnprintf() returns the actual number of bytes written into
     * the buffer, so it is commonly used in kernel code.
     */
    len = scnprintf(kbuf, sizeof(kbuf),
                    "simple_timer status\n"
                    "-------------------\n"
                    "running   : %d\n"
                    "period_ms : %u\n"
                    "tick_count: %lld\n",
                    running,
                    TIMER_PERIOD_MS,
                    ticks);

    /*
     * If the file position is already greater than or equal to len,
     * it means user space has already read all available data.
     *
     * Return 0 to indicate EOF.
     *
     * This allows cat to stop correctly.
     */
    if (*ppos >= len)
        return 0;

    /*
     * Calculate how many bytes are still available.
     */
    bytes_available = len - *ppos;

    /*
     * This read operation can copy at most:
     *
     * 1. count bytes requested by user space
     * 2. bytes_available bytes remaining in kbuf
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
     *      memcpy(user_buffer, kbuf + *ppos, bytes_to_read);
     *
     * Correct:
     *
     *      copy_to_user(user_buffer, kbuf + *ppos, bytes_to_read);
     */
    if (copy_to_user(user_buffer, kbuf + *ppos, bytes_to_read))
        return -EFAULT;

    /*
     * Update the file position.
     *
     * If we do not update *ppos, cat will keep reading the same data.
     */
    *ppos += bytes_to_read;

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_timer_write()
 *
 * This function is called when user space runs:
 *
 *      echo reset > /dev/simple_timer
 *      echo stop  > /dev/simple_timer
 *      echo start > /dev/simple_timer
 *
 * Here, write() is used as a simple command interface.
 *
 * Three commands are supported:
 *
 *      reset: reset tick_count to 0
 *      stop : stop the timer
 *      start: start the timer
 */
static ssize_t simple_timer_write(struct file *file,
                                  const char __user *user_buffer,
                                  size_t count,
                                  loff_t *ppos)
{
    /*
     * kbuf is a temporary buffer on the kernel stack.
     *
     * The data written by user space is copied here first.
     */
    char kbuf[WRITE_BUFFER_SIZE];

    /*
     * cmd is the cleaned command string.
     *
     * strim() removes leading and trailing spaces and newline characters.
     */
    char *cmd;

    /*
     * len is the number of bytes to copy from user space.
     */
    size_t len;

    /*
     * This example does not use file or ppos.
     */
    (void)file;
    (void)ppos;

    /*
     * If user space writes 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Copy at most WRITE_BUFFER_SIZE - 1 bytes.
     *
     * The last byte is reserved for the string terminator '\0'.
     *
     * This prevents buffer overflow.
     */
    len = min(count, sizeof(kbuf) - 1);

    /*
     * Clear kbuf first.
     *
     * This is not strictly required, but it makes the example easier
     * for beginners to understand.
     */
    memset(kbuf, 0, sizeof(kbuf));

    /*
     * copy_from_user() copies data from a user-space buffer into
     * a kernel buffer.
     *
     * Note:
     *
     * The kernel must not directly read user_buffer.
     */
    if (copy_from_user(kbuf, user_buffer, len))
        return -EFAULT;

    /*
     * Add the C string terminator manually.
     */
    kbuf[len] = '\0';

    /*
     * strim() removes leading and trailing spaces and newline characters.
     *
     * For example:
     *
     *      "reset\n"
     *
     * becomes:
     *
     *      "reset"
     */
    cmd = strim(kbuf);

    /*
     * strcmp() compares the command string.
     *
     * echo reset > /dev/simple_timer
     */
    if (strcmp(cmd, "reset") == 0) {
        /*
         * Reset tick_count to 0.
         */
        atomic64_set(&tick_count, 0);

        /*
         * Print a log.
         */
        pr_info("simple_timer: tick_count reset to 0\n");

    /*
     * echo stop > /dev/simple_timer
     */
    } else if (strcmp(cmd, "stop") == 0) {
        /*
         * Stop the timer.
         */
        simple_timer_stop();

    /*
     * echo start > /dev/simple_timer
     */
    } else if (strcmp(cmd, "start") == 0) {
        /*
         * Start the timer.
         */
        simple_timer_start();

    } else {
        /*
         * If user space sends an unsupported command, return -EINVAL.
         *
         * For example:
         *
         *      echo abc > /dev/simple_timer
         */
        pr_err("simple_timer: unknown command: %s\n", cmd);
        return -EINVAL;
    }

    /*
     * Return count on success.
     *
     * This means the data written by user space has been accepted.
     */
    return count;
}

/*
 * simple_timer_fops
 *
 * file_operations is the mapping table between the char driver
 * and the Linux VFS.
 *
 * When user space calls open/read/write/close, the kernel uses this table
 * to call the corresponding driver function.
 */
static const struct file_operations simple_timer_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_timer", ...)
     * calls simple_timer_open().
     */
    .open = simple_timer_open,

    /*
     * close(fd)
     * calls simple_timer_release().
     */
    .release = simple_timer_release,

    /*
     * read(fd, buffer, count)
     * calls simple_timer_read().
     */
    .read = simple_timer_read,

    /*
     * write(fd, buffer, count)
     * calls simple_timer_write().
     */
    .write = simple_timer_write,
};

/*
 * simple_timer_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize the timer state
 * 2. Initialize struct timer_list
 * 3. Allocate major/minor device numbers
 * 4. Initialize cdev
 * 5. Register cdev
 * 6. Create class
 * 7. Create device node
 * 8. Start the timer
 */
static int __init simple_timer_init(void)
{
    /*
     * ret stores the return value of kernel APIs.
     */
    int ret;

    /*
     * Initialize tick_count to 0.
     */
    atomic64_set(&tick_count, 0);

    /*
     * At the beginning, mark the timer as not running.
     *
     * Later, simple_timer_start() will set it to 1.
     */
    atomic_set(&timer_running, 0);

    /*
     * timer_setup() initializes the kernel timer.
     *
     * Parameters:
     *
     * &simple_timer:
     *      The timer object to initialize.
     *
     * simple_timer_callback:
     *      The callback function to execute when the timer expires.
     *
     * 0:
     *      Timer flags. Use 0 for this simple example.
     *
     * Note:
     *
     * timer_setup() only initializes the timer.
     * It does not start the timer.
     *
     * To actually start the timer, call mod_timer().
     */
    timer_setup(&simple_timer, simple_timer_callback, 0);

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
        pr_err("simple_timer: failed to allocate device number\n");
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     */
    cdev_init(&simple_timer_cdev, &simple_timer_fops);

    /*
     * Set the cdev owner.
     */
    simple_timer_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     *
     * After this succeeds, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_timer_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_timer: failed to add cdev\n");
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
    simple_timer_class = class_create(CLASS_NAME);
#else
    simple_timer_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * Check whether class_create() failed.
     */
    if (IS_ERR(simple_timer_class)) {
        pr_err("simple_timer: failed to create class\n");
        ret = PTR_ERR(simple_timer_class);
        goto err_cdev_del;
    }

    /*
     * Create the device.
     *
     * After this succeeds, udev usually creates:
     *
     *      /dev/simple_timer
     */
    simple_timer_device = device_create(simple_timer_class,
                                        NULL,
                                        dev_number,
                                        NULL,
                                        DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_timer_device)) {
        pr_err("simple_timer: failed to create device\n");
        ret = PTR_ERR(simple_timer_device);
        goto err_class_destroy;
    }

    /*
     * Start the timer.
     *
     * After insmod, the callback will be triggered about once per second.
     */
    simple_timer_start();

    /*
     * Print module load success message.
     */
    pr_info("simple_timer: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_timer: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print major and minor numbers.
     */
    pr_info("simple_timer: major=%d minor=%d\n",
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
err_class_destroy:
    class_destroy(simple_timer_class);

err_cdev_del:
    cdev_del(&simple_timer_cdev);
    unregister_chrdev_region(dev_number, 1);

    /*
     * Return the error code to tell insmod that module loading failed.
     */
    return ret;
}

/*
 * simple_timer_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * The cleanup order is usually the reverse of the init order:
 *
 * 1. Stop the timer
 * 2. Destroy the device
 * 3. Destroy the class
 * 4. Delete cdev
 * 5. Release the device number
 */
static void __exit simple_timer_exit(void)
{
    /*
     * Stop the timer.
     *
     * This step is very important.
     *
     * If the timer is not stopped during module unload, the timer callback
     * may still be called later by the kernel.
     *
     * However, the module code has already been unloaded.
     * This can cause a kernel crash.
     */
    simple_timer_stop();

    /*
     * Remove /dev/simple_timer.
     */
    device_destroy(simple_timer_class, dev_number);

    /*
     * Remove /sys/class/simple_timer_class.
     */
    class_destroy(simple_timer_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_timer_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * Print module unload message.
     */
    pr_info("simple_timer: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_timer_init() when insmod is used.
 */
module_init(simple_timer_init);

/*
 * Tell the kernel to execute simple_timer_exit() when rmmod is used.
 */
module_exit(simple_timer_exit);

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
MODULE_DESCRIPTION("Simple char driver with kernel timer for Raspberry Pi 5 study");
