/*
 * genie.c — reMarkable 2 gesture engine (fork of rmkit/genie)
 *
 * Upstream architecture (upstream/rmkit/src/genie/):
 *   Upstream genie is a CONFIG-FILE-DRIVEN SHELL COMMAND LAUNCHER.
 *   Reads genie.conf mapping gestures→shell commands, fires via system().
 *   Depends entirely on rmkit.h: ui::MainLoop, framebuffer::get(),
 *   SwipeGesture, TapGesture — cannot be built without the full rmkit C++ lib.
 *
 * Our fork strips rmkit entirely — pure C, zero external lib deps:
 *   - REMOVED: rmkit ui::MainLoop     → replaced with raw select() loop
 *   - REMOVED: rmkit framebuffer::get → not needed (we don't render)
 *   - REMOVED: SwipeGesture/TapGesture classes → reimplemented in C
 *   - REMOVED: genie.conf shell launcher → replaced with TCP event stream
 *   - REMOVED: libevdev                → raw read() on /dev/input/event2
 *   - ADDED: TCP server port 33335, Windows connects, receives gesture events
 *   - ADDED: zone registration (ZONE id x y w h commands from Windows)
 *   - ADDED: SIGTERM-clean systemd service support
 *
 * Gesture events sent to Windows (newline-terminated ASCII):
 *   TAP x y
 *   DOUBLE_TAP x y
 *   LONG_PRESS x y
 *   SWIPE_UP
 *   SWIPE_DOWN
 *   SWIPE_LEFT
 *   SWIPE_RIGHT
 *   TWO_FINGER x y         (centroid of two fingers)
 *   PINCH scale            (e.g. PINCH 0.75 for zoom-out)
 *   ZONE_TAP id x y        (tap inside a named zone)
 *
 * Zone registration (Windows → genie, on TCP connect):
 *   ZONE id x y w h        (register a named tap zone)
 *   ZONE_CLEAR             (remove all zones)
 *
 * VALIDATION NOTES (Codex Linux 5.6.75 beta):
 *   - Touch device is /dev/input/event2 (pt_mt — Parade Type B multitouch)
 *   - event2 is in use by xochitl (PID ~283) — O_RDONLY open succeeds
 *     (Linux input devices allow concurrent readers)
 *   - If open fails with EACCES: run as root or add to 'input' group
 *   - Type B protocol: ABS_MT_SLOT selects slot, ABS_MT_TRACKING_ID=-1 is lift
 *   - Canvas coords: ABS_MT_POSITION_X 0-767, ABS_MT_POSITION_Y 0-1023
 *     (Parade touch raw range — different from Wacom stylus raw range)
 *     Scale to screen: x * 1404/767, y * 1872/1023  (validate on device)
 *
 * Build (WSL):
 *   arm-linux-gnueabihf-gcc -march=armv7-a -mfpu=neon -mfloat-abi=hard \
 *     -O2 -Wall -o genie_rm2 genie.c
 *   arm-linux-gnueabihf-strip genie_rm2
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <math.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/input.h>

/* ── Configuration ────────────────────────────────────────────────────────── */

#define TOUCH_DEV        "/dev/input/event2"
#define GENIE_PORT       33335
#define PID_FILE         "/tmp/genie.pid"
#define MAX_SLOTS        10    /* Type B multitouch max concurrent fingers    */
#define MAX_ZONES        32    /* max registered tap zones from Windows       */

/* Gesture thresholds — tune after on-device validation */
#define SWIPE_MIN_PX     80    /* minimum travel for a swipe (raw touch units)*/
#define TAP_MAX_MS       200   /* max duration for a tap                      */
#define LONG_PRESS_MS    600   /* min duration for a long press               */
#define DOUBLE_TAP_MS    350   /* max gap between two taps for double-tap     */
#define PINCH_MIN_SLOTS  2     /* slots needed to start pinch tracking        */

/* Touch raw coordinate ranges (Parade pt_mt on RM2, validate on device).
 * Used to scale gesture positions to canvas pixels (1404×1872). */
#define TOUCH_RAW_X_MAX  767
#define TOUCH_RAW_Y_MAX  1023
#define CANVAS_W         1404
#define CANVAS_H         1872

/* ── Data types ───────────────────────────────────────────────────────────── */

