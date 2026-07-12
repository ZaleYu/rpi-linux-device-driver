/*
 * simple_timer_wq_drv.c
 *
 * This is a basic Linux kernel timer + workqueue example.
 *
 * This example does not create:
 *
 *      /dev/xxx
 *      custom sysfs node
 *      debugfs node
 *
 * We only use dmesg to observe the driver behavior.
 *
 * ------------------------------------------------------------
 *
 * Main concepts in this example:
 *
 *      A timer callback must not sleep.
 *      A workqueue function can sleep.
 *
 * Therefore, a common kernel driver design is:
 *
 *      timer callback
 *          ↓
 *      queue_work()
 *          ↓
 *      workqueue function
 *          ↓
 *      Do the real work that may sleep or take more time
 *
 * ------------------------------------------------------------
 *
 * Behavior of this example:
 *
 * 1. After insmod, the driver creates a kernel timer.
 *
 * 2. The timer fires every timer_period_ms milliseconds.
 *
 * 3. The timer callback does not do time-consuming work.
 *    It only does:
 *
 *      - Increase the tick counter
 *      - Queue a work item
 *      - Restart the timer for the next period
 *
 * 4. The workqueue function is executed by a kernel worker thread.
 *
 * 5. The workqueue function calls msleep(work_sleep_ms).
 *    This simulates work that takes time and may sleep.
 *
 * 6. When rmmod is called:
 *
 *      - Stop the timer
 *      - Wait until the timer callback is finished
 *      - Wait until queued work is finished
 *      - Destroy the workqueue
 *
 * ------------------------------------------------------------
 *
 * Why must a timer callback not sleep?
 *
 * A Linux kernel timer callback usually runs in softirq context.
 *
 * In softirq context, the code must not call functions that may sleep,
 * for example:
 *
 *      msleep()
 *      mutex_lock()
 *      copy_to_user()
 *      blocking I/O
 *
 * Therefore, if the timer expiration needs to trigger heavier work,
 * the timer callback should not do that work directly.
 *
 * One correct design is:
 *
 *      The timer callback calls queue_work().
 *      The workqueue function does the real work.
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
#include <linux/timer.h>        /* struct timer_list, timer_setup, mod_timer,  */
#include <linux/jiffies.h>      /* jiffies, msecs_to_jiffies */
#include <linux/workqueue.h>    /* workqueue_struct, work_struct, alloc_workqueue, INIT_WORK */
#include <linux/delay.h>        /* msleep */
#include <linux/atomic.h>       /* atomic_t, atomic64_t */
#include <linux/moduleparam.h>  /* module_param, MODULE_PARM_DESC */

/*
 * DEFAULT_TIMER_PERIOD_MS
 *
 * The default timer period is 1000 ms.
 *
 * This means the timer fires once every 1 second by default.
 */
#define DEFAULT_TIMER_PERIOD_MS 1000

/*
 * DEFAULT_WORK_SLEEP_MS
 *
 * The default workqueue function sleep time is 500 ms.
 *
 * This is used to simulate work that takes some time to finish.
 */
#define DEFAULT_WORK_SLEEP_MS 500

/*
 * WORKQUEUE_NAME
 *
 * This is the name of the workqueue created by this driver.
 *
 * The name may appear in debug output or tracing tools.
 */
#define WORKQUEUE_NAME "simple_timer_wq"

/*
 * timer_period_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure the timer period.
 *
 * Default value:
 *
 *      1000 ms
 *
 * Usage:
 *
 *      sudo insmod simple_timer_wq_drv.ko timer_period_ms=2000
 *
 * Permission:
 *
 *      0444
 *
 * This means the parameter can be read from sysfs after the module
 * is loaded, but it cannot be modified at runtime.
 *
 * Why not use 0644?
 *
 * Because if the value is changed to 0 or a very small value at runtime,
 * the timer may fire too frequently.
 *
 * For a beginner example, it is safer to keep it read-only after loading.
 */
static unsigned int timer_period_ms = DEFAULT_TIMER_PERIOD_MS;
module_param(timer_period_ms, uint, 0444);
MODULE_PARM_DESC(timer_period_ms, "Timer period in milliseconds");

