# Simple Linux Char Driver with Kernel Timer

This project is a beginner-friendly Linux kernel driver example.

It demonstrates how to combine a basic character device with a Linux kernel timer.
After the module is loaded, the driver creates a device node:

```text
/dev/simple_timer
```

The kernel timer fires once every second. Each time the timer callback runs, the driver increases an internal counter named `tick_count`.

User space can read the current timer status by using `cat`, and it can control the timer by writing simple commands to the device node.

---

## Purpose

The purpose of this driver is to help beginners understand these Linux driver concepts:

- How to create a character device
- How to create `/dev/simple_timer`
- How user space calls driver `read()` and `write()`
- How to create and start a kernel timer
- How a timer callback is used to perform periodic work
- Why a kernel timer callback must not sleep
- How to safely stop a timer before unloading a kernel module

This is a software-only driver.

It does **not** require:

- Raspberry Pi GPIO
- I2C
- SPI
- IRQ
- Device Tree Source file
- Device Tree overlay
- External hardware module

Because of this, it is a good first timer example before studying real hardware drivers.

---

## What This Driver Does

When the module is loaded:

1. The driver allocates a character device number.
2. The driver registers a `cdev` object.
3. The driver creates a device class.
4. The driver creates this device node:

   ```text
   /dev/simple_timer
   ```

5. The driver initializes a kernel timer.
6. The driver starts the timer.
7. The timer callback runs once every second.
8. Every timer callback increases `tick_count`.
9. User space can read the current status from `/dev/simple_timer`.
10. User space can send commands to reset, stop, or start the timer.

---

## Driver Flow

```text
Module loaded by insmod
        |
        v
simple_timer_init()
        |
        +--> alloc_chrdev_region()
        |
        +--> cdev_init()
        |
        +--> cdev_add()
        |
        +--> class_create()
        |
        +--> device_create()
        |        |
        |        v
        |   /dev/simple_timer
        |
        +--> timer_setup()
        |
        +--> simple_timer_start()
                 |
                 v
            mod_timer()
                 |
                 v
        Timer expires after 1 second
                 |
                 v
        simple_timer_callback()
                 |
                 +--> tick_count++
                 |
                 +--> print kernel log
                 |
                 +--> mod_timer() again
```

The timer is restarted inside the timer callback. This makes the timer behave like a periodic timer.

![Timer Flow](docs/timer_flow.png)

---

## User Space Interface

This driver provides one device node:

```text
/dev/simple_timer
```

User space can use standard shell commands to interact with it.

### Read Timer Status

```bash
cat /dev/simple_timer
```

Example output:

```text
simple_timer status
-------------------
running   : 1
period_ms : 1000
tick_count: 5
```

Field meaning:

| Field | Meaning |
|---|---|
| `running` | `1` means the timer is running. `0` means the timer is stopped. |
| `period_ms` | Timer period in milliseconds. This example uses `1000 ms`. |
| `tick_count` | Number of times the timer callback has run. |

---

## Supported Commands

The driver supports three commands through `write()`.

### Reset Counter

```bash
echo reset | sudo tee /dev/simple_timer
```

This command resets `tick_count` to `0`.

### Stop Timer

```bash
echo stop | sudo tee /dev/simple_timer
```

This command stops the kernel timer.

After this, `tick_count` should stop increasing.

### Start Timer

```bash
echo start | sudo tee /dev/simple_timer
```

This command starts the kernel timer again.

After this, `tick_count` should start increasing again.

---

## Files

| File | Description |
|---|---|
| `simple_timer_drv.c` | Linux character driver with a kernel timer |
| `Makefile` | Builds, loads, unloads, tests, logs, and cleans the module |
| `README.md` | Project documentation |
| `docs/timer_flow.png` | Architecture diagram |

---

## Requirements

You need a Linux system with kernel headers installed.

For Raspberry Pi OS, make sure the kernel headers are available:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the matching kernel headers first.

You also need:

- `make`
- `gcc`
- root permission for `insmod` and `rmmod`

---

## Build

Run:

```bash
make
```

This builds the out-of-tree kernel module.

Expected output file:

```text
simple_timer_drv.ko
```

The Makefile uses the standard external kernel module build flow:

```bash
make -C /lib/modules/$(uname -r)/build M=$(PWD) modules
```

Meaning:

| Part | Meaning |
|---|---|
| `-C /lib/modules/$(uname -r)/build` | Enter the current kernel build directory |
| `M=$(PWD)` | Tell the kernel build system where this external module source is located |
| `modules` | Build the external module only |

