# Simple `file->private_data` Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to use:

```c
file->private_data
```

to store **per-open context** in a Linux device driver.

The driver uses the Linux **misc device** framework and creates this device node:

```text
/dev/simple_private
```

The project also includes a user-space test application:

```text
test_private_app.c
```

The test application opens `/dev/simple_private` twice, writes different messages to each file descriptor, and verifies that each file descriptor has its own independent private data.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand one very important Linux driver concept:

```text
Each open file descriptor can have its own driver context.
```

In Linux, when user space opens a device file, the kernel creates a `struct file` object for that open instance.

Inside `struct file`, there is a field:

```c
void *private_data;
```

A driver can use this field to store private data for that specific opened file descriptor.

This is useful when each user-space open needs its own state, such as:

- private buffer
- read offset
- command state
- session state
- per-open statistics
- per-client configuration

---

## 2. What This Driver Demonstrates

This driver demonstrates:

- How to create a misc device
- How to create `/dev/simple_private`
- How `open()` allocates per-open context
- How `file->private_data` stores that context
- How `read()` gets context from `file->private_data`
- How `write()` gets context from `file->private_data`
- How `release()` frees the context
- Why each file descriptor can have independent driver state
- Why shell `echo` and `cat` are not enough to test `file->private_data`
- How a user-space C app can keep file descriptors open and test per-open data correctly

---

## 3. What This Driver Does Not Need

This is a software-only driver.

It does not need:

- GPIO
- I2C
- SPI
- interrupt
- Device Tree
- Device Tree overlay
- platform driver
- real hardware

This makes it a good learning example before moving to more complex drivers.

---

## 4. Project Files

```text
simple_private_driver/
├── simple_private_drv.c
├── test_private_app.c
├── Makefile
├── README.md
└── docs/
    └── private_data_flow.png
```

| File | Description |
|---|---|
| `simple_private_drv.c` | Kernel driver using misc device and `file->private_data` |
| `test_private_app.c` | User-space test application |
| `Makefile` | Builds the kernel module and user-space test app |
| `README.md` | This document |
| `docs/private_data_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_private_drv.ko
test_private_app
```

| File | Description |
|---|---|
| `simple_private_drv.ko` | Loadable Linux kernel module |
| `test_private_app` | User-space executable used to test `/dev/simple_private` |

---

## 6. What Is `file->private_data`?

Every time user space opens a device, the kernel creates a `struct file`.

For example:

```c
fd = open("/dev/simple_private", O_RDWR);
```

Inside the kernel, this open operation has its own `struct file`.

That `struct file` contains:

```c
void *private_data;
```

The driver can store a pointer there.

In this driver:

```text
open()
    |
    |-- kzalloc(struct simple_private_ctx)
    |
    |-- file->private_data = ctx
```

Then later:

```text
read()
    |
    |-- ctx = file->private_data
    |
    |-- read from ctx->buffer
```

and:

```text
write()
    |
    |-- ctx = file->private_data
    |
    |-- write into ctx->buffer
```

Finally:

```text
release()
    |
    |-- ctx = file->private_data
    |
    |-- kfree(ctx)
    |
    |-- file->private_data = NULL
```

![Private Data Flow](docs/private_data_flow.png)

---

## 7. Why `file->private_data` Is Useful

Without `file->private_data`, a simple driver may use one global buffer:

```c
static char global_buffer[256];
```

That means all processes share the same buffer.

With `file->private_data`, each open file descriptor can have its own buffer:

```text
fd1 -> ctx1 -> buffer
fd2 -> ctx2 -> buffer
fd3 -> ctx3 -> buffer
```

This is useful when different user-space clients should not overwrite each other's state.

Example:

```text
Process A opens /dev/simple_private
    -> gets ctx1

Process B opens /dev/simple_private
    -> gets ctx2
```

If Process A writes data, it updates only `ctx1`.

If Process B writes data, it updates only `ctx2`.

---

## 8. Driver Private Context

The driver defines this per-open context:

```c
struct simple_private_ctx {
    u64 open_id;
    char buffer[PRIVATE_BUFFER_SIZE];
    size_t data_len;
    unsigned int read_count;
    unsigned int write_count;
    struct mutex lock;
};
```

Meaning:

| Field | Purpose |
|---|---|
| `open_id` | Unique ID for each open instance |
| `buffer` | Private buffer for this file descriptor |
| `data_len` | Number of valid bytes in this context buffer |
| `read_count` | Number of reads on this file descriptor |
| `write_count` | Number of writes on this file descriptor |
| `lock` | Protects this context from concurrent access |

The buffer size is:

```c
#define PRIVATE_BUFFER_SIZE 256
```

Each open gets its own `struct simple_private_ctx`.

---

## 9. Driver Flow

### 9.1 Open Flow

When user space runs:

```c
fd = open("/dev/simple_private", O_RDWR);
```

the driver executes:

```text
simple_private_open()
    |
    |-- kzalloc(sizeof(*ctx), GFP_KERNEL)
    |-- mutex_init(&ctx->lock)
    |-- generate open_id
    |-- initialize ctx fields
    |-- file->private_data = ctx
    |-- active_open_count++
```

Key point:

```c
file->private_data = ctx;
```

This connects the opened file descriptor with its own private context.

---

### 9.2 Write Flow

When user space runs:

```c
write(fd, message, strlen(message));
```

the driver executes:

```text
simple_private_write()
    |
    |-- ctx = file->private_data
    |-- lock ctx->lock
    |-- clear ctx->buffer
    |-- copy_from_user(ctx->buffer, user_buffer, bytes_to_write)
    |-- ctx->data_len = bytes_to_write
    |-- *ppos = 0
    |-- ctx->write_count++
    |-- unlock ctx->lock
```

Key point:

```text
The data is written into this fd's private buffer.
```

It is not written into a global shared buffer.

---

### 9.3 Read Flow

When user space runs:

```c
read(fd, read_buffer, sizeof(read_buffer));
```

the driver executes:

```text
simple_private_read()
    |
    |-- ctx = file->private_data
    |-- lock ctx->lock
    |-- check *ppos
    |-- copy_to_user(user_buffer, ctx->buffer + *ppos, bytes_to_read)
    |-- *ppos += bytes_to_read
    |-- ctx->read_count++
    |-- unlock ctx->lock
```

Key point:

```text
The data is read from this fd's private buffer.
```

---

### 9.4 Release Flow

When user space runs:

```c
close(fd);
```

the driver executes:

```text
simple_private_release()
    |
    |-- ctx = file->private_data
    |-- print read_count and write_count
    |-- kfree(ctx)
    |-- file->private_data = NULL
    |-- active_open_count--
```

Important pairing:

```text
open()    -> kzalloc()
release() -> kfree()
```

If the driver forgets `kfree(ctx)`, it leaks kernel memory.

---

## 10. Misc Device

This driver uses the misc device framework.

The driver defines:

```c
static struct miscdevice simple_private_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name  = DEVICE_NAME,
    .fops  = &simple_private_fops,
    .mode  = 0666,
};
```

Then it registers the device:

```c
misc_register(&simple_private_device);
```

After registration succeeds, the driver creates:

```text
/dev/simple_private
```

Why use misc device?

For a beginner example, misc device is simpler than manually using:

```text
alloc_chrdev_region()
cdev_init()
cdev_add()
class_create()
device_create()
```

The main topic here is not character device registration.

The main topic is:

```text
file->private_data
```

---

## 11. File Operations

The driver implements:

```c
static const struct file_operations simple_private_fops = {
    .owner   = THIS_MODULE,
    .open    = simple_private_open,
    .read    = simple_private_read,
    .write   = simple_private_write,
    .release = simple_private_release,
};
```

Mapping:

| User-space operation | Driver callback |
|---|---|
| `open("/dev/simple_private")` | `simple_private_open()` |
| `write(fd, ...)` | `simple_private_write()` |
| `read(fd, ...)` | `simple_private_read()` |
| `close(fd)` | `simple_private_release()` |

