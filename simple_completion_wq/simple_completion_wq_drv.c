/*
 * simple_completion_wq_drv.c
 *
 * This is a Linux kernel completion + workqueue example.
 *
 * This example uses a misc device to create:
 *
 *      /dev/simple_completion_wq
 *
 * ------------------------------------------------------------
 *
 * Core concept of this example:
 *
 *      completion is used to wait until "something is finished".
 *
 * Common use case:
 *
 *      1. A driver submits a command.
 *      2. The command needs background processing.
 *      3. read() or another wait path waits for the command to finish.
 *      4. A workqueue function completes the background work.
 *      5. The workqueue function calls complete().
 *      6. The waiting thread is woken up.
 *
 * ------------------------------------------------------------
 *
 * completion + workqueue flow:
 *
 *      user-space write()
 *          ↓
 *      driver queue_work()
 *          ↓
 *      workqueue function starts processing
 *          ↓
 *      user-space read()
 *          ↓
 *      read() calls wait_for_completion_interruptible_timeout()
 *          ↓
 *      workqueue function finishes processing
 *          ↓
 *      complete_all()
 *          ↓
 *      read() wakes up
 *          ↓
 *      read() returns the job result
 *
 * ------------------------------------------------------------
 *
 * Test method:
 *
 *      echo "job1" > /dev/simple_completion_wq
 *      cat /dev/simple_completion_wq
 *
 * cat waits until the workqueue job is completed, and then prints
 * the result.
 *
 * ------------------------------------------------------------
 *
 * This driver is a software-only driver.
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
#include <linux/kernel.h>       /* pr_info, pr_err, scnprintf */
#include <linux/init.h>         /* __init, __exit */
#include <linux/fs.h>           /* struct file_operations */
#include <linux/miscdevice.h>   /* struct miscdevice, misc_register, misc_deregister */
#include <linux/uaccess.h>      /* copy_to_user, copy_from_user */
#include <linux/workqueue.h>    /* workqueue_struct, work_struct, INIT_WORK, queue_work */
#include <linux/completion.h>   /* struct completion, init_completion, complete_all */
#include <linux/delay.h>        /* msleep */
#include <linux/mutex.h>        /* DEFINE_MUTEX, mutex_lock, mutex_unlock */
#include <linux/atomic.h>       /* atomic64_t */
#include <linux/jiffies.h>      /* msecs_to_jiffies */
#include <linux/moduleparam.h>  /* module_param, MODULE_PARM_DESC */
#include <linux/string.h>       /* memset, strim, strscpy */

/*
 * DEVICE_NAME is the device node name under /dev.
 *
 * After misc_register() succeeds, the kernel creates:
 *
 *      /dev/simple_completion_wq
 */
#define DEVICE_NAME "simple_completion_wq"

/*
 * WORKQUEUE_NAME is the workqueue name.
 *
 * This name is useful for debugging and observation.
 */
#define WORKQUEUE_NAME "simple_completion_wq"

/*
 * JOB_MESSAGE_SIZE is the maximum length of the job message
 * written from user space.
 *
 * Example:
 *
 *      echo "job1" > /dev/simple_completion_wq
 */
#define JOB_MESSAGE_SIZE 128

/*
 * JOB_RESULT_SIZE is the size of the buffer used to store the result
 * generated after the workqueue job finishes.
 */
#define JOB_RESULT_SIZE 256

/*
 * READ_BUFFER_SIZE is the temporary buffer size used by read().
 *
 * read() builds a text output in this buffer and then copies it
 * to user space.
 */
#define READ_BUFFER_SIZE 512

/*
 * DEFAULT_WORK_SLEEP_MS
 *
 * The workqueue function sleeps for 2000 ms by default.
 *
 * This is used to simulate a time-consuming background job.
 */
#define DEFAULT_WORK_SLEEP_MS 2000

/*
 * DEFAULT_WAIT_TIMEOUT_MS
 *
 * This is the timeout used by read() when waiting for completion.
 *
 * If the workqueue job does not complete before this timeout,
 * read() returns -ETIMEDOUT.
 */
