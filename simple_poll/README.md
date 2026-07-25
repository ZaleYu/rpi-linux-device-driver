# Simple Poll Character Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to create a simple Linux character device that supports:

```c
poll()
```

After the driver is loaded, it creates this device node:

```text
/dev/simple_poll
```

A user-space application can call `poll()` on this device and sleep until the driver has data available for reading.

The project also includes a user-space poll test application:

```text
test_poll_app.c
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand how a Linux character driver can notify user space when data becomes available.

Without `poll()`, user space may do something like this:

```c
while (1) {
    ret = read(fd, buf, sizeof(buf));
    if (ret > 0)
        handle_data(buf);

    sleep(1);
}
```

This is inefficient because the application keeps checking the device repeatedly.

With `poll()`, user space can do this instead:

```c
poll()
    |
    | wait until the driver reports an event
    v
read()
```

The application sleeps while there is no data.
When another process writes data to the driver, the driver wakes up the polling application.

---

## 2. What This Driver Demonstrates

This driver demonstrates:

- How to create a character device
- How to create `/dev/simple_poll`
- How to implement `.read()`
- How to implement `.write()`
- How to implement `.poll()`
- How to use `poll_wait()`
- How to use a wait queue
- How to wake up polling user-space applications with `wake_up_interruptible()`
- How `poll()` tells user space that a device is readable
- How `read()` consumes the available data
- How a user-space app uses `struct pollfd`
- How `POLLIN` in user space maps to `EPOLLIN | EPOLLRDNORM` in the kernel driver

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

This makes it a good learning example before moving to real event-based drivers such as button, UART, sensor, or interrupt-driven drivers.

---

## 4. Project Files

```text
simple_poll_driver/
├── simple_poll_drv.c
├── test_poll_app.c
├── Makefile
├── README.md
└── docs/
    └── poll_flow.png
```

| File | Description |
|---|---|
| `simple_poll_drv.c` | Linux kernel character driver with `.poll()` support |
| `test_poll_app.c` | User-space application that waits with `poll()` |
| `Makefile` | Builds the kernel module and user-space test app |
| `README.md` | This document |
| `docs/poll_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_poll_drv.ko
test_poll_app
```

| File | Description |
|---|---|
| `simple_poll_drv.ko` | Loadable Linux kernel module |
| `test_poll_app` | User-space executable used to test `poll()` |

---

## 6. High-Level Poll Flow

The basic flow is:

```text
Terminal 1
    |
    | sudo ./test_poll_app
    v
open("/dev/simple_poll")
    |
    v
poll()
    |
    | no data yet
    v
sleep in kernel poll framework


Terminal 2
    |
    | echo "hello poll" | sudo tee /dev/simple_poll
    v
driver .write()
    |
    | copy_from_user()
    | data_available = true
    | wake_up_interruptible()
    v
wake up Terminal 1


Terminal 1
    |
    | poll() returns with POLLIN
    v
read()
    |
    | driver .read()
    | copy_to_user()
    | data_available = false
    v
print received data
```

Key idea:

```text
poll() does not read data.
poll() only waits until data is ready.
read() actually gets the data.
```

![Poll Flow](docs/poll_flow.png)

---

## 7. Driver Internal State

The driver uses these global variables:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
static size_t data_len;
static bool data_available;
static DEFINE_MUTEX(buffer_lock);
static DECLARE_WAIT_QUEUE_HEAD(poll_queue);
```

Meaning:

| Variable | Purpose |
|---|---|
| `kernel_buffer` | Stores the latest message written by user space |
| `data_len` | Number of valid bytes in `kernel_buffer` |
| `data_available` | Indicates whether `read()` can return data |
| `buffer_lock` | Protects shared driver state |
| `poll_queue` | Wait queue used by `poll()` |

The buffer size is:

```c
#define DRIVER_BUFFER_SIZE 256
```

This example uses one fixed-size buffer to keep the poll mechanism easy to understand.

---

## 8. Device Node

After the driver is loaded, this device node should exist:

```text
/dev/simple_poll
```

Check it with:

```bash
ls -l /dev/simple_poll
```

