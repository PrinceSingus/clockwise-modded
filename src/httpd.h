/* The settings window on Windows and Linux: a tiny web server that only this computer can reach, polled from
 * the thread that runs the pets, and opened in a browser window. Every request must carry a random token that
 * only this run of the program knows. Include after ui.h; on Windows include winsock2.h before windows.h. */
#pragma once
#include <time.h>
#ifdef _WIN32
typedef SOCKET cw_sock;
#define cw_sockclose closesocket
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <strings.h>
typedef int cw_sock;
#define INVALID_SOCKET (-1)
#define cw_sockclose close
#endif
#define CW_HTTP_CONNS 8
#define CW_HTTP_MAX (48 * 1024 * 1024)      /* a mod of 32 MB, as text */
static cw_sock g_http = INVALID_SOCKET;
static int g_http_port;
static time_t g_http_last;                          /* when the window last asked for something */
static char g_http_token[33], g_http_url[96];
static struct { cw_sock s; char *buf; size_t n, cap; int age; } g_conn[CW_HTTP_CONNS];

static void cw_nonblock(cw_sock s, int on)
{
#ifdef _WIN32
    u_long v = on; ioctlsocket(s, FIONBIO, &v);
#else
    int f = fcntl(s, F_GETFL, 0); fcntl(s, F_SETFL, on ? f | O_NONBLOCK : f & ~O_NONBLOCK);
#endif
}
static int cw_random(unsigned char *out, int n)
{
#ifdef _WIN32
    HMODULE m = LoadLibraryA("advapi32.dll");
    typedef BOOLEAN (WINAPI *Fn)(PVOID, ULONG);
    Fn f = m ? (Fn)(void *)GetProcAddress(m, "SystemFunction036") : NULL;
    return f && f(out, (ULONG)n);
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return 0;
    int ok = fread(out, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    return ok;
#endif
}
static const char *cw_http_start(void)        /* the address of the window, or NULL */
{
    if (g_http != INVALID_SOCKET) return g_http_url;
#ifdef _WIN32
    WSADATA wsa; if (WSAStartup(MAKEWORD(2, 2), &wsa)) return NULL;
#endif
    unsigned char r[16];
    if (!cw_random(r, 16)) return NULL;
    for (int i = 0; i < 16; i++) snprintf(g_http_token + 2 * i, 3, "%02x", r[i]);
    for (int i = 0; i < CW_HTTP_CONNS; i++) g_conn[i].s = INVALID_SOCKET;
    cw_sock s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return NULL;
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7f000001u);      /* 127.0.0.1 only */
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8)) { cw_sockclose(s); return NULL; }
#ifdef _WIN32
    int len = sizeof a;
#else
    socklen_t len = sizeof a;
    fcntl(s, F_SETFD, FD_CLOEXEC);
#endif
    getsockname(s, (struct sockaddr *)&a, &len);
    g_http_port = ntohs(a.sin_port);
    cw_nonblock(s, 1);
    g_http = s;
    snprintf(g_http_url, sizeof g_http_url, "http://127.0.0.1:%d/?t=%s", g_http_port, g_http_token);
    return g_http_url;
}
static void cw_send_all(cw_sock s, const char *d, size_t n)
{
#if defined(MSG_NOSIGNAL)
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif
    while (n) { int k = (int)send(s, d, (int)(n > 65536 ? 65536 : n), flags); if (k <= 0) return; d += k; n -= (size_t)k; }
}
static void cw_http_reply(cw_sock s, const char *status, const char *type, const char *body, size_t n)
{
    char h[256];
    snprintf(h, sizeof h, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nCache-Control: no-store\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n",
             status, type, (unsigned long)n);
    cw_send_all(s, h, strlen(h));
    cw_send_all(s, body, n);
}
static const char *cw_http_header(const char *head, const char *name)
{
    size_t l = strlen(name);
    for (const char *p = strstr(head, "\r\n"); p; p = strstr(p + 2, "\r\n")) {
        const char *q = p + 2; size_t i = 0;
        while (i < l && q[i] && (q[i] | 32) == (name[i] | 32)) i++;
        if (i == l && q[l] == ':') { q += l + 1; while (*q == ' ') q++; return q; }
    }
    return NULL;
}
/* 1 = answered (or hopeless), 0 = wait for more */
static int cw_http_handle(cw_sock s, char *buf, size_t n)
{
    char *body = strstr(buf, "\r\n\r\n");
    if (!body) return n > 16384;
    body += 4;
    const char *cl = cw_http_header(buf, "content-length"), *host = cw_http_header(buf, "host");
    long want = cl && cl < body ? atol(cl) : 0;
    if (want < 0 || want > CW_HTTP_MAX) return 1;
    if ((long)(n - (size_t)(body - buf)) < want) return 0;
    char mine[48], query[40];
    snprintf(mine, sizeof mine, "127.0.0.1:%d\r\n", g_http_port);
    snprintf(query, sizeof query, "?t=%s ", g_http_token);
    char *eol = strstr(buf, "\r\n");
    char *q = strstr(buf, query);
    cw_nonblock(s, 0);
    g_http_last = time(NULL);
#ifdef _WIN32
    DWORD tv = 2000; setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof tv);
