# Simple Kernel Thread Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create and stop a Linux **kernel thread**.

After the module is loaded, it creates one kernel thread named:

```text
simple_kthread
```

This example does not create:

```text
/dev/xxx
/sys/class/xxx
debugfs
custom sysfs attributes
```

The behavior is observed through:

```bash
dmesg
ps
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- What a kernel thread is
- Why a driver may need a kernel thread
- How to create a kernel thread with `kthread_run()`
- How to write a thread loop
- How to sleep inside a kernel thread
- How to check `kthread_should_stop()`
- How to stop a kernel thread safely with `kthread_stop()`
- How to use module parameters to control thread behavior
- How to observe kernel thread activity with `dmesg`
- How to check the kernel thread with `ps`

This example is software-only. It does not control real hardware.

---

## 2. What Is a Kernel Thread?

A kernel thread is a thread created by the Linux kernel.

It runs in kernel space.

It is not a normal user-space process.

A kernel thread:

- does not run user-space application code
- does not have a normal user-space address space
- can execute kernel code directly
- can sleep because it runs in process context
- is commonly used for long-running background work

In this example, the kernel thread wakes up periodically and prints a log message.

---

## 3. Common Use Cases

Kernel threads are useful when a driver needs to:

- run long-running background work
- periodically check status
- wait for an event and handle it later
- perform work that may sleep
- avoid doing heavy work in interrupt context
- keep a persistent loop alive while the module is loaded

Examples:

```text
background status polling
device health monitoring
event processing loop
firmware loading helper
long-running driver service thread
```

---

## 4. Workqueue vs Kernel Thread

Both workqueues and kernel threads run in process context.

That means both can sleep.

However, they are used differently.

| Topic | Workqueue | Kernel Thread |
|---|---|---|
| Ownership | Shared kernel worker thread | Driver creates its own thread |
| Typical usage | Short deferred jobs | Long-running background loop |
| Lifetime | Work item runs and returns | Thread can stay alive |
| Driver control | Queue work item | Control the loop directly |
| Example | Handle one deferred job | Periodically check device state |

Simple idea:

```text
Workqueue:
    submit a job -> worker runs it -> job finishes

Kernel thread:
    create a thread -> thread loop keeps running -> stop during module unload
```

This example focuses on the second model.

---

## 5. What This Driver Does

After loading the module:

1. The module creates one kernel thread by calling `kthread_run()`.
2. The kernel thread starts running `simple_kthread_fn()`.
3. The thread wakes up every `interval_ms` milliseconds.
4. On every loop, it increments `loop_count`.
5. It prints a kernel log message.
6. If `max_loops` is not `0`, the thread exits after reaching that loop count.
7. During `rmmod`, the module calls `kthread_stop()` to stop the thread safely.
8. The module prints final statistics before unloading.

---

## 6. What This Driver Does Not Need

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

## 7. Project Files

```text
simple_kthread_driver/
├── simple_kthread_drv.c
├── Makefile
├── README.md
└── docs/
    └── kthread_flow.png
```

| File | Description |
|---|---|
| `simple_kthread_drv.c` | Linux kernel thread example |
| `Makefile` | Builds, loads, unloads, tests, and cleans the module |
| `README.md` | This document |
| `docs/kthread_flow.png` | Architecture diagram |

---

## 8. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_kthread_drv.ko
```

This `.ko` file is the loadable kernel module.

---

## 9. Module Parameters

This driver supports two module parameters:

| Parameter | Type | Default | Meaning |
|---|---:|---:|---|
| `interval_ms` | `uint` | `1000` | Kernel thread wake-up interval in milliseconds |
| `max_loops` | `uint` | `0` | Maximum loop count; `0` means unlimited |

Both parameters are read-only after module load because they use permission:

```text
0444
```

You can read them from:

```text
/sys/module/simple_kthread_drv/parameters/
```

after the module is loaded.

---

## 10. Parameter: `interval_ms`

Purpose:

```text
Control how often the kernel thread wakes up.
```

Default:

```text
1000 ms
```

Load with a custom interval:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=500
```

This makes the kernel thread wake up every 500 ms.

The driver validates this parameter.

Minimum allowed value:

```text
100 ms
```

Invalid example:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=10
```

Expected result:

```text
insmod fails with -EINVAL
```

Reason:

A very small interval would print too many kernel logs and make testing noisy.

---

## 11. Parameter: `max_loops`

Purpose:

```text
Control how many loops the kernel thread runs.
```

Default:

```text
0
```

Meaning:

```text
0 means unlimited.
```

With the default value, the thread keeps running until the module is removed.

Load with a limited loop count:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=500 max_loops=5
```

Expected behavior:

```text
The thread runs 5 loops and then exits by itself.
```

The module can still be unloaded normally after the thread exits.

---

## 12. Important Internal State

The driver uses these variables:

```c
static struct task_struct *thread_task;
static DECLARE_WAIT_QUEUE_HEAD(thread_wait_queue);

static atomic_t thread_started;
static atomic_t thread_exited;

static atomic64_t loop_count;
static atomic64_t sleep_count;
static atomic64_t wakeup_count;
```

Meaning:

| Variable | Purpose |
|---|---|
| `thread_task` | Points to the created kernel thread |
| `thread_wait_queue` | Wait queue used by the thread sleep operation |
| `thread_started` | Records whether the thread started |
| `thread_exited` | Records whether the thread exited |
| `loop_count` | Counts how many loops the thread ran |
| `sleep_count` | Counts how many times the thread entered sleep |
| `wakeup_count` | Counts how many times the thread woke up |

The counters are mainly for learning and observation.

---

## 13. Kernel Thread Creation Flow

When the module is loaded, `simple_kthread_init()` runs.

The important call is:

```c
thread_task = kthread_run(simple_kthread_fn, NULL, THREAD_NAME);
```

`kthread_run()` does two things:

```text
kthread_create()
wake_up_process()
```

Conceptually:

```text
simple_kthread_init()
    |
    |-- validate interval_ms
    |-- validate max_loops
    |-- initialize flags and counters
    |
    |-- kthread_run(simple_kthread_fn, NULL, "simple_kthread")
            |
            v
       create and start kernel thread
            |
            v
       simple_kthread_fn()
```

If `kthread_run()` succeeds, it returns:

```c
struct task_struct *
```

If it fails, it returns an error pointer.
The driver checks this with:

```c
IS_ERR(thread_task)
```

and gets the error code with:

```c
PTR_ERR(thread_task)
```

---

## 14. Kernel Thread Main Loop

The thread function is:

```c
static int simple_kthread_fn(void *data)
```

A common kernel thread structure is:

```c
while (!kthread_should_stop()) {
    do_some_work();
    sleep_or_wait();
}
```

In this driver:

```text
simple_kthread_fn()
    |
    |-- mark thread_started = 1
    |
    |-- while (!kthread_should_stop())
    |       |
    |       |-- loop_count++
    |       |-- print loop log
    |       |
    |       |-- if max_loops reached:
    |       |       break
    |       |
    |       |-- sleep_count++
    |       |
    |       |-- wait_event_interruptible_timeout()
    |       |
    |       |-- wakeup_count++
    |
    |-- mark thread_exited = 1
    |-- print thread exiting log
    '-- return 0
```

![Kernel Thread Flow](docs/kthread_flow.png)

---

## 15. Why `kthread_should_stop()` Is Important

`kthread_should_stop()` tells the thread whether someone has requested it to stop.

During module exit, the driver calls:

```c
kthread_stop(thread_task);
```

After that, inside the thread:

```c
kthread_should_stop()
```

becomes true.

Then the thread can leave its loop and return safely.

Without checking `kthread_should_stop()`, the thread might keep running even while the module is being unloaded.

That can cause a kernel crash because the module code may be removed while the thread is still executing it.

---

## 16. Why `wait_event_interruptible_timeout()` Is Used

The thread needs to sleep between loop iterations.

A simple option would be:

```c
msleep(interval_ms);
```

However, this example uses:

```c
wait_event_interruptible_timeout(
    thread_wait_queue,
    kthread_should_stop(),
    msecs_to_jiffies(interval_ms)
);
```

Reason:

```text
The thread can wake up when the timeout expires.
The thread can also wake up early when kthread_stop() asks it to stop.
```

This makes module unload more responsive.

If the thread used only `msleep(10000)`, then `rmmod` might need to wait longer for the sleeping thread to wake up.

---

## 17. Return Value of `wait_event_interruptible_timeout()`

The driver logs the return value meaning:

| Return value | Meaning |
|---|---|
| `> 0` | Condition became true before timeout expired |
| `0` | Timeout expired |
| `< 0` | Interrupted |

In this example:

```text
ret == 0
```

usually means:

```text
normal interval timeout wake-up
```

and:

```text
ret > 0
```

usually means:

```text
kthread_stop() requested the thread to stop
```

---

## 18. Kernel Thread Stop Flow

When the module is removed, `simple_kthread_exit()` runs.

The driver calls:

```c
ret = kthread_stop(thread_task);
```

`kthread_stop()` does the following:

```text
1. Ask the kernel thread to stop.
2. Make kthread_should_stop() return true.
3. Wake up the thread.
4. Wait until the thread function returns.
5. Return the thread function's return value.
```

In this example, the thread function returns `0`, so `kthread_stop()` normally returns:

```text
0
```

Important:

```text
kthread_stop() is synchronous.
```

It does not return until the thread has really exited.

---

## 19. Build Requirements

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

## 20. Build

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
simple_kthread_drv.ko
```