/*
 * work_sleep_ms
 *
 * This is also a module parameter.
 *
 * Purpose:
 *
 *      Configure how long the workqueue function sleeps.
 *
 * Default value:
 *
 *      500 ms
 *
 * Usage:
 *
 *      sudo insmod simple_timer_wq_drv.ko work_sleep_ms=1500
 *
 * If work_sleep_ms is longer than timer_period_ms, it is possible that:
 *
 *      The next timer event happens before the previous work is finished.
 *
 * This example uses simple_work_busy to avoid queuing the same work item
 * repeatedly while the previous work is still pending or running.
 */
static unsigned int work_sleep_ms = DEFAULT_WORK_SLEEP_MS;
module_param(work_sleep_ms, uint, 0444);
MODULE_PARM_DESC(work_sleep_ms, "Simulated work duration in milliseconds");

/*
 * simple_timer
 *
 * This is the Linux kernel timer object.
 *
 * timer_setup() initializes it.
 *
 * mod_timer() starts it or changes its expiration time.
 *
 * () or timer_delete_sync() stops it safely.
 */
static struct timer_list simple_timer;

/*
 * simple_wq
 *
 * This is the workqueue created by this driver.
 *
 * The timer callback queues a work item into this workqueue.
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
 * the kernel worker thread will later execute:
 *
 *      simple_work_function()
 */
static struct work_struct simple_work;

/*
 * timer_running
 *
 * This flag indicates whether the timer should keep running periodically.
 *
 * 1: timer is running
 * 0: timer is stopped
 *
 * During module exit, this flag is set to 0 first.
 *
 * This prevents the timer callback from calling mod_timer() again.
 */
static atomic_t timer_running;

/*
 * simple_work_busy
 *
 * This flag prevents the same work item from being queued repeatedly.
 *
 * 0: no work is currently pending or running
 * 1: work is already queued or running
 *
 * Why do we need this?
 *
 * If the timer period is short and the work function takes a long time,
 * this situation may happen:
 *
 *      timer tick 1 queues work
 *      work is still running
 *      timer tick 2 happens
 *
 * In this beginner example, we use a simple policy:
 *
 *      If the previous work has not finished yet,
 *      skip queue_work() for this timer tick.
 */
static atomic_t simple_work_busy;

/*
 * timer_tick_count
 *
 * This records how many times the timer callback has been called.
 */
static atomic64_t timer_tick_count;

/*
 * work_queue_count
 *
 * This records how many times queue_work() succeeded.
 */
static atomic64_t work_queue_count;

/*
 * work_start_count
 *
 * This records how many times the workqueue function started running.
 */
static atomic64_t work_start_count;

/*
 * work_done_count
 *
 * This records how many times the workqueue function finished.
 */
static atomic64_t work_done_count;

/*
 * work_skip_count
 *
 * This records how many times queue_work() was skipped because
 * simple_work_busy was already 1.
 *
 * For example, if you load the module with:
 *
 *      timer_period_ms=500
 *      work_sleep_ms=2000
 *
 * it is easier to see this counter increase.
 */
static atomic64_t work_skip_count;

/*
 * work_queue_fail_count
 *
 * This records how many times queue_work() returned false.
 *
 * Normally, because this example uses simple_work_busy as protection,
 * this should not happen often.
 *
 * However, keeping this counter is still useful for debugging.
 */
static atomic64_t work_queue_fail_count;

/*
 * simple_work_function()
 *
 * This is the real workqueue function.
 *
 * It is executed by a kernel worker thread.
 *
 * Important:
 *
 *      A workqueue function runs in process context.
 *
 * Therefore, this function is allowed to call functions that may sleep,
 * for example:
 *
 *      msleep()
 *      mutex_lock()
 *      kmalloc(..., GFP_KERNEL)
 *
 * This is different from a timer callback.
 */