#else
    struct timeval tv = { 2, 0 }; setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
    if (!host || strncmp(host, mine, strlen(mine)) || !q || q > eol) { cw_http_reply(s, "403 Forbidden", "text/plain", "no", 2); return 1; }
    if (!strncmp(buf, "GET /?", 6)) {
        char *page = cw_ui_call("html");
        cw_http_reply(s, "200 OK", "text/html; charset=utf-8", page, strlen(page));
        free(page);
    } else if (!strncmp(buf, "POST /call?", 11)) {
        char keep = body[want]; body[want] = 0;
        char *r = cw_ui_call(body);
        body[want] = keep;
        cw_http_reply(s, "200 OK", "application/json", r, strlen(r));
        free(r);
    } else cw_http_reply(s, "404 Not Found", "text/plain", "no", 2);
    return 1;
}
static void cw_http_serve(void);
static void cw_http_poll(void)
{
    static int busy; if (busy || g_http == INVALID_SOCKET) return;      /* opening a page or a folder on Windows runs our timer meanwhile: the request we are in the middle of must not be handled again (a tab for every time) */
    busy = 1; cw_http_serve(); busy = 0;
}
static void cw_http_serve(void)
{
    for (int i = 0; i < CW_HTTP_CONNS; i++) {
        if (g_conn[i].s != INVALID_SOCKET) continue;
        cw_sock c = accept(g_http, NULL, NULL);
        if (c == INVALID_SOCKET) break;
        cw_nonblock(c, 1);
#ifndef _WIN32
        fcntl(c, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
        int one = 1; setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#endif
        g_conn[i].s = c; g_conn[i].n = 0; g_conn[i].age = 0;
    }
    for (int i = 0; i < CW_HTTP_CONNS; i++) {
        if (g_conn[i].s == INVALID_SOCKET) continue;
        int done = 0;
        for (;;) {
            if (g_conn[i].n + 65536 + 1 > g_conn[i].cap) {
                if (g_conn[i].cap > CW_HTTP_MAX) { done = 1; break; }
                g_conn[i].cap = g_conn[i].cap * 2 + 131072; g_conn[i].buf = (char *)realloc(g_conn[i].buf, g_conn[i].cap);
            }
            int k = (int)recv(g_conn[i].s, g_conn[i].buf + g_conn[i].n, 65536, 0);
            if (k > 0) { g_conn[i].n += (size_t)k; g_conn[i].age = 0; continue; }
            if (k == 0) done = 1;
            break;
        }
        if (g_conn[i].n) { g_conn[i].buf[g_conn[i].n] = 0; if (cw_http_handle(g_conn[i].s, g_conn[i].buf, g_conn[i].n)) done = 1; }
        if (++g_conn[i].age > 600) done = 1;                   /* idle for some seconds */
        if (done) { cw_sockclose(g_conn[i].s); g_conn[i].s = INVALID_SOCKET; free(g_conn[i].buf); g_conn[i].buf = NULL; g_conn[i].cap = g_conn[i].n = 0; }
    }
}
