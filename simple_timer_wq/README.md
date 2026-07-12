# Simple Linux Timer + Workqueue Driver

This project is a beginner-friendly Linux kernel module example that demonstrates how to combine a **kernel timer** with a **workqueue**.

The main learning goal is:

> A timer callback must not sleep, so it should only do short and safe work.
> If the timer needs to trigger longer work, the timer callback can queue a work item, and the workqueue function can do the real work later.

This driver is useful for learning an important Linux driver design pattern:

```text
kernel timer callback
    ↓
queue_work()
    ↓
workqueue function
    ↓
do work that may sleep or take more time
```

---

## 1. What This Driver Does

After the module is loaded:

1. The driver creates a Linux kernel timer.
2. The timer fires periodically.
3. Each timer callback tries to queue a work item.
4. The work item runs in a kernel worker thread.
5. The workqueue function simulates long-running work by calling `msleep()`.
6. When the module is removed, the driver safely stops the timer and waits for queued work to finish.

This example does **not** create a `/dev` node, sysfs node, or debugfs node.

All behavior is observed through kernel logs:

```bash
sudo dmesg -w
```

---

## 2. What You Can Learn

This driver is designed for Linux driver beginners.

You can learn:

- How to create and start a Linux kernel timer
- How to restart a timer periodically with `mod_timer()`
- Why a timer callback must not sleep
- How to create a private workqueue with `alloc_workqueue()`
- How to initialize a work item with `INIT_WORK()`
- How to queue deferred work with `queue_work()`
- Why a workqueue function can call sleepable APIs such as `msleep()`
- How to safely stop a timer during module removal
- How to wait for pending work before unloading a module
- How to use module parameters to change driver behavior
- How to use counters to observe timer and workqueue behavior

---

## 3. Driver Architecture

The driver uses two kernel mechanisms:

| Kernel Mechanism | Purpose |
|---|---|
| Kernel timer | Periodically triggers an event |
| Workqueue | Runs deferred work in process context |

The flow is:

```text
Module loaded by insmod
    ↓
simple_timer_wq_init()
    ↓
Create workqueue
    ↓
Initialize work item
    ↓
Initialize timer
    ↓
Start timer
    ↓
Timer expires
    ↓
simple_timer_callback()
    ↓
queue_work()
    ↓
simple_work_function()
    ↓
msleep(work_sleep_ms)
    ↓
Work done
```

![Timer Workqueue Flow](docs/timer_workqueue_flow.png)

---

## 4. Why Timer + Workqueue?

A Linux kernel timer callback usually runs in **softirq context**.

Code running in softirq context must not sleep.

Therefore, a timer callback should not call APIs such as:

```c
msleep();
mutex_lock();
copy_to_user();
blocking I/O functions;
```

In this driver, the timer callback does only short operations:

```text
1. Increase the timer tick counter
2. Check whether previous work is still busy
3. Queue a work item if possible
4. Restart the timer for the next period
```

The real work is done inside the workqueue function:

```text
simple_work_function()
```

A workqueue function runs in **process context**, so it can sleep.

That is why this driver can safely call:

```c
msleep(work_sleep_ms);
```

inside the workqueue function.

---

## 5. Source Files

| File | Description |
|---|---|
| `simple_timer_wq_drv.c` | Linux kernel module using timer + workqueue |
| `Makefile` | Build, load, unload, test, log, and clean commands |
| `README.md` | Project documentation |

Optional future file:

| File | Description |
|---|---|
| `docs/timer_workqueue_flow.png` | Flow diagram for GitHub documentation |

---

## 6. Requirements

You need a Linux system that can build out-of-tree kernel modules.

For Raspberry Pi OS, make sure kernel headers are installed.

Typical requirements:

```text
Linux kernel headers
make
GCC
sudo permission
```

Check whether the kernel build directory exists:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your system first.

---

## 7. Build the Driver

Run:

```bash
make
```

This builds the out-of-tree kernel module.

Expected output file:

```text
simple_timer_wq_drv.ko
```

The Makefile uses the standard external kernel module build pattern:

```bash
make -C /lib/modules/$(uname -r)/build M=$(pwd) modules
```

Meaning:

| Part | Meaning |
|---|---|
| `-C /lib/modules/$(uname -r)/build` | Enter the current kernel build directory |
| `M=$(pwd)` | Build the module source in the current directory |
| `modules` | Build only the external module |

---

## 8. Show Module Information

After building, you can inspect the module information:

```bash
make info
```

Or manually:

```bash
modinfo simple_timer_wq_drv.ko
```

This shows information such as:

```text
module description
module author
module license
supported module parameters
```

The driver supports these parameters:

| Parameter | Default | Meaning |
|---|---:|---|
| `timer_period_ms` | `1000` | Timer period in milliseconds |
| `work_sleep_ms` | `500` | Simulated work duration in milliseconds |

---

## 9. Load the Driver

