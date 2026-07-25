# Simple Kernel Module Parameter Example

This project is a beginner-friendly Linux kernel module example.

It demonstrates how to use Linux kernel **module parameters**.

Module parameters allow user space to pass configuration values to a kernel module when the module is loaded with `insmod`.

Example:

```bash
sudo insmod simple_param_drv.ko repeat_count=5 debug_enable=1 message=hello_from_insmod runtime_value=777 values=10,20,30
```

After loading, the parameters can also appear under:

```text
/sys/module/simple_param_drv/parameters/
```

This example is a pure software module.
It does not create a `/dev` device node.

---

## 1. Project Purpose

The purpose of this example is to help beginners understand:

- What a kernel module parameter is
- How to pass parameters with `insmod`
- How `module_param()` connects a module parameter to a C variable
- How `module_param_array()` handles array parameters
- How `MODULE_PARM_DESC()` appears in `modinfo`
- How module parameters are exposed through sysfs
- Which parameters are read-only
- Which parameters can be modified at runtime
- Why module parameters should be validated before use

---

## 2. What This Module Does

This module defines these parameters:

| Parameter | Type | Default | Permission | Runtime writable |
|---|---:|---:|---:|---|
| `repeat_count` | `int` | `3` | `0444` | No |
| `debug_enable` | `bool` | `true` | `0644` | Yes |
| `message` | `charp` | `"hello from default message"` | `0444` | No |
| `runtime_value` | `int` | `100` | `0644` | Yes |
| `values` | `int array` | `1,2,3` | `0444` | No |

When the module is loaded, it prints the current parameter values to the kernel log.

It also prints `message` multiple times based on `repeat_count`, but only if `debug_enable` is enabled.

When the module is unloaded, it prints the current parameter values again.
This helps you observe whether runtime-writable parameters were changed through sysfs.

---

## 3. What This Module Does Not Need

This is a pure software module.

It does not need:

- character driver
- misc device
- `/dev` node
- custom sysfs driver attribute
- debugfs
- GPIO
- I2C
- SPI
- interrupt
- Device Tree
- Device Tree overlay
- platform driver

The focus is only:

```text
module_param()
module_param_array()
/sys/module/<module_name>/parameters/
```

---

## 4. Project Files

```text
simple_param_driver/
├── simple_param_drv.c
├── Makefile
├── README.md
└── docs/
    └── module_param_flow.png
```

| File | Description |
|---|---|
| `simple_param_drv.c` | Kernel module parameter example |
| `Makefile` | Builds, loads, tests, and cleans the module |
| `README.md` | This document |
| `docs/module_param_flow.png` | Architecture diagram |

---

## 5. Generated Files

After running:

```bash
make
```

you should get:

```text
simple_param_drv.ko
```

This `.ko` file is the loadable kernel module.

---

## 6. What Is a Module Parameter?

A module parameter is a value passed from user space into a kernel module.

For example:

```bash
sudo insmod simple_param_drv.ko repeat_count=5
```

The kernel parses the parameter before the module's init function runs.

So when this function starts:

```c
static int __init simple_param_init(void)
```

the C variable:

```c
static int repeat_count = 3;
```

has already become:

```text
5
```

This is useful when you want to change driver behavior without rebuilding the code.

---

## 7. Basic `module_param()` Syntax

The basic form is:

```c
module_param(name, type, permission);
```

Example:

```c
static int repeat_count = 3;

module_param(repeat_count, int, 0444);
MODULE_PARM_DESC(repeat_count, "How many times to print the message during module init");
```

Meaning:

| Argument | Meaning |
|---|---|
| `repeat_count` | C variable and module parameter name |
| `int` | Parameter type |
| `0444` | sysfs permission |

After the module is loaded, the parameter appears here:

```text
/sys/module/simple_param_drv/parameters/repeat_count
```

![Module Parameter Flow](docs/module_param_flow.png)

---

## 8. Sysfs Permission Meaning

The third argument of `module_param()` controls whether a parameter appears in sysfs and whether it is writable.

