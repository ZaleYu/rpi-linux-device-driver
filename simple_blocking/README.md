# Simple Blocking Read Driver

This project is a beginner-friendly Linux character driver example.

It demonstrates how a driver can put a user-space `read()` operation to sleep when no data is available, and wake it up after another process writes new data.

The driver creates:

```text
/dev/simple_blocking
```

It also creates a device class:

```text
/sys/class/simple_blocking_class/
```

This is a software-only driver. It does not control real hardware.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- How to create a basic Linux character device
- How `read()` can block when no data is available
- What a kernel wait queue is
- How `wait_event_interruptible()` puts a process to sleep
- How `wake_up_interruptible()` wakes blocked readers
- How blocking and non-blocking reads are different
- How `O_NONBLOCK` changes driver behavior
- How `copy_from_user()` moves data into the kernel
- How `copy_to_user()` moves data back to user space
- Why a mutex is needed to protect shared driver state
- Why a driver must not sleep while holding a mutex needed by the writer
- How one `write()` produces one message
- How one successful `read()` consumes that message
- How to register and remove a character device safely

This example focuses on synchronization and data flow rather than hardware access.

---

## 2. What Is a Blocking Read?

A blocking read means:

```text
User space calls read()
        |
        v
Driver checks for available data
        |
        +-- Data exists
        |       |
        |       v
        |   Return data immediately
        |
        '-- No data exists
                |
                v
            Put the process to sleep
                |
                v
        Wait until new data arrives
```

The sleeping process does not continuously consume CPU time.

It remains asleep until:

- The driver wakes it because data becomes available
- A signal interrupts the wait, such as `Ctrl+C`

Blocking reads are common in real drivers.

Examples include:

- UART receive drivers
- Input event drivers
- Sensor event drivers
- Button event drivers
- Pipes and terminal devices

---

## 3. Blocking Read Versus Non-Blocking Read

This driver supports both behaviors.

### Blocking mode

Normal open:

```c
open("/dev/simple_blocking", O_RDONLY);
```

If no data is available:

```text
read() sleeps and waits
```

### Non-blocking mode

Open with:

```c
open("/dev/simple_blocking", O_RDONLY | O_NONBLOCK);
```

If no data is available:

```text
read() returns -EAGAIN immediately
```

Comparison:

| Mode | No data available |
|---|---|
| Blocking | The process sleeps |
| Non-blocking | `read()` returns `-EAGAIN` |
| Blocking interrupted by signal | `read()` returns an interrupt error |

---

## 4. What This Driver Does

After the module is loaded:

1. The driver registers one character device.
2. The kernel dynamically allocates a major number.
3. The driver creates `/dev/simple_blocking`.
4. The internal buffer starts empty.
5. `data_available` starts as `false`.

When a process calls `read()`:

1. The driver locks `buffer_lock`.
2. It checks `data_available`.
3. If data exists, it copies the data to user space.
4. If no data exists, it releases the mutex.
5. In blocking mode, it sleeps on `read_queue`.
6. In non-blocking mode, it returns `-EAGAIN`.

When a process calls `write()`:

1. The driver copies user data into a temporary kernel buffer.
2. It locks `buffer_lock`.
3. It copies the message into `kernel_buffer`.
4. It updates `data_len`.
5. It sets `data_available = true`.
6. It unlocks `buffer_lock`.
7. It calls `wake_up_interruptible()`.
8. A blocked reader wakes up and checks the condition again.
9. The first successful reader consumes the message.

---

## 5. What This Driver Does Not Need

This example does not require:

- Raspberry Pi GPIO
- I2C
- SPI
- Interrupt handling
- Device Tree
- Device Tree overlay
- Platform driver
- Misc device
- Workqueue
- Timer
- Kernel thread
- Physical hardware

The main interfaces are:

```text
/dev/simple_blocking
/sys/class/simple_blocking_class/
dmesg
```

---

## 6. Project Files

Recommended project structure:

```text
simple_blocking_driver/
├── simple_blocking_drv.c
├── Makefile
├── README.md
└── docs/
    └── blocking_read_flow.png
```