#define DEFAULT_WAIT_TIMEOUT_MS 5000

/*
 * work_sleep_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure how many milliseconds the workqueue function sleeps.
 *
 * Default value:
 *
 *      2000 ms
 *
 * Usage:
 *
 *      sudo insmod simple_completion_wq_drv.ko work_sleep_ms=3000
 *
 * Permission:
 *
 *      0444
 *
 * Meaning:
 *
 *      User space can read this parameter from sysfs after the module
 *      is loaded, but cannot modify it at runtime.
 */
static unsigned int work_sleep_ms = DEFAULT_WORK_SLEEP_MS;
module_param(work_sleep_ms, uint, 0444);
MODULE_PARM_DESC(work_sleep_ms, "Simulated work duration in milliseconds");

/*
 * wait_timeout_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure how many milliseconds read() waits for completion.
 *
 * Default value:
 *
 *      5000 ms
 *
 * Usage:
 *
 *      sudo insmod simple_completion_wq_drv.ko wait_timeout_ms=10000
 *
 * Permission:
 *
 *      0444
 *
 * Meaning:
 *
 *      User space can read this parameter from sysfs after the module
 *      is loaded, but cannot modify it at runtime.
 */
static unsigned int wait_timeout_ms = DEFAULT_WAIT_TIMEOUT_MS;
module_param(wait_timeout_ms, uint, 0444);
MODULE_PARM_DESC(wait_timeout_ms, "Read wait timeout in milliseconds");

/*
 * enum job_state
 *
 * This enum describes the current job state.
 */
enum job_state {
    /*
     * There is currently no job.
     */
    JOB_IDLE = 0,

    /*
     * A job has been queued to the workqueue,
     * or it is currently running inside the workqueue function.
     */
    JOB_RUNNING,

    /*
     * The job has completed.
     *
     * The completion object has already been completed by complete_all().
     */
    JOB_DONE,
};

/*
 * simple_wq
 *
 * This is the private workqueue created by this driver.
 *
 * When write() submits a job, it queues simple_work into this workqueue.
 */
static struct workqueue_struct *simple_wq;

/*
 * simple_work
 *
 * This is the work item.
 *
 * After:
 *
 *      queue_work(simple_wq, &simple_work)
 *
 * a kernel worker thread executes:
 *
 *      simple_work_function()
 */
static struct work_struct simple_work;

/*
 * job_completion
 *
 * This is the completion object.
 *
 * read() waits on this object.
 *
 * The workqueue function completes this object after the job is done.
 */
static struct completion job_completion;

/*
 * state_lock
 *
 * This mutex protects the following shared state:
 *
 *      current_state
 *      current_job_id
 *      job_message
 *      job_result
 *
 * Why do we need a mutex?
 *
 * Because write(), read(), and the workqueue function may all access
 * these variables.
 *
 * Without a lock, these shared variables may have race conditions.
 */
static DEFINE_MUTEX(state_lock);

/*
 * current_state
 *
 * This records the current job state.
 */
static enum job_state current_state = JOB_IDLE;

/*
 * current_job_id
 *
 * This value is increased by 1 whenever a new job is submitted.
 *
 * It is mainly used for debugging and observation.
 */
static u64 current_job_id;

/*
 * job_message
 *
 * This buffer stores the job message written from user space.
 */
static char job_message[JOB_MESSAGE_SIZE];

/*
 * job_result
 *
 * This buffer stores the result generated by the workqueue function.
 */
static char job_result[JOB_RESULT_SIZE];

/*
 * Statistics counters.
 *
 * These counters are not required for completion itself.
 *
 * They are only used to help observe driver behavior.
 */
static atomic64_t open_count;
static atomic64_t release_count;
static atomic64_t submit_count;
static atomic64_t work_start_count;
static atomic64_t work_done_count;
static atomic64_t read_count;
static atomic64_t wait_count;
static atomic64_t timeout_count;
static atomic64_t busy_count;

