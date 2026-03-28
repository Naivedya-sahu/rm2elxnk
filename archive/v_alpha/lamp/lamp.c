/*
 * lamp.c — reMarkable 2 framebuffer draw server
 *
 * Fork of rmkit/lamp (upstream/rmkit/src/lamp/main.cpy).
 *
 * IMPORTANT — upstream lamp is fundamentally different:
 *   Upstream lamp is an INPUT EVENT INJECTOR, not a framebuffer app.
 *   It writes synthetic input_event structs to /dev/input/event0/1/2
 *   to puppet xochitl which does the actual drawing. It reads commands
 *   from stdin only (no network).
 *
 *   Our fork is a DIRECT FRAMEBUFFER WRITER — standalone, no xochitl
 *   dependency, receives commands over TCP from Windows.
 *
 * Changes from upstream:
 *   - Pure C (upstream is .cpy transpiled to C++ via rmkit's cpi tool)
 *   - TCP command server on port 33334 (upstream reads stdin only)
 *   - Direct /dev/fb0 mmap instead of injecting events through xochitl
 *   - 32bpp pixel support with runtime format detection (Codex Linux 5.6.75)
 *   - ERASE command: fill circle/line with white
 *   - Dirty-rect batching: single MXCFB_SEND_UPDATE on PEN_UP
 *   - Systemd-compatible: SIGTERM clean exit, PID file at /tmp/lamp.pid
 *
 * Wacom coordinate system (from upstream source + recon validation):
 *   ABS_X (code 0): range 0–20967 → maps to canvas Y (height 1872)
 *   ABS_Y (code 1): range 0–15725 → maps to canvas X (width 1404)
 *   Y axis is INVERTED: canvas_y = WACOMHEIGHT - (raw_abs_x / Y_SCALAR)
 *   The Windows side handles raw→canvas conversion before sending to lamp.
 *
 * VALIDATION NOTES (Codex Linux 5.6.75 beta):
 *   - MXCFB_SEND_UPDATE ioctl: needs on-device test. If it fails with EINVAL,
 *     comment out the epd_refresh() calls — the mxs-lcdif driver may
 *     auto-refresh on framebuffer writes.
 *   - Pixel format: FBIOGET_VSCREENINFO reads actual offsets. If screen shows
 *     color-swapped pixels, check red/blue offset swap (XBGR vs XRGB).
 *   - Deploy path: /home/root/bin/lamp (not /opt/bin — /opt absent on device)
 *
 * Build (WSL):
 *   arm-linux-gnueabihf-gcc -march=armv7-a -mfpu=neon -mfloat-abi=hard \
 *     -O2 -Wall -o lamp_rm2 lamp.c
 *   arm-linux-gnueabihf-strip lamp_rm2
 *
 * Protocol (newline-terminated ASCII commands on TCP port 33334):
 *   pen <x> <y> <pressure>    — draw point (0-4095 pressure)
 *   pen_up                    — end stroke + EPD partial refresh
 *   move <x> <y>              — move cursor (no draw)
 *   erase <x> <y> <radius>    — erase filled circle at x,y
 *   erase_line <x0> <y0> <x1> <y1> <w> — erase along line with width w
 *   color <RRGGBB>            — set draw color (hex, e.g. color 000000)
 *   clear                     — fill screen white + full refresh
 *   refresh                   — force full EPD GC16 refresh
 *   quit                      — clean exit
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/fb.h>

/* ── MXCFB / EPDC ioctl definitions ──────────────────────────────────────── */
/* From NXP i.MX7 EPDC driver. Validated against Linux 5.4.70-v1.6.2-rm11x.  */

#define WAVEFORM_MODE_DU     1   /* fast binary (black/white only), per stroke */
#define WAVEFORM_MODE_GC16   2   /* full 16-level grayscale, slow (~500ms)     */
#define WAVEFORM_MODE_AUTO   257 /* let driver pick                            */

#define UPDATE_MODE_PARTIAL  0x0
#define UPDATE_MODE_FULL     0x1

struct mxcfb_rect {
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
};

