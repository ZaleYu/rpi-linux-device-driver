# Simple Software-Only Platform Driver

This project is a beginner-friendly Linux kernel module example.

It demonstrates the basic Linux **platform driver** model without using real hardware.

The driver manually creates a software platform device and registers a platform driver. When the device name matches the driver name, the Linux platform bus calls the driver's `probe()` function.

This is useful for learning the platform driver flow before moving to real hardware drivers that use Device Tree, GPIO, IRQ, MMIO registers, I2C, SPI, or other hardware resources.

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- What a `platform_driver` is
- What a `platform_device` is
- How a platform device and platform driver are matched
- When `probe()` is called
- When `remove()` is called
- How driver private data is allocated per device instance
- How to expose platform device state through sysfs
- How to clean up platform devices and platform drivers correctly

This driver is intentionally software-only.

That means it does not access any real Raspberry Pi hardware.

---

## 2. What This Driver Creates

After the module is loaded, this driver creates a software platform device:

```text
/sys/bus/platform/devices/simple_sw_platform.0/
```

The following sysfs attributes are created under that directory:

```text
/sys/bus/platform/devices/simple_sw_platform.0/value
/sys/bus/platform/devices/simple_sw_platform.0/enabled
/sys/bus/platform/devices/simple_sw_platform.0/counter
/sys/bus/platform/devices/simple_sw_platform.0/reset
/sys/bus/platform/devices/simple_sw_platform.0/info
```

These files allow user space to read and control the internal software state of the platform device.

---

## 3. What This Driver Does Not Need

This example does not need:

- GPIO
- I2C
- SPI
- IRQ
- MMIO register address
- Device Tree
- Device Tree overlay
- Real hardware sensor
- Real hardware LED
- Character device node
- `/dev/xxx`

The goal is to study the platform driver framework first.

---

## 4. Project Files

```text
simple_sw_platform_driver/
├── simple_sw_platform_drv.c
├── Makefile
├── README.md
└── docs/
    └── platform_driver_flow.png
```

| File | Description |
|---|---|
| `simple_sw_platform_drv.c` | Software-only Linux platform driver example |
| `Makefile` | Builds, loads, unloads, tests, and cleans the module |
| `README.md` | This document |
| `docs/platform_driver_flow.png` | Architecture diagram |

---

## 5. High-Level Architecture

This module registers both sides of a platform bus match:

1. A `platform_driver`
2. A software `platform_device`

The driver name and device name are both:

```text
simple_sw_platform
```

Because the names match, the platform bus calls the driver's `probe()` function.

```text
module_init()
    |
    |-- platform_driver_register()
    |
    |-- platform_device_register_simple("simple_sw_platform", 0, NULL, 0)
            |
            v
      platform bus matching
            |
            v
      driver.name == device.name
            |
            v
      simple_sw_platform_probe()
            |
            |-- allocate private data
            |-- initialize software state
            |-- platform_set_drvdata()
            |-- create sysfs attributes
            v
/sys/bus/platform/devices/simple_sw_platform.0/
```

When the module is removed:

```text
module_exit()
    |
    |-- platform_device_unregister()
            |
            v
      simple_sw_platform_remove()
            |
            |-- remove sysfs attributes
            |-- print final state
            |-- devm resources are released automatically
    |
    |-- platform_driver_unregister()
```
![Platform Driver Flow](docs/platform_driver_flow.png)

---

## 6. Simple Module vs Platform Driver

A simple Linux module often does all initialization directly inside `module_init()`.

```text
simple module
    |
    v
module_init()
    |
    |-- initialize everything directly
```

A platform driver uses a different model.

```text
platform driver
    |
    v
module_init()
    |
    |-- register platform_driver
    |-- register or wait for platform_device
            |
            v
        probe()
            |
            |-- initialize one matched device instance
```

The important idea is:

```text
module_init() registers the driver/device.
probe() initializes the matched device.
remove() cleans up the matched device.
```

This model is very important for real Linux hardware drivers.

---

## 7. Why This Example Is Software-Only

A real platform driver often depends on hardware information from Device Tree.

For example, a real driver may need:

```text
reg = memory-mapped register address
interrupts = IRQ number
gpios = GPIO pins
clocks = clock source
pinctrl = pin configuration
```

A real Device Tree based flow usually looks like this:

```text
Device Tree node
    |
    | compatible = "vendor,my-device"
    v
kernel creates platform_device
    |
    v
platform_driver with matching compatible string
    |
    v
probe()
    |
    |-- get MMIO resource
    |-- get IRQ
    |-- get GPIO
    |-- initialize hardware
```

This example does not use Device Tree yet.

Instead, it manually creates a software platform device:

```c
platform_device_register_simple(DRIVER_NAME, 0, NULL, 0);
```

