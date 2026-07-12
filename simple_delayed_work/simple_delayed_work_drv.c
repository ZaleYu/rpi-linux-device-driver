/*
 * simple_delayed_work_drv.c
 *
 * This is a very basic Linux kernel delayed_work example.
 *
 * This example does not create:
 *
 *      /dev/xxx
 *      custom sysfs node
 *      debugfs node
 *
 * We only use dmesg to observe delayed_work behavior.
 *
 * ------------------------------------------------------------
 *
 * What is delayed_work?
 *
 * delayed_work can be understood as:
 *
 *      A workqueue job that runs after a delay.
 *
 * Normal workqueue:
 *
 *      queue_work()
 *          ↓
 *      The kernel worker thread runs the work function as soon as possible.
 *
 * delayed_work:
 *
 *      queue_delayed_work()
 *          ↓
 *      Wait until the delay time expires.
 *          ↓
 *      The kernel worker thread runs the work function.
 *
 * ------------------------------------------------------------
 *
 * Relationship between delayed_work and timer + workqueue:
 *
 * You already learned this common rule:
 *
 *      timer callback cannot sleep
 *      workqueue function can sleep
 *
 * Therefore, a common driver design is:
 *
 *      timer callback
 *          ↓
 *      queue_work()
 *          ↓
 *      workqueue function
 *
 * delayed_work packages this common pattern for us.
 *
 * In other words, struct delayed_work combines:
 *
 *      delay timing
 *          +
 *      workqueue execution context
 *
 * ------------------------------------------------------------
 *
 * Behavior of this example:
 *
 * 1. After insmod, the driver creates one workqueue.
 *
 * 2. The driver initializes one delayed_work object.
 *
 * 3. The first queue_delayed_work() is called:
 *
 *      The work function will run after delay_ms milliseconds.
 *
 * 4. When the work function runs:
 *
 *      - run_count is increased by 1.
 *      - msleep(work_sleep_ms) simulates time-consuming work.
 *      - If the work should continue, it queues the delayed_work again.
 *
 * 5. During rmmod:
 *
 *      - Stop future rescheduling.
 *      - cancel_delayed_work_sync().
 *      - destroy_workqueue().
 *
 * ------------------------------------------------------------
 *
 * Important concept:
 *
 * The delayed_work function runs in process context.
 *
 * Therefore, the work function can use APIs that may sleep, such as:
 *
 *      msleep()
 *      mutex_lock()
 *      kmalloc(..., GFP_KERNEL)
 *
 * This is different from a timer callback.
 *
 * A timer callback usually runs in softirq context and must not sleep.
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
#include <linux/workqueue.h>    /* workqueue_struct, delayed_work, INIT_DELAYED_WORK */
#include <linux/jiffies.h>      /* msecs_to_jiffies */
#include <linux/delay.h>        /* msleep */
#include <linux/atomic.h>       /* atomic_t, atomic64_t */
#include <linux/moduleparam.h>  /* module_param, MODULE_PARM_DESC */

/*
 * DEFAULT_DELAY_MS
 *
 * This is the default delay time of delayed_work.
 *
 * It means:
 *
 *      After queue_delayed_work() is called,
 *      the work function will run after about 1000 ms.
 */
#define DEFAULT_DELAY_MS 1000

/*
 * DEFAULT_WORK_SLEEP_MS
 *
 * The work function sleeps for 300 ms by default.
 *
 * This is used to simulate time-consuming work.
 */
#define DEFAULT_WORK_SLEEP_MS 300

/*
 * WORKQUEUE_NAME
 *
 * This is the name of the workqueue created by this driver.
 *
 * You may see this name in kernel debugging information.
 */
#define WORKQUEUE_NAME "simple_delayed_wq"

/*
 * delay_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure how long delayed_work waits before the work function runs.
 *
 * Default value:
 *
 *      1000 ms
 *
 * Usage:
 *
 *      sudo insmod simple_delayed_work_drv.ko delay_ms=2000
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
static unsigned int delay_ms = DEFAULT_DELAY_MS;
module_param(delay_ms, uint, 0444);
MODULE_PARM_DESC(delay_ms, "Delay before work function runs, in milliseconds");

/*
 * work_sleep_ms
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Configure how long the work function sleeps inside msleep().
 *
 * Default value:
 *
 *      300 ms
 *
 * Usage:
 *
 *      sudo insmod simple_delayed_work_drv.ko work_sleep_ms=1000
 *
 * This parameter is only used to simulate a work function that takes
 * some time to finish.
 */
static unsigned int work_sleep_ms = DEFAULT_WORK_SLEEP_MS;
module_param(work_sleep_ms, uint, 0444);
MODULE_PARM_DESC(work_sleep_ms, "Simulated work duration in milliseconds");

