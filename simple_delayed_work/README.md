# Simple Delayed Work Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to use Linux kernel:

```c
struct delayed_work
```

A `delayed_work` item is a workqueue job that runs **after a delay**.

This example does not create:

```text
/dev/xxx
custom sysfs node
debugfs node
```

The behavior is observed through:

```bash
dmesg
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- What `delayed_work` is
- How `delayed_work` relates to normal workqueue
- How `delayed_work` relates to timer + workqueue design
- How to create a private workqueue with `alloc_workqueue()`
- How to initialize delayed work with `INIT_DELAYED_WORK()`
- How to queue delayed work with `queue_delayed_work()`
- Why the delayed work function can sleep
- How to reschedule delayed work from inside the work function
- Why `cancel_delayed_work_sync()` is needed during module unload
- How module parameters can control delayed work timing and run count

This is a software-only driver. It does not control real hardware.

---

## 2. What Is `delayed_work`?

Normal workqueue:

```text
queue_work()
    |
    v
kernel worker thread runs the work function as soon as possible
```

Delayed workqueue:

```text
queue_delayed_work()
    |
    v
wait for delay time
    |
    v
kernel worker thread runs the work function
```

Simple idea:

```text
delayed_work = delay timing + workqueue execution context
```

This means the driver can schedule a work function to run later.

---

## 3. Relationship with Timer + Workqueue

A common Linux driver rule is:

```text
timer callback cannot sleep
workqueue function can sleep
```

So a common design is:

```text
timer callback
    |
    v
queue_work()
    |
    v
workqueue function
```

`delayed_work` packages this pattern for common use cases.

Conceptually:

```text
delayed_work
    |
    +-- delay/timer mechanism
    |
    +-- workqueue function running in process context
```

This is why a delayed work function can call APIs that may sleep, such as:

```c
msleep()
mutex_lock()
kmalloc(..., GFP_KERNEL)
```

---

## 4. What This Driver Does

After loading the module:

1. The module creates one private workqueue.
2. The module initializes one `delayed_work` object.
3. The module queues the first delayed work.
4. After `delay_ms` milliseconds, the work function runs.
5. The work function increments `run_count`.
6. The work function sleeps for `work_sleep_ms` milliseconds to simulate time-consuming work.
7. The work function increments `done_count`.
8. If `running` is still `1` and `max_runs` has not been reached, the work function queues itself again.
9. During module unload, the driver stops rescheduling and cancels any pending/running delayed work safely.

---

## 5. What This Driver Does Not Need

This is a software-only driver.

It does not need:

- Raspberry Pi GPIO
- I2C
- SPI
- interrupt
- Device Tree
- Device Tree overlay
- platform driver
- character device
- misc device
- `/dev` node
- custom sysfs node
- debugfs node

The main observation tool is:

```bash
dmesg
```

---

## 6. Project Files

```text
simple_delayed_work_driver/
├── simple_delayed_work_drv.c
├── Makefile
├── README.md
└── docs/
    └── delayed_work_flow.png
```

| File | Description |
|---|---|
| `simple_delayed_work_drv.c` | Linux delayed_work kernel module example |
| `Makefile` | Builds, loads, unloads, tests, and cleans the module |
| `README.md` | This document |
| `docs/delayed_work_flow.png` | Architecture diagram |

---

## 7. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_delayed_work_drv.ko
```

This `.ko` file is the loadable kernel module.

---

## 8. Module Parameters

This driver supports three module parameters:

| Parameter | Type | Default | Meaning |
|---|---:|---:|---|
| `delay_ms` | `uint` | `1000` | Delay before the work function runs |
| `work_sleep_ms` | `uint` | `300` | Simulated work duration inside the work function |
| `max_runs` | `uint` | `0` | Maximum work runs; `0` means unlimited |

All parameters use permission:

```text
0444
```

This means user space can read them from sysfs after the module is loaded, but cannot modify them at runtime.

Parameter path:

```text
/sys/module/simple_delayed_work_drv/parameters/
```

Example:

```bash
cat /sys/module/simple_delayed_work_drv/parameters/delay_ms
cat /sys/module/simple_delayed_work_drv/parameters/work_sleep_ms
cat /sys/module/simple_delayed_work_drv/parameters/max_runs
```

---

## 9. Parameter: `delay_ms`

Purpose:

```text
Control how long delayed_work waits before the work function runs.
```

Default:

```text
1000 ms
```

Load with custom delay:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=2000
```

The driver validates this parameter.

Minimum allowed value:

```text
100 ms
```

Invalid example:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=10
```

Expected result:

```text
insmod fails with -EINVAL
```

---

## 10. Parameter: `work_sleep_ms`

Purpose:

```text
Control how long the work function sleeps inside msleep().
```

Default:

```text
300 ms
```

Load with custom work duration:

```bash
sudo insmod simple_delayed_work_drv.ko work_sleep_ms=1000
```

This parameter is only used to simulate a time-consuming work function.

Maximum allowed value:

```text
10000 ms
```

The limit avoids waiting too long during module unload if the work function is currently sleeping.

---

## 11. Parameter: `max_runs`

Purpose:

```text
Control how many times the delayed work function runs.
```

Default:

```text
0
```

Meaning:

```text
0 means unlimited.
```

With the default value, delayed work keeps rescheduling itself until the module is removed.

Load with limited runs:

```bash
sudo insmod simple_delayed_work_drv.ko max_runs=5
```

Expected behavior:

```text
The work function runs 5 times and then stops rescheduling itself.
```

The module can still be unloaded normally after the work stops.

---

## 12. Important Internal State

The driver uses these objects and counters:

```c
static struct workqueue_struct *simple_wq;
static struct delayed_work simple_dwork;

static atomic_t running;

static atomic64_t queue_count;
static atomic64_t run_count;
static atomic64_t done_count;
static atomic64_t queue_fail_count;
```

Meaning:

| Variable | Purpose |
|---|---|
| `simple_wq` | Private workqueue created by this driver |
| `simple_dwork` | Delayed work object |
| `running` | Controls whether the work should reschedule itself |
| `queue_count` | Counts successful `queue_delayed_work()` calls |
| `run_count` | Counts how many times the work function starts |
| `done_count` | Counts how many times the work function completes |
| `queue_fail_count` | Counts failed queue attempts, usually because work is already pending |

These counters are for learning and observation.

---

## 13. Workqueue Creation Flow

During module init, the driver creates a private workqueue:

```c
simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
```

Meaning:

| Argument | Meaning |
|---|---|
| `WORKQUEUE_NAME` | Name of the workqueue |
| `WQ_UNBOUND` | Worker is not bound to a specific CPU |
| `1` | At most one work item from this workqueue runs at the same time |

For a beginner example, `max_active = 1` is easier to understand because only one work item runs at a time.

---

## 14. Delayed Work Initialization Flow

The driver initializes the delayed work object with:

```c
INIT_DELAYED_WORK(&simple_dwork, simple_delayed_work_function);
```

Important:

```text
INIT_DELAYED_WORK() only initializes the delayed_work object.
It does not queue it.
It does not run the work function.
```

To actually schedule it, the driver must call:

```c
queue_delayed_work()
```

---

## 15. Queue Flow

The first queue operation happens during module init:

```text
simple_delayed_work_init()
    |
    |-- alloc_workqueue()
    |-- INIT_DELAYED_WORK()
    |
    |-- simple_queue_delayed_work("initial queue from module init")
            |
            v
       queue_delayed_work(simple_wq, &simple_dwork, delay)
```

The helper function updates counters:

```text
queue_delayed_work() returns true
    -> queue_count++

queue_delayed_work() returns false
    -> queue_fail_count++
```

A common reason for returning false is:

```text
The same delayed_work is already pending.
```

---

## 16. Work Function Flow

After `delay_ms` expires, a kernel worker thread runs:

```c
simple_delayed_work_function()
```

Flow:

```text
simple_delayed_work_function()
    |
    |-- run_count++
    |-- print work start log
    |
    |-- msleep(work_sleep_ms)
    |
    |-- done_count++
    |-- print work done log
    |
    |-- check running
    |-- check max_runs
    |
    |-- if should continue:
    |       queue delayed_work again
    |
    '-- else:
            stop rescheduling
```