/*
 * job_state_to_string()
 *
 * Convert enum job_state to a readable string.
 *
 * This is useful for read() output and dmesg logs.
 */
static const char *job_state_to_string(enum job_state state)
{
    switch (state) {
    case JOB_IDLE:
        return "IDLE";
    case JOB_RUNNING:
        return "RUNNING";
    case JOB_DONE:
        return "DONE";
    default:
        return "UNKNOWN";
    }
}

/*
 * simple_work_function()
 *
 * This is the actual workqueue function.
 *
 * It is not executed directly inside user-space write().
 *
 * write() only submits the job by calling queue_work().
 * The time-consuming work is done here.
 *
 * ------------------------------------------------------------
 *
 * A workqueue function runs in process context.
 *
 * Therefore, this function can use APIs that may sleep, such as:
 *
 *      msleep()
 *      mutex_lock()
 *      kmalloc(..., GFP_KERNEL)
 *
 * This is different from a timer callback or interrupt handler.
 */
static void simple_work_function(struct work_struct *work)
{
    /*
     * local_job_id is a snapshot of the job id for this job.
     */
    u64 local_job_id;

    /*
     * local_message stores a snapshot of the job message.
     */
    char local_message[JOB_MESSAGE_SIZE];

    /*
     * start_id and done_id are used to print statistics.
     */
    s64 start_id;
    s64 done_id;

    /*
     * This example does not use the work parameter.
     *
     * If a real driver has multiple work items, a common method is
     * to use container_of() to get the outer private data structure
     * from struct work_struct.
     */
    (void)work;

    /*
     * Increase work_start_count by 1 and return the new value.
     */
    start_id = atomic64_inc_return(&work_start_count);

    /*
     * Copy the current job information into local variables.
     *
     * After the copy is done, the mutex can be released.
     *
     * This avoids holding the mutex while msleep() is running.
     */
    mutex_lock(&state_lock);

    local_job_id = current_job_id;

    memset(local_message, 0, sizeof(local_message));
    strscpy(local_message, job_message, sizeof(local_message));

    mutex_unlock(&state_lock);

    /*
     * Print the work start log.
     */
    pr_info("simple_completion_wq: work start, job_id=%llu, start_count=%lld, message=\"%s\"\n",
            local_job_id,
            start_id,
            local_message);

    /*
     * Simulate a time-consuming job.
     *
     * msleep() is allowed here because a workqueue function runs
     * in process context.
     */
    msleep(work_sleep_ms);

    /*
     * The simulated work is now complete.
     *
     * Update job_result and current_state.
     */
    mutex_lock(&state_lock);

    memset(job_result, 0, sizeof(job_result));

    scnprintf(job_result, sizeof(job_result),
              "job completed successfully\n"
              "job_id        : %llu\n"
              "message       : %s\n"
              "work_sleep_ms : %u\n",
              local_job_id,
              local_message,
              work_sleep_ms);

    current_state = JOB_DONE;

    mutex_unlock(&state_lock);

    /*
     * Increase work_done_count by 1 and return the new value.
     */
    done_id = atomic64_inc_return(&work_done_count);

    /*
     * complete_all()
     *
     * This is one of the most important lines in this example.
     *
     * It means:
     *
     *      This job is completed.
     *
     * Any task waiting in wait_for_completion...() will be woken up.
     *
     * Why use complete_all() instead of complete()?
     *
     * complete():
     *
     *      Wake up one waiter.
     *
     * complete_all():
     *
     *      Wake up all waiters.
     *
     * For a teaching example, complete_all() is easier to observe.
     */
    complete_all(&job_completion);

    /*
     * Print the work done log.
     */
    pr_info("simple_completion_wq: work done, job_id=%llu, done_count=%lld\n",
            local_job_id,
            done_id);
}

/*
 * simple_completion_open()
 *
 * This function is called when user space runs:
 *
 *      open("/dev/simple_completion_wq", ...)
 */
static int simple_completion_open(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Increase open_count by 1.
     */
    atomic64_inc(&open_count);

    pr_info("simple_completion_wq: device opened, open_count=%lld\n",
            atomic64_read(&open_count));

    return 0;
}