Common values:

| Permission | Meaning |
|---|---|
| `0` | Do not create a sysfs parameter file |
| `0444` | Read-only from sysfs |
| `0644` | Root can write; everyone can read |

In this example:

```text
repeat_count  -> 0444 -> read-only
debug_enable  -> 0644 -> runtime writable by root
message       -> 0444 -> read-only
runtime_value -> 0644 -> runtime writable by root
values        -> 0444 -> read-only
```

---

## 9. Parameter: `repeat_count`

Type:

```text
int
```

Default:

```text
3
```

Purpose:

```text
Control how many times the message is printed during module init.
```

Set during module load:

```bash
sudo insmod simple_param_drv.ko repeat_count=5
```

Read from sysfs:

```bash
cat /sys/module/simple_param_drv/parameters/repeat_count
```

This parameter is read-only at runtime because its permission is:

```text
0444
```

This is allowed:

```bash
cat /sys/module/simple_param_drv/parameters/repeat_count
```

This is not allowed:

```bash
echo 5 | sudo tee /sys/module/simple_param_drv/parameters/repeat_count
```

The driver validates the value during module init:

```text
valid range: 0 to 20
```

Invalid example:

```bash
sudo insmod simple_param_drv.ko repeat_count=999999
```

Expected result:

```text
insmod fails with -EINVAL
```

---

## 10. Parameter: `debug_enable`

Type:

```text
bool
```

Default:

```text
true
```

Purpose:

```text
Enable or disable debug message printing.
```

Set during module load:

```bash
sudo insmod simple_param_drv.ko debug_enable=0
```

or:

```bash
sudo insmod simple_param_drv.ko debug_enable=1
```

Read from sysfs:

```bash
cat /sys/module/simple_param_drv/parameters/debug_enable
```

Modify at runtime:

```bash
echo 0 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
```

Enable again:

```bash
echo 1 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
```

This parameter is runtime writable because its permission is:

```text
0644
```

---

## 11. Parameter: `message`

Type:

```text
charp
```

`charp` means:

```text
char pointer
```

In this example, it is used as a string parameter.

Default:

```text
hello from default message
```

Set during module load:

```bash
sudo insmod simple_param_drv.ko message=hello_kernel
```

Read from sysfs:

```bash
cat /sys/module/simple_param_drv/parameters/message
```

This parameter is read-only at runtime because its permission is:

```text
0444
```

For beginner testing, it is easier to use underscores:

```bash
message=hello_kernel
```

instead of a string with spaces.

Strings with spaces require careful shell quoting.

---

## 12. Parameter: `runtime_value`

Type:

```text
int
```

Default:

```text
100
```

Purpose:

```text
Demonstrate an integer parameter that can be modified after the module is loaded.
```

Set during module load:

```bash
sudo insmod simple_param_drv.ko runtime_value=777
```

Read from sysfs:

```bash
cat /sys/module/simple_param_drv/parameters/runtime_value
```

Modify at runtime:

```bash
echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
```

When you unload the module, the exit log should show the updated value.

This is useful for understanding that some module parameters are not only load-time configuration.
They can also be used as simple runtime configuration if their sysfs permission allows writing.

---

## 13. Parameter: `values`

Type:

```text
int array
```

Default:

```text
1,2,3
```

Purpose:

```text
Demonstrate an array module parameter.
```

Set during module load:

```bash
sudo insmod simple_param_drv.ko values=10,20,30
```

Read from sysfs:

```bash
cat /sys/module/simple_param_drv/parameters/values
```

The driver defines:

```c
#define MAX_VALUES 8

static int values[MAX_VALUES] = { 1, 2, 3 };
static int values_count = 3;
```

and registers the parameter with:

```c
module_param_array(values, int, &values_count, 0444);
```

Meaning:

| Argument | Meaning |
|---|---|
| `values` | Array parameter name |
| `int` | Type of each element |
| `&values_count` | Stores how many elements user space passed |
| `0444` | Read-only from sysfs |