| File | Description |
|---|---|
| `simple_blocking_drv.c` | Character driver with blocking and non-blocking read support |
| `Makefile` | Builds, loads, unloads, and cleans the kernel module |
| `README.md` | Beginner-friendly documentation |
| `docs/blocking_read_flow.png` | Driver architecture and blocking-read flow diagram |

---

## 7. Generated Files

After running:

```bash
make
```

the main generated module is:

```text
simple_blocking_drv.ko
```

This is the loadable Linux kernel module.

The build process may also generate files such as:

```text
simple_blocking_drv.o
simple_blocking_drv.mod
simple_blocking_drv.mod.c
Module.symvers
modules.order
```

These files are removed by:

```bash
make clean
```

---

## 8. Driver Architecture

The driver contains four main parts:

```text
User Space
    |
    | read() / write()
    v
Linux VFS
    |
    v
file_operations
    |
    +-- simple_blocking_open()
    +-- simple_blocking_read()
    +-- simple_blocking_write()
    '-- simple_blocking_release()
            |
            v
    Driver shared state
        - kernel_buffer
        - data_len
        - data_available
        - buffer_lock
        - read_queue
```

The complete blocking-read and wake-up flow is shown below:

![Blocking Read Flow](docs/blocking_read_flow.png)

The most important relationship is:

```text
read()
    |
    | no data
    v
wait_event_interruptible()
    |
    | process sleeps
    v
write()
    |
    | stores data
    v
wake_up_interruptible()
    |
    v
reader wakes and checks data_available again
```

---

## 9. Character Device Registration

The driver dynamically allocates one character-device number:

```c
alloc_chrdev_region(&dev_number, 0, 1, DEVICE_NAME);
```

The arguments mean:

| Argument | Meaning |
|---|---|
| `&dev_number` | Receives the allocated major and minor number |
| `0` | First minor number |
| `1` | Number of devices |
| `DEVICE_NAME` | Name shown in `/proc/devices` |

The driver then initializes and registers its `cdev`:

```c
cdev_init(&simple_blocking_cdev, &simple_blocking_fops);
cdev_add(&simple_blocking_cdev, dev_number, 1);
```

Conceptually:

```text
struct cdev
    |
    v
connects the device number to file_operations
```

---

## 10. Device Class and Device Node

The driver creates a class named:

```text
simple_blocking_class
```

The class normally appears at:

```text
/sys/class/simple_blocking_class/
```

The driver then calls:

```c
device_create(...)
```

With udev support, this normally creates:

```text
/dev/simple_blocking
```

The driver includes compatibility handling for the `class_create()` API:

```c
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    class_create(CLASS_NAME);
#else
    class_create(THIS_MODULE, CLASS_NAME);
#endif
```

This allows the example to build with older and newer kernel versions.

---

## 11. Important Internal State

The driver uses these shared variables:

```c
static char kernel_buffer[DRIVER_BUFFER_SIZE];
static size_t data_len;
static bool data_available;
static DEFINE_MUTEX(buffer_lock);
static DECLARE_WAIT_QUEUE_HEAD(read_queue);
```

Their roles are:

| Variable | Purpose |
|---|---|
| `kernel_buffer` | Stores the message written by user space |
| `data_len` | Number of valid bytes in the buffer |
| `data_available` | Indicates whether a message can be read |
| `buffer_lock` | Protects the shared buffer state |
| `read_queue` | Holds readers waiting for data |

The buffer size is:

```c
#define DRIVER_BUFFER_SIZE 256
```

The driver stores at most 256 bytes per message.

---

## 12. The Driver Data Model

This example uses a message-oriented design:

```text
one write() -> one message
one successful read() -> consumes that message
```

After a successful read:

```c
data_available = false;
data_len = 0;
```

The internal buffer is also cleared.

Important limitation:

```text
If the reader requests fewer bytes than the stored message,
the unread remainder is discarded.
```

Example:

```text
Stored message length: 100 bytes
read() count:          20 bytes
```

Result:

```text
20 bytes are returned.
The remaining 80 bytes are discarded.
```