Important:

```text
The delayed_work function runs in process context.
```

Therefore, this is allowed:

```c
msleep(work_sleep_ms);
```

---

## 17. Rescheduling Behavior

This example reschedules delayed work from inside the work function.

Important timing detail:

```text
The next delayed_work is queued only after the current work function finishes.
```

Therefore, the interval between two work starts is approximately:

```text
work_sleep_ms + delay_ms
```

Example:

```text
delay_ms      = 1000
work_sleep_ms = 300
```

Then the interval between two work starts is approximately:

```text
1300 ms
```

This means this example is not a strict periodic timer.

It is better understood as:

```text
run work
finish work
wait delay
run work again
```

---

## 18. Why `running` Is Needed

The driver uses:

```c
static atomic_t running;
```

Meaning:

```text
running = 1
    Work function is allowed to queue the next delayed_work.

running = 0
    Work function must stop rescheduling.
```

During module exit, the driver first sets:

```c
atomic_set(&running, 0);
```

This prevents a race where the work function is near its end and tries to queue the next delayed work while the module is being removed.

---

## 19. Module Exit and Safe Cleanup

During module unload, the driver runs:

```text
simple_delayed_work_exit()
    |
    |-- running = 0
    |-- cancel_delayed_work_sync(&simple_dwork)
    |-- destroy_workqueue(simple_wq)
    |-- print final statistics
```

The most important API is:

```c
cancel_delayed_work_sync(&simple_dwork);
```

It handles two cases:

```text
Case 1:
    delayed_work is pending but not running yet
    -> cancel it

Case 2:
    delayed_work function is currently running
    -> wait until it finishes
```

This is critical because the module must not be unloaded while its delayed work function is still pending or running.

Otherwise, a worker thread may later jump into code that has already been unloaded, which can crash the kernel.

---

## 20. Build Requirements

You need:

- Linux kernel headers for the running kernel
- `make`
- root permission for loading and unloading kernel modules

Check whether the kernel build directory exists:

```bash
ls /lib/modules/$(uname -r)/build
```

On Raspberry Pi OS, this directory must exist to build out-of-tree kernel modules.

---

## 21. Build

Build the kernel module:

```bash
make
```

or:

```bash
make module
```

Expected output:

```text
simple_delayed_work_drv.ko
```

---

## 22. Show Module Information

Run:

```bash
make info
```

Equivalent manual command:

```bash
modinfo simple_delayed_work_drv.ko
```

This shows module metadata, including parameter descriptions for:

```text
delay_ms
work_sleep_ms
max_runs
```

---

## 23. Load the Module

Load with default parameters:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_delayed_work_drv.ko
```

Default behavior:

```text
delay_ms      = 1000
work_sleep_ms = 300
max_runs      = 0
```

This means:

```text
The first work runs after about 1000 ms.
The work function sleeps for about 300 ms.
The work keeps rescheduling until rmmod.
```

Check logs:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_delayed_work: module loaded
simple_delayed_work: delay_ms=1000, work_sleep_ms=300, max_runs=0
simple_delayed_work: queued delayed_work, reason=initial queue from module init
```

---

## 24. Load with Limited Runs

Run:

```bash
make load-limited
```

Equivalent manual command:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=300 max_runs=3
```

Expected behavior:

```text
The work function runs 3 times.
After the third run, it does not reschedule itself again.
```

Expected logs include:

```text
simple_delayed_work: work start, run=1
simple_delayed_work: work done, run=1
simple_delayed_work: work start, run=2
simple_delayed_work: work done, run=2
simple_delayed_work: work start, run=3
simple_delayed_work: work done, run=3
simple_delayed_work: stop reschedule, running=1, max_runs=3, done_count=3
```

---

## 25. Load with Slow Work

Run:

```bash
make load-slow-work
```

Equivalent manual command:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=2000
```

This demonstrates that the time between two work starts is approximately:

```text
work_sleep_ms + delay_ms
```

In this case:

