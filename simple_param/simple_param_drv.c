/*
 * simple_param_drv.c
 *
 * This is a basic Linux kernel module parameter example.
 *
 * Learning goals:
 *
 * 1. Understand how to pass parameters to a kernel module when using insmod.
 *
 * 2. Understand how module_param() connects a module parameter to
 *    a C variable inside the kernel module.
 *
 * 3. Understand how module parameters can appear under:
 *
 *      /sys/module/<module_name>/parameters/
 *
 * 4. Understand the difference between read-only and runtime-writable
 *    module parameters.
 *
 * ------------------------------------------------------------
 *
 * What is a module parameter?
 *
 * A module parameter lets user space pass configuration values into
 * a kernel module when the module is loaded.
 *
 * Example:
 *
 *      sudo insmod simple_param_drv.ko repeat_count=5 debug_enable=1 message="hello"
 *
 * After this command, the variables inside this kernel module become:
 *
 *      repeat_count = 5
 *      debug_enable = true
 *      message      = "hello"
 *
 * ------------------------------------------------------------
 *
 * This example is a pure software module.
 *
 * It does not need:
 *
 * - char driver
 * - misc device
 * - /dev node
 * - custom sysfs driver attribute
 * - debugfs
 * - GPIO
 * - I2C
 * - SPI
 * - DTS / overlay
 *
 * ------------------------------------------------------------
 *
 * Common use cases of module parameters:
 *
 * 1. Enable or disable debug logs:
 *
 *      debug_enable=1
 *
 * 2. Set an initial driver value:
 *
 *      runtime_value=123
 *
 * 3. Set timeout, retry count, or buffer size:
 *
 *      repeat_count=5
 *
 * 4. Test different driver behavior without rebuilding the code:
 *
 *      sudo insmod xxx.ko mode=1
 *
 * ------------------------------------------------------------
 *
 * Relationship between module parameters and sysfs:
 *
 * If the permission argument of module_param() is not 0,
 * the kernel creates a file under:
 *
 *      /sys/module/<module_name>/parameters/
 *
 * After this module is loaded, you can see:
 *
 *      /sys/module/simple_param_drv/parameters/repeat_count
 *      /sys/module/simple_param_drv/parameters/debug_enable
 *      /sys/module/simple_param_drv/parameters/message
 *      /sys/module/simple_param_drv/parameters/runtime_value
 *      /sys/module/simple_param_drv/parameters/values
 *
 * Example:
 *
 *      cat /sys/module/simple_param_drv/parameters/debug_enable
 *
 * If the permission is 0644, root can also modify the parameter
 * after the module has already been loaded:
 *
 *      echo 0 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
 */

#include <linux/module.h>       /* module_init, module_exit, MODULE_LICENSE */
#include <linux/kernel.h>       /* pr_info, pr_err */
#include <linux/init.h>         /* __init, __exit */
#include <linux/moduleparam.h>  /* module_param, module_param_array */
#include <linux/types.h>        /* bool */

/*
 * MAX_VALUES is the maximum number of elements accepted by
 * the array module parameter.
 *
 * This example demonstrates:
 *
 *      values=1,2,3,4
 *
 * Therefore, the driver needs an int array to store the values.
 */
#define MAX_VALUES 8

/*
 * repeat_count
 *
 * Type:
 *
 *      int
 *
 * Purpose:
 *
 *      Control how many times the message is printed during module init.
 *
 * Default value:
 *
 *      3
 *
 * Usage:
 *
 *      sudo insmod simple_param_drv.ko repeat_count=5
 *
 * Permission:
 *
 *      0444
 *
 * Meaning:
 *
 *      User space can read this parameter from sysfs.
 *      User space cannot modify it after the module is loaded.
 *
 * This is allowed:
 *
 *      cat /sys/module/simple_param_drv/parameters/repeat_count
 *
 * This is not allowed:
 *
 *      echo 5 > /sys/module/simple_param_drv/parameters/repeat_count
 */
static int repeat_count = 3;

/*
 * module_param(name, type, permission)
 *
 * Parameter 1:
 *
 *      repeat_count
 *
 *      This is the module parameter name.
 *
 * Parameter 2:
 *
 *      int
 *
 *      This is the parameter type.
 *
 * Parameter 3:
 *
 *      0444
 *
 *      This is the sysfs permission.
 */
module_param(repeat_count, int, 0444);

