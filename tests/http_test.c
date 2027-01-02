/* The settings window's little server: a click is handled once, also when opening the browser keeps the program running meanwhile
 * (on Windows ShellExecute does: the pets' timer goes off inside of it). That used to open tab after tab.
 * cc -w -Isrc tests/http_test.c -o /tmp/ht && /tmp/ht */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/time.h>
static char *cw_ui_call(const char *req);
#include "httpd.h"
static int opened, deep;
static char *cw_ui_call(const char *req)
{
    if (!strcmp(req, "aisite")) { opened++; if (deep < 20) { deep++; cw_http_poll(); deep--; } }
    return strdup("{}");
}
static int ask(const char *what)
{
    int s = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in a = { 0 }; a.sin_family = AF_INET; a.sin_port = htons(g_http_port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) return 0;
    char m[400]; int n = snprintf(m, sizeof m, "POST /call?t=%s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nContent-Length: %d\r\n\r\n%s", g_http_token, g_http_port, (int)strlen(what), what); write(s, m, n); shutdown(s, SHUT_WR);      /* (the window gave up waiting: without this the old one hung first) */
    for (int i = 0; i < 5; i++) { usleep(20000); cw_http_poll(); } n = read(s, m, sizeof m - 1); close(s); return n > 0 && !strncmp(m, "HTTP/1.1 200", 12);
}
int main(void)
{
    if (!cw_http_start()) { printf("no server\n"); return 1; }
    int a = ask("aisite"), one = opened, b = ask("state"), c = ask("aisite"); printf("one click opened %d, another %d more; answers %d %d %d\n", one, opened - one, a, b, c);
    return !(a && b && c && one == 1 && opened == 2);
}