---

## 21. Show Module Information

Run:

```bash
make info
```

Equivalent manual command:

```bash
modinfo simple_kthread_drv.ko
```

This shows module metadata, including parameter descriptions for:

```text
interval_ms
max_loops
```

---

## 22. Load the Module

Load with default parameters:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_kthread_drv.ko
```

Default behavior:

```text
interval_ms = 1000
max_loops   = 0
```

This means:

```text
The thread wakes up every 1 second and keeps running until rmmod.
```

Check logs:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_kthread: module loaded
simple_kthread: interval_ms=1000, max_loops=0
simple_kthread: thread started, comm=simple_kthread, pid=<pid>
simple_kthread: loop=1, interval_ms=1000
```

---

## 23. Load with Faster Interval

Run:

```bash
make load-fast
```

Equivalent manual command:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=500
```

This makes the thread wake up every 500 ms.

This is useful when you want to observe loop logs more quickly.

---

## 24. Load with Limited Loops

Run:

```bash
make load-limited
```

Equivalent manual command:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=500 max_loops=5
```

Expected behavior:

```text
The thread runs 5 loops and then exits by itself.
```

Check logs:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_kthread: loop=5, interval_ms=500
simple_kthread: max_loops reached, max_loops=5
simple_kthread: thread exiting, loop_count=5
```

---

## 25. Check the Kernel Thread with `ps`

After loading the module, run:

```bash
make ps
```

Equivalent manual command:

```bash
ps -ef | grep simple_kthread | grep -v grep
```

You should see a kernel thread named:

```text
simple_kthread
```

If `max_loops` was used and the thread has already exited, `ps` may show nothing.
That is expected.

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
3. Show the kernel thread with ps.
4. Unload the module.
5. Show recent dmesg logs.
```

This demonstrates the normal case:

```text
thread runs until rmmod calls kthread_stop()
```

---

## 27. Run Limited Loop Test

Run:

```bash
make test-limited
```

The test flow is:

```text
1. Load the module with interval_ms=500 and max_loops=5.
2. Wait 4 seconds.
3. Check whether the thread is still visible with ps.
4. Unload the module.
5. Show recent dmesg logs.
```

Expected behavior:

```text
The thread exits by itself after 5 loops.
```

After that, `ps` may not show `simple_kthread`.

This is expected.

---

## 28. Watch Kernel Logs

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
simple_kthread: module loaded
simple_kthread: thread started
simple_kthread: loop=1
simple_kthread: wake up because timeout
simple_kthread: loop=2
simple_kthread: stopping kernel thread
simple_kthread: wake up because stop condition is true
simple_kthread: thread exiting
simple_kthread: kthread_stop returned 0
simple_kthread: final statistics
simple_kthread: module unloaded
```

---

## 29. Read Module Parameters from Sysfs

After loading the module, you can read:

```bash
cat /sys/module/simple_kthread_drv/parameters/interval_ms
cat /sys/module/simple_kthread_drv/parameters/max_loops
```

Because both parameters use permission:

```text
0444
```

they are read-only at runtime.

This means the following will fail:

```bash
echo 500 | sudo tee /sys/module/simple_kthread_drv/parameters/interval_ms
```

To change `interval_ms`, unload and reload the module:

```bash
make unload
sudo insmod simple_kthread_drv.ko interval_ms=500
```

---

## 30. Unload the Module

Unload the module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_kthread_drv
```

During unload:

```text
simple_kthread_exit()
    |
    |-- kthread_stop(thread_task)
    |-- print final statistics
    '-- module unloaded
```

Expected final statistics:

```text
simple_kthread: ===== final statistics =====
simple_kthread: thread_started = 1
simple_kthread: thread_exited  = 1
simple_kthread: loop_count     = ...
simple_kthread: sleep_count    = ...
simple_kthread: wakeup_count   = ...
```

---

## 31. Clean Build Output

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

