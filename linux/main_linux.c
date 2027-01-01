/*
 * Clockwise & family -- desktop pets for Linux (X11, and Wayland through XWayland).
 * This file is only the Linux side: windows, drawing, speech bubbles, menus, input, timing, the blood layer.
 * Everything the pets DO lives in src/core.h, shared with the Windows and macOS builds -- so Linux now has the same
 * friends (including Trey), behaviour, physics, gun mode and cursor grabbing as the other two.
 *
 *   Right-click a pet for the menu. Click = poke, drag = pick up (throw by letting go mid-swing),
 *   rub over the head = pet, double-click = hop.
 *   Settings are saved in ~/.config/clockwise-family/settings.ini.
 *   Usage: ./Clockwise [tiny|medium|big] [--scale=F]
 *
 * Needs a compositor (almost every desktop has one) for smooth edges; without one the pets are drawn with
 * hard-edged shaped windows instead.
 * Gunshots play through paplay / pw-play / aplay; "Custom image" takes a PNG (file dialog from zenity or kdialog).
 * Not supported here (yet): the tray icon (use the right-click menu on a pet, or start Clockwise again for the settings).
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/file.h>
#include <signal.h>
static int g_wayland;                  /* running under XWayland: the pointer is only known over X windows, and cannot be moved */
typedef unsigned long Window;          /* the X11 type too: other apps' windows and ours */
#define CW_CURSOR_GRAB 1
#define CW_AI 1
#define CW_MODS 1
#define CW_ASSET "Clockwise-linux-x64-debian-arch.AppImage"
#define CW_CAN_CARRY (!g_wayland)
#define CW_ROPE 1
#define CW_ROPE_RASTER 1
#include "core.h"                      /* before the X headers: they #define names such as None and Status */
#include "ui.h"
#include "httpd.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/XKBlib.h>
#include <X11/extensions/shape.h>
#include <X11/extensions/Xrandr.h>
#include <X11/Xft/Xft.h>

/* ------------------------------------------------------------------ X connection */
static Display *dpy;
static int scr_n;
static Window root_win;
static Visual *vis32;                  /* 32-bit ARGB visual */
static Colormap cmap32;
static int g_comp;                     /* a compositing manager is running */
static GC gc32;
static Atom a_opacity, a_client_stack, a_workarea, a_wm_state, a_state_hidden, a_net_type, a_type_desktop, a_type_dock,
            a_wm_name_net, a_frame_ext, a_gtk_ext, a_client_list, a_strut, a_cur_desktop, a_win_desktop, a_cm;
static double g_dpi = 1;              /* screen scale, from the desktop's Xft.dpi */
static volatile sig_atomic_t g_quit, g_want_studio;
static int g_firing, g_fire_t, g_fire_who = -1;

/* ------------------------------------------------------------------ Discord Rich Presence IPC */
/* Discord IPC frame: 4-byte LE opcode, 4-byte LE length, then JSON.
   Opcodes: 0 handshake, 1 frame, 2 close, 3 ping, 4 pong.
   Flow: connect to discord-ipc-N, send handshake, wait for the READY frame,
   only then send SET_ACTIVITY. Pings must be answered with pongs. */
#define DISCORD_IPC_MAX 4096
static int g_discord_sock = -1;
static int g_discord_state;                      /* 0 = offline, 1 = handshake sent, 2 = ready */
static int g_discord_assets = 1;
static time_t g_discord_retry_at, g_discord_handshake_at, g_discord_last_set;
static long long g_discord_start_ms;
static unsigned char g_discord_rx[DISCORD_IPC_MAX];
static int g_discord_rxlen;
#ifdef MSG_NOSIGNAL
#define CW_SEND_FLAGS MSG_NOSIGNAL
#else
#define CW_SEND_FLAGS 0
#endif

static const char *discord_client_id(void)
{
    const char *e = getenv("CLOCKWISE_DISCORD_CLIENT_ID");
    return (e && *e) ? e : "1586507911167737905";
}

static int discord_send(int op, const char *json)
{
    if (g_discord_sock < 0) return 0;
    size_t len = strlen(json);
    unsigned char hdr[8];
    uint32_t o = (uint32_t)op, l = (uint32_t)len;
    memcpy(hdr, &o, 4); memcpy(hdr + 4, &l, 4);
    if (send(g_discord_sock, hdr, 8, CW_SEND_FLAGS) != 8) return 0;
    if (send(g_discord_sock, json, len, CW_SEND_FLAGS) != (ssize_t)len) return 0;
    return 1;
}

static void discord_close(void)
{
    if (g_discord_sock >= 0) close(g_discord_sock);
    g_discord_sock = -1;
    g_discord_state = 0;
    g_discord_rxlen = 0;
}

/* a button under the status. (Discord shows it to everybody else, not on your own profile) */
#define DISCORD_BUTTONS "\"buttons\":[{\"label\":\"Download\",\"url\":\"https://github.com/gigachadtrey/clockwise-modded/releases\"}]"
static void discord_send_activity(void)
{
    if (!g_discord_start_ms) g_discord_start_ms = (long long)time(NULL) * 1000LL;
    char json[768];
    if (g_discord_assets)
        snprintf(json, sizeof json,
            "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%d,\"activity\":{"
            "\"state\":\"Playing with desktop pets\",\"details\":\"Clockwise & family\","
            "\"assets\":{\"large_image\":\"clockwise\",\"large_text\":\"Clockwise\"},"
            "\"timestamps\":{\"start\":%lld},\"instance\":false," DISCORD_BUTTONS "}},\"nonce\":\"cw-1\"}",
            (int)getpid(), g_discord_start_ms);
    else
        snprintf(json, sizeof json,
            "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%d,\"activity\":{"
            "\"state\":\"Playing with desktop pets\",\"details\":\"Clockwise & family\","
            "\"timestamps\":{\"start\":%lld},\"instance\":false," DISCORD_BUTTONS "}},\"nonce\":\"cw-1\"}",
            (int)getpid(), g_discord_start_ms);
    g_discord_last_set = time(NULL);
    if (!discord_send(1, json)) discord_close();
}

static int discord_try_path(const char *path)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 0;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) { close(fd); return 0; }
    strcpy(addr.sun_path, path);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) { close(fd); return 0; }
    g_discord_sock = fd;
    return 1;
}

static int discord_connect(void)
{
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    const char *home = getenv("HOME");
    for (int i = 0; i < 10; i++) {
        char path[512];
        int ok = 0;
        if (xdg && *xdg) {
            snprintf(path, sizeof path, "%s/discord-ipc-%d", xdg, i);
            ok = discord_try_path(path);
            if (!ok) { snprintf(path, sizeof path, "%s/app/com.discordapp.Discord/discord-ipc-%d", xdg, i); ok = discord_try_path(path); }
            if (!ok) { snprintf(path, sizeof path, "%s/snap.discord/discord-ipc-%d", xdg, i); ok = discord_try_path(path); }
            if (!ok) { snprintf(path, sizeof path, "%s/.flatpak/com.discordapp.Discord/discord-ipc-%d", xdg, i); ok = discord_try_path(path); }
        }
        if (!ok) { snprintf(path, sizeof path, "/run/user/%d/discord-ipc-%d", (int)getuid(), i); ok = discord_try_path(path); }
        if (!ok) { snprintf(path, sizeof path, "/tmp/discord-ipc-%d", i); ok = discord_try_path(path); }
        if (!ok && home && *home) { snprintf(path, sizeof path, "%s/.discord/ipc-%d", home, i); ok = discord_try_path(path); }
        if (!ok) continue;
        g_discord_rxlen = 0;
        g_discord_state = 1;
        char json[128];
        snprintf(json, sizeof json, "{\"v\":1,\"client_id\":\"%s\"}", discord_client_id());
        if (!discord_send(0, json)) { discord_close(); continue; }
        g_discord_handshake_at = time(NULL);
        return 1;
    }
    return 0;
}

static void discord_frame(uint32_t op, char *msg)
{
    if (op == 3) { if (!discord_send(4, msg)) discord_close(); return; }   /* ping -> pong */
    if (op == 2) { discord_close(); return; }                              /* closed by Discord */
    if (op != 1) return;                                                   /* frame (READY / command replies) */
    if (strstr(msg, "\"READY\"")) {
        g_discord_state = 2;
        discord_send_activity();
        return;
    }
    if (g_discord_state == 1) { discord_close(); return; }                 /* handshake refused */
    if (strstr(msg, "\"evt\":\"ERROR\"") || strstr(msg, "\"evt\": \"ERROR\"")) {
        if (g_discord_assets) { g_discord_assets = 0; discord_send_activity(); }   /* no art asset on the app: text only */
        return;
    }
    /* SET_ACTIVITY replies echo the accepted activity. If our large_image is missing from the echo,
       the Discord app has no art asset saved under that name (Discord silently drops images it doesn't
       know) - resend once without assets so the presence still says something useful. */
    if (g_discord_assets && strstr(msg, "SET_ACTIVITY") && strstr(msg, "\"application_id\"") &&
        !strstr(msg, "\"large_image\"")) {
        g_discord_assets = 0;
        discord_send_activity();
    }
}

/* Non-blocking read of Discord's replies: answers pings, catches close/ERROR frames and READY. */
static void discord_poll(void)
{
    while (g_discord_sock >= 0) {
        if (g_discord_rxlen >= (int)sizeof g_discord_rx) { discord_close(); return; }
        ssize_t n = recv(g_discord_sock, g_discord_rx + g_discord_rxlen,
                         sizeof g_discord_rx - (size_t)g_discord_rxlen, MSG_DONTWAIT);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            discord_close();
            return;
        }
        if (n == 0) { discord_close(); return; }
        g_discord_rxlen += (int)n;
        int off = 0;
        while (g_discord_rxlen - off >= 8) {
            uint32_t op = 0, len = 0;
            memcpy(&op, g_discord_rx + off, 4);
            memcpy(&len, g_discord_rx + off + 4, 4);
            if (len > sizeof g_discord_rx - 8) { discord_close(); return; }
            if ((uint32_t)(g_discord_rxlen - off - 8) < len) break;
            char msg[DISCORD_IPC_MAX];
            memcpy(msg, g_discord_rx + off + 8, len);
            msg[len] = 0;
            off += 8 + (int)len;
            discord_frame(op, msg);
        }
        if (g_discord_sock < 0) return;
        if (off) { memmove(g_discord_rx, g_discord_rx + off, (size_t)(g_discord_rxlen - off)); g_discord_rxlen -= off; }
    }
}

static void discord_init(void)
{
    g_discord_retry_at = 0;
}

static void discord_shutdown(void)
{
    discord_close();
}

static void discord_tick(void)
{
    if (!g_discord_on) { discord_close(); g_discord_retry_at = 0; return; }   /* closing clears the status */
    time_t now = time(NULL);
    if (g_discord_sock < 0) {
        if (now < g_discord_retry_at) return;
        if (!discord_connect()) { g_discord_retry_at = now + 3; return; }
        return;                                   /* wait for READY on a later tick */
    }
    discord_poll();
    if (g_discord_sock < 0) { g_discord_retry_at = now + 3; return; }
    if (g_discord_state == 1 && now - g_discord_handshake_at > 5) {
        discord_close();
        g_discord_retry_at = now + 3;
        return;
    }
    if (g_discord_state == 2 && now - g_discord_last_set >= 15)
        discord_send_activity();                  /* periodic refresh */
}

static int x_error(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }     /* windows come and go */