This allows you to learn the platform driver `probe()` and `remove()` model first, without real hardware complexity.

---

## 8. Sysfs Interface

The platform device sysfs path is:

```text
/sys/bus/platform/devices/simple_sw_platform.0/
```

The driver creates these attributes:

| Attribute | Access | Purpose |
|---|---|---|
| `value` | read/write | Software integer value |
| `enabled` | read/write | Software enable/disable state |
| `counter` | read-only | Counts selected sysfs accesses |
| `reset` | write-only | Resets software state |
| `info` | read-only | Shows device and driver information |

---

## 9. Sysfs Attribute: `value`

Path:

```text
/sys/bus/platform/devices/simple_sw_platform.0/value
```

Access:

```text
read/write
```

Read the current value:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/value
```

Write a new value:

```bash
echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
```

Inside the driver:

```text
cat value
    -> value_show()

echo 123 > value
    -> value_store()
    -> kstrtoint()
    -> update data->value
```

The driver uses `kstrtoint()` because sysfs input is text.

For example, user space writes:

```text
"123\n"
```

The driver must convert it to integer:

```text
123
```

---

## 10. Sysfs Attribute: `enabled`

Path:

```text
/sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Access:

```text
read/write
```

Read enabled state:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Enable the software device state:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Disable it:

```bash
echo 0 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

The driver uses `kstrtobool()`.

Common accepted values include:

```text
1
0
true
false
yes
no
```

Inside the driver:

```text
cat enabled
    -> enabled_show()

echo 1 > enabled
    -> enabled_store()
    -> kstrtobool()
    -> update data->enabled
```

---

## 11. Sysfs Attribute: `counter`

Path:

```text
/sys/bus/platform/devices/simple_sw_platform.0/counter
```

Access:

```text
read-only
```

Read the counter:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/counter
```

This counter helps observe sysfs access behavior.

In this driver, the counter is increased when:

- `value_show()` is called
- `value_store()` is called
- `enabled_show()` is called
- `enabled_store()` is called
- `info_show()` is called

The counter is not increased inside `counter_show()`.

This avoids confusing behavior where reading the counter changes the counter itself.

---

## 12. Sysfs Attribute: `reset`

Path:

```text
/sys/bus/platform/devices/simple_sw_platform.0/reset
```

Access:

```text
write-only
```

Trigger reset:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

or:

```bash
echo reset | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

After reset, the driver state becomes:

```text
value   = 0
enabled = false
counter = 0
```

Inside the driver:

```text
echo 1 > reset
    -> reset_store()
    -> sysfs_streq(buf, "1")
    -> reset software state
```

The driver uses `sysfs_streq()` because sysfs input usually includes a newline.

For example:

```bash
echo reset > reset
```

usually sends:

```text
"reset\n"
```

`sysfs_streq(buf, "reset")` handles this correctly.

---

## 13. Sysfs Attribute: `info`

Path:

```text
/sys/bus/platform/devices/simple_sw_platform.0/info
```

Access:

```text
read-only
```

Read device information:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/info
```

Example output:

```text
simple software platform device
--------------------------------
device name : simple_sw_platform.0
driver name : simple_sw_platform
pdev name   : simple_sw_platform
pdev id     : 0
value       : 123
enabled     : 1
counter     : 5
```

This attribute is useful for checking whether `probe()` succeeded and whether the private data is working.

---

## 14. Important Driver Data Structure

The driver keeps one private data structure for each platform device instance:

```c
struct simple_sw_platform_data {
    struct device *dev;
    int value;
    bool enabled;
    unsigned long counter;
    struct mutex lock;
};
```

Meaning:

| Field | Purpose |
|---|---|
| `dev` | Points to the platform device's `struct device` |
| `value` | Software integer state |
| `enabled` | Software boolean state |
| `counter` | Counts selected sysfs accesses |
| `lock` | Protects shared state |

In this example, there is only one device instance:

```text
simple_sw_platform.0
```

But the private-data style is still important because real platform drivers often support multiple devices.

---

## 15. `devm_kzalloc()`

In `probe()`, the driver allocates private data with:

```c
data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
```

This means:

```text
devm     = device-managed resource
kzalloc  = allocate memory and clear it to zero
```

The memory is attached to the device.

When the device is removed, the kernel automatically frees this memory.

Therefore, `remove()` does not need to call:

```c
kfree(data);
```

This is common in modern Linux drivers.

---

## 16. `platform_set_drvdata()` and `platform_get_drvdata()`

In `probe()`, the driver calls:

```c
platform_set_drvdata(pdev, data);
```

This attaches the private data to the platform device.

Later, the driver can get it back with:

```c
platform_get_drvdata(pdev);
```

