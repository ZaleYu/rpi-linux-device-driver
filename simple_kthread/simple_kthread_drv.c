/*
 * simple_kthread_drv.c
 *
 * This is a very basic Linux kernel thread example.
 *
 * This example does not create:
 *
 *      /dev/xxx
 *      custom sysfs node
 *      debugfs node
 *
 * We only use dmesg to observe the kernel thread behavior.
 *
 * ------------------------------------------------------------
 *
 * What is a kernel thread?
 *
 * A kernel thread is a thread created by the kernel.
 *
 * It is not a user-space process.
 * It does not have a user-space address space.
 *
 * Kernel threads are commonly used by drivers or kernel subsystems
 * to run long-running background work.
 *
 * ------------------------------------------------------------
 *
 * Common use cases of kernel threads:
 *
 * 1. A driver needs a background thread to periodically check status.
 *
 * 2. A driver needs to wait for an event and handle it after it happens.
 *
 * 3. A driver has long-running work that should not be done inside
 *    interrupt context or timer callback context.
 *
 * 4. A driver wants to control its own loop instead of only queuing
 *    one work item at a time.
 *
 * ------------------------------------------------------------
 *
 * Difference between workqueue and kernel thread:
 *
 * Workqueue:
 *
 *      The driver submits a job to a kernel worker thread.
 *      The job finishes and then returns.
 *      It is more suitable for short tasks.
 *
 * Kernel thread:
 *
 *      The driver creates its own kernel thread.
 *      The thread can stay alive for a long time.
 *      The thread function usually contains a while loop.
 *      It is more suitable for long-running background tasks.
 *
 * ------------------------------------------------------------
 *
 * Behavior of this example:
 *
 * 1. After insmod, the driver creates one kernel thread.
 *
 * 2. The kernel thread wakes up every interval_ms milliseconds.
 *
 * 3. Every time the thread wakes up:
 *
 *      loop_count + 1
 *      print a kernel log
 *
 * 4. If max_loops is not 0, the thread exits by itself after running
 *    max_loops loops.
 *
 * 5. During rmmod, the driver uses kthread_stop() to stop the thread safely.
 *
 * ------------------------------------------------------------
 *
 * Important APIs:
 *
 *      kthread_run()
 *          Create and start a kernel thread.
 *
 *      kthread_should_stop()
 *          Used inside the thread function to check whether the thread
 *          should stop.
 *
 *      kthread_stop()
 *          Called during module exit.
 *          It asks the kernel thread to stop and waits until the thread
 *          function returns.
 *
 *      wait_event_interruptible_timeout()
 *          Put the kernel thread to sleep until the timeout expires
 *          or the stop condition becomes true.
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
 * - DTS / overlay
 * - platform driver
 * - char device
 * - misc device
 */

#include <linux/module.h>       /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>       /* pr_info, pr_err */
#include <linux/init.h>         /* __init, __exit */
#include <linux/kthread.h>      /* kthread_run, kthread_should_stop, kthread_stop */
#include <linux/sched.h>        /* current */
#include <linux/wait.h>         /* wait_queue_head_t, DECLARE_WAIT_QUEUE_HEAD */
#include <linux/jiffies.h>      /* msecs_to_jiffies */
#include <linux/atomic.h>       /* atomic_t, atomic64_t */
#include <linux/moduleparam.h>  /* module_param, MODULE_PARM_DESC */
#include <linux/err.h>          /* IS_ERR, PTR_ERR */

/*
 * DEFAULT_INTERVAL_MS
 *
 * The kernel thread wakes up every 1000 ms by default.
 */
#define DEFAULT_INTERVAL_MS 1000

/*
 * THREAD_NAME
 *
 * This is the kernel thread name.
 *
 * After loading the module, you can use ps to observe it.
 *
 * Example:
 *
 *      ps -ef | grep simple_kthread
 */
#define THREAD_NAME "simple_kthread"