Example:

```bash
sudo insmod simple_param_drv.ko values=10,20,30
```

normally gives:

```text
values_count = 3
values[0] = 10
values[1] = 20
values[2] = 30
```

This parameter is read-only at runtime.

---

## 14. Build Requirements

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

## 15. Build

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
simple_param_drv.ko
```

---

## 16. Show Module Information

Run:

```bash
make info
```

Equivalent manual command:

```bash
modinfo simple_param_drv.ko
```

This shows module metadata, including:

- license
- author
- description
- supported module parameters
- parameter descriptions from `MODULE_PARM_DESC()`

Example information:

```text
parm: repeat_count:How many times to print the message during module init
parm: debug_enable:Enable or disable debug log
parm: message:Message string printed during module init
parm: runtime_value:Runtime writable integer value
parm: values:Integer array parameter, example: values=1,2,3
```

---

## 17. Load with Default Parameters

Run:

```bash
make load
```

Equivalent manual command:

```bash
sudo insmod simple_param_drv.ko
```

Default values:

```text
repeat_count  = 3
debug_enable  = true
message       = "hello from default message"
runtime_value = 100
values        = 1,2,3
```

Check logs:

```bash
dmesg | tail
```

You should see the module print the default parameter values.

---

## 18. Load with Custom Parameters

Run:

```bash
make load-custom
```

Equivalent manual command:

```bash
sudo insmod simple_param_drv.ko repeat_count=5 debug_enable=1 message=hello_from_insmod runtime_value=777 values=10,20,30
```

Check logs:

```bash
dmesg | tail
```

You should see:

```text
repeat_count=5
debug_enable=1
message="hello_from_insmod"
runtime_value=777
values_count=3
values[0]=10
values[1]=20
values[2]=30
values sum=60
```

---

## 19. Show Parameters from Sysfs

After loading the module, run:

```bash
make show-params
```

Equivalent manual commands:

```bash
cat /sys/module/simple_param_drv/parameters/repeat_count
cat /sys/module/simple_param_drv/parameters/debug_enable
cat /sys/module/simple_param_drv/parameters/message
cat /sys/module/simple_param_drv/parameters/runtime_value
cat /sys/module/simple_param_drv/parameters/values
```

Expected path:

```text
/sys/module/simple_param_drv/parameters/
```

---

## 20. Modify Runtime-Writable Parameters

Only parameters with write permission can be modified at runtime.

In this example, runtime-writable parameters are:

```text
debug_enable
runtime_value
```

Run:

```bash
make set-runtime
```

Equivalent manual commands:

```bash
echo 0 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
```

Then read them again:

```bash
make show-params
```

Parameters that cannot be modified at runtime:

```text
repeat_count
message
values
```

because they are read-only with permission:

```text
0444
```

---

## 21. Run Complete Test Flow

Run:

```bash
make test
```

This test does:

1. Load the module with custom parameters
2. Read parameters from sysfs
3. Modify runtime-writable parameters
4. Unload the module

If the module is already loaded, `insmod` will fail.

In that case, unload it first:

```bash
make unload
```

Then run:

```bash
make test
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
make test
```

You should see logs for:

```text
module loaded
module init parameters
debug messages
runtime parameter changes
module exit parameters
module unloaded
```

The exit-stage log is useful because it shows whether runtime-writable parameters were changed before `rmmod`.

---

## 23. Unload the Module

Run:

```bash
make unload
```

Equivalent manual command:

```bash
sudo rmmod simple_param_drv
```

During unload, the driver prints current parameter values again.

Check logs:

```bash
dmesg | tail
```

Expected message:

```text
simple_param: module unloaded
```

After unload, this sysfs directory should disappear:

```text
/sys/module/simple_param_drv/parameters/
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
```

---

## 25. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module |
| `make module` | Build the kernel module |
| `make load` | Insert the module with default parameters |
| `make load-custom` | Insert the module with custom parameters |
| `make unload` | Remove the module |
| `make show-params` | Read parameters from `/sys/module/simple_param_drv/parameters/` |
| `make set-runtime` | Modify runtime-writable parameters |
| `make info` | Show module information with `modinfo` |
| `make test` | Run complete load/show/update/unload test flow |
| `make log` | Watch kernel logs with `dmesg -w` |
| `make clean` | Remove generated build files |

---

## 26. Important APIs and Macros

### `module_param()`

Registers a single module parameter.

```c
module_param(repeat_count, int, 0444);
```

The variable name is usually also the module parameter name.

---

### `module_param_array()`

Registers an array module parameter.

```c
module_param_array(values, int, &values_count, 0444);
```

The kernel writes the number of received elements into `values_count`.

---

### `MODULE_PARM_DESC()`

Adds a description for a parameter.

```c
MODULE_PARM_DESC(repeat_count, "How many times to print the message during module init");
```

You can view the description with:

```bash
modinfo simple_param_drv.ko
```

---

### `module_init()`

Registers the module init function.

```c
module_init(simple_param_init);
```

Module parameters are parsed before this function runs.

---

### `module_exit()`

Registers the module exit function.

```c
module_exit(simple_param_exit);
```

This function runs when the module is removed with `rmmod`.

---

## 27. Init and Exit Flow

### Init Flow

```text
insmod simple_param_drv.ko repeat_count=5 debug_enable=1 ...
    |
    |-- kernel parses module parameters
    |
    v
