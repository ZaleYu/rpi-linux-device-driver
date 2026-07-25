# Simple Misc Device Read/Write Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create a simple Linux **misc device** that supports basic:

```text
open()
read()
write()
release()
```

After the module is loaded, it creates this device node:

```text
/dev/simple_misc_rw
```

User space can write data to the driver and read the data back.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand the Linux **misc device** framework.

A misc device is still a kind of character device.

The important difference is that the misc framework simplifies the device registration flow.

A normal character driver often needs these steps:

```text
alloc_chrdev_region()
cdev_init()
cdev_add()
class_create()
device_create()
```

A misc device can create a simple `/dev` node with:

```text
misc_register()
```

Therefore, if you only need a simple character device node such as:

```text
/dev/simple_misc_rw
```

a misc device is easier to write and easier to understand.

---

## 2. What This Driver Demonstrates

This driver demonstrates:

- How to create a misc device
- How to create `/dev/simple_misc_rw`
- How a misc device still uses `struct file_operations`
- How user space calls the driver's `.open()`
- How user space calls the driver's `.write()`
- How user space calls the driver's `.read()`
- How user space calls the driver's `.release()`
- How to copy data from user space with `copy_from_user()`
- How to copy data to user space with `copy_to_user()`
- How to protect shared driver data with a `mutex`
- How to handle the file position `ppos` in `.read()`
- How `misc_register()` replaces several normal char driver registration steps
- How `misc_deregister()` removes the misc device

---

## 3. What This Driver Does Not Need

This is a software-only driver.

It does not need:

- Raspberry Pi GPIO
- I2C
- SPI
- interrupt
- Device Tree
- Device Tree overlay
- platform driver
- real hardware

This makes it a good learning step after a basic character driver and before more complex Linux drivers.

---

## 4. Project Files

```text
simple_misc_rw_driver/
├── simple_misc_rw_drv.c
├── Makefile
├── README.md
└── docs/
    └── misc_rw_flow.png
```

| File | Description |
|---|---|
| `simple_misc_rw_drv.c` | Linux misc device driver with read/write support |
| `Makefile` | Builds, loads, unloads, tests, and cleans the kernel module |
| `README.md` | This document |
| `docs/misc_rw_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_misc_rw_drv.ko
```

This `.ko` file is the loadable kernel module.

---

## 6. High-Level Architecture

This driver keeps one internal kernel buffer:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
```

The buffer size is:

```c
#define DRIVER_BUFFER_SIZE 256
```

The driver also stores how many valid bytes are currently in the buffer:

```c
static size_t data_len;
```

Basic flow:

```text
User Space
    |
    | echo "hello misc" > /dev/simple_misc_rw
    v
Driver .write()
    |
    | copy_from_user()
    v
kernel_buffer
    |
    | cat /dev/simple_misc_rw
    v
Driver .read()
    |
    | copy_to_user()
    v
User Space
```

![Misc Read Write Flow](docs/misc_rw_flow.png)

---

## 7. Why Use a Misc Device?

For a traditional character driver, you usually need to manually create and manage several kernel objects.

Traditional character driver registration:

```text
alloc_chrdev_region()
    |
    v
cdev_init()
    |
    v
cdev_add()
    |
    v
class_create()
    |
    v
device_create()
    |
    v
/dev/xxx
```

Misc device registration:

```text
misc_register()
    |
    v