/*
 * simple_completion_release()
 *
 * This function is called when user space runs:
 *
 *      close(fd)
 */
static int simple_completion_release(struct inode *inode, struct file *file)
{
    /*
     * This example does not use inode or file.
     */
    (void)inode;
    (void)file;

    /*
     * Increase release_count by 1.
     */
    atomic64_inc(&release_count);

    pr_info("simple_completion_wq: device closed, release_count=%lld\n",
            atomic64_read(&release_count));

    return 0;
}

/*
 * simple_completion_write()
 *
 * This function is called when user space runs:
 *
 *      echo "job1" > /dev/simple_completion_wq
 *
 * Main responsibilities:
 *
 *      1. Use copy_from_user() to copy the job message.
 *      2. Check whether another job is already running.
 *      3. Call reinit_completion() before starting a new job.
 *      4. Call queue_work() to submit the job to the workqueue.
 *
 * Important:
 *
 * write() does not wait for the job to finish.
 *
 * write() only starts the job.
 */
static ssize_t simple_completion_write(struct file *file,
                                       const char __user *user_buffer,
                                       size_t count,
                                       loff_t *ppos)
{
    /*
     * kbuf temporarily stores the string written from user space.
     */
    char kbuf[JOB_MESSAGE_SIZE];

    /*
     * cmd points to the string after strim() removes leading/trailing
     * whitespace.
     */
    char *cmd;

    /*
     * len is the number of bytes actually copied from user space.
     */
    size_t len;

    /*
     * queued records whether queue_work() succeeded.
     */
    bool queued;

    /*
     * new_job_id stores the new job id.
     */
    u64 new_job_id;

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
     * Copy at most JOB_MESSAGE_SIZE - 1 bytes.
     *
     * The last byte is reserved for the C string terminator '\0'.
     */
    len = min(count, sizeof(kbuf) - 1);

    /*
     * Clear kbuf first.
     */
    memset(kbuf, 0, sizeof(kbuf));

    /*
     * Copy the command/message from user space.
     *
     * The kernel must not directly read a user-space pointer.
     *
     * Correct method:
     *
     *      copy_from_user()
     */
    if (copy_from_user(kbuf, user_buffer, len))
        return -EFAULT;

    /*
     * Add the C string terminator.
     */
    kbuf[len] = '\0';

    /*
     * Remove leading and trailing whitespace.
     *
     * echo "job1" normally includes a newline character.
     *
     * After strim(), the string becomes:
     *
     *      "job1"
     */
    cmd = strim(kbuf);

    /*
     * Do not accept an empty string as a job message.
     */
    if (cmd[0] == '\0')
        return -EINVAL;

    /*
     * Enter the critical section.
     *
     * We need to check the current state and create a new job.
     */
    mutex_lock(&state_lock);

    /*
     * This example allows only one running job at a time.
     *
     * If current_state is JOB_RUNNING, it means the previous work item
     * has not finished yet.
     *
     * In this case, return -EBUSY.
     */
    if (current_state == JOB_RUNNING) {
        mutex_unlock(&state_lock);

        atomic64_inc(&busy_count);

        pr_info("simple_completion_wq: reject new job, current job still running\n");

        return -EBUSY;
    }

    /*
     * Create a new job id.
     */
    current_job_id++;
    new_job_id = current_job_id;

    /*
     * Save the job message.
     */
    memset(job_message, 0, sizeof(job_message));
    strscpy(job_message, cmd, sizeof(job_message));

    /*
     * Clear the old result.
     */
    memset(job_result, 0, sizeof(job_result));

    /*
     * Change the state to RUNNING.
     */
    current_state = JOB_RUNNING;

    /*
     * reinit_completion()
     *
     * This is one of the most important lines in this example.
     *
     * A completion is a one-shot synchronization object.
     *
     * If the previous job has already completed, the completion object
     * is already in the completed state.
     *
     * Before starting the next job, the driver must call:
     *
     *      reinit_completion()
     *
     * Otherwise, a new read() may think the new job is already complete
     * and may not really wait.
     */
    reinit_completion(&job_completion);

    mutex_unlock(&state_lock);

    /*
     * Queue the work item to the workqueue.
     */
    queued = queue_work(simple_wq, &simple_work);
    if (!queued) {
        /*
         * This should not normally happen because current_state prevents
         * submitting a duplicate running job.
         *
         * If queue_work() really fails, restore the state to IDLE.
         */
        mutex_lock(&state_lock);
        current_state = JOB_IDLE;
        mutex_unlock(&state_lock);

        pr_err("simple_completion_wq: queue_work failed\n");

        return -EBUSY;
    }

    /*
     * Increase submit_count by 1.
     */
    atomic64_inc(&submit_count);

    /*
     * Print the job queued log.
     */
    pr_info("simple_completion_wq: job queued, job_id=%llu, message=\"%s\", submit_count=%lld\n",
            new_job_id,
            cmd,
            atomic64_read(&submit_count));

    /*
     * Return count on success.
     *
     * Important:
     *
     * This only means the job has been queued.
     *
     * It does not mean the job has already completed.
     */
    return count;
}