/* ------------------------------------------------------------------ text helpers */
static void wc2u8(const wchar_t *w, char *o, int cap, XftFont *f)
{
    int n = 0;
    for (; *w && n < cap - 5; w++) {
        unsigned c = (unsigned)*w;
        if (f && c >= 0x80 && !XftCharExists(dpy, f, c)) {
            if (c == 0x2665) { o[n++] = '<'; o[n++] = '3'; }
            continue;
        }
        if (c < 0x80) o[n++] = (char)c;
        else if (c < 0x800) { o[n++] = (char)(0xC0 | (c >> 6)); o[n++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o[n++] = (char)(0xE0 | (c >> 12)); o[n++] = (char)(0x80 | ((c >> 6) & 63)); o[n++] = (char)(0x80 | (c & 63)); }
        else { o[n++] = (char)(0xF0 | (c >> 18)); o[n++] = (char)(0x80 | ((c >> 12) & 63)); o[n++] = (char)(0x80 | ((c >> 6) & 63)); o[n++] = (char)(0x80 | (c & 63)); }
    }
    o[n] = 0;
}
static int text_w(XftFont *f, const char *s, int len)
{
    XGlyphInfo e; XftTextExtentsUtf8(dpy, f, (const FcChar8 *)s, len, &e); return e.xOff;
}

/* ------------------------------------------------------------------ settings (tiny key=value file) */
static char g_ini_path[512];
typedef struct { char k[96]; char v[1100]; } KV;
static KV *g_kv; static int g_nkv, g_kvcap, g_kv_dirty;
static void kv_key(const wchar_t *sec, const wchar_t *key, char *o)
{
    char a[64], b[64]; wc2u8(sec, a, 64, NULL); wc2u8(key, b, 64, NULL); snprintf(o, 96, "%s.%s", a, b);
}
static void ini_save(void)                  /* written beside the old file and then swapped in, so a crash cannot leave half a file */
{
    if (!g_ini_path[0] || !g_kv_dirty) return;
    g_kv_dirty = 0;
    char tmp[540]; snprintf(tmp, sizeof tmp, "%s.new", g_ini_path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);      /* there can be an API key in it: nobody else's business */
    FILE *f = fd < 0 ? NULL : fdopen(fd, "w"); if (!f) return;
    for (int i = 0; i < g_nkv; i++) fprintf(f, "%s=%s\n", g_kv[i].k, g_kv[i].v);
    int ok = !ferror(f);
    if (fclose(f) || !ok || rename(tmp, g_ini_path)) unlink(tmp);
}
static void kv_add(const char *k, const char *v)
{
    if (g_nkv == g_kvcap) {
        KV *n = (KV *)realloc(g_kv, sizeof(KV) * (size_t)(g_kvcap + 128));
        if (!n) return;
        g_kv = n; g_kvcap += 128;
    }
    snprintf(g_kv[g_nkv].k, sizeof g_kv->k, "%s", k); snprintf(g_kv[g_nkv].v, sizeof g_kv->v, "%s", v); g_nkv++;
}
static void ini_load(void)
{
    const char *home = getenv("HOME"), *xdg = getenv("XDG_CONFIG_HOME");
    char dir[400];
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/clockwise-family", xdg);
    else if (home) snprintf(dir, sizeof dir, "%s/.config/clockwise-family", home);
    else return;
    char cmd[420]; snprintf(cmd, sizeof cmd, "%s", dir);
    for (char *p = cmd + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(cmd, 0755); *p = '/'; }
    mkdir(cmd, 0755);
    snprintf(g_ini_path, sizeof g_ini_path, "%s/settings.ini", dir);
    FILE *f = fopen(g_ini_path, "r"); if (!f) return;
    char line[1300];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0; char *v = eq + 1; v[strcspn(v, "\r\n")] = 0;
        kv_add(line, v);
    }
    fclose(f);
}
static const char *kv_find(const char *k) { for (int i = 0; i < g_nkv; i++) if (!strcmp(g_kv[i].k, k)) return g_kv[i].v; return NULL; }
static void kv_set(const char *k, const char *v)          /* saved by ini_save() a moment later, many changes at once */
{
    for (int i = 0; i < g_nkv; i++) if (!strcmp(g_kv[i].k, k)) {
        if (strcmp(g_kv[i].v, v)) { snprintf(g_kv[i].v, sizeof g_kv->v, "%s", v); g_kv_dirty = 1; }
        return;
    }
    kv_add(k, v); g_kv_dirty = 1;
}
static int u82wc(const char *s, wchar_t *out, int cap)
{
    int n = 0;
    for (const unsigned char *c = (const unsigned char *)s; *c && n < cap - 1;) {
        unsigned u = *c++;
        if (u >= 0xF0 && c[0] && c[1] && c[2]) { u = ((u & 7) << 18) | ((c[0] & 63u) << 12) | ((c[1] & 63u) << 6) | (c[2] & 63u); c += 3; }
        else if (u >= 0xE0 && c[0] && c[1]) { u = ((u & 15) << 12) | ((c[0] & 63u) << 6) | (c[1] & 63u); c += 2; }
        else if (u >= 0xC0 && c[0]) { u = ((u & 31) << 6) | (c[0] & 63u); c += 1; }
        out[n++] = (wchar_t)u;
    }
    out[n] = 0;
    return n;
}
static int ini_get(const wchar_t *sec, const wchar_t *key, int def)
{
    char k[96]; kv_key(sec, key, k); const char *v = kv_find(k); return v ? atoi(v) : def;
}
static void ini_put(const wchar_t *sec, const wchar_t *key, int v)
{
    char k[96], b[32]; kv_key(sec, key, k); snprintf(b, sizeof b, "%d", v); kv_set(k, b);
}
static void ini_gets(const wchar_t *sec, const wchar_t *key, wchar_t *out, int cap)
{
    char k[96]; kv_key(sec, key, k); const char *v = kv_find(k);
    u82wc(v ? v : "", out, cap);
}
static void ini_puts(const wchar_t *sec, const wchar_t *key, const wchar_t *val)
{
    char k[96], b[1100]; kv_key(sec, key, k); wc2u8(val, b, sizeof b, NULL); kv_set(k, b);
}

/* ------------------------------------------------------------------ windows we draw */
typedef struct {
    Window wnd, bub;
    uint32_t *bits; int w, h, x, y; int mapped, opa;      /* the pet's picture and place */
    int cw, ch;                                            /* the window itself: only ever grows, see plat_present */
    uint32_t *bbits; int bw, bh, bmapped, bopa;            /* its speech bubble */
} PetWin;
#define PW(p) ((PetWin *)(p)->pdat)