Sysfs callbacks receive a `struct device *dev`, so they use:

```c
dev_get_drvdata(dev);
```

Conceptually:

```text
platform_device
    |
    +-- struct device
            |
            +-- driver private data
                    |
                    +-- value
                    +-- enabled
                    +-- counter
                    +-- lock
```

This is one of the most important patterns in Linux driver development.

---

## 17. Why a Mutex Is Used

Sysfs callbacks can be called by different user-space processes at the same time.

For example:

Terminal 1:

```bash
echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
```

Terminal 2:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Both commands access shared driver data.

The driver uses:

```c
mutex_lock(&data->lock);
mutex_unlock(&data->lock);
```

to protect:

```text
value
enabled
counter
```

Without this lock, concurrent access may cause race conditions.

---

## 18. Build Requirements

You need:

- Linux kernel headers for the running kernel
- `make`
- `gcc`
- root permission for loading and unloading kernel modules

Check your kernel build directory:

```bash
ls /lib/modules/$(uname -r)/build
```

For Raspberry Pi OS, this directory should exist if kernel headers are installed.

---

## 19. Build the Driver

Run:

```bash
make
```

or:

```bash
make module
```

If the build succeeds, the output module is:

```text
simple_sw_platform_drv.ko
```

---

## 20. Load the Driver

Run:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_sw_platform_drv.ko
```

Check kernel log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_sw_platform: module init
simple_sw_platform.0: probe called
simple_sw_platform.0: probe completed successfully
simple_sw_platform: module loaded
simple_sw_platform: sysfs path: /sys/bus/platform/devices/simple_sw_platform.0/
```

Check sysfs path:

```bash
ls -l /sys/bus/platform/devices/simple_sw_platform.0/
```

You should see:

```text
value
enabled
counter
reset
info
```

---

## 21. Show Current Driver State

Run:

```bash
make show
```

This reads:

```text
info
value
enabled
counter
```

Equivalent manual commands:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/info
cat /sys/bus/platform/devices/simple_sw_platform.0/value
cat /sys/bus/platform/devices/simple_sw_platform.0/enabled
cat /sys/bus/platform/devices/simple_sw_platform.0/counter
```

---

## 22. Run the Basic Test

Run:

```bash
make test
```

The test flow is:

1. Show initial status
2. Set `value` to `123`
3. Set `enabled` to `1`
4. Show updated status
5. Show `counter`
6. Trigger `reset`
7. Show status after reset

This is the fastest way to verify that the driver is working.

---

## 23. Manual Test Commands

Set value:

```bash
echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
```

Read value:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/value
```

Enable:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Disable:

```bash
echo 0 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Read enabled state:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/enabled
```

Read counter:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/counter
```

Read full information:

```bash
cat /sys/bus/platform/devices/simple_sw_platform.0/info
```

Reset:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

or:

```bash
echo reset | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

---

## 24. Useful Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert `simple_sw_platform_drv.ko` |
| `make unload` | Remove `simple_sw_platform_drv` |
| `make info` | Show module information with `modinfo` |
| `make show` | Show sysfs directory and current driver state |
| `make set-value` | Write `123` to `value` |
| `make enable` | Write `1` to `enabled` |
| `make disable` | Write `0` to `enabled` |
| `make reset` | Write `1` to `reset` |
| `make test` | Run the basic test flow |
| `make test-info` | Print manual test commands |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove build outputs |

---

## 25. Watch Kernel Logs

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

You should see messages from:

```text
module init
probe called
probe completed successfully
value updated
enabled updated
software state reset
remove called
final state
module unloaded
```

Kernel logs are very useful when learning driver init, probe, remove, and sysfs access flows.

---

## 26. Unload the Driver