typedef struct {
    int     id;         /* ABS_MT_TRACKING_ID (-1 = no finger)  */
    int     x, y;       /* last known position (raw touch coords) */
    int     start_x, start_y;
    int64_t start_ms;   /* touch-down timestamp                  */
    int     active;
} Slot;

typedef struct {
    char    name[32];
    int     x, y, w, h; /* canvas pixel coords */
} Zone;

/* ── Global state ─────────────────────────────────────────────────────────── */

static volatile int g_running = 1;
static Slot   g_slots[MAX_SLOTS];
static Zone   g_zones[MAX_ZONES];
static int    g_zone_count = 0;

/* Last completed tap (for double-tap detection) */
static int64_t g_last_tap_ms  = 0;
static int     g_last_tap_x   = -1;
static int     g_last_tap_y   = -1;

/* Current TCP client fd (-1 if none connected) */
static int g_client_fd = -1;

/* ── Helpers ──────────────────────────────────────────────────────────────── */

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Scale raw Parade touch X to canvas pixel X */
static int scale_x(int raw) {
    return raw * CANVAS_W / (TOUCH_RAW_X_MAX + 1);
}
static int scale_y(int raw) {
    return raw * CANVAS_H / (TOUCH_RAW_Y_MAX + 1);
}

/* Count active slots */
static int active_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_SLOTS; i++)
        if (g_slots[i].active) n++;
    return n;
}

/* Pinch: Euclidean distance between first two active slots */
static float pinch_distance(void)
{
    int found = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (int i = 0; i < MAX_SLOTS && found < 2; i++) {
        if (!g_slots[i].active) continue;
        if (found == 0) { x0 = g_slots[i].x; y0 = g_slots[i].y; }
        else            { x1 = g_slots[i].x; y1 = g_slots[i].y; }
        found++;
    }
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
    return sqrtf(dx*dx + dy*dy);
}

static float g_pinch_start_dist = 0.0f;

/* ── Zone matching ────────────────────────────────────────────────────────── */

static Zone *find_zone(int cx, int cy)
{
    for (int i = 0; i < g_zone_count; i++) {
        Zone *z = &g_zones[i];
        if (cx >= z->x && cx < z->x + z->w &&
            cy >= z->y && cy < z->y + z->h)
            return z;
    }
    return NULL;
}

/* ── Sending events to Windows ────────────────────────────────────────────── */

static void send_event(const char *msg)
{
    if (g_client_fd < 0) return;
    size_t len = strlen(msg);
    /* MSG_NOSIGNAL: don't crash if Windows client closed TCP */
    if (send(g_client_fd, msg, len, MSG_NOSIGNAL) < 0) {
        if (errno == EPIPE || errno == ECONNRESET) {
            printf("[genie] client disconnected\n");
            close(g_client_fd);
            g_client_fd = -1;
        }
    }
}

static void sendf(const char *fmt, ...)
{
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    send_event(buf);
}

/* ── Gesture logic ────────────────────────────────────────────────────────── */

static void on_finger_down(int slot)
{
    Slot *s = &g_slots[slot];
    s->start_x  = s->x;
    s->start_y  = s->y;
    s->start_ms = now_ms();

    /* Start pinch tracking when second finger goes down */
    if (active_count() == 2)
        g_pinch_start_dist = pinch_distance();
}