static Window make_win(void)
{
    XSetWindowAttributes at;
    at.override_redirect = True; at.background_pixel = 0; at.border_pixel = 0; at.colormap = cmap32;
    at.event_mask = ButtonPressMask | ExposureMask;
    at.bit_gravity = NorthWestGravity;          /* keep the picture when the size changes; by default X wipes it, which blinks */
    Window w = XCreateWindow(dpy, root_win, 0, 0, 10, 10, 0, 32, InputOutput, vis32,
                             CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWColormap | CWEventMask | CWBitGravity, &at);
    XClassHint ch = { (char *)"clockwise-pet", (char *)"Clockwise" };      /* so people can write rules for their compositor */
    XSetClassHint(dpy, w, &ch);
    static Atom shadow; if (!shadow) shadow = XInternAtom(dpy, "_COMPTON_SHADOW", False);
    unsigned long no = 0; XChangeProperty(dpy, w, shadow, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&no, 1);   /* picom: no box shadow */
    return w;
}
static void set_opacity(Window w, int *cache, int alpha)
{
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;
    if (*cache == alpha + 1) return;
    *cache = alpha + 1;
    if (alpha >= 255) XDeleteProperty(dpy, w, a_opacity);
    else { unsigned long v = (unsigned long)alpha * 0x01010101UL; XChangeProperty(dpy, w, a_opacity, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&v, 1); }
}
static unsigned g_pass_t;                                /* somebody draws with the mouse: clicks go through everyone for the next few ticks */
/* clicks only land on visible pixels (and without a compositor the window is cut to the same outline) */
static void set_shape(Window w, const uint32_t *bits, int W, int H, int click_through)
{
    if (g_pass_t && g_tick - g_pass_t < 8) click_through = 1;
    int rb = (W + 7) / 8;
    unsigned char *m = (unsigned char *)calloc((size_t)rb * H, 1);
    if (!m) return;
    if (!click_through || !g_comp)
        for (int y = 0; y < H; y++) {
            const uint32_t *s = bits + (size_t)y * W; unsigned char *r = m + (size_t)y * rb;
            for (int x = 0; x < W; x++) if ((s[x] >> 24) > 60) r[x >> 3] |= (unsigned char)(1u << (x & 7));
        }
    Pixmap pm = XCreateBitmapFromData(dpy, root_win, (char *)m, (unsigned)W, (unsigned)H);
    free(m);
    if (!pm) return;
    if (click_through) XShapeCombineRectangles(dpy, w, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
    else XShapeCombineMask(dpy, w, ShapeInput, 0, 0, pm, ShapeSet);
    if (!g_comp) XShapeCombineMask(dpy, w, ShapeBounding, 0, 0, pm, ShapeSet);
    XFreePixmap(dpy, pm);
}
static void put_bits(Window w, uint32_t *bits, int W, int H, int sx, int sy, int sw, int sh)
{
    XImage *im = XCreateImage(dpy, vis32, 32, ZPixmap, 0, (char *)bits, (unsigned)W, (unsigned)H, 32, W * 4);
    if (!im) return;
    XPutImage(dpy, w, gc32, im, sx, sy, sx, sy, (unsigned)sw, (unsigned)sh);
    im->data = NULL; XDestroyImage(im);
}

static Window g_menu_bottom;                             /* the first window of the open menu */
static void raise_win(Window w)                         /* show it above the others, but never over an open menu */
{
    if (!g_menu_bottom) { XMapRaised(dpy, w); return; }
    XWindowChanges c; c.sibling = g_menu_bottom; c.stack_mode = Below;
    XConfigureWindow(dpy, w, CWSibling | CWStackMode, &c);
    XMapWindow(dpy, w);
}
static void plat_present(Pet *p, const uint32_t *bits, int W, int H, int x, int y, int alpha)
{
    PetWin *w = PW(p);
    if (!w || W <= 0 || H <= 0) return;
    if (W * H > w->w * w->h || !w->bits) {
        uint32_t *n = (uint32_t *)realloc(w->bits, (size_t)W * H * 4);
        if (!n) return;
        w->bits = n;
    }
    memcpy(w->bits, bits, (size_t)W * H * 4);
    int ow = w->w, oh = w->h;
    /* a tumbling pet's picture changes size every frame. Resizing the window each time makes the compositor throw its
       picture away and start over (he flickers), so the window only grows and the unused rest is left see-through */
    if (W > w->cw || H > w->ch) {
        if (W > w->cw) w->cw = W;
        if (H > w->ch) w->ch = H;
        XMoveResizeWindow(dpy, w->wnd, x, y, (unsigned)w->cw, (unsigned)w->ch);
    } else if (x != w->x || y != w->y) XMoveWindow(dpy, w->wnd, x, y);
    w->w = W; w->h = H; w->x = x; w->y = y;
    set_shape(w->wnd, w->bits, W, H, p->who >= GHOST0 && !thing_tapped(p->who));
    set_opacity(w->wnd, &w->opa, alpha);
    if (!w->mapped) { raise_win(w->wnd); w->mapped = 1; }      /* first: drawing on a window that is not shown is lost */
    put_bits(w->wnd, w->bits, W, H, 0, 0, W, H);
    if (ow > W) XClearArea(dpy, w->wnd, W, 0, (unsigned)(ow - W), 0, False);
    if (oh > H) XClearArea(dpy, w->wnd, 0, H, 0, (unsigned)(oh - H), False);
}
static void plat_move(Pet *p, int x, int y)
{
    PetWin *w = PW(p);
    if (!w) return;
    w->x = x; w->y = y;
    XMoveWindow(dpy, w->wnd, x, y);
    set_opacity(w->wnd, &w->opa, p->alpha);
}

/* ------------------------------------------------------------------ speech bubbles */
static void plat_bubble_place(Pet *p)
{
    PetWin *w = PW(p);
    if (!w || p->b_life <= 0 || !w->bbits) return;
    double hx, hy; head_center(p, &hx, &hy);
    hy -= FS(p)->head_top10 * 0.1 * p->s + bubble_lift(p);
    int x = (int)lround(hx - p->b_w / 2.0), y = (int)lround(hy - p->b_h - 2 * p->s);
    if (x < p->work_l) x = p->work_l;
    if (x + p->b_w > p->work_r) x = p->work_r - p->b_w;
    if (y < p->work_t) y = p->work_t;
    XMoveWindow(dpy, w->bub, x, y);
    set_opacity(w->bub, &w->bopa, p->alpha);
}
static void plat_bubble_hide(Pet *p) { PetWin *w = PW(p); if (w && w->bmapped) { XUnmapWindow(dpy, w->bub); w->bmapped = 0; } }
static unsigned shift_of(unsigned long m) { unsigned s = 0; while (m && !(m & 1)) { m >>= 1; s++; } return s; }
static void plat_say(Pet *p, const wchar_t *text, int ticks)
{
    PetWin *w = PW(p);
    if (!w) return;
    static XftFont *font; static int font_px;
    double fs = g_size < 0.9 ? 0.9 : (g_size > 1.2 ? 1.2 : g_size), k = g_dpi;
    int px = (int)lround(13.0 * fs * k); if (px < 9) px = 9;
    if (!font || font_px != px) {
        if (font) XftFontClose(dpy, font);
        char nm[64]; snprintf(nm, sizeof nm, "Sans:pixelsize=%d:weight=demibold", px);
        font = XftFontOpenName(dpy, scr_n, nm);
        if (!font) font = XftFontOpenName(dpy, scr_n, "Sans");
        if (!font) return;
        font_px = px;
    }
    char u8[600]; wc2u8(text, u8, sizeof u8, font);
    if (!u8[strspn(u8, " ")]) return;                   /* nothing in it that this font can show: no empty bubble */
    /* word wrap at ~190 px */
    char lines[16][240]; int nl = 0, lw[16], maxlw = 0;
    char cur[240] = ""; int have = 0;
    char *dup = strdup(u8), *save = NULL;
    for (char *tok = strtok_r(dup, " ", &save); tok && nl < 15; tok = strtok_r(NULL, " ", &save)) {
        char trial[480]; snprintf(trial, sizeof trial, "%s%s%s", cur, have ? " " : "", tok);
        if (have && text_w(font, trial, (int)strlen(trial)) > (int)(190 * k)) {
            snprintf(lines[nl], 240, "%s", cur); lw[nl] = text_w(font, cur, (int)strlen(cur)); nl++;
            snprintf(cur, sizeof cur, "%s", tok);
        } else snprintf(cur, sizeof cur, "%s", trial);
        have = 1;
    }
    free(dup);
    snprintf(lines[nl], 240, "%s", cur); lw[nl] = text_w(font, cur, (int)strlen(cur)); nl++;
    for (int i = 0; i < nl; i++) if (lw[i] > maxlw) maxlw = lw[i];
    int fh = font->ascent + font->descent;
    int padx = (int)lround(10 * k), pady = (int)lround(5 * k), tail = (int)lround(9 * k), m = 2;
    int bw = maxlw + 2 * padx, bh = nl * fh + 2 * pady;
    if (bw < (int)(34 * k)) bw = (int)(34 * k);
    int W = bw + 2 * m, H = bh + tail + 2 * m;
    int depth = DefaultDepth(dpy, scr_n);
    Visual *dv = DefaultVisual(dpy, scr_n);
    Pixmap pm = XCreatePixmap(dpy, root_win, (unsigned)W, (unsigned)H, (unsigned)depth);
    GC gc = XCreateGC(dpy, pm, 0, NULL);
    XSetForeground(dpy, gc, WhitePixel(dpy, scr_n)); XFillRectangle(dpy, pm, gc, 0, 0, (unsigned)W, (unsigned)H);
    XftDraw *d = XftDrawCreate(dpy, pm, dv, DefaultColormap(dpy, scr_n));
    XftColor col; XRenderColor rc = { 0x2222, 0x1e1e, 0x2a2a, 0xffff };
    XftColorAllocValue(dpy, dv, DefaultColormap(dpy, scr_n), &rc, &col);
    for (int i = 0; i < nl; i++)
        XftDrawStringUtf8(d, &col, font, m + padx + (bw - 2 * padx - lw[i]) / 2, m + pady + font->ascent + i * fh, (const FcChar8 *)lines[i], (int)strlen(lines[i]));
    XftColorFree(dpy, dv, DefaultColormap(dpy, scr_n), &col);
    XftDrawDestroy(d);
    XImage *xi = XGetImage(dpy, pm, 0, 0, (unsigned)W, (unsigned)H, AllPlanes, ZPixmap);
    XFreeGC(dpy, gc); XFreePixmap(dpy, pm);
    if (!xi) return;
    free(w->bbits);
    w->bbits = (uint32_t *)malloc((size_t)W * H * 4);
    unsigned rs = shift_of(dv->red_mask), gs = shift_of(dv->green_mask), bs = shift_of(dv->blue_mask);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            unsigned long px2 = XGetPixel(xi, x, y);
            unsigned r = (unsigned)((px2 & dv->red_mask) >> rs) & 255, g = (unsigned)((px2 & dv->green_mask) >> gs) & 255, b = (unsigned)((px2 & dv->blue_mask) >> bs) & 255;
            w->bbits[(size_t)y * W + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    XDestroyImage(xi);
    bubble_shape(w->bbits, W, H, m, bw, bh, k);
    w->bw = W; w->bh = H;
    p->b_w = W; p->b_h = H; p->b_life = ticks * 3;     /* bubbles stay up three times as long */
    XResizeWindow(dpy, w->bub, (unsigned)W, (unsigned)H);
    set_shape(w->bub, w->bbits, W, H, 1);
    plat_bubble_place(p);
    raise_win(w->bub); w->bmapped = 1;
    put_bits(w->bub, w->bbits, W, H, 0, 0, W, H);           /* after showing it: drawing on a hidden window is lost */
}

/* ------------------------------------------------------------------ pet windows */
static void plat_pet_create(Pet *p)
{
    PetWin *w = (PetWin *)calloc(1, sizeof(PetWin));
    p->pdat = w;
    w->wnd = make_win(); w->bub = make_win();
    XSelectInput(dpy, w->bub, ExposureMask);
    p->wnd = w->wnd; p->bub = w->bub;
}
static int pointer_state(int *x, int *y);
static int plat_button(void) { int x, y; return (pointer_state(&x, &y) & Button1Mask) != 0; }
static void plat_ghost_top(Pet *p) { PetWin *w = PW(p); if (w && w->mapped) raise_win(w->wnd); }
static void plat_ghost_touch(Pet *p, int on) { (void)p; (void)on; }      /* (its next picture is cut out like that: thing_tapped) */
static void plat_pet_destroy(Pet *p)
{
    PetWin *w = PW(p);
    if (!w) return;
    if (g_fire_who == p->who) { g_firing = 0; g_fire_who = -1; }
    XDestroyWindow(dpy, w->wnd); XDestroyWindow(dpy, w->bub);
    free(w->bits); free(w->bbits); free(w); p->pdat = NULL;
    XFlush(dpy);
}
static void plat_quit(void) { g_quit = 1; }

/* every monitor and the part of it that panels leave free. Read again when something about the screen changes. */
typedef struct { int l, t, r, b, wl, wt, wr, wb; } Mon;
static Mon g_mon[16]; static int g_nmon, g_sw, g_sh, g_rr_ev = -1, g_mon_stale = 1;
static long *read_cards(Window w, Atom prop, Atom type, int max, int *count)      /* XFree the answer */
{
    Atom act; int fmt; unsigned long n = 0, left; unsigned char *d = NULL;
    *count = 0;
    if (XGetWindowProperty(dpy, w, prop, 0, max, False, type, &act, &fmt, &n, &left, &d) != Success || !d) return NULL;
    if (fmt != 32 || !n) { XFree(d); return NULL; }
    *count = (int)n;
    return (long *)d;
}
static int current_desktop(void) { int n; long *v = read_cards(root_win, a_cur_desktop, XA_CARDINAL, 1, &n); int d = v ? (int)v[0] : -1; if (v) XFree(v); return d; }
static void mon_cut(Mon *m, int l, int t, int r, int b)      /* keep only this part, unless that leaves next to nothing */
{
    if (l < m->wl) l = m->wl;
    if (t < m->wt) t = m->wt;
    if (r > m->wr) r = m->wr;
    if (b > m->wb) b = m->wb;
    if (r - l < (m->r - m->l) / 2 || b - t < (m->b - m->t) / 2) return;
    m->wl = l; m->wt = t; m->wr = r; m->wb = b;
}
static void read_monitors(void)
{
    Window rw; int gx, gy, n = 0; unsigned gw = 0, gh = 0, bw, dep;
    XGetGeometry(dpy, root_win, &rw, &gx, &gy, &gw, &gh, &bw, &dep);
    g_sw = gw ? (int)gw : DisplayWidth(dpy, scr_n); g_sh = gh ? (int)gh : DisplayHeight(dpy, scr_n);
    g_nmon = 0;
    int maj = 0, min = 0;
    if (g_rr_ev >= 0 && XRRQueryVersion(dpy, &maj, &min) && (maj > 1 || min >= 5)) {
        XRRMonitorInfo *mi = XRRGetMonitors(dpy, root_win, True, &n);
        for (int pass = 0; pass < 2; pass++)                    /* the main one first */
            for (int i = 0; mi && i < n && g_nmon < 16; i++) {
                if ((mi[i].primary != 0) != (pass == 0) || mi[i].width < 100 || mi[i].height < 100) continue;
                Mon m = { mi[i].x, mi[i].y, mi[i].x + mi[i].width, mi[i].y + mi[i].height, 0, 0, 0, 0 };
                int twin = 0;
                for (int k = 0; k < g_nmon; k++) if (g_mon[k].l == m.l && g_mon[k].t == m.t) twin = 1;      /* mirrored */
                if (!twin) g_mon[g_nmon++] = m;
            }
        if (mi) XRRFreeMonitors(mi);
    }
    if (!g_nmon) { Mon m = { 0, 0, g_sw, g_sh, 0, 0, 0, 0 }; g_mon[g_nmon++] = m; }
    int desk = current_desktop(); if (desk < 0) desk = 0;
    char nm[40]; snprintf(nm, sizeof nm, "_GTK_WORKAREAS_D%d", desk);
    int ng, nw, nc; long *gtk = read_cards(root_win, XInternAtom(dpy, nm, False), XA_CARDINAL, 64, &ng);       /* GNOME: one per monitor */
    long *wa = read_cards(root_win, a_workarea, XA_CARDINAL, 256, &nw), *cl = read_cards(root_win, a_client_list, XA_WINDOW, 1024, &nc);
    for (int i = 0; i < g_nmon; i++) {
        Mon *m = &g_mon[i];
        m->wl = m->l; m->wt = m->t; m->wr = m->r; m->wb = m->b;
        for (int k = 0; k + 3 < ng; k += 4) {
            long cx = gtk[k] + gtk[k + 2] / 2, cy = gtk[k + 1] + gtk[k + 3] / 2;
            if (cx >= m->l && cx < m->r && cy >= m->t && cy < m->b) mon_cut(m, (int)gtk[k], (int)gtk[k + 1], (int)(gtk[k] + gtk[k + 2]), (int)(gtk[k + 1] + gtk[k + 3]));
        }
        int at = nw >= desk * 4 + 4 ? desk * 4 : 0;
        if (!ng && nw >= 4) mon_cut(m, (int)wa[at], (int)wa[at + 1], (int)(wa[at] + wa[at + 2]), (int)(wa[at + 1] + wa[at + 3]));
    }
    for (int c = 0; c < nc; c++) {                               /* panels say how much of which screen edge they take */
        int ns; long *s = read_cards((Window)cl[c], a_strut, XA_CARDINAL, 12, &ns);
        for (int i = 0; s && ns >= 12 && i < g_nmon; i++) {
            Mon *m = &g_mon[i];
            if (s[0] > m->l && s[0] < m->r && s[4] < m->b && s[5] >= m->t) mon_cut(m, (int)s[0], m->t, m->r, m->b);
            if (s[1] && g_sw - s[1] > m->l && g_sw - s[1] < m->r && s[6] < m->b && s[7] >= m->t) mon_cut(m, m->l, m->t, (int)(g_sw - s[1]), m->b);
            if (s[2] > m->t && s[2] < m->b && s[8] < m->r && s[9] >= m->l) mon_cut(m, m->l, (int)s[2], m->r, m->b);
            if (s[3] && g_sh - s[3] > m->t && g_sh - s[3] < m->b && s[10] < m->r && s[11] >= m->l) mon_cut(m, m->l, m->t, m->r, (int)(g_sh - s[3]));
        }
        if (s) XFree(s);
    }
    if (gtk) XFree(gtk);
    if (wa) XFree(wa);
    if (cl) XFree(cl);
    work_l = g_mon[0].wl; work_t = g_mon[0].wt; work_r = g_mon[0].wr; work_b = g_mon[0].wb;
    if (g_debug) for (int i = 0; i < g_nmon; i++) fprintf(stderr, "monitor %d: %d,%d-%d,%d free %d,%d-%d,%d\n", i, g_mon[i].l, g_mon[i].t, g_mon[i].r, g_mon[i].b, g_mon[i].wl, g_mon[i].wt, g_mon[i].wr, g_mon[i].wb);
}
static const Mon *mon_at(double x, double y)                    /* the nearest one if the point is on none */
{
    const Mon *best = &g_mon[0]; double bd = 1e18;
    for (int i = 0; i < g_nmon; i++) {
        const Mon *m = &g_mon[i];
        double dx = x < m->l ? m->l - x : x >= m->r ? x - m->r + 1 : 0, dy = y < m->t ? m->t - y : y >= m->b ? y - m->b + 1 : 0, d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = m; }
    }
    return best;
}
static int plat_mon_at(double x, double y, int work[4], int mon[4])
{
    const Mon *m = mon_at(x, y); if (x < m->l || x >= m->r || y < m->t || y >= m->b) return 0;
    work[0] = m->wl; work[1] = m->wt; work[2] = m->wr; work[3] = m->wb; mon[0] = m->l; mon[1] = m->t; mon[2] = m->r; mon[3] = m->b; return 1;
}
static void plat_pet_monitor(Pet *p)
{
    const Mon *m = mon_at(p->px, p->py - 60 * p->s);
    p->dpi_k = g_dpi;
    p->work_l = m->wl; p->work_t = m->wt; p->work_r = m->wr; p->work_b = m->wb;
    p->mon_l = m->l; p->mon_t = m->t; p->mon_r = m->r; p->mon_b = m->b;
}

/* ------------------------------------------------------------------ other apps' windows */
static int prop_cards(Window w, Atom prop, long out[4])
{
    Atom act; int fmt; unsigned long n, left; unsigned char *v = NULL; int ok = 0;
    if (XGetWindowProperty(dpy, w, prop, 0, 4, False, XA_CARDINAL, &act, &fmt, &n, &left, &v) == Success && v && n >= 4) {
        for (int i = 0; i < 4; i++) out[i] = ((long *)v)[i];
        ok = 1;
    }
    if (v) XFree(v);
    return ok;
}
static int win_hidden(Window w)
{
    Atom act; int fmt; unsigned long n, left; unsigned char *st = NULL; int hid = 0;
    if (XGetWindowProperty(dpy, w, a_wm_state, 0, 32, False, XA_ATOM, &act, &fmt, &n, &left, &st) == Success && st) {
        for (unsigned long i = 0; i < n; i++) if (((Atom *)st)[i] == a_state_hidden) hid = 1;
        XFree(st);
    }
    return hid;
}
static int win_rect(Window w, int *x0, int *yt, int *x1, int *yb)
{
    XWindowAttributes at;
    if (!w || !XGetWindowAttributes(dpy, w, &at) || at.map_state != IsViewable || win_hidden(w)) return 0;
    int wx, wy; Window child;
    if (!XTranslateCoordinates(dpy, w, root_win, 0, 0, &wx, &wy, &child)) return 0;
    *x0 = wx; *x1 = wx + at.width; *yt = wy; *yb = wy + at.height;
    long fe[4];
    if (prop_cards(w, a_gtk_ext, fe)) { *x0 += (int)fe[0]; *x1 -= (int)fe[1]; *yt += (int)fe[2]; *yb -= (int)fe[3]; }       /* invisible shadow margin */
    else if (prop_cards(w, a_frame_ext, fe)) { *x0 -= (int)fe[0]; *x1 += (int)fe[1]; *yt -= (int)fe[2]; *yb += (int)fe[3]; } /* title bar */
    return 1;
}
static int win_has_title(Window w)
{
    Atom act; int fmt; unsigned long n, left; unsigned char *b = NULL; int r = 0;
    if (XGetWindowProperty(dpy, w, a_wm_name_net, 0, 16, False, AnyPropertyType, &act, &fmt, &n, &left, &b) == Success && b) { r = n > 0 && b[0]; XFree(b); }
    if (r) return 1;
    char *name = NULL;
    if (XFetchName(dpy, w, &name) && name) { r = name[0] != 0; XFree(name); }
    return r;
}
static int win_is_desktop(Window w)
{
    Atom act; int fmt; unsigned long n, left; unsigned char *pr = NULL; int bad = 0;
    if (XGetWindowProperty(dpy, w, a_net_type, 0, 16, False, XA_ATOM, &act, &fmt, &n, &left, &pr) == Success && pr) {
        for (unsigned long i = 0; i < n; i++) if (((Atom *)pr)[i] == a_type_desktop || ((Atom *)pr)[i] == a_type_dock) bad = 1;
        XFree(pr);
    }
    return bad;
}
static int is_ours(Window w)
{
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].pdat && (PW(&g_pets[i])->wnd == w || PW(&g_pets[i])->bub == w)) return 1;
    return 0;
}
static void plat_win_nudge(Window w, int dx, int dy, int dw, int dh)
{
    int x0, yt, x1, yb;
    if (!win_rect(w, &x0, &yt, &x1, &yb)) return;
    XEvent e; memset(&e, 0, sizeof e);                      /* ask the window manager; static gravity = client coordinates */
    e.xclient.type = ClientMessage; e.xclient.window = w; e.xclient.format = 32;
    e.xclient.message_type = XInternAtom(dpy, "_NET_MOVERESIZE_WINDOW", False);
    e.xclient.data.l[0] = 10 | (((dx || dy) ? 3 : 0) << 8) | (((dw || dh) ? 12 : 0) << 8) | (2 << 12);
    e.xclient.data.l[1] = x0 + dx; e.xclient.data.l[2] = yt + dy; e.xclient.data.l[3] = x1 - x0 + dw; e.xclient.data.l[4] = yb - yt + dh;
    XSendEvent(dpy, root_win, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}
/* what rarely changes about a window is asked for four times a second instead of thirty: every question is a trip to the X server */
typedef struct { Window w; unsigned seen; int skip, plat; } WinInfo;
static WinInfo g_wi[128];
static const WinInfo *win_info(Window w, int desk)
{
    static WinInfo spare;
    WinInfo *f = &g_wi[(w ^ (w >> 7) ^ (w >> 21)) % 128];
    if (f->w == w && g_tick - f->seen < 8) return f;
    if (f->w != w && f->w && g_tick - f->seen < 2) f = &spare;      /* two windows on one place in the table */
    f->w = w; f->seen = g_tick;
    int n; long *d = read_cards(w, a_win_desktop, XA_CARDINAL, 1, &n);
    f->skip = d && desk >= 0 && (d[0] & 0xffffffffL) != 0xffffffffL && d[0] != desk;       /* on another workspace */
    if (d) XFree(d);
    f->plat = !f->skip && !win_is_desktop(w) && win_has_title(w);
    return f;
}
static void refresh_plats(void)
{
    plats_begin();
    if (g_mon_stale || g_tick % 64 == 0) { g_mon_stale = 0; read_monitors(); }
    int n, desk = current_desktop();
    long *ws = read_cards(root_win, a_client_stack, XA_WINDOW, 1024, &n);
    if (!ws) ws = read_cards(root_win, a_client_list, XA_WINDOW, 1024, &n);
    if (!ws) return;
    for (int i = n; i-- > 0;) {                                    /* the list is bottom to top: walk it top first */
        Window w = (Window)ws[i];
        int x0, yt, x1, yb;
        const WinInfo *f = win_info(w, desk);
        if (f->skip || is_ours(w) || !win_rect(w, &x0, &yt, &x1, &yb) || x1 - x0 < 40 || yb - yt < 30) continue;
        int is_plat = f->plat && x1 - x0 >= 120 && yb - yt >= 80 && x0 < g_sw && x1 > 0 && yt < g_sh && yb > 0;
        plats_window(w, x0, yt, x1, yb, is_plat);
    }
    XFree(ws);
}

/* ------------------------------------------------------------------ pointer */
static int pointer_state(int *x, int *y)
{
    Window r, c; int rx, ry, wx, wy; unsigned m = 0;
    XQueryPointer(dpy, root_win, &r, &c, &rx, &ry, &wx, &wy, &m);
    if (x) *x = rx;
    if (y) *y = ry;
    return (int)m;
}
#ifdef CW_MODS
static unsigned game_keys(void)      /* for cw.keys() of the mods: these nine and no others. (Wayland only tells it while an X program has the keyboard) */
{
    static const KeySym K[9] = { XK_Left, XK_Right, XK_Up, XK_Down, XK_w, XK_a, XK_s, XK_d, XK_space }; char m[32]; unsigned b = 0; XQueryKeymap(dpy, m);
    for (int i = 0; i < 9; i++) { int c = XKeysymToKeycode(dpy, K[i]); if (c && (m[c >> 3] >> (c & 7) & 1)) b |= 1u << i; }
    return b;
}
#endif
static void pointer_pos(int *x, int *y)
{
    int b = pointer_state(x, y);
    if (!g_wayland) return;
    /* XWayland only hears about the pointer over X windows and then repeats the last place forever: after a while, call it gone */
    static int lx, ly; static double t; struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n);
    double now = n.tv_sec + n.tv_nsec * 1e-9;
    if (*x != lx || *y != ly || (b & (Button1Mask | Button2Mask | Button3Mask))) { lx = *x; ly = *y; t = now; }
    else if (now - t > 2) *x = *y = -100000;
}
static void cursor_warp(int x, int y) { XWarpPointer(dpy, None, root_win, 0, 0, 0, 0, x, y); XFlush(dpy); }
static int mouse_buttons(void) { return pointer_state(NULL, NULL) & (Button1Mask | Button2Mask | Button3Mask); }

