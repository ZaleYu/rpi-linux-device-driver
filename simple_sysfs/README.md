# Simple Sysfs Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create:

1. A simple character device:

   ```text
   /dev/simple_sysfs
   ```

2. A sysfs device directory:

   ```text
   /sys/class/simple_sysfs_class/simple_sysfs/
   ```

3. Several sysfs attributes that allow user space to read, write, and control driver state:

   ```text
   /sys/class/simple_sysfs_class/simple_sysfs/value
   /sys/class/simple_sysfs_class/simple_sysfs/enable
   /sys/class/simple_sysfs_class/simple_sysfs/counter
   /sys/class/simple_sysfs_class/simple_sysfs/reset
   ```

The main purpose of this driver is to show how a Linux kernel driver can expose internal state to user space through sysfs.

This is a software-only driver. It does not control real hardware.

---

## 1. What This Driver Demonstrates

This driver demonstrates the following Linux driver concepts:

- How to allocate a character device number with `alloc_chrdev_region()`
- How to register a character device with `cdev_init()` and `cdev_add()`
- How to create a device class with `class_create()`
- How to create a device node with `device_create()`
- How to create sysfs attributes with `DEVICE_ATTR_RW()`, `DEVICE_ATTR_RO()`, and `DEVICE_ATTR_WO()`
- How sysfs `show()` functions are called when user space uses `cat`
- How sysfs `store()` functions are called when user space uses `echo`
- How to use `dev_set_drvdata()` and `dev_get_drvdata()`
- How to protect driver data with a `mutex`
- How to clean up sysfs files, device nodes, class objects, cdev objects, and device numbers during module unload

---

## 2. What This Driver Does Not Need

This driver does not require:

- Raspberry Pi GPIO
- I2C
- SPI
- IRQ / interrupt
- Device Tree
- Device Tree overlay
- Platform driver
- Real external hardware

This makes it a good beginner driver for learning sysfs before moving to real Raspberry Pi hardware drivers.

---

## 3. Project Files

```text
simple_sysfs_driver/
├── simple_sysfs_drv.c
├── Makefile
├── README.md
└── docs/
    └── sysfs_flow.png
```

| File | Description |
|---|---|
| `simple_sysfs_drv.c` | Main Linux kernel driver source code |
| `Makefile` | Builds, loads, unloads, tests, and cleans the kernel module |
| `README.md` | This document |
| `docs/sysfs_flow.png` | Architecture diagram |

---

## 4. Driver Architecture

The driver creates one character device and several sysfs attributes.

```text
User Space
    |
    | open / close
    v
/dev/simple_sysfs
    |
    v
Char Driver
    |
    | creates device object
    v
/sys/class/simple_sysfs_class/simple_sysfs/
    |
    +-- value    (read/write)
    +-- enable   (read/write)
    +-- counter  (read-only)
    +-- reset    (write-only)
```

The `/dev/simple_sysfs` node exists mainly to demonstrate basic character device creation.

The main learning focus is the sysfs interface.

![Sysfs Flow](docs/sysfs_flow.png)

---

## 5. Sysfs Attributes

After loading the driver, the following sysfs attributes are created:

```text
/sys/class/simple_sysfs_class/simple_sysfs/value
/sys/class/simple_sysfs_class/simple_sysfs/enable
/sys/class/simple_sysfs_class/simple_sysfs/counter
/sys/class/simple_sysfs_class/simple_sysfs/reset
```

### 5.1 `value`

Path:

```text
/sys/class/simple_sysfs_class/simple_sysfs/value
```

Access:

```text
read/write
```

Purpose:

`value` is a normal integer stored inside the driver.

Read it:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/value
```

Write it:

```bash
echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
```

Expected result:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/value
```

```text
123
```

Inside the driver:

- `cat value` calls `value_show()`
- `echo 123 > value` calls `value_store()`
- `value_store()` uses `kstrtoint()` to convert the input string to an integer
- the driver updates `data->value`
- the driver increases `data->counter`

---

### 5.2 `enable`

Path:

```text
/sys/class/simple_sysfs_class/simple_sysfs/enable
```

Access:

```text
read/write
```

Purpose:

`enable` is a boolean on/off state stored inside the driver.

