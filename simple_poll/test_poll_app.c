/*
 * test_poll_app.c
 *
 * This is a user-space poll test application.
 *
 * Purpose:
 *
 * 1. Open /dev/simple_poll.
 * 2. Call poll() and wait until the driver has data available.
 * 3. After poll() returns, check whether revents contains POLLIN.
 * 4. If POLLIN is set, call read() to get the data from the driver.
 *
 * ------------------------------------------------------------
 *
 * Test method:
 *
 * Terminal 1:
 *
 *      sudo ./test_poll_app
 *
 * Terminal 2:
 *
 *      echo "hello poll" | sudo tee /dev/simple_poll
 *
 * Expected result:
 *
 *      Terminal 1 waits inside poll().
 *      Terminal 2 writes data to the driver.
 *      The driver wakes up Terminal 1.
 *      Terminal 1 calls read() and prints the received data.
 *
 * ------------------------------------------------------------
 *
 * Basic poll concept:
 *
 * poll() is useful when user space does not want to keep checking
 * a device repeatedly.
 *
 * Instead of doing this:
 *
 *      while (1) {
 *          read(fd, ...);
 *          sleep(...);
 *      }
 *
 * user space can do this:
 *
 *      poll()
 *          ↓
 *      wait until the driver reports an event
 *          ↓
 *      read()
 *
 * In this example, the event we care about is:
 *
 *      POLLIN
 *
 * POLLIN means:
 *
 *      This fd has data available for reading.
 */

#include <stdio.h>      /* printf, perror */
#include <stdlib.h>     /* EXIT_SUCCESS, EXIT_FAILURE */
#include <string.h>     /* memset */
#include <fcntl.h>      /* open, O_RDWR */
#include <unistd.h>     /* read, close */
#include <poll.h>       /* poll, struct pollfd, POLLIN */
#include <errno.h>      /* errno */

/*
 * DEVICE_PATH is the device node created by the driver.
 *
 * After the driver is loaded successfully, this path should exist:
 *
 *      /dev/simple_poll
 */
#define DEVICE_PATH "/dev/simple_poll"

/*
 * READ_BUFFER_SIZE is the size of the user-space read buffer.
 *
 * This should match or be large enough for the messages used in this test.
 */
#define READ_BUFFER_SIZE 256