static int pet_opaque_at(Pet *p, int x, int y)
{
    PetWin *w = PW(p);
    if (!w || !w->bits) return 0;
    int ix = x - w->x, iy = y - w->y;
    if (ix < 0 || iy < 0 || ix >= w->w || iy >= w->h) return 0;
    return (w->bits[(size_t)iy * w->w + ix] >> 24) > 60;
}
static Pet *pet_at(int x, int y)
{
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && pet_opaque_at(&g_pets[i], x, y)) return &g_pets[i];
    return NULL;
}

/* ------------------------------------------------------------------ blood layer: one click-through window per work area (needs a compositor) */
typedef struct { int used, idle, x, y, w, h; Window wnd; uint32_t *bits; Blood *b; int mapped; } Gore;
#define MAX_GORE 4
static Gore g_gore[MAX_GORE];
static void gore_free(Gore *g)
{
    if (!g->used) return;
    XDestroyWindow(dpy, g->wnd); free(g->bits); free(g->b);
    memset(g, 0, sizeof(*g));
}
static Gore *gore_for(Pet *p)
{
    if (!g_comp) return NULL;
    int x = p->work_l, y = p->work_t, w = p->work_r - p->work_l, h = p->work_b - p->work_t;
    for (int i = 0; i < MAX_GORE; i++)
        if (g_gore[i].used && g_gore[i].x == x && g_gore[i].y == y && g_gore[i].w == w && g_gore[i].h == h) { g_gore[i].idle = 0; return &g_gore[i]; }
    for (int i = 0; i < MAX_GORE; i++) {
        Gore *g = &g_gore[i];
        if (g->used || w <= 0 || h <= 0) continue;
        g->bits = (uint32_t *)calloc((size_t)w * h, 4);
        g->b = (Blood *)malloc(sizeof(Blood));
        if (!g->bits || !g->b) { free(g->bits); free(g->b); memset(g, 0, sizeof(*g)); return NULL; }
        bl_init(g->b, w, h, (float)p->s);
        g->b->dirty = 0;
        g->x = x; g->y = y; g->w = w; g->h = h; g->used = 1;
        g->wnd = make_win();
        XSelectInput(dpy, g->wnd, 0);
        XMoveResizeWindow(dpy, g->wnd, x, y, (unsigned)w, (unsigned)h);
        XShapeCombineRectangles(dpy, g->wnd, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
        return g;
    }
    return NULL;
}
static Blood *plat_blood(Pet *p, float *ox, float *oy)
{
    Gore *g = gore_for(p);
    if (!g) return NULL;
    *ox = (float)g->x; *oy = (float)g->y;
    return g->b;
}
static void plat_blood_release(Pet *p) { for (int i = 0; i < MAX_GORE; i++) if (g_gore[i].used) bl_release(g_gore[i].b, p); }
static void plat_blood_clear(void) { for (int i = 0; i < MAX_GORE; i++) if (g_gore[i].used) bl_clear(g_gore[i].b); }
static void restack(void);
static void gore_track(Gore *g)        /* stains on a window move with it and go when it closes */
{
    Blood *b = g->b;
    void *done[48]; int nd = 0;
    for (int i = 0; i < BL_MAXS; i++) {
        BSplat *sp = &b->sp[i];
        if (!sp->used || !sp->tag) continue;
        void *tag = sp->tag;
        int seen = 0;
        for (int k = 0; k < nd; k++) if (done[k] == tag) seen = 1;
        if (seen) continue;
        if (nd < 48) done[nd++] = tag;
        int x0, yt, x1, yb;
        if (!win_rect((Window)tag, &x0, &yt, &x1, &yb)) { bl_drop_tag(b, tag); continue; }
        float cx = (float)(x0 - g->x), cy = (float)(yt - g->y), dx = 0, dy = 0;
        int have = 0;
        for (int k = 0; k < BL_MAXS && !have; k++)
            if (b->sp[k].used && b->sp[k].tag == tag && !isnan(b->sp[k].refx)) { dx = cx - b->sp[k].refx; dy = cy - b->sp[k].refy; have = 1; }
        if (have && (fabsf(dx) > 0.5f || fabsf(dy) > 0.5f)) bl_move_tag(b, tag, dx, dy);
        for (int k = 0; k < BL_MAXS; k++) {
            BSplat *q = &b->sp[k];
            if (!q->used || q->tag != tag) continue;
            if (isnan(q->refx)) { q->refx = cx; q->refy = cy; }
            float X = q->x + g->x, Y = q->y + g->y;
            int on = 0;
            for (int j = 0; j < g_nplats && !on; j++)
                if (g_plats[j].win == (Window)tag && g_plats[j].x0 - 2 <= X && X <= g_plats[j].x1 + 2 && fabsf((float)g_plats[j].y - Y) < 3) on = 1;
            if (!on) bl_kill_splat(b, q);
        }
    }
}
static void gore_tick(int refreshed)
{
    static RPlat rp[MAX_PLATS];
    for (int i = 0; i < MAX_GORE; i++) {
        Gore *g = &g_gore[i];
        if (!g->used) continue;
        int n = 0;
        for (int k = 0; k < g_nplats; k++) {
            Plat *q = &g_plats[k];
            if (q->y <= g->y + 2 || q->y >= g->y + g->h - 2 || q->x1 < g->x || q->x0 > g->x + g->w) continue;
            rp[n].x0 = (float)(q->x0 - g->x); rp[n].x1 = (float)(q->x1 - g->x); rp[n].y = (float)(q->y - g->y); rp[n].tag = (void *)q->win;
            n++;
        }
        bl_step(g->b, rp, n);
        if (refreshed) gore_track(g);
        int r[4];
        if (bl_draw(g->b, g->bits, r)) {
            if (!g->mapped) { XMapWindow(dpy, g->wnd); g->mapped = 1; restack(); }
            int x0 = r[0] < 0 ? 0 : r[0], y0 = r[1] < 0 ? 0 : r[1], x1 = r[2] > g->w ? g->w : r[2], y1 = r[3] > g->h ? g->h : r[3];
            if (x1 > x0 && y1 > y0) put_bits(g->wnd, g->bits, g->w, g->h, x0, y0, x1 - x0, y1 - y0);
        }
        if (bl_busy(g->b)) g->idle = 0;
        else if (++g->idle > 400) gore_free(g);
    }
}

/* ------------------------------------------------------------------ gunshots: made up on the spot, played through paplay / pw-play / aplay */
static char g_snd_path[GUN_COUNT][160];
static void put16(unsigned char *b, int v) { b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8); }
static void put32(unsigned char *b, uint32_t v) { b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8); b[2] = (unsigned char)(v >> 16); b[3] = (unsigned char)(v >> 24); }
static int make_bang_file(int kind, const char *path)
{
    const int sr = 22050;
    float dur = kind == GUN_SHOTGUN ? 0.6f : kind == GUN_MACHINE ? 0.12f : 0.36f;
    float body = kind == GUN_SHOTGUN ? 7.5f : kind == GUN_MACHINE ? 34.0f : 13.0f;
    int n = (int)(sr * dur);
    unsigned char *buf = (unsigned char *)malloc(44 + (size_t)n * 2);
    if (!buf) return 0;
    memcpy(buf, "RIFF", 4); put32(buf + 4, 36 + n * 2); memcpy(buf + 8, "WAVEfmt ", 8);
    put32(buf + 16, 16); put16(buf + 20, 1); put16(buf + 22, 1); put32(buf + 24, sr); put32(buf + 28, sr * 2);
    put16(buf + 32, 2); put16(buf + 34, 16); memcpy(buf + 36, "data", 4); put32(buf + 40, n * 2);
    uint32_t seed = 12345u + kind * 777u;
    float lp = 0, lp2 = 0;
    for (int i = 0; i < n; i++) {
        float t = i / (float)sr;
        seed = seed * 1664525u + 1013904223u;
        float nz = (float)((seed >> 9) & 0xFFFF) / 32768.0f - 1.0f;
        lp += (nz - lp) * 0.12f; lp2 += (lp - lp2) * 0.05f;
        float crack = nz * expf(-t * 140.0f);
        float boom = lp * expf(-t * body) * 1.6f + lp2 * expf(-t * body * 0.6f) * 3.0f;
        float thump = sinf(6.2832f * 58.0f * t) * expf(-t * 22.0f) * (kind == GUN_SHOTGUN ? 0.9f : 0.6f);
        float v = tanhf((0.7f * crack + boom + thump) * 1.4f) * 0.8f;
        if (kind == GUN_KNIFE) v = knife_sample(t, nz, lp);
        if (i < 22) v *= i / 22.0f;
        if (i > n - 200) v *= (n - i) / 200.0f;
        put16(buf + 44 + i * 2, (int)(v * 32000));
    }
    FILE *f = fopen(path, "wb"); int ok = 0;
    if (f) { ok = fwrite(buf, 1, 44 + (size_t)n * 2, f) == 44 + (size_t)n * 2; fclose(f); }
    free(buf);
    return ok;
}
static void sound_init(void)
{
    const char *rt = getenv("XDG_RUNTIME_DIR");
    for (int k = 0; k < GUN_COUNT; k++) {
        snprintf(g_snd_path[k], sizeof(g_snd_path[k]), "%s/clockwise-%ld-%d.wav", (rt && *rt) ? rt : "/tmp", (long)getuid(), k);
        if (!make_bang_file(k, g_snd_path[k])) g_snd_path[k][0] = 0;
    }
}
static void sound_cleanup(void) { for (int k = 0; k < GUN_COUNT; k++) if (g_snd_path[k][0]) unlink(g_snd_path[k]); }
static void plat_evil_sound(int which)
{
    char path[256]; const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(path, sizeof path, "%s/clockwise-%ld-evil%d.wav", (rt && *rt) ? rt : "/tmp", (long)getuid(), which);
    static char made[EVIL_SOUNDS];                            /* (anew each time the program runs: an update may have other ones) */
    if (!made[which] || access(path, R_OK) != 0) {
        unlink(path); int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600); FILE *f = fd < 0 ? NULL : fdopen(fd, "wb"); if (!f) return;
        made[which] = 1; fwrite(EVIL_WAV(which), 1, EVIL_LEN(which), f); fclose(f);
    }
    if (fork() != 0) return;
    int nul = open("/dev/null", O_WRONLY);
    if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
    execlp("paplay", "paplay", path, (char *)NULL);
    execlp("pw-play", "pw-play", path, (char *)NULL);
    execlp("aplay", "aplay", "-q", path, (char *)NULL);
    _exit(0);
}
#ifdef CW_MODS
static void plat_mod_sound(int slot, const unsigned char *wav, size_t n)
{
    static char up[MOD_SOUNDS]; char path[256]; const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(path, sizeof path, "%s/clockwise-%ld-mod%d.wav", (rt && *rt) ? rt : "/tmp", (long)getuid(), slot);
    if (!wav) { if (up[slot]) unlink(path); up[slot] = 0; return; }
    if (!up[slot]) { unlink(path); int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600); if (fd < 0) return; FILE *f = fdopen(fd, "wb"); if (!f) { close(fd); return; } fwrite(wav, 1, n, f); fclose(f); up[slot] = 1; }
    if (fork() != 0) return;
    int nul = open("/dev/null", O_WRONLY);
    if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
    execlp("paplay", "paplay", path, (char *)NULL); execlp("pw-play", "pw-play", path, (char *)NULL); execlp("aplay", "aplay", "-q", path, (char *)NULL);
    _exit(0);
}
#endif
static void plat_shot_sound(int weapon)
{
    static unsigned last;
    if (!g_gun_sound || weapon < 0 || weapon >= GUN_COUNT || !g_snd_path[weapon][0]) return;
    if (g_tick - last < 2) return;                                      /* the machine gun must not fork 30 players a second */
    last = g_tick;
    pid_t c = fork();
    if (c != 0) return;
    int nul = open("/dev/null", O_WRONLY);
    if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
    execlp("paplay", "paplay", g_snd_path[weapon], (char *)NULL);
    execlp("pw-play", "pw-play", g_snd_path[weapon], (char *)NULL);
    execlp("aplay", "aplay", "-q", g_snd_path[weapon], (char *)NULL);
    _exit(0);
}

