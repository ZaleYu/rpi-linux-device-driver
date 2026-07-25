# Simple Linux Char Driver with Workqueue

This project is a beginner-friendly Linux kernel module example that combines:

- A character device driver
- User-space `read()` and `write()` operations
- A private kernel workqueue
- Deferred work execution

After the driver is loaded, it creates the following device node:

```bash
/dev/simple_workqueue
```

User space can submit a job by writing a message to this device. The driver's `.write()` function does not perform the time-consuming work directly. Instead, it saves the message and queues a work item. The real work is executed later by a kernel worker thread.

This driver is intended for Linux device driver learning, especially for understanding how workqueues can be used to defer work from a user-space file operation path.

---

## Driver Purpose

The purpose of this driver is to demonstrate a common Linux kernel driver design pattern:

```text
Do lightweight work immediately.
Defer time-consuming work to a workqueue.
```

In this example:

1. User space writes a message to `/dev/simple_workqueue`.
2. The driver's `.write()` callback copies the message from user space.
3. The driver stores the message in a kernel buffer.
4. The driver queues a work item into a private workqueue.
5. A kernel worker thread runs the workqueue function later.
6. User space can read the driver status from `/dev/simple_workqueue`.

This design is useful because some driver operations should not block the caller for a long time. Instead of doing everything directly in `.write()`, the driver can queue the work and return earlier.

---

## What This Driver Demonstrates

This driver demonstrates the following Linux kernel driver concepts:

- How to create a basic character device
- How to create `/dev/simple_workqueue`
- How to implement `.open()`, `.release()`, `.read()`, and `.write()`
- How to use `copy_from_user()`
- How to use `copy_to_user()`
- How to create a private workqueue with `alloc_workqueue()`
- How to initialize a work item with `INIT_WORK()`
- How to queue work with `queue_work()`
- How a workqueue function runs later in process context
- Why a workqueue function is allowed to sleep
- How to protect shared data with a mutex
- How to use atomic variables for simple driver state
- How to clean up queued work safely during module removal

---

## What This Driver Does Not Require

This is a software-only driver.

It does not require:

- GPIO
- I2C
- SPI
- IRQ
- Device Tree Source
- Device Tree overlay
- External hardware module

Although this example can be tested on Raspberry Pi, it is not Raspberry Pi specific. It should work on a normal Linux system as long as the matching kernel headers are installed.

---

## Project Files

| File | Description |
|---|---|
| `simple_workqueue_drv.c` | Main Linux kernel module source code |
| `Makefile` | Builds, loads, unloads, tests, and cleans the module |
| `README.md` | Project description and usage guide |
| `docs/workqueue_flow.png` | Architecture diagram |

---

## Driver Architecture

The high-level flow is shown below:

```text
User space
    |
    | echo "hello workqueue" > /dev/simple_workqueue
    v
+-------------------------+
| simple_wq_write()       |
|-------------------------|
| copy_from_user()        |
| trim input string       |
| save job_message        |
| queue_work()            |
+-------------------------+
    |
    | work is queued
    v
+-------------------------+
| Kernel workqueue thread |
|-------------------------|
| simple_work_function()  |
| msleep(1000)            |
| update done status      |
+-------------------------+
    |
    v
User space
    |
    | cat /dev/simple_workqueue
    v
Read current driver status
```

Important point:

```text
.write() only queues the work.
The workqueue function performs the delayed work later.
```
![Workqueue Flow](docs/workqueue_flow.png)

---

## User-Space Interface

After the module is loaded, the driver creates:

```bash
/dev/simple_workqueue
```

User space can interact with it using normal shell commands.

### Read Driver Status

```bash
cat /dev/simple_workqueue
```

Example output:

```text
simple_workqueue status
-----------------------
job_busy         : 0
job_submit_count : 1
job_done_count   : 1
current_message  : hello workqueue
last_done_message: hello workqueue
```

### Submit a Job

```bash
echo "hello workqueue" | sudo tee /dev/simple_workqueue
```

This sends a job message to the driver.

The driver will:

1. Copy the message from user space.
2. Store it in `job_message`.
3. Queue the work item.
4. Return from `.write()`.
5. Execute the real work later inside `simple_work_function()`.

---

## Driver State Explanation

The driver status contains the following fields:

| Field | Meaning |
|---|---|
| `job_busy` | `1` means one job is pending or running. `0` means no job is active. |
| `job_submit_count` | Number of jobs successfully submitted from user space. |
| `job_done_count` | Number of jobs completed by the workqueue function. |
| `current_message` | Current job message stored by the driver. |
| `last_done_message` | Most recently completed job message. |

---

## Requirements

Before building this driver, make sure your system has:

- Linux kernel headers for the currently running kernel
- `make`
- `gcc`
- Root permission for loading and unloading kernel modules

On Raspberry Pi OS, you can usually check your kernel version with:

```bash
uname -r
```

The Makefile uses this path automatically:

```bash
/lib/modules/$(uname -r)/build
```

If this directory does not exist, install the matching kernel headers first.

---

## Build the Driver

Run:

```bash
make
```

This builds the out-of-tree kernel module.

Expected output file:

```bash
simple_workqueue_drv.ko
```

You can verify it with:

```bash
ls -l simple_workqueue_drv.ko
```

---

## Load the Driver

Use the Makefile target:

```bash
make load
```

This runs:

```bash
sudo insmod simple_workqueue_drv.ko
```

After loading, check whether the device node was created:

```bash
ls -l /dev/simple_workqueue
```

You can also check the kernel log:

```bash
dmesg | tail
```

Expected log messages may include:

```text
simple_workqueue: module loaded
simple_workqueue: created /dev/simple_workqueue
simple_workqueue: major=<major> minor=0
```

---

## Basic Test

Run:

```bash
make test
```

The test flow is:

1. Read the initial driver status.
2. Submit one job.
3. Read the status immediately.
4. Wait for 2 seconds.
5. Read the status again.

Equivalent manual commands:

```bash
cat /dev/simple_workqueue

echo "hello workqueue" | sudo tee /dev/simple_workqueue

cat /dev/simple_workqueue

sleep 2

cat /dev/simple_workqueue
```

Because the workqueue function sleeps for 1 second, the immediate status may show:

```text
job_busy         : 1
```

After the work function finishes, the status should show:

```text
job_busy         : 0
job_done_count   : 1
last_done_message: hello workqueue
```

---

## Busy Test

This driver intentionally allows only one job at a time.

If a second job is submitted while the first job is still pending or running, the driver rejects the second job with `-EBUSY`.

Run:

```bash
make test-busy
```

Equivalent manual commands:

```bash
echo "job one" | sudo tee /dev/simple_workqueue

echo "job two" | sudo tee /dev/simple_workqueue

sleep 2

cat /dev/simple_workqueue
```

The second write may fail with a message similar to:

```text
tee: /dev/simple_workqueue: Device or resource busy
```

This is expected behavior.

The driver uses `job_busy` to reject new jobs while a previous job is still active.

---

## Watch Kernel Logs

To watch kernel logs in real time:

```bash
make log
```

This runs:

```bash
sudo dmesg -w
```

Useful log messages include:

```text
simple_workqueue: device opened
simple_workqueue: job queued, message="hello workqueue"
simple_workqueue: work started, message="hello workqueue"
simple_workqueue: work done, done_count=1
simple_workqueue: device closed
```

---

## Remove the Driver

Use the Makefile target:

```bash
make unload
```

This runs:

```bash
sudo rmmod simple_workqueue_drv
```

After unloading, the device node should disappear:

```bash
ls -l /dev/simple_workqueue
```

You should see that the file no longer exists.

You can also check the kernel log:

```bash
dmesg | tail
```

Expected log message:

```text
simple_workqueue: module unloaded
```

---

## Clean Build Output

Run:

```bash
make clean
```

This removes generated kernel module build files, such as:

```text
*.o
*.ko
*.mod
*.mod.c
Module.symvers
modules.order
```

---

## Full Command Flow

A typical build, load, test, and remove flow is:

```bash
make
make load
make test
make test-busy
make unload
make clean
```

For log observation, open another terminal and run:

```bash
make log
```

Then run the test commands from the first terminal.

---

## Workqueue Learning Notes

A workqueue is a deferred work mechanism in the Linux kernel.

Deferred work means:

```text
Schedule the work now.
Let a kernel worker thread execute it later.
```

A workqueue function runs in process context.

Therefore, a workqueue function is allowed to sleep. For example, it can call:

```c
msleep(1000);
mutex_lock(&lock);
kmalloc(size, GFP_KERNEL);
```

This is different from interrupt handlers and timer callbacks.

Interrupt handlers and timer callbacks should not sleep.

In this driver, the workqueue function calls:

```c
msleep(1000);
```

This is safe because `simple_work_function()` runs in workqueue context.

---

## Why `.write()` Does Not Do the Long Work Directly

The `.write()` function is called when user space writes to the device:

```bash
echo "hello workqueue" > /dev/simple_workqueue
```

In a simple driver, `.write()` could do everything directly.

However, in real drivers, the requested operation may be slow. For example:

- Waiting for hardware
- Retrying an operation
- Communicating with a device
- Performing a sequence that may sleep
- Doing work that should not block user space for too long

Therefore, this driver uses the following pattern:

```text
.write()
    -> copy user data
    -> save request
    -> queue work
    -> return

workqueue function
    -> run later
    -> perform slow work
    -> update status
```

This makes the driver structure closer to real kernel driver design.

---

## Important Cleanup Behavior

When the module is removed, the driver calls:

```c
flush_workqueue(simple_wq);
destroy_workqueue(simple_wq);
```

`flush_workqueue()` waits until already queued work items are finished.

This is important because the work function belongs to the kernel module code.

If the module were removed while the work function was still running, the kernel could crash when the worker thread continued executing code that had already been unloaded.

The cleanup order in this driver is:

1. Destroy `/dev/simple_workqueue`
2. Destroy `/sys/class/simple_workqueue_class`
3. Delete the `cdev`
4. Release the major/minor number
5. Flush the workqueue
6. Destroy the workqueue

---

## Current Design Limitation

This driver supports only one pending or running job at a time.

This is intentional for learning purposes.

The driver uses:

```c
atomic_cmpxchg(&job_busy, 0, 1)
```

This means:

```text
If job_busy is 0, change it to 1 and accept the job.
If job_busy is already 1, reject the new job with -EBUSY.
```

A more advanced version could support multiple pending jobs by using:

- A job structure
- A linked list
- A spinlock or mutex
- One work item to process the queued jobs

That would be a good next learning step after understanding this basic version.

---

## Possible Future Improvements

Possible next versions of this driver could add:

- Multiple queued jobs
- A linked-list based job queue
- `poll()` support
- Blocking `read()` support
- `wait_queue_head_t`
- Per-open private data using `file->private_data`
- A misc device version
- A platform driver version
- A debugfs interface
- A sysfs status interface


---

## License

This example kernel module declares:

```c
MODULE_LICENSE("GPL");
```

---

## Author

```text
Zale Study Example
```