The driver creates it using the normal character device flow:

```text
alloc_chrdev_region()
cdev_init()
cdev_add()
class_create()
device_create()
```

---

## 9. Important Concept: Wait Queue

A wait queue is a kernel object used to manage tasks waiting for a condition.

In this driver, the condition is:

```text
data_available == true
```

The wait queue is declared with:

```c
static DECLARE_WAIT_QUEUE_HEAD(poll_queue);
```

When user space calls `poll()`, the driver's `.poll()` function calls:

```c
poll_wait(file, &poll_queue, wait);
```

This connects the current polling process to the driver's wait queue.

Later, when data is written, the driver calls:

```c
wake_up_interruptible(&poll_queue);
```

This wakes up processes waiting on that queue.

---

## 10. Important Concept: `.poll()` Does Not Sleep by Itself

A common beginner misunderstanding is:

```text
poll_wait() sleeps immediately.
```

That is not exactly correct.

`poll_wait()` registers the wait queue with the poll framework.

The poll system call framework decides whether the process should sleep based on the event mask returned by the driver's `.poll()` function.

The driver's `.poll()` function does two important things:

1. Register the wait queue:

   ```c
   poll_wait(file, &poll_queue, wait);
   ```

2. Return the current event mask:

   ```c
   if (data_available)
       mask |= EPOLLIN | EPOLLRDNORM;
   ```

If no readable event is ready, the poll framework can put the user process to sleep.

---

## 11. `.poll()` Flow in the Driver

When user space runs:

```c
poll(&pfd, 1, -1);
```

the driver executes:

```text
simple_poll_poll()
    |
    |-- poll_wait(file, &poll_queue, wait)
    |
    |-- lock buffer_lock
    |-- read data_available
    |-- unlock buffer_lock
    |
    |-- if data_available == true:
    |       return EPOLLIN | EPOLLRDNORM | EPOLLOUT | EPOLLWRNORM
    |
    |-- else:
            return EPOLLOUT | EPOLLWRNORM
```

In this example, the device is always writable, so `.poll()` always returns:

```text
EPOLLOUT | EPOLLWRNORM
```

When data is available, it also returns:

```text
EPOLLIN | EPOLLRDNORM
```

The test application mainly checks for:

```c
POLLIN
```

---

## 12. `.write()` Flow in the Driver

When another process writes data:

```bash
echo "hello poll" | sudo tee /dev/simple_poll
```

the driver executes:

```text
simple_poll_write()
    |
    |-- copy_from_user() into temp_buffer
    |
    |-- lock buffer_lock
    |-- copy temp_buffer into kernel_buffer
    |-- data_len = bytes_to_write
    |-- data_available = true
    |-- unlock buffer_lock
    |
    |-- wake_up_interruptible(&poll_queue)
```

Key point:

```text
write() makes data available and wakes up poll waiters.
```

The important wake-up API is:

```c
wake_up_interruptible(&poll_queue);
```

It is safe to call this even if no process is currently waiting.

---

## 13. `.read()` Flow in the Driver

After `poll()` returns, the application calls:

```c
read(fd, read_buffer, READ_BUFFER_SIZE);
```

The driver executes:

```text
simple_poll_read()
    |
    |-- lock buffer_lock
    |
    |-- if data_available == false:
    |       unlock
    |       return 0
    |
    |-- copy_to_user()
    |-- data_available = false
    |-- data_len = 0
    |-- clear kernel_buffer
    |
    |-- unlock buffer_lock
    |
    '-- return bytes_to_read
```

This example behaves like a simple message buffer:

```text
write() creates one message.
read() consumes one message.
```

After a successful read, the next `poll()` will wait for another write.

---

## 14. User-Space Test App Flow

The test app does this:

```text
open("/dev/simple_poll")
    |
    v
set pfd.fd = fd
set pfd.events = POLLIN
    |
    v
poll(&pfd, 1, -1)
    |
    | wait forever until data is available
    v
if pfd.revents has POLLIN:
    read(fd, buffer, size)
    print data
    |
    v
close(fd)
```

The timeout value is:

```c
-1
```

This means:

```text
wait forever until an event happens or a signal interrupts the process
```