```text
2000 ms + 1000 ms = about 3000 ms
```

This is useful for understanding that this delayed work loop is not a strict fixed-period timer.

---

## 26. Run Basic Test

Run:

```bash
make test
```

The test flow is:

```text
1. Load the module.
2. Wait 5 seconds.
3. Unload the module.
4. Show recent dmesg logs.
```

This demonstrates normal repeated delayed work.

---

## 27. Run Limited Test

Run:

```bash
make test-limited
```

The test flow is:

```text
1. Load module with delay_ms=1000, work_sleep_ms=300, max_runs=3.
2. Wait 6 seconds.
3. Unload the module.
4. Show recent dmesg logs.
```

This demonstrates a delayed work loop that stops by itself after a fixed number of runs.

---

## 28. Run Slow Work Test

Run:

```bash
make test-slow-work
```

The test flow is:

```text
1. Load module with delay_ms=1000, work_sleep_ms=2000.
2. Wait 7 seconds.
3. Unload the module.
4. Show recent dmesg logs.
```

This demonstrates that a long-running work function delays the next reschedule.

---

## 29. Watch Kernel Logs

Run:

```bash
make log
```

Equivalent manual command:

```bash
sudo dmesg -w
```

In another terminal, run:

```bash
make load
```

or:

```bash
make load-limited
```

Expected log messages include:

```text
simple_delayed_work: module loaded
simple_delayed_work: queued delayed_work
simple_delayed_work: work start
simple_delayed_work: work done
simple_delayed_work: queued delayed_work, reason=reschedule from work function
simple_delayed_work: stop reschedule
simple_delayed_work: final statistics
simple_delayed_work: module unloaded
```

---

## 30. Read Module Parameters from Sysfs

After loading the module, you can read:

```bash
cat /sys/module/simple_delayed_work_drv/parameters/delay_ms
cat /sys/module/simple_delayed_work_drv/parameters/work_sleep_ms
cat /sys/module/simple_delayed_work_drv/parameters/max_runs
```

Because these parameters use permission:

```text
0444
```

they are read-only at runtime.

To change them, unload and reload the module:

```bash
make unload
sudo insmod simple_delayed_work_drv.ko delay_ms=500 work_sleep_ms=300 max_runs=5
```

---

## 31. Unload the Module

Unload the module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_delayed_work_drv
```

During unload:

```text
simple_delayed_work_exit()
    |
    |-- running = 0
    |-- cancel_delayed_work_sync()
    |-- destroy_workqueue()
    |-- print final statistics
    '-- module unloaded
```

Expected final statistics:

```text
simple_delayed_work: ===== final statistics =====
simple_delayed_work: queue_count      = ...
simple_delayed_work: run_count        = ...
simple_delayed_work: done_count       = ...
simple_delayed_work: queue_fail_count = ...
```

---

## 32. Clean Build Output

Run:

```bash
make clean
```

This removes generated files such as:

```text
*.o
*.ko
*.mod
*.mod.c
Module.symvers
modules.order
```

---

## 33. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert module with default parameters |
| `make load-limited` | Insert module with `delay_ms=1000 work_sleep_ms=300 max_runs=3` |
| `make load-slow-work` | Insert module with `delay_ms=1000 work_sleep_ms=2000` |
| `make unload` | Remove the module |
| `make info` | Show module metadata with `modinfo` |
| `make test` | Run normal load / wait / unload test |
| `make test-limited` | Run limited run-count test |
| `make test-slow-work` | Run slow work-function test |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 34. Important APIs

### `alloc_workqueue()`

Creates a private workqueue:

```c
simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
```

---

### `INIT_DELAYED_WORK()`

Initializes a delayed work object:

```c
INIT_DELAYED_WORK(&simple_dwork, simple_delayed_work_function);
```

This does not queue the work.

---

### `queue_delayed_work()`

Queues delayed work to run after a delay:

```c
queue_delayed_work(simple_wq, &simple_dwork, msecs_to_jiffies(delay_ms));
```

Return value:

| Return | Meaning |
|---|---|
| `true` | Work was queued successfully |
| `false` | Work was already pending |

---

### `cancel_delayed_work_sync()`

Cancels pending delayed work and waits if the work function is running:

```c
cancel_delayed_work_sync(&simple_dwork);
```

This is required for safe module unload.

---

### `destroy_workqueue()`

Destroys the workqueue:

```c
destroy_workqueue(simple_wq);
```

After this call, the driver must not queue more work to this workqueue.

---

### `msleep()`

Sleeps inside the work function:

```c
msleep(work_sleep_ms);
```

This is allowed because delayed work runs in process context.

---

### `msecs_to_jiffies()`

Converts milliseconds to kernel jiffies:

```c
msecs_to_jiffies(delay_ms)
```

Kernel timeout APIs commonly use jiffies.

---

## 35. Init and Exit Flow

### Init Flow

```text
simple_delayed_work_init()
    |
    |-- validate delay_ms
    |-- validate work_sleep_ms
    |-- validate max_runs
    |
    |-- running = 1
    |-- initialize counters
    |
    |-- alloc_workqueue()
    |-- INIT_DELAYED_WORK()
    |-- queue_delayed_work()
    |
    '-- module loaded
