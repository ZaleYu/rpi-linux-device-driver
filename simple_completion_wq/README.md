# Simple Completion + Workqueue Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to combine:

```c
struct completion
struct workqueue_struct
struct work_struct
struct miscdevice
```

The driver creates the following device node:

```text
/dev/simple_completion_wq
```

User space submits a job through `write()` and reads the result through `read()`.
If the background job is still running, `read()` sleeps until the workqueue function signals that the job has completed.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- What a Linux kernel completion is
- When a completion should be used
- How a completion differs from a mutex or semaphore
- How user-space `write()` can submit a background job
- How a private workqueue executes the job in process context
- How user-space `read()` can wait for the job to finish
- How `wait_for_completion_interruptible_timeout()` blocks a process safely
- How `complete_all()` wakes waiting processes
- Why `reinit_completion()` is required before starting another job
- How a mutex protects shared job state
- How a misc device creates a simple `/dev` interface
- Why `flush_workqueue()` is required before module unload
- How module parameters control work duration and wait timeout

This is a software-only driver. It does not control real hardware.

---

## 2. What Is a Completion?

A completion is a Linux kernel synchronization mechanism used when one execution path must wait until another execution path finishes an operation.

The basic idea is:

```text
waiting task
    |
    | wait_for_completion...()
    v
sleep until operation is complete

another execution path
    |
    | complete() or complete_all()
    v
wake the waiting task
```

In this driver:

```text
read()
    waits for the job to finish

workqueue function
    finishes the job and signals completion
```

A completion is especially useful for events such as:

- A hardware command has finished
- Firmware loading has completed
- DMA processing has completed
- A worker thread has completed a background task
- Device initialization has reached a required stage

---

## 3. Completion Is Not a Data Lock

A completion answers this question:

```text
Has the operation finished yet?
```

A mutex answers a different question:

```text
Who is allowed to access this shared data now?
```

This driver uses both mechanisms:

| Mechanism | Purpose in This Driver |
|---|---|
| `struct completion` | Lets `read()` wait until the background job finishes |
| `struct mutex` | Protects shared job state, messages, IDs, and results |

Important:

```text
completion does not protect shared data
mutex does not represent job completion
```

They solve different synchronization problems.

---

## 4. What This Driver Does

After loading the module:

1. The driver creates a private workqueue.
2. The driver initializes one work item.
3. The driver initializes one completion object.
4. The driver registers a misc device.
5. The kernel creates `/dev/simple_completion_wq`.
6. User space writes a job message to the device.
7. The driver's `write()` function checks whether another job is running.
8. `write()` saves the message and calls `reinit_completion()`.
9. `write()` queues the work item and returns immediately.
10. A kernel worker thread runs the workqueue function.
11. The workqueue function sleeps for `work_sleep_ms` to simulate background work.
12. User space calls `read()` by using `cat` or another application.
13. If the job is still running, `read()` waits for the completion event.
14. The workqueue function creates the result and calls `complete_all()`.
15. The waiting `read()` wakes up and returns the job result to user space.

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
- real hardware peripheral
- custom sysfs attribute
- debugfs entry

The driver is tested through:

```text
/dev/simple_completion_wq
```

Kernel behavior can also be observed through:

```bash
dmesg
```

---

## 6. Project Files

```text
simple_completion_workqueue_driver/
├── simple_completion_wq_drv.c
├── Makefile
├── README.md
└── docs/
    └── completion_workqueue_flow.png
```

| File | Description |
|---|---|
| `simple_completion_wq_drv.c` | Completion, workqueue, and misc-device kernel module |
| `Makefile` | Builds, loads, unloads, tests, and cleans the module |
| `README.md` | This document |
| `docs/completion_workqueue_flow.png` | Architecture and execution-flow diagram |

---