---

## 15. Build Requirements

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

## 16. Build

Build both the kernel module and user-space poll test application:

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
simple_poll_drv.ko
test_poll_app
```

---

## 17. Load the Driver

Load the kernel module:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_poll_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_poll: module loaded
simple_poll: created /dev/simple_poll
simple_poll: major=<major> minor=0
```

Check the device node:

```bash
ls -l /dev/simple_poll
```

---

## 18. Test Method

This driver is best tested with two terminals.

### Terminal 1: Run the poll app

```bash
make test
```

Equivalent manual command:

```bash
sudo ./test_poll_app
```

Expected output:

```text
Waiting for data from /dev/simple_poll ...
Open another terminal and run:
  echo "hello poll" | sudo tee /dev/simple_poll
```

At this point, Terminal 1 is waiting inside `poll()`.

---

### Terminal 2: Write data to the driver

```bash
echo "hello poll" | sudo tee /dev/simple_poll
```

This enters the driver's `.write()` function.

The driver copies the message into `kernel_buffer`, sets `data_available = true`, and calls:

```c
wake_up_interruptible(&poll_queue);
```

---

### Terminal 1: Poll wakes up

Terminal 1 should print something similar to:

```text
poll returned, revents=0x1
Read 11 bytes: hello poll
```

The exact byte count may include the newline from `echo`.

---

## 19. Print Test Instructions

You can print the recommended test method with:

```bash
make test-info
```

This target only prints instructions.
It does not access the driver.

---

## 20. Manual Shell Test Without the App

You can also test manually.

First, write data:

```bash
echo "manual test" | sudo tee /dev/simple_poll
```

Then read it:

```bash
cat /dev/simple_poll
```

However, this does not demonstrate blocking `poll()` behavior.

The real poll behavior is best observed with:

```bash
sudo ./test_poll_app
```

running before data is written.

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
```

Then open a second terminal and write:

```bash
echo "hello poll" | sudo tee /dev/simple_poll
```

Expected kernel log messages include:

```text
simple_poll: module loaded
simple_poll: created /dev/simple_poll
simple_poll: device opened
simple_poll: poll called, mask=...
simple_poll: wrote <N> bytes, wake up poll waiters
simple_poll: poll called, mask=...
simple_poll: read <N> bytes, data consumed
simple_poll: device closed
```

---

## 22. Unload the Driver

Unload the kernel module:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_poll_drv
```

Check log:

```bash
dmesg | tail
```

Expected message:

```text
simple_poll: module unloaded
```

After unloading, this path should disappear:

```text
/dev/simple_poll
```

Check:

```bash
ls -l /dev/simple_poll
```

---

## 23. Clean Build Output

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
test_poll_app
```

---

## 24. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build both the kernel module and user-space poll test app |
| `make module` | Build only the kernel module |
| `make app` | Build only the user-space poll test app |
| `make load` | Insert `simple_poll_drv.ko` |
| `make unload` | Remove `simple_poll_drv` |
| `make test-info` | Print the two-terminal test instructions |
| `make test` | Run `test_poll_app` with `sudo`; this may block until data is written |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 25. Important APIs

### `poll()`

User-space API used to wait for events on one or more file descriptors.

In the test app:

```c
poll(&pfd, 1, -1);
```

Meaning:

```text
wait forever until fd has an event
```

---

### `struct pollfd`

User-space structure used by `poll()`:

```c
struct pollfd pfd;