```

### Work Function Flow

```text
simple_delayed_work_function()
    |
    |-- run_count++
    |-- msleep(work_sleep_ms)
    |-- done_count++
    |
    |-- if running == 1 and max_runs not reached:
    |       queue_delayed_work() again
    |
    '-- otherwise stop rescheduling
```

### Exit Flow

```text
simple_delayed_work_exit()
    |
    |-- running = 0
    |-- cancel_delayed_work_sync()
    |-- destroy_workqueue()
    |-- print final statistics
    '-- module unloaded
```

---

## 36. Common Problems

### 36.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your running kernel.

---

### 36.2 `insmod` fails because the module is already loaded

Check:

```bash
lsmod | grep simple_delayed_work
```

Unload first:

```bash
make unload
```

Then load again.

---

### 36.3 `insmod` fails with invalid `delay_ms`

The driver requires:

```text
delay_ms >= 100
```

Invalid example:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=10
```

Use:

```bash
sudo insmod simple_delayed_work_drv.ko delay_ms=500
```

---

### 36.4 `insmod` fails with invalid `work_sleep_ms`

The driver requires:

```text
work_sleep_ms <= 10000
```

Invalid example:

```bash
sudo insmod simple_delayed_work_drv.ko work_sleep_ms=20000
```

Use a smaller value:

```bash
sudo insmod simple_delayed_work_drv.ko work_sleep_ms=1000
```

---

### 36.5 `rmmod` waits for a while

This can happen if the delayed work function is currently running and sleeping inside:

```c
msleep(work_sleep_ms);
```

`cancel_delayed_work_sync()` waits until the running work function finishes.

This is expected and safe.

---

### 36.6 Work does not run immediately after `insmod`

This is expected.

The driver uses:

```c
queue_delayed_work()
```

The first work function runs only after:

```text
delay_ms
```

milliseconds.

![Delayed Work Flow](docs/delayed_work_flow.png)

---

## 38. Recommended Study Flow

A recommended beginner flow:

```bash
make
make info
make load
make unload
make clean
```

Then test limited runs:

```bash
make
make test-limited
make clean
```

Then test slow work:

```bash
make
make test-slow-work
make clean
```

To observe logs in real time:

```bash
make log
```

Run it in another terminal before loading and unloading the module.

---

## 39. Key Takeaways

- `delayed_work` is a workqueue job that runs after a delay.
- `INIT_DELAYED_WORK()` initializes the delayed work object.
- `queue_delayed_work()` schedules the work to run later.
- The delayed work function runs in process context.
- Because it runs in process context, it can sleep.
- This is different from a timer callback, which must not sleep.
- This example reschedules itself from inside the work function.
- The time between two work starts is approximately `work_sleep_ms + delay_ms`.
- `running` prevents rescheduling during module unload.
- `cancel_delayed_work_sync()` is required to safely cancel pending/running delayed work.
- `destroy_workqueue()` releases the private workqueue.
- This module does not create `/dev`; observe behavior with `dmesg`.