## 7. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_completion_wq_drv.ko
```

This `.ko` file is the loadable kernel module.

The kernel build system may also generate temporary files such as:

```text
simple_completion_wq_drv.o
simple_completion_wq_drv.mod
simple_completion_wq_drv.mod.c
Module.symvers
modules.order
```

---

## 8. User-Space Interface

The driver registers a misc device named:

```c
#define DEVICE_NAME "simple_completion_wq"
```

After `misc_register()` succeeds, the kernel creates:

```text
/dev/simple_completion_wq
```

The device supports:

| User Operation | Driver Callback | Purpose |
|---|---|---|
| `open()` | `simple_completion_open()` | Records that the device was opened |
| `write()` | `simple_completion_write()` | Submits a new background job |
| `read()` | `simple_completion_read()` | Waits for completion and returns status/result |
| `close()` | `simple_completion_release()` | Records that the device was closed |

Basic test:

```bash
echo "job1" > /dev/simple_completion_wq
cat /dev/simple_completion_wq
```

---

## 9. Module Parameters

This driver supports two module parameters:

| Parameter | Type | Default | Meaning |
|---|---:|---:|---|
| `work_sleep_ms` | `uint` | `2000` | Simulated work duration inside the workqueue function |
| `wait_timeout_ms` | `uint` | `5000` | Maximum time that `read()` waits for completion |

Both parameters use permission:

```text
0444
```

This means user space can read them after the module is loaded, but cannot modify them at runtime.

Parameter directory:

```text
/sys/module/simple_completion_wq_drv/parameters/
```

Read the current values:

```bash
cat /sys/module/simple_completion_wq_drv/parameters/work_sleep_ms
cat /sys/module/simple_completion_wq_drv/parameters/wait_timeout_ms
```

---

## 10. Parameter: `work_sleep_ms`

Purpose:

```text
Control how long the workqueue function sleeps while simulating a job.
```

Default:

```text
2000 ms
```

Example:

```bash
sudo insmod simple_completion_wq_drv.ko work_sleep_ms=4000
```

The driver validates this value.

Maximum allowed value:

```text
30000 ms
```

Invalid example:

```bash
sudo insmod simple_completion_wq_drv.ko work_sleep_ms=60000
```

Expected result:

```text
insmod fails with -EINVAL
```

---

## 11. Parameter: `wait_timeout_ms`

Purpose:

```text
Control how long read() waits for the completion event.
```

Default:

```text
5000 ms
```

Example:

```bash
sudo insmod simple_completion_wq_drv.ko wait_timeout_ms=10000
```

Minimum allowed value:

```text
100 ms
```

Invalid example:

```bash
sudo insmod simple_completion_wq_drv.ko wait_timeout_ms=50
```

Expected result:

```text
insmod fails with -EINVAL
```

---

## 12. Job States

The driver defines three states:

```c
enum job_state {
    JOB_IDLE = 0,
    JOB_RUNNING,
    JOB_DONE,
};
```

| State | Meaning |
|---|---|
| `JOB_IDLE` | No job has been submitted yet |
| `JOB_RUNNING` | A job is queued or currently running |
| `JOB_DONE` | The workqueue function has completed the job |

The current state is stored in:

```c
static enum job_state current_state;
```

The state is protected by:

```c
static DEFINE_MUTEX(state_lock);
```

---

## 13. Important Internal Objects

The driver uses these main kernel objects:

```c
static struct workqueue_struct *simple_wq;
static struct work_struct simple_work;
static struct completion job_completion;
static DEFINE_MUTEX(state_lock);
```

| Object | Purpose |
|---|---|
| `simple_wq` | Private workqueue created by this driver |
| `simple_work` | Work item queued when user space submits a job |
| `job_completion` | Synchronization event used by `read()` and the work function |
| `state_lock` | Protects shared job state and buffers |

The driver also stores:

```c
static u64 current_job_id;
static char job_message[JOB_MESSAGE_SIZE];
static char job_result[JOB_RESULT_SIZE];
```

---

## 14. Architecture

The driver connects four main components:

```text
User Space
    |
    | write() / read()
    v
Misc Device
    |
    +-- write callback queues work
    |
    +-- read callback waits for completion
    v
Private Workqueue
    |
    | background processing
    v
Completion Event
    |
    | complete_all()
    v
Waiting read() wakes up
```

![Completion + Workqueue Flow](docs/completion_workqueue_flow.png)

The recommended diagram should show these paths:

```text
write("job")
    -> copy_from_user()
    -> reinit_completion()
    -> queue_work()
    -> return to user space

worker thread
    -> simple_work_function()
    -> msleep(work_sleep_ms)
    -> create result
    -> current_state = JOB_DONE
    -> complete_all()

read()
    -> wait_for_completion_interruptible_timeout()
    -> wake after complete_all()
    -> copy_to_user()
    -> return result
