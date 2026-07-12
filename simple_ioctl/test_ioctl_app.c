/*
 * test_ioctl_app.c
 *
 * This is a user-space ioctl test application.
 *
 * It opens:
 *
 *      /dev/simple_ioctl
 *
 * Then it tests three ioctl commands:
 *
 * 1. SIMPLE_IOCTL_SET_VALUE
 * 2. SIMPLE_IOCTL_GET_VALUE
 * 3. SIMPLE_IOCTL_RESET
 *
 * ------------------------------------------------------------
 *
 * Important:
 *
 * This program is not kernel code.
 *
 * It is a normal C program running in Linux user space.
 *
 * The communication flow is:
 *
 *      user-space app
 *          ↓
 *      ioctl(fd, command, argument)
 *          ↓
 *      Linux kernel
 *          ↓
 *      simple_ioctl_drv.c
 *          ↓
 *      driver's .unlocked_ioctl function
 *
 * ------------------------------------------------------------
 *
 * Test flow:
 *
 * 1. Open /dev/simple_ioctl.
 *
 * 2. Send value 1234 to the driver by using:
 *
 *      SIMPLE_IOCTL_SET_VALUE
 *
 * 3. Read the value back from the driver by using:
 *
 *      SIMPLE_IOCTL_GET_VALUE
 *
 * 4. Reset the driver's internal value by using:
 *
 *      SIMPLE_IOCTL_RESET
 *
 * 5. Read the value again.
 *
 * Expected result:
 *
 *      SET_VALUE: 1234
 *      GET_VALUE: 1234
 *      RESET
 *      GET_VALUE after RESET: 0
 */

#include <stdio.h>          /* printf, perror */
#include <stdlib.h>         /* EXIT_SUCCESS, EXIT_FAILURE */
#include <fcntl.h>          /* open, O_RDWR */
#include <unistd.h>         /* close */
#include <sys/ioctl.h>      /* ioctl */
#include "simple_ioctl.h"   /* ioctl command definitions shared with the driver */

/*
 * DEVICE_PATH is the device node created by the kernel driver.
 *
 * After the kernel driver is loaded successfully, you should see:
 *
 *      /dev/simple_ioctl
 */
#define DEVICE_PATH "/dev/simple_ioctl"

int main(void)
{
    /*
     * fd is the file descriptor.
     *
     * After user space opens /dev/simple_ioctl, the kernel returns
     * a file descriptor.
     *
     * Later, ioctl() and close() use this fd to operate on the driver.
     */
    int fd;

    /*
     * set_value is the value that will be sent to the driver.
     *
     * In this example, we will ask the driver to store:
     *
     *      1234
     */
    int set_value = 1234;

    /*
     * get_value is used to receive the value returned by the driver.
     *
     * The driver will copy its internal driver_value into this variable
     * when SIMPLE_IOCTL_GET_VALUE is used.
     */
    int get_value = 0;

    /*
     * Open /dev/simple_ioctl.
     *
     * O_RDWR means:
     *
     *      Open the device for both reading and writing.
     *
     * Although this example does not implement normal read() and write(),
     * ioctl drivers are commonly opened with O_RDWR because ioctl may
     * conceptually read from and write to the device state.
     */
    fd = open(DEVICE_PATH, O_RDWR);

    /*
     * open() returns -1 on failure.
     *
     * Common reasons:
     *
     * 1. The driver has not been loaded by insmod.
     * 2. /dev/simple_ioctl does not exist.
     * 3. Permission is denied, so you may need to run the app with sudo.
     */
    if (fd < 0) {
        perror("open");
        return EXIT_FAILURE;
    }

    /*
     * Print the value that will be sent to the driver.
     */
    printf("SET_VALUE: %d\n", set_value);

    /*
     * Call ioctl() with SIMPLE_IOCTL_SET_VALUE.
     *
     * ioctl() parameters:
     *
     * fd:
     *      The file descriptor returned by open().
     *
     * SIMPLE_IOCTL_SET_VALUE:
     *      The ioctl command.
     *
     * &set_value:
     *      A pointer to the data passed to the driver.
     *
     * Important:
     *
     * In the kernel driver, this pointer is a user-space pointer.
     *
     * The driver must not directly dereference it.
     *
     * The driver should use:
     *
     *      copy_from_user()
     *
     * to copy the value safely from user space to kernel space.
     */
    if (ioctl(fd, SIMPLE_IOCTL_SET_VALUE, &set_value) < 0) {
        perror("ioctl SET_VALUE");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * Call ioctl() with SIMPLE_IOCTL_GET_VALUE.
     *
     * This asks the driver to return its current internal value.
     *
     * The driver will copy driver_value into get_value.
     *
     * In the kernel driver, this should be done with:
     *
     *      copy_to_user()
     */
    if (ioctl(fd, SIMPLE_IOCTL_GET_VALUE, &get_value) < 0) {
        perror("ioctl GET_VALUE");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * Print the value read back from the driver.
     *
     * If SET_VALUE worked correctly, this should print:
     *
     *      1234
     */
    printf("GET_VALUE: %d\n", get_value);

    /*
     * Call ioctl() with SIMPLE_IOCTL_RESET.
     *
     * This command does not need to pass any data.
     *
     * It only tells the driver:
     *
     *      Reset the internal driver value to 0.
     *
     * Therefore, the third ioctl argument is not needed here.
     */
    printf("RESET\n");

    if (ioctl(fd, SIMPLE_IOCTL_RESET) < 0) {
        perror("ioctl RESET");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * After RESET, call SIMPLE_IOCTL_GET_VALUE again.
     *
     * Expected result:
     *
     *      get_value should become 0
     */
    if (ioctl(fd, SIMPLE_IOCTL_GET_VALUE, &get_value) < 0) {
        perror("ioctl GET_VALUE after RESET");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * Print the value after reset.
     */
    printf("GET_VALUE after RESET: %d\n", get_value);

    /*
     * Close the device.
     *
     * This enters the driver's .release function.
     */
    close(fd);

    /*
     * Return EXIT_SUCCESS to indicate that the test application
     * finished successfully.
     */
    return EXIT_SUCCESS;
}
