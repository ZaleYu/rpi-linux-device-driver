# Simple IOCTL Character Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create a simple Linux character device that supports:

```c
ioctl()
```

After the driver is loaded, it creates this device node:

```text
/dev/simple_ioctl
```

The project also includes a user-space test application:

```text
test_ioctl_app.c
```

The test application opens `/dev/simple_ioctl` and uses ioctl commands to:

1. Set an internal driver value
2. Get the internal driver value
3. Reset the internal driver value

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand how a Linux user-space application can send control commands to a kernel driver through `ioctl()`.

Normal `read()` and `write()` are good for simple data transfer.

However, some operations are more like commands:

```text
set configuration
get configuration
reset state
trigger special operation
select mode
query status
```

These operations often fit better with `ioctl()`.

In this example, ioctl is used to control one integer value stored inside the driver:

```c
static int driver_value;
```

---

## 2. What This Driver Demonstrates

This driver demonstrates:

- How to create `/dev/simple_ioctl`
- How to implement `.unlocked_ioctl`
- How user space calls `ioctl(fd, cmd, arg)`
- How the driver receives `cmd` and `arg`
- How to define ioctl command numbers
- Why ioctl command definitions should be shared by driver and user app
- How to use `_IOW()`, `_IOR()`, and `_IO()`
- How to use `copy_from_user()` for user-to-kernel data transfer
- How to use `copy_to_user()` for kernel-to-user data transfer
- How to validate ioctl magic number with `_IOC_TYPE(cmd)`
- How to return `-ENOTTY` for unsupported ioctl commands
- How to protect internal driver state with a mutex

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
- real hardware

This makes it a good learning example before using ioctl in more complex drivers.

---

## 4. Project Files

```text
simple_ioctl_driver/
├── simple_ioctl_drv.c
├── simple_ioctl.h
├── test_ioctl_app.c
├── Makefile
├── README.md
└── docs/
    └── ioctl_flow.png
```

| File | Description |
|---|---|
| `simple_ioctl_drv.c` | Kernel character driver with ioctl support |
| `simple_ioctl.h` | Shared ioctl command definitions |
| `test_ioctl_app.c` | User-space ioctl test application |
| `Makefile` | Builds the kernel module and user-space test app |
| `README.md` | This document |
| `docs/ioctl_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_ioctl_drv.ko
test_ioctl_app
```

| File | Description |
|---|---|
| `simple_ioctl_drv.ko` | Loadable Linux kernel module |
| `test_ioctl_app` | User-space executable used to test ioctl commands |

---

## 6. High-Level Architecture

```text
User-space app
    |
    | open("/dev/simple_ioctl")
    |
    | ioctl(fd, SIMPLE_IOCTL_SET_VALUE, &value)
    | ioctl(fd, SIMPLE_IOCTL_GET_VALUE, &value)
    | ioctl(fd, SIMPLE_IOCTL_RESET)
    |
    v
/dev/simple_ioctl
    |
    v
Kernel driver
    |
    | .unlocked_ioctl = simple_ioctl_cmd
    |
    v
driver_value
```

The driver stores one integer:

```c
static int driver_value;
```

The application controls this value through ioctl commands.

![IOCTL Flow](docs/ioctl_flow.png)

---

## 7. Why `simple_ioctl.h` Is Shared

The header file:

```text
simple_ioctl.h
```

is included by both:

```text
simple_ioctl_drv.c
test_ioctl_app.c
```

This is important because ioctl command numbers must match exactly between user space and kernel space.

If the user-space app uses one command number, but the driver expects another command number, the driver may reject the command or execute the wrong operation.

Shared header idea:

```text
simple_ioctl.h
    |
    +-- included by kernel driver
    |
    +-- included by user-space app
```

Both sides use the same definitions:

```c
#define SIMPLE_IOCTL_SET_VALUE _IOW(SIMPLE_IOCTL_MAGIC, 1, int)
#define SIMPLE_IOCTL_GET_VALUE _IOR(SIMPLE_IOCTL_MAGIC, 2, int)
#define SIMPLE_IOCTL_RESET     _IO(SIMPLE_IOCTL_MAGIC, 3)
```

---

## 8. IOCTL Commands

This example defines three ioctl commands:

| Command | Direction | Purpose |
|---|---|---|
| `SIMPLE_IOCTL_SET_VALUE` | user space to kernel | Set `driver_value` |
| `SIMPLE_IOCTL_GET_VALUE` | kernel to user space | Get `driver_value` |
| `SIMPLE_IOCTL_RESET` | no data transfer | Reset `driver_value` to `0` |

---

## 9. IOCTL Command Encoding Macros

Linux provides macros to define ioctl command numbers.

### `_IOW()`

```c
#define SIMPLE_IOCTL_SET_VALUE _IOW(SIMPLE_IOCTL_MAGIC, 1, int)
```

Meaning:

```text
I/O Write
```

From the user-space point of view:

```text
user space writes data to the kernel driver
```

This command sends one `int` from user space to the driver.

---

### `_IOR()`

```c
#define SIMPLE_IOCTL_GET_VALUE _IOR(SIMPLE_IOCTL_MAGIC, 2, int)
```

Meaning:

```text
I/O Read
```

From the user-space point of view:

```text
user space reads data from the kernel driver
```

This command returns one `int` from the driver to user space.

---

### `_IO()`

```c
#define SIMPLE_IOCTL_RESET _IO(SIMPLE_IOCTL_MAGIC, 3)
```

Meaning:

```text
No data transfer
```

This command only tells the driver to do something.

In this example, it resets the internal value to `0`.

---

## 10. IOCTL Magic Number

The header defines:

```c
#define SIMPLE_IOCTL_MAGIC 'S'
```

The magic number is part of the ioctl command encoding.

Purpose:

```text
Help identify which driver this ioctl command group belongs to.
```

The driver checks:

```c
if (_IOC_TYPE(cmd) != SIMPLE_IOCTL_MAGIC)
    return -ENOTTY;
```

Important:

```text
The magic number is not encryption.
The magic number is not a security mechanism.
It is only part of the ioctl command number format.
```

---

## 11. Driver IOCTL Callback

The driver registers this file operation:

```c
.unlocked_ioctl = simple_ioctl_cmd,
```

So when user space calls:

```c
ioctl(fd, command, argument);
```

the kernel calls:

```c
static long simple_ioctl_cmd(struct file *file,
                             unsigned int cmd,
                             unsigned long arg)
```

Parameter meaning:

| Parameter | Meaning |
|---|---|
| `file` | Opened `/dev/simple_ioctl` file |
| `cmd` | IOCTL command number |
| `arg` | User argument; often a user-space pointer |

Important:

```text
arg is an unsigned long in the kernel.
If arg represents a user-space pointer, the driver must not directly dereference it.
```

Use:

```c
copy_from_user()
copy_to_user()
```

---

## 12. SET_VALUE Flow

User-space code:

```c
int set_value = 1234;

ioctl(fd, SIMPLE_IOCTL_SET_VALUE, &set_value);
```

Driver flow:

```text
simple_ioctl_cmd()
    |
    |-- check ioctl magic
    |-- lock mutex
    |
    |-- case SIMPLE_IOCTL_SET_VALUE:
    |       copy_from_user(&temp_value, (int __user *)arg, sizeof(temp_value))
    |       driver_value = temp_value
    |
    |-- unlock mutex
```

Data direction:

```text
user space int -> kernel temp_value -> driver_value
```

Important API:

```c
copy_from_user(&temp_value, (int __user *)arg, sizeof(temp_value));
```

---

## 13. GET_VALUE Flow

User-space code:

```c
int get_value = 0;

ioctl(fd, SIMPLE_IOCTL_GET_VALUE, &get_value);
```

Driver flow:

```text
simple_ioctl_cmd()
    |
    |-- check ioctl magic
    |-- lock mutex
    |
    |-- case SIMPLE_IOCTL_GET_VALUE:
    |       temp_value = driver_value
    |       copy_to_user((int __user *)arg, &temp_value, sizeof(temp_value))
    |
    |-- unlock mutex
```

Data direction:

```text
driver_value -> kernel temp_value -> user space int
```

Important API:

```c
copy_to_user((int __user *)arg, &temp_value, sizeof(temp_value));
```

---

## 14. RESET Flow

User-space code:

```c
ioctl(fd, SIMPLE_IOCTL_RESET);
```

Driver flow:

```text
simple_ioctl_cmd()
    |
    |-- check ioctl magic
    |-- lock mutex
    |
    |-- case SIMPLE_IOCTL_RESET:
    |       driver_value = 0
    |
    |-- unlock mutex
```

