/*
 * simple_workqueue_drv.c
 *
 * This is a basic Linux char driver + workqueue example.
 *
 * Learning goals:
 *
 * 1. Create a char device:
 *
 *      /dev/simple_workqueue
 *
 * 2. User space can submit a job by writing to the device:
 *
 *      echo "hello workqueue" > /dev/simple_workqueue
 *
 * 3. The driver's .write() function does not directly perform
 *    time-consuming work.
 *
 * 4. The .write() function only does:
 *
 *      copy_from_user()
 *      save the job message
 *      queue_work()
 *
 * 5. The real time-consuming work is executed inside the workqueue function.
 *
 * 6. User space can read the current driver status:
 *
 *      cat /dev/simple_workqueue
 *
 * ------------------------------------------------------------
 *
 * Important workqueue concept:
 *
 * A workqueue is a deferred work mechanism in the Linux kernel.
 *
 * "Deferred work" means:
 *
 *      Schedule the work first, then let a kernel worker thread
 *      execute it later.
 *
 * A workqueue function runs in process context.
 *
 * Therefore, a workqueue function is allowed to do operations
 * that may sleep, for example:
 *
 *      msleep()
 *      mutex_lock()
 *      kmalloc(GFP_KERNEL)
 *
 * This is different from a timer callback or an interrupt handler.
 *
 * Timer callbacks and interrupt handlers usually must not sleep.
 *
 * ------------------------------------------------------------
 *
 * This driver is a software-only driver.
 *
 * It does not require:
 *
 * - Raspberry Pi GPIO
 * - I2C
 * - SPI
 * - interrupt
 * - DTS
 * - overlay
 */

#include <linux/module.h>      /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>      /* pr_info, pr_err, scnprintf */
#include <linux/init.h>        /* __init, __exit */
#include <linux/fs.h>          /* file_operations, alloc_chrdev_region */
#include <linux/cdev.h>        /* struct cdev, cdev_init, cdev_add, cdev_del */
#include <linux/device.h>      /* class_create, device_create, device_destroy */
#include <linux/uaccess.h>     /* copy_to_user, copy_from_user */
#include <linux/workqueue.h>   /* workqueue_struct, work_struct, INIT_WORK, queue_work */
#include <linux/delay.h>       /* msleep */
#include <linux/mutex.h>       /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/atomic.h>      /* atomic_t, atomic64_t */
#include <linux/string.h>      /* memset, memcpy, strim */
#include <linux/version.h>     /* LINUX_VERSION_CODE, KERNEL_VERSION */

/*
 * DEVICE_NAME is the device name under /dev.
 *
 * After the driver is loaded successfully, it will create:
 *
 *      /dev/simple_workqueue
 */
#define DEVICE_NAME "simple_workqueue"

/*
 * CLASS_NAME is the class name under /sys/class.
 *
 * After the driver is loaded successfully, you will usually see:
 *
 *      /sys/class/simple_workqueue_class/
 */
#define CLASS_NAME "simple_workqueue_class"

/*
 * WORKQUEUE_NAME is the name of this workqueue.
 *
 * Later, when using ps, ftrace, or other tracing tools to observe
 * kernel worker threads, you may see a name related to this workqueue.
 */
#define WORKQUEUE_NAME "simple_wq"

/*
 * JOB_MESSAGE_SIZE is the maximum size of the job message
 * received from user space.
 *
 * For example:
 *
 *      echo "hello workqueue" > /dev/simple_workqueue
 *
 * The driver will store "hello workqueue\n" into job_message first,
 * then trim the newline character later.
 */
#define JOB_MESSAGE_SIZE 128

/*
 * READ_BUFFER_SIZE is the size of the temporary buffer used by read().
 *
 * When user space runs:
 *
 *      cat /dev/simple_workqueue
 *
 * the driver formats the current status into this buffer.
 */
#define READ_BUFFER_SIZE 512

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
 * simple_wq_cdev is the char device object.
 *
 * You can think of struct cdev as:
 *
 *      The kernel object that connects file_operations to the VFS.
 *
 * After cdev_add(), user-space file operations can be routed to
 * this driver's open/read/write/release functions.
 */