/*
 * build_read_output()
 *
 * Build the text that read() will return to user space based on
 * the current driver state.
 *
 * The caller must already hold state_lock.
 */
static int build_read_output(char *kbuf, size_t kbuf_size)
{
    /*
     * Generate different output according to current_state.
     */
    if (current_state == JOB_IDLE) {
        return scnprintf(kbuf, kbuf_size,
                         "simple_completion_wq status\n"
                         "---------------------------\n"
                         "state          : %s\n"
                         "message        : no job submitted\n"
                         "submit_count   : %lld\n"
                         "work_start     : %lld\n"
                         "work_done      : %lld\n"
                         "wait_count     : %lld\n"
                         "timeout_count  : %lld\n"
                         "busy_count     : %lld\n",
                         job_state_to_string(current_state),
                         atomic64_read(&submit_count),
                         atomic64_read(&work_start_count),
                         atomic64_read(&work_done_count),
                         atomic64_read(&wait_count),
                         atomic64_read(&timeout_count),
                         atomic64_read(&busy_count));
    }

    if (current_state == JOB_RUNNING) {
        return scnprintf(kbuf, kbuf_size,
                         "simple_completion_wq status\n"
                         "---------------------------\n"
                         "state          : %s\n"
                         "job_id         : %llu\n"
                         "message        : %s\n"
                         "result         : job is still running\n"
                         "submit_count   : %lld\n"
                         "work_start     : %lld\n"
                         "work_done      : %lld\n"
                         "wait_count     : %lld\n"
                         "timeout_count  : %lld\n"
                         "busy_count     : %lld\n",
                         job_state_to_string(current_state),
                         current_job_id,
                         job_message,
                         atomic64_read(&submit_count),
                         atomic64_read(&work_start_count),
                         atomic64_read(&work_done_count),
                         atomic64_read(&wait_count),
                         atomic64_read(&timeout_count),
                         atomic64_read(&busy_count));
    }

    /*
     * JOB_DONE case.
     *
     * In this state, job_result already contains the result generated
     * by the workqueue function.
     */
    return scnprintf(kbuf, kbuf_size,
                     "simple_completion_wq status\n"
                     "---------------------------\n"
                     "state          : %s\n"
                     "%s"
                     "submit_count   : %lld\n"
                     "work_start     : %lld\n"
                     "work_done      : %lld\n"
                     "wait_count     : %lld\n"
                     "timeout_count  : %lld\n"
                     "busy_count     : %lld\n",
                     job_state_to_string(current_state),
                     job_result,
                     atomic64_read(&submit_count),
                     atomic64_read(&work_start_count),
                     atomic64_read(&work_done_count),
                     atomic64_read(&wait_count),
                     atomic64_read(&timeout_count),
                     atomic64_read(&busy_count));
}