/* ------------------------------------------------------------------ custom accessory pictures: PNG, decoded with the inflate we already have */
static size_t u32be(const unsigned char *p) { return ((size_t)p[0] << 24) | ((size_t)p[1] << 16) | ((size_t)p[2] << 8) | p[3]; }
static int paeth(int a, int b, int c) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); return pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
static uint32_t *decode_png(const unsigned char *d, size_t n, int *ow, int *oh)
{
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (n < 33 || memcmp(d, sig, 8)) return NULL;
    size_t pos = 8, idat_n = 0, plt_n = 0;
    unsigned w = 0, h = 0; int depth = 0, ctype = -1, interlace = 0;
    unsigned char pal[256 * 3], trns[256]; memset(trns, 255, sizeof(trns));
    unsigned char *z = (unsigned char *)malloc(n);
    if (!z) return NULL;
    while (pos + 12 <= n) {
        size_t len = u32be(d + pos); const unsigned char *t = d + pos + 4, *c = d + pos + 8;
        if (pos + 12 + len > n) break;
        if (!memcmp(t, "IHDR", 4) && len >= 13) { w = (unsigned)u32be(c); h = (unsigned)u32be(c + 4); depth = c[8]; ctype = c[9]; interlace = c[12]; }
        else if (!memcmp(t, "PLTE", 4)) { plt_n = len / 3 > 256 ? 256 : len / 3; memcpy(pal, c, plt_n * 3); }
        else if (!memcmp(t, "tRNS", 4) && ctype == 3) memcpy(trns, c, len > 256 ? 256 : len);
        else if (!memcmp(t, "IDAT", 4)) { memcpy(z + idat_n, c, len); idat_n += len; }
        else if (!memcmp(t, "IEND", 4)) break;
        pos += 12 + len;
    }
    int chans = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!chans || interlace || !w || !h || w > 8192 || h > 8192 || idat_n < 3 || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)) { free(z); return NULL; }
    size_t bpp = (size_t)(chans * depth + 7) / 8, stride = ((size_t)w * chans * depth + 7) / 8;
    unsigned long rawlen = (unsigned long)(stride + 1) * h, slen = (unsigned long)idat_n - 2;
    unsigned char *raw = (unsigned char *)malloc(rawlen);
    if (!raw) { free(z); return NULL; }
    int bad = puff(raw, &rawlen, z + 2, &slen) != 0 || rawlen != (unsigned long)(stride + 1) * h;
    free(z);
    if (bad) { free(raw); return NULL; }
    for (unsigned y = 0; y < h; y++) {                                  /* undo the row filters */
        unsigned char *r = raw + (size_t)y * (stride + 1) + 1, *up = y ? r - (stride + 1) : NULL, f = r[-1];
        for (size_t i = 0; i < stride; i++) {
            int a = i >= bpp ? r[i - bpp] : 0, b = up ? up[i] : 0, c = (up && i >= bpp) ? up[i - bpp] : 0;
            r[i] = (unsigned char)(r[i] + (f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? paeth(a, b, c) : 0));
        }
    }
    uint32_t *out = (uint32_t *)malloc((size_t)w * h * 4);
    if (!out) { free(raw); return NULL; }
    int maxv = (1 << (depth > 8 ? 8 : depth)) - 1;
    for (unsigned y = 0; y < h; y++) {
        const unsigned char *r = raw + (size_t)y * (stride + 1) + 1;
        for (unsigned x = 0; x < w; x++) {
            int v[4] = { 0, 0, 0, 255 };
            if (depth == 8 || depth == 16) { int st = depth / 8; for (int k = 0; k < chans; k++) v[k] = r[((size_t)x * chans + k) * st]; }
            else { size_t bit = (size_t)x * depth; v[0] = (r[bit / 8] >> (8 - depth - (bit % 8))) & maxv; }
            int R, G, B, A = 255;
            if (ctype == 3) { int i = v[0] < (int)plt_n ? v[0] : 0; R = pal[i * 3]; G = pal[i * 3 + 1]; B = pal[i * 3 + 2]; A = trns[v[0] & 255]; }
            else if (ctype == 0) { R = G = B = depth < 8 ? v[0] * 255 / maxv : v[0]; }
            else if (ctype == 4) { R = G = B = v[0]; A = v[1]; }
            else { R = v[0]; G = v[1]; B = v[2]; if (ctype == 6) A = v[3]; }
            out[(size_t)y * w + x] = ((uint32_t)A << 24) | ((uint32_t)(R * A / 255) << 16) | ((uint32_t)(G * A / 255) << 8) | (uint32_t)(B * A / 255);
        }
    }
    free(raw);
    *ow = (int)w; *oh = (int)h;
    return out;
}
static uint32_t *plat_load_image(const wchar_t *path, int *ow, int *oh)
{
    char pc[1024]; int k = 0;
    for (const wchar_t *c = path; *c && k < 1000; c++) {                /* wide path -> UTF-8 */
        unsigned u = (unsigned)*c;
        if (u < 0x80) pc[k++] = (char)u;
        else if (u < 0x800) { pc[k++] = (char)(0xC0 | (u >> 6)); pc[k++] = (char)(0x80 | (u & 63)); }
        else if (u < 0x10000) { pc[k++] = (char)(0xE0 | (u >> 12)); pc[k++] = (char)(0x80 | ((u >> 6) & 63)); pc[k++] = (char)(0x80 | (u & 63)); }
        else { pc[k++] = (char)(0xF0 | (u >> 18)); pc[k++] = (char)(0x80 | ((u >> 12) & 63)); pc[k++] = (char)(0x80 | ((u >> 6) & 63)); pc[k++] = (char)(0x80 | (u & 63)); }
    }
    pc[k] = 0;
    FILE *f = fopen(pc, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 33 || sz > (64L << 20)) { fclose(f); return NULL; }
    unsigned char *d = (unsigned char *)malloc((size_t)sz);
    if (!d || fread(d, 1, (size_t)sz, f) != (size_t)sz) { free(d); fclose(f); return NULL; }
    fclose(f);
    int W, H; uint32_t *img = decode_png(d, (size_t)sz, &W, &H);
    free(d);
    if (!img) return NULL;
    if (W > 512 || H > 512) {                                           /* longest side at most 512 px: box average */
        double kk = 512.0 / (W > H ? W : H);
        int dw = (int)(W * kk + 0.5), dh = (int)(H * kk + 0.5); if (dw < 1) dw = 1; if (dh < 1) dh = 1;
        uint32_t *sm = (uint32_t *)malloc((size_t)dw * dh * 4);
        if (!sm) { free(img); return NULL; }
        for (int y = 0; y < dh; y++) {
            int y0 = (int)((double)y * H / dh), y1 = (int)((double)(y + 1) * H / dh); if (y1 <= y0) y1 = y0 + 1; if (y1 > H) y1 = H;
            for (int x = 0; x < dw; x++) {
                int x0 = (int)((double)x * W / dw), x1 = (int)((double)(x + 1) * W / dw); if (x1 <= x0) x1 = x0 + 1; if (x1 > W) x1 = W;
                unsigned long a = 0, r = 0, g = 0, b = 0, c = 0;
                for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) { uint32_t q = img[(size_t)yy * W + xx]; a += q >> 24; r += (q >> 16) & 255; g += (q >> 8) & 255; b += q & 255; c++; }
                sm[(size_t)y * dw + x] = ((uint32_t)(a / c) << 24) | ((uint32_t)(r / c) << 16) | ((uint32_t)(g / c) << 8) | (uint32_t)(b / c);
            }
        }
        free(img); img = sm; W = dw; H = dh;
    }
    *ow = W; *oh = H;
    return img;
}
/* a file dialog from zenity or kdialog (whichever is installed). It runs beside us, so the pets do not freeze while it is open */
static int g_pick_fd = -1, g_pick_who; static char g_pick[1024]; static size_t g_pick_n;
static void choose_custom_image(Pet *p)
{
    int fd[2];
    if (g_pick_fd >= 0) { say(p, L"finish the other picture first", 60); return; }
    if (pipe2(fd, O_CLOEXEC)) return;
    pid_t c = fork();
    if (c == 0) {
        dup2(fd[1], 1);
        int nul = open("/dev/null", O_WRONLY); if (nul >= 0) dup2(nul, 2);
        unsetenv("LD_LIBRARY_PATH");
        const char *home = getenv("HOME");
        execlp("zenity", "zenity", "--file-selection", "--title=Pick an accessory picture (PNG, transparent background looks best)", "--file-filter=PNG pictures | *.png *.PNG", (char *)NULL);
        execlp("kdialog", "kdialog", "--title", "Pick an accessory picture (PNG)", "--getopenfilename", home ? home : "/", "*.png|PNG pictures", (char *)NULL);
        if (write(1, "?", 1) < 0) {}                                 /* neither is installed */
        _exit(1);
    }
    close(fd[1]);
    if (c < 0) { close(fd[0]); return; }
    fcntl(fd[0], F_SETFL, O_NONBLOCK);
    g_pick_fd = fd[0]; g_pick_who = p->who; g_pick_n = 0;
}
static void picker_poll(void)
{
    if (g_pick_fd < 0) return;
    ssize_t k = read(g_pick_fd, g_pick + g_pick_n, sizeof g_pick - 1 - g_pick_n);
    if (k > 0) { g_pick_n += (size_t)k; return; }
    if (k < 0 && (errno == EAGAIN || errno == EINTR)) return;
    close(g_pick_fd); g_pick_fd = -1;
    g_pick[g_pick_n] = 0; g_pick[strcspn(g_pick, "\r\n")] = 0;
    Pet *p = &g_pets[g_pick_who];
    if (!p->alive || !g_pick[0]) return;
    if (!strcmp(g_pick, "?")) { say(p, L"i need zenity or kdialog installed to pick a picture", 90); return; }
    wchar_t wp[260]; u82wc(g_pick, wp, 260);
    if (!custom_set(p, wp)) say(p, L"i can only open PNG pictures here, sorry", 90);
}

/* ------------------------------------------------------------------ the right-click menu (drawn by us) */
typedef struct Menu Menu;
typedef struct { wchar_t t[96]; int cmd, chk, kind; Menu *sub; } MItem;     /* kind: 0 item, 1 label, 2 separator, 3 submenu */
struct Menu { MItem it[48]; int n; };
static Menu g_mpool[32]; static int g_mn;
#define IDM_BRING_ALL 700
static Menu *mnew(void) { if (g_mn >= 32) g_mn = 31; Menu *m = &g_mpool[g_mn++]; m->n = 0; return m; }
static void madd(Menu *m, int kind, const wchar_t *t, int cmd, int chk, Menu *sub)
{
    if (m->n >= 48) return;
    MItem *i = &m->it[m->n++];
    i->kind = kind; i->cmd = cmd; i->chk = chk; i->sub = sub;
    wcsncpy(i->t, t ? t : L"", 95); i->t[95] = 0;
}
#define ITEM(m, t, c, k) madd(m, 0, t, c, k, NULL)
#define LABEL(m, t) madd(m, 1, t, 0, 0, NULL)
#define SEP(m) madd(m, 2, NULL, 0, 0, NULL)
#define SUB(m, t, s) madd(m, 3, t, 0, 0, s)

