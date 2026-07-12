/*
 * test_private_app.c
 *
 * This is a user-space test application.
 *
 * Purpose:
 *
 *      Test file->private_data inside the driver.
 *
 * ------------------------------------------------------------
 *
 * Why do we need this application?
 *
 * Because file->private_data is created once for each open().
 *
 * If you test with shell commands:
 *
 *      echo "hello" > /dev/simple_private
 *      cat /dev/simple_private
 *
 * these are actually two different open operations.
 *
 * The echo command does:
 *
 *      open -> write -> close
 *
 * When close happens, the driver's release() function frees
 * that file's private_data.
 *
 * The cat command does:
 *
 *      open -> read -> close
 *
 * This creates a new private_data object.
 *
 * Therefore, cat will not see the private_data content created
 * by the previous echo command.
 *
 * ------------------------------------------------------------
 *
 * The clearest way to test file->private_data is to write a C app
 * and keep the same file descriptor:
 *
 *      open
 *      write
 *      read
 *      close
 *
 * This application opens the same device twice:
 *
 *      fd1 = open("/dev/simple_private", ...)
 *      fd2 = open("/dev/simple_private", ...)
 *
 * The driver should create two different private_data objects:
 *
 *      fd1 -> ctx1
 *      fd2 -> ctx2
 *
 * Then this application writes different messages to fd1 and fd2.
 *
 * If file->private_data works correctly:
 *
 *      fd1 reads back "message for fd1"
 *      fd2 reads back "message for fd2"
 */

#include <stdio.h>      /* printf, perror */
#include <stdlib.h>     /* EXIT_SUCCESS, EXIT_FAILURE */
#include <string.h>     /* memset, strlen */
#include <fcntl.h>      /* open, O_RDWR */
#include <unistd.h>     /* read, write, close */

/*
 * DEVICE_PATH is the device node created by the driver.
 *
 * After the driver is loaded successfully, this path should exist:
 *
 *      /dev/simple_private
 */
#define DEVICE_PATH "/dev/simple_private"

/*
 * READ_BUFFER_SIZE is the size of the user-space read buffer.
 *
 * This should be large enough to hold the messages used in this test.
 */
#define READ_BUFFER_SIZE 256

/*
 * read_from_fd()
 *
 * This helper reads data from a specific fd and prints the result.
 *
 * Parameters:
 *
 * fd:
 *      The file descriptor to read from.
 *
 * tag:
 *      A label used in printf() output.
 *      This helps us know whether the data is read from fd1 or fd2.
 *
 * Return value:
 *
 *      0  : success
 *      -1 : failure
 */
static int read_from_fd(int fd, const char *tag)
{
    /*
     * read_buffer is used to receive data returned by the driver.
     *
     * The driver copies data to this buffer through read().
     */
    char read_buffer[READ_BUFFER_SIZE];

    /*
     * ret stores the return value of read().
     *
     * read() returns ssize_t:
     *
     *      > 0 : number of bytes actually read
     *      = 0 : EOF, no more data to read
     *      < 0 : error
     */
    ssize_t ret;

    /*
     * Clear the buffer before reading.
     *
     * This makes the later printf("%s") safer because the buffer
     * already contains '\0'.
     */
    memset(read_buffer, 0, sizeof(read_buffer));

    /*
     * Read data from the current fd.
     *
     * This enters the driver's simple_private_read() function.
     *
     * sizeof(read_buffer) - 1 is used because we want to reserve
     * one byte for the final C string terminator '\0'.
     */
    ret = read(fd, read_buffer, sizeof(read_buffer) - 1);
    if (ret < 0) {
        perror("read");
        return -1;
    }

    /*
     * Add the C string terminator manually.
     *
     * ret is the number of bytes actually read.
     *
     * After adding '\0', read_buffer can be printed safely as a string.
     */
    read_buffer[ret] = '\0';

    /*
     * Print the data read from this fd.
     */
    printf("%s read %zd bytes: \"%s\"\n", tag, ret, read_buffer);

    /*
     * Return 0 to indicate success.
     */
    return 0;
}

/*
 * write_to_fd()
 *
 * This helper writes a string to a specific fd.
 *
 * Parameters:
 *
 * fd:
 *      The file descriptor to write to.
 *
 * tag:
 *      A label used in printf() output.
 *      This helps us know whether the data is written to fd1 or fd2.
 *
 * msg:
 *      The string to write into the driver.
 *
 * Return value:
 *
 *      0  : success
 *      -1 : failure
 */
