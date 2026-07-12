/*
 * simple_ioctl.h
 *
 * This header file is shared by:
 *
 * 1. The kernel driver.
 * 2. The user-space test application.
 *
 * ------------------------------------------------------------
 *
 * Why do we share this header?
 *
 * Because ioctl command numbers must be exactly the same between
 * the kernel driver and the user-space application.
 *
 * If the driver defines one set of ioctl commands, but the user-space
 * application defines another set, the command numbers may not match.
 *
 * When that happens, the driver may reject the command or execute
 * the wrong operation.
 *
 * ------------------------------------------------------------
 *
 * In this example:
 *
 *      simple_ioctl_drv.c
 *          includes this header from kernel space.
 *
 *      test_ioctl_app.c
 *          includes this header from user space.
 *
 * Both sides use the same command definitions:
 *
 *      SIMPLE_IOCTL_SET_VALUE
 *      SIMPLE_IOCTL_GET_VALUE
 *      SIMPLE_IOCTL_RESET
 */

#ifndef SIMPLE_IOCTL_H
#define SIMPLE_IOCTL_H

/*
 * _IO / _IOR / _IOW / _IOWR are ioctl command encoding macros.
 *
 * They are defined in ioctl-related headers.
 *
 * User space normally uses:
 *
 *      <sys/ioctl.h>
 *
 * Kernel space normally uses:
 *
 *      <linux/ioctl.h>
 *
 * To make this same header usable by both kernel code and user-space code,
 * we use __KERNEL__ to check who is including this file.
 *
 * __KERNEL__ is defined when this header is included from kernel code.
 */
#ifdef __KERNEL__
#include <linux/ioctl.h>
#else
#include <sys/ioctl.h>
#endif

/*
 * SIMPLE_IOCTL_MAGIC
 *
 * This is the ioctl magic number.
 *
 * The magic number is used as part of the ioctl command encoding.
 *
 * Purpose:
 *
 *      Help identify which driver this group of ioctl commands belongs to.
 *
 * In this example, we use:
 *
 *      'S'
 *
 * because this is a "Simple" ioctl driver.
 *
 * Important:
 *
 * This is not encryption.
 * This is not a security mechanism.
 * It is only part of the ioctl command number format.
 */
#define SIMPLE_IOCTL_MAGIC 'S'

/*
 * SIMPLE_IOCTL_SET_VALUE
 *
 * _IOW means:
 *
 *      I/O Write
 *
 * From the user-space application's point of view:
 *
 *      user space writes data to the kernel driver
 *
 * This command sends one int value from the user-space application
 * to the kernel driver.
 *
 * Macro format:
 *
 *      _IOW(type, number, data_type)
 *
 * Parameter explanation:
 *
 * SIMPLE_IOCTL_MAGIC:
 *      The magic number of this ioctl command group.
 *
 * 1:
 *      The command number.
 *
 * int:
 *      The data type passed from user space to the driver.
 *
 * In the driver, this command is handled by:
 *
 *      SIMPLE_IOCTL_SET_VALUE
 *
 * and the driver should use copy_from_user() to read the int value
 * from the user-space pointer.
 */
#define SIMPLE_IOCTL_SET_VALUE _IOW(SIMPLE_IOCTL_MAGIC, 1, int)

/*
 * SIMPLE_IOCTL_GET_VALUE
 *
 * _IOR means:
 *
 *      I/O Read
 *
 * From the user-space application's point of view:
 *
 *      user space reads data from the kernel driver
 *
 * This command reads one int value from the kernel driver back
 * to the user-space application.
 *
 * Macro format:
 *
 *      _IOR(type, number, data_type)
 *
 * Parameter explanation:
 *
 * SIMPLE_IOCTL_MAGIC:
 *      The magic number of this ioctl command group.
 *
 * 2:
 *      The command number.
 *
 * int:
 *      The data type returned from the driver to user space.
 *
 * In the driver, this command is handled by:
 *
 *      SIMPLE_IOCTL_GET_VALUE
 *
 * and the driver should use copy_to_user() to write the int value
 * back to the user-space pointer.
 */
#define SIMPLE_IOCTL_GET_VALUE _IOR(SIMPLE_IOCTL_MAGIC, 2, int)

/*
 * SIMPLE_IOCTL_RESET
 *
 * _IO means:
 *
 *      This ioctl command does not transfer data.
 *
 * From the user-space application's point of view:
 *
 *      user space only sends a command to the kernel driver
 *
 * There is no input buffer and no output buffer.
 *
 * This command tells the driver:
 *
 *      Reset the internal driver value to 0.
 *
 * Macro format:
 *
 *      _IO(type, number)
 *
 * Parameter explanation:
 *
 * SIMPLE_IOCTL_MAGIC:
 *      The magic number of this ioctl command group.
 *
 * 3:
 *      The command number.
 */
#define SIMPLE_IOCTL_RESET _IO(SIMPLE_IOCTL_MAGIC, 3)

#endif /* SIMPLE_IOCTL_H */