/dev/simple_misc_rw
```

The misc framework handles much of the common device registration work.

This makes the code shorter and lets you focus on the file operations:

```text
.open
.read
.write
.release
```

---

## 8. Misc Device Structure

The driver defines:

```c
static struct miscdevice simple_misc_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name  = DEVICE_NAME,
    .fops  = &simple_misc_fops,
    .mode  = 0666,
};
```

Meaning:

| Field | Purpose |
|---|---|
| `.minor = MISC_DYNAMIC_MINOR` | Ask the misc framework to allocate a minor number automatically |
| `.name = DEVICE_NAME` | Creates `/dev/simple_misc_rw` |
| `.fops = &simple_misc_fops` | Connects this misc device to file operations |
| `.mode = 0666` | Allows read/write access for all users in this learning example |

The device is registered by:

```c
misc_register(&simple_misc_device);
```

The device is removed by:

```c
misc_deregister(&simple_misc_device);
```

---

## 9. File Operations

Even though this driver uses the misc framework, it still needs `file_operations`.

The driver defines:

```c
static const struct file_operations simple_misc_fops = {
    .owner   = THIS_MODULE,
    .open    = simple_misc_open,
    .release = simple_misc_release,
    .read    = simple_misc_read,
    .write   = simple_misc_write,
};
```

Mapping between user-space operations and driver callbacks:

| User-space operation | Driver callback |
|---|---|
| `open("/dev/simple_misc_rw")` | `simple_misc_open()` |
| `read(fd, ...)` | `simple_misc_read()` |
| `write(fd, ...)` | `simple_misc_write()` |
| `close(fd)` | `simple_misc_release()` |
| `cat /dev/simple_misc_rw` | `simple_misc_read()` |
| `echo "hello" > /dev/simple_misc_rw` | `simple_misc_write()` |

---

## 10. Write Flow

When user space writes data:

```bash
echo "hello misc" > /dev/simple_misc_rw
```

or:

```bash
echo "hello misc" | tee /dev/simple_misc_rw
```

the driver executes:

```text
simple_misc_write()
    |
    |-- check count
    |-- reject input if count >= DRIVER_BUFFER_SIZE
    |-- lock buffer_lock
    |-- clear kernel_buffer
    |-- copy_from_user()
    |-- update data_len
    |-- print kernel log
    |-- unlock buffer_lock
```

The important API is:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

This copies data from user space into kernel space.

The kernel must not directly read a user-space pointer.

Wrong idea:

```c
memcpy(kernel_buffer, user_buffer, bytes_to_write);
```

Correct idea:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

---

## 11. Read Flow

When user space reads data:

```bash
cat /dev/simple_misc_rw
```

the driver executes:

```text
simple_misc_read()
    |
    |-- check count
    |-- lock buffer_lock
    |-- check *ppos
    |-- calculate bytes_available
    |-- calculate bytes_to_read
    |-- copy_to_user()
    |-- update *ppos
    |-- print kernel log
    |-- unlock buffer_lock
```

The important API is:

```c
copy_to_user(user_buffer, kernel_buffer + *ppos, bytes_to_read);
```

This copies data from kernel space to user space.

The kernel must not directly write to a user-space pointer.

Wrong idea:

```c
memcpy(user_buffer, kernel_buffer, bytes_to_read);
```

Correct idea:

```c
copy_to_user(user_buffer, kernel_buffer, bytes_to_read);
```

---

## 12. Buffer Behavior

This driver uses one fixed-size global buffer:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
static size_t data_len;
```

Every write replaces the old content.

Example:

```bash
echo "hello misc" > /dev/simple_misc_rw
cat /dev/simple_misc_rw
```

Output:

```text
hello misc
```

Then:

```bash
echo "second message" > /dev/simple_misc_rw
cat /dev/simple_misc_rw
```

Output:

```text
second message
```

The output is not:

```text
hello miscsecond message
```

because the driver clears the old buffer before each write.

---

## 13. Input Size Limit

The driver buffer size is 256 bytes.

The driver intentionally reserves one byte for the string terminator `'\0'`.

Therefore, the maximum accepted write size is:

```text
255 bytes
```

If user space writes too much data, the driver returns:

```text
-EINVAL
```

The driver prints an error similar to:

```text
simple_misc_rw: input too large, max=255 bytes
```

This is a beginner-friendly design because it avoids accidental buffer overflow and keeps the log output easy to read.

---

## 14. Why `ppos` Is Important