simple_param_init()
    |
    |-- validate repeat_count
    |-- validate values_count
    |-- print current parameters
    |-- print message repeat_count times if debug_enable is true
```

### Runtime Sysfs Flow

```text
echo 999 > /sys/module/simple_param_drv/parameters/runtime_value
    |
    v
kernel updates runtime_value
```

### Exit Flow

```text
rmmod simple_param_drv
    |
    v
simple_param_exit()
    |
    |-- print current parameters again
    |-- module unloaded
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

### 28.2 `insmod` fails because the module is already loaded

Check:

```bash
lsmod | grep simple_param
```

Unload first:

```bash
make unload
```

Then load again.

---

### 28.3 `insmod` fails with invalid parameter value

Example:

```bash
sudo insmod simple_param_drv.ko repeat_count=999999
```

The driver validates:

```text
repeat_count must be between 0 and 20
```

Use a valid value:

```bash
sudo insmod simple_param_drv.ko repeat_count=5
```

---

### 28.4 Cannot write to `repeat_count`, `message`, or `values`

This is expected.

These parameters are read-only because their permission is:

```text
0444
```

Writable parameters in this example are:

```text
debug_enable
runtime_value
```

---

### 28.5 `sudo echo 999 > ...` does not work

This command may fail:

```bash
sudo echo 999 > /sys/module/simple_param_drv/parameters/runtime_value
```

Reason:

Only `echo` runs as root.
The shell redirection `>` is still handled by the current shell.

Use this instead:

```bash
echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
```

---

### 28.6 String parameter with spaces does not work as expected

For beginner testing, use underscores:

```bash
message=hello_kernel
```

Strings with spaces require careful shell quoting.

---

## 30. Recommended Study Flow

A recommended beginner flow:

```bash
make
make info
make load-custom
make show-params
make set-runtime
make unload
make clean
```

To observe kernel logs in real time:

```bash
make log
```

Run it in another terminal before loading and unloading the module.

---

## 31. Key Takeaways

- Module parameters let user space configure a kernel module at load time.
- `module_param()` registers a single parameter.
- `module_param_array()` registers an array parameter.
- Module parameters are parsed before the module init function runs.
- If the permission is not `0`, the parameter appears under `/sys/module/<module_name>/parameters/`.
- `0444` means read-only through sysfs.
- `0644` means root can modify the parameter at runtime.
- `MODULE_PARM_DESC()` text appears in `modinfo`.
- Always validate user-provided module parameters before using them.
- This example does not create `/dev`; it focuses only on module parameters.
