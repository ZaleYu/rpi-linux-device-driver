/*
 * simple_private_drv.c
 *
 * This is a basic Linux driver example for file->private_data.
 *
 * This example uses a misc device and creates:
 *
 *      /dev/simple_private
 *
 * The main point of this example is not the misc device framework.
 *
 * The main point is:
 *
 *      How to use file->private_data to store per-open context.
 *
 * ------------------------------------------------------------
 *
 * What is file->private_data?
 *
 * Every time user space opens a device, the kernel creates one:
 *
 *      struct file
 *
 * This struct file represents one opened file instance.
 *
 * Inside struct file, there is a field:
 *
 *      void *private_data;
 *
 * A driver can use this field to store its own per-open context.
 *
 * ------------------------------------------------------------
 *
 * Why do we need file->private_data?
 *
 * A driver often needs to keep state for each open file descriptor.
 *
 * For example:
 *
 *      Process A opens /dev/mydev.
 *      Process B opens /dev/mydev.
 *
 * A and B may need their own:
 *
 *      buffer
 *      read offset
 *      mode
 *      session state
 *      command state
 *
 * This kind of "one state per opened fd" data is suitable for:
 *
 *      file->private_data
 *
 * ------------------------------------------------------------
 *
 * Behavior of this example:
 *
 * 1. open():
 *
 *      kzalloc() allocates one struct simple_private_ctx.
 *      The context is initialized.
 *      file->private_data = ctx.
 *
 * 2. write():
 *
 *      Get ctx from file->private_data.
 *      Save user-space data into ctx->buffer.
 *
 * 3. read():
 *
 *      Get ctx from file->private_data.
 *      Return ctx->buffer to user space.
 *
 * 4. release():
 *
 *      Get ctx from file->private_data.
 *      kfree(ctx).
 *      file->private_data = NULL.
 *
 * ------------------------------------------------------------
 *
 * This is a software-only driver.
 *
 * It does not need:
 *
 * - GPIO
 * - I2C
 * - SPI
 * - interrupt
 * - DTS / overlay
 * - platform driver
 */

#include <linux/module.h>       /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>       /* pr_info, pr_err */
#include <linux/init.h>         /* __init, __exit */
#include <linux/fs.h>           /* struct file_operations */
#include <linux/miscdevice.h>   /* struct miscdevice, misc_register, misc_deregister */
#include <linux/uaccess.h>      /* copy_to_user, copy_from_user */
#include <linux/slab.h>         /* kzalloc, kfree */
#include <linux/mutex.h>        /* mutex_init, mutex_lock, mutex_unlock */
#include <linux/atomic.h>       /* atomic64_t, atomic64_inc_return */
#include <linux/string.h>       /* memset */

/*
 * DEVICE_NAME is the device node name under /dev.
 *
 * After misc_register() succeeds, the driver creates:
 *
 *      /dev/simple_private
 */
#define DEVICE_NAME "simple_private"

/*
 * PRIVATE_BUFFER_SIZE is the buffer size for each open instance.
 *
 * Important:
 *
 * This buffer is not a global shared buffer.
 *
 * It is stored inside struct simple_private_ctx.
 *
 * This means:
 *
 *      Each open has its own buffer.
 */
#define PRIVATE_BUFFER_SIZE 256

/*
 * struct simple_private_ctx
 *
 * This is the data structure that will be attached to file->private_data.
 *
 * Every open() allocates a new struct simple_private_ctx.
 *
 * So if user space opens the device three times:
 *
 *      fd1 = open("/dev/simple_private", ...)
 *      fd2 = open("/dev/simple_private", ...)
 *      fd3 = open("/dev/simple_private", ...)
 *
 * then the kernel will have three different ctx objects.
 */
struct simple_private_ctx {
    /*
     * open_id is the ID of this open instance.
     *
     * This is only used for debugging and observation.
     *
     * For example:
     *
     *      First open  -> open_id = 1
     *      Second open -> open_id = 2
     *      Third open  -> open_id = 3
     */
    u64 open_id;

    /*
     * buffer is the private data buffer for this open instance.
     *
     * write() stores user-space data into this buffer.
     * read() reads data from this buffer back to user space.
     */
    char buffer[PRIVATE_BUFFER_SIZE];

    /*
     * data_len records how many valid bytes are currently stored
     * in buffer.
     */
    size_t data_len;

    /*
     * read_count records how many times this fd has been read.
     *
     * Important:
     *
     * This is per-open data.
     * It is not shared by the whole driver.
     */
    unsigned int read_count;

    /*
     * write_count records how many times this fd has been written.
     *
     * Important:
     *
     * This is also per-open data.
     */
    unsigned int write_count;