int main(void)
{
    /*
     * fd is the file descriptor.
     *
     * If open() succeeds, Linux returns a non-negative integer.
     *
     * Later, poll(), read(), and close() all use this fd to operate
     * on the device.
     */
    int fd;

    /*
     * pfd is a pollfd structure.
     *
     * When user space calls poll(), it must tell the kernel:
     *
     *      Which fd should be monitored?
     *      Which events should be monitored?
     *
     * struct pollfd contains:
     *
     *      fd:
     *          The file descriptor to monitor.
     *
     *      events:
     *          The events user space is interested in.
     *
     *      revents:
     *          The events that actually happened.
     */
    struct pollfd pfd;

    /*
     * read_buffer is used to receive data read back from the driver.
     *
     * We allocate READ_BUFFER_SIZE + 1 bytes.
     *
     * The extra 1 byte is used for the C string terminator '\0',
     * so the buffer can be printed safely with printf("%s").
     */
    char read_buffer[READ_BUFFER_SIZE + 1];

    /*
     * ret stores the return value of poll().
     *
     * poll() returns:
     *
     *      > 0 : number of file descriptors with events
     *      = 0 : timeout
     *      < 0 : error
     */
    int ret;

    /*
     * read_ret stores the return value of read().
     *
     * read() returns ssize_t:
     *
     *      > 0 : number of bytes actually read
     *      = 0 : no data or EOF
     *      < 0 : error
     */
    ssize_t read_ret;

    /*
     * Open /dev/simple_poll.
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
     * 2. /dev/simple_poll does not exist.
     * 3. Permission is denied, so you may need to run the app with sudo.
     */
    if (fd < 0) {
        perror("open");
        return EXIT_FAILURE;
    }

    /*
     * Clear the pollfd structure first.
     *
     * This avoids keeping unexpected old values in the structure.
     */
    memset(&pfd, 0, sizeof(pfd));

    /*
     * Set the fd that poll() should monitor.
     */
    pfd.fd = fd;

    /*
     * events tells the kernel which events user space cares about.
     *
     * POLLIN means:
     *
     *      I want to know when this fd becomes readable.
     *
     * In the kernel driver, this corresponds to returning:
     *
     *      EPOLLIN | EPOLLRDNORM
     *
     * from the driver's .poll function.
     */
    pfd.events = POLLIN;

    /*
     * revents is filled by the kernel after poll() returns.
     *
     * It tells user space which events actually happened.
     *
     * Clearing it before poll() makes the initial state clear.
     */
    pfd.revents = 0;

    /*
     * Print test instructions.
     */
    printf("Waiting for data from %s ...\n", DEVICE_PATH);
    printf("Open another terminal and run:\n");
    printf("  echo \"hello poll\" | sudo tee %s\n", DEVICE_PATH);

    /*
     * Start waiting for events by calling poll().
     *
     * Parameters:
     *
     * &pfd:
     *      The pollfd array to monitor.
     *
     * 1:
     *      The number of fds in the array.
     *      This example monitors only one fd.
     *
     * -1:
     *      Timeout value in milliseconds.
     *
     *      -1 means wait forever until:
     *
     *          an event happens
     *          or the process is interrupted by a signal
     *
     * Return value:
     *
     *      > 0:
     *          At least one fd has an event.
     *
     *      = 0:
     *          Timeout happened.
     *          In this example, timeout is -1, so this normally
     *          should not happen.
     *
     *      < 0:
     *          Error happened.
     */
    ret = poll(&pfd, 1, -1);

    /*
     * poll() failed.
     *
     * One common reason is that the process was interrupted by a signal.
     */
    if (ret < 0) {
        perror("poll");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * ret == 0 means timeout.
     *
     * Because this example uses timeout = -1, this should normally
     * not happen.
     */
    if (ret == 0) {
        printf("poll timeout\n");
        close(fd);
        return EXIT_FAILURE;
    }

    /*
     * poll() returned a positive value.
     *
     * This means at least one monitored fd has an event.
     *
     * Next, check pfd.revents to know which event happened.
     */
    printf("poll returned, revents=0x%x\n", pfd.revents);

    /*
     * Check whether POLLIN is set.
     *
     * POLLIN means:
     *
     *      The driver tells user space that data is now available
     *      and read() can be called.
     */
    if (pfd.revents & POLLIN) {
        /*
         * Clear the read buffer.
         *
         * This makes printf("%s") safer later.
         */
        memset(read_buffer, 0, sizeof(read_buffer));

        /*
         * Call read() to get data from the driver.
         *
         * This enters the kernel driver's .read function.
         *
         * READ_BUFFER_SIZE is the maximum number of bytes we want to read.
         */
        read_ret = read(fd, read_buffer, READ_BUFFER_SIZE);

        /*
         * read() failed.
         */
        if (read_ret < 0) {
            perror("read");
            close(fd);
            return EXIT_FAILURE;
        }

        /*
         * Add the C string terminator manually.
         *
         * read_ret is the number of bytes actually read.
         *
         * After adding '\0', read_buffer can be printed safely as a string.
         */
        read_buffer[read_ret] = '\0';

        /*
         * Print the data read from the driver.
         */
        printf("Read %zd bytes: %s", read_ret, read_buffer);
    } else {
        /*
         * poll() returned, but the event is not POLLIN.
         *
         * In real applications, other possible events include:
         *
         *      POLLERR:
         *          An error happened.
         *
         *      POLLHUP:
         *          The device was disconnected or hung up.
         *
         *      POLLNVAL:
         *          The fd is invalid.
         */
        printf("poll returned, but POLLIN is not set\n");
    }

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