/*
 * simple_completion_read()
 *
 * This function is called when user space runs:
 *
 *      cat /dev/simple_completion_wq
 *
 * read() behavior:
 *
 *      If there is no job:
 *
 *          Return "no job submitted" directly.
 *
 *      If a job is running:
 *
 *          Wait for completion.
 *
 *      If a job is already done:
 *
 *          Return the job result directly.
 *
 * ------------------------------------------------------------
 *
 * The most important completion API in this function is:
 *
 *      wait_for_completion_interruptible_timeout()
 *
 * It puts the current process to sleep until:
 *
 *      1. complete() / complete_all() is called
 *      2. timeout happens
 *      3. the wait is interrupted by a signal
 */
static ssize_t simple_completion_read(struct file *file,
                                      char __user *user_buffer,
                                      size_t count,
                                      loff_t *ppos)
{
    /*
     * kbuf is the temporary kernel buffer used to build the output text
     * returned to user space.
     */
    char kbuf[READ_BUFFER_SIZE];

    /*
     * len is the valid data length in kbuf.
     */
    int len;

    /*
     * bytes_available means how many bytes are still available from
     * the current file position.
     */
    size_t bytes_available;

    /*
     * bytes_to_read means how many bytes will actually be copied
     * to user space in this read() call.
     */
    size_t bytes_to_read;

    /*
     * state_snapshot stores the state observed when entering read().
     */
    enum job_state state_snapshot;

    /*
     * wait_ret stores the return value of
     * wait_for_completion_interruptible_timeout().
     */
    long wait_ret;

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
     * If *ppos is not 0, it means the same cat/read loop has already
     * read some data.
     *
     * We do not return immediately here.
     *
     * Instead, we still build the same output text and then use *ppos
     * to decide whether EOF should be returned.
     */

    /*
     * Check the current state first.
     */
    mutex_lock(&state_lock);
    state_snapshot = current_state;
    mutex_unlock(&state_lock);

    /*
     * If the job is still RUNNING, read() waits for completion.
     *
     * The *ppos == 0 condition avoids waiting again during the same
     * cat/read loop after some output has already been read.
     */
    if (state_snapshot == JOB_RUNNING && *ppos == 0) {
        /*
         * Increase wait_count by 1.
         */
        atomic64_inc(&wait_count);

        pr_info("simple_completion_wq: read waits for completion, timeout_ms=%u\n",
                wait_timeout_ms);

        /*
         * Wait for completion.
         *
         * Return value:
         *
         * > 0:
         *      Completion happened before timeout.
         *
         * = 0:
         *      Timeout happened.
         *
         * < 0:
         *      Interrupted by a signal.
         *
         * "interruptible" means:
         *
         *      If the user presses Ctrl+C, read() may be interrupted.
         */
        wait_ret = wait_for_completion_interruptible_timeout(
            &job_completion,
            msecs_to_jiffies(wait_timeout_ms)
        );

        if (wait_ret < 0) {
            pr_info("simple_completion_wq: wait interrupted, ret=%ld\n",
                    wait_ret);
            return wait_ret;
        }

        if (wait_ret == 0) {
            atomic64_inc(&timeout_count);

            pr_info("simple_completion_wq: wait timeout\n");

            return -ETIMEDOUT;
        }

        /*
         * Reaching here means completion was received successfully.
         */
        pr_info("simple_completion_wq: completion received\n");
    }

    /*
     * Build the output string.
     *
     * Note:
     *
     * If read() waited for completion above, current_state should now
     * usually be JOB_DONE.
     */
    mutex_lock(&state_lock);
    len = build_read_output(kbuf, sizeof(kbuf));
    mutex_unlock(&state_lock);

    /*
     * cat repeatedly calls read().
     *
     * If the file position is already greater than or equal to len,
     * all data has already been read.
     *
     * Return 0 to indicate EOF.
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
     *      count bytes requested by user space
     *      bytes_available bytes remaining in kbuf
     */
    bytes_to_read = min(count, bytes_available);

    /*
     * copy_to_user() copies data from the kernel buffer to user space.
     *
     * The kernel must not directly write to a user-space pointer.
     */
    if (copy_to_user(user_buffer, kbuf + *ppos, bytes_to_read))
        return -EFAULT;

    /*
     * Update the file position.
     */
    *ppos += bytes_to_read;

    /*
     * Increase read_count by 1.
     */
    atomic64_inc(&read_count);

    /*
     * Return the number of bytes actually read.
     */
    return bytes_to_read;
}