static int write_to_fd(int fd, const char *tag, const char *msg)
{
    /*
     * ret stores the return value of write().
     *
     * write() returns ssize_t:
     *
     *      > 0 : number of bytes actually written
     *      = 0 : no data was written
     *      < 0 : error
     */
    ssize_t ret;

    /*
     * Write msg into the fd.
     *
     * This enters the driver's simple_private_write() function.
     *
     * strlen(msg) is the number of bytes to write.
     *
     * Note:
     *
     * strlen() does not include the final '\0' string terminator.
     */
    ret = write(fd, msg, strlen(msg));
    if (ret < 0) {
        perror("write");
        return -1;
    }

    /*
     * Print the write result.
     */
    printf("%s wrote %zd bytes: \"%s\"\n", tag, ret, msg);

    /*
     * Return 0 to indicate success.
     */
    return 0;
}

int main(void)
{
    /*
     * fd1 and fd2 are two different open instances.
     *
     * In the driver:
     *
     *      fd1 will get its own private_data object.
     *      fd2 will get its own private_data object.
     *
     * These two private_data objects should be independent.
     */
    int fd1;
    int fd2;

    /*
     * Open the device for the first time.
     *
     * In the driver, simple_private_open() creates ctx1 and stores it in:
     *
     *      file->private_data
     *
     * for fd1.
     */
    fd1 = open(DEVICE_PATH, O_RDWR);
    if (fd1 < 0) {
        perror("open fd1");
        return EXIT_FAILURE;
    }

    /*
     * Open the device for the second time.
     *
     * In the driver, simple_private_open() creates ctx2 and stores it in:
     *
     *      file->private_data
     *
     * for fd2.
     *
     * ctx2 and ctx1 are different memory objects.
     */
    fd2 = open(DEVICE_PATH, O_RDWR);
    if (fd2 < 0) {
        perror("open fd2");
        close(fd1);
        return EXIT_FAILURE;
    }

    /*
     * Print both file descriptors.
     *
     * fd1 and fd2 are just user-space integer handles.
     *
     * The important point is that the kernel has a different struct file
     * object for each open().
     */
    printf("Opened two file descriptors:\n");
    printf("  fd1 = %d\n", fd1);
    printf("  fd2 = %d\n", fd2);
    printf("\n");

    /*
     * Write data to fd1.
     *
     * This writes into fd1's private context:
     *
     *      fd1 -> ctx1->buffer
     */
    if (write_to_fd(fd1, "fd1", "message for fd1") < 0) {
        close(fd2);
        close(fd1);
        return EXIT_FAILURE;
    }

    /*
     * Write different data to fd2.
     *
     * This writes into fd2's private context:
     *
     *      fd2 -> ctx2->buffer
     */
    if (write_to_fd(fd2, "fd2", "message for fd2") < 0) {
        close(fd2);
        close(fd1);
        return EXIT_FAILURE;
    }

    printf("\n");

    /*
     * Read data back from fd1.
     *
     * Expected result:
     *
     *      message for fd1
     *
     * Reason:
     *
     *      fd1 has its own file->private_data.
     */
    if (read_from_fd(fd1, "fd1") < 0) {
        close(fd2);
        close(fd1);
        return EXIT_FAILURE;
    }

    /*
     * Read data back from fd2.
     *
     * Expected result:
     *
     *      message for fd2
     *
     * Reason:
     *
     *      fd2 has its own file->private_data.
     */
    if (read_from_fd(fd2, "fd2") < 0) {
        close(fd2);
        close(fd1);
        return EXIT_FAILURE;
    }

    printf("\n");

    /*
     * Read fd1 again.
     *
     * After the first read from fd1, fd1's file position has already
     * reached data_len.
     *
     * Therefore, the second read from fd1 should return 0.
     *
     * Return value 0 from read() means:
     *
     *      EOF, no more data to read
     */
    if (read_from_fd(fd1, "fd1 second read") < 0) {
        close(fd2);
        close(fd1);
        return EXIT_FAILURE;
    }

    /*
     * Close fd2.
     *
     * This enters the driver's simple_private_release() function.
     *
     * The driver should free fd2's private context:
     *
     *      ctx2
     */
    close(fd2);

    /*
     * Close fd1.
     *
     * This enters the driver's simple_private_release() function.
     *
     * The driver should free fd1's private context:
     *
     *      ctx1
     */
    close(fd1);

    /*
     * Return EXIT_SUCCESS to indicate that the test application
     * finished successfully.
     */
    return EXIT_SUCCESS;
}
