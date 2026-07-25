# Simple Read/Write Character Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create a simple Linux character device that allows user space to:

1. Write data into the driver
2. Store that data in a kernel buffer
3. Read the data back from the driver

After the driver is loaded, it creates this device node:

```text
/dev/simple_rw
```

The project also includes a user-space test application:

```text
test_rw_app.c
```

The test application opens `/dev/simple_rw`, writes a string to the driver, closes the device, reopens it, and reads the string back.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand the most basic Linux character driver data path:

```text
User Space Write
    |
    v
driver .write()
    |
    v
copy_from_user()
    |
    v
kernel_buffer
```

and:

```text
kernel_buffer
    |
    v
copy_to_user()
    |
    v
driver .read()
    |
    v
User Space Read
```

This is one of the first topics to study before moving to more advanced drivers such as:

- sysfs driver
- debugfs driver
- ioctl driver
- blocking read driver
- poll/select driver
- timer driver
- workqueue driver
- platform driver
- GPIO/I2C/SPI hardware driver

---

## 2. What This Driver Demonstrates

This driver demonstrates the following Linux driver concepts:

- How to create a character device
- How to create `/dev/simple_rw`
- How to allocate a major/minor number with `alloc_chrdev_region()`
- How to initialize and register `struct cdev`
- How to create a class with `class_create()`
- How to create a device node with `device_create()`
- How user space calls driver `.open()`
- How user space calls driver `.release()`
- How user space calls driver `.write()`
- How user space calls driver `.read()`
- How to copy data from user space with `copy_from_user()`
- How to copy data to user space with `copy_to_user()`
- How to protect shared driver data with a `mutex`
- How to handle the file position `ppos` in `.read()`
- How to build a simple user-space test application for the driver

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

This makes it suitable as a first Linux character driver example.

---

## 4. Project Files

```text
simple_rw_driver/
├── simple_rw_drv.c
├── test_rw_app.c
├── Makefile
└── docs/
    └── rw_flow.png
```

| File | Description |
|---|---|
| `simple_rw_drv.c` | Linux kernel character driver |
| `test_rw_app.c` | User-space test application |
| `Makefile` | Builds the kernel module and test application |
| `README.md` | This document |
| `docs/rw_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_rw_drv.ko
test_rw_app
```

| File | Description |
|---|---|
| `simple_rw_drv.ko` | Loadable Linux kernel module |
| `test_rw_app` | User-space executable used to test `/dev/simple_rw` |

---

## 6. Driver Behavior

The driver has one internal buffer:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
```

The buffer size is:

```c
#define DRIVER_BUFFER_SIZE 256
```

The driver also keeps the valid data length:

```c
static size_t data_len;
```

Basic behavior:

```text
echo "hello" | sudo tee /dev/simple_rw
```

This writes data into the driver.

```text
cat /dev/simple_rw
```

This reads the data back from the driver.

Important behavior:

```text
Every write replaces the previous buffer content.
```

Example:

```bash
echo "hello" | sudo tee /dev/simple_rw
echo "abc" | sudo tee /dev/simple_rw
cat /dev/simple_rw
```

Expected result:

```text
abc
```

The driver returns the latest written data, not `helloabc`.

![Read Write Flow](docs/rw_flow.png)

---

## 7. User-Space Write Flow

When user space writes to the device:

```bash
echo "hello" | sudo tee /dev/simple_rw
```

the flow is:

```text
User Space
    |
    | write()
    v
/dev/simple_rw
    |
    v
simple_rw_write()
    |
    | copy_from_user()
    v
kernel_buffer
```

Inside the driver:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

`copy_from_user()` is required because the kernel must not directly access a user-space pointer.

Wrong idea:

```c
memcpy(kernel_buffer, user_buffer, bytes_to_write);
```

Correct idea:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

---

## 8. User-Space Read Flow

When user space reads from the device:

```bash
cat /dev/simple_rw
```

the flow is:

```text
kernel_buffer
    |
    v
simple_rw_read()
    |
    | copy_to_user()
    v
/dev/simple_rw
    |
    | read()
    v
User Space
```

Inside the driver:

```c
copy_to_user(user_buffer, kernel_buffer + *ppos, bytes_to_read);
```

`copy_to_user()` is required because the kernel must not directly write to a user-space pointer.

Wrong idea:

```c
memcpy(user_buffer, kernel_buffer, bytes_to_read);
```

Correct idea:

```c
copy_to_user(user_buffer, kernel_buffer, bytes_to_read);
```

---

## 9. Device Node

After the driver is loaded, the device node should appear:

```text
/dev/simple_rw
```

Check it with:

```bash
ls -l /dev/simple_rw
```

Example output:

```text
crw------- 1 root root <major>, <minor> /dev/simple_rw
```

The `c` means this is a character device.

The major/minor numbers are dynamically allocated by:

```c
alloc_chrdev_region(&dev_number, 0, 1, DEVICE_NAME);
```

The device node is created by:

```c
device_create(simple_rw_class, NULL, dev_number, NULL, DEVICE_NAME);
```

---

## 10. Build Requirements

You need:

- Linux kernel headers for the running kernel
- `make`
- `gcc`
- root permission for loading and unloading kernel modules

Check whether the kernel build directory exists:

```bash
ls /lib/modules/$(uname -r)/build
```

On Raspberry Pi OS, this directory must exist to build out-of-tree kernel modules.

---

## 11. Build

Build both the kernel module and user-space test application:

```bash
make
```

This is equivalent to:

```bash
make module
make app
```

Expected outputs:

```text
simple_rw_drv.ko
test_rw_app
```

---

## 12. Load the Driver

Load the kernel module:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_rw_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_rw: module loaded
simple_rw: created /dev/simple_rw
simple_rw: major=<major> minor=0
```