    /*
     * lock protects the data inside this ctx.
     *
     * Why is a lock still needed for per-open data?
     *
     * Because the same fd may be used by multiple threads at the same time.
     *
     * For example:
     *
     *      Thread A reads from the same fd.
     *      Thread B writes to the same fd.
     *
     * Therefore, even per-open data may still need locking.
     */
    struct mutex lock;
};

/*
 * next_open_id is a global counter.
 *
 * Every open() increases this counter by 1 to generate a new open_id.
 */
static atomic64_t next_open_id;

/*
 * active_open_count records how many fds are currently still open.
 *
 * This is only for debugging and observation.
 */
static atomic64_t active_open_count;

/*
 * simple_private_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_private", O_RDWR)
 *
 * Main purpose:
 *
 *      Allocate per-open context.
 *      Attach it to file->private_data.
 */
static int simple_private_open(struct inode *inode, struct file *file)
{
    /*
     * ctx is the private context for this specific open instance.
     */
    struct simple_private_ctx *ctx;

    /*
     * new_id is the ID for this open instance.
     */
    s64 new_id;

    /*
     * inode is not used in this example.
     */
    (void)inode;

    /*
     * kzalloc() allocates kernel memory.
     *
     * Difference between kmalloc() and kzalloc():
     *
     *      kmalloc() only allocates memory.
     *      kzalloc() allocates memory and clears it to zero.
     *
     * This example uses kzalloc() because it is safer and easier
     * for beginners.
     *
     * GFP_KERNEL means:
     *
     *      This allocation happens in process context and may sleep.
     *
     * open() runs in process context, so GFP_KERNEL is allowed here.
     */
    ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
    if (!ctx)
        return -ENOMEM;

    /*
     * Initialize the per-open mutex.
     */
    mutex_init(&ctx->lock);

    /*
     * Generate a new open_id.
     */
    new_id = atomic64_inc_return(&next_open_id);

    /*
     * Save the open_id into this context.
     */
    ctx->open_id = (u64)new_id;

    /*
     * These fields are already zero because kzalloc() cleared the memory.
     *
     * They are written explicitly here to make the initial state clear
     * for beginners.
     */
    ctx->data_len = 0;
    ctx->read_count = 0;
    ctx->write_count = 0;

    /*
     * This is the most important line in this example:
     *
     *      file->private_data = ctx;
     *
     * From this point on, read(), write(), and release() for this fd
     * can get this same ctx back through file->private_data.
     */
    file->private_data = ctx;

    /*
     * Increase the active open count by 1.
     */
    atomic64_inc(&active_open_count);

    /*
     * Print a log message.
     */
    pr_info("simple_private: open, open_id=%llu, active_open_count=%lld\n",
            ctx->open_id,
            atomic64_read(&active_open_count));

    /*
     * Return 0 to indicate open success.
     */
    return 0;
}

/*
 * simple_private_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 *
 * Main purpose:
 *
 *      Get ctx from file->private_data.
 *      Free ctx by using kfree().
 *      Set file->private_data to NULL.
 */
static int simple_private_release(struct inode *inode, struct file *file)
{
    /*
     * Get the private context for this fd from file->private_data.
     */
    struct simple_private_ctx *ctx = file->private_data;

    /*
     * inode is not used in this example.
     */
    (void)inode;

    /*
     * Normally, ctx should not be NULL.
     *
     * However, defensive checks are good driver practice.
     */
    if (!ctx) {
        pr_info("simple_private: release called with NULL private_data\n");
        return 0;
    }

    /*
     * Print statistics for this fd.
     */
    pr_info("simple_private: release, open_id=%llu, read_count=%u, write_count=%u\n",
            ctx->open_id,
            ctx->read_count,
            ctx->write_count);

    /*
     * Free the memory allocated in open().
     *
     * This pairing is very important:
     *
     *      open()    -> kzalloc()
     *      release() -> kfree()
     *
     * Without kfree(), the driver would leak kernel memory.
     */
    kfree(ctx);

    /*
     * Avoid a dangling pointer.
     *
     * After release(), this struct file is going away soon.
     *
     * Still, setting the pointer to NULL is a good habit.
     */
    file->private_data = NULL;

    /*
     * Decrease the active open count by 1.
     */
    atomic64_dec(&active_open_count);

    /*
     * Print the current active open count.
     */
    pr_info("simple_private: active_open_count=%lld\n",
            atomic64_read(&active_open_count));

    /*
     * Return 0 to indicate close success.
     */
    return 0;
}