No input buffer is needed.

No output buffer is needed.

The command only changes internal driver state.

---

## 15. Why `copy_from_user()` and `copy_to_user()` Are Needed

The user-space app passes a pointer:

```c
&set_value
```

or:

```c
&get_value
```

Inside the kernel driver, that pointer is not a normal kernel pointer.

It points to user-space memory.

The driver must not do this:

```c
temp_value = *(int *)arg;
```

and must not do this:

```c
*(int *)arg = temp_value;
```

Correct methods:

```c
copy_from_user()
copy_to_user()
```

Reason:

```text
User-space memory may be invalid.
User-space memory may be paged.
Direct access can crash or break kernel safety rules.
```

---

## 16. Why a Mutex Is Used

The driver stores a global value:

```c
static int driver_value;
```

Multiple user-space processes may open `/dev/simple_ioctl` and call ioctl at the same time.

Example:

```text
Process A calls SET_VALUE
Process B calls RESET
Process C calls GET_VALUE
```

Without a lock, `driver_value` may have race conditions.

The driver uses:

```c
static DEFINE_MUTEX(lock);
```

and protects ioctl command handling with:

```c
mutex_lock(&lock);
mutex_unlock(&lock);
```

This is allowed because ioctl runs in process context, and process context may sleep.

---

## 17. Device Node

After the module is loaded, this device node should exist:

```text
/dev/simple_ioctl
```

Check it with:

```bash
ls -l /dev/simple_ioctl
```

The driver creates it using:

```text
alloc_chrdev_region()
cdev_init()
cdev_add()
class_create()
device_create()
```

---

## 18. Build Requirements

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

## 19. Build

Build both the kernel module and the user-space test app:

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
simple_ioctl_drv.ko
test_ioctl_app
```

---

## 20. Load the Driver

Load the kernel module:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_ioctl_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_ioctl: module loaded
simple_ioctl: created /dev/simple_ioctl
simple_ioctl: major=<major> minor=0
```

Check the device node:

```bash
ls -l /dev/simple_ioctl
```

---

## 21. Run the Test App

Run:

```bash
make test
```

Equivalent manual command:

```bash
sudo ./test_ioctl_app
```

Expected output:

```text
SET_VALUE: 1234
GET_VALUE: 1234
RESET
GET_VALUE after RESET: 0
```

Test flow:

```text
open /dev/simple_ioctl
    |
    |-- SIMPLE_IOCTL_SET_VALUE  -> set driver_value to 1234
    |-- SIMPLE_IOCTL_GET_VALUE  -> read back 1234
    |-- SIMPLE_IOCTL_RESET      -> reset driver_value to 0
    |-- SIMPLE_IOCTL_GET_VALUE  -> read back 0
    |
close
```

---

## 22. Watch Kernel Logs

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
simple_ioctl: module loaded
simple_ioctl: created /dev/simple_ioctl
simple_ioctl: device opened
simple_ioctl: SET_VALUE = 1234
simple_ioctl: GET_VALUE = 1234
simple_ioctl: RESET value to 0
simple_ioctl: GET_VALUE = 0
simple_ioctl: device closed
simple_ioctl: module unloaded
```

---

## 23. Unload the Driver

Unload the kernel module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_ioctl_drv
```

Check log:

```bash
dmesg | tail
```

Expected message:

```text
simple_ioctl: module unloaded
```

After unloading, this path should disappear:

```text
/dev/simple_ioctl
```

Check:

```bash
ls -l /dev/simple_ioctl
```

---