## 32. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert module with default parameters |
| `make load-fast` | Insert module with `interval_ms=500` |
| `make load-limited` | Insert module with `interval_ms=500 max_loops=5` |
| `make unload` | Remove the module |
| `make info` | Show module metadata with `modinfo` |
| `make ps` | Check whether `simple_kthread` is visible |
| `make test` | Run normal load / wait / ps / unload test |
| `make test-limited` | Run limited-loop test |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 33. Important APIs

### `kthread_run()`

Creates and starts a kernel thread.

```c
thread_task = kthread_run(simple_kthread_fn, NULL, THREAD_NAME);
```

It is equivalent to:

```text
kthread_create()
wake_up_process()
```

---

### `kthread_should_stop()`

Used inside the thread loop.

```c
while (!kthread_should_stop()) {
    ...
}
```

It becomes true after `kthread_stop()` is called.

---

### `kthread_stop()`

Stops the kernel thread safely.

```c
ret = kthread_stop(thread_task);
```

It asks the thread to stop, wakes it up, and waits until the thread function returns.

---

### `wait_event_interruptible_timeout()`

Puts the thread to sleep until:

```text
the stop condition becomes true
or the timeout expires
or the wait is interrupted
```

This allows the kernel thread to wake up more quickly during module unload.

---

### `msecs_to_jiffies()`

Converts milliseconds to kernel jiffies:

```c
msecs_to_jiffies(interval_ms)
```

The wait API uses jiffies as its timeout unit.

---

### `current`

Inside the kernel thread, `current` points to the currently running task.

The driver prints:

```c
current->comm
current->pid
```

to show the thread name and PID.

---

## 34. Init and Exit Flow

### Init Flow

```text
simple_kthread_init()
    |
    |-- validate interval_ms
    |-- validate max_loops
    |-- initialize thread_started/thread_exited
    |-- initialize loop_count/sleep_count/wakeup_count
    |-- kthread_run()
    |
    '-- module loaded
```

### Thread Function Flow

```text
simple_kthread_fn()
    |
    |-- thread_started = 1
    |
    |-- while !kthread_should_stop()
    |       |
    |       |-- loop_count++
    |       |-- print loop log
    |       |-- if max_loops reached, break
    |       |-- sleep_count++
    |       |-- wait_event_interruptible_timeout()
    |       |-- wakeup_count++
    |
    |-- thread_exited = 1
    '-- return 0
```

### Exit Flow

```text
simple_kthread_exit()
    |
    |-- kthread_stop(thread_task)
    |-- print final statistics
    '-- module unloaded
```

---

## 35. Common Problems

### 35.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your running kernel.

---

### 35.2 `insmod` fails because the module is already loaded

Check:

```bash
lsmod | grep simple_kthread
```

Unload first:

```bash
make unload
```

Then load again.

---

### 35.3 `insmod` fails with invalid `interval_ms`

The driver requires:

```text
interval_ms >= 100
```

Invalid example:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=10
```

Use:

```bash
sudo insmod simple_kthread_drv.ko interval_ms=500
```

---

### 35.4 `ps` does not show `simple_kthread`

Possible reasons:

1. The module is not loaded.
2. The thread already exited because `max_loops` was reached.
3. You ran `ps` after unloading the module.

Check logs:

```bash
dmesg | tail
```

---

### 35.5 `rmmod` waits for the thread

`kthread_stop()` waits until the thread function returns.

This is normal.

This example uses `wait_event_interruptible_timeout()` with `kthread_should_stop()` so the thread can wake up early when `kthread_stop()` is called.

---

## 37. Recommended Study Flow

A recommended beginner flow:

```bash
make
make info
make load
make ps
make unload
make clean
```

Then test the limited-loop behavior:

```bash
make
make test-limited
make clean
```

To observe logs in real time:

```bash
make log
```

Run it in another terminal before loading and unloading the module.

---

## 38. Key Takeaways

- A kernel thread is a thread created by the kernel.
- It runs in process context, so it can sleep.
- `kthread_run()` creates and starts a kernel thread.
- A kernel thread usually runs a loop.
- The loop should check `kthread_should_stop()`.
- `kthread_stop()` safely asks the thread to stop and waits until it exits.
- `wait_event_interruptible_timeout()` lets the thread sleep and wake early when stop is requested.
- `interval_ms` controls the wake-up interval.
- `max_loops` can make the thread exit by itself.
- Always stop a kernel thread before unloading the module.
- This example does not create `/dev`; it is observed through `dmesg` and `ps`.