/*
 * MODULE_PARM_DESC()
 *
 * This macro describes a module parameter.
 *
 * You can view this description by using:
 *
 *      modinfo simple_param_drv.ko
 */
MODULE_PARM_DESC(repeat_count, "How many times to print the message during module init");

/*
 * debug_enable
 *
 * Type:
 *
 *      bool
 *
 * Purpose:
 *
 *      Control whether debug logs are enabled.
 *
 * Default value:
 *
 *      true
 *
 * Usage:
 *
 *      sudo insmod simple_param_drv.ko debug_enable=0
 *      sudo insmod simple_param_drv.ko debug_enable=1
 *
 * Permission:
 *
 *      0644
 *
 * Meaning:
 *
 *      root can modify this parameter after the module is loaded.
 *      normal users can read this parameter.
 *
 * Runtime update examples:
 *
 *      echo 0 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
 *      echo 1 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
 */
static bool debug_enable = true;

module_param(debug_enable, bool, 0644);
MODULE_PARM_DESC(debug_enable, "Enable or disable debug log");

/*
 * message
 *
 * Type:
 *
 *      charp
 *
 * charp means char pointer, so this parameter is a string.
 *
 * Default value:
 *
 *      "hello from default message"
 *
 * Usage:
 *
 *      sudo insmod simple_param_drv.ko message="hello_kernel"
 *
 * Note:
 *
 * Strings with spaces may require careful shell quoting.
 *
 * For beginner testing, it is easier to use underscores first:
 *
 *      message="hello_kernel"
 *
 * instead of:
 *
 *      message="hello kernel"
 *
 * Permission:
 *
 *      0444
 *
 * Meaning:
 *
 *      This parameter can be read after the module is loaded,
 *      but it cannot be modified at runtime.
 */
static char *message = "hello from default message";

module_param(message, charp, 0444);
MODULE_PARM_DESC(message, "Message string printed during module init");

/*
 * runtime_value
 *
 * Type:
 *
 *      int
 *
 * Purpose:
 *
 *      Demonstrate an integer module parameter that can be modified
 *      through sysfs after the module is loaded.
 *
 * Default value:
 *
 *      100
 *
 * Set it during insmod:
 *
 *      sudo insmod simple_param_drv.ko runtime_value=777
 *
 * Modify it after the module is loaded:
 *
 *      echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
 *
 * Read it from sysfs:
 *
 *      cat /sys/module/simple_param_drv/parameters/runtime_value
 */
static int runtime_value = 100;

module_param(runtime_value, int, 0644);
MODULE_PARM_DESC(runtime_value, "Runtime writable integer value");

/*
 * values
 *
 * Type:
 *
 *      int array
 *
 * Purpose:
 *
 *      Demonstrate a module parameter array.
 *
 * Usage:
 *
 *      sudo insmod simple_param_drv.ko values=10,20,30
 *
 * values_count records how many elements were passed by user space.
 *
 * For example:
 *
 *      values=10,20,30
 *
 * normally makes:
 *
 *      values_count = 3
 */
static int values[MAX_VALUES] = { 1, 2, 3 };
static int values_count = 3;

/*
 * module_param_array(name, type, nump, permission)
 *
 * Parameter 1:
 *
 *      values
 *
 *      This is the array parameter name.
 *
 * Parameter 2:
 *
 *      int
 *
 *      This is the type of each array element.
 *
 * Parameter 3:
 *
 *      &values_count
 *
 *      The kernel writes the actual number of received elements
 *      into this variable.
 *
 * Parameter 4:
 *
 *      0444
 *
 *      This makes the sysfs parameter read-only.
 */
module_param_array(values, int, &values_count, 0444);
MODULE_PARM_DESC(values, "Integer array parameter, example: values=1,2,3");

/*
 * print_current_parameters()
 *
 * This helper function prints all current parameter values
 * to the kernel log.
 *
 * Both module init and module exit call this helper.
 *
 * This helps you observe in dmesg:
 *
 *      Whether parameters were passed correctly
 *      Whether runtime-writable parameters were modified
 */