Run:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_sw_platform_drv
```

During unload:

1. `platform_device_unregister(simple_pdev)` removes the software platform device
2. The platform bus calls `simple_sw_platform_remove()`
3. `remove()` removes the sysfs attribute group
4. `remove()` prints the final software state
5. `platform_driver_unregister()` unregisters the platform driver

Check log:

```bash
dmesg | tail
```

Expected messages include:

```text
simple_sw_platform: module exit
simple_sw_platform.0: remove called
simple_sw_platform.0: final state: value=...
simple_sw_platform: module unloaded
```

After unload, this path should disappear:

```text
/sys/bus/platform/devices/simple_sw_platform.0/
```

---

## 27. Clean Build Output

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

## 28. Complete Beginner Test Flow

A recommended first test:

```bash
make
make load
make show
make test
make unload
make clean
```

For observing logs in real time, open another terminal first:

```bash
make log
```

Then run the test flow from the first terminal.

---

## 29. Important Platform Driver APIs

### `platform_driver_register()`

Registers the platform driver with the platform bus.

```c
platform_driver_register(&simple_sw_platform_driver);
```

This does not always call `probe()` immediately.

`probe()` is called only when a matching platform device exists.

---

### `platform_device_register_simple()`

Creates a simple software platform device.

```c
platform_device_register_simple(DRIVER_NAME, 0, NULL, 0);
```

Arguments:

| Argument | Meaning |
|---|---|
| `DRIVER_NAME` | Platform device name |
| `0` | Device ID, so the sysfs name becomes `.0` |
| `NULL` | No hardware resources |
| `0` | Number of hardware resources |

The created device appears as:

```text
simple_sw_platform.0
```

---

### `probe()`

Called when the platform bus successfully matches the device and driver.

In this example, `probe()` does:

```text
allocate private data
initialize value/enabled/counter
initialize mutex
save private data with platform_set_drvdata()
create sysfs attribute group
```

---

### `remove()`

Called when the platform device is removed.

In this example, `remove()` does:

```text
remove sysfs attribute group
print final software state
let devm resources be released automatically
```

---

### `sysfs_create_group()`

Creates multiple sysfs attributes at once.

```c
sysfs_create_group(&pdev->dev.kobj, &simple_sw_platform_attr_group);
```

This creates:

```text
value
enabled
counter
reset
info
```

---

### `sysfs_remove_group()`

Removes the sysfs attributes created by `sysfs_create_group()`.

```c
sysfs_remove_group(&pdev->dev.kobj, &simple_sw_platform_attr_group);
```

If `probe()` creates a sysfs group, `remove()` should remove it.

---

## 30. Init and Exit Flow

### Module Init Flow

```text
simple_sw_platform_init()
    |
    |-- platform_driver_register()
    |
    |-- platform_device_register_simple()
            |
            v
       platform bus match
            |
            v
       simple_sw_platform_probe()
            |
            |-- devm_kzalloc()
            |-- mutex_init()
            |-- platform_set_drvdata()
            |-- sysfs_create_group()
```

### Module Exit Flow

```text
simple_sw_platform_exit()
    |
    |-- platform_device_unregister()
            |
            v
       simple_sw_platform_remove()
            |
            |-- sysfs_remove_group()
            |-- print final state
            |-- devm memory released automatically
    |
    |-- platform_driver_unregister()
```

---

## 31. Common Problems

### 31.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

If the directory does not exist, install kernel headers for your running kernel.

---

### 31.2 `insmod` fails

Check logs:

```bash
dmesg | tail
```

Possible causes:

- The module was built for a different kernel version
- The module is already loaded
- `platform_driver_register()` failed
- `platform_device_register_simple()` failed

Check whether the module is already loaded:

```bash
lsmod | grep simple_sw_platform
```

---

### 31.3 sysfs path does not appear

Check:

```bash
ls /sys/bus/platform/devices/simple_sw_platform.0/
```

If it does not exist, check whether `probe()` was called:

```bash
dmesg | tail
```

Expected log:

```text
simple_sw_platform.0: probe called
```

If `probe()` was not called, the device and driver may not have matched.

In this example, both names must be:

```text
simple_sw_platform
```

---

### 31.4 Permission denied when writing sysfs

This may fail:

```bash
sudo echo 123 > /sys/bus/platform/devices/simple_sw_platform.0/value
```

Reason:

`sudo` applies to `echo`, but shell redirection `>` is still handled by the current shell.

Use this instead:

```bash
echo 123 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/value
```

---

### 31.5 `reset` returns invalid argument

The `reset` attribute accepts only:

```text
1
reset
```

Valid commands:

```bash
echo 1 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
echo reset | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

Invalid command example:

```bash
echo 0 | sudo tee /sys/bus/platform/devices/simple_sw_platform.0/reset
```

This should return an error.

---

## 33. Key Takeaways

- A platform driver does not initialize hardware directly in `module_init()`.
- `module_init()` usually registers a driver and/or device.
- `probe()` is called when a matching device appears.
- `remove()` is called when the device is removed.
- This example manually creates a software platform device with `platform_device_register_simple()`.
- The device and driver match because they use the same name: `simple_sw_platform`.
- The sysfs path is `/sys/bus/platform/devices/simple_sw_platform.0/`.
- `value`, `enabled`, `counter`, `reset`, and `info` demonstrate simple sysfs attributes.
- `devm_kzalloc()` allocates device-managed memory.
- `platform_set_drvdata()` stores per-device private data.
- `dev_get_drvdata()` retrieves private data from sysfs callbacks.
- `mutex` protects shared state.
- `sysfs_create_group()` creates multiple sysfs files.
- `sysfs_remove_group()` removes them during `remove()`.
- This software-only version is a good bridge before learning real Device Tree based platform drivers.