This behavior is intentional to keep the example simple.

A production stream driver would usually use:

- A circular buffer
- A FIFO
- `kfifo`
- Per-open state
- Partial-read tracking

---

## 13. The Wait Queue

The wait queue is declared with:

```c
static DECLARE_WAIT_QUEUE_HEAD(read_queue);
```

A wait queue is not the data itself.

It is a kernel synchronization object that tracks processes waiting for a condition.

In this driver, the condition is:

```c
data_available == true
```

Conceptually:

```text
read_queue
    |
    +-- sleeping reader A
    +-- sleeping reader B
    '-- sleeping reader C
```

When the writer calls:

```c
wake_up_interruptible(&read_queue);
```

the waiting readers are allowed to run again.

Each reader must still recheck the condition.

---

## 14. Blocking Read Flow

User space starts a blocking read:

```bash
sudo dd if=/dev/simple_blocking bs=256 count=1 status=none
```

The driver enters:

```c
simple_blocking_read()
```

The main loop is:

```text
lock buffer_lock
    |
    v
is data_available true?
    |
    +-- yes -> keep lock and read the data
    |
    '-- no
         |
         v
       unlock buffer_lock
         |
         v
       is O_NONBLOCK set?
         |
         +-- yes -> return -EAGAIN
         |
         '-- no -> wait_event_interruptible()
```

The wait call is:

```c
wait_event_interruptible(
    read_queue,
    READ_ONCE(data_available)
);
```

The process sleeps until the condition becomes true or a signal interrupts it.

---

## 15. Why the Driver Uses a Loop

The read path uses:

```c
for (;;) {
    ...
}
```

It does not assume that waking up guarantees data is still available.

This matters when multiple readers are waiting.

Example:

```text
Reader A sleeps.
Reader B sleeps.
Writer writes one message.
Both readers wake up.
Reader A acquires the mutex first.
Reader A consumes the message.
Reader B acquires the mutex later.
Reader B finds no data.
Reader B must sleep again.
```

Therefore, the safe design is:

```text
wake up
    |
    v
lock
    |
    v
check condition again
```

A wake-up is a request to re-evaluate the condition, not permission to blindly consume data.

---

## 16. Why the Mutex Is Released Before Sleeping

The driver follows this order:

```c
mutex_unlock(&buffer_lock);

wait_event_interruptible(...);
```

It must not sleep while holding `buffer_lock`.

Otherwise:

```text
Reader holds buffer_lock
    |
    v
Reader sleeps waiting for data
    |
    v
Writer tries to lock buffer_lock
    |
    v
Writer cannot store data
    |
    v
Writer cannot wake reader
```

This creates a deadlock-like situation.

The correct rule is:

```text
Never sleep while holding a lock that the wake-up path needs.
```

---

## 17. `READ_ONCE()` and `WRITE_ONCE()`

The wait condition uses:

```c
READ_ONCE(data_available)
```

The writer updates the flag with:

```c
WRITE_ONCE(data_available, true)
```

These macros ensure that the compiler performs one explicit access to the shared variable.

They help prevent unsuitable compiler optimizations such as:

- Reusing an old cached value
- Merging accesses
- Removing an access
- Reloading the value unexpectedly

However:

```text
READ_ONCE() and WRITE_ONCE() are not locks.
```

They do not replace:

```c
mutex_lock()
mutex_unlock()
```

The mutex still protects the complete shared state:

```text
kernel_buffer
data_len
data_available
```

---

## 18. Non-Blocking Read Flow

A process can open the device with `O_NONBLOCK`.

The driver checks:

```c
if (file->f_flags & O_NONBLOCK)
    return -EAGAIN;
```

Flow:

```text
read()
    |
    v
no data available
    |
    v
O_NONBLOCK set?
    |
    +-- yes -> return -EAGAIN immediately
    |
    '-- no -> sleep on read_queue
```

This is useful for applications that must not stop and wait inside `read()`.

A user-space program can retry later or use `poll()` in a more advanced driver.

This driver does not implement `.poll`.

---

## 19. Write Flow

A write can be performed with:

```bash
echo "hello blocking read" | sudo tee /dev/simple_blocking
```

The driver enters:

```c
simple_blocking_write()
```

The flow is:

```text
copy_from_user()
    |
    v
temporary kernel buffer
    |
    v
lock buffer_lock
    |
    v
copy into kernel_buffer
    |
    v
update data_len
    |
    v
data_available = true
    |
    v
unlock buffer_lock
    |
    v
wake_up_interruptible()
```

The writer copies into a temporary buffer before acquiring the mutex.

This keeps the mutex holding time shorter.

---

## 20. Why Wake-Up Happens After Unlock

The driver uses this order:

```c
mutex_unlock(&buffer_lock);
wake_up_interruptible(&read_queue);
```

This is a good pattern because a reader that wakes up will immediately try to acquire `buffer_lock`.

If the writer woke readers before releasing the mutex, the readers would wake and then immediately block on the mutex.

The current order reduces unnecessary contention:

```text
finish updating state
    |
    v
unlock
    |
    v
wake readers
```

---

## 21. User-to-Kernel Data Copy

The write path uses:

```c
copy_from_user(temp_buffer, user_buffer, bytes_to_write);
```

Flow:

```text
user-space buffer
    |
    v
copy_from_user()
    |
    v
kernel temporary buffer
    |
    v
kernel_buffer
```

The kernel must not directly dereference a user-space pointer.

Incorrect:

```c
memcpy(temp_buffer, user_buffer, bytes_to_write);
```

Correct:

```c
copy_from_user(temp_buffer, user_buffer, bytes_to_write);
```

If the copy fails, the driver returns:

```text
-EFAULT
```

---

## 22. Kernel-to-User Data Copy

The read path uses:

```c
copy_to_user(user_buffer, kernel_buffer, bytes_to_read);
```

Flow:

```text
kernel_buffer
    |
    v
copy_to_user()
    |
    v
user-space buffer
```

If the user-space destination is invalid, the driver returns:

```text
-EFAULT
```

The message is consumed only after a successful copy.

---

## 23. `file_operations`

The driver connects VFS operations to driver functions through:

```c
static const struct file_operations simple_blocking_fops = {
    .owner   = THIS_MODULE,
    .open    = simple_blocking_open,
    .release = simple_blocking_release,
    .read    = simple_blocking_read,
    .write   = simple_blocking_write,
};
```

Mapping:

| User-space operation | Driver callback |
|---|---|
| `open()` | `simple_blocking_open()` |
| `read()` | `simple_blocking_read()` |
| `write()` | `simple_blocking_write()` |
| `close()` | `simple_blocking_release()` |

---

## 24. Module Initialization Flow

The module initialization function is:

```c
simple_blocking_init()
```

Flow:

```text
simple_blocking_init()
    |
    |-- clear kernel_buffer
    |-- data_len = 0
    |-- data_available = false
    |
    |-- alloc_chrdev_region()
    |-- cdev_init()
    |-- cdev_add()
    |-- class_create()
    |-- device_create()
    |
    |-- create /dev/simple_blocking
    '-- module loaded
```

The creation order is important because each later object depends on earlier resources.

---

## 25. Initialization Error Handling

If an initialization step fails, the driver releases resources already created.

Example:

```text
device_create() fails
    |
    |-- class_destroy()
    |-- cdev_del()
    '-- unregister_chrdev_region()
```

The cleanup order is the reverse of the creation order.

This is a common Linux driver pattern:

```text
create A
create B
create C

if C fails:
    destroy B
    destroy A
```

---

## 26. Module Exit Flow

The module exit function is:

```c
simple_blocking_exit()
```

Cleanup flow:

```text
simple_blocking_exit()
    |
    |-- device_destroy()
    |-- class_destroy()
    |-- cdev_del()
    |-- unregister_chrdev_region()
    '-- module unloaded
```

This removes:

```text
/dev/simple_blocking
/sys/class/simple_blocking_class/
```

The cleanup order is the reverse of initialization.

---

## 27. Build Requirements

You need:

- Linux kernel headers matching the running kernel
- GNU Make
- GCC and kernel build tools
- Root permission for `insmod` and `rmmod`

Check the running kernel:

```bash
uname -r
```

Check the kernel build directory:

```bash
ls /lib/modules/$(uname -r)/build
```

If this path does not exist, install the correct kernel headers before building.

---

## 28. Build the Module

Run:

```bash
make
```

or:

```bash
make module
```

The Makefile executes:

```bash
make -C /lib/modules/$(uname -r)/build M=$(pwd) modules
```

Meaning:

| Part | Meaning |
|---|---|
| `-C $(KDIR)` | Run the kernel build system in the kernel build directory |
| `M=$(PWD)` | Build the external module in the current directory |
| `modules` | Build external kernel modules |

Expected output:

```text
simple_blocking_drv.ko
```

---

## 29. Load the Module

Run:

```bash
make load
```

Equivalent command:

```bash
sudo insmod simple_blocking_drv.ko
```

Check whether the module is loaded:

```bash
lsmod | grep simple_blocking
```

Check the device node:

```bash
ls -l /dev/simple_blocking
```

Check the class:

```bash
ls -l /sys/class/simple_blocking_class/
```

Check recent logs:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_blocking: module loaded
simple_blocking: created /dev/simple_blocking
simple_blocking: major=... minor=0
```

---

## 30. Show the Recommended Test Commands

Run:

```bash
make test-info
```

This target prints the recommended two-terminal test procedure.

It does not execute the blocking test automatically because the test requires one terminal to remain blocked while another terminal writes data.

---

## 31. Basic Blocking Read Test

Use two terminals.

### Terminal 1: Start a blocking read

```bash
sudo dd if=/dev/simple_blocking bs=256 count=1 status=none
```

Because no data is initially available, the command waits.

Expected kernel log:

```text
simple_blocking: device opened
simple_blocking: no data, reader goes to sleep
```

### Terminal 2: Write a message

```bash
echo "hello blocking read" | sudo tee /dev/simple_blocking
```

Expected behavior:

1. The writer stores the message.
2. The writer wakes the reader.
3. Terminal 1 prints the message.
4. The read operation finishes.

Expected logs include:

```text
simple_blocking: wrote ... bytes, waking up readers
simple_blocking: read ... bytes, buffer becomes empty
```

---

## 32. Why `dd` Is Recommended Instead of `cat`

For the first test, use:

```bash
dd if=/dev/simple_blocking bs=256 count=1 status=none
```

instead of:

```bash
cat /dev/simple_blocking
```

The reason is that `cat` repeatedly calls `read()` until it receives EOF.

This driver does not use normal file-position-based EOF behavior.

Flow with `cat`:

```text
cat calls read()
    |
    v
message is returned
    |
    v
cat calls read() again
    |
    v
buffer is empty
    |
    v
cat blocks again
```

This may look like `cat` is stuck even though it already printed the message.

`dd` with `count=1` performs a limited test and then exits.

---

## 33. Test Data Written Before Read

You can also write first:

```bash
echo "data already available" | sudo tee /dev/simple_blocking
```

Then read:

```bash
sudo dd if=/dev/simple_blocking bs=256 count=1 status=none
```

Because `data_available` is already true, the read returns immediately.

Flow:

```text
write()
    |
    v
data_available = true
    |
    v
later read()
    |
    v