---

## Load the Driver

Run:

```bash
make load
```

This executes:

```bash
sudo insmod simple_timer_drv.ko
```

After loading, check whether the device node exists:

```bash
ls -l /dev/simple_timer
```

You should see something similar to:

```text
crw------- 1 root root ... /dev/simple_timer
```

You can also check the kernel log:

```bash
dmesg | tail
```

Expected log messages include:

```text
simple_timer: timer started
simple_timer: module loaded
simple_timer: created /dev/simple_timer
```

---

## Basic Test

Run:

```bash
make test
```

The test target does this:

1. Read `/dev/simple_timer`.
2. Sleep for 2 seconds.
3. Read `/dev/simple_timer` again.
4. Reset `tick_count`.
5. Read `/dev/simple_timer` again.

You should see `tick_count` increase while the timer is running.

Manual test:

```bash
cat /dev/simple_timer
sleep 2
cat /dev/simple_timer
echo reset | sudo tee /dev/simple_timer
cat /dev/simple_timer
```

---

## Test Stop Timer

Run:

```bash
make test-stop
```

This target sends the `stop` command to the driver.

Manual test:

```bash
echo stop | sudo tee /dev/simple_timer
cat /dev/simple_timer
sleep 2
cat /dev/simple_timer
```

Expected behavior:

- `running` becomes `0`
- `tick_count` should not increase after the timer is stopped

---

## Test Start Timer

Run:

```bash
make test-start
```

This target sends the `start` command to the driver.

Manual test:

```bash
echo start | sudo tee /dev/simple_timer
cat /dev/simple_timer
sleep 2
cat /dev/simple_timer
```

Expected behavior:

- `running` becomes `1`
- `tick_count` should increase again

---

## Watch Kernel Logs

Run:

```bash
make log
```

This executes:

```bash
sudo dmesg -w
```

You should see timer callback logs like:

```text
simple_timer: timer callback, tick_count=1
simple_timer: timer callback, tick_count=2
simple_timer: timer callback, tick_count=3
```

Press `Ctrl + C` to stop watching logs.

---

## Unload the Driver

Run:

```bash
make unload
```

This executes:

```bash
sudo rmmod simple_timer_drv
```

After unloading, `/dev/simple_timer` should disappear:

```bash
ls -l /dev/simple_timer
```

Expected result:

```text
ls: cannot access '/dev/simple_timer': No such file or directory
```

You can also check the kernel log:

```bash
dmesg | tail
```

Expected log message:

```text
simple_timer: module unloaded
```

---

## Clean Build Output

Run:

```bash
make clean
```

This removes generated kernel build files, such as:

```text
*.o
*.ko
*.mod
*.mod.c
Module.symvers
modules.order
```

---

## Important Kernel Timer Concept

A Linux kernel timer callback usually runs in **softirq context**.

This means the timer callback must be short and must not call functions that may sleep.

Do **not** do these operations inside a timer callback:

```c
msleep(1000);
mutex_lock(&lock);
copy_to_user(...);
blocking I/O;
```

In this example, the timer callback only does simple and safe operations:

```c
atomic64_inc_return(&tick_count);
pr_info(...);
mod_timer(...);
```

This is a good beginner rule:

```text
Timer callback = short work only
```

If the timer event needs to trigger longer work that may sleep, use a workqueue:

```text
Timer callback
    |
    v
queue_work()
    |
    v
Workqueue function
    |
    v
Do longer work that may sleep
```

---

## Why Use `mod_timer()` in the Callback?

A Linux kernel timer is one-shot by default.

This means that after the timer expires once, it does not automatically run again.

To make it periodic, the callback schedules the timer again:

```c
mod_timer(&simple_timer,
          jiffies + msecs_to_jiffies(TIMER_PERIOD_MS));
```

In this driver:

```text
TIMER_PERIOD_MS = 1000
```

So the callback runs about once every second.

---

## Why Use `timer_delete_sync()`?

When the module is removed, the driver must stop the timer safely.

This driver uses:

```c
timer_delete_sync(&simple_timer);
```

The `sync` part is important.

It means:

```text
If the timer callback is currently running on another CPU,
timer_delete_sync() waits until the callback finishes.
```

This prevents a dangerous situation:

```text
1. Module is unloaded.
2. Timer callback still runs later.
3. Callback code no longer exists in memory.
4. Kernel may crash.
```