/*
 * simple_completion_fops
 *
 * file_operations is the mapping table between user-space system calls
 * and driver functions.
 */
static const struct file_operations simple_completion_fops = {
    /*
     * THIS_MODULE lets the kernel increase the module reference count
     * while the device is being used.
     *
     * This helps prevent rmmod while an open file still uses this driver.
     */
    .owner = THIS_MODULE,

    /*
     * open("/dev/simple_completion_wq", ...)
     */
    .open = simple_completion_open,

    /*
     * close(fd)
     */
    .release = simple_completion_release,

    /*
     * read(fd, ...)
     */
    .read = simple_completion_read,

    /*
     * write(fd, ...)
     */
    .write = simple_completion_write,
};

/*
 * simple_completion_miscdev
 *
 * This is the core misc device structure.
 *
 * misc_register() uses this structure to create:
 *
 *      /dev/simple_completion_wq
 */
static struct miscdevice simple_completion_miscdev = {
    /*
     * Dynamically allocate a misc minor number.
     */
    .minor = MISC_DYNAMIC_MINOR,

    /*
     * Device node name under /dev.
     */
    .name = DEVICE_NAME,

    /*
     * file_operations for this misc device.
     */
    .fops = &simple_completion_fops,

    /*
     * This teaching example uses mode 0666 so normal users can test it
     * more easily.
     *
     * A real product driver should choose permissions based on
     * security requirements.
     */
    .mode = 0666,
};

/*
 * simple_completion_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Initialization flow:
 *
 *      1. Check module parameters.
 *      2. Initialize state, counters, and completion.
 *      3. Create a workqueue.
 *      4. Initialize the work item.
 *      5. Register the misc device.
 */
static int __init simple_completion_init(void)
{
    /*
     * ret stores the return value of misc_register().
     */
    int ret;

    /*
     * Check work_sleep_ms.
     *
     * This avoids sleeping too long during testing.
     */
    if (work_sleep_ms > 30000) {
        pr_err("simple_completion_wq: invalid work_sleep_ms=%u, must be <= 30000\n",
               work_sleep_ms);
        return -EINVAL;
    }

    /*
     * Check wait_timeout_ms.
     *
     * If the timeout is too short, read() may timeout before the work
     * function has a chance to finish.
     */
    if (wait_timeout_ms < 100) {
        pr_err("simple_completion_wq: invalid wait_timeout_ms=%u, must be >= 100\n",
               wait_timeout_ms);
        return -EINVAL;
    }

    /*
     * Initialize driver state.
     */
    mutex_lock(&state_lock);

    current_state = JOB_IDLE;
    current_job_id = 0;

    memset(job_message, 0, sizeof(job_message));
    memset(job_result, 0, sizeof(job_result));

    mutex_unlock(&state_lock);

    /*
     * Initialize statistics counters.
     */
    atomic64_set(&open_count, 0);
    atomic64_set(&release_count, 0);
    atomic64_set(&submit_count, 0);
    atomic64_set(&work_start_count, 0);
    atomic64_set(&work_done_count, 0);
    atomic64_set(&read_count, 0);
    atomic64_set(&wait_count, 0);
    atomic64_set(&timeout_count, 0);
    atomic64_set(&busy_count, 0);

    /*
     * Initialize the completion object.
     *
     * At the beginning, there is no job.
     *
     * Therefore, this completion does not represent any completed job yet.
     *
     * Every time write() creates a new job, it calls:
     *
     *      reinit_completion()
     */
    init_completion(&job_completion);

    /*
     * Create a workqueue.
     *
     * alloc_workqueue(name, flags, max_active)
     *
     * Parameter explanation:
     *
     * WORKQUEUE_NAME:
     *      The workqueue name.
     *
     * WQ_UNBOUND:
     *      The workqueue is not bound to a specific CPU.
     *
     * max_active = 1:
     *      At most one work item from this workqueue runs at the same time.
     *
     * For a beginner example, max_active = 1 is easier to understand.
     */
    simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
    if (!simple_wq) {
        pr_err("simple_completion_wq: failed to create workqueue\n");
        return -ENOMEM;
    }

    /*
     * Initialize the work item.
     *
     * Later, when the driver calls:
     *
     *      queue_work(simple_wq, &simple_work)
     *
     * a kernel worker thread will execute:
     *
     *      simple_work_function()
     */
    INIT_WORK(&simple_work, simple_work_function);

    /*
     * Register the misc device.
     *
     * After this succeeds, the kernel creates:
     *
     *      /dev/simple_completion_wq
     */
    ret = misc_register(&simple_completion_miscdev);
    if (ret) {
        pr_err("simple_completion_wq: failed to register misc device, ret=%d\n",
               ret);

        destroy_workqueue(simple_wq);
        simple_wq = NULL;

        return ret;
    }

    /*
     * Print module loaded information.
     */
    pr_info("simple_completion_wq: module loaded\n");
    pr_info("simple_completion_wq: created /dev/%s\n", DEVICE_NAME);
    pr_info("simple_completion_wq: work_sleep_ms=%u, wait_timeout_ms=%u\n",
            work_sleep_ms,
            wait_timeout_ms);

    return 0;
}