static struct cdev simple_wq_cdev;

/*
 * simple_wq_class represents:
 *
 *      /sys/class/simple_workqueue_class
 *
 * It is used together with device_create().
 *
 * With udev, this helps automatically create:
 *
 *      /dev/simple_workqueue
 */
static struct class *simple_wq_class;

/*
 * simple_wq_device represents the actual device object created
 * by device_create().
 *
 * It corresponds to:
 *
 *      /dev/simple_workqueue
 */
static struct device *simple_wq_device;

/*
 * simple_wq is our own workqueue.
 *
 * A workqueue can be thought of as:
 *
 *      A kernel worker thread pool.
 *
 * After we queue a work item into it, the kernel schedules a worker
 * thread to execute the work function.
 */
static struct workqueue_struct *simple_wq;

/*
 * simple_work is one work item.
 *
 * A work item is bound to a function.
 *
 * After queue_work(simple_wq, &simple_work) is called, a kernel
 * worker thread will later execute the function bound to this work item.
 */
static struct work_struct simple_work;

/*
 * job_message stores the job message received from user space.
 *
 * For example:
 *
 *      echo "build job" > /dev/simple_workqueue
 *
 * job_message will store:
 *
 *      "build job"
 */
static char job_message[JOB_MESSAGE_SIZE];

/*
 * last_done_message stores the most recently completed job message.
 *
 * This is only used to make the result easier to observe when running:
 *
 *      cat /dev/simple_workqueue
 */
static char last_done_message[JOB_MESSAGE_SIZE];

/*
 * job_lock protects:
 *
 *      job_message
 *      last_done_message
 *
 * These strings may be accessed by both .write() and the workqueue
 * function, so we use a mutex to avoid data races.
 */
static DEFINE_MUTEX(job_lock);

/*
 * job_busy indicates whether a job is currently pending or running.
 *
 * 0: no job is pending or running
 * 1: one job is pending or running
 *
 * This example intentionally allows only one job at a time.
 *
 * Reason:
 *
 *      This makes the workqueue flow easier for beginners to understand.
 *
 * To support multiple jobs, the next learning step would be:
 *
 *      linked list + workqueue
 */
static atomic_t job_busy;

/*
 * job_submit_count records how many jobs were successfully submitted
 * from user space.
 *
 * It is increased after .write() successfully queues a work item.
 */
static atomic64_t job_submit_count;

/*
 * job_done_count records how many jobs were completed by the workqueue
 * function.
 *
 * It is increased after the work function finishes.
 */
static atomic64_t job_done_count;

/*
 * simple_work_function()
 *
 * This function is the real workqueue job function.
 *
 * It is not executed directly inside the user process's write() path.
 *
 * Instead, it is executed later by a kernel worker thread.
 *
 * Important:
 *
 * A workqueue function runs in process context.
 *
 * Therefore, this function is allowed to sleep.
 *
 * This is a major difference between a workqueue and a timer callback
 * or interrupt handler.
 */