To load the module with default parameters:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_timer_wq_drv.ko
```

Default behavior:

```text
timer_period_ms = 1000
work_sleep_ms   = 500
```

This means:

```text
The timer fires every 1 second.
Each workqueue job sleeps for 0.5 seconds.
```

Watch the kernel log:

```bash
make log
```

Or:

```bash
sudo dmesg -w
```

Expected log pattern:

```text
simple_timer_wq: module loaded
simple_timer_wq: timer started, period_ms=1000
simple_timer_wq: timer tick, tick_id=1
simple_timer_wq: queue_work success, queue_count=1
simple_timer_wq: work start, work_id=1, sleep_ms=500
simple_timer_wq: work done, work_id=1, done_count=1
```

---

## 10. Load with Custom Parameters

You can change the timer period and work duration when loading the module.

Example:

```bash
sudo insmod simple_timer_wq_drv.ko timer_period_ms=2000 work_sleep_ms=1000
```

This means:

```text
The timer fires every 2 seconds.
Each workqueue job sleeps for 1 second.
```

The parameters are read-only after the module is loaded.

You can read them from sysfs:

```bash
cat /sys/module/simple_timer_wq_drv/parameters/timer_period_ms
cat /sys/module/simple_timer_wq_drv/parameters/work_sleep_ms
```

---

## 11. Test the Normal Case

Run:

```bash
make test
```

The test flow is:

```text
1. Load the module
2. Wait 5 seconds
3. Remove the module
4. Print recent kernel logs
```

Expected behavior:

```text
The timer fires periodically.
Each timer tick queues one work item.
The workqueue function starts and finishes normally.
The final statistics are printed when the module is removed.
```

Example final statistics:

```text
simple_timer_wq: ===== final statistics =====
simple_timer_wq: timer_tick_count      = 5
simple_timer_wq: work_queue_count      = 5
simple_timer_wq: work_start_count      = 5
simple_timer_wq: work_done_count       = 5
simple_timer_wq: work_skip_count       = 0
simple_timer_wq: work_queue_fail_count = 0
```

The exact numbers may be different depending on system timing.

---

## 12. Test the Slow Work Case

This driver also provides a test case where the workqueue function takes longer than the timer period.

Run:

```bash
make test-slow-work
```

This loads the module with:

```text
timer_period_ms = 500
work_sleep_ms   = 2000
```

Meaning:

```text
The timer fires every 0.5 seconds.
Each workqueue job takes 2 seconds.
```

In this situation, the next timer tick may happen before the previous work has finished.

The driver uses `simple_work_busy` to avoid queuing the same work item repeatedly.

Expected log pattern:

```text
simple_timer_wq: timer tick, tick_id=1
simple_timer_wq: queue_work success, queue_count=1
simple_timer_wq: work start, work_id=1, sleep_ms=2000
simple_timer_wq: timer tick, tick_id=2
simple_timer_wq: work busy, skip queue_work, skip_count=1
simple_timer_wq: timer tick, tick_id=3
simple_timer_wq: work busy, skip queue_work, skip_count=2
simple_timer_wq: work done, work_id=1, done_count=1
```

This test helps you understand why a driver sometimes needs a busy flag or state machine.

---

## 13. Manually Test the Slow Work Case

You can also run the slow-work test manually.

Terminal 1:

```bash
make log
```

Terminal 2:

```bash
make load-slow-work
```

Wait a few seconds, then remove the module:

```bash
make unload
```

You should see `skip_count` increase in the kernel log.

---

## 14. Remove the Driver

To remove the module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_timer_wq_drv
```

During module removal, the driver performs the cleanup flow:

```text
1. Stop the timer
2. Wait until any running timer callback is finished
3. Wait until queued or running work is finished
4. Destroy the workqueue
5. Print final statistics
```

This cleanup order is important.

If the module is unloaded while a timer callback or workqueue function is still using module code, the kernel may crash.

---

## 15. Clean Build Output

Run:

```bash
make clean
```

This removes generated build files such as:

```text
*.o
*.ko
*.mod
*.mod.c
Module.symvers
modules.order
```

---

## 16. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert the module with default parameters |
| `make load-slow-work` | Insert the module with slow work settings |
| `make unload` | Remove the module |
| `make info` | Show module information with `modinfo` |
| `make test` | Run a basic load/wait/unload/log test |
| `make test-slow-work` | Run a slow-work test to observe skipped work |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove build output files |

---

## 17. Important Code Concepts

### 17.1 `timer_setup()`

`timer_setup()` initializes a kernel timer.

```c
timer_setup(&simple_timer, simple_timer_callback, 0);
```

This only initializes the timer.
It does not start the timer.

---

### 17.2 `mod_timer()`

`mod_timer()` starts a timer or changes its expiration time.

```c
mod_timer(&simple_timer,
          jiffies + msecs_to_jiffies(timer_period_ms));
```

This means:

```text
Run the timer callback after timer_period_ms milliseconds.
```

A kernel timer is one-shot by default.

If you want a periodic timer, you need to call `mod_timer()` again inside the timer callback.

---

### 17.3 `queue_work()`

`queue_work()` puts a work item into a workqueue.

```c
queue_work(simple_wq, &simple_work);
```

Important:

```text
queue_work() does not mean the work function runs immediately.
```

It only queues the work.

Later, a kernel worker thread executes the work function.

---

### 17.4 `msleep()`

`msleep()` makes the current context sleep for some milliseconds.

In this example, `msleep()` is used inside the workqueue function:

```c
msleep(work_sleep_ms);
```

This is allowed because the workqueue function runs in process context.

Do not call `msleep()` inside the timer callback.

---

### 17.5 `timer_delete_sync()`

`timer_delete_sync()` safely stops the timer.

It also waits if the timer callback is currently running on another CPU.

```c
timer_delete_sync(&simple_timer);
```

This is important during module removal.

Without this, the module could be unloaded while the timer callback is still running.

---

### 17.6 `flush_workqueue()`

`flush_workqueue()` waits until all already queued work items are finished.

```c
flush_workqueue(simple_wq);
```

This is also important during module removal.

Without this, the module could be unloaded while the workqueue function is still executing module code.

---

## 18. Why `simple_work_busy` Is Needed

This driver has only one global work item:

```c
static struct work_struct simple_work;
```

If the timer fires again while the previous work is still pending or running, the driver should not keep queuing the same work item repeatedly.

The driver uses this atomic flag:

```c
static atomic_t simple_work_busy;
```

Meaning:

| Value | Meaning |
|---:|---|
| `0` | No work is pending or running |
| `1` | Work is already queued or running |

The timer callback uses `atomic_cmpxchg()` to change the flag from `0` to `1` before calling `queue_work()`.

If the flag is already `1`, this timer tick skips queuing work.

That is why the slow-work test can show messages like:

```text
work busy, skip queue_work
```

---

## 19. Important Runtime Counters

The driver records several counters.

| Counter | Meaning |
|---|---|
| `timer_tick_count` | How many times the timer callback ran |
| `work_queue_count` | How many times `queue_work()` succeeded |
| `work_start_count` | How many times the work function started |
| `work_done_count` | How many times the work function finished |
| `work_skip_count` | How many times work was skipped because previous work was busy |
| `work_queue_fail_count` | How many times `queue_work()` returned false |

These counters are printed when the module is removed.

They help you understand the relationship between timer events and workqueue execution.

---

## 20. This Driver Does Not Use Hardware

This is a software-only kernel module.

It does not require:

```text
GPIO
I2C
SPI
IRQ
Device Tree
Device Tree overlay
platform driver
char device
misc device
/dev node
custom sysfs node
debugfs node
```

Because of that, this example is a good step before studying real hardware drivers.

---

## 21. Suggested Learning Flow

For beginners, a good learning order is:

```text
1. Build the module
2. Load it with default parameters
3. Watch dmesg output
4. Run make test
5. Run make test-slow-work
6. Compare normal logs and slow-work logs
7. Read simple_timer_callback()
8. Read simple_work_function()
9. Read module exit cleanup flow
```

Focus on this question:

```text
Why does the timer callback only queue work instead of doing the work directly?
```

The answer is the key concept of this example.

---

## 23. Common Problems

### Problem 1: `make` cannot find kernel headers

Error example:

```text
/lib/modules/xxx/build: No such file or directory
```

Possible cause:

```text
Kernel headers are not installed.
```

Check:

```bash
uname -r
ls /lib/modules/$(uname -r)/build
```

Install the matching kernel headers for your Linux distribution.

---

### Problem 2: `insmod` fails with permission denied

Use `sudo`:

```bash
sudo insmod simple_timer_wq_drv.ko
```

Or use:

```bash
make load
```

---

### Problem 3: `rmmod` takes time

If `work_sleep_ms` is large, `rmmod` may wait until the running workqueue function finishes.

This is expected because the driver calls:

```c
flush_workqueue(simple_wq);
```

The module should not be removed while its work function is still running.

---

### Problem 4: Many log messages appear

This driver prints logs for learning.

If `timer_period_ms` is small, many logs will be printed.

For beginner testing, keep the timer period reasonable, for example:

```bash
sudo insmod simple_timer_wq_drv.ko timer_period_ms=1000 work_sleep_ms=500
```

---

## 24. Summary

This driver demonstrates a common Linux kernel design pattern:

```text
Use a timer to trigger periodic events.
Use a workqueue to handle work that may sleep or take longer time.
```

The most important lesson is:

```text
Timer callback: must be short, must not sleep.
Workqueue function: runs in process context, can sleep.
```

This pattern is widely used in real Linux drivers when interrupt, timer, or other atomic-context code needs to defer heavier work to a safer context.