struct mxcfb_update_data {
    struct mxcfb_rect update_region;
    uint32_t          waveform_mode;
    uint32_t          update_mode;
    uint32_t          update_marker;
    int               temp;
    uint32_t          flags;
    void             *alt_buffer_data; /* NULL for primary FB */
};

#define MXCFB_SEND_UPDATE  _IOW('F', 0x2E, struct mxcfb_update_data)

/* ── Constants ────────────────────────────────────────────────────────────── */

#define LAMP_PORT          33334
#define FB_DEVICE          "/dev/fb0"
#define PID_FILE           "/tmp/lamp.pid"
#define CMD_BUF            512
#define RING_SIZE          16384  /* command backlog, power of 2 */
#define MAX_RADIUS         8      /* max pen radius in pixels     */

/* ── Global state ─────────────────────────────────────────────────────────── */

static volatile int g_running = 1;

/* Framebuffer */
static int    g_fb_fd    = -1;
static void  *g_fb_map   = MAP_FAILED;
static size_t g_fb_size  = 0;

/* Screen geometry (filled from FBIOGET_VSCREENINFO at startup) */
static uint32_t g_xres   = 1404;
static uint32_t g_yres   = 1872;
static uint32_t g_bpp    = 32;   /* bits per pixel     */
static uint32_t g_stride = 0;    /* bytes per scanline */

/* Pixel format bitfields (from FBIOGET_VSCREENINFO) */
static uint32_t g_r_off  = 16;   /* XRGB8888 defaults */
static uint32_t g_g_off  = 8;
static uint32_t g_b_off  = 0;
static uint32_t g_bpp_bytes = 4;

/* Draw state */
static uint32_t g_draw_color = 0x000000;  /* current pen color (RGB24) */
static int      g_last_x = -1, g_last_y = -1;

/* Dirty rect for batched EPD updates */
static int      g_dirty = 0;
static uint32_t g_dirty_top, g_dirty_left, g_dirty_bottom, g_dirty_right;

/* ── Pixel helpers ────────────────────────────────────────────────────────── */

/* Build a framebuffer pixel word from 8-bit RGB components.
 * Uses the bitfield offsets detected at startup — works for any bpp/format. */
static inline uint32_t make_pixel(uint8_t r, uint8_t g, uint8_t b)
{
    if (g_bpp == 16) {
        /* RGB565: 5 red, 6 green, 5 blue */
        return (uint32_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
    /* 32bpp: place components at detected bit offsets */
    return ((uint32_t)r << g_r_off) |
           ((uint32_t)g << g_g_off) |
           ((uint32_t)b << g_b_off);
}

static inline void fb_set_pixel(int x, int y, uint32_t px)
{
    if (x < 0 || y < 0 || (uint32_t)x >= g_xres || (uint32_t)y >= g_yres)
        return;

    uint8_t *row = (uint8_t *)g_fb_map + (size_t)y * g_stride;
    if (g_bpp_bytes == 2) {
        ((uint16_t *)row)[x] = (uint16_t)px;
    } else {
        ((uint32_t *)row)[x] = px;
    }
}

/* ── Dirty rect tracking ──────────────────────────────────────────────────── */

static void dirty_reset(void)
{
    g_dirty       = 0;
    g_dirty_top   = g_yres;
    g_dirty_left  = g_xres;
    g_dirty_bottom = 0;
    g_dirty_right  = 0;
}

static void dirty_include(int x, int y, int radius)
{
    uint32_t t = (y - radius < 0)            ? 0u          : (uint32_t)(y - radius);
    uint32_t l = (x - radius < 0)            ? 0u          : (uint32_t)(x - radius);
    uint32_t b = (y + radius >= (int)g_yres) ? g_yres - 1u : (uint32_t)(y + radius);
    uint32_t r = (x + radius >= (int)g_xres) ? g_xres - 1u : (uint32_t)(x + radius);

    if (!g_dirty) {
        g_dirty_top = t; g_dirty_left = l;
        g_dirty_bottom = b; g_dirty_right = r;
        g_dirty = 1;
    } else {
        if (t < g_dirty_top)    g_dirty_top    = t;
        if (l < g_dirty_left)   g_dirty_left   = l;
        if (b > g_dirty_bottom) g_dirty_bottom = b;
        if (r > g_dirty_right)  g_dirty_right  = r;
    }
}

/* ── EPD refresh ──────────────────────────────────────────────────────────── */

static void epd_refresh(uint32_t waveform, uint32_t mode,
                        uint32_t top, uint32_t left,
                        uint32_t height, uint32_t width)
{
    struct mxcfb_update_data upd;
    memset(&upd, 0, sizeof(upd));
    upd.update_region.top    = top;
    upd.update_region.left   = left;
    upd.update_region.height = height;
    upd.update_region.width  = width;
    upd.waveform_mode  = waveform;
    upd.update_mode    = mode;
    upd.update_marker  = 1;
    upd.temp           = 0x1001; /* use ambient temperature */
    upd.alt_buffer_data = NULL;

    if (ioctl(g_fb_fd, MXCFB_SEND_UPDATE, &upd) < 0) {
        /* On Codex Linux beta: if EINVAL, the ioctl signature may have
         * changed. The mxs-lcdif driver may auto-refresh — log and continue. */
        if (errno != EINVAL)
            perror("[lamp] MXCFB_SEND_UPDATE");
    }
}

static void epd_partial(void)
{
    if (!g_dirty) return;
    uint32_t h = g_dirty_bottom - g_dirty_top + 1;
    uint32_t w = g_dirty_right  - g_dirty_left + 1;
    epd_refresh(WAVEFORM_MODE_DU, UPDATE_MODE_PARTIAL,
                g_dirty_top, g_dirty_left, h, w);
    dirty_reset();
}

static void epd_full(void)
{
    epd_refresh(WAVEFORM_MODE_GC16, UPDATE_MODE_FULL,
                0, 0, g_yres, g_xres);
    dirty_reset();
}

/* ── Drawing primitives ───────────────────────────────────────────────────── */

/* Filled circle at (cx, cy) with pixel color px */
static void draw_circle(int cx, int cy, int r, uint32_t px)
{
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx*dx + dy*dy <= r*r)
                fb_set_pixel(cx + dx, cy + dy, px);
        }
    }
    dirty_include(cx, cy, r);
}