static void simple_work_function(struct work_struct *work)
{
    /*
     * id records which work execution this is.
     *
     * For example:
     *
     *      work_id=1
     *      work_id=2
     *      work_id=3
     */
    s64 id;

    /*
     * sleep_ms stores how long this work execution should sleep.
     */
    unsigned int sleep_ms;

    /*
     * This example does not use the work parameter directly.
     *
     * In a more complex driver, container_of() is commonly used
     * to get the outer private data structure from the work pointer.
     */
    (void)work;

    /*
     * Increase work_start_count by 1 and return the new value.
     */
    id = atomic64_inc_return(&work_start_count);

    /*
     * Read work_sleep_ms into a local variable.
     *
     * In this example, the module parameter is 0444, so it cannot be
     * changed at runtime.
     *
     * Still, using a local variable makes the code meaning clear.
     */
    sleep_ms = work_sleep_ms;

    /*
     * Print a log when work starts.
     */
    pr_info("simple_timer_wq: work start, work_id=%lld, sleep_ms=%u\n",
            id,
            sleep_ms);

    /*
     * Simulate time-consuming work.
     *
     * msleep() makes the current kernel worker thread sleep.
     *
     * This is allowed here because this function runs in workqueue
     * process context.
     *
     * Do not do this inside the timer callback.
     */
    msleep(sleep_ms);

    /*
     * Increase work_done_count by 1.
     */
    atomic64_inc(&work_done_count);

    /*
     * Clear simple_work_busy.
     *
     * This means the current work has finished.
     *
     * The next timer tick is allowed to queue a new work item.
     */
    atomic_set(&simple_work_busy, 0);

    /*
     * Print a log when work is done.
     */
    pr_info("simple_timer_wq: work done, work_id=%lld, done_count=%lld\n",
            id,
            atomic64_read(&work_done_count));
}

/*
 * simple_timer_callback()
 *
 * This callback is called by the kernel when the timer expires.
 *
 * Important:
 *
 *      A timer callback usually runs in softirq context.
 *
 * Therefore, this function must not sleep.
 *
 * Do not do the following operations here:
 *
 *      msleep()
 *      mutex_lock()
 *      copy_to_user()
 *      blocking I/O
 *
 * In this example, the timer callback only does short operations:
 *
 *      1. Increase a counter
 *      2. Queue work
 *      3. Use mod_timer() to schedule the next timer expiration
 */
static void simple_timer_callback(struct timer_list *timer)
{
    /*
     * tick_id is the current timer tick number.
     */
    s64 tick_id;

    /*
     * queued indicates whether queue_work() succeeded.
     */
    bool queued;

    /*
     * period_ms stores the timer period.
     */
    unsigned int period_ms;

    /*
     * This example does not use the timer parameter directly.
     */
    (void)timer;

    /*
     * Increase the timer tick counter by 1 and return the new value.
     */
    tick_id = atomic64_inc_return(&timer_tick_count);

    /*
     * Print the timer tick.
     *
     * Note:
     *
     * This is for learning and debugging.
     *
     * In a real driver, if the timer period is very short, printing
     * a log on every timer tick is usually not a good idea.
     */
    pr_info("simple_timer_wq: timer tick, tick_id=%lld\n", tick_id);

    /*
     * Try to change simple_work_busy from 0 to 1.
     *
     * atomic_cmpxchg(&simple_work_busy, 0, 1) means:
     *
     *      If simple_work_busy is currently 0, change it to 1.
     *      Return the old value.
     *
     * If the return value is 0:
     *
     *      We successfully get permission to queue work.
     *
     * If the return value is not 0:
     *
     *      The previous work is still pending or running.
     *      This timer tick should not queue new work.
     */
    if (atomic_cmpxchg(&simple_work_busy, 0, 1) == 0) {
        /*
         * Queue simple_work into simple_wq.
         *
         * Note:
         *
         * queue_work() does not mean the work function runs immediately.
         *
         * It only puts the work item into the workqueue.
         *
         * Later, a kernel worker thread will execute:
         *
         *      simple_work_function()
         */
        queued = queue_work(simple_wq, &simple_work);

        if (queued) {
            /*
             * queue_work() succeeded.
             */
            atomic64_inc(&work_queue_count);

            pr_info("simple_timer_wq: queue_work success, queue_count=%lld\n",
                    atomic64_read(&work_queue_count));
        } else {
            /*
             * queue_work() returned false.
             *
             * This means the work item was already queued.
             *
             * Normally, this should not happen often because we already
             * protect the queue operation with simple_work_busy.
             *
             * If it happens, we must clear simple_work_busy back to 0.
             *
             * Otherwise, the driver would always think the work is busy.
             */
            atomic_set(&simple_work_busy, 0);
            atomic64_inc(&work_queue_fail_count);

            pr_err("simple_timer_wq: queue_work failed\n");
        }
    } else {
        /*
         * The previous work has not finished yet.
         *
         * Do not queue another work item for this timer tick.
         */
        atomic64_inc(&work_skip_count);

        pr_info("simple_timer_wq: work busy, skip queue_work, skip_count=%lld\n",
                atomic64_read(&work_skip_count));
    }

    /*
     * If timer_running is still 1, schedule the next timer expiration.
     *
     * A Linux kernel timer is one-shot by default.
     *
     * This means:
     *
     *      After the timer expires once, it does not automatically
     *      become a periodic timer.
     *
     * If we want a periodic timer, we need to call mod_timer() again
     * inside the timer callback.
     */
    if (atomic_read(&timer_running)) {
        /*
         * Read the timer period.
         */
        period_ms = timer_period_ms;

        /*
         * Set the next timer expiration time.
         *
         * jiffies:
         *
         *      The current kernel tick count.
         *
         * msecs_to_jiffies(period_ms):
         *
         *      Convert milliseconds to jiffies.
         *
         * Therefore, the following code means:
         *
         *      Fire this timer again after period_ms milliseconds.
         */
        mod_timer(&simple_timer,
                  jiffies + msecs_to_jiffies(period_ms));
    }
}