/*
 * max_runs
 *
 * This is a module parameter.
 *
 * Purpose:
 *
 *      Control the maximum number of times the delayed_work function runs.
 *
 * Default value:
 *
 *      0
 *
 * Meaning:
 *
 *      0 means unlimited.
 *
 *      The delayed_work keeps rescheduling itself until the module is
 *      removed by rmmod.
 *
 * Usage:
 *
 *      sudo insmod simple_delayed_work_drv.ko max_runs=5
 *
 * In this case, the work function runs 5 times and then stops
 * rescheduling itself.
 */
static unsigned int max_runs = 0;
module_param(max_runs, uint, 0444);
MODULE_PARM_DESC(max_runs, "Maximum work runs, 0 means unlimited");

/*
 * simple_wq
 *
 * This is the workqueue created by this driver.
 *
 * After the delayed_work delay expires, a worker thread from this
 * workqueue runs the work function.
 */
static struct workqueue_struct *simple_wq;

/*
 * simple_dwork
 *
 * This is the delayed_work object.
 *
 * struct delayed_work contains:
 *
 *      a work_struct
 *          +
 *      delay/timer-related data
 *
 * This allows the kernel to run a normal workqueue function after
 * a delay.
 */
static struct delayed_work simple_dwork;

/*
 * running
 *
 * This flag controls whether delayed_work should keep rescheduling itself.
 *
 * Value meaning:
 *
 *      1:
 *          The work function is allowed to queue the next delayed_work.
 *
 *      0:
 *          Stop. Do not queue the next delayed_work.
 *
 * During module exit, this flag is set to 0 first.
 *
 * This prevents the work function from calling queue_delayed_work()
 * again near the end of the work function.
 */
static atomic_t running;

/*
 * queue_count
 *
 * This records how many times queue_delayed_work() succeeds.
 */
static atomic64_t queue_count;

/*
 * run_count
 *
 * This records how many times the delayed_work function actually starts.
 */
static atomic64_t run_count;

/*
 * done_count
 *
 * This records how many times the delayed_work function completes.
 */
static atomic64_t done_count;

/*
 * queue_fail_count
 *
 * This records how many times queue_delayed_work() returns false.
 *
 * queue_delayed_work() usually returns false when:
 *
 *      The delayed_work is already pending.
 *
 * In that case, the kernel does not queue the same delayed_work again.
 *
 * In this example, this should not happen often during normal testing.
 */
static atomic64_t queue_fail_count;

/*
 * simple_queue_delayed_work()
 *
 * This is a helper function.
 *
 * Purpose:
 *
 *      Call queue_delayed_work() in one common place.
 *      Update queue_count or queue_fail_count.
 *
 * Why use a helper?
 *
 * Because both the init function and the work function need to queue
 * delayed_work.
 *
 * Using a helper avoids duplicate code and keeps the behavior consistent.
 */
static void simple_queue_delayed_work(const char *reason)
{
    /*
     * queued stores whether queue_delayed_work() succeeded.
     */
    bool queued;

    /*
     * If running is already 0, do not queue a new delayed_work.
     *
     * This is important during module exit.
     */
    if (!atomic_read(&running)) {
        pr_info("simple_delayed_work: skip queue, running=0, reason=%s\n",
                reason);
        return;
    }

    /*
     * queue_delayed_work()
     *
     * Parameter explanation:
     *
     * simple_wq:
     *      The workqueue where this delayed_work should be queued.
     *
     * &simple_dwork:
     *      The delayed_work object to queue.
     *
     * msecs_to_jiffies(delay_ms):
     *      The delay time converted from milliseconds to jiffies.
     *
     * Important:
     *
     * queue_delayed_work() does not run the work function immediately.
     *
     * It means:
     *
     *      Please run this work function after delay_ms milliseconds.
     */
    queued = queue_delayed_work(simple_wq,
                                &simple_dwork,
                                msecs_to_jiffies(delay_ms));

    /*
     * queue_delayed_work() returns true on success.
     */
    if (queued) {
        atomic64_inc(&queue_count);

        pr_info("simple_delayed_work: queued delayed_work, reason=%s, delay_ms=%u, queue_count=%lld\n",
                reason,
                delay_ms,
                atomic64_read(&queue_count));
    } else {
        /*
         * Returning false usually means this delayed_work is already pending.
         */
        atomic64_inc(&queue_fail_count);

        pr_info("simple_delayed_work: queue_delayed_work failed, already pending, reason=%s, fail_count=%lld\n",
                reason,
                atomic64_read(&queue_fail_count));
    }
}