```

---

## 15. Module Initialization Flow

The module initialization function is:

```c
simple_completion_init()
```

Flow:

```text
simple_completion_init()
    |
    |-- validate work_sleep_ms
    |-- validate wait_timeout_ms
    |
    |-- initialize job state and buffers
    |-- initialize statistics counters
    |-- init_completion()
    |
    |-- alloc_workqueue()
    |-- INIT_WORK()
    |-- misc_register()
    |
    |-- create /dev/simple_completion_wq
    '-- module loaded
```

Important APIs:

```c
init_completion(&job_completion);

simple_wq = alloc_workqueue(
    WORKQUEUE_NAME,
    WQ_UNBOUND,
    1
);

INIT_WORK(&simple_work, simple_work_function);

misc_register(&simple_completion_miscdev);
```

---

## 16. Why Use a Private Workqueue?

The driver creates a private workqueue with:

```c
simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
```

Parameter meaning:

| Argument | Meaning |
|---|---|
| `WORKQUEUE_NAME` | Name visible in kernel debugging information |
| `WQ_UNBOUND` | Work is not permanently tied to one specific CPU |
| `1` | At most one work item from this workqueue runs at a time |

For this teaching example, `max_active = 1` makes the behavior easier to understand.

The driver accepts only one job at a time, so a single active worker is sufficient.

---

## 17. Job Submission Through `write()`

A job is submitted with:

```bash
echo "job1" > /dev/simple_completion_wq
```

The kernel calls:

```c
simple_completion_write()
```

Main flow:

```text
simple_completion_write()
    |
    |-- copy_from_user()
    |-- remove newline with strim()
    |-- reject an empty message
    |
    |-- lock state_lock
    |-- check current_state
    |-- reject if JOB_RUNNING
    |
    |-- create new job ID
    |-- save job message
    |-- clear old result
    |-- set state to JOB_RUNNING
    |-- reinit_completion()
    |-- unlock state_lock
    |
    |-- queue_work()
    '-- return count immediately
```

Important:

```text
A successful write() means the job was queued.
It does not mean the job has already finished.
```

---

## 18. Why `copy_from_user()` Is Required

The `write()` callback receives a user-space pointer:

```c
const char __user *user_buffer
```

Kernel code must not directly dereference this pointer.

The correct method is:

```c
copy_from_user(kbuf, user_buffer, len)
```

Possible failure:

```text
copy_from_user() cannot access the user buffer
    -> write() returns -EFAULT
```

This is a fundamental rule for Linux device drivers.

---

## 19. Why `reinit_completion()` Is Required

The driver calls:

```c
reinit_completion(&job_completion);
```

before queueing each new job.

A completion keeps an internal completed state.

After the first job calls:

```c
complete_all(&job_completion);
```

the completion remains completed.

Without `reinit_completion()`, the next `read()` could return immediately because the completion still represents the previous job.

Correct sequence:

```text
new job starts
    |
    |-- reinit_completion()
    |-- queue_work()
    |
    v
new read() waits for this new job
```

Important rule:

```text
Do not call reinit_completion() while waiters still depend on the old completion event.
```

In this driver, the one-job-at-a-time state machine keeps the sequence simple.

---

## 20. Background Work Function

The private workqueue executes:

```c
simple_work_function()
```

Flow:

```text
simple_work_function()
    |
    |-- increment work_start_count
    |-- copy job ID and message under mutex
    |
    |-- release mutex
    |-- msleep(work_sleep_ms)
    |
    |-- lock mutex
    |-- create job result
    |-- set state to JOB_DONE
    |-- unlock mutex
    |
    |-- increment work_done_count
    |-- complete_all()
    '-- print completion log
```

The function copies the job information into local variables before sleeping.

This avoids holding the mutex during:

```c
msleep(work_sleep_ms);
```

Holding a mutex during a long sleep would unnecessarily block `read()` or `write()` from checking shared state.

---

## 21. Why the Work Function Can Sleep

A workqueue function runs in process context.

Therefore, it may call APIs that can sleep, such as:

```c
msleep()
mutex_lock()
kmalloc(..., GFP_KERNEL)
```

This is different from atomic contexts such as:

- Hard interrupt handlers
- Timer callbacks
- Some spinlock-protected regions

Those contexts must not call sleeping APIs.

In this driver:

```c
msleep(work_sleep_ms);
```

simulates a time-consuming background operation.

---

## 22. Waiting Through `read()`

Read the device with:

```bash
cat /dev/simple_completion_wq
```

The kernel calls:

```c
simple_completion_read()
```

Behavior depends on the current job state:

| State | `read()` Behavior |
|---|---|
| `JOB_IDLE` | Returns status immediately |
| `JOB_RUNNING` | Waits for completion |
| `JOB_DONE` | Returns the completed result immediately |

Main wait API:

```c
wait_for_completion_interruptible_timeout(
    &job_completion,
    msecs_to_jiffies(wait_timeout_ms)
);
```

---

## 23. Wait Return Values

`wait_for_completion_interruptible_timeout()` returns:

| Return Value | Meaning | Driver Result |
|---:|---|---|
| Greater than `0` | Completion happened before timeout | Build and return result |
| `0` | Timeout expired | Return `-ETIMEDOUT` |
| Less than `0` | Interrupted by a signal | Return the signal error |

Conceptually:

```text
read()
    |
    |-- completion received -> continue
    |-- timeout             -> -ETIMEDOUT
    '-- interrupted         -> negative signal error