The `.read()` function receives:

```c
loff_t *ppos
```

This is the current file position.

The driver checks:

```c
if (*ppos >= data_len)
    return 0;
```

Returning `0` means EOF.

This is important because `cat` keeps calling `read()` until `read()` returns `0`.

If the driver never returns `0`, then:

```bash
cat /dev/simple_misc_rw
```

may not stop correctly.

After copying data to user space, the driver updates:

```c
*ppos += bytes_to_read;
```

This allows the next read call to continue from the correct position.

---

## 15. Why a Mutex Is Used

The driver has shared global data:

```text
kernel_buffer
data_len
```

Multiple user-space processes may access `/dev/simple_misc_rw` at the same time.

Example:

Terminal 1:

```bash
echo "hello" > /dev/simple_misc_rw
```

Terminal 2:

```bash
cat /dev/simple_misc_rw
```

Without a lock, one process may read the buffer while another process is modifying it.

The driver uses:

```c
static DEFINE_MUTEX(buffer_lock);
```

and protects the buffer with:

```c
mutex_lock(&buffer_lock);
mutex_unlock(&buffer_lock);
```

---

## 16. Build Requirements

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

## 17. Build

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
simple_misc_rw_drv.ko
```

---

## 18. Load the Driver

Load the kernel module:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_misc_rw_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_misc_rw: module loaded
simple_misc_rw: created /dev/simple_misc_rw
simple_misc_rw: misc minor=<minor>
```

Check the device node:

```bash
ls -l /dev/simple_misc_rw
```

Because this misc device sets:

```c
.mode = 0666
```

normal users should usually be able to read and write `/dev/simple_misc_rw`.

If your system still restricts access, use `sudo` with `tee` or `cat`.

---

## 19. Run the Basic Test

Run:

```bash
make test
```

The Makefile test does this:

```text
1. Write "hello misc device" to /dev/simple_misc_rw
2. Read it back
3. Write "second message"
4. Read it back again
```

Expected output:

```text
===== write data to misc device =====
===== read data from misc device =====
hello misc device
===== write another data =====
===== read again =====
second message
```

---

## 20. Manual Test Commands

Write data:

```bash
echo "hello misc" > /dev/simple_misc_rw
```

Read data:

```bash
cat /dev/simple_misc_rw
```

Write another message:

```bash
echo "second message" > /dev/simple_misc_rw
```

Read again:

```bash
cat /dev/simple_misc_rw
```

If permission is denied, use:

```bash
echo "hello misc" | sudo tee /dev/simple_misc_rw
cat /dev/simple_misc_rw
```

---

## 21. Watch Kernel Logs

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
make test
make unload
```

Expected log messages include:

```text
simple_misc_rw: module loaded
simple_misc_rw: created /dev/simple_misc_rw
simple_misc_rw: device opened
simple_misc_rw: wrote <N> bytes, data="hello misc device"
simple_misc_rw: read <N> bytes
simple_misc_rw: device closed
simple_misc_rw: module unloaded
```

Kernel logs are useful for seeing which driver callbacks are executed.

---

## 22. Unload the Driver

Unload the module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_misc_rw_drv
```

Check log:

```bash
dmesg | tail
```

Expected message:

```text
simple_misc_rw: module unloaded
```

After unloading, this device node should disappear:

```text
/dev/simple_misc_rw
```

Check:

```bash
ls -l /dev/simple_misc_rw
```

---

## 23. Clean Build Output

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

## 24. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert `simple_misc_rw_drv.ko` |
| `make unload` | Remove `simple_misc_rw_drv` |
| `make test` | Run a basic read/write test on `/dev/simple_misc_rw` |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 25. Important APIs

### `misc_register()`

Registers the misc device and creates the device node.

```c
misc_register(&simple_misc_device);
```

After success:

```text
/dev/simple_misc_rw
```

is created.

---

### `misc_deregister()`