Read it:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/enable
```

Set it to enabled:

```bash
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
```

Set it to disabled:

```bash
echo 0 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
```

The driver uses `kstrtobool()` to parse the input.

Common accepted values include:

```text
1
0
y
n
true
false
```

Inside the driver:

- `cat enable` calls `enable_show()`
- `echo 1 > enable` calls `enable_store()`
- `enable_store()` converts the input string to a boolean value
- the driver updates `data->enable`
- the driver increases `data->counter`

---

### 5.3 `counter`

Path:

```text
/sys/class/simple_sysfs_class/simple_sysfs/counter
```

Access:

```text
read-only
```

Purpose:

`counter` records how many times a sysfs `store()` function has changed driver state.

The counter is increased when user space writes to:

```text
value
enable
reset
```

Read it:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/counter
```

You cannot write to it directly:

```bash
echo 0 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/counter
```

This should fail because `counter` is read-only.

Inside the driver:

- `cat counter` calls `counter_show()`
- there is no `counter_store()`
- the attribute is created with `DEVICE_ATTR_RO(counter)`

---

### 5.4 `reset`

Path:

```text
/sys/class/simple_sysfs_class/simple_sysfs/reset
```

Access:

```text
write-only
```

Purpose:

`reset` is used to trigger an action.

Trigger reset:

```bash
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
```

When reset is triggered, the driver does:

```text
value   = 0
enable  = false
counter = counter + 1
```

Writing `0` does nothing:

```bash
echo 0 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
```

Inside the driver:

- `echo 1 > reset` calls `reset_store()`
- `reset_store()` uses `kstrtobool()` to parse the input
- if the input means `true`, the driver resets its internal state
- the attribute is created with `DEVICE_ATTR_WO(reset)`

---

## 6. Important Concept: Sysfs Is for Simple Attributes

Sysfs is usually used to expose simple device or driver attributes.

Good sysfs examples:

```text
enable
mode
value
status
counter
reset
```

Typical operations:

```bash
cat attribute
echo value > attribute
```

Sysfs is not designed for large data transfer.

For larger data transfer, streaming, or complex commands, a character device `read()`, `write()`, `ioctl()`, `debugfs`, or netlink may be more suitable.

---

## 7. Internal Driver Data

The driver stores its internal state in this structure:

```c
struct simple_sysfs_data {
    int value;
    bool enable;
    unsigned long counter;
    struct mutex lock;
};
```

Meaning:

| Field | Purpose |
|---|---|
| `value` | Integer value controlled by sysfs |
| `enable` | Boolean on/off state controlled by sysfs |
| `counter` | Counts how many sysfs write operations changed the state |
| `lock` | Protects `value`, `enable`, and `counter` |

The driver creates one global instance:

```c
static struct simple_sysfs_data g_data;
```

Because this example creates only one device, one global data structure is enough.

For a real multi-device driver, a better design is usually:

```text
one device instance
    -> one private data structure
```

---

## 8. Why a Mutex Is Used

Sysfs files can be accessed by multiple user-space processes at the same time.

For example, two terminals may run:

```bash
echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
```

and:

```bash
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
```

at nearly the same time.

The driver uses:

```c
mutex_lock(&data->lock);
mutex_unlock(&data->lock);
```

to protect shared state:

```text
value
enable
counter
```

This avoids race conditions.

---

## 9. `dev_set_drvdata()` and `dev_get_drvdata()`

The driver calls:

```c
dev_set_drvdata(simple_sysfs_device, &g_data);
```

This attaches the driver's private data to the device object.

Later, sysfs callbacks can get the same data back:

```c
struct simple_sysfs_data *data = dev_get_drvdata(dev);
```

This is useful because sysfs callback functions receive a `struct device *dev`.

The callback can use that `dev` pointer to find the private driver data.

Conceptually:

```text
device object
    |
    +--> driver private data
             |
             +-- value
             +-- enable
             +-- counter
             +-- mutex
```

---

## 10. Build Requirements

You need:

- Linux kernel headers for the running kernel
- `make`
- `gcc`
- root permission for loading and unloading kernel modules

On Raspberry Pi OS, the kernel build directory is usually:

```text
/lib/modules/$(uname -r)/build
```

You can check it with:

```bash
ls /lib/modules/$(uname -r)/build
```

---

## 11. Build the Driver

Run:

```bash
make
```

or:

```bash
make module
```

If the build succeeds, you should see:

```text
simple_sysfs_drv.ko
```

This `.ko` file is the loadable kernel module.