static Menu *gun_menu(void)
{
    Menu *g = mnew();
    ITEM(g, L"Gun mode (click them to shoot)", IDM_GUN, g_gun);
    SEP(g);
    for (int w = 0; w < GUN_COUNT; w++) ITEM(g, w == GUN_MACHINE ? L"Machine gun (hold the button)" : WEAPONS[w].name, IDM_WEAPON + w, g_weapon == w);
    SEP(g);
    ITEM(g, L"Gunshot sound", IDM_GUNSND, g_gun_sound);
    ITEM(g, L"Clean up the blood", IDM_CLEAN, 0);
    ITEM(g, L"Revive and patch up everyone", IDM_REVIVE_ALL, 0);
    return g;
}
/* ------------------------------------------------------------------ rope overlay: a click-through ARGB window sized to the ropes (needs a compositor) */
static Window g_rope_wnd; static int g_rope_map; static uint32_t *g_rope_bits; static int g_rope_cap;
static void plat_rope(int id, const int *xy, int n)
{
    if (id >= 0) { rope_store(id, xy, n); return; }
    int x0, y0, x1, y1;
    if (!g_comp) return;
    if (!rope_bbox(&x0, &y0, &x1, &y1)) { if (g_rope_map) { XUnmapWindow(dpy, g_rope_wnd); g_rope_map = 0; } return; }
    int W = x1 - x0 + 1, H = y1 - y0 + 1;
    if (W < 1 || H < 1 || W > 8000 || H > 8000) return;
    if (!g_rope_wnd) {
        g_rope_wnd = make_win(); XSelectInput(dpy, g_rope_wnd, 0);
        XShapeCombineRectangles(dpy, g_rope_wnd, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
    }
    if (W * H > g_rope_cap) { free(g_rope_bits); g_rope_cap = W * H + 20000; g_rope_bits = (uint32_t *)malloc((size_t)g_rope_cap * 4); if (!g_rope_bits) { g_rope_cap = 0; return; } }
    memset(g_rope_bits, 0, (size_t)W * H * 4);
    for (int i = 0; i < ROPE_IDS; i++) if (g_rd[i].n > 0) rope_paint(g_rope_bits, W, H, x0, y0, g_rd[i].xy, g_rd[i].n, i);
    XMoveResizeWindow(dpy, g_rope_wnd, x0, y0, (unsigned)W, (unsigned)H);
    if (!g_rope_map) { XMapRaised(dpy, g_rope_wnd); g_rope_map = 1; }
    put_bits(g_rope_wnd, g_rope_bits, W, H, 0, 0, W, H);
}
static Menu *rope_menu(void)
{
    rope_note_click();
    Menu *m = mnew(); int any = 0;
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && !g_pets[i].dead) { ITEM(m, CHARS[i].name, IDM_ROPE + i, g_pets[i].rope); any = 1; }
    if (!any) LABEL(m, L"Nobody is here");
    SEP(m);
    { Menu *ls = mnew(); for (int k = 0; k < ROPE_LENS; k++) ITEM(ls, ROPE_LEN_NAME[k], IDM_ROPE_LEN + k, k == g_rope_k); SUB(m, L"Rope length", ls); }
    ITEM(m, L"Untie everyone", IDM_ROPE_CLEAR, 0);
    return m;
}
static Menu *physics_menu(void)
{
    Menu *m = mnew();
    for (int g = 0; g < 5; g++) {
        Menu *s = mnew();
        for (int o = 0; o < 5 && SET_OPT[g][o]; o++) ITEM(s, SET_OPT[g][o], IDM_SET + g * 10 + o, o == g_set_sel[g]);
        SUB(m, SET_NAME[g], s);
    }
    SEP(m);
    ITEM(m, L"Friends may grab the cursor", IDM_CGRAB, g_cgrab);
    ITEM(m, L"Friends may mess with your windows", IDM_WINMOVE, g_winmove);
    return m;
}
static Menu *accessories_menu(Pet *p)
{
    Menu *am = mnew();
    const wchar_t *slot_title[] = { L"Head", L"Face", L"Neck", L"Back" };
    for (int sl = 0; sl < SLOT_COUNT; sl++) {
        if (sl) SEP(am);
        LABEL(am, slot_title[sl]);
        for (int i = 0; i < ACC_COUNT; i++)
            if (cw_acc[i].slot == sl) ITEM(am, cw_acc[i].name, IDM_ACC + i, p->acc[sl] == i);
    }
    SEP(am);
    Menu *cm = mnew();
    ITEM(cm, p->cimg ? L"Choose a different image..." : L"Choose an image (PNG)...", IDM_CUSTOM_LOAD, 0);
    if (p->cimg) {
        SEP(cm);
        ITEM(cm, L"Wear it on the head", IDM_CSLOT + SLOT_HEAD, p->cworn && p->cslot == SLOT_HEAD);
        ITEM(cm, L"Wear it on the face", IDM_CSLOT + SLOT_FACE, p->cworn && p->cslot == SLOT_FACE);
        ITEM(cm, L"Wear it on the neck", IDM_CSLOT + SLOT_NECK, p->cworn && p->cslot == SLOT_NECK);
        SEP(cm);
        ITEM(cm, L"Small", IDM_CSIZE + 0, p->csize == 0);
        ITEM(cm, L"Medium", IDM_CSIZE + 1, p->csize == 1);
        ITEM(cm, L"Big", IDM_CSIZE + 2, p->csize == 2);
        SEP(cm);
        ITEM(cm, L"Remove custom image", IDM_CUSTOM_DEL, 0);
    }
    SUB(am, L"Custom image", cm);
    ITEM(am, L"Evil Gotham", IDM_EVIL, p->evil);
    ITEM(am, L"Basic Bee (pet)", IDM_BEE, p->bee);
    ITEM(am, L"Basic Cat (pet)", IDM_CAT, p->cat);
    ITEM(am, L"Take everything off", IDM_ACC_CLEAR, 0);
    return am;
}
static Menu *build_menu(Pet *p)
{
    g_mn = 0;
    Menu *m = mnew(), *sz = mnew(), *fr = mnew();
    wchar_t buf[128];
    if (p && p->dead) {
        swprintf(buf, 128, L"%ls (down)", CHARS[p->who].name); LABEL(m, buf);
        SEP(m);
        swprintf(buf, 128, L"Revive %ls", CHARS[p->who].name); ITEM(m, buf, IDM_REVIVE, 0);
        SUB(m, L"Accessories", accessories_menu(p));
    } else if (p) {
        LABEL(m, CHARS[p->who].name);
        SEP(m);
        if (p->nwounds) { swprintf(buf, 128, L"Patch up %ls", CHARS[p->who].name); ITEM(m, buf, IDM_PATCH, 0); }
        swprintf(buf, 128, L"Talk to %ls...", CHARS[p->who].name); ITEM(m, buf, IDM_TALKTO, 0); ITEM(m, L"Talk to everyone...", IDM_TALKALL, 0); ITEM(m, L"Edit personality...", IDM_PERSONA, 0);
        if (p->who == WHO_VERITY) ITEM(m, L"Say his voice line", IDM_HELLO, 0);
        if (can_rampage(p)) ITEM(m, L"Go on a rampage (cheese pull)", IDM_RAMPAGE, 0);
        ITEM(m, L"RKO somebody", IDM_RKO, 0);
        if (alter_item(p)) ITEM(m, alter_item(p), IDM_ZANDRO, 0);
        if (round_one(p)) ITEM(m, L"Roll super fast", IDM_ROLL, 0);
        if (round_one(p)) ITEM(m, L"Bounce all over the screen", IDM_BOUNCE, 0);
        if (g_zap && p->who == WHO_BREAD) ITEM(m, L"Zap somebody (toaster)", IDM_ZAPNOW, 0);
        if (p->who == WHO_SUNDS) ITEM(m, L"Throw bones at somebody", IDM_BONES, 0);
        if (p->who == WHO_SUNDS) ITEM(m, L"Gaster blasters (with green hats)", IDM_GASTER, 0);
        if (g_kill && p->who == WHO_CLOCKWISE) ITEM(m, L"Kill somebody (for real)", IDM_KILLNOW, 0);
        if (ai_busy()) ITEM(m, L"Stop what you're doing", IDM_AISTOP, 0);
        for (int i = 0, n = mod_menu_build(p); i < n; ) { int g = g_mline[i].g; Menu *to = g ? mnew() : m; for (; i < n && g_mline[i].g == g; i++) ITEM(to, g_mline[i].t, g_mline[i].cmd, g_mline[i].on); if (g) SUB(m, g_mline_g[g], to); }
        ITEM(m, L"Say something", IDM_SAY, 0);
        ITEM(m, L"Wave", IDM_WAVE, 0);
        ITEM(m, L"Sit down", IDM_SIT, 0);
        ITEM(m, L"Follow my cursor", IDM_FOLLOW, 0);
        ITEM(m, L"Jump onto a window", IDM_JUMP, 0);
        ITEM(m, L"Hang from a window", IDM_HANG, 0);
        ITEM(m, L"Sit on a ledge", IDM_EDGE, 0);
        ITEM(m, L"Climb a wall", IDM_CLIMB_UP, 0);
        ITEM(m, L"Climb down and hang underneath", IDM_CLIMB_DOWN, 0);
        if (p->who == WHO_CLOCKWISE) ITEM(m, p->set == SET_CLOCK ? L"Switch to teen head" : L"Switch to clock head", IDM_HEAD, 0);
        Menu *hm = mnew();
        int anyone = 0;
        for (int i = 0; i < WHO_COUNT; i++) {
            if (i == p->who || !g_pets[i].alive) continue;
            ITEM(hm, CHARS[i].name, IDM_WITH + i, 0);
            anyone = 1;
        }
        if (!anyone) LABEL(hm, L"Nobody else is here (Bring a friend)");
        SEP(hm);
        ITEM(hm, L"With 2 people", IDM_WITH_N + 2, 0); ITEM(hm, L"With 3 people", IDM_WITH_N + 3, 0);
        ITEM(hm, L"With 4 people", IDM_WITH_N + 4, 0); ITEM(hm, L"With a lot of people", IDM_WITH_N, 0);
        SUB(m, L"Hang out with", hm);
        SUB(m, L"Accessories", accessories_menu(p));
    }
    SUB(m, L"Gun", gun_menu());
    SUB(m, L"Rope on my cursor", rope_menu());
    SUB(m, L"Physics toys", physics_menu());
    int any = 0;
    for (int k = 0, i; k < WHO_COUNT; k++) if (i = who_nth(k), !g_pets[i].alive && who_exists(i)) { ITEM(fr, CHARS[i].name, IDM_BRING + i, 0); any = 1; }
    if (!any) LABEL(fr, L"Everyone's here");
    else { Menu *all = mnew(); LABEL(all, L"You will probably lag really bad!"); ITEM(all, L"Bring just half instead", IDM_BRING_HALF, 0); ITEM(all, L"Bring them all anyway", IDM_BRING_ALL, 0); SEP(fr); SUB(fr, L"Bring all friends", all); }
    SUB(m, L"Bring a friend", fr);
    ITEM(sz, L"Tiny", IDM_TINY, g_size == SIZE_TINY);
    ITEM(sz, L"Medium", IDM_MEDIUM, g_size == SIZE_MEDIUM);
    ITEM(sz, L"Big", IDM_BIG, g_size == SIZE_BIG);
    SUB(m, L"Size", sz);
    ITEM(m, L"Discord status", IDM_DISCORD, g_discord_on);
    SEP(m);
    if (p) { swprintf(buf, 128, L"Bye %ls", CHARS[p->who].name); ITEM(m, buf, IDM_BYE_ONE, 0); }
    if (p) ITEM(m, L"Starts with app", IDM_MAKE_DEFAULT, is_starter(p->who));
    if (p) { swprintf(buf, 128, L"Bye friends (everyone but %ls)", CHARS[p->who].name); ITEM(m, buf, IDM_BYE_OTHERS, 0); }
    ITEM(m, L"Settings and character creator...", IDM_STUDIO, 0);
    ITEM(m, L"Bye everyone", IDM_BYE_ALL, 0);
    ITEM(m, L"Quit Clockwise", IDM_QUIT, 0);
    return m;
}