Unregisters the misc device and removes the device node.

```c
misc_deregister(&simple_misc_device);
```

---

### `MISC_DYNAMIC_MINOR`

Lets the misc framework allocate a minor number automatically.

```c
.minor = MISC_DYNAMIC_MINOR
```

This is the common choice for simple misc devices.

---

### `copy_from_user()`

Copies data from user space into kernel space.

Used in `.write()`:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

---

### `copy_to_user()`

Copies data from kernel space to user space.

Used in `.read()`:

```c
copy_to_user(user_buffer, kernel_buffer + *ppos, bytes_to_read);
```

---

### `mutex_lock()` / `mutex_unlock()`

Protects shared driver state:

```text
kernel_buffer
data_len
```

---

## 26. Init and Exit Flow

### Init Flow

```text
simple_misc_init()
    |
    |-- clear kernel_buffer
    |-- data_len = 0
    |-- misc_register()
    |
    '-- /dev/simple_misc_rw is created
```

### Exit Flow

```text
simple_misc_exit()
    |
    |-- misc_deregister()
    |
    '-- /dev/simple_misc_rw is removed
```

This is much shorter than the full character driver registration flow.

---

## 27. Normal Char Driver vs Misc Device

| Topic | Normal char driver | Misc device |
|---|---|---|
| Allocate major/minor | `alloc_chrdev_region()` | handled by misc framework |
| Register cdev | `cdev_init()` + `cdev_add()` | handled by misc framework |
| Create class | `class_create()` | handled by misc framework |
| Create `/dev` node | `device_create()` | handled by misc framework |
| Provide file operations | yes | yes |
| Good for learning simple devices | yes | yes |
| Code size | more code | less code |

A misc device is a convenient choice when you only need a simple character-device style interface.

---

## 28. Common Problems

### 28.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your running kernel.

---

### 28.2 `insmod` fails

Check kernel logs:

```bash
dmesg | tail
```

Possible causes:

- The module was built for a different kernel version
- The module is already loaded
- `misc_register()` failed

Check whether it is already loaded:

```bash
lsmod | grep simple_misc_rw
```

---

### 28.3 `/dev/simple_misc_rw` does not appear

Check:

```bash
dmesg | tail
ls -l /dev/simple_misc_rw
```

If `misc_register()` succeeds, the misc framework should create the device node.

---

### 28.4 Permission denied when writing

The driver sets:

```c
.mode = 0666
```

so normal user access should usually work.

If your system still blocks access, use:

```bash
echo "hello misc" | sudo tee /dev/simple_misc_rw
```

---

### 28.5 `cat /dev/simple_misc_rw` prints nothing

Possible reasons:

1. No data has been written yet.
2. You already read all available data from the same open file position.
3. The previous write failed because the input was too large.

Try:

```bash
echo "hello misc" > /dev/simple_misc_rw
cat /dev/simple_misc_rw
```

---

### 28.6 Large input fails

This driver accepts at most:

```text
255 bytes
```

because it reserves one byte for `'\0'`.

If input is too large, the driver returns:

```text
-EINVAL
```
---

## 30. Recommended Study Flow

A recommended beginner flow:

```bash
make
make load
ls -l /dev/simple_misc_rw
make test
make unload
make clean
```

To observe kernel logs in real time:

```bash
make log
```

Run it in another terminal before testing.

---

## 31. Key Takeaways

- A misc device is still a character-device style interface.
- `misc_register()` can create `/dev/simple_misc_rw` with much less code.
- A misc device still uses `struct file_operations`.
- User-space `write()` enters the driver's `.write()` callback.
- User-space `read()` enters the driver's `.read()` callback.
- `copy_from_user()` copies user data into kernel memory.
- `copy_to_user()` copies kernel data back to user space.
- `ppos` must be handled correctly so `cat` can stop.
- `mutex` protects shared global data.
- This example is software-only and is useful for learning before writing real hardware drivers.