/*
 * simple_delayed_work_function()
 *
 * This is the function executed after the delayed_work delay expires.
 *
 * The function signature is:
 *
 *      void (*work_func_t)(struct work_struct *work)
 *
 * Although we use struct delayed_work, the callback still receives:
 *
 *      struct work_struct *
 *
 * If the driver needs to recover the delayed_work pointer from work,
 * it can use:
 *
 *      struct delayed_work *dwork;
 *      dwork = container_of(work, struct delayed_work, work);
 *
 * This example does not need that conversion.
 *
 * ------------------------------------------------------------
 *
 * Important:
 *
 * This function is executed by a kernel worker thread.
 *
 * It runs in process context.
 *
 * Therefore, it can sleep.
 */
static void simple_delayed_work_function(struct work_struct *work)
{
    /*
     * current_run is the sequence number of this work execution.
     */
    s64 current_run;

    /*
     * current_done is the current completed count.
     */
    s64 current_done;

    /*
     * should_reschedule indicates whether this function should queue
     * the next delayed_work after finishing the current work.
     */
    bool should_reschedule = false;

    /*
     * This example does not use the work parameter.
     */
    (void)work;

    /*
     * Increase run_count by 1.
     *
     * atomic64_inc_return() does two things:
     *
     *      run_count++
     *      return the new run_count value
     */
    current_run = atomic64_inc_return(&run_count);

    /*
     * Print a work start log.
     */
    pr_info("simple_delayed_work: work start, run=%lld, work_sleep_ms=%u\n",
            current_run,
            work_sleep_ms);

    /*
     * Simulate time-consuming work.
     *
     * msleep() can be used inside a delayed_work function because
     * this function runs in workqueue process context.
     *
     * This is one major difference between delayed_work and timer callback.
     */
    msleep(work_sleep_ms);

    /*
     * Increase done_count by 1.
     */
    current_done = atomic64_inc_return(&done_count);

    /*
     * Print a work done log.
     */
    pr_info("simple_delayed_work: work done, run=%lld, done_count=%lld\n",
            current_run,
            current_done);

    /*
     * Decide whether to queue the next delayed_work.
     *
     * Condition 1:
     *
     *      running is still 1.
     *
     * Condition 2:
     *
     *      max_runs == 0
     *          means unlimited runs
     *
     *      or current_done < max_runs
     *          means the maximum run count has not been reached yet
     */
    if (atomic_read(&running)) {
        if (max_runs == 0 || current_done < max_runs)
            should_reschedule = true;
    }

    /*
     * If the work should continue, queue the next delayed_work.
     *
     * Important:
     *
     * The period in this example is not exactly delay_ms.
     *
     * Because this example queues the next delayed_work only after
     * the current work function has completed.
     *
     * Therefore, the interval between two work starts is approximately:
     *
     *      work_sleep_ms + delay_ms
     *
     * Example:
     *
     *      delay_ms      = 1000
     *      work_sleep_ms = 300
     *
     * Then the interval between two work starts is approximately:
     *
     *      1300 ms
     *
     * This behavior is different from a strict periodic timer.
     */
    if (should_reschedule) {
        simple_queue_delayed_work("reschedule from work function");
    } else {
        /*
         * If max_runs is reached, or running has been cleared to 0,
         * do not queue the next delayed_work.
         */
        pr_info("simple_delayed_work: stop reschedule, running=%d, max_runs=%u, done_count=%lld\n",
                atomic_read(&running),
                max_runs,
                current_done);
    }
}

/*
 * print_final_statistics()
 *
 * Print final statistics during module exit.
 *
 * This helps you observe:
 *
 *      how many times delayed_work was queued
 *      how many times the work function started
 *      how many times the work function completed
 *      how many queue attempts failed
 */
static void print_final_statistics(void)
{
    pr_info("simple_delayed_work: ===== final statistics =====\n");
    pr_info("simple_delayed_work: queue_count      = %lld\n",
            atomic64_read(&queue_count));
    pr_info("simple_delayed_work: run_count        = %lld\n",
            atomic64_read(&run_count));
    pr_info("simple_delayed_work: done_count       = %lld\n",
            atomic64_read(&done_count));
    pr_info("simple_delayed_work: queue_fail_count = %lld\n",
            atomic64_read(&queue_fail_count));
}

/*
 * simple_delayed_work_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Initialization flow:
 *
 *      1. Check module parameters.
 *      2. Initialize atomic variables.
 *      3. Create a workqueue.
 *      4. Initialize delayed_work.
 *      5. Queue delayed_work for the first time.
 */