pfd.fd = fd;
pfd.events = POLLIN;
pfd.revents = 0;
```

| Field | Meaning |
|---|---|
| `fd` | File descriptor to monitor |
| `events` | Events user space is interested in |
| `revents` | Events that actually happened |

---

### `.poll`

Kernel driver callback:

```c
.poll = simple_poll_poll,
```

The kernel calls this when user space calls `poll()`, `select()`, or `epoll_wait()`.

---

### `poll_wait()`

Used inside the driver's `.poll()` function:

```c
poll_wait(file, &poll_queue, wait);
```

This registers the wait queue with the poll framework.

---

### `wake_up_interruptible()`

Used when the driver has new data:

```c
wake_up_interruptible(&poll_queue);
```

This wakes up processes waiting on the wait queue.

---

### `EPOLLIN | EPOLLRDNORM`

Returned by the driver when data is available for reading:

```c
mask |= EPOLLIN | EPOLLRDNORM;
```

This corresponds to `POLLIN` in user space.

---

### `EPOLLOUT | EPOLLWRNORM`

Returned by the driver when the device is writable:

```c
mask |= EPOLLOUT | EPOLLWRNORM;
```

This example always reports the device as writable.

---

## 26. File Operations

The driver registers:

```c
static const struct file_operations simple_poll_fops = {
    .owner   = THIS_MODULE,
    .open    = simple_poll_open,
    .release = simple_poll_release,
    .read    = simple_poll_read,
    .write   = simple_poll_write,
    .poll    = simple_poll_poll,
};
```

Mapping:

| User-space operation | Driver callback |
|---|---|
| `open("/dev/simple_poll")` | `simple_poll_open()` |
| `read(fd, ...)` | `simple_poll_read()` |
| `write(fd, ...)` | `simple_poll_write()` |
| `poll(&pfd, ...)` | `simple_poll_poll()` |
| `close(fd)` | `simple_poll_release()` |

---

## 27. Init and Exit Flow

### Init Flow

```text
simple_poll_init()
    |
    |-- clear kernel_buffer
    |-- data_len = 0
    |-- data_available = false
    |-- alloc_chrdev_region()
    |-- cdev_init()
    |-- cdev_add()
    |-- class_create()
    |-- device_create()
    |
    '-- /dev/simple_poll is created
```

### Exit Flow

```text
simple_poll_exit()
    |
    |-- device_destroy()
    |-- class_destroy()
    |-- cdev_del()
    |-- unregister_chrdev_region()
    |
    '-- /dev/simple_poll is removed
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
- The driver failed during init

Check whether it is already loaded:

```bash
lsmod | grep simple_poll
```

---

### 28.3 `/dev/simple_poll` does not appear

Check:

```bash
dmesg | tail
ls -l /sys/class/simple_poll_class/
```

If `device_create()` succeeded, udev usually creates `/dev/simple_poll`.

---

### 28.4 `make test` seems to hang

This is expected.

`make test` runs:

```bash
sudo ./test_poll_app
```

The app waits inside:

```c
poll(&pfd, 1, -1);
```

The timeout is `-1`, which means wait forever.

Open another terminal and write data:

```bash
echo "hello poll" | sudo tee /dev/simple_poll
```

Then the poll app should wake up.

---

### 28.5 `poll()` returns but `POLLIN` is not set

The driver always reports writable events:

```text
EPOLLOUT | EPOLLWRNORM
```

The test app checks for:

```c
POLLIN
```

Make sure data was written to the device so the driver can return:

```text
EPOLLIN | EPOLLRDNORM
```

---

### 28.6 `cat /dev/simple_poll` prints nothing

Possible reasons:

1. No data has been written yet.
2. The previous read already consumed the data.

This driver uses a message-like behavior:

```text
write() creates one message.
read() consumes one message.
```

Try:

```bash
echo "hello" | sudo tee /dev/simple_poll
cat /dev/simple_poll
```

---

## 30. Recommended Study Flow

A recommended beginner flow:

```bash
make
make load
ls -l /dev/simple_poll
make test-info
make test
```

When `make test` is waiting, open another terminal:

```bash
echo "hello poll" | sudo tee /dev/simple_poll
```

Then unload and clean:

```bash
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

- `poll()` lets user space wait for driver events efficiently.
- `.poll()` does not read data.
- `.poll()` reports whether the fd is currently readable or writable.
- `poll_wait()` connects the polling process to a driver wait queue.
- `wake_up_interruptible()` wakes processes waiting on that queue.
- `POLLIN` in user space corresponds to `EPOLLIN | EPOLLRDNORM` in the kernel driver.
- In this example, `write()` makes data available and wakes poll waiters.
- `read()` consumes the data and clears `data_available`.
- This driver is software-only and is a good step before learning interrupt-driven event drivers.
