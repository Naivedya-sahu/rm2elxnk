#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <poll.h>

// Remarkable 2 specific defines
#define WACOM_PATH "/dev/input/event1"
#define TOUCH_PATH "/dev/input/event2"
#define SERVER_PORT 33333
#define MAX_DEVICES 2
#define PACKET_BUFFER_SIZE 1024

// Event types specific to Remarkable 2
#define RM2_PEN_EVENT 1
#define RM2_TOUCH_EVENT 2

struct rm_input_event {
    struct timeval time;
    uint16_t type;
    uint16_t code;
    int32_t value;
};

struct input_device {
    int fd;
    const char *path;
    const char *name;
    uint8_t device_type;
};

static struct input_device devices[MAX_DEVICES] = {
    {-1, WACOM_PATH, "wacom", RM2_PEN_EVENT},
    {-1, TOUCH_PATH, "touch", RM2_TOUCH_EVENT}
};

// Initialize device with proper error checking
static int init_device(struct input_device *device) {
    device->fd = open(device->path, O_RDONLY | O_NONBLOCK);
    if (device->fd < 0) {
        fprintf(stderr, "Failed to open %s at %s: %s\n", 
                device->name, device->path, strerror(errno));
        return -1;
    }

    // Test if device is readable
    struct input_event test;
    int ret = read(device->fd, &test, sizeof(test));
    if (ret < 0 && errno != EAGAIN) {
        fprintf(stderr, "Device %s is not readable: %s\n", 
                device->path, strerror(errno));
        close(device->fd);
        device->fd = -1;
        return -1;
    }

    return 0;
}

// Clean up resources
static void cleanup_devices(void) {
    for (int i = 0; i < MAX_DEVICES; i++) {
        if (devices[i].fd >= 0) {
            close(devices[i].fd);
            devices[i].fd = -1;
        }
    }
}

// Handle client connection with improved error handling
static int handle_client(int client_fd) {
    struct pollfd fds[MAX_DEVICES];
    uint8_t buffer[PACKET_BUFFER_SIZE];
    int active_devices = 0;

    // Setup poll structure for active devices
    for (int i = 0; i < MAX_DEVICES; i++) {
        if (devices[i].fd >= 0) {
            fds[active_devices].fd = devices[i].fd;
            fds[active_devices].events = POLLIN;
            active_devices++;
        }
    }

    while (1) {
        int poll_result = poll(fds, active_devices, -1);
        if (poll_result < 0) {
            if (errno == EINTR) continue;
            perror("Poll failed");
            return -1;
        }

        for (int i = 0; i < active_devices; i++) {
            if (!(fds[i].revents & POLLIN)) continue;

            struct rm_input_event event;
            ssize_t bytes_read = read(fds[i].fd, &event, sizeof(event));
            
            if (bytes_read != sizeof(event)) {
                if (errno == EAGAIN) continue;
                perror("Read error");
                return -1;
            }

            // Prepare packet: device_type + event data
            size_t packet_size = sizeof(uint8_t) + sizeof(event);
            if (packet_size > PACKET_BUFFER_SIZE) {
                fprintf(stderr, "Packet buffer too small\n");
                continue;
            }

            // Build packet
            buffer[0] = devices[i].device_type;
            memcpy(buffer + 1, &event, sizeof(event));

            // Send packet
            ssize_t bytes_sent = send(client_fd, buffer, packet_size, MSG_NOSIGNAL);
            if (bytes_sent != packet_size) {
                if (errno == EPIPE) return 0; // Client disconnected
                perror("Send error");
                return -1;
            }
        }
    }
}

int main(void) {
    // Initialize devices
    for (int i = 0; i < MAX_DEVICES; i++) {
        if (init_device(&devices[i]) < 0) {
            fprintf(stderr, "Warning: Failed to initialize %s\n", devices[i].name);
        }
    }

    // Create server socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Socket creation failed");
        cleanup_devices();
        return 1;
    }

    // Configure socket
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("Setsockopt failed");
        close(server_fd);
        cleanup_devices();
        return 1;
    }

    // Setup server address
    struct sockaddr_in server_addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(SERVER_PORT)
    };

    // Bind socket
    if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("Bind failed");
        close(server_fd);
        cleanup_devices();
        return 1;
    }

    // Listen for connections
    if (listen(server_fd, 1) < 0) {
        perror("Listen failed");
        close(server_fd);
        cleanup_devices();
        return 1;
    }

    printf("Server started on port %d\n", SERVER_PORT);

    // Main server loop
    while (1) {
        int client_fd = accept(server_fd, NULL, NULL);
        if (client_fd < 0) {
            perror("Accept failed");
            continue;
        }

        printf("New client connected\n");
        handle_client(client_fd);
        close(client_fd);
        printf("Client disconnected\n");
    }

    // Cleanup (unreachable in current implementation)
    close(server_fd);
    cleanup_devices();
    return 0;
}
