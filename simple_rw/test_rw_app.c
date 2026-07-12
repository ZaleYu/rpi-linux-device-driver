/*
 * test_rw_app.c
 *
 * This is a user-space test application for the simple_rw driver.
 *
 * Purpose:
 *
 * 1. Open /dev/simple_rw.
 * 2. Write a string to the driver.
 * 3. Close the device.
 * 4. Reopen /dev/simple_rw.
 * 5. Read back the string that was written to the driver.
 *
 * ------------------------------------------------------------
 *
 * Why close and reopen after write?
 *
 * Because read() and write() both use the file position.
 *
 * For beginners, reopening the device makes the test flow easier
 * to understand because the file position starts from 0 again.
 *
 * Test flow:
 *
 *      user-space app
 *          ↓
 *      open("/dev/simple_rw")
 *          ↓
 *      write()
 *          ↓
 *      driver .write()
 *          ↓
 *      close()
 *          ↓
 *      reopen("/dev/simple_rw")
 *          ↓
 *      read()
 *          ↓
 *      driver .read()
 */

#include <stdio.h>      /* printf, perror */
#include <stdlib.h>     /* EXIT_SUCCESS, EXIT_FAILURE */
#include <string.h>     /* strlen, memset */
#include <fcntl.h>      /* open, O_RDWR */
#include <unistd.h>     /* read, write, close */

/*
 * DEVICE_PATH is the device node created by the kernel driver.
 *
 * After the driver is loaded successfully, this path should exist:
 *
 *      /dev/simple_rw
 */
#define DEVICE_PATH "/dev/simple_rw"

/*
 * READ_BUFFER_SIZE is the size of the user-space read buffer.
 *
 * Here we use 256 bytes, which matches the internal buffer size
 * used by the driver.
 */
#define READ_BUFFER_SIZE 256

int main(void)
{
    /*
     * fd is the file descriptor.
     *
     * If open() succeeds, Linux returns a non-negative integer.
     *
     * Later, read(), write(), and close() all use this fd to operate
     * on the device.
     */
    int fd;

    /*
     * message is the string that will be written to the driver.
     */
    const char *message = "Hello from user-space app\n";

    /*
     * read_buffer is used to store data read back from the driver.
     *
     * We allocate READ_BUFFER_SIZE + 1 bytes.
     *
     * The extra 1 byte is used for the C string terminator '\0'.
     */
    char read_buffer[READ_BUFFER_SIZE + 1];

    /*
     * ret stores the return value of read() or write().
     *
     * read() and write() return ssize_t:
     *
     *      > 0 : number of bytes actually processed
     *      = 0 : no data or EOF
     *      < 0 : error
     */
    ssize_t ret;

    /*
     * Open the device for the first time.
     *
     * This open is used for writing data to the driver.
     *
     * O_RDWR means:
     *
     *      Open the device for both reading and writing.
     */
    fd = open(DEVICE_PATH, O_RDWR);

    /*
     * open() returns -1 on failure.
     *
     * Common reasons:
     *
     * 1. The driver has not been loaded by insmod.
     * 2. /dev/simple_rw does not exist.
     * 3. Permission is denied, so you may need to run the app with sudo.
     */
    if (fd < 0) {
        perror("open for write");
        return EXIT_FAILURE;
    }

    /*
     * Print the string that will be written to the driver.
     */
    printf("Write to driver: %s", message);

    /*
     * write() enters the driver's .write function.
     *
     * Parameters:
     *
     * fd:
     *      The opened device file descriptor.
     *
     * message:
     *      The user-space buffer to write.
     *
     * strlen(message):
     *      The number of bytes to write.
     *
     * Note:
     *
     * strlen() does not include the final '\0' string terminator.
     */
    ret = write(fd, message, strlen(message));

    /*
     * write() returns a negative value on failure.
     */
    if (ret < 0) {
        perror("write");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * Print how many bytes were actually written.
     */
    printf("write() returned %zd bytes\n", ret);

    /*
     * Close the device.
     *
     * This triggers the driver's .release function.
     */
    close(fd);

    /*
     * Open the device for the second time.
     *
     * This open is used for reading data back from the driver.
     *
     * After reopening, the file position starts from 0 again.
     */
    fd = open(DEVICE_PATH, O_RDWR);

    /*
     * Check whether the second open() succeeded.
     */
    if (fd < 0) {
        perror("open for read");
        return EXIT_FAILURE;
    }

    /*
     * Clear read_buffer before reading data.
     *
     * This makes printf("%s") safer later because the buffer is already
     * filled with '\0'.
     */
    memset(read_buffer, 0, sizeof(read_buffer));

    /*
     * read() enters the driver's .read function.
     *
     * Parameters:
     *
     * fd:
     *      The opened device file descriptor.
     *
     * read_buffer:
     *      The user-space buffer used to receive data.
     *
     * READ_BUFFER_SIZE:
     *      The maximum number of bytes we want to read.
     */
    ret = read(fd, read_buffer, READ_BUFFER_SIZE);

    /*
     * read() returns a negative value on failure.
     */
    if (ret < 0) {
        perror("read");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * Add the C string terminator manually.
     *
     * ret is the number of bytes actually read.
     *
     * After adding '\0', read_buffer can be printed safely as a C string
     * by using:
     *
     *      printf("%s", read_buffer)
     */
    read_buffer[ret] = '\0';

    /*
     * Print the data read back from the driver.
     */
    printf("Read from driver: %s", read_buffer);

    /*
     * Print how many bytes were actually read.
     */
    printf("read() returned %zd bytes\n", ret);

    /*
     * Close the device.
     *
     * This triggers the driver's .release function again.
     */
    close(fd);

    /*
     * Return EXIT_SUCCESS to indicate that the test application
     * finished successfully.
     */
    return EXIT_SUCCESS;
}