#define MH ((int)(24 * g_dpi))
#define SH ((int)(9 * g_dpi))
typedef struct { Window w; Menu *m; int x, y, wd, ht, hover, dirty, colw, parent; Pixmap pm; XftDraw *d; } Level;
static Level g_lv[5]; static int g_nlv;
static XftFont *g_mfont;
static int item_h(MItem *i) { return i->kind == 2 ? SH : MH; }
/* where item n goes. A menu taller than the screen goes on in another column; returns the number of columns */
static int item_place(Menu *m, int n, int maxh, int *col, int *y, int *tallest)
{
    int c = 0, yy = 0, tall = 0;
    for (int i = 0; i < m->n; i++) {
        int h = item_h(&m->it[i]);
        if (yy && yy + h > maxh) { c++; yy = 0; }
        if (i == n) { *col = c; *y = yy; }
        yy += h;
        if (yy > tall) tall = yy;
    }
    if (tallest) *tallest = tall;
    return c + 1;
}
static int g_menu_maxh;
static void level_draw(Level *l)
{
    Visual *dv = DefaultVisual(dpy, scr_n); Colormap cm = DefaultColormap(dpy, scr_n);
    XRenderColor bg = { 0xf4f4, 0xf4f4, 0xf6f6, 0xffff }, fg = { 0x1c1c, 0x1c1c, 0x2020, 0xffff }, hi = { 0x3535, 0x8484, 0xe4e4, 0xffff },
                 wh = { 0xffff, 0xffff, 0xffff, 0xffff }, gr = { 0x7f7f, 0x7f7f, 0x8484, 0xffff }, ln = { 0xd0d0, 0xd0d0, 0xd6d6, 0xffff };
    XftColor cbg, cfg, chi, cwh, cgr, cln;
    XftColorAllocValue(dpy, dv, cm, &bg, &cbg); XftColorAllocValue(dpy, dv, cm, &fg, &cfg); XftColorAllocValue(dpy, dv, cm, &hi, &chi);
    XftColorAllocValue(dpy, dv, cm, &wh, &cwh); XftColorAllocValue(dpy, dv, cm, &gr, &cgr); XftColorAllocValue(dpy, dv, cm, &ln, &cln);
    XftDrawRect(l->d, &cbg, 0, 0, (unsigned)l->wd, (unsigned)l->ht);
    int px = (int)(8 * g_dpi), tx = (int)(24 * g_dpi);
    for (int i = 0; i < l->m->n; i++) {
        MItem *it = &l->m->it[i];
        int col = 0, y = 0; item_place(l->m, i, g_menu_maxh, &col, &y, NULL);
        int x = col * l->colw;
        int h = item_h(it);
        if (it->kind == 2) XftDrawRect(l->d, &cln, x + px, y + h / 2, (unsigned)(l->colw - 2 * px), 1);
        else {
            int on = l->hover == i && (it->kind == 0 || it->kind == 3);
            if (on) XftDrawRect(l->d, &chi, x + 2, y, (unsigned)l->colw - 4, (unsigned)h);
            char u[300]; wc2u8(it->t, u, sizeof u, g_mfont);
            XftColor *tc = on ? &cwh : (it->kind == 1 ? &cgr : &cfg);
            if (it->chk) XftDrawStringUtf8(l->d, tc, g_mfont, x + px, y + (h + g_mfont->ascent - g_mfont->descent) / 2, (const FcChar8 *)"\xe2\x9c\x93", 3);
            XftDrawStringUtf8(l->d, tc, g_mfont, x + tx, y + (h + g_mfont->ascent - g_mfont->descent) / 2, (const FcChar8 *)u, (int)strlen(u));
            if (it->kind == 3) XftDrawStringUtf8(l->d, tc, g_mfont, x + l->colw - 2 * px, y + (h + g_mfont->ascent - g_mfont->descent) / 2, (const FcChar8 *)">", 1);
        }
    }
    XCopyArea(dpy, l->pm, l->w, DefaultGC(dpy, scr_n), 0, 0, (unsigned)l->wd, (unsigned)l->ht, 0, 0);       /* in one go: no flicker */
    XftColorFree(dpy, dv, cm, &cbg); XftColorFree(dpy, dv, cm, &cfg); XftColorFree(dpy, dv, cm, &chi);
    XftColorFree(dpy, dv, cm, &cwh); XftColorFree(dpy, dv, cm, &cgr); XftColorFree(dpy, dv, cm, &cln);
}
static void level_open(Menu *m, int x, int y, int parent_x0, int parent_x1, int parent)
{
    if (g_nlv >= 5) return;
    Level *l = &g_lv[g_nlv];
    int wd = (int)(120 * g_dpi), ht = 0, c, yy;
    for (int i = 0; i < m->n; i++) {
        char u[300]; wc2u8(m->it[i].t, u, sizeof u, g_mfont);
        int tw = text_w(g_mfont, u, (int)strlen(u)) + (int)(52 * g_dpi);
        if (tw > wd) wd = tw;
    }
    const Mon *mo = mon_at(g_nlv ? g_lv[0].x : x, g_nlv ? g_lv[0].y : y);      /* menus stay on the monitor they were opened on */
    if (!g_nlv) g_menu_maxh = mo->b - mo->t - 2;
    l->colw = wd; wd *= item_place(m, -1, g_menu_maxh, &c, &yy, &ht);
    if (parent_x1 >= 0 && x + wd > mo->r) x = parent_x0 - wd;              /* submenu: flip to the left */
    if (x + wd > mo->r) x = mo->r - wd;
    if (x < mo->l) x = mo->l;
    if (y + ht > mo->b) y = mo->b - ht;
    if (y < mo->t) y = mo->t;
    XSetWindowAttributes at; at.override_redirect = True; at.background_pixmap = None; at.border_pixel = BlackPixel(dpy, scr_n);
    at.event_mask = ExposureMask | EnterWindowMask | LeaveWindowMask;
    l->w = XCreateWindow(dpy, root_win, x, y, (unsigned)wd, (unsigned)ht, 1, CopyFromParent, InputOutput, CopyFromParent,
                         CWOverrideRedirect | CWBackPixmap | CWBorderPixel | CWEventMask, &at);
    l->m = m; l->x = x; l->y = y; l->wd = wd; l->ht = ht; l->hover = -1; l->dirty = 1; l->parent = parent;
    l->pm = XCreatePixmap(dpy, l->w, (unsigned)wd, (unsigned)ht, (unsigned)DefaultDepth(dpy, scr_n));
    l->d = XftDrawCreate(dpy, l->pm, DefaultVisual(dpy, scr_n), DefaultColormap(dpy, scr_n));
    XMapRaised(dpy, l->w);
    if (!g_nlv) g_menu_bottom = l->w;
    g_nlv++;
}
static void level_close_to(int n)
{
    if (!n) g_menu_bottom = 0;
    while (g_nlv > n) { Level *l = &g_lv[--g_nlv]; XftDrawDestroy(l->d); XFreePixmap(dpy, l->pm); XDestroyWindow(dpy, l->w); }
}
static void housekeeping(void);
static void on_event(XEvent *ev);
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static int menu_font(void)
{
    if (!g_mfont) { char nm[64]; snprintf(nm, sizeof nm, "Sans:pixelsize=%d", (int)(14 * g_dpi)); g_mfont = XftFontOpenName(dpy, scr_n, nm); }
    return g_mfont != NULL;
}
static int menu_run(Menu *root, int x, int y)
{
    if (!menu_font()) return 0;
    int result = 0, done = 0, armed = 0, ox = x, oy = y, grab = -1;
    double left_at = 0;
    g_nlv = 0;
    for (int i = 0; i < 20 && grab != GrabSuccess; i++) {            /* without the pointer the menu could never be closed again */
        grab = XGrabPointer(dpy, root_win, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
        if (grab != GrabSuccess) usleep(10000);
    }
    if (grab != GrabSuccess) return 0;
    XGrabKeyboard(dpy, root_win, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    level_open(root, x + 2, y + 2, -1, -1, -1);
    while (!done && !g_quit) {
        while (!done && XPending(dpy)) {
            XEvent ev; XNextEvent(dpy, &ev);
            if (ev.type == KeyPress) { if (XLookupKeysym(&ev.xkey, 0) == XK_Escape) done = 1; continue; }
            if (ev.type == EnterNotify) { left_at = 0; continue; }
            if (ev.type == LeaveNotify) { if (ev.xcrossing.mode == NotifyNormal) left_at = now_s(); continue; }
            if (ev.type == Expose) for (int k = 0; k < g_nlv; k++) if (g_lv[k].w == ev.xexpose.window) g_lv[k].dirty = 1;
            if (ev.type != MotionNotify && ev.type != ButtonPress && ev.type != ButtonRelease) { on_event(&ev); continue; }
            int ex = ev.xbutton.x_root, ey = ev.xbutton.y_root;
            if (ev.type == MotionNotify && (abs(ex - ox) > 4 || abs(ey - oy) > 4)) armed = 1;
            int lvl = -1, idx = -1, iy = 0, ic = 0;
            for (int k = g_nlv - 1; k >= 0 && lvl < 0; k--)
                if (ex >= g_lv[k].x && ex < g_lv[k].x + g_lv[k].wd && ey >= g_lv[k].y && ey < g_lv[k].y + g_lv[k].ht) {
                    for (int i = 0; i < g_lv[k].m->n && idx < 0; i++) {
                        item_place(g_lv[k].m, i, g_menu_maxh, &ic, &iy, NULL);
                        if ((ex - g_lv[k].x) / g_lv[k].colw == ic && ey - g_lv[k].y >= iy && ey - g_lv[k].y < iy + item_h(&g_lv[k].m->it[i])) idx = i;
                    }
                    lvl = k;
                }
            if (ev.type == MotionNotify && lvl >= 0) {
                Level *l = &g_lv[lvl];
                if (l->hover != idx) { l->hover = idx; l->dirty = 1; }
                if (g_nlv > lvl + 1 && g_lv[lvl + 1].parent == idx) level_close_to(lvl + 2);      /* its submenu is open already: leave it */
                else if (idx >= 0 || g_nlv > lvl + 2) {
                    level_close_to(lvl + 1);
                    if (idx >= 0 && l->m->it[idx].kind == 3)
                        level_open(l->m->it[idx].sub, l->x + (ic + 1) * l->colw - 2, l->y + iy, l->x + ic * l->colw, l->x + (ic + 1) * l->colw, idx);
                }
            } else if (ev.type == ButtonPress || (ev.type == ButtonRelease && armed)) {
                if (lvl < 0) { if (ev.type == ButtonPress) done = 1; }
                else if (idx >= 0 && g_lv[lvl].m->it[idx].kind == 0) { result = g_lv[lvl].m->it[idx].cmd; done = 1; }
            }
        }
        if (g_wayland && left_at && now_s() - left_at > 0.8) done = 1;        /* clicks on Wayland windows never reach us: leaving closes it */
        for (int k = 0; k < g_nlv; k++) if (g_lv[k].dirty) { g_lv[k].dirty = 0; level_draw(&g_lv[k]); }
        XFlush(dpy);
        housekeeping();                                 /* the pets keep moving and the settings window keeps working while the menu is open */
        usleep(8000);
    }
    XUngrabKeyboard(dpy, CurrentTime); XUngrabPointer(dpy, CurrentTime);
    level_close_to(0);
    XFlush(dpy);
    return result;
}
static int plat_custom_file(int slot, char *path, int cap)
{
    if (!g_ini_path[0]) return 0;
    const char *cut = strrchr(g_ini_path, '/');
    if (!cut) return 0;
    snprintf(path, (size_t)cap, "%.*s/custom%d.cwc", (int)(cut - g_ini_path), g_ini_path, slot);
    return 1;
}
static pid_t g_studio_pid; static double g_studio_at; static int g_egui_broken;
static struct { Window w; XIC ic; Pixmap pm; XftDraw *d; int wd, ht, x, y, at, who; char text[1000], plan[2000]; } g_box;       /* ai_linux.h */
#include "ai_linux.h"
/* the settings and character creator window: a browser in app mode, or whatever opens web pages */
/* the egui window (studio/), if its program is next to ours; 0 = it is not */
static int open_egui(const char *url)
{
    if (g_studio_pid > 0) { g_ui_front++; return 1; }      /* it raises itself when it reads this */
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 32);
    if (n <= 0) return 0;
    exe[n] = 0;
    char *slash = strrchr(exe, '/');
    if (!slash) return 0;
    strcpy(slash + 1, "clockwise-studio");
    if (g_egui_broken || access(exe, X_OK)) return 0;
    g_studio_pid = fork(); g_studio_at = now_s();
    if (g_studio_pid == 0) {
        setenv("CLOCKWISE_URL", url, 1);
        unsetenv("LD_LIBRARY_PATH");
        execl(exe, exe, (char *)NULL);
        _exit(1);
    }
    return g_studio_pid > 0;
}
static void open_studio(void)
{
    const char *url = cw_http_start();
    if (!url || open_egui(url)) return;
    printf("Clockwise settings: %s\n", url); fflush(stdout);
    if (fork() == 0) {
        static const char *const app[] = { "chromium", "chromium-browser", "google-chrome", "google-chrome-stable", "microsoft-edge", "microsoft-edge-stable", "brave-browser", "brave", "vivaldi-stable" };
        char arg[128]; snprintf(arg, sizeof arg, "--app=%s", url);
        unsetenv("LD_LIBRARY_PATH");
        for (size_t i = 0; i < sizeof app / sizeof *app; i++) execlp(app[i], app[i], arg, (char *)NULL);
        execlp("xdg-open", "xdg-open", url, (char *)NULL);
        _exit(1);
    }
}
static void reap(void)                 /* children that have finished: gunshots, browsers, the settings window */
{
    int st; pid_t c;
    while ((c = waitpid(-1, &st, WNOHANG)) > 0) {
        if (c != g_studio_pid) continue;
        g_studio_pid = 0;
        if ((!WIFEXITED(st) || WEXITSTATUS(st)) && now_s() - g_studio_at < 15 && !g_quit) {
            fprintf(stderr, "Clockwise: the settings window could not start here (no OpenGL?), using the browser instead\n");
            g_egui_broken = 1; open_studio();
        }
    }
}
static int g_menu_open;
static void stop_firing(void);
static void show_menu(Pet *p)
{
    if (g_gun) stop_firing();        /* the menu comes in gun mode, too */
    static int open;
    if (open || (p && (!p->alive || p->st == ST_BYE))) return;
    open = g_menu_open = 1;
    int x, y; pointer_state(&x, &y);
    Menu *m = build_menu(p);
    int who = p ? p->who : -1;
    int cmd = menu_run(m, x, y);
    open = g_menu_open = 0;
    p = who >= 0 ? &g_pets[who] : NULL;
    if (!cmd || (p && !p->alive)) return;
    if (cmd == IDM_BRING_ALL) { g_bring = 1; g_bring_left = 0; return; }
    if (cmd == IDM_STUDIO) { open_studio(); return; }
    if (cmd == IDM_TALKTO) { if (p) ai_menu_talk(p); return; }
    if (cmd == IDM_AISTOP) { ai_request("aistop", ""); return; }
    if (cmd == IDM_CUSTOM_LOAD) { if (p) choose_custom_image(p); return; }
    handle_cmd(p, cmd);
}

/* ------------------------------------------------------------------ input */
static Pet *pet_of_window(Window w)
{
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].pdat && PW(&g_pets[i])->wnd == w) return &g_pets[i];
    return NULL;
}
static void fire(void)
{
    int x, y; pointer_state(&x, &y);
    plat_shot_sound(g_weapon);
    Pet *p = pet_at(x, y);
    if (p) shoot_pet(p, x, y);
}
static void stop_firing(void) { g_firing = 0; g_fire_who = -1; }
static void handle_press(XButtonEvent *e)
{
    Pet *p = pet_of_window(e->window);
    if (!p && (e->button == Button1 || e->button == Button3)) for (int k = 0; k < MOD_THINGS; k++) if (g_thing[k].m && g_thing[k].w.wnd == e->window) { thing_click(GHOST0 + k, e->x_root, e->y_root, e->button == Button3 ? 2 : 1); return; }
    if (!p || p->st == ST_BYE) return;
    if (e->button == Button3) { show_menu(p); return; }
    if (e->button != Button1) return;
    static Time last_t; static int last_who = -1;
    int dbl = last_who == p->who && e->time - last_t < 350;
    last_t = e->time; last_who = dbl ? -1 : p->who;
    if (g_gun) { g_firing = 1; g_fire_t = 0; g_fire_who = p->who; fire(); return; }
    if (dbl && on_ground(p) && !p->rb_on) { pet_hop(p); return; }
    int x, y; pointer_state(&x, &y);
    if (g_ai.pen) return;                             /* his own pen */
    p->pressed = 1; p->down_x = x; p->down_y = y;
    if (p->rb_on && (p->st == ST_FALL || p->st == ST_RAGDOLL || p->st == ST_WHANG || p->st == ST_EDGE)) begin_drag(p);   /* caught in mid-air */
}
static void pet_mouse_up(Pet *p)
{
    if (p->dragging) end_drag(p);
    else if (p->pressed) poke(p);
    p->pressed = 0;
}
/* every frame: button-ups, starting a drag, petting */
static void poll_pointer(void)
{
    static int lx = -100000, ly = -100000;
    int x, y; int down = (pointer_state(&x, &y) & Button1Mask) != 0;
    if (!down) {
        if (g_firing) stop_firing();
        for (int i = 0; i < WHO_COUNT; i++)
            if (g_pets[i].alive && (g_pets[i].pressed || (g_pets[i].dragging && g_pets[i].cg != 1))) pet_mouse_up(&g_pets[i]);   /* (a pet hanging from the pointer on his own is not a drag) */
    } else {
        for (int i = 0; i < WHO_COUNT; i++) {
            Pet *p = &g_pets[i];
            if (p->alive && p->pressed && !p->dragging && abs(x - p->down_x) + abs(y - p->down_y) > 6) begin_drag(p);
        }
    }
    Pet *over = pet_at(x, y);
    if (over && !down && (x != lx || y != ly)) rub(over, x, y);
    lx = x; ly = y;
}
static void on_event(XEvent *ev)
{
    if (XFilterEvent(ev, None) || box_event(ev)) return;
    if (ev->type == ButtonPress) handle_press(&ev->xbutton);
    else if (ev->type == Expose && !ev->xexpose.count) {             /* uncovered (without a compositor X forgets what was there) */
        for (int i = 0; i < WHO_COUNT; i++) {
            PetWin *w = g_pets[i].alive ? PW(&g_pets[i]) : NULL;
            if (!w) continue;
            if (ev->xexpose.window == w->wnd && w->bits) put_bits(w->wnd, w->bits, w->w, w->h, 0, 0, w->w, w->h);
            if (ev->xexpose.window == w->bub && w->bbits) put_bits(w->bub, w->bbits, w->bw, w->bh, 0, 0, w->bw, w->bh);
        }
    } else if (ev->type == PropertyNotify && ev->xproperty.window == root_win) {
        if (ev->xproperty.atom == a_workarea || ev->xproperty.atom == a_cur_desktop) g_mon_stale = 1;
    } else if (g_rr_ev >= 0 && (ev->type == g_rr_ev + RRScreenChangeNotify || ev->type == g_rr_ev + RRNotify)) { XRRUpdateConfiguration(ev); g_mon_stale = 1; }
    else if (ev->type == ConfigureNotify && ev->xconfigure.window == root_win) { XRRUpdateConfiguration(ev); g_mon_stale = 1; }
}
static void pump_events(void)
{
    while (XPending(dpy)) { XEvent ev; XNextEvent(dpy, &ev); on_event(&ev); }
}
/* stay on top of other always-on-top windows: speech bubbles, then pets, ropes, blood */
static void restack(void)
{
    if (g_menu_open) return;                             /* never over an open menu */
    Window l[WHO_COUNT * 2 + 1 + MAX_GORE]; int n = 0;
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].pdat && PW(&g_pets[i])->bmapped) l[n++] = PW(&g_pets[i])->bub;
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].pdat && PW(&g_pets[i])->mapped) l[n++] = PW(&g_pets[i])->wnd;
    if (g_rope_map) l[n++] = g_rope_wnd;
    for (int i = 0; i < MAX_GORE; i++) if (g_gore[i].used && g_gore[i].mapped) l[n++] = g_gore[i].wnd;
    if (!n) return;
    XRaiseWindow(dpy, l[0]);
    XRestackWindows(dpy, l, n);
}
/* a compositor can start after us (at login it often does) or be switched off */
static void check_compositor(void)
{
    int on = XGetSelectionOwner(dpy, a_cm) != None;
    if (on == g_comp) return;
    g_comp = on;
    for (int i = 0; i < WHO_COUNT; i++) {
        PetWin *w = g_pets[i].alive ? PW(&g_pets[i]) : NULL;
        if (!w) continue;
        if (on) { XShapeCombineMask(dpy, w->wnd, ShapeBounding, 0, 0, None, ShapeSet); XShapeCombineMask(dpy, w->bub, ShapeBounding, 0, 0, None, ShapeSet); }
        else if (w->bbits) set_shape(w->bub, w->bbits, w->bw, w->bh, 1);
        g_pets[i].pv_valid = 0;
    }
    if (!on) {
        for (int i = 0; i < MAX_GORE; i++) gore_free(&g_gore[i]);
        if (g_rope_map) { XUnmapWindow(dpy, g_rope_wnd); g_rope_map = 0; }
    }
}