/*
 * simple_timer_start()
 *
 * Start the timer.
 *
 * This function is called during module initialization.
 */
static void simple_timer_start(void)
{
    /*
     * Mark the timer as running.
     */
    atomic_set(&timer_running, 1);

    /*
     * Start the timer.
     *
     * Note:
     *
     * mod_timer() does not call the timer callback immediately.
     *
     * It only schedules the callback to run after:
     *
     *      timer_period_ms milliseconds
     */
    mod_timer(&simple_timer,
              jiffies + msecs_to_jiffies(timer_period_ms));

    /*
     * Print a log.
     */
    pr_info("simple_timer_wq: timer started, period_ms=%u\n",
            timer_period_ms);
}

/*
 * simple_timer_stop()
 *
 * Stop the timer.
 *
 * This function is called during module exit.
 */
static void simple_timer_stop(void)
{
    /*
     * Set timer_running to 0 first.
     *
     * If the timer callback is already running, it will see
     * timer_running == 0 before it exits.
     *
     * Therefore, it will not call mod_timer() again.
     */
    atomic_set(&timer_running, 0);

    /*
     * timer_delete_sync() deletes the timer safely.
     *
     * "sync" means:
     *
     *      If the timer callback is currently running on another CPU,
     *      timer_delete_sync() waits until the callback finishes.
     *
     * It is important to stop the timer safely during module exit.
     *
     * Otherwise, after the module code is unloaded, the timer callback
     * may still be called and cause a kernel crash.
     *
     * Note:
     *
     * On some older kernels, the equivalent API is timer_delete_sync().
     */
    timer_delete_sync(&simple_timer);

    /*
     * Print a log.
     */
    pr_info("simple_timer_wq: timer stopped\n");
}

/*
 * print_final_statistics()
 *
 * Print statistics when the module is removed.
 *
 * This helps you understand:
 *
 *      How many times the timer fired
 *      How many times work was queued successfully
 *      How many times the work function started
 *      How many times the work function finished
 *      How many times work was skipped
 */
static void print_final_statistics(void)
{
    pr_info("simple_timer_wq: ===== final statistics =====\n");
    pr_info("simple_timer_wq: timer_tick_count      = %lld\n",
            atomic64_read(&timer_tick_count));
    pr_info("simple_timer_wq: work_queue_count      = %lld\n",
            atomic64_read(&work_queue_count));
    pr_info("simple_timer_wq: work_start_count      = %lld\n",
            atomic64_read(&work_start_count));
    pr_info("simple_timer_wq: work_done_count       = %lld\n",
            atomic64_read(&work_done_count));
    pr_info("simple_timer_wq: work_skip_count       = %lld\n",
            atomic64_read(&work_skip_count));
    pr_info("simple_timer_wq: work_queue_fail_count = %lld\n",
            atomic64_read(&work_queue_fail_count));
}

/*
 * simple_timer_wq_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Initialization flow:
 *
 *      1. Check module parameters
 *      2. Initialize atomic counters
 *      3. Create the workqueue
 *      4. Initialize the work item
 *      5. Initialize the timer
 *      6. Start the timer
 */