```

Because the wait is interruptible, a user may interrupt the blocked command with a signal such as `Ctrl+C`.

---

## 24. Signaling Completion

After finishing the simulated job, the work function calls:

```c
complete_all(&job_completion);
```

Meaning:

```text
The operation is finished.
Wake all tasks waiting for this completion.
```

Difference:

| API | Behavior |
|---|---|
| `complete()` | Supplies one completion event and normally wakes one waiter |
| `complete_all()` | Marks the completion done and wakes all current waiters |

This example uses `complete_all()` so multiple readers waiting for the same completed job can be released.

---

## 25. Returning Data to User Space

After the wait succeeds, `read()` builds output in a kernel buffer.

It then uses:

```c
copy_to_user(user_buffer, kbuf + *ppos, bytes_to_read)
```

The kernel must not directly write through a user-space pointer.

The driver also updates:

```c
*ppos
```

This is important because tools such as `cat` repeatedly call `read()` until the driver returns:

```text
0 bytes = EOF
```

Without correct file-position handling, `cat` might print the same data forever.

---

## 26. Expected Read Output

Before submitting a job:

```bash
cat /dev/simple_completion_wq
```

Expected style of output:

```text
simple_completion_wq status
---------------------------
state          : IDLE
message        : no job submitted
submit_count   : 0
work_start     : 0
work_done      : 0
wait_count     : 0
timeout_count  : 0
busy_count     : 0
```

After a successful job:

```text
simple_completion_wq status
---------------------------
state          : DONE
job completed successfully
job_id        : 1
message       : job1
work_sleep_ms : 2000
submit_count   : 1
work_start     : 1
work_done      : 1
wait_count     : 1
timeout_count  : 0
busy_count     : 0
```

Exact counter values depend on how many times the device has been opened, read, written, and closed.

---

## 27. One-Job-at-a-Time Design

This driver accepts only one running job.

When a job is already in `JOB_RUNNING`, another `write()` returns:

```c
-EBUSY
```

Conceptually:

```text
first write()
    -> accepted
    -> state becomes JOB_RUNNING

second write() before completion
    -> rejected with -EBUSY
```

User space may display:

```text
Device or resource busy
```

This design prevents the single shared message and result buffers from being overwritten by another job.

A more advanced driver could use:

- A job queue
- One structure per request
- Multiple work items
- Per-file private data
- An ID-based result lookup mechanism

---

## 28. Statistics Counters

The driver maintains these counters:

| Counter | Meaning |
|---|---|
| `open_count` | Number of successful device opens |
| `release_count` | Number of device closes |
| `submit_count` | Number of accepted jobs |
| `work_start_count` | Number of work-function starts |
| `work_done_count` | Number of completed work functions |
| `read_count` | Number of successful data-copy read calls |
| `wait_count` | Number of reads that waited for completion |
| `timeout_count` | Number of completion wait timeouts |
| `busy_count` | Number of rejected job submissions |

These counters are not required by the completion mechanism.

They are included for learning, debugging, and observation.

---

## 29. Module Exit and Safe Cleanup

The module exit function is:

```c
simple_completion_exit()
```

Cleanup flow:

```text
simple_completion_exit()
    |
    |-- misc_deregister()
    |-- flush_workqueue()
    |-- destroy_workqueue()
    |-- clear workqueue pointer
    |-- print final statistics
    '-- module unloaded
