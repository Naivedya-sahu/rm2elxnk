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
#include <linux/input-event-codes.h>

#define SERVER_PORT 33334  // Different from stylus server
#define TOUCH_PATH "/dev/input/event2"  // reMarkable touch input path
#define MAX_SLOTS 10  // Maximum number of touch points

// Efficient touch event structure for network transmission
struct touch_event {
    uint16_t type;
    uint16_t code;
    int32_t value;
    uint8_t slot;
    uint8_t state;  // 0: released, 1: pressed, 2: moved
} __attribute__((packed));  // Ensure no padding

// Touch state tracking (minimal memory footprint)
struct touch_state {
    int32_t x[MAX_SLOTS];
    int32_t y[MAX_SLOTS];
    uint8_t active[MAX_SLOTS];
} __attribute__((packed));

// Global variables (minimized)
static volatile sig_atomic_t running = 1;
static int server_fd = -1;
static int touch_fd = -1;

// Efficient signal handler
static void handle_signal(int sig) {
    running = 0;
}

// Initialize touch input with error checking
static int init_touch(void) {
    touch_fd = open(TOUCH_PATH, O_RDONLY | O_NONBLOCK);
    if (touch_fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", TOUCH_PATH, strerror(errno));
        return -1;
    }
    return touch_fd;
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

    if (listen(server_fd, 1) < 0) {  // Single client
        perror("Listen failed");
        close(server_fd);
        return -1;
    }

    return server_fd;
}

// Process and send touch events efficiently
static void handle_client(int client_fd) {
    struct input_event in_event;
    struct touch_event out_event = {0};
    struct touch_state state = {0};
    uint8_t current_slot = 0;
    fd_set read_fds;
    struct timeval tv = {.tv_sec = 0, .tv_usec = 5000};  // 5ms timeout

    printf("Client connected\n");

    while (running) {
        FD_ZERO(&read_fds);
        FD_SET(touch_fd, &read_fds);

        int ready = select(touch_fd + 1, &read_fds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }

        if (ready > 0 && FD_ISSET(touch_fd, &read_fds)) {
            ssize_t bytes_read = read(touch_fd, &in_event, sizeof(in_event));
            
            if (bytes_read == sizeof(in_event)) {
                // Initialize event with common data
                out_event.type = in_event.type;
                out_event.code = in_event.code;
                out_event.value = in_event.value;
                out_event.slot = current_slot;
                
                // Efficient event processing
                if (in_event.type == EV_ABS) {
                    if (in_event.code == ABS_MT_SLOT) {
                        current_slot = in_event.value < MAX_SLOTS ? in_event.value : MAX_SLOTS - 1;
                    }
                    else if (in_event.code == ABS_MT_TRACKING_ID) {
                        state.active[current_slot] = in_event.value != -1;
                        out_event.state = state.active[current_slot] ? 1 : 0;
                    }
                    else if (in_event.code == ABS_MT_POSITION_X) {
                        state.x[current_slot] = in_event.value;
                        out_event.state = state.active[current_slot] ? 2 : 0;
                    }
                    else if (in_event.code == ABS_MT_POSITION_Y) {
                        state.y[current_slot] = in_event.value;
                        out_event.state = state.active[current_slot] ? 2 : 0;
                    }
                }
                else if (in_event.type == EV_KEY && in_event.code == BTN_TOUCH) {
                    out_event.state = in_event.value ? 1 : 0;
                }
                
                // Send only if meaningful event
                if (in_event.type == EV_ABS || 
                    (in_event.type == EV_KEY && in_event.code == BTN_TOUCH) ||
                    in_event.type == EV_SYN) {
                    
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
}

// Clean shutdown
static void cleanup(void) {
    if (server_fd >= 0) {
        shutdown(server_fd, SHUT_RDWR);
        close(server_fd);
    }
    if (touch_fd >= 0) close(touch_fd);
}

int main(void) {
    // Set up minimal signal handling
    struct sigaction sa = {
        .sa_handler = handle_signal,
        .sa_flags = SA_RESTART,
    };
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (init_touch() < 0 || init_server() < 0) {
        cleanup();
        return 1;
    }

    printf("Touch server started on port %d\n", SERVER_PORT);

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
