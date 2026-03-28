#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/input.h>

#define SERVER_PORT 33333
#define WACOM_PATH "/dev/input/event1"  // reMarkable 2 stylus input path

// Minimal event structure for network transmission
struct stylus_event {
    uint16_t type;
    uint16_t code;
    int32_t value;
} __attribute__((packed));  // Ensure no padding

// Global variables (kept to minimum)
static volatile sig_atomic_t running = 1;
static int server_fd = -1;
static int stylus_fd = -1;

// Efficient signal handler
static void handle_signal(int sig) {
    running = 0;
}

// Initialize stylus input with error checking
static int init_stylus(void) {
    stylus_fd = open(WACOM_PATH, O_RDONLY | O_NONBLOCK);
    if (stylus_fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", WACOM_PATH, strerror(errno));
        return -1;
    }
    return stylus_fd;
}

// Initialize server with error checking
static int init_server(void) {
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(SERVER_PORT)
    };

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Socket creation failed");
        return -1;
    }

    // Essential socket options only
    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0 ||
        setsockopt(server_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt)) < 0) {
        perror("setsockopt failed");
        close(server_fd);
        return -1;
    }

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("Bind failed");
        close(server_fd);
        return -1;
    }

    if (listen(server_fd, 1) < 0) {  // Only 1 connection needed
        perror("Listen failed");
        close(server_fd);
        return -1;
    }

    return server_fd;
}

// Handle client connection with optimized event processing
static void handle_client(int client_fd) {
    struct input_event in_event;
    struct stylus_event out_event;
    fd_set read_fds;
    struct timeval tv = {.tv_sec = 0, .tv_usec = 5000};  // 5ms timeout for responsive reading

    printf("Client connected\n");

    while (running) {
        FD_ZERO(&read_fds);
        FD_SET(stylus_fd, &read_fds);

        int ready = select(stylus_fd + 1, &read_fds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (ready > 0 && FD_ISSET(stylus_fd, &read_fds)) {
            ssize_t bytes_read = read(stylus_fd, &in_event, sizeof(in_event));
            
            if (bytes_read == sizeof(in_event)) {
                // Only transmit essential event data
                out_event.type = in_event.type;
                out_event.code = in_event.code;
                out_event.value = in_event.value;

                if (send(client_fd, &out_event, sizeof(out_event), MSG_NOSIGNAL) < 0) {
                    if (errno == EPIPE) {
                        printf("Client disconnected\n");
                    }
                    break;
                }
            }
        }
    }
}

// Clean shutdown
static void cleanup(void) {
    if (server_fd >= 0) {
        shutdown(server_fd, SHUT_RDWR);
        close(server_fd);
    }
    if (stylus_fd >= 0) close(stylus_fd);
}

int main(void) {
    // Set up minimal signal handling
    struct sigaction sa = {
        .sa_handler = handle_signal,
        .sa_flags = SA_RESTART,
    };
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (init_stylus() < 0 || init_server() < 0) {
        cleanup();
        return 1;
    }

    printf("Stylus server started on port %d\n", SERVER_PORT);

    while (running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        
        int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            perror("Accept failed");
            continue;
        }

        handle_client(client_fd);
        close(client_fd);
    }

    printf("\nShutting down server...\n");
    cleanup();
    return 0;
}