static void on_finger_up(int slot)
{
    Slot *s = &g_slots[slot];
    int64_t dt  = now_ms() - s->start_ms;
    int dx = s->x - s->start_x;
    int dy = s->y - s->start_y;
    int travel = abs(dx) > abs(dy) ? abs(dx) : abs(dy);

    int cx = scale_x(s->x);
    int cy = scale_y(s->y);

    /* Only classify single-finger gestures from slot 0 */
    if (slot != 0 || active_count() > 0) return;

    /* Swipe — must travel enough in one axis */
    if (travel >= SWIPE_MIN_PX) {
        if (abs(dy) > abs(dx)) {
            send_event(dy < 0 ? "SWIPE_UP\n" : "SWIPE_DOWN\n");
        } else {
            send_event(dx < 0 ? "SWIPE_LEFT\n" : "SWIPE_RIGHT\n");
        }
        return;
    }

    /* Long press */
    if (dt >= LONG_PRESS_MS && travel < 20) {
        sendf("LONG_PRESS %d %d\n", cx, cy);
        return;
    }

    /* Tap (short, small travel) */
    if (dt <= TAP_MAX_MS && travel < 20) {
        int64_t now = now_ms();
        /* Double-tap detection */
        if (g_last_tap_ms > 0 &&
            (now - g_last_tap_ms) <= DOUBLE_TAP_MS &&
            abs(cx - g_last_tap_x) < 60 &&
            abs(cy - g_last_tap_y) < 60) {
            sendf("DOUBLE_TAP %d %d\n", cx, cy);
            g_last_tap_ms = 0; /* reset */
            return;
        }
        g_last_tap_ms = now;
        g_last_tap_x  = cx;
        g_last_tap_y  = cy;

        /* Check zone hit */
        Zone *z = find_zone(cx, cy);
        if (z) {
            sendf("ZONE_TAP %s %d %d\n", z->name, cx, cy);
        } else {
            sendf("TAP %d %d\n", cx, cy);
        }
    }
}

static void on_two_finger_release(void)
{
    /* Two-finger lift: emit pinch scale if significant change */
    float dist_now = pinch_distance();
    if (g_pinch_start_dist > 0.0f) {
        float scale = dist_now / g_pinch_start_dist;
        if (scale < 0.85f || scale > 1.15f) {
            sendf("PINCH %.2f\n", scale);
            g_pinch_start_dist = 0.0f;
            return;
        }
    }
    /* Otherwise emit TWO_FINGER centroid tap */
    int sx = 0, sy = 0, n = 0;
    for (int i = 0; i < MAX_SLOTS; i++) {
        if (g_slots[i].active) {
            sx += g_slots[i].x; sy += g_slots[i].y; n++;
        }
    }
    if (n > 0)
        sendf("TWO_FINGER %d %d\n", scale_x(sx/n), scale_y(sy/n));
}

/* ── Zone registration commands from Windows ──────────────────────────────── */

static void parse_control(char *line)
{
    /* ZONE id x y w h */
    char name[32];
    int x, y, w, h;
    if (sscanf(line, "ZONE %31s %d %d %d %d", name, &x, &y, &w, &h) == 5) {
        if (g_zone_count < MAX_ZONES) {
            Zone *z = &g_zones[g_zone_count++];
            snprintf(z->name, sizeof(z->name), "%s", name);
            z->x = x; z->y = y; z->w = w; z->h = h;
            printf("[genie] zone '%s' registered (%d,%d %dx%d)\n",
                   name, x, y, w, h);
        }
        return;
    }
    if (strncmp(line, "ZONE_CLEAR", 10) == 0) {
        g_zone_count = 0;
        printf("[genie] all zones cleared\n");
    }
}

/* ── TCP server ───────────────────────────────────────────────────────────── */