---

## 12. Load the Driver

Run:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_sysfs_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_sysfs: module loaded
simple_sysfs: created /dev/simple_sysfs
simple_sysfs: sysfs path /sys/class/simple_sysfs_class/simple_sysfs/
```

Check the device node:

```bash
ls -l /dev/simple_sysfs
```

Check the sysfs directory:

```bash
ls -l /sys/class/simple_sysfs_class/simple_sysfs/
```

You should see files similar to:

```text
value
enable
counter
reset
```

---

## 13. Run the Basic Test

Run:

```bash
make test
```

This test does the following:

1. Reads the initial `value`
2. Writes `123` to `value`
3. Reads `value` again
4. Reads the initial `enable`
5. Writes `1` to `enable`
6. Reads `enable` again
7. Reads `counter`
8. Writes `1` to `reset`
9. Reads `value` after reset
10. Reads `enable` after reset
11. Reads `counter` after reset

---

## 14. Manual Test Commands

### 14.1 Read Initial State

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/value
cat /sys/class/simple_sysfs_class/simple_sysfs/enable
cat /sys/class/simple_sysfs_class/simple_sysfs/counter
```

Expected default state:

```text
value   = 0
enable  = 0
counter = 0
```

---

### 14.2 Set Value

```bash
echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
cat /sys/class/simple_sysfs_class/simple_sysfs/value
```

Expected result:

```text
123
```

---

### 14.3 Enable the Driver State

```bash
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
cat /sys/class/simple_sysfs_class/simple_sysfs/enable
```

Expected result:

```text
1
```

---

### 14.4 Check Counter

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/counter
```

The counter should increase after writes to:

```text
value
enable
reset
```

---

### 14.5 Trigger Reset

```bash
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
```

Then check:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/value
cat /sys/class/simple_sysfs_class/simple_sysfs/enable
cat /sys/class/simple_sysfs_class/simple_sysfs/counter
```

Expected result:

```text
value   = 0
enable  = 0
counter increased by 1
```

---

## 15. Watch Kernel Logs

Run:

```bash
make log
```

Equivalent manual command:

```bash
sudo dmesg -w
```

In another terminal, write sysfs values:

```bash
echo 456 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
```

You should see logs similar to:

```text
simple_sysfs: value set to 456
simple_sysfs: enable set to 1
simple_sysfs: reset triggered
```

---

## 16. Test the `/dev` Node

This example focuses on sysfs.

The `/dev/simple_sysfs` node only implements:

```text
open()
release()
```

It does not implement:

```text
read()
write()
ioctl()
```

You can still test open and close behavior with:

```bash
cat /dev/simple_sysfs
```

Because `.read` is not implemented, this is not the main interface of the driver.

Use sysfs files for actual testing:

```bash
cat /sys/class/simple_sysfs_class/simple_sysfs/value
echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
```

---

## 17. Unload the Driver