## 24. Clean Build Output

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
test_ioctl_app
```

---

## 25. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build both the kernel module and user-space test app |
| `make module` | Build only the kernel module |
| `make app` | Build only the user-space test app |
| `make load` | Insert `simple_ioctl_drv.ko` |
| `make unload` | Remove `simple_ioctl_drv` |
| `make test` | Run `test_ioctl_app` with `sudo` |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 26. Important APIs and Macros

### `ioctl()`

User-space API:

```c
ioctl(fd, SIMPLE_IOCTL_SET_VALUE, &set_value);
```

It sends a command to the driver.

---

### `.unlocked_ioctl`

Kernel driver callback:

```c
.unlocked_ioctl = simple_ioctl_cmd,
```

The kernel calls this function when user space calls `ioctl()`.

---

### `_IOW()`

Defines a command where user space writes data to the driver.

```c
#define SIMPLE_IOCTL_SET_VALUE _IOW(SIMPLE_IOCTL_MAGIC, 1, int)
```

---

### `_IOR()`

Defines a command where user space reads data from the driver.

```c
#define SIMPLE_IOCTL_GET_VALUE _IOR(SIMPLE_IOCTL_MAGIC, 2, int)
```

---

### `_IO()`

Defines a command with no data transfer.

```c
#define SIMPLE_IOCTL_RESET _IO(SIMPLE_IOCTL_MAGIC, 3)
```

---

### `_IOC_TYPE()`

Extracts the magic number from an ioctl command.

```c
_IOC_TYPE(cmd)
```

The driver uses it to check whether the command belongs to this driver.

---

### `copy_from_user()`

Copies data from user space to kernel space.

Used for `SIMPLE_IOCTL_SET_VALUE`.

---

### `copy_to_user()`

Copies data from kernel space to user space.

Used for `SIMPLE_IOCTL_GET_VALUE`.

---

## 27. Init and Exit Flow

### Init Flow

```text
simple_init()
    |
    |-- driver_value = 0
    |-- alloc_chrdev_region()
    |-- cdev_init()
    |-- cdev_add()
    |-- class_create()
    |-- device_create()
    |
    '-- /dev/simple_ioctl is created
```

### IOCTL Flow

```text
test_ioctl_app
    |
    |-- open("/dev/simple_ioctl")
    |
    |-- ioctl(fd, SIMPLE_IOCTL_SET_VALUE, &set_value)
    |       |
    |       '-- simple_ioctl_cmd()
    |
    |-- ioctl(fd, SIMPLE_IOCTL_GET_VALUE, &get_value)
    |       |
    |       '-- simple_ioctl_cmd()
    |
    |-- ioctl(fd, SIMPLE_IOCTL_RESET)
    |       |
    |       '-- simple_ioctl_cmd()
    |
    '-- close(fd)
```

### Exit Flow

```text
simple_exit()
    |
    |-- device_destroy()
    |-- class_destroy()
    |-- cdev_del()
    |-- unregister_chrdev_region()
    |
    '-- /dev/simple_ioctl is removed
```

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
- Device registration failed

Check whether the module is already loaded:

```bash
lsmod | grep simple_ioctl
```

---

### 28.3 `/dev/simple_ioctl` does not appear

Check:

```bash
dmesg | tail
ls -l /sys/class/simple_ioctl_class/
```

If `device_create()` succeeded, udev usually creates `/dev/simple_ioctl`.

---

### 28.4 Permission denied when running the test app

Use:

```bash
sudo ./test_ioctl_app
```

or:

```bash
make test
```

The Makefile already runs the app with `sudo`.

---

### 28.5 `ioctl` returns `Inappropriate ioctl for device`

This usually corresponds to:

```text
-ENOTTY
```

Possible reasons:

- The command is not supported by the driver
- The magic number does not match
- The app and driver are not using the same `simple_ioctl.h`
- The driver was not loaded correctly

Make sure both driver and app include the same shared header:

```text
simple_ioctl.h
```

---

### 28.6 App and driver command definitions do not match

Always rebuild both after changing `simple_ioctl.h`:

```bash
make clean
make
```

The ioctl command numbers must match between:

```text
kernel driver
user-space app
```

---

## 30. Recommended Study Flow

A recommended beginner flow:

```bash
make
make load
ls -l /dev/simple_ioctl
make test
make unload
make clean
```

To observe kernel logs in real time:

```bash
make log
```

Run it in another terminal before loading and testing the module.

---

## 31. Key Takeaways

- `ioctl()` is useful for control commands that do not fit normal `read()` and `write()`.
- User space calls `ioctl(fd, cmd, arg)`.
- The driver handles ioctl through `.unlocked_ioctl`.
- IOCTL command numbers should be shared between the driver and app.
- `_IOW()` means user space writes data to the driver.
- `_IOR()` means user space reads data from the driver.
- `_IO()` means no data transfer.
- `arg` may represent a user-space pointer.
- The driver must use `copy_from_user()` and `copy_to_user()` instead of directly dereferencing user pointers.
- `-ENOTTY` is commonly returned for unsupported ioctl commands.
- A mutex protects shared internal driver state.