So the correct cleanup rule is:

```text
Always stop the timer before unloading the module.
```

---

## Why Use `atomic64_t` for `tick_count`?

`tick_count` is accessed from different contexts:

| Context | Operation |
|---|---|
| Timer callback | Increases `tick_count` |
| User `read()` | Reads `tick_count` |
| User `write()` | Resets `tick_count` |

For this beginner example, `atomic64_t` provides a simple and safe counter.

The driver uses:

```c
atomic64_inc_return(&tick_count);
atomic64_read(&tick_count);
atomic64_set(&tick_count, 0);
```

---

## Why Does `read()` Handle `ppos`?

When user space runs:

```bash
cat /dev/simple_timer
```

`cat` keeps calling `read()` until the driver returns `0`.

Returning `0` means:

```text
End of file
```

If the driver does not update `*ppos`, `cat` may keep reading the same data forever.

That is why the driver does this:

```c
*ppos += bytes_to_read;
```

And when all data has already been read:

```c
if (*ppos >= len)
    return 0;
```

This is a common pattern in simple character drivers.

---

## Why Use `copy_to_user()` and `copy_from_user()`?

Kernel code must not directly access user-space buffers.

Wrong idea:

```c
memcpy(user_buffer, kernel_buffer, size);
```

Correct API for read path:

```c
copy_to_user(user_buffer, kernel_buffer, size);
```

Correct API for write path:

```c
copy_from_user(kernel_buffer, user_buffer, size);
```

In this driver:

- `read()` uses `copy_to_user()` to return timer status
- `write()` uses `copy_from_user()` to receive commands

---

## Init and Exit Flow

### Module Init Flow

```text
simple_timer_init()
    |
    +--> atomic64_set(&tick_count, 0)
    |
    +--> atomic_set(&timer_running, 0)
    |
    +--> timer_setup()
    |
    +--> alloc_chrdev_region()
    |
    +--> cdev_init()
    |
    +--> cdev_add()
    |
    +--> class_create()
    |
    +--> device_create()
    |
    +--> simple_timer_start()
```

### Module Exit Flow

```text
simple_timer_exit()
    |
    +--> simple_timer_stop()
    |       |
    |       +--> atomic_set(&timer_running, 0)
    |       |
    |       +--> timer_delete_sync()
    |
    +--> device_destroy()
    |
    +--> class_destroy()
    |
    +--> cdev_del()
    |
    +--> unregister_chrdev_region()
```

The cleanup order is mostly the reverse of the init order.

---

## Troubleshooting

### `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If the directory does not exist, install the correct kernel headers for your system.

---

### `/dev/simple_timer` does not exist after `make load`

Check kernel logs:

```bash
dmesg | tail -50
```

Possible causes:

- `insmod` failed
- `alloc_chrdev_region()` failed
- `cdev_add()` failed
- `class_create()` failed
- `device_create()` failed

---

### `cat /dev/simple_timer` shows permission denied

Try:

```bash
sudo cat /dev/simple_timer
```

Or check device permissions:

```bash
ls -l /dev/simple_timer
```

---

### `rmmod` fails because the module is busy

Check whether some process is still using the device:

```bash
sudo lsof /dev/simple_timer
```

Close the process, then unload again:

```bash
make unload
```

---

### `tick_count` does not increase

Check whether the timer is stopped:

```bash
cat /dev/simple_timer
```

If `running` is `0`, start the timer again:

```bash
echo start | sudo tee /dev/simple_timer
```

---

## Learning Summary

This driver teaches the basic pattern of a character driver with a kernel timer:

```text
User space
    |
    | cat /dev/simple_timer
    | echo reset/stop/start > /dev/simple_timer
    v
Character driver
    |
    +--> read() returns timer status
    |
    +--> write() handles simple commands
    |
    v
Kernel timer
    |
    +--> callback runs once per second
    |
    +--> tick_count increases
```

Important rules:

- A timer callback must not sleep.
- A timer callback should do short work only.
- A kernel timer is one-shot by default.
- Use `mod_timer()` again if you want periodic behavior.
- Use `timer_delete_sync()` before unloading the module.
- Use `copy_to_user()` and `copy_from_user()` for user-space buffers.
- Use `ppos` correctly so `cat` can stop reading.

---

## License

This example is released under the GPL license because Linux kernel modules normally use GPL-compatible licensing.

```text
MODULE_LICENSE("GPL");
```

---

## Author

```text
Zale Study Example
```