/*
 * simple_private_read()
 *
 * This function is called when user space runs:
 *
 *      read(fd, user_buffer, count)
 *
 * Main point:
 *
 *      This function does not read from a global buffer.
 *
 *      It reads from:
 *
 *          file->private_data -> ctx->buffer
 *
 * Therefore, each fd reads its own data.
 */
static ssize_t simple_private_read(struct file *file,
                                   char __user *user_buffer,
                                   size_t count,
                                   loff_t *ppos)
{
    /*
     * Get the private context for this fd.
     */
    struct simple_private_ctx *ctx = file->private_data;

    /*
     * bytes_available means how many bytes are still available to read.
     */
    size_t bytes_available;

    /*
     * bytes_to_read means how many bytes will actually be copied
     * to user space in this read() call.
     */
    size_t bytes_to_read;

    /*
     * If ctx is NULL, open() did not correctly set private_data.
     */
    if (!ctx)
        return -ENODEV;

    /*
     * If user space wants to read 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Lock this ctx to protect:
     *
     *      ctx->buffer
     *      ctx->data_len
     *      ctx->read_count
     */
    mutex_lock(&ctx->lock);

    /*
     * If the current file position is already greater than or equal
     * to data_len, this fd has already read all available data.
     *
     * Return 0 to indicate EOF.
     *
     * This allows cat or a read loop to stop correctly.
     */
    if (*ppos >= ctx->data_len) {
        mutex_unlock(&ctx->lock);
        return 0;
    }

    /*
     * Calculate how many bytes are still available from the current
     * file position.
     */
    bytes_available = ctx->data_len - *ppos;

    /*
     * This read operation can copy at most:
     *
     * 1. count bytes requested by user space
     * 2. bytes_available bytes remaining in ctx->buffer
     *
     * So we take the smaller value.
     */
    bytes_to_read = min(count, bytes_available);

    /*
     * copy_to_user() copies data from kernel memory to user-space memory.
     *
     * Note:
     *
     * The kernel must not directly write to user_buffer.
     *
     * Wrong:
     *
     *      memcpy(user_buffer, ctx->buffer + *ppos, bytes_to_read);
     *
     * Correct:
     *
     *      copy_to_user(user_buffer, ctx->buffer + *ppos, bytes_to_read);
     */
    if (copy_to_user(user_buffer, ctx->buffer + *ppos, bytes_to_read)) {
        mutex_unlock(&ctx->lock);
        return -EFAULT;
    }

    /*
     * Update the file position.
     *
     * This allows the next read() call to continue from the next byte.
     */
    *ppos += bytes_to_read;

    /*
     * Update this fd's own read_count.
     */
    ctx->read_count++;

    /*
     * Print a log message.
     */
    pr_info("simple_private: read, open_id=%llu, bytes=%zu, read_count=%u\n",
            ctx->open_id,
            bytes_to_read,
            ctx->read_count);

    /*
     * Unlock this ctx.
     */
    mutex_unlock(&ctx->lock);

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_private_write()
 *
 * This function is called when user space runs:
 *
 *      write(fd, user_buffer, count)
 *
 * Main point:
 *
 *      This function does not write to a global buffer.
 *
 *      It writes to:
 *
 *          file->private_data -> ctx->buffer
 *
 * Therefore, each fd has its own buffer.
 */
static ssize_t simple_private_write(struct file *file,
                                    const char __user *user_buffer,
                                    size_t count,
                                    loff_t *ppos)
{
    /*
     * Get the private context for this fd.
     */
    struct simple_private_ctx *ctx = file->private_data;

    /*
     * bytes_to_write means how many bytes will actually be copied
     * from user space into ctx->buffer.
     */
    size_t bytes_to_write;

    /*
     * If ctx is NULL, private_data was not created correctly.
     */
    if (!ctx)
        return -ENODEV;

    /*
     * If user space wants to write 0 bytes, return 0 directly.
     */
    if (count == 0)
        return 0;

    /*
     * Write at most PRIVATE_BUFFER_SIZE - 1 bytes.
     *
     * The last byte is reserved for '\0'.
     *
     * This makes it easier to print ctx->buffer with pr_info("%s").
     *
     * read/write can handle binary data in real drivers.
     *
     * However, this beginner example mainly uses strings for observation.
     */
    bytes_to_write = min(count, (size_t)(PRIVATE_BUFFER_SIZE - 1));

    /*
     * Lock this ctx before modifying its buffer.
     */
    mutex_lock(&ctx->lock);

    /*
     * Clear old data.
     *
     * This is not strictly required, but it makes debugging easier
     * for beginners.
     */
    memset(ctx->buffer, 0, sizeof(ctx->buffer));

    /*
     * copy_from_user() copies data from user-space memory to kernel memory.
     *
     * Note:
     *
     * The kernel must not directly read user_buffer.
     *
     * Wrong:
     *
     *      memcpy(ctx->buffer, user_buffer, bytes_to_write);
     *
     * Correct:
     *
     *      copy_from_user(ctx->buffer, user_buffer, bytes_to_write);
     */
    if (copy_from_user(ctx->buffer, user_buffer, bytes_to_write)) {
        mutex_unlock(&ctx->lock);
        return -EFAULT;
    }

    /*
     * Save the valid data length.
     */
    ctx->data_len = bytes_to_write;

    /*
     * Reset *ppos to 0.
     *
     * Why?
     *
     * This example behaves like a simple message buffer.
     *
     * If user space uses the same fd like this:
     *
     *      write(fd, "hello", 5)
     *      read(fd, buf, sizeof(buf))
     *
     * we want read() to read from the beginning of the buffer.
     *
     * Therefore, after write(), reset the file position to 0.
     *
     * In real drivers, whether this behavior is correct depends on
     * the driver's design.
     */
    *ppos = 0;

    /*
     * Update this fd's own write_count.
     */
    ctx->write_count++;

    /*
     * Print a log message.
     */
    pr_info("simple_private: write, open_id=%llu, bytes=%zu, write_count=%u, data=\"%s\"\n",
            ctx->open_id,
            bytes_to_write,
            ctx->write_count,
            ctx->buffer);

    /*
     * Unlock this ctx.
     */
    mutex_unlock(&ctx->lock);

    /*
     * Return the number of bytes actually written.
     */
    return bytes_to_write;
}

/*
 * simple_private_fops
 *
 * file_operations is the mapping table between user-space system calls
 * and driver functions.
 *
 * Even though this driver uses a misc device, it still needs to provide
 * file_operations.
 */
static const struct file_operations simple_private_fops = {
    /*
     * THIS_MODULE means these file operations belong to the current module.
     *
     * When the device is being used, the kernel increases the module
     * reference count to help prevent the module from being removed
     * while it is still in use.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_private", ...)
     * calls simple_private_open().
     */
    .open = simple_private_open,

    /*
     * read(fd, buffer, count)
     * calls simple_private_read().
     */
    .read = simple_private_read,

    /*
     * write(fd, buffer, count)
     * calls simple_private_write().
     */
    .write = simple_private_write,

    /*
     * close(fd)
     * calls simple_private_release().
     */
    .release = simple_private_release,
};

/*
 * simple_private_device
 *
 * This is the core data structure for the misc device.
 *
 * misc_register() uses this structure to create:
 *
 *      /dev/simple_private
 */
static struct miscdevice simple_private_device = {
    /*
     * Use a dynamic minor number.
     *
     * This means the misc framework automatically assigns the minor number.
     */
    .minor = MISC_DYNAMIC_MINOR,

    /*
     * Device node name.
     */
    .name = DEVICE_NAME,

    /*
     * Pointer to file_operations.
     */
    .fops = &simple_private_fops,

    /*
     * Set the permission of /dev/simple_private.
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
 * simple_private_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Main tasks:
 *
 * 1. Initialize global counters.
 * 2. Register the misc device.
 *
 * After this function succeeds, user space should see:
 *
 *      /dev/simple_private
 */
static int __init simple_private_init(void)
{
    /*
     * ret stores the return value of misc_register().
     */
    int ret;

    /*
     * Initialize global counters.
     */
    atomic64_set(&next_open_id, 0);
    atomic64_set(&active_open_count, 0);

    /*
     * Register the misc device.
     *
     * After success, this creates:
     *
     *      /dev/simple_private
     */
    ret = misc_register(&simple_private_device);
    if (ret) {
        pr_err("simple_private: failed to register misc device, ret=%d\n",
               ret);
        return ret;
    }

    /*
     * Print module load success messages.
     */
    pr_info("simple_private: module loaded\n");
    pr_info("simple_private: created /dev/%s\n", DEVICE_NAME);
    pr_info("simple_private: misc minor=%d\n", simple_private_device.minor);

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_private_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Main task:
 *
 *      Unregister the misc device.
 */
static void __exit simple_private_exit(void)
{
    /*
     * Unregister the misc device.
     *
     * This removes:
     *
     *      /dev/simple_private
     */
    misc_deregister(&simple_private_device);

    /*
     * Print module unload message.
     */
    pr_info("simple_private: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_private_init() when insmod is used.
 */
module_init(simple_private_init);

/*
 * Tell the kernel to execute simple_private_exit() when rmmod is used.
 */
module_exit(simple_private_exit);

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
MODULE_DESCRIPTION("Simple misc device example for file private_data study");