static void simple_work_function(struct work_struct *work)
{
    /*
     * local_message is the job message processed by this work execution.
     *
     * Why do we copy the global job_message into a local variable?
     *
     * Because this reduces the time we hold the mutex.
     *
     * Later, when this function calls msleep(), it does not need to keep
     * holding job_lock.
     */
    char local_message[JOB_MESSAGE_SIZE];

    /*
     * done stores the completed job count after incrementing it.
     */
    s64 done;

    /*
     * This example does not use the work parameter directly.
     *
     * In a more advanced driver with multiple work_struct objects,
     * container_of() can be used to get the outer device private data
     * from the work pointer.
     */
    (void)work;

    /*
     * Copy the global job_message into local_message.
     *
     * We must lock here to prevent .write() or another context from
     * modifying job_message at the same time.
     */
    mutex_lock(&job_lock);

    /*
     * Clear local_message to avoid keeping old data.
     */
    memset(local_message, 0, sizeof(local_message));

    /*
     * Copy job_message safely into local_message.
     */
    strscpy(local_message, job_message, sizeof(local_message));

    /*
     * Unlock after the copy is complete.
     */
    mutex_unlock(&job_lock);

    /*
     * Print a log message when the work starts.
     */
    pr_info("simple_workqueue: work started, message=\"%s\"\n",
            local_message);

    /*
     * Simulate time-consuming work.
     *
     * msleep(1000) means sleep for 1000 ms, which is 1 second.
     *
     * We intentionally sleep for 1 second here to demonstrate that:
     *
     *      write() returns quickly
     *      the real time-consuming work is done later in the workqueue
     *
     * Note:
     *
     * msleep() can only be used in a context that is allowed to sleep.
     *
     * A workqueue function can sleep, so msleep() is allowed here.
     *
     * A timer callback or interrupt handler must not sleep like this.
     */
    msleep(1000);

    /*
     * Lock before updating last_done_message.
     */
    mutex_lock(&job_lock);

    /*
     * Clear last_done_message first.
     */
    memset(last_done_message, 0, sizeof(last_done_message));

    /*
     * Save the most recently completed job message.
     */
    strscpy(last_done_message, local_message, sizeof(last_done_message));

    /*
     * Unlock after updating the shared data.
     */
    mutex_unlock(&job_lock);

    /*
     * Increase the completed job counter by 1.
     */
    done = atomic64_inc_return(&job_done_count);

    /*
     * The job is finished, so clear the busy flag.
     *
     * After this, the next .write() can submit another job.
     */
    atomic_set(&job_busy, 0);

    /*
     * Print a log message when the work is done.
     */
    pr_info("simple_workqueue: work done, done_count=%lld\n", done);
}

/*
 * simple_wq_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_workqueue", O_RDWR)
 *
 * Note:
 *
 * Do not name this function simple_open().
 * The Linux kernel already has a helper function named simple_open().
 */
static int simple_wq_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_workqueue: device opened\n");

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_wq_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_wq_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Print a kernel log message.
     */
    pr_info("simple_workqueue: device closed\n");

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_wq_read()
 *
 * This function is called when user space runs:
 *
 *      cat /dev/simple_workqueue
 *
 * or:
 *
 *      read(fd, buffer, count)
 *
 * In this example, read() outputs the current workqueue status:
 *
 *      simple_workqueue status
 *      -----------------------
 *      job_busy         : 0
 *      job_submit_count : 1
 *      job_done_count   : 1
 *      current_message  : hello
 *      last_done_message: hello
 *
 * Parameter explanation:
 *
 * file:
 *      Represents the opened /dev/simple_workqueue file.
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
 * If we do not update ppos, cat may keep reading the same data forever.
 */