return immediately
```

---

## 34. Test Signal Interruption

Start a blocking read:

```bash
sudo dd if=/dev/simple_blocking bs=256 count=1 status=none
```

Before writing data, press:

```text
Ctrl+C
```

Because the driver uses:

```c
wait_event_interruptible()
```

the sleeping read can be interrupted by a signal.

The wait function returns an error to user space.

This is safer and more user-friendly than an uninterruptible wait for this example.

---

## 35. Testing Non-Blocking Read

Standard shell tools do not always provide a convenient way to open a file with `O_NONBLOCK`.

A small test program can use:

```c
int fd = open("/dev/simple_blocking", O_RDONLY | O_NONBLOCK);
```

If no message is available:

```c
read(fd, buffer, sizeof(buffer));
```

returns:

```text
-1
```

and user-space `errno` becomes:

```text
EAGAIN
```

The kernel log includes:

```text
simple_blocking: no data, non-blocking read returns -EAGAIN
```

---

## 36. Test Oversized Write

The internal buffer size is:

```text
256 bytes
```

If user space writes more than 256 bytes, the driver stores only the first 256 bytes.

The return value is also the number of bytes accepted by the driver.

This simplified behavior avoids dynamic memory management.

---

## 37. Multiple Reader Behavior

The driver can have multiple waiting readers.

However, one write creates only one message.

After a writer wakes the wait queue:

```text
multiple readers may wake
```

but:

```text
only the first reader that acquires the mutex consumes the message
```

Other readers recheck `data_available`, see `false`, and sleep again.

This is why the read path uses:

- A loop
- A mutex
- A condition check after wake-up

---

## 38. Multiple Writer Behavior

Multiple writers are serialized by:

```c
buffer_lock
```

However, this driver contains only one message slot.

If a second writer writes before the current message is read:

```text
the new message overwrites the previous unread message
```

This is another intentional simplification.

A real multi-message design should use a queue or FIFO.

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

Then use other terminals to load, read, and write.

Useful messages include:

```text
simple_blocking: module loaded
simple_blocking: device opened
simple_blocking: no data, reader goes to sleep
simple_blocking: wrote ... bytes, waking up readers
simple_blocking: read ... bytes, buffer becomes empty
simple_blocking: device closed
simple_blocking: module unloaded
```

---

## 40. Unload the Module

Run:

```bash
make unload
```

Equivalent command:

```bash
sudo rmmod simple_blocking_drv
```

Check:

```bash
lsmod | grep simple_blocking
```

The command should return no matching module.

Check the device node:

```bash
ls /dev/simple_blocking
```

It should no longer exist.

Important:

```text
The module normally cannot be unloaded while a process still has
the device open.
```

The `.owner = THIS_MODULE` field helps the kernel maintain the module reference count.

---

## 41. Clean Build Output

Run:

```bash
make clean
```

This removes generated kernel-module build files.

---

## 42. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build `simple_blocking_drv.ko` |
| `make module` | Build the kernel module |
| `make load` | Insert the module with `insmod` |
| `make unload` | Remove the module with `rmmod` |
| `make test-info` | Print the recommended two-terminal test commands |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 43. Important APIs

### `alloc_chrdev_region()`

Dynamically allocates a major and minor number:

```c
alloc_chrdev_region(&dev_number, 0, 1, DEVICE_NAME);
```

---

### `cdev_init()`

Connects a `cdev` object to the driver's `file_operations`:

```c
cdev_init(&simple_blocking_cdev, &simple_blocking_fops);
```

---

### `cdev_add()`

Registers the character device with the kernel:

```c
cdev_add(&simple_blocking_cdev, dev_number, 1);
```

---

### `class_create()`

Creates the class under `/sys/class`:

```c
class_create(CLASS_NAME);
```

---

### `device_create()`

Creates the device object and normally causes udev to create:

```text
/dev/simple_blocking
```

---

### `DECLARE_WAIT_QUEUE_HEAD()`

Declares and initializes a wait queue:

```c
DECLARE_WAIT_QUEUE_HEAD(read_queue);
```

---

### `wait_event_interruptible()`

Sleeps until the condition becomes true or a signal interrupts the wait:

```c
wait_event_interruptible(
    read_queue,
    READ_ONCE(data_available)
);
```

---

### `wake_up_interruptible()`

Wakes tasks sleeping interruptibly on the wait queue:

```c
wake_up_interruptible(&read_queue);
```

---

### `mutex_lock()` and `mutex_unlock()`

Protect the shared buffer state:

```c
mutex_lock(&buffer_lock);
/* access shared state */
mutex_unlock(&buffer_lock);
```

---

### `copy_from_user()`

Copies data from user space into kernel memory:

```c
copy_from_user(temp_buffer, user_buffer, bytes_to_write);
```

---

### `copy_to_user()`

Copies data from kernel memory into user space:

```c
copy_to_user(user_buffer, kernel_buffer, bytes_to_read);
```

---

### `READ_ONCE()` and `WRITE_ONCE()`

Perform explicit accesses to a shared variable:

```c
READ_ONCE(data_available);
WRITE_ONCE(data_available, true);
```

They do not replace locking.

---

## 44. Common Problems

### 44.1 `make` fails because the kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the currently running kernel.

---

### 44.2 `/dev/simple_blocking` does not appear

Check module logs:

```bash
dmesg | tail -n 30
```

Check whether the module loaded:

```bash
lsmod | grep simple_blocking
```

Check the class:

```bash
ls /sys/class/simple_blocking_class/
```

---

### 44.3 The read command appears to hang

This is expected when no data is available.

The purpose of the example is to block until another process writes data.

Use a second terminal:

```bash
echo "wake reader" | sudo tee /dev/simple_blocking
```

---

### 44.4 `cat` prints data and then appears to hang

`cat` calls `read()` repeatedly.

After the first message is consumed, the second read blocks again.

Use:

```bash
sudo dd if=/dev/simple_blocking bs=256 count=1 status=none
```

for the first test.

---

### 44.5 `rmmod` reports that the module is in use

A process may still have `/dev/simple_blocking` open.

Check:

```bash
sudo lsof /dev/simple_blocking
```

or:

```bash
sudo fuser /dev/simple_blocking
```

Stop the process and try again.

---

### 44.6 A second write replaces the first message

This driver has only one internal message buffer.

A new write overwrites unread data.

This is expected for this beginner example.

---

### 44.7 A short read loses the remaining bytes

One successful read consumes the entire stored message.

If the requested size is smaller than `data_len`, the remaining bytes are discarded.

This is expected for this simplified design.

---

### 44.8 A blocked read returns after pressing `Ctrl+C`

This is expected because the driver uses:

```c
wait_event_interruptible()
```

The wait can be interrupted by a signal.

---

## 45. Recommended Study Flow

First build and load the driver:

```bash
make
make load
```

Observe the created interfaces:

```bash
ls -l /dev/simple_blocking
ls -l /sys/class/simple_blocking_class/
dmesg | tail
```

Show the test instructions:

```bash
make test-info
```

Run the two-terminal blocking test.

Then test these cases:

1. Start `read()` before `write()`.
2. Write data before starting `read()`.
3. Interrupt a blocked reader with `Ctrl+C`.
4. Start two readers and write one message.
5. Write two messages before reading.
6. Read with a buffer smaller than the stored message.
7. Write more than 256 bytes.

Finally:

```bash
make unload
make clean
```

---

## 46. Possible Next Improvements

After understanding this example, useful extensions include:

- Add `.poll` support
- Use `poll()`, `select()`, or `epoll()` from user space
- Add a circular buffer
- Use the kernel `kfifo` API
- Preserve unread bytes after a partial read
- Queue multiple messages
- Add per-open private data with `file->private_data`
- Add statistics through sysfs
- Support multiple independent devices
- Add timeout-based blocking reads
- Wake readers from an interrupt handler
- Convert the example into a platform driver

---

## 47. Key Takeaways

- A blocking `read()` sleeps when no data is available.
- A wait queue stores tasks waiting for a condition.
- `wait_event_interruptible()` sleeps until data arrives or a signal interrupts the wait.
- `wake_up_interruptible()` wakes blocked readers.
- A woken reader must recheck the condition.
- `O_NONBLOCK` causes an empty read to return `-EAGAIN`.
- The driver must release `buffer_lock` before sleeping.
- The mutex protects the buffer, length, and availability flag.
- `READ_ONCE()` and `WRITE_ONCE()` do not replace a mutex.
- `copy_from_user()` and `copy_to_user()` are required for user/kernel data transfer.
- One write creates one message in this example.
- One successful read consumes that message.
- A new write can overwrite an unread message.
- A short read discards the unread remainder.
- `dd count=1` is easier than `cat` for the first blocking-read test.
- The driver uses reverse-order cleanup during initialization failures and module unload.