/* ------------------------------------------------------------------ timing: physics at a fixed 60 Hz, behaviour every 30 ms */
static double g_next, g_acc_tick;
static void run_frames(void)
{
    static int busy;
    if (busy) return;
    busy = 1;
    poll_pointer();
    int held = 0; for (int i = 0; i < WHO_COUNT; i++) held |= g_pets[i].alive && g_pets[i].pressed && g_pets[i].dragging;
    if (held) {
        static int r_was; char keys[32]; XQueryKeymap(dpy, keys);              /* R while holding a friend: tie him to a rope */
        KeyCode kc = XKeysymToKeycode(dpy, XK_r); int r = kc && (keys[kc >> 3] & (1 << (kc & 7))) ? 1 : 0;
        if (r && !r_was) rope_key();
        r_was = r; }
    double now = now_s();
    int guard = 0;
    while (now >= g_next && guard++ < catch_up() && !g_quit) {
        g_next += FRAME_REAL;
        g_acc_tick += FRAME_DT * 1000.0;
        int legacy = 0, refreshed = 0;
        if (g_acc_tick >= TICK_MS) { g_acc_tick -= TICK_MS; legacy = 1; }
        if (legacy) { refreshed = (++g_tick % 2) == 0; if (refreshed) refresh_plats(); }
        core_frame(legacy, refreshed);
        if (legacy) {
            gore_tick(refreshed);
            if (g_firing) {
                if (!g_gun) stop_firing();
                else if (WEAPONS[g_weapon].rate && ++g_fire_t % WEAPONS[g_weapon].rate == 0) fire();
            }
            if (g_tick % 70 == 0) { check_compositor(); restack(); }
        }
    }
    if (now >= g_next) g_next = now + FRAME_REAL;       /* fell behind: skip, don't spiral */
    XFlush(dpy);
    busy = 0;
}

static void housekeeping(void)
{
    run_frames();
    discord_tick();
    cw_http_poll();
    picker_poll();
    jobs_poll();
    box_tick();
    reap();
    ini_save();
}
static void on_signal(int sig) { if (sig == SIGUSR1) g_want_studio = 1; else g_quit = 1; }
/* started a second time: the pets are out already, so show their settings window instead of a second set of everyone */
static int already_running(void)
{
    if (!g_ini_path[0]) return 0;
    char path[540]; snprintf(path, sizeof path, "%s", g_ini_path);
    strcpy(strrchr(path, '/') + 1, "running");
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    char b[32] = "";
    if (flock(fd, LOCK_EX | LOCK_NB)) {
        int busy = errno == EWOULDBLOCK, pid = 0;
        if (busy && read(fd, b, sizeof b - 1) > 0) pid = atoi(b);
        close(fd);
        return busy && pid > 1 && !kill(pid, SIGUSR1);
    }
    snprintf(b, sizeof b, "%d\n", (int)getpid());
    if (ftruncate(fd, 0) || write(fd, b, strlen(b)) < 0) {}
    return 0;                                            /* fd stays open: that is the lock */
}

int main(int argc, char **argv)
{
    g_debug = getenv("CLOCKWISE_DEBUG") != NULL;
    if (argc == 8 && !strcmp(argv[1], "--read-window")) return read_window(argv + 2);
    setlocale(LC_CTYPE, "");                         /* typing in the "Talk to" box */
    double size_arg = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "tiny")) size_arg = SIZE_TINY;
        else if (!strcmp(argv[i], "medium")) size_arg = SIZE_MEDIUM;
        else if (!strcmp(argv[i], "big")) size_arg = SIZE_BIG;
        else if (!strncmp(argv[i], "--scale=", 8)) { double v = atof(argv[i] + 8); if (v > 0.2 && v < 4) size_arg = v; }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { printf("usage: %s [tiny|medium|big] [--scale=F]\n", argv[0]); return 0; }
    }
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on_signal;
    sigaction(SIGUSR1, &sa, NULL); sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL);
    ini_load();
    if (already_running()) { printf("Clockwise is already running: opening its settings.\n"); return 0; }
    const char *wl = getenv("WAYLAND_DISPLAY"); g_wayland = wl && *wl;
    dpy = XOpenDisplay(NULL);
    if (!dpy) { fprintf(stderr, "Clockwise: cannot open the X display (is DISPLAY set?)\n"); return 1; }
    XSetErrorHandler(x_error);
    discord_init();
    scr_n = DefaultScreen(dpy); root_win = RootWindow(dpy, scr_n);
    XVisualInfo vi;
    if (!XMatchVisualInfo(dpy, scr_n, 32, TrueColor, &vi)) { fprintf(stderr, "Clockwise: no 32-bit ARGB visual available\n"); return 1; }
    vis32 = vi.visual; cmap32 = XCreateColormap(dpy, root_win, vis32, AllocNone);
    int sev, serr;
    if (!XShapeQueryExtension(dpy, &sev, &serr)) { fprintf(stderr, "Clockwise: the X Shape extension is missing\n"); return 1; }
    Pixmap pm32 = XCreatePixmap(dpy, root_win, 1, 1, 32);
    gc32 = XCreateGC(dpy, pm32, 0, NULL);
    a_opacity = XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False);
    a_client_stack = XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", False);
    a_workarea = XInternAtom(dpy, "_NET_WORKAREA", False);
    a_wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
    a_state_hidden = XInternAtom(dpy, "_NET_WM_STATE_HIDDEN", False);
    a_net_type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    a_type_desktop = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    a_type_dock = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    a_wm_name_net = XInternAtom(dpy, "_NET_WM_NAME", False);
    a_frame_ext = XInternAtom(dpy, "_NET_FRAME_EXTENTS", False);
    a_gtk_ext = XInternAtom(dpy, "_GTK_FRAME_EXTENTS", False);
    a_client_list = XInternAtom(dpy, "_NET_CLIENT_LIST", False);
    a_strut = XInternAtom(dpy, "_NET_WM_STRUT_PARTIAL", False);
    a_cur_desktop = XInternAtom(dpy, "_NET_CURRENT_DESKTOP", False);
    a_win_desktop = XInternAtom(dpy, "_NET_WM_DESKTOP", False);
    { char nm[32]; snprintf(nm, sizeof nm, "_NET_WM_CM_S%d", scr_n); a_cm = XInternAtom(dpy, nm, False); g_comp = XGetSelectionOwner(dpy, a_cm) != None; }
    { int err; if (!XRRQueryExtension(dpy, &g_rr_ev, &err)) g_rr_ev = -1; else XRRSelectInput(dpy, root_win, RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask); }
    XSelectInput(dpy, root_win, PropertyChangeMask | StructureNotifyMask);
    { const char *d = XGetDefault(dpy, "Xft", "dpi"); double v = d ? atof(d) / 96 : 1; if (v >= 1 && v <= 4) g_dpi = v; }
    if (!g_comp) fprintf(stderr, "Clockwise: no compositor found - pets are drawn with hard-edged shaped windows (and there is no blood layer)\n");
    srand((unsigned)(time(NULL) ^ (getpid() << 8)));
    bl_seed_state ^= (uint32_t)time(NULL) * 2654435761u;
    read_monitors();
#ifdef CW_MODS
    g_plat_keys = game_keys;
#endif
    core_init();
    sound_init();
    if (ini_get(L"General", L"size", -1) < 0) g_size = SIZE_BIG;       /* Big until another size is picked */
    if (size_arg > 0) g_size = size_arg;
    refresh_plats();
    spawn_starters();
    g_next = now_s();
    int fd = ConnectionNumber(dpy);
    if (ini_get(L"General", L"studio_open", 1)) open_studio();
    while (!g_quit) {
        pump_events();
        housekeeping();
        if (g_want_studio) { g_want_studio = 0; open_studio(); }
        static int had;
        if (had && !alive_count() && time(NULL) - g_http_last > 4) open_studio();
        had = alive_count() > 0;
        double wait = g_next - now_s();
        if (wait > 0 && !XPending(dpy)) {
            fd_set fs; FD_ZERO(&fs); FD_SET(fd, &fs);
            struct timeval tv; tv.tv_sec = 0; tv.tv_usec = (suseconds_t)(wait * 1e6);
            select(fd + 1, &fs, NULL, NULL, &tv);
        }
    }
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
    ini_save();
    discord_shutdown();
    sound_cleanup();
    XCloseDisplay(dpy);
    if (g_relaunch[0]) {                                 /* the update is in place: start it */
        for (int f = 3; f < 256; f++) close(f);
        unsetenv("LD_LIBRARY_PATH"); unsetenv("APPIMAGE"); unsetenv("APPDIR");
        execl(g_relaunch, g_relaunch, (char *)NULL);
    }
    return 0;
}
