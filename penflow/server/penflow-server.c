/*
 * penflow-server.c — reMarkable 2 stroke streaming server
 *
 * Reads raw WACOM pen events from /dev/input/event1, reconstructs complete
 * pen strokes, converts hardware coords to display pixel space, and streams
 * each completed stroke as a newline-delimited JSON object on TCP port 2222.
 *
 * Protocol (one JSON object per line):
 *   {"type":"stroke","tool":"pen","pts":[[x,y,p],...]}
 *   {"type":"lift","tool":"pen"}
 *
 * Coordinates: display pixels, origin top-left (0-1403 x, 0-1871 y)
 * Pressure: 0-4095
 *
 * Build (in WSL):
 *   arm-linux-gnueabihf-gcc -march=armv7-a -mfpu=neon -mfloat-abi=hard \
 *     -O2 -Wall -std=c99 -D_GNU_SOURCE penflow-server.c -o _build/penflow-server
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/input.h>
#include <linux/input-event-codes.h>

/* ── device paths ────────────────────────────────────────────────────────── */
#define WACOM_PATH   "/dev/input/event1"
#define SERVER_PORT  2222

/* ── coordinate conversion: WACOM hardware → display pixels ─────────────── */
#define WACOM_X_MAX  15725
#define WACOM_Y_MAX  20966
#define DISP_W       1404
#define DISP_H       1872

#define DISP_X(wx)  ((int)(wx) * DISP_W / WACOM_X_MAX)
#define DISP_Y(wy)  (DISP_H - ((int)(wy) * DISP_H / WACOM_Y_MAX))

/* ── stroke buffer ───────────────────────────────────────────────────────── */
#define STROKE_INIT_CAP  256

typedef struct {
    int x, y, p;
} Point;

typedef struct {
    Point  *pts;
    int     len;
    int     cap;
    int     in_stroke;   /* 1 between BTN_TOUCH down and up */
    int     cur_x;
    int     cur_y;
    int     cur_p;
    int     has_xy;      /* at least one ABS_X/Y seen in this SYN frame */
} StrokeBuilder;

/* ── client list (single slot — most-recent client only) ─────────────────── */
static int g_client_fd = -1;

/* ── signal flag ─────────────────────────────────────────────────────────── */
static volatile sig_atomic_t g_running = 1;

static void handle_signal(int sig) {
    (void)sig;
    g_running = 0;
}

/* ─────────────────────────────────────────────────────────────────────────── */

static int stroke_push(StrokeBuilder *sb, int x, int y, int p)
{
    if (sb->len == sb->cap) {
        int new_cap = sb->cap * 2;
        Point *tmp = realloc(sb->pts, (size_t)new_cap * sizeof(Point));
        if (!tmp) return -1;
        sb->pts = tmp;
        sb->cap = new_cap;
    }
    sb->pts[sb->len].x = x;
    sb->pts[sb->len].y = y;
    sb->pts[sb->len].p = p;
    sb->len++;
    return 0;
}

static void stroke_reset(StrokeBuilder *sb)
{
    sb->len       = 0;
    sb->in_stroke = 0;
    sb->cur_x     = 0;
    sb->cur_y     = 0;
    sb->cur_p     = 0;
    sb->has_xy    = 0;
}

/* ── JSON emission ───────────────────────────────────────────────────────── */

static void client_send(const char *buf, int len)
{
    if (g_client_fd < 0) return;
    if (send(g_client_fd, buf, len, MSG_NOSIGNAL) < 0) {
        close(g_client_fd);
        g_client_fd = -1;
        fprintf(stderr, "client disconnected\n");
    }
}

static void emit_stroke(const StrokeBuilder *sb)
{
    if (g_client_fd < 0 || sb->len == 0) return;

    size_t buf_size = 64 + (size_t)sb->len * 32;
    char *buf = malloc(buf_size);
    if (!buf) return;

    int pos = 0;
    pos += snprintf(buf + pos, buf_size - (size_t)pos,
                    "{\"type\":\"stroke\",\"tool\":\"pen\",\"pts\":[");

    for (int i = 0; i < sb->len; i++) {
        pos += snprintf(buf + pos, buf_size - (size_t)pos,
                        "[%d,%d,%d]%s",
                        sb->pts[i].x, sb->pts[i].y, sb->pts[i].p,
                        (i + 1 < sb->len) ? "," : "");
    }

    pos += snprintf(buf + pos, buf_size - (size_t)pos, "]}\n");

    client_send(buf, pos);
    free(buf);
}

static void emit_lift(void)
{
    const char *msg = "{\"type\":\"lift\",\"tool\":\"pen\"}\n";
    client_send(msg, (int)strlen(msg));
}

/* ── WACOM event processing ──────────────────────────────────────────────── */

#ifdef RAW_MODE
/*
 * RAW MODE: emit every settled ABS_X/Y/PRESSURE frame immediately as a
 * single-point JSON "raw" event, without waiting for BTN_TOUCH up.
 * Useful for verifying data flow and coordinate correctness.
 *
 *   {"type":"raw","x":702,"y":934,"p":3800}
 */