/* Bresenham line between two points, drawing filled circles along it */
static void draw_line_thick(int x0, int y0, int x1, int y1, int r, uint32_t px)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    while (1) {
        draw_circle(x0, y0, r, px);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* ── Command handlers ─────────────────────────────────────────────────────── */

static uint32_t g_white;
static uint32_t g_black;

/* pen x y pressure — draw stroke point */
static void cmd_pen(int x, int y, int pressure)
{
    /* Pressure 0-4095 → radius 1-4 px (matching Wacom ABS_PRESSURE range) */
    int r = 1 + (pressure >> 10);
    if (r > MAX_RADIUS) r = MAX_RADIUS;

    uint32_t px = make_pixel(
        (g_draw_color >> 16) & 0xFF,
        (g_draw_color >>  8) & 0xFF,
         g_draw_color        & 0xFF
    );

    if (g_last_x >= 0 && g_last_y >= 0) {
        draw_line_thick(g_last_x, g_last_y, x, y, r, px);
    } else {
        draw_circle(x, y, r, px);
    }
    g_last_x = x;
    g_last_y = y;
}

/* pen_up — end stroke, flush dirty rect to EPD */
static void cmd_pen_up(void)
{
    g_last_x = g_last_y = -1;
    epd_partial();
}

/* erase x y radius — fill circle with white */
static void cmd_erase(int x, int y, int r)
{
    draw_circle(x, y, r, g_white);
    /* Don't auto-flush on erase — caller should send pen_up or refresh */
    dirty_include(x, y, r);
}

/* erase_line x0 y0 x1 y1 w — erase along a line */
static void cmd_erase_line(int x0, int y0, int x1, int y1, int w)
{
    draw_line_thick(x0, y0, x1, y1, w, g_white);
    dirty_include(x0, y0, w);
    dirty_include(x1, y1, w);
}

/* clear — fill entire screen with white, full EPD refresh */
static void cmd_clear(void)
{
    uint32_t row_pixels = g_xres;
    for (uint32_t y = 0; y < g_yres; y++) {
        uint8_t *row = (uint8_t *)g_fb_map + (size_t)y * g_stride;
        if (g_bpp_bytes == 2) {
            uint16_t *p = (uint16_t *)row;
            for (uint32_t x = 0; x < row_pixels; x++) p[x] = (uint16_t)g_white;
        } else {
            uint32_t *p = (uint32_t *)row;
            for (uint32_t x = 0; x < row_pixels; x++) p[x] = g_white;
        }
    }
    epd_full();
}

/* color RRGGBB — set pen color */
static void cmd_color(uint32_t rgb)
{
    g_draw_color = rgb & 0xFFFFFF;
}

/* ── Command dispatch ─────────────────────────────────────────────────────── */

/* Returns 1 if client should disconnect (quit command), 0 to continue */
static int dispatch(char *line)
{
    int x, y, p, r, x1, y1, w;
    unsigned int rgb;

    if (strncmp(line, "pen_up", 6) == 0) {
        cmd_pen_up();
    } else if (sscanf(line, "pen %d %d %d", &x, &y, &p) == 3) {
        cmd_pen(x, y, p);
    } else if (sscanf(line, "erase_line %d %d %d %d %d", &x, &y, &x1, &y1, &w) == 5) {
        cmd_erase_line(x, y, x1, y1, w);
    } else if (sscanf(line, "erase %d %d %d", &x, &y, &r) == 3) {
        cmd_erase(x, y, r);
    } else if (sscanf(line, "color %06x", &rgb) == 1) {
        cmd_color(rgb);
    } else if (strncmp(line, "clear", 5) == 0) {
        cmd_clear();
    } else if (strncmp(line, "refresh", 7) == 0) {
        dirty_include(0, 0, 0);
        dirty_include((int)g_xres - 1, (int)g_yres - 1, 0);
        epd_partial();
    } else if (strncmp(line, "move ", 5) == 0) {
        if (sscanf(line + 5, "%d %d", &x, &y) == 2) {
            g_last_x = x; g_last_y = y;
        }
    } else if (strncmp(line, "quit", 4) == 0) {
        return 1;
    }
    /* Unknown commands are silently ignored — forward compatibility */
    return 0;
}

/* ── TCP server ───────────────────────────────────────────────────────────── */

static void serve_client(int cfd)
{
    char buf[CMD_BUF * 2];
    int  used = 0;

    printf("[lamp] client connected\n");

    while (g_running) {
        int n = (int)recv(cfd, buf + used, sizeof(buf) - 1 - used, 0);
        if (n <= 0) break;
        used += n;
        buf[used] = '\0';

        /* Process all complete newline-terminated commands in buffer */
        char *start = buf;
        char *nl;
        while ((nl = memchr(start, '\n', (size_t)(buf + used - start))) != NULL) {
            *nl = '\0';
            /* Strip carriage return if present (Windows line endings) */
            if (nl > start && *(nl - 1) == '\r') *(nl - 1) = '\0';

            if (*start && dispatch(start)) {
                printf("[lamp] quit command received\n");
                g_running = 0;
                goto done;
            }
            start = nl + 1;
        }

        /* Compact unconsumed bytes to front of buffer */
        int remaining = (int)(buf + used - start);
        if (remaining > 0)
            memmove(buf, start, (size_t)remaining);
        used = remaining;

        /* Overflow guard: if no newline in a full buffer, discard */
        if (used >= CMD_BUF) {
            fprintf(stderr, "[lamp] command buffer overflow — discarding\n");
            used = 0;
        }
    }
done:
    printf("[lamp] client disconnected\n");
    close(cfd);
}

/* ── Framebuffer init ─────────────────────────────────────────────────────── */

static int fb_init(void)
{
    g_fb_fd = open(FB_DEVICE, O_RDWR);
    if (g_fb_fd < 0) {
        perror("[lamp] open " FB_DEVICE);
        return -1;
    }

    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;

    if (ioctl(g_fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("[lamp] FBIOGET_VSCREENINFO");
        return -1;
    }
    if (ioctl(g_fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        perror("[lamp] FBIOGET_FSCREENINFO");
        return -1;
    }

    g_xres      = vinfo.xres;
    g_yres      = vinfo.yres;
    g_bpp       = vinfo.bits_per_pixel;
    g_bpp_bytes = g_bpp / 8;
    g_stride    = finfo.line_length;
    g_fb_size   = (size_t)finfo.smem_len;

    /* Read actual pixel component offsets from driver */
    g_r_off = vinfo.red.offset;
    g_g_off = vinfo.green.offset;
    g_b_off = vinfo.blue.offset;

    /* If driver reports zeroed offsets (some Codex Linux versions), use
     * safe defaults: XRGB8888 (matches observed 32bpp FB on Codex 5.6.75) */
    if (g_bpp == 32 && g_r_off == 0 && g_g_off == 0 && g_b_off == 0) {
        fprintf(stderr, "[lamp] WARNING: zero pixel offsets from driver, "
                        "defaulting to XRGB8888 (r=16 g=8 b=0)\n");
        g_r_off = 16; g_g_off = 8; g_b_off = 0;
    }

    printf("[lamp] framebuffer: %ux%u %ubpp  stride=%u  r@%u g@%u b@%u\n",
           g_xres, g_yres, g_bpp, g_stride, g_r_off, g_g_off, g_b_off);

    /* Map framebuffer into process memory */
    g_fb_map = mmap(NULL, g_fb_size, PROT_READ | PROT_WRITE,
                    MAP_SHARED, g_fb_fd, 0);
    if (g_fb_map == MAP_FAILED) {
        perror("[lamp] mmap framebuffer");
        return -1;
    }

    /* Pre-compute white/black for this pixel format */
    g_white = make_pixel(0xFF, 0xFF, 0xFF);
    g_black = make_pixel(0x00, 0x00, 0x00);

    dirty_reset();
    return 0;
}

static void fb_cleanup(void)
{
    if (g_fb_map != MAP_FAILED) munmap(g_fb_map, g_fb_size);
    if (g_fb_fd  >= 0)          close(g_fb_fd);
}

/* ── Signal handling ──────────────────────────────────────────────────────── */

static void sig_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

/* ── Main ─────────────────────────────────────────────────────────────────── */

int main(int argc, char *argv[])
{
    (void)argc; (void)argv;

    signal(SIGTERM, sig_handler);
    signal(SIGINT,  sig_handler);
    signal(SIGPIPE, SIG_IGN);  /* don't crash on broken TCP connection */

    /* Write PID file for systemd / uninstall script */
    FILE *pf = fopen(PID_FILE, "w");
    if (pf) { fprintf(pf, "%d\n", getpid()); fclose(pf); }

    if (fb_init() < 0) return 1;

    /* TCP server socket */
    int sfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sfd < 0) { perror("[lamp] socket"); fb_cleanup(); return 1; }

    int opt = 1;
    setsockopt(sfd, SOL_SOCKET,  SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(sfd, IPPROTO_TCP, TCP_NODELAY,  &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family      = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port        = htons(LAMP_PORT)
    };
    if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[lamp] bind"); close(sfd); fb_cleanup(); return 1;
    }
    if (listen(sfd, 4) < 0) {
        perror("[lamp] listen"); close(sfd); fb_cleanup(); return 1;
    }

    printf("[lamp] ready on port %d  (fb=%ux%u %ubpp)\n",
           LAMP_PORT, g_xres, g_yres, g_bpp);

    /* Non-blocking accept loop so SIGTERM is handled promptly */
    int flags = fcntl(sfd, F_GETFL, 0);
    fcntl(sfd, F_SETFL, flags | O_NONBLOCK);

    while (g_running) {
        struct sockaddr_in cli;
        socklen_t cli_len = sizeof(cli);
        int cfd = accept(sfd, (struct sockaddr *)&cli, &cli_len);
        if (cfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                usleep(50000);  /* 50ms poll interval */
                continue;
            }
            if (errno == EINTR) continue;
            perror("[lamp] accept");
            break;
        }
        /* Restore blocking for the client connection */
        int cflags = fcntl(cfd, F_GETFL, 0);
        fcntl(cfd, F_SETFL, cflags & ~O_NONBLOCK);
        serve_client(cfd);
    }

    printf("[lamp] shutting down\n");
    close(sfd);
    fb_cleanup();
    unlink(PID_FILE);
    return 0;
}