Check the device node:

```bash
ls -l /dev/simple_rw
```

---

## 13. Run the User-Space Test Application

Run:

```bash
make test
```

Equivalent manual command:

```bash
sudo ./test_rw_app
```

The test application does this:

```text
open("/dev/simple_rw")
    |
    v
write("Hello from user-space app\n")
    |
    v
close()
    |
    v
open("/dev/simple_rw")
    |
    v
read()
    |
    v
print the data read back from the driver
    |
    v
close()
```

Expected output:

```text
Write to driver: Hello from user-space app
write() returned 26 bytes
Read from driver: Hello from user-space app
read() returned 26 bytes
```

The exact byte count depends on the message length.

---

## 14. Why the Test App Closes and Reopens the Device

The test application writes data, closes the device, reopens it, and then reads the data.

This is done for beginner clarity.

Both `read()` and `write()` use a file position.

In the driver, `.read()` uses:

```c
loff_t *ppos
```

If the file position is already at the end, a read may return `0`, which means EOF.

By closing and reopening the device, the file position starts from `0` again.

This makes the test flow easier to understand:

```text
open for write
write data
close

open for read
file position starts from 0
read data from beginning
close
```

---

## 15. Manual Test with Shell Commands

### 15.1 Write Data

```bash
echo "hello driver" | sudo tee /dev/simple_rw
```

### 15.2 Read Data

```bash
cat /dev/simple_rw
```

Expected result:

```text
hello driver
```

### 15.3 Write Different Data

```bash
echo "abc" | sudo tee /dev/simple_rw
cat /dev/simple_rw
```

Expected result:

```text
abc
```

The second write replaces the previous buffer content.

---

## 16. Watch Kernel Logs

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
simple_rw: module loaded
simple_rw: created /dev/simple_rw
simple_rw: device opened
simple_rw: wrote <N> bytes
simple_rw: device closed
simple_rw: device opened
simple_rw: read <N> bytes
simple_rw: device closed
simple_rw: module unloaded
```

---

## 17. Unload the Driver

Unload the kernel module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_rw_drv
```

Check log:

```bash
dmesg | tail
```

Expected message:

```text
simple_rw: module unloaded
```

After unloading, this path should disappear:

```text
/dev/simple_rw
```

Check:

```bash
ls -l /dev/simple_rw
```

It should report that the file does not exist.

---

## 18. Clean Build Output

Run:

```bash
make clean
```

This removes generated kernel module build files and the user-space test application:

```text
*.o
*.ko
*.mod
*.mod.c
Module.symvers
modules.order
test_rw_app
```

---

## 19. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build both the kernel module and user-space test app |
| `make module` | Build only the kernel module |
| `make app` | Build only the user-space test app |
| `make load` | Insert `simple_rw_drv.ko` |
| `make unload` | Remove `simple_rw_drv` |
| `make test` | Run `test_rw_app` with `sudo` |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 20. Important Driver APIs

### `alloc_chrdev_region()`

Allocates a major/minor device number dynamically.

```c
alloc_chrdev_region(&dev_number, 0, 1, DEVICE_NAME);
```

This avoids manually choosing a fixed major number.

---

### `cdev_init()`

Initializes a `struct cdev` and connects it with `file_operations`.

```c
cdev_init(&simple_rw_cdev, &simple_rw_fops);
```

---

### `cdev_add()`

Registers the character device with the kernel.

```c
cdev_add(&simple_rw_cdev, dev_number, 1);
```

After this succeeds, the kernel can route file operations to this driver.

---

### `class_create()`

Creates a device class under `/sys/class`.

```text
/sys/class/simple_rw_class
```

This class is used with `device_create()`.

---

### `device_create()`

Creates the device object and usually triggers udev to create:

```text
/dev/simple_rw
```

---

### `copy_from_user()`

Copies data from a user-space buffer into a kernel-space buffer.

Used in `.write()`:

```c
copy_from_user(kernel_buffer, user_buffer, bytes_to_write);
```

---

### `copy_to_user()`

Copies data from a kernel-space buffer into a user-space buffer.

Used in `.read()`:

```c
copy_to_user(user_buffer, kernel_buffer + *ppos, bytes_to_read);
```

---

### `mutex_lock()` / `mutex_unlock()`

Protect shared driver data:

```text
kernel_buffer
data_len
```

This prevents race conditions when multiple processes access `/dev/simple_rw`.

---

## 21. `file_operations`

The driver registers these file operations:

```c
static const struct file_operations simple_rw_fops = {
    .owner   = THIS_MODULE,
    .open    = simple_rw_open,
    .release = simple_rw_release,
    .read    = simple_rw_read,
    .write   = simple_rw_write,
};
```

Mapping between user-space actions and driver callbacks:

| User-Space Action | Driver Callback |
|---|---|
| `open("/dev/simple_rw")` | `simple_rw_open()` |
| `close(fd)` | `simple_rw_release()` |
| `read(fd, ...)` | `simple_rw_read()` |
| `write(fd, ...)` | `simple_rw_write()` |
| `cat /dev/simple_rw` | `simple_rw_read()` |
| `echo "hello" > /dev/simple_rw` | `simple_rw_write()` |

---

## 22. Why `ppos` Is Important in `.read()`

The `.read()` function receives:

```c
loff_t *ppos
```

This is the file position.

The driver checks:

```c
if (*ppos >= data_len)
    return 0;
```

Returning `0` means EOF.

This is important because commands like:

```bash
cat /dev/simple_rw
```

keep calling `read()` until `read()` returns `0`.

If the driver does not update `*ppos`, `cat` may repeatedly read the same data and never stop.

The driver updates the file position after each successful read:

```c
*ppos += bytes_to_read;
```

---

## 23. Why a Mutex Is Used

The driver has shared global data:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
static size_t data_len;
```

Multiple user-space processes may access the device at the same time.

Example:

Terminal 1:

```bash
echo "hello" | sudo tee /dev/simple_rw
```

Terminal 2:

```bash
cat /dev/simple_rw
```

Without a lock, one process could read the buffer while another process is modifying it.

The driver uses:

```c
DEFINE_MUTEX(rw_lock);
```

and protects the buffer with:

```c
mutex_lock(&rw_lock);
mutex_unlock(&rw_lock);
```

---

## 24. Init Flow

When the module is inserted, `simple_rw_init()` runs.

```text
simple_rw_init()
    |
    |-- clear kernel_buffer
    |-- data_len = 0
    |-- alloc_chrdev_region()
    |-- cdev_init()
    |-- cdev_add()
    |-- class_create()
    |-- device_create()
    |
    '-- /dev/simple_rw is created
```

---

## 25. Exit Flow

When the module is removed, `simple_rw_exit()` runs.

```text
simple_rw_exit()
    |
    |-- device_destroy()
    |-- class_destroy()
    |-- cdev_del()
    |-- unregister_chrdev_region()
    |
    '-- /dev/simple_rw is removed
```

Cleanup is done in the reverse order of initialization.

This is a common Linux driver pattern.

---

## 26. Common Problems

### 26.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your running kernel.

---

### 26.2 `insmod` fails

Check kernel logs:

```bash
dmesg | tail
```

Possible causes:

- The module was built for a different kernel version
- The module is already loaded
- The driver failed during init

Check whether it is already loaded:

```bash
lsmod | grep simple_rw
```

---

### 26.3 `/dev/simple_rw` does not appear

Check:

```bash
dmesg | tail
ls -l /sys/class/simple_rw_class/
```

If `device_create()` succeeded, udev usually creates `/dev/simple_rw`.

---

### 26.4 Permission denied when writing to `/dev/simple_rw`

This may fail:

```bash
echo "hello" > /dev/simple_rw
```

Use:

```bash
echo "hello" | sudo tee /dev/simple_rw
```

or run the test app with sudo:

```bash
sudo ./test_rw_app
```

---

### 26.5 `cat /dev/simple_rw` prints nothing

Possible reasons:

1. No data has been written yet.
2. The driver buffer is empty.
3. You read from a file descriptor whose file position is already at EOF.

Try:

```bash
echo "hello" | sudo tee /dev/simple_rw
cat /dev/simple_rw
```

---

## 28. Recommended Study Flow

A recommended beginner flow:

```bash
make
make load
ls -l /dev/simple_rw
make test
make unload
make clean
```

To observe kernel logs in real time:

```bash
make log
```

Then run the load/test/unload commands in another terminal.

---

## 29. Key Takeaways

- `/dev/simple_rw` is a character device node.
- User-space `write()` enters the driver's `.write()` callback.
- User-space `read()` enters the driver's `.read()` callback.
- `copy_from_user()` copies user data into the kernel.
- `copy_to_user()` copies kernel data back to user space.
- The driver must not directly dereference user-space pointers.
- `ppos` must be handled correctly so `cat` can stop.
- `mutex` protects shared driver data.
- Every write replaces the old buffer content in this example.
- `test_rw_app.c` is a simple user-space program that verifies the driver.