static void process_wacom_event(StrokeBuilder *sb, const struct input_event *ev)
{
    if (ev->type == EV_ABS) {
        switch (ev->code) {
        case ABS_X:      sb->cur_x = DISP_X(ev->value); sb->has_xy = 1; break;
        case ABS_Y:      sb->cur_y = DISP_Y(ev->value); sb->has_xy = 1; break;
        case ABS_PRESSURE: sb->cur_p = ev->value; break;
        default: break;
        }
        return;
    }

    if (ev->type == EV_SYN && ev->code == SYN_REPORT && sb->has_xy) {
        char buf[64];
        int len = snprintf(buf, sizeof(buf),
                           "{\"type\":\"raw\",\"x\":%d,\"y\":%d,\"p\":%d}\n",
                           sb->cur_x, sb->cur_y, sb->cur_p);
        client_send(buf, len);
        sb->has_xy = 0;
    }
}
#else
/*
 * STROKE MODE (default): buffer points between BTN_TOUCH down/up,
 * emit the full stroke as one JSON object on pen lift.
 */
static void process_wacom_event(StrokeBuilder *sb, const struct input_event *ev)
{
    if (ev->type == EV_KEY && ev->code == BTN_TOUCH) {
        if (ev->value == 1) {
            stroke_reset(sb);
            sb->in_stroke = 1;
        } else {
            if (sb->in_stroke) {
                emit_stroke(sb);
                emit_lift();
                stroke_reset(sb);
            }
        }
        return;
    }

    if (!sb->in_stroke) return;

    if (ev->type == EV_ABS) {
        switch (ev->code) {
        case ABS_X:        sb->cur_x = DISP_X(ev->value); sb->has_xy = 1; break;
        case ABS_Y:        sb->cur_y = DISP_Y(ev->value); sb->has_xy = 1; break;
        case ABS_PRESSURE: sb->cur_p = ev->value;          break;
        default: break;
        }
        return;
    }

    if (ev->type == EV_SYN && ev->code == SYN_REPORT && sb->has_xy) {
        /* skip hover frames — pen near surface but not touching (pressure=0) */
        if (sb->cur_p > 0)
            stroke_push(sb, sb->cur_x, sb->cur_y, sb->cur_p);
        sb->has_xy = 0;
    }
}
#endif

/* ── server setup ────────────────────────────────────────────────────────── */

static int init_server(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (fd < 0) { perror("socket"); return -1; }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port        = htons((uint16_t)port),
    };

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); close(fd); return -1;
    }
    if (listen(fd, 1) < 0) {
        perror("listen"); close(fd); return -1;
    }
    return fd;
}

/* ── main ────────────────────────────────────────────────────────────────── */

int main(void)
{
    struct sigaction sa = { .sa_handler = handle_signal, .sa_flags = SA_RESTART };
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT,  &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int wacom_fd = open(WACOM_PATH, O_RDONLY | O_NONBLOCK);
    if (wacom_fd < 0) {
        fprintf(stderr, "Failed to open %s: %s\n", WACOM_PATH, strerror(errno));
        return 1;
    }

    int server_fd = init_server(SERVER_PORT);
    if (server_fd < 0) {
        close(wacom_fd);
        return 1;
    }

    StrokeBuilder sb = {0};
    sb.pts = malloc(STROKE_INIT_CAP * sizeof(Point));
    if (!sb.pts) { perror("malloc"); return 1; }
    sb.cap = STROKE_INIT_CAP;

    fprintf(stderr, "penflow-server listening on port %d\n", SERVER_PORT);

    /*
     * Poll set:
     *   [0] server_fd  — new client connections
     *   [1] wacom_fd   — raw WACOM input events
     */
    struct pollfd fds[2];
    fds[0].fd     = server_fd;
    fds[0].events = POLLIN;
    fds[1].fd     = wacom_fd;
    fds[1].events = POLLIN;

    while (g_running) {
        int ready = poll(fds, 2, -1);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("poll");
            break;
        }

        if (fds[0].revents & POLLIN) {
            int new_fd = accept(server_fd, NULL, NULL);
            if (new_fd >= 0) {
                if (g_client_fd >= 0) close(g_client_fd);
                g_client_fd = new_fd;
                int one = 1;
                setsockopt(g_client_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                fprintf(stderr, "client connected\n");
            }
        }

        if (fds[1].revents & POLLIN) {
            struct input_event ev;
            while (1) {
                ssize_t n = read(wacom_fd, &ev, sizeof(ev));
                if (n < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                    perror("read wacom");
                    g_running = 0;
                    break;
                }
                if (n == sizeof(ev)) {
                    process_wacom_event(&sb, &ev);
                }
            }
        }
    }

    fprintf(stderr, "shutting down\n");
    free(sb.pts);
    if (g_client_fd >= 0) close(g_client_fd);
    close(server_fd);
    close(wacom_fd);
    return 0;
}