/*
 * simple_completion_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Cleanup flow:
 *
 *      1. misc_deregister()
 *      2. flush_workqueue()
 *      3. destroy_workqueue()
 *
 * Why do we need flush_workqueue()?
 *
 * After write() starts a job, the workqueue function may still be running.
 *
 * Before unloading the module, the driver must make sure the work function
 * has finished.
 *
 * Otherwise, after the module code is unloaded, a worker thread may still
 * jump into this module's work function.
 *
 * That can cause a kernel crash.
 */
static void __exit simple_completion_exit(void)
{
    /*
     * First remove /dev/simple_completion_wq.
     *
     * This prevents new user-space open/read/write calls from entering
     * the driver.
     */
    misc_deregister(&simple_completion_miscdev);

    /*
     * Wait until already queued or currently running work has finished.
     */
    flush_workqueue(simple_wq);

    /*
     * Destroy the workqueue.
     */
    destroy_workqueue(simple_wq);

    /*
     * Clear the pointer to avoid accidental reuse.
     */
    simple_wq = NULL;

    /*
     * Print final statistics.
     */
    pr_info("simple_completion_wq: ===== final statistics =====\n");
    pr_info("simple_completion_wq: open_count       = %lld\n",
            atomic64_read(&open_count));
    pr_info("simple_completion_wq: release_count    = %lld\n",
            atomic64_read(&release_count));
    pr_info("simple_completion_wq: submit_count     = %lld\n",
            atomic64_read(&submit_count));
    pr_info("simple_completion_wq: work_start_count = %lld\n",
            atomic64_read(&work_start_count));
    pr_info("simple_completion_wq: work_done_count  = %lld\n",
            atomic64_read(&work_done_count));
    pr_info("simple_completion_wq: read_count       = %lld\n",
            atomic64_read(&read_count));
    pr_info("simple_completion_wq: wait_count       = %lld\n",
            atomic64_read(&wait_count));
    pr_info("simple_completion_wq: timeout_count    = %lld\n",
            atomic64_read(&timeout_count));
    pr_info("simple_completion_wq: busy_count       = %lld\n",
            atomic64_read(&busy_count));

    pr_info("simple_completion_wq: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_completion_init() when insmod is used.
 */
module_init(simple_completion_init);

/*
 * Tell the kernel to execute simple_completion_exit() when rmmod is used.
 */
module_exit(simple_completion_exit);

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
MODULE_DESCRIPTION("Simple completion plus workqueue example for Raspberry Pi 5 study");