/*
 * interval_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure how often the kernel thread wakes up.
 *
 * Default value:
 *
 *      1000 ms
 *
 * Usage:
 *
 *      sudo insmod simple_kthread_drv.ko interval_ms=500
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
static unsigned int interval_ms = DEFAULT_INTERVAL_MS;
module_param(interval_ms, uint, 0444);
MODULE_PARM_DESC(interval_ms, "Kernel thread wake-up interval in milliseconds");

/*
 * max_loops
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Control how many loops the kernel thread can run.
 *
 * Default value:
 *
 *      0
 *
 * Meaning:
 *
 *      0 means unlimited.
 *      The thread keeps running until rmmod calls kthread_stop().
 *
 * Usage:
 *
 *      sudo insmod simple_kthread_drv.ko max_loops=5
 *
 * In this case, the thread returns by itself after 5 loops.
 */
static unsigned int max_loops = 0;
module_param(max_loops, uint, 0444);
MODULE_PARM_DESC(max_loops, "Maximum thread loops, 0 means unlimited");

/*
 * thread_task
 *
 * kthread_run() returns struct task_struct * on success.
 *
 * This pointer represents the kernel thread created by this module.
 *
 * During module exit, this pointer is passed to:
 *
 *      kthread_stop()
 */
static struct task_struct *thread_task;

/*
 * thread_wait_queue
 *
 * This wait queue is used to put the kernel thread to sleep.
 *
 * After each loop, the thread calls:
 *
 *      wait_event_interruptible_timeout()
 *
 * and waits for one of these conditions:
 *
 *      1. interval_ms timeout expires
 *      2. kthread_should_stop() becomes true
 *
 * This is better for learning than using only msleep(interval_ms),
 * because during rmmod the thread can wake up more quickly and exit.
 */
static DECLARE_WAIT_QUEUE_HEAD(thread_wait_queue);

/*
 * thread_started
 *
 * This records whether the kernel thread has started running.
 *
 * It is only used for debugging and observation.
 */
static atomic_t thread_started;

/*
 * thread_exited
 *
 * This records whether the kernel thread has exited.
 *
 * It is only used for debugging and observation.
 */
static atomic_t thread_exited;

/*
 * loop_count
 *
 * This records how many times the thread loop has run.
 */
static atomic64_t loop_count;

/*
 * sleep_count
 *
 * This records how many times the thread entered sleep.
 */
static atomic64_t sleep_count;

/*
 * wakeup_count
 *
 * This records how many times the thread woke up from sleep.
 */
static atomic64_t wakeup_count;

/*
 * simple_kthread_fn()
 *
 * This is the main function of the kernel thread.
 *
 * After kthread_run() creates the thread, the kernel runs this function
 * inside the new kernel thread.
 *
 * Function signature:
 *
 *      static int thread_fn(void *data)
 *
 * Return value:
 *
 *      The return code of the thread when it exits.
 *
 * ------------------------------------------------------------
 *
 * Important:
 *
 * A kernel thread runs in process context.
 *
 * Therefore, a kernel thread can use APIs that may sleep, for example:
 *
 *      wait_event_interruptible_timeout()
 *      msleep()
 *      mutex_lock()
 *      kmalloc(..., GFP_KERNEL)
 *
 * This is different from a timer callback or an interrupt handler.
 */
