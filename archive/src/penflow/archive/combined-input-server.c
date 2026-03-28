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
#include <pthread.h>

#define STYLUS_PORT 33333
#define TOUCH_PORT 33334
#define STYLUS_PATH "/dev/input/event1"
#define TOUCH_PATH "/dev/input/event2"
#define MAX_SLOTS 10

// Event structures
struct stylus_event {
    uint16_t type;
    uint16_t code;
    int32_t value;
} __attribute__((packed));

struct touch_event {
    uint16_t type;
    uint16_t code;
    int32_t value;
    uint8_t slot;
    uint8_t state;
} __attribute__((packed));

struct touch_state {
    int32_t x[MAX_SLOTS];
    int32_t y[MAX_SLOTS];
    uint8_t active[MAX_SLOTS];
} __attribute__((packed));

// Server context structure
struct server_context {
    int port;
    const char* device_path;
    int server_fd;
    int device_fd;
    void (*handler)(int, int);  // Function pointer for specific handler
};

// Global variables
static volatile sig_atomic_t running = 1;
static pthread_t stylus_thread, touch_thread;

// Signal handler
static void handle_signal(int sig) {
    running = 0;
}

// Initialize device
static int init_device(const char* path) {
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", path, strerror(errno));
    }
    return fd;
}

// Initialize server
static int init_server(int port) {
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(port)
    };

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Socket creation failed");
        return -1;
    }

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

    if (listen(server_fd, 1) < 0) {
        perror("Listen failed");
        close(server_fd);
        return -1;
    }

    return server_fd;
}

// Stylus event handler
static void handle_stylus_client(int client_fd, int stylus_fd) {
    struct input_event in_event;
    struct stylus_event out_event;
    fd_set read_fds;
    struct timeval tv = {.tv_sec = 0, .tv_usec = 5000};

    printf("Stylus client connected\n");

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
                out_event.type = in_event.type;
                out_event.code = in_event.code;
                out_event.value = in_event.value;

                if (send(client_fd, &out_event, sizeof(out_event), MSG_NOSIGNAL) < 0) {
                    if (errno == EPIPE) {
                        printf("Stylus client disconnected\n");
                    }
                    break;
                }
            }
        }
    }
}

// Touch event handler
static void handle_touch_client(int client_fd, int touch_fd) {
    struct input_event in_event;
    struct touch_event out_event = {0};
    struct touch_state state = {0};
    uint8_t current_slot = 0;
    fd_set read_fds;
    struct timeval tv = {.tv_sec = 0, .tv_usec = 5000};

    printf("Touch client connected\n");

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
                out_event.type = in_event.type;
                out_event.code = in_event.code;
                out_event.value = in_event.value;
                out_event.slot = current_slot;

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

                if (in_event.type == EV_ABS || 
                    (in_event.type == EV_KEY && in_event.code == BTN_TOUCH) ||
                    in_event.type == EV_SYN) {
                    
                    if (send(client_fd, &out_event, sizeof(out_event), MSG_NOSIGNAL) < 0) {
                        if (errno == EPIPE) {
                            printf("Touch client disconnected\n");
                        }
                        break;
                    }
                }
            }
        }
    }
}

// Server loop function
static void* server_loop(void* arg) {
    struct server_context* ctx = (struct server_context*)arg;
    
    while (running) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        
        int client_fd = accept(ctx->server_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            perror("Accept failed");
            continue;
        }

        ctx->handler(client_fd, ctx->device_fd);
        close(client_fd);
    }

    return NULL;
}

// Cleanup function
static void cleanup(struct server_context* stylus_ctx, struct server_context* touch_ctx) {
    if (stylus_ctx) {
        if (stylus_ctx->server_fd >= 0) {
            shutdown(stylus_ctx->server_fd, SHUT_RDWR);
            close(stylus_ctx->server_fd);
        }
        if (stylus_ctx->device_fd >= 0) close(stylus_ctx->device_fd);
        free(stylus_ctx);
    }
    
    if (touch_ctx) {
        if (touch_ctx->server_fd >= 0) {
            shutdown(touch_ctx->server_fd, SHUT_RDWR);
            close(touch_ctx->server_fd);
        }
        if (touch_ctx->device_fd >= 0) close(touch_ctx->device_fd);
        free(touch_ctx);
    }
}

int main(void) {
    // Set up signal handling
    struct sigaction sa = {
        .sa_handler = handle_signal,
        .sa_flags = SA_RESTART,
    };
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Initialize contexts
    struct server_context* stylus_ctx = malloc(sizeof(struct server_context));
    struct server_context* touch_ctx = malloc(sizeof(struct server_context));

    if (!stylus_ctx || !touch_ctx) {
        fprintf(stderr, "Failed to allocate context\n");
        cleanup(stylus_ctx, touch_ctx);
        return 1;
    }

    // Set up stylus context
    stylus_ctx->port = STYLUS_PORT;
    stylus_ctx->device_path = STYLUS_PATH;
    stylus_ctx->handler = handle_stylus_client;
    stylus_ctx->device_fd = init_device(STYLUS_PATH);
    stylus_ctx->server_fd = init_server(STYLUS_PORT);

    // Set up touch context
    touch_ctx->port = TOUCH_PORT;
    touch_ctx->device_path = TOUCH_PATH;
    touch_ctx->handler = handle_touch_client;
    touch_ctx->device_fd = init_device(TOUCH_PATH);
    touch_ctx->server_fd = init_server(TOUCH_PORT);

    // Check if initialization succeeded
    if (stylus_ctx->device_fd < 0 || stylus_ctx->server_fd < 0 ||
        touch_ctx->device_fd < 0 || touch_ctx->server_fd < 0) {
        cleanup(stylus_ctx, touch_ctx);
        return 1;
    }

    printf("Combined input server started\n");
    printf("Stylus server on port %d\n", STYLUS_PORT);
    printf("Touch server on port %d\n", TOUCH_PORT);

    // Create threads for each server
    if (pthread_create(&stylus_thread, NULL, server_loop, stylus_ctx) != 0 ||
        pthread_create(&touch_thread, NULL, server_loop, touch_ctx) != 0) {
        fprintf(stderr, "Failed to create threads\n");
        cleanup(stylus_ctx, touch_ctx);
        return 1;
    }

    // Wait for threads to finish
    pthread_join(stylus_thread, NULL);
    pthread_join(touch_thread, NULL);

    printf("\nShutting down servers...\n");
    cleanup(stylus_ctx, touch_ctx);
    return 0;
}