```

The driver first removes:

```text
/dev/simple_completion_wq
```

This prevents new user-space operations from entering the driver.

It then waits for queued or running work to finish before destroying the workqueue.

---

## 30. Why `flush_workqueue()` Is Required

The driver calls:

```c
flush_workqueue(simple_wq);
```

This waits until work already queued on the private workqueue has finished.

Without this step, the following dangerous sequence could happen:

```text
work item is still queued or running
    |
module code is unloaded
    |
worker thread tries to execute unloaded code
    v
kernel crash
```

Safe sequence:

```text
stop new device operations
    |
wait for existing work
    |
destroy workqueue
    |
unload module code
```

---

## 31. Build Requirements

You need:

- Linux kernel headers for the currently running kernel
- GNU Make
- GCC and the kernel build toolchain
- Root permission to insert and remove kernel modules

Check the running kernel:

```bash
uname -r
```

Check whether the kernel build directory exists:

```bash
ls /lib/modules/$(uname -r)/build
```

On Raspberry Pi OS, this path must match the currently running kernel.

---

## 32. Build the Module

Run:

```bash
make
```

or:

```bash
make module
```

The Makefile executes the standard out-of-tree module command:

```bash
make -C /lib/modules/$(uname -r)/build M=$(pwd) modules
```

Expected output file:

```text
simple_completion_wq_drv.ko
```

---

## 33. Show Module Information

Run:

```bash
make info
```

Equivalent command:

```bash
modinfo simple_completion_wq_drv.ko
```

This displays:

- Module description
- Module author
- Module license
- Supported module parameters
- Parameter descriptions

---

## 34. Load with Default Settings

Run:

```bash
make load
```

Equivalent command:

```bash
sudo insmod simple_completion_wq_drv.ko
```

Default values:

```text
work_sleep_ms   = 2000
wait_timeout_ms = 5000
```

Check the device node:

```bash
ls -l /dev/simple_completion_wq
```

Check the module:

```bash
lsmod | grep simple_completion_wq_drv
```

Check recent logs:

```bash
dmesg | tail -n 20
```

---

## 35. Basic Completion Test

Run:

```bash
make test
```

Equivalent manual commands:

```bash
echo "job_from_make_test" > /dev/simple_completion_wq
cat /dev/simple_completion_wq
```

Expected flow:

```text
write()
    -> job queued
    -> returns immediately

cat/read()
    -> job is still running
    -> waits for completion

workqueue function
    -> finishes after about 2000 ms
    -> calls complete_all()

cat/read()
    -> wakes up
    -> prints result
```

The `cat` command may pause briefly. This is expected.

---

## 36. Slow Work Test

Load the module with slower background work:

```bash
make load-slow
```

Equivalent command:

```bash
sudo insmod simple_completion_wq_drv.ko \
    work_sleep_ms=4000 \
    wait_timeout_ms=7000
```

Then run:

```bash
make test
```

Expected behavior:

```text
read() waits for about 4 seconds
work completes before the 7-second timeout
result is returned successfully
```

---

## 37. Busy Test

Load the module normally:

```bash
make load
```

Then run:

```bash
make test-busy
```

The test submits two jobs immediately:

```text
first_job
second_job
```

Expected behavior:

```text
first job  -> accepted
second job -> rejected because the first job is still running
```

The shell may print:

```text
Device or resource busy
```

After the first job completes, the test reads and prints its result.

---

## 38. Timeout Test

Load the timeout configuration:

```bash
make load-timeout
```

Equivalent command:

```bash
sudo insmod simple_completion_wq_drv.ko \
    work_sleep_ms=5000 \
    wait_timeout_ms=1000
```

Then run:

```bash
make test-timeout
```

Expected flow:

```text
workqueue job duration = about 5000 ms
read timeout           = about 1000 ms
```

Therefore:

```text
read() times out before the job finishes
```

The driver returns:

```c
-ETIMEDOUT
```

The exact user-space error text depends on the command and C library.

Important:

```text
A read timeout does not cancel the workqueue job.
```

The worker continues running and may complete later.

After waiting several seconds, run:

```bash
cat /dev/simple_completion_wq
```

The completed result should then be available.

---

## 39. Watch Kernel Logs

Run:

```bash
make log
```

Equivalent command:

```bash
sudo dmesg -w
```

In another terminal, run:

```bash
make load
make test
make unload
```

Useful messages include:

```text
module loaded
device created
job queued
work start
read waits for completion
work done
completion received
device closed
final statistics
module unloaded
```

---

## 40. Read Module Parameters from Sysfs

After loading the module:

```bash
cat /sys/module/simple_completion_wq_drv/parameters/work_sleep_ms
cat /sys/module/simple_completion_wq_drv/parameters/wait_timeout_ms
```

Because the permissions are `0444`, these files are read-only.

To change a value:

```bash
make unload
sudo insmod simple_completion_wq_drv.ko \
    work_sleep_ms=3000 \
    wait_timeout_ms=6000