static int simple_kthread_fn(void *data)
{
    /*
     * current_loop stores the current loop number.
     */
    s64 current_loop;

    /*
     * ret stores the return value of wait_event_interruptible_timeout().
     */
    long ret;

    /*
     * data is the parameter passed from kthread_run().
     *
     * This example does not use it.
     *
     * If a driver has private data, that private data can be passed
     * through this parameter.
     */
    (void)data;

    /*
     * Mark the thread as started.
     */
    atomic_set(&thread_started, 1);

    /*
     * Print the thread start log.
     *
     * current points to the task that is currently running.
     *
     * Here, current is this kernel thread.
     */
    pr_info("simple_kthread: thread started, comm=%s, pid=%d\n",
            current->comm,
            current->pid);

    /*
     * A common kernel thread structure:
     *
     *      while (!kthread_should_stop()) {
     *          do something
     *          sleep or wait for an event
     *      }
     *
     * kthread_should_stop() becomes true after kthread_stop() is called.
     */
    while (!kthread_should_stop()) {
        /*
         * Increase loop_count by 1 and return the new value.
         */
        current_loop = atomic64_inc_return(&loop_count);

        /*
         * Print the current loop number.
         */
        pr_info("simple_kthread: loop=%lld, interval_ms=%u\n",
                current_loop,
                interval_ms);

        /*
         * If max_loops is not 0 and the current loop count has reached
         * max_loops, the thread exits by itself.
         *
         * Example:
         *
         *      sudo insmod simple_kthread_drv.ko max_loops=5
         *
         * Then the thread breaks after 5 loops.
         */
        if (max_loops != 0 && current_loop >= max_loops) {
            pr_info("simple_kthread: max_loops reached, max_loops=%u\n",
                    max_loops);
            break;
        }

        /*
         * Increase sleep_count by 1.
         */
        atomic64_inc(&sleep_count);

        /*
         * Put the kernel thread to sleep for a while.
         *
         * wait_event_interruptible_timeout(queue, condition, timeout)
         *
         * Parameter explanation:
         *
         * thread_wait_queue:
         *      The wait queue where this thread sleeps.
         *
         * kthread_should_stop():
         *      If this condition becomes true, the thread wakes up early.
         *
         * msecs_to_jiffies(interval_ms):
         *      Timeout value converted from milliseconds to jiffies.
         *
         * ------------------------------------------------------------
         *
         * Why not simply use msleep(interval_ms)?
         *
         * msleep() can also put the thread to sleep.
         *
         * However, if the module is being removed while the thread is
         * sleeping for a long time, kthread_stop() may need to wait longer.
         *
         * The benefit of wait_event_interruptible_timeout() is:
         *
         *      The thread sleeps, but it can also check the stop condition.
         *
         * kthread_stop() asks the thread to stop and wakes it up.
         *
         * Therefore, the thread can leave the loop more quickly.
         */
        ret = wait_event_interruptible_timeout(
            thread_wait_queue,
            kthread_should_stop(),
            msecs_to_jiffies(interval_ms)
        );

        /*
         * Increase wakeup_count by 1.
         *
         * It counts all wake-up cases:
         *
         *      timeout wake-up
         *      interrupted wake-up
         *      stop-condition wake-up
         */
        atomic64_inc(&wakeup_count);

        /*
         * Return value of wait_event_interruptible_timeout():
         *
         * ret > 0:
         *      The condition became true before timeout expired.
         *      In this example, this usually means kthread_should_stop()
         *      became true.
         *
         * ret == 0:
         *      Timeout expired.
         *      This is the normal interval_ms wake-up.
         *
         * ret < 0:
         *      Interrupted by a signal.
         *
         * Kernel threads usually do not receive signals like normal
         * user-space processes, but this log is kept to show the full
         * possible behavior.
         */
        if (ret > 0) {
            pr_info("simple_kthread: wake up because stop condition is true\n");
        } else if (ret == 0) {
            pr_info("simple_kthread: wake up because timeout\n");
        } else {
            pr_info("simple_kthread: wake up because interrupted, ret=%ld\n",
                    ret);
        }
    }

    /*
     * Mark the thread as exited.
     */
    atomic_set(&thread_exited, 1);

    /*
     * Print the thread exit log.
     */
    pr_info("simple_kthread: thread exiting, loop_count=%lld\n",
            atomic64_read(&loop_count));

    /*
     * After the thread function returns, the kernel thread exits.
     */
    return 0;
}

/*
 * print_final_statistics()
 *
 * Print final statistics during module exit.
 *
 * This helps you observe:
 *
 *      whether the thread started
 *      whether the thread exited
 *      how many loops ran
 *      how many sleeps happened
 *      how many wake-ups happened
 */
static void print_final_statistics(void)
{
    pr_info("simple_kthread: ===== final statistics =====\n");
    pr_info("simple_kthread: thread_started = %d\n",
            atomic_read(&thread_started));
    pr_info("simple_kthread: thread_exited  = %d\n",
            atomic_read(&thread_exited));
    pr_info("simple_kthread: loop_count     = %lld\n",
            atomic64_read(&loop_count));
    pr_info("simple_kthread: sleep_count    = %lld\n",
            atomic64_read(&sleep_count));
    pr_info("simple_kthread: wakeup_count   = %lld\n",
            atomic64_read(&wakeup_count));
}

/*
 * simple_kthread_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Initialization flow:
 *
 *      1. Check module parameters.
 *      2. Initialize status flags and counters.
 *      3. Create and start the kernel thread.
 */