static void print_current_parameters(const char *stage)
{
    /*
     * i is the array index.
     */
    int i;

    /*
     * sum is used to calculate the sum of the values array.
     *
     * This only demonstrates that a driver can use module parameters
     * to perform initialization logic.
     */
    int sum = 0;

    /*
     * stage indicates whether this print happens during init or exit.
     */
    pr_info("simple_param: ===== %s =====\n", stage);

    /*
     * Print repeat_count.
     */
    pr_info("simple_param: repeat_count=%d\n", repeat_count);

    /*
     * Print debug_enable.
     *
     * When bool is printed with %d:
     *
     *      false -> 0
     *      true  -> 1
     */
    pr_info("simple_param: debug_enable=%d\n", debug_enable ? 1 : 0);

    /*
     * Print message.
     *
     * In normal usage, message should not be NULL.
     *
     * However, a defensive check makes the code safer.
     */
    pr_info("simple_param: message=\"%s\"\n",
            message ? message : "(null)");

    /*
     * Print runtime_value.
     */
    pr_info("simple_param: runtime_value=%d\n", runtime_value);

    /*
     * Print values_count.
     */
    pr_info("simple_param: values_count=%d\n", values_count);

    /*
     * Print each element in the values array.
     */
    for (i = 0; i < values_count && i < MAX_VALUES; i++) {
        pr_info("simple_param: values[%d]=%d\n", i, values[i]);
        sum += values[i];
    }

    /*
     * Print the sum of the values array.
     */
    pr_info("simple_param: values sum=%d\n", sum);
}

/*
 * simple_param_init()
 *
 * This function is executed when the module is inserted by insmod.
 *
 * Important:
 *
 * Module parameters are parsed before the init function runs.
 *
 * This means:
 *
 *      sudo insmod simple_param_drv.ko repeat_count=5
 *
 * When simple_param_init() starts running:
 *
 *      repeat_count is already 5
 */
static int __init simple_param_init(void)
{
    /*
     * i is the loop index.
     */
    int i;

    /*
     * Validate repeat_count.
     *
     * This is an important driver habit.
     *
     * Module parameters come from user space.
     * The driver should not blindly trust that they are always reasonable.
     *
     * For example:
     *
     *      sudo insmod simple_param_drv.ko repeat_count=-1
     *      sudo insmod simple_param_drv.ko repeat_count=999999
     *
     * Without validation, the driver may behave incorrectly.
     */
    if (repeat_count < 0 || repeat_count > 20) {
        pr_err("simple_param: invalid repeat_count=%d, valid range is 0~20\n",
               repeat_count);
        return -EINVAL;
    }

    /*
     * Validate values_count.
     *
     * Normally, module_param_array() should not allow it to exceed
     * MAX_VALUES.
     *
     * This extra check is kept to help beginners understand that
     * drivers should validate external input.
     */
    if (values_count < 0 || values_count > MAX_VALUES) {
        pr_err("simple_param: invalid values_count=%d\n", values_count);
        return -EINVAL;
    }

    /*
     * Print module loaded.
     */
    pr_info("simple_param: module loaded\n");

    /*
     * Print all current parameters.
     */
    print_current_parameters("module init parameters");

    /*
     * Print the message repeat_count times.
     *
     * This demonstrates that a driver can change its initialization
     * behavior based on module parameters.
     */
    for (i = 0; i < repeat_count; i++) {
        /*
         * Print the debug message only when debug_enable is true.
         */
        if (debug_enable) {
            pr_info("simple_param: debug message[%d]: %s\n",
                    i,
                    message ? message : "(null)");
        }
    }

    /*
     * Return 0 to indicate module initialization success.
     */
    return 0;
}

/*
 * simple_param_exit()
 *
 * This function is executed when the module is removed by rmmod.
 *
 * This function prints the current parameters again.
 *
 * This allows you to test runtime-writable parameters:
 *
 *      echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
 *
 * Then, during rmmod, check dmesg.
 *
 * You should see runtime_value become 999 in the exit-stage log.
 */
static void __exit simple_param_exit(void)
{
    /*
     * Print all current parameters during module exit.
     */
    print_current_parameters("module exit parameters");

    /*
     * Print module unloaded.
     */
    pr_info("simple_param: module unloaded\n");
}

/*
 * Tell the kernel to execute simple_param_init() when insmod is used.
 */
module_init(simple_param_init);

/*
 * Tell the kernel to execute simple_param_exit() when rmmod is used.
 */
module_exit(simple_param_exit);

/*
 * Declare the module license.
 */
MODULE_LICENSE("GPL");

/*
 * Declare the module author.
 */
MODULE_AUTHOR("Zale Study Example");

/*
 * Declare the module description.
 */
MODULE_DESCRIPTION("Simple Linux kernel module parameter example for Raspberry Pi 5 study");