static ssize_t simple_wq_read(struct file *file,
                              char __user *user_buffer,
                              size_t count,
                              loff_t *ppos)
{
    /*
     * kbuf is a temporary kernel buffer used to store the output string.
     */
    char kbuf[READ_BUFFER_SIZE];

    /*
     * current_copy stores a snapshot of the current job_message.
     */
    char current_copy[JOB_MESSAGE_SIZE];

    /*
     * done_copy stores a snapshot of last_done_message.
     */
    char done_copy[JOB_MESSAGE_SIZE];

    /*
     * len is the valid data length inside kbuf.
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
     * This example does not use file.
     */
    (void)file;

    /*
     * Clear the local copy buffers first.
     */
    memset(current_copy, 0, sizeof(current_copy));
    memset(done_copy, 0, sizeof(done_copy));

    /*
     * Lock before copying shared string states.
     */
    mutex_lock(&job_lock);

    /*
     * Copy the current job message.
     */
    strscpy(current_copy, job_message, sizeof(current_copy));

    /*
     * Copy the most recently completed job message.
     */
    strscpy(done_copy, last_done_message, sizeof(done_copy));

    /*
     * Unlock after copying the shared data.
     */
    mutex_unlock(&job_lock);

    /*
     * Format the current driver status into text.
     *
     * scnprintf() is similar to snprintf(), but it is commonly used
     * in kernel code.
     */
    len = scnprintf(kbuf, sizeof(kbuf),
                    "simple_workqueue status\n"
                    "-----------------------\n"
                    "job_busy         : %d\n"
                    "job_submit_count : %lld\n"
                    "job_done_count   : %lld\n"
                    "current_message  : %s\n"
                    "last_done_message: %s\n",
                    atomic_read(&job_busy),
                    atomic64_read(&job_submit_count),
                    atomic64_read(&job_done_count),
                    current_copy,
                    done_copy);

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
 * simple_wq_write()
 *
 * This function is called when user space runs:
 *
 *      echo "hello workqueue" > /dev/simple_workqueue
 *
 * In this example, write() does not perform time-consuming work.
 *
 * It only does:
 *
 * 1. copy_from_user()
 * 2. save the job message
 * 3. queue_work()
 *
 * The real time-consuming work is done in simple_work_function().
 */
static ssize_t simple_wq_write(struct file *file,
                               const char __user *user_buffer,
                               size_t count,
                               loff_t *ppos)
{
    /*
     * temp_buffer temporarily stores the string written from user space.
     *
     * The data is first copied into temp_buffer.
     * Then we trim spaces and newline characters.
     * Finally, we save it into the global job_message.
     */
    char temp_buffer[JOB_MESSAGE_SIZE];

    /*
     * cmd points to the trimmed string.
     *
     * strim() removes leading and trailing whitespace characters,
     * including newline characters.
     */
    char *cmd;

    /*
     * len is the number of bytes to copy from user space.
     */
    size_t len;

    /*
     * queued stores whether queue_work() succeeds.
     */
    bool queued;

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
     * This example allows only one job at a time.
     *
     * atomic_cmpxchg(&job_busy, 0, 1) means:
     *
     *      If job_busy is currently 0, change it to 1.
     *      Return the old value.
     *
     * If the returned value is not 0, it means a job is already
     * pending or running.
     *
     * In that case, return -EBUSY.
     */
    if (atomic_cmpxchg(&job_busy, 0, 1) != 0) {
        pr_info("simple_workqueue: job is busy, reject new job\n");
        return -EBUSY;
    }

    /*
     * Copy at most JOB_MESSAGE_SIZE - 1 bytes.
     *
     * The last byte is reserved for the string terminator '\0'.
     */
    len = min(count, sizeof(temp_buffer) - 1);

    /*
     * Clear temp_buffer first.
     */
    memset(temp_buffer, 0, sizeof(temp_buffer));

    /*
     * copy_from_user() copies data from a user-space buffer
     * into a kernel buffer.
     *
     * Note:
     *
     * The kernel must not directly read user_buffer.
     */
    if (copy_from_user(temp_buffer, user_buffer, len)) {
        /*
         * If copy_from_user() fails, clear job_busy back to 0.
         *
         * Otherwise, the driver would think a job is always busy,
         * and future jobs could never be submitted.
         */
        atomic_set(&job_busy, 0);
        return -EFAULT;
    }

    /*
     * Add the C string terminator.
     */
    temp_buffer[len] = '\0';

    /*
     * Remove leading and trailing spaces and newline characters.
     *
     * For example:
     *
     *      "hello workqueue\n"
     *
     * becomes:
     *
     *      "hello workqueue"
     */
    cmd = strim(temp_buffer);

    /*
     * If the trimmed string is empty, treat it as an invalid job.
     */
    if (cmd[0] == '\0') {
        atomic_set(&job_busy, 0);
        return -EINVAL;
    }

    /*
     * Lock before updating job_message.
     */
    mutex_lock(&job_lock);

    /*
     * Clear the old job_message.
     */
    memset(job_message, 0, sizeof(job_message));

    /*
     * Save the new job message.
     */
    strscpy(job_message, cmd, sizeof(job_message));

    /*
     * Unlock after updating the shared data.
     */
    mutex_unlock(&job_lock);

    /*
     * Queue the work item into the workqueue.
     *
     * queue_work() returns true if the work item is successfully queued.
     *
     * It may return false if the work item is already in the queue.
     */
    queued = queue_work(simple_wq, &simple_work);
    if (!queued) {
        /*
         * If queue_work() fails, clear job_busy back to 0.
         */
        atomic_set(&job_busy, 0);
        pr_err("simple_workqueue: queue_work failed\n");
        return -EBUSY;
    }

    /*
     * Increase the submitted job counter by 1.
     */
    atomic64_inc(&job_submit_count);

    /*
     * Print a log message.
     */
    pr_info("simple_workqueue: job queued, message=\"%s\"\n", cmd);

    /*
     * Return count on success.
     *
     * Note:
     *
     * This only means the job has been queued.
     * It does not mean the work function has already finished.
     */
    return count;
}

/*
 * simple_wq_fops
 *
 * file_operations is the mapping table between the char driver
 * and the Linux VFS.
 *
 * When user space calls open/read/write/close, the kernel uses this table
 * to call the corresponding driver function.
 */
static const struct file_operations simple_wq_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_workqueue", ...)
     * calls simple_wq_open().
     */
    .open = simple_wq_open,

    /*
     * close(fd)
     * calls simple_wq_release().
     */
    .release = simple_wq_release,

    /*
     * read(fd, buffer, count)
     * calls simple_wq_read().
     */
    .read = simple_wq_read,

    /*
     * write(fd, buffer, count)
     * calls simple_wq_write().
     */
    .write = simple_wq_write,
};