---

## 12. Why Shell `echo` and `cat` Are Not Enough

You may try:

```bash
echo "hello" > /dev/simple_private
cat /dev/simple_private
```

But this is not a good test for `file->private_data`.

Reason:

`echo` does this:

```text
open
write
close
```

When `close` happens, the driver's `release()` function frees that file's private context.

Then `cat` does this:

```text
open
read
close
```

This is a different open operation, so it gets a new private context.

Therefore, `cat` will not read the private buffer created by the previous `echo`.

Correct test idea:

```text
open
write
read
close
```

using the same file descriptor.

That is why this project includes:

```text
test_private_app.c
```

---

## 13. User-Space Test App Behavior

The test app opens the same device twice:

```c
fd1 = open("/dev/simple_private", O_RDWR);
fd2 = open("/dev/simple_private", O_RDWR);
```

Inside the driver:

```text
fd1 -> ctx1
fd2 -> ctx2
```

Then the app writes different messages:

```text
fd1 writes "message for fd1"
fd2 writes "message for fd2"
```

Expected behavior:

```text
fd1 reads back "message for fd1"
fd2 reads back "message for fd2"
```

This proves that `file->private_data` is independent for each open.

---

## 14. Build Requirements

You need:

- Linux kernel headers for the running kernel
- `make`
- `gcc`

Check your kernel build directory:

```bash
ls /lib/modules/$(uname -r)/build
```

On Raspberry Pi OS, this directory should exist if kernel headers are installed.

---

## 15. Build

Build both the kernel module and the test application:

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
simple_private_drv.ko
test_private_app
```

---

## 16. Load the Driver

Load the kernel module:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_private_drv.ko
```

Check the kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_private: module loaded
simple_private: created /dev/simple_private
simple_private: misc minor=<minor>
```

Check the device node:

```bash
ls -l /dev/simple_private
```

Because the misc device mode is set to `0666`, the device is intended to be readable and writable by normal users for learning convenience.

---

## 17. Run the Test App

Run:

```bash
make test
```

Equivalent manual command:

```bash
./test_private_app
```

If your system still blocks access due to permissions, run:

```bash
sudo ./test_private_app
```

Expected output will be similar to:

```text
Opened two file descriptors:
  fd1 = 3
  fd2 = 4

fd1 wrote 15 bytes: "message for fd1"
fd2 wrote 15 bytes: "message for fd2"

fd1 read 15 bytes: "message for fd1"
fd2 read 15 bytes: "message for fd2"

fd1 second read read 0 bytes: ""
```

The second read from `fd1` returns `0` because the file position has reached EOF.

---

## 18. Watch Kernel Logs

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
simple_private: module loaded
simple_private: created /dev/simple_private
simple_private: open, open_id=1, active_open_count=1
simple_private: open, open_id=2, active_open_count=2
simple_private: write, open_id=1, bytes=15, write_count=1
simple_private: write, open_id=2, bytes=15, write_count=1
simple_private: read, open_id=1, bytes=15, read_count=1
simple_private: read, open_id=2, bytes=15, read_count=1
simple_private: release, open_id=2, read_count=1, write_count=1
simple_private: release, open_id=1, read_count=1, write_count=1
simple_private: module unloaded
```

The different `open_id` values help confirm that different file descriptors use different private contexts.

---

## 19. Unload the Driver

Unload the module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_private_drv
```

Check the log:

```bash
dmesg | tail
```

Expected message:

```text
simple_private: module unloaded
```

After unload, this device node should disappear:

```text
/dev/simple_private
```

---

## 20. Clean Build Output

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
test_private_app
```

---

## 21. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build both kernel module and user-space app |
| `make module` | Build only the kernel module |
| `make app` | Build only the user-space test app |
| `make load` | Insert `simple_private_drv.ko` |
| `make unload` | Remove `simple_private_drv` |
| `make test` | Run `test_private_app` |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove build outputs |

---

## 22. Important APIs

### `kzalloc()`

Allocates kernel memory and clears it to zero.

Used in `open()`:

```c
ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
```

This creates one private context for this open instance.

---

### `kfree()`

Frees memory allocated by `kzalloc()`.

Used in `release()`:

```c
kfree(ctx);
```

---

### `file->private_data`

Stores a driver-defined pointer inside `struct file`.

Used in `open()`:

```c
file->private_data = ctx;
```

Used in `read()`, `write()`, and `release()`:

```c
struct simple_private_ctx *ctx = file->private_data;
```

---

### `copy_from_user()`

Copies data from user space into kernel memory.

Used in `write()`:

```c
copy_from_user(ctx->buffer, user_buffer, bytes_to_write);
```

---

### `copy_to_user()`

Copies data from kernel memory to user space.

Used in `read()`:

```c
copy_to_user(user_buffer, ctx->buffer + *ppos, bytes_to_read);
```

---

### `mutex_lock()` / `mutex_unlock()`

Protects the data inside one private context.

Even though the context is per-open, a single fd can still be used by multiple threads.

Therefore, this driver protects:

```text
ctx->buffer
ctx->data_len
ctx->read_count
ctx->write_count
```

with:

```c
mutex_lock(&ctx->lock);
mutex_unlock(&ctx->lock);
```

---

### `misc_register()`

Registers a misc device and creates `/dev/simple_private`.

```c
misc_register(&simple_private_device);
```

---

### `misc_deregister()`

Unregisters the misc device and removes `/dev/simple_private`.

```c
misc_deregister(&simple_private_device);
```

---

## 23. Init and Exit Flow

### Init Flow

```text
simple_private_init()
    |
    |-- atomic64_set(next_open_id, 0)
    |-- atomic64_set(active_open_count, 0)
    |-- misc_register()
    |
    '-- /dev/simple_private is created
```

### Per-Open Flow

```text
open("/dev/simple_private")
    |
    |-- kzalloc(ctx)
    |-- ctx->open_id = new id
    |-- file->private_data = ctx
```

### Per-FD Data Flow

```text
fd1
    |
    '-- file->private_data -> ctx1 -> buffer/read_count/write_count

fd2
    |
    '-- file->private_data -> ctx2 -> buffer/read_count/write_count
```

### Exit Flow

```text
simple_private_exit()
    |
    |-- misc_deregister()
    |
    '-- /dev/simple_private is removed
```

---

## 24. Common Problems

### 24.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If this directory does not exist, install the correct kernel headers for your running kernel.

---

### 24.2 `insmod` fails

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
lsmod | grep simple_private
```

---

### 24.3 `/dev/simple_private` does not appear

Check:

```bash
dmesg | tail
ls -l /dev/simple_private
```

If `misc_register()` succeeds, the misc framework should create the device node.

---

### 24.4 `echo` then `cat` does not show the same data

This is expected.

This command:

```bash
echo "hello" > /dev/simple_private
```

uses one open instance:

```text
open -> write -> close
```

The private context is freed at close.

This command:

```bash
cat /dev/simple_private
```

uses another open instance:

```text
open -> read -> close
```

It gets a new private context.

Use the C test app instead:

```bash
make test
```

---

### 24.5 `fd1 second read` returns 0 bytes

This is expected.

After the first read, `fd1`'s file position reaches the end of the buffer.

A second read returns:

```text
0
```

This means EOF.

---

## 26. Recommended Study Flow

A recommended beginner flow:

```bash
make
make load
ls -l /dev/simple_private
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

## 27. Key Takeaways

- `file->private_data` stores per-open driver context.
- Every `open()` gets a new `struct file`.
- Every `struct file` can point to a different private context.
- `fd1` and `fd2` can have different buffers even though both open the same device node.
- `open()` allocates the context with `kzalloc()`.
- `release()` frees the context with `kfree()`.
- `read()` and `write()` get the context from `file->private_data`.
- Shell `echo` and `cat` use different open instances, so they are not enough to test this concept.
- A C test app is the clearest way to keep file descriptors open and verify per-open state.
- A misc device is used here to reduce registration complexity and focus on `file->private_data`.