static void serve(int sfd, int evfd)
{
    fd_set rfds;
    char   buf[256];
    int    used = 0;

    while (g_running) {
        FD_ZERO(&rfds);
        FD_SET(sfd,  &rfds);
        FD_SET(evfd, &rfds);
        if (g_client_fd >= 0) FD_SET(g_client_fd, &rfds);

        int maxfd = sfd > evfd ? sfd : evfd;
        if (g_client_fd > maxfd) maxfd = g_client_fd;

        struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
        int r = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR) continue;
            perror("[genie] select"); break;
        }

        /* New TCP connection from Windows */
        if (FD_ISSET(sfd, &rfds)) {
            struct sockaddr_in cli;
            socklen_t cli_len = sizeof(cli);
            int cfd = accept(sfd, (struct sockaddr *)&cli, &cli_len);
            if (cfd >= 0) {
                if (g_client_fd >= 0) {
                    printf("[genie] replacing existing client\n");
                    close(g_client_fd);
                }
                g_client_fd = cfd;
                g_zone_count = 0;  /* fresh zone table per connection */
                printf("[genie] Windows client connected\n");
                used = 0;
            }
        }

        /* Zone registration / control commands from Windows */
        if (g_client_fd >= 0 && FD_ISSET(g_client_fd, &rfds)) {
            int n = (int)recv(g_client_fd, buf + used,
                              sizeof(buf) - 1 - used, 0);
            if (n <= 0) {
                printf("[genie] client disconnected\n");
                close(g_client_fd);
                g_client_fd = -1;
                used = 0;
            } else {
                used += n;
                buf[used] = '\0';
                char *start = buf, *nl;
                while ((nl = memchr(start, '\n', (size_t)(buf+used-start)))) {
                    *nl = '\0';
                    if (*(nl-1) == '\r') *(nl-1) = '\0';
                    if (*start) parse_control(start);
                    start = nl + 1;
                }
                int rem = (int)(buf + used - start);
                if (rem > 0) memmove(buf, start, (size_t)rem);
                used = rem;
            }
        }

        /* Process evdev events */
        if (FD_ISSET(evfd, &rfds)) {
            struct input_event ev;
            ssize_t n = read(evfd, &ev, sizeof(ev));
            if (n == sizeof(ev)) {
                /* Feed into gesture state machine inline */
                static int cur_slot = 0;
                static int prev_active = 0;

                if (ev.type == EV_ABS) {
                    switch (ev.code) {
                    case ABS_MT_SLOT:
                        cur_slot = ev.value;
                        if (cur_slot < 0 || cur_slot >= MAX_SLOTS) cur_slot = 0;
                        break;
                    case ABS_MT_TRACKING_ID:
                        if (ev.value >= 0) {
                            g_slots[cur_slot].id     = ev.value;
                            g_slots[cur_slot].active = 1;
                        } else {
                            if (g_slots[cur_slot].active) {
                                on_finger_up(cur_slot);
                                g_slots[cur_slot].active = 0;
                                g_slots[cur_slot].id     = -1;
                            }
                        }
                        break;
                    case ABS_MT_POSITION_X:
                        if (cur_slot >= 0 && cur_slot < MAX_SLOTS)
                            g_slots[cur_slot].x = ev.value;
                        break;
                    case ABS_MT_POSITION_Y:
                        if (cur_slot >= 0 && cur_slot < MAX_SLOTS)
                            g_slots[cur_slot].y = ev.value;
                        break;
                    }
                } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
                    int now_active = active_count();
                    for (int i = 0; i < MAX_SLOTS; i++) {
                        if (g_slots[i].active && g_slots[i].start_ms == 0)
                            on_finger_down(i);
                    }
                    if (prev_active == 2 && now_active == 0)
                        on_two_finger_release();
                    prev_active = now_active;
                }
            } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
                perror("[genie] read evdev");
                break;
            }
        }
    }
}

/* ── Signal handling ──────────────────────────────────────────────────────── */

static void sig_handler(int sig) { (void)sig; g_running = 0; }

/* ── Main ─────────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    (void)argc; (void)argv;

    signal(SIGTERM, sig_handler);
    signal(SIGINT,  sig_handler);
    signal(SIGPIPE, SIG_IGN);

    /* Write PID file */
    FILE *pf = fopen(PID_FILE, "w");
    if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }

    /* Open touch device (O_RDONLY — doesn't grab, concurrent with xochitl) */
    int evfd = open(TOUCH_DEV, O_RDONLY | O_NONBLOCK);
    if (evfd < 0) {
        perror("[genie] open " TOUCH_DEV);
        return 1;
    }
    printf("[genie] opened %s\n", TOUCH_DEV);

    /* Init slot table */
    memset(g_slots, 0, sizeof(g_slots));
    for (int i = 0; i < MAX_SLOTS; i++) g_slots[i].id = -1;

    /* TCP server */
    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("[genie] socket"); close(evfd); return 1; }

    int opt = 1;
    setsockopt(sfd, SOL_SOCKET,  SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(sfd, IPPROTO_TCP, TCP_NODELAY,  &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port        = htons(GENIE_PORT)
    };
    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[genie] bind"); close(sfd); close(evfd); return 1;
    }
    if (listen(sfd, 2) < 0) {
        perror("[genie] listen"); close(sfd); close(evfd); return 1;
    }

    printf("[genie] ready on port %d\n", GENIE_PORT);
    serve(sfd, evfd);

    printf("[genie] shutting down\n");
    if (g_client_fd >= 0) close(g_client_fd);
    close(sfd);
    close(evfd);
    unlink(PID_FILE);
    return 0;
}