```

---

## 41. Unload the Module

Run:

```bash
make unload
```

Equivalent command:

```bash
sudo rmmod simple_completion_wq_drv
```

Expected cleanup:

```text
/dev/simple_completion_wq is removed
running work is allowed to finish
private workqueue is destroyed
final statistics are printed
module is unloaded
```

If a long job is currently running, `rmmod` may wait until the work function finishes.

This is expected because the driver calls:

```c
flush_workqueue(simple_wq);
```

---

## 42. Clean Build Output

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

## 43. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Load with default parameters |
| `make load-slow` | Load with 4-second work and 7-second wait timeout |
| `make load-timeout` | Load with 5-second work and 1-second wait timeout |
| `make unload` | Remove the kernel module |
| `make info` | Show module metadata with `modinfo` |
| `make test` | Submit one job and read its result |
| `make test-busy` | Submit two jobs quickly to test `-EBUSY` |
| `make test-timeout` | Test the completion timeout path |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 44. Important APIs

### `init_completion()`

Initializes a completion object:

```c
init_completion(&job_completion);
```

It prepares the object for completion wait and signal operations.

---

### `reinit_completion()`

Resets an existing completion before a new operation:

```c
reinit_completion(&job_completion);
```

This driver calls it before queueing each new job.

---

### `wait_for_completion_interruptible_timeout()`

Waits until completion, timeout, or signal interruption:

```c
wait_for_completion_interruptible_timeout(
    &job_completion,
    msecs_to_jiffies(wait_timeout_ms)
);
```

This API may sleep and must be called from a sleepable context.

---

### `complete_all()`

Signals that the operation is complete and wakes all waiters:

```c
complete_all(&job_completion);
```

---

### `alloc_workqueue()`

Creates a private workqueue:

```c
simple_wq = alloc_workqueue(WORKQUEUE_NAME, WQ_UNBOUND, 1);
```

---

### `INIT_WORK()`

Initializes a work item and assigns its function:

```c
INIT_WORK(&simple_work, simple_work_function);
```

This does not queue the work.

---

### `queue_work()`

Queues the work item:

```c
queue_work(simple_wq, &simple_work);
```

Return value:

| Return | Meaning |
|---|---|
| `true` | The work item was queued |
| `false` | The work item was already pending |

---

### `flush_workqueue()`

Waits for work already queued on the workqueue to finish:

```c
flush_workqueue(simple_wq);
```

---

### `destroy_workqueue()`

Destroys the private workqueue:

```c
destroy_workqueue(simple_wq);
```

No new work may be queued after this call.

---

### `misc_register()`

Registers the misc device:

```c
misc_register(&simple_completion_miscdev);
```

After success, the kernel creates:

```text
/dev/simple_completion_wq
```

---

### `misc_deregister()`

Removes the misc device:

```c
misc_deregister(&simple_completion_miscdev);
```

---

### `copy_from_user()` and `copy_to_user()`

Copy data safely across the user/kernel boundary:

```c
copy_from_user(...)
copy_to_user(...)
```

Kernel code must not directly access user-space pointers.

---

### `msecs_to_jiffies()`

Converts milliseconds into kernel jiffies:

```c
msecs_to_jiffies(wait_timeout_ms)
```

Kernel timeout APIs commonly use jiffies rather than milliseconds.

---

## 45. Complete Execution Flow

### Job Submission Flow

```text
User: echo "job1" > /dev/simple_completion_wq
    |
    v
simple_completion_write()
    |
    |-- copy message from user space
    |-- check JOB_RUNNING
    |-- assign job ID
    |-- store message
    |-- current_state = JOB_RUNNING
    |-- reinit_completion()
    |-- queue_work()
    '-- return to user space
```

### Background Work Flow

```text
Kernel worker thread
    |
    v
simple_work_function()
    |
    |-- copy job information
    |-- msleep(work_sleep_ms)
    |-- build result
    |-- current_state = JOB_DONE
    '-- complete_all()
```

### Read Flow

```text
User: cat /dev/simple_completion_wq
    |
    v