static int __init simple_kthread_init(void)
{
    /*
     * Check interval_ms.
     *
     * If the interval is too small, the thread wakes up too frequently
     * and prints too many kernel logs.
     */
    if (interval_ms < 100) {
        pr_err("simple_kthread: invalid interval_ms=%u, must be >= 100\n",
               interval_ms);
        return -EINVAL;
    }

    /*
     * Check max_loops.
     *
     * 0 means unlimited.
     *
     * The upper limit 100000 is only used to avoid unreasonable test values.
     */
    if (max_loops > 100000) {
        pr_err("simple_kthread: invalid max_loops=%u, must be <= 100000\n",
               max_loops);
        return -EINVAL;
    }

    /*
     * Initialize status flags.
     */
    atomic_set(&thread_started, 0);
    atomic_set(&thread_exited, 0);

    /*
     * Initialize counters.
     */
    atomic64_set(&loop_count, 0);
    atomic64_set(&sleep_count, 0);
    atomic64_set(&wakeup_count, 0);

    /*
     * kthread_run(threadfn, data, namefmt, ...)
     *
     * Purpose:
     *
     *      Create and start a kernel thread.
     *
     * Parameters:
     *
     * simple_kthread_fn:
     *      The thread function.
     *
     * NULL:
     *      The data passed to the thread function.
     *      This example does not need private data, so NULL is used.
     *
     * THREAD_NAME:
     *      The kernel thread name.
     *
     * Return value:
     *
     *      Success:
     *          struct task_struct *
     *
     *      Failure:
     *          ERR_PTR(...)
     *
     * Note:
     *
     * kthread_run() is equivalent to:
     *
     *      kthread_create()
     *      wake_up_process()
     *
     * This means the thread starts running after it is created.
     */
    thread_task = kthread_run(simple_kthread_fn, NULL, THREAD_NAME);
    if (IS_ERR(thread_task)) {
        /*
         * If thread creation fails, PTR_ERR() extracts the error code.
         */
        int ret = PTR_ERR(thread_task);

        pr_err("simple_kthread: failed to create kernel thread, ret=%d\n",
               ret);

        /*
         * Avoid keeping an error pointer in thread_task.
         */
        thread_task = NULL;

        return ret;
    }

    /*
     * Print module loaded information.
     */
    pr_info("simple_kthread: module loaded\n");
    pr_info("simple_kthread: interval_ms=%u, max_loops=%u\n",
            interval_ms,
            max_loops);

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_kthread_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Cleanup flow:
 *
 *      1. If the thread exists, call kthread_stop().
 *      2. Wait until the thread function returns.
 *      3. Print final statistics.
 *
 * ------------------------------------------------------------
 *
 * kthread_stop() is very important.
 *
 * If the module is unloaded without stopping the kernel thread,
 * the thread may continue running module code later.
 *
 * However, the module code has already been unloaded.
 *
 * This can cause a kernel crash.
 */
static void __exit simple_kthread_exit(void)
{
    /*
     * ret stores the return value of kthread_stop().
     *
     * kthread_stop() returns the return value of the thread function.
     *
     * In this example, simple_kthread_fn() returns 0.
     * Therefore, normally ret should be 0.
     */
    int ret = 0;

    /*
     * If thread_task is not NULL, the thread was created successfully.
     */
    if (thread_task) {
        /*
         * kthread_stop(thread_task)
         *
         * Purpose:
         *
         *      1. Ask the kernel thread to stop.
         *      2. Make kthread_should_stop() return true.
         *      3. Wake up the thread.
         *      4. Wait until the thread function returns.
         *
         * Important:
         *
         * kthread_stop() waits synchronously.
         *
         * It returns only after the thread has really exited.
         */
        pr_info("simple_kthread: stopping kernel thread\n");

        ret = kthread_stop(thread_task);

        pr_info("simple_kthread: kthread_stop returned %d\n", ret);

        /*
         * Set the pointer to NULL to avoid accidental reuse.
         */
        thread_task = NULL;
    }

    /*
     * Print final statistics.
     */
    print_final_statistics();

    /*
     * Print module unloaded information.
     */
    pr_info("simple_kthread: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_kthread_init() when insmod is used.
 */
module_init(simple_kthread_init);

/*
 * Tell the kernel to execute simple_kthread_exit() when rmmod is used.
 */
module_exit(simple_kthread_exit);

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
MODULE_DESCRIPTION("Simple Linux kernel thread example for Raspberry Pi 5 study");