Run:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_sysfs_drv
```

Check the log:

```bash
dmesg | tail
```

Expected message:

```text
simple_sysfs: module unloaded
```

After unload, these paths should disappear:

```text
/dev/simple_sysfs
/sys/class/simple_sysfs_class/simple_sysfs/
```

---

## 18. Clean Build Output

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

## 19. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert `simple_sysfs_drv.ko` |
| `make unload` | Remove `simple_sysfs_drv` |
| `make test` | Run a basic sysfs test |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove build outputs |

---

## 20. Expected Learning Flow

A suggested study order:

1. Build the module

   ```bash
   make
   ```

2. Load the module

   ```bash
   make load
   ```

3. Check created files

   ```bash
   ls -l /dev/simple_sysfs
   ls -l /sys/class/simple_sysfs_class/simple_sysfs/
   ```

4. Read the initial state

   ```bash
   cat /sys/class/simple_sysfs_class/simple_sysfs/value
   cat /sys/class/simple_sysfs_class/simple_sysfs/enable
   cat /sys/class/simple_sysfs_class/simple_sysfs/counter
   ```

5. Modify state

   ```bash
   echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
   echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
   ```

6. Read state again

   ```bash
   cat /sys/class/simple_sysfs_class/simple_sysfs/value
   cat /sys/class/simple_sysfs_class/simple_sysfs/enable
   cat /sys/class/simple_sysfs_class/simple_sysfs/counter
   ```

7. Trigger reset

   ```bash
   echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
   ```

8. Unload the module

   ```bash
   make unload
   ```

9. Clean build files

   ```bash
   make clean
   ```

---

## 21. Sysfs Callback Mapping

| User Command | Kernel Callback |
|---|---|
| `cat value` | `value_show()` |
| `echo 123 > value` | `value_store()` |
| `cat enable` | `enable_show()` |
| `echo 1 > enable` | `enable_store()` |
| `cat counter` | `counter_show()` |
| `echo 1 > reset` | `reset_store()` |

The following macros create these attributes:

```c
static DEVICE_ATTR_RW(value);
static DEVICE_ATTR_RW(enable);
static DEVICE_ATTR_RO(counter);
static DEVICE_ATTR_WO(reset);
```

Meaning:

| Macro | Meaning |
|---|---|
| `DEVICE_ATTR_RW(name)` | Create read/write sysfs attribute |
| `DEVICE_ATTR_RO(name)` | Create read-only sysfs attribute |
| `DEVICE_ATTR_WO(name)` | Create write-only sysfs attribute |

---

## 22. Init Flow

When the module is loaded, `simple_sysfs_init()` runs.

The init flow is:

```text
simple_sysfs_init()
    |
    |-- initialize g_data
    |-- mutex_init()
    |-- alloc_chrdev_region()
    |-- cdev_init()
    |-- cdev_add()
    |-- class_create()
    |-- device_create()
    |-- dev_set_drvdata()
    |-- device_create_file(value)
    |-- device_create_file(enable)
    |-- device_create_file(counter)
    |-- device_create_file(reset)
    |
    '-- module loaded
```

---

## 23. Exit Flow

When the module is removed, `simple_sysfs_exit()` runs.

The cleanup flow is:

```text
simple_sysfs_exit()
    |
    |-- device_remove_file(reset)
    |-- device_remove_file(counter)
    |-- device_remove_file(enable)
    |-- device_remove_file(value)
    |-- device_destroy()
    |-- class_destroy()
    |-- cdev_del()
    |-- unregister_chrdev_region()
    |
    '-- module unloaded
```

The cleanup order is important.

In general, Linux drivers should release resources in the reverse order of initialization.

---

## 24. Common Problems

### 24.1 `make` fails because kernel headers are missing

Error example:

```text
No such file or directory: /lib/modules/.../build
```

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If the directory does not exist, install the correct kernel headers for your system.

---

### 24.2 `insmod` fails

Check kernel logs:

```bash
dmesg | tail
```

Possible reasons:

- The module was built for a different kernel version
- The module is already loaded
- The device/class/sysfs creation failed

Check whether the module is already loaded:

```bash
lsmod | grep simple_sysfs
```

---

### 24.3 `/dev/simple_sysfs` does not appear

Check logs:

```bash
dmesg | tail
```

Check class directory:

```bash
ls -l /sys/class/simple_sysfs_class/
```

If `device_create()` succeeded, udev usually creates the `/dev` node automatically.

---

### 24.4 sysfs files do not appear

Check:

```bash
ls -l /sys/class/simple_sysfs_class/simple_sysfs/
```

If the directory exists but the files do not, check whether `device_create_file()` failed:

```bash
dmesg | tail
```

---

### 24.5 Permission denied when writing sysfs

This command may fail:

```bash
sudo echo 123 > /sys/class/simple_sysfs_class/simple_sysfs/value
```

Reason:

Only `echo` runs as root, but shell redirection `>` is still handled by the current shell.

Use this instead:

```bash
echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
```

---

## 26. Key Takeaways

- `/dev/simple_sysfs` is the character device node.
- `/sys/class/simple_sysfs_class/simple_sysfs/` is the sysfs device directory.
- `value` is a read/write integer attribute.
- `enable` is a read/write boolean attribute.
- `counter` is a read-only status attribute.
- `reset` is a write-only action attribute.
- `cat` on a sysfs file calls the driver's `show()` function.
- `echo` to a sysfs file calls the driver's `store()` function.
- `sysfs_emit()` is used to format sysfs output.
- `kstrtoint()` and `kstrtobool()` are used to parse user input.
- `mutex` protects shared driver state.
- `dev_set_drvdata()` and `dev_get_drvdata()` connect the sysfs device object with driver private data.
- Cleanup should remove sysfs files before destroying the device.