simple_completion_read()
    |
    |-- check current state
    |
    |-- JOB_IDLE
    |      -> return status immediately
    |
    |-- JOB_RUNNING
    |      -> wait_for_completion_interruptible_timeout()
    |      -> wake, timeout, or signal
    |
    '-- JOB_DONE
           -> build output
           -> copy_to_user()
           -> return data
```

### Module Exit Flow

```text
simple_completion_exit()
    |
    |-- misc_deregister()
    |-- flush_workqueue()
    |-- destroy_workqueue()
    |-- print counters
    '-- module unloaded
```

---

## 46. Common Problems

### 46.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If the directory does not exist, install the kernel headers matching the running kernel.

---

### 46.2 `insmod` says the module is already loaded

Check:

```bash
lsmod | grep simple_completion_wq_drv
```

Unload it first:

```bash
make unload
```

---

### 46.3 `/dev/simple_completion_wq` does not exist

Check kernel logs:

```bash
dmesg | tail -n 30
```

Check whether the module loaded:

```bash
lsmod | grep simple_completion_wq_drv
```

The device is created only after `misc_register()` succeeds.

---

### 46.4 A second `echo` fails with `Device or resource busy`

This is expected when a previous job is still running.

Wait until it completes:

```bash
cat /dev/simple_completion_wq
```

Then submit another job.

---

### 46.5 `cat` pauses before printing

This is expected when the job is in `JOB_RUNNING`.

`read()` is sleeping inside:

```c
wait_for_completion_interruptible_timeout()
```

It wakes when the workqueue function calls:

```c
complete_all()
```

---

### 46.6 `cat` reports a timeout

Compare:

```text
work_sleep_ms
wait_timeout_ms
```

If:

```text
work_sleep_ms > wait_timeout_ms
```

then `read()` may time out before the work completes.

Use a larger wait timeout or shorter work duration.

---

### 46.7 `rmmod` waits for several seconds

A work item may still be running inside:

```c
msleep(work_sleep_ms);
```

The exit function calls:

```c
flush_workqueue(simple_wq);
```

Therefore, unload waits for that work to finish. This is safe and expected.

---

### 46.8 The timeout test finishes later even though `cat` failed

A timeout only stops the waiting `read()` call.

It does not cancel the queued work item.

The work function continues and eventually changes the state to `JOB_DONE`.

---

## 47. Recommended Study Flow

Start with the normal case:

```bash
make
make info
make load
make test
make unload
make clean
```

Then study the busy path:

```bash
make
make load
make test-busy
make unload
make clean
```

Then study the timeout path:

```bash
make
make load-timeout
make test-timeout
sleep 6
cat /dev/simple_completion_wq
make unload
make clean
```

For real-time observation, run this in another terminal:

```bash
make log
```

---

## 48. Possible Extensions

After understanding this example, useful next steps include:

- Add `poll()` support so user space can wait with `select()`, `poll()`, or `epoll()`
- Add non-blocking read behavior with `O_NONBLOCK`
- Replace the single job with a linked-list job queue
- Store per-open state in `file->private_data`
- Add an `ioctl()` command for job submission or status queries
- Add cancellation support
- Use one completion per request
- Connect the workqueue job to a real hardware operation
- Replace the simulated `msleep()` with interrupt-driven hardware completion

A real hardware design might look like:

```text
write() submits hardware command
    |
read() waits for completion
    |
interrupt handler detects hardware done
    |
complete() wakes read()
```

---

## 49. Key Takeaways

- A completion represents an operation-finished event.
- A completion is not a replacement for a mutex.
- `write()` submits the job and returns before the job finishes.
- `queue_work()` moves time-consuming processing into a worker thread.
- Workqueue functions run in process context and may sleep.
- `read()` waits with `wait_for_completion_interruptible_timeout()`.
- `complete_all()` wakes tasks waiting for the job result.
- `reinit_completion()` prepares the completion for the next job.
- The mutex protects shared state, message, ID, and result buffers.
- The driver accepts only one running job and returns `-EBUSY` for another submission.
- A read timeout does not cancel the background work.
- `copy_from_user()` and `copy_to_user()` are required for user/kernel data transfer.
- Correct `*ppos` handling lets `cat` reach EOF normally.
- `misc_register()` creates `/dev/simple_completion_wq`.
- `flush_workqueue()` prevents module code from being unloaded while work is still active.
- This example demonstrates a common driver pattern: submit, process asynchronously, wait, signal, and return a result.