/*
 * simple_wq_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize driver state
 * 2. Create the workqueue
 * 3. Initialize the work item
 * 4. Allocate major/minor device numbers
 * 5. Initialize cdev
 * 6. Register cdev
 * 7. Create class
 * 8. Create device node
 */
static int __init simple_wq_init(void)
{
    /*
     * ret stores the return value of kernel APIs.
     */
    int ret;

    /*
     * Initialize string buffers.
     */
    memset(job_message, 0, sizeof(job_message));
    memset(last_done_message, 0, sizeof(last_done_message));

    /*
     * Initialize the busy flag.
     *
     * At module load time, no job is pending or running.
     */
    atomic_set(&job_busy, 0);

    /*
     * Initialize counters.
     */
    atomic64_set(&job_submit_count, 0);
    atomic64_set(&job_done_count, 0);

    /*
     * Create a workqueue.
     *
     * alloc_workqueue() parameters:
     *
     * WORKQUEUE_NAME:
     *      The workqueue name.
     *
     * WQ_UNBOUND:
     *      This workqueue is not bound to a specific CPU.
     *      The kernel may schedule the worker on a suitable CPU.
     *
     * 1:
     *      max_active.
     *      This controls how many work items can run at the same time.
     *
     *      Here we use 1, meaning only one work item runs at a time.
     *      This is easier for beginners to understand.
     */
    simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
    if (!simple_wq) {
        pr_err("simple_workqueue: failed to create workqueue\n");
        return -ENOMEM;
    }

    /*
     * Initialize the work item.
     *
     * INIT_WORK() binds simple_work to simple_work_function.
     *
     * Later, when we call:
     *
     *      queue_work(simple_wq, &simple_work)
     *
     * a kernel worker thread will execute:
     *
     *      simple_work_function()
     */
    INIT_WORK(&simple_work, simple_work_function);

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
        pr_err("simple_workqueue: failed to allocate device number\n");
        destroy_workqueue(simple_wq);
        simple_wq = NULL;
        return ret;
    }

    /*
     * Initialize cdev and bind it to file_operations.
     */
    cdev_init(&simple_wq_cdev, &simple_wq_fops);

    /*
     * Set the cdev owner.
     */
    simple_wq_cdev.owner = THIS_MODULE;

    /*
     * Add cdev to the kernel.
     *
     * After this succeeds, the kernel knows this char device exists.
     */
    ret = cdev_add(&simple_wq_cdev, dev_number, 1);
    if (ret < 0) {
        pr_err("simple_workqueue: failed to add cdev\n");
        unregister_chrdev_region(dev_number, 1);
        destroy_workqueue(simple_wq);
        simple_wq = NULL;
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
    simple_wq_class = class_create(CLASS_NAME);
#else
    simple_wq_class = class_create(THIS_MODULE, CLASS_NAME);
#endif

    /*
     * Check whether class_create() failed.
     */
    if (IS_ERR(simple_wq_class)) {
        pr_err("simple_workqueue: failed to create class\n");
        ret = PTR_ERR(simple_wq_class);
        goto err_cdev_del;
    }

    /*
     * Create the device.
     *
     * After this succeeds, udev usually creates:
     *
     *      /dev/simple_workqueue
     */
    simple_wq_device = device_create(simple_wq_class,
                                     NULL,
                                     dev_number,
                                     NULL,
                                     DEVICE_NAME);

    /*
     * Check whether device_create() failed.
     */
    if (IS_ERR(simple_wq_device)) {
        pr_err("simple_workqueue: failed to create device\n");
        ret = PTR_ERR(simple_wq_device);
        goto err_class_destroy;
    }

    /*
     * Print module load success message.
     */
    pr_info("simple_workqueue: module loaded\n");

    /*
     * Print the created device node.
     */
    pr_info("simple_workqueue: created /dev/%s\n", DEVICE_NAME);

    /*
     * Print major and minor numbers.
     */
    pr_info("simple_workqueue: major=%d minor=%d\n",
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
    class_destroy(simple_wq_class);

err_cdev_del:
    cdev_del(&simple_wq_cdev);
    unregister_chrdev_region(dev_number, 1);
    destroy_workqueue(simple_wq);
    simple_wq = NULL;

    /*
     * Return the error code to tell insmod that module loading failed.
     */
    return ret;
}

/*
 * simple_wq_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * The cleanup order is usually the reverse of the init order:
 *
 * 1. Destroy the device
 * 2. Destroy the class
 * 3. Delete cdev
 * 4. Release the device number
 * 5. Wait for queued work to finish and destroy the workqueue
 */
static void __exit simple_wq_exit(void)
{
    /*
     * Remove /dev/simple_workqueue first.
     *
     * This prevents new user-space open/write operations from coming in.
     */
    device_destroy(simple_wq_class, dev_number);

    /*
     * Remove /sys/class/simple_workqueue_class.
     */
    class_destroy(simple_wq_class);

    /*
     * Remove cdev from the kernel.
     */
    cdev_del(&simple_wq_cdev);

    /*
     * Release the major/minor device number.
     */
    unregister_chrdev_region(dev_number, 1);

    /*
     * flush_workqueue() waits until all already queued work items
     * in this workqueue are finished.
     *
     * This step is important.
     *
     * If the module is unloaded while a work function is still running,
     * but the module code has already been removed, the kernel may crash
     * when the work function continues executing.
     */
    flush_workqueue(simple_wq);

    /*
     * destroy_workqueue() destroys the workqueue.
     *
     * After this, queue_work() must not be called on this workqueue.
     */
    destroy_workqueue(simple_wq);

    /*
     * Set the pointer to NULL to avoid accidental reuse.
     */
    simple_wq = NULL;

    /*
     * Print module unload message.
     */
    pr_info("simple_workqueue: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_wq_init() when insmod is used.
 */
module_init(simple_wq_init);

/*
 * Tell the kernel to execute simple_wq_exit() when rmmod is used.
 */
module_exit(simple_wq_exit);

/*
 * Declare the module license.
 *
 * GPL is commonly used for Linux kernel modules.
 */
MODULE_LICENSE("GPL");

/*
 * Declare the module author.
 */
MODULE_AUTHOR("Zale Study Example");

/*
 * Declare the module description.
 */
MODULE_DESCRIPTION("Simple char driver with workqueue for Raspberry Pi 5 study");