static int __init simple_timer_wq_init(void)
{
    /*
     * Check timer_period_ms.
     *
     * If the timer period is too small, the timer may fire too frequently.
     *
     * That is not friendly for beginner testing.
     */
    if (timer_period_ms < 100) {
        pr_err("simple_timer_wq: invalid timer_period_ms=%u, must be >= 100\n",
               timer_period_ms);
        return -EINVAL;
    }

    /*
     * Check work_sleep_ms.
     *
     * This example does not allow a very large value.
     *
     * Otherwise, rmmod may need to wait for too long because module exit
     * must wait until the running work function finishes.
     */
    if (work_sleep_ms > 10000) {
        pr_err("simple_timer_wq: invalid work_sleep_ms=%u, must be <= 10000\n",
               work_sleep_ms);
        return -EINVAL;
    }

    /*
     * Initialize atomic flags.
     */
    atomic_set(&timer_running, 0);
    atomic_set(&simple_work_busy, 0);

    /*
     * Initialize statistics counters.
     */
    atomic64_set(&timer_tick_count, 0);
    atomic64_set(&work_queue_count, 0);
    atomic64_set(&work_start_count, 0);
    atomic64_set(&work_done_count, 0);
    atomic64_set(&work_skip_count, 0);
    atomic64_set(&work_queue_fail_count, 0);

    /*
     * Create our own workqueue.
     *
     * alloc_workqueue(name, flags, max_active)
     *
     * name:
     *      The workqueue name.
     *
     * WQ_UNBOUND:
     *      This workqueue is not bound to a specific CPU.
     *      The kernel can choose a suitable worker thread to run the work.
     *
     * max_active = 1:
     *      At most one work item can run at the same time.
     *
     *      This is easier for beginners to understand because work items
     *      will not run in parallel.
     */
    simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
    if (!simple_wq) {
        pr_err("simple_timer_wq: failed to create workqueue\n");
        return -ENOMEM;
    }

    /*
     * Initialize the work item.
     *
     * This binds simple_work to simple_work_function.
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
     * Initialize the timer.
     *
     * timer_setup(timer, callback, flags)
     *
     * timer:
     *      The timer object to initialize.
     *
     * callback:
     *      The function to execute when the timer expires.
     *
     * flags:
     *      Use 0 for this simple example.
     *
     * Note:
     *
     * timer_setup() only initializes the timer.
     * It does not start the timer.
     *
     * To start the timer, we need to call mod_timer().
     */
    timer_setup(&simple_timer, simple_timer_callback, 0);

    /*
     * Start the timer.
     */
    simple_timer_start();

    /*
     * Print module loaded information.
     */
    pr_info("simple_timer_wq: module loaded\n");
    pr_info("simple_timer_wq: timer_period_ms=%u, work_sleep_ms=%u\n",
            timer_period_ms,
            work_sleep_ms);

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_timer_wq_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Cleanup flow:
 *
 *      1. Stop the timer
 *      2. Wait until queued/running work is finished
 *      3. Destroy the workqueue
 *      4. Print final statistics
 */
static void __exit simple_timer_wq_exit(void)
{
    /*
     * Stop the timer first.
     *
     * After this, no new timer callback should queue more work.
     */
    simple_timer_stop();

    /*
     * flush_workqueue() waits until all already queued work items
     * in simple_wq are finished.
     *
     * This step is very important.
     *
     * If the module is unloaded while the work function is still running,
     * but the module code has already been removed, the worker thread may
     * continue executing invalid code and cause a kernel crash.
     */
    flush_workqueue(simple_wq);

    /*
     * Destroy the workqueue.
     *
     * After destroy_workqueue(), queue_work() must not be called
     * on this workqueue anymore.
     */
    destroy_workqueue(simple_wq);

    /*
     * Set the pointer to NULL to avoid accidental reuse.
     */
    simple_wq = NULL;

    /*
     * Print final statistics.
     */
    print_final_statistics();

    /*
     * Print module unloaded information.
     */
    pr_info("simple_timer_wq: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_timer_wq_init() when insmod is used.
 */
module_init(simple_timer_wq_init);

/*
 * Tell the kernel to execute simple_timer_wq_exit() when rmmod is used.
 */
module_exit(simple_timer_wq_exit);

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
MODULE_DESCRIPTION("Simple Linux kernel timer plus workqueue example for Raspberry Pi 5 study");