static int __init simple_delayed_work_init(void)
{
    /*
     * Check delay_ms.
     *
     * If the delay is too small, the work function wakes up too often,
     * prints too many logs, and may increase system load.
     */
    if (delay_ms < 100) {
        pr_err("simple_delayed_work: invalid delay_ms=%u, must be >= 100\n",
               delay_ms);
        return -EINVAL;
    }

    /*
     * Check work_sleep_ms.
     *
     * This avoids waiting too long during rmmod if the work function
     * is currently sleeping.
     */
    if (work_sleep_ms > 10000) {
        pr_err("simple_delayed_work: invalid work_sleep_ms=%u, must be <= 10000\n",
               work_sleep_ms);
        return -EINVAL;
    }

    /*
     * Check max_runs.
     *
     * 0 means unlimited.
     *
     * The upper limit 1000 is only used to avoid unreasonable test values.
     */
    if (max_runs > 1000) {
        pr_err("simple_delayed_work: invalid max_runs=%u, must be <= 1000\n",
               max_runs);
        return -EINVAL;
    }

    /*
     * Initialize the running flag.
     */
    atomic_set(&running, 1);

    /*
     * Initialize statistic counters.
     */
    atomic64_set(&queue_count, 0);
    atomic64_set(&run_count, 0);
    atomic64_set(&done_count, 0);
    atomic64_set(&queue_fail_count, 0);

    /*
     * Create a private workqueue.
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
     *      The kernel can choose a suitable CPU to run the worker.
     *
     * max_active = 1:
     *      At most one work item from this workqueue runs at the same time.
     *
     * For a beginner example, max_active = 1 is easier to understand.
     */
    simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
    if (!simple_wq) {
        pr_err("simple_delayed_work: failed to create workqueue\n");
        return -ENOMEM;
    }

    /*
     * Initialize the delayed_work object.
     *
     * INIT_DELAYED_WORK()
     *
     * Parameter explanation:
     *
     * &simple_dwork:
     *      The delayed_work object to initialize.
     *
     * simple_delayed_work_function:
     *      The function to execute after the delay expires.
     *
     * Important:
     *
     * INIT_DELAYED_WORK() only initializes the delayed_work object.
     *
     * It does not start scheduling the work automatically.
     *
     * To actually schedule it, the driver must call:
     *
     *      queue_delayed_work()
     */
    INIT_DELAYED_WORK(&simple_dwork, simple_delayed_work_function);

    /*
     * Print module loaded information and parameter values.
     */
    pr_info("simple_delayed_work: module loaded\n");
    pr_info("simple_delayed_work: delay_ms=%u, work_sleep_ms=%u, max_runs=%u\n",
            delay_ms,
            work_sleep_ms,
            max_runs);

    /*
     * Queue the first delayed_work.
     *
     * The work function will run after delay_ms milliseconds.
     */
    simple_queue_delayed_work("initial queue from module init");

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_delayed_work_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * Cleanup flow:
 *
 *      1. running = 0
 *      2. cancel_delayed_work_sync()
 *      3. destroy_workqueue()
 *
 * Why do we need cancel_delayed_work_sync()?
 *
 * Before unloading the module, the driver must make sure:
 *
 *      delayed_work is not pending
 *      delayed_work function is not running
 *
 * Otherwise, after the module code is unloaded, a worker thread may still
 * jump into this module's work function.
 *
 * That can cause a kernel crash.
 */
static void __exit simple_delayed_work_exit(void)
{
    /*
     * First, prevent the work function from rescheduling itself.
     *
     * If the work function is currently running, it will see running = 0
     * near the end of the function and will not queue another delayed_work.
     */
    atomic_set(&running, 0);

    /*
     * cancel_delayed_work_sync()
     *
     * Purpose:
     *
     *      If the delayed_work is still waiting for the delay to expire,
     *      cancel it.
     *
     *      If the delayed_work function is currently running,
     *      wait until it finishes.
     *
     * This is a very important safe cleanup step during module exit.
     */
    cancel_delayed_work_sync(&simple_dwork);

    /*
     * Destroy the workqueue.
     *
     * Important:
     *
     * After destroy_workqueue(), the driver must not queue work into
     * this workqueue again.
     */
    destroy_workqueue(simple_wq);

    /*
     * Clear the pointer to avoid accidental reuse.
     */
    simple_wq = NULL;

    /*
     * Print final statistics.
     */
    print_final_statistics();

    /*
     * Print module unloaded information.
     */
    pr_info("simple_delayed_work: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_delayed_work_init()
 * when insmod is used.
 */
module_init(simple_delayed_work_init);

/*
 * Tell the kernel to execute simple_delayed_work_exit()
 * when rmmod is used.
 */
module_exit(simple_delayed_work_exit);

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
MODULE_DESCRIPTION("Simple Linux kernel delayed_work example for Raspberry Pi 5 study");
