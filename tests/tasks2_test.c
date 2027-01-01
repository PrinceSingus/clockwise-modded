/* What a pet can be asked for in a job: copying and pasting, screenshots, parkour and named moves, special moves in between, the last five pictures; and how long a step
 * takes, that nothing makes them ragdoll in the middle of it, and what they say when somebody throws them out of it.
 * cc -g -O1 -w -fsanitize=address,undefined -fno-sanitize=shift,alignment -DCW_AI -DCW_CURSOR_GRAB -Isrc tests/tasks2_test.c src/frames_data.c src/art_blobs.c src/puff.c -lm */
#define CW_NO_BUILTIN_CHAR
#include <wchar.h>
static wchar_t g_said[400]; static int g_nsaid; static void said(const wchar_t *t);
#define SAY_HOOK(t) said(t);
#define STRESS_MAIN ai_stress_main
#include "ai_stress.c"
static void said(const wchar_t *t) { wcsncpy(g_said, t, 399); g_nsaid++; }
static int g_presses; static void press_seen(void) { g_presses++; }
static int bad, imgs, rag, asks; static char reply[4000], body[1 << 22];
#define OK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)
static int count(const char *in, const char *w) { int n = 0; for (; (in = strstr(in, w)) != NULL; in++) n++; return n; }
static void answer(int status, const char *text) { UiStr b = { NULL, 0, 0 }; int t = g_tag; g_tag = -1; asks++; if (g_ai.ask) { snprintf(body, sizeof body, "%s", g_ai.ask); imgs = count(body, "image_url\":{"); } ui_add(&b, "{\"choices\":[{\"message\":{\"content\":"); ui_u8str(&b, text); ui_add(&b, "}}]}"); cw_http_done(t, status, b.s); free(b.s); }
static const char *SCREEN = "W\tNotes\nR\t100\t100\t500\t300\nE\ttext box\ttext box (empty)\t120\t150\t300\t60\nE\tbutton\tGo\t300\t320\t100\t40\n";
static double run(double s, int reply_once)              /* until the job is over; how long it took */
{
    int f = 0; for (; f < s / FRAME_DT && g_ai.phase != AP_IDLE; f++) {
        frame(); Pet *p = &g_pets[g_ai.who < 0 ? 0 : g_ai.who]; static int was; int r = p->st == ST_RAGDOLL; if (r && !was && g_ai.phase == AP_DO) rag++; was = r;
        if (g_look) { g_look = 0; ai_seen(SCREEN); }
        if (g_shot) { g_shot = 0; static uint32_t px[640 * 360]; for (int i = 0; i < 640 * 360; i++) px[i] = (uint32_t)(i * 2654435761u) & 0xffffff; ai_shot(px, 640, 360, 0, 0, SW, SH); }
        if (g_tag >= 0) { answer(200, reply); if (reply_once) strcpy(reply, "{\"say\":\"\",\"actions\":[],\"done\":true}"); }
    }
    return f * FRAME_DT;
}
static void ask(int who, const char *t) { char q[24]; sprintf(q, "aisay %d", who); const char *e = ai_request(q, t); if (e) { printf("FAIL: %s\n", e); bad++; } }
static void rest(double s) { for (int f = 0; f < s / FRAME_DT; f++) frame(); }
static uint32_t be(const unsigned char *d) { return (uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]; }
int main(int c, char **v)
{
    srand(c > 1 ? atoi(v[1]) : 1); work_r = SW; work_b = WORK_B; core_init(); g_size = SIZE_MEDIUM; bl_init(&g_blood, SW, WORK_B, 1.0f); refresh_plats(); g_cx = 5; g_cy = 5; ai_load();
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
    spawn(WHO_CIRCUIT, NULL); spawn(WHO_TREY, NULL); spawn(WHO_KAI, NULL); rest(8);
    strcpy(g_ai.key, "k"); g_ai.sw = 4095 & ~AI_MEMORY & ~AI_CHATTER & ~AI_ASK & ~AI_PETS;
    /* copy and paste */
    strcpy(reply, "{\"say\":\"ok\",\"actions\":[{\"do\":\"click\",\"target\":1},{\"do\":\"key\",\"key\":\"selectall\"},{\"do\":\"key\",\"key\":\"copy\"}],\"done\":true}");
    ask(WHO_CIRCUIT, "copy that"); run(40, 0); OK(!strcmp(g_key, "copy") && g_presses == 1);
    /* a screenshot of the window in front, one of a button, and nothing outside */
    strcpy(reply, "{\"say\":\"ok\",\"actions\":[{\"do\":\"screenshot\",\"of\":\"window\"}],\"done\":true}"); ask(WHO_CIRCUIT, "screenshot"); run(30, 0); OK(g_saved == 1 && g_png);
    if (g_png) { OK(be(g_png + 16) == 640 * 500 / SW || be(g_png + 16) == 640 * 500 / SW + 1); FILE *f = c > 2 ? fopen(v[2], "wb") : NULL; if (f) { fwrite(g_png, 1, g_pngn, f); fclose(f); } }
    strcpy(reply, "{\"say\":\"ok\",\"actions\":[{\"do\":\"screenshot\"},{\"do\":\"screenshot\",\"target\":2}],\"done\":true}"); ask(WHO_CIRCUIT, "two"); run(40, 0); OK(g_saved == 3);
    g_ai.sw |= AI_ASK; ask(WHO_CIRCUIT, "again"); for (int i = 0; i < 4000 && g_ai.phase != AP_CONFIRM; i++) { frame(); if (g_look) { g_look = 0; ai_seen(SCREEN); } if (g_tag >= 0) answer(200, reply); }
    { UiStr q = { NULL, 0, 0 }; ai_plan(&q); OK(q.s && !strcmp(q.s, "Save a screenshot of \"the screen\"\nSave a screenshot of \"Go\"")); free(q.s); } ai_confirm(0); rest(3); OK(g_saved == 3); g_ai.sw &= ~AI_ASK;
    /* parkour and shooting everybody, in one plan */
    strcpy(reply, "{\"say\":\"bet\",\"actions\":[{\"do\":\"parkour\",\"times\":5},{\"do\":\"special\",\"to\":\"everyone\"},{\"do\":\"move\",\"how\":\"skydive\",\"to\":\"Trey\"},{\"do\":\"move\",\"how\":\"pogo\",\"to\":\"top left\"},{\"do\":\"say\",\"text\":\"done\"}],\"done\":true}");
    int was = g_reached; rag = 0; ask(WHO_CIRCUIT, "parkour and shoot everyone"); double s = run(150, 0); printf("parkour and shooting: %.0f s, %d of 2 shot\n", s, g_reached - was); OK(g_ai.phase == AP_IDLE && g_reached - was == 2 && !rag);
    rest(10); for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].dead) revive(&g_pets[i]); rest(4);
    /* seven rounds with pictures: never more than five, and a step takes no longer than this */
    strcpy(reply, "{\"say\":\"\",\"actions\":[{\"do\":\"look\"}],\"done\":false}"); ask(WHO_CIRCUIT, "press go a lot"); while (g_ai.phase != AP_IDLE && !g_ai.look) { frame(); if (g_look) { g_look = 0; ai_seen(SCREEN); } if (g_tag >= 0) answer(200, reply); }
    int most = 0; double slow = 0, all = 0; int n = 0; rag = 0;
    for (int r = 0; r < 7 && g_ai.phase != AP_IDLE; r++) {
        int k = asks; double f = 0; snprintf(reply, sizeof reply, "{\"say\":\"\",\"actions\":[{\"do\":\"click\",\"target\":%d}],\"done\":false}", r % 2 + 1);
        while (g_ai.phase != AP_IDLE && asks == k && f < 60) { frame(); f += FRAME_DT; if (g_look) { g_look = 0; ai_seen(SCREEN); } if (g_shot) { g_shot = 0; static uint32_t px[320 * 180]; ai_shot(px, 320, 180, 0, 0, SW, SH); } if (g_tag >= 0) answer(200, reply); }
        if (imgs > most) most = imgs; if (r) { all += f; n++; if (f > slow) slow = f; }
    }
    printf("pictures at most %d, a step takes %.1f s on average, %.1f s at most\n", most, all / n, slow); OK(most == 5); OK(n == 6 && all / n < 3.5); OK(!rag);
    /* a model that takes only one picture: asked again without the others */
    g_no_past = 0; int before = asks; while (g_ai.phase != AP_IDLE && g_tag < 0) { frame(); if (g_look) { g_look = 0; ai_seen(SCREEN); } if (g_shot) { g_shot = 0; static uint32_t px[320 * 180]; ai_shot(px, 320, 180, 0, 0, SW, SH); } }
    answer(400, "x"); OK(imgs == 5 && g_tag >= 0 && g_no_past); strcpy(reply, "{\"say\":\"\",\"actions\":[],\"done\":true}"); answer(200, reply); OK(imgs == 1 && g_ai.phase == AP_IDLE && !g_ai.npast && !g_ai.lite); (void)before;
    /* thrown in the middle of something: everybody has something to say about it */
    int mute = 0; for (int w = 0; w < WHO_CUSTOM0; w++) {
        for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
        spawn(w, NULL); Pet *p = &g_pets[w]; rest(7); for (int i = 0; i < 3; i++) if (!MIDDLE[w][i] || !MIDDLE[w][i][0]) mute++;
        frame(); g_task_who = w; g_nsaid = 0; int x = (int)p->px, y = (int)(p->py - stand_height(p) / 2);
        { int st = p->st; g_task_who = -1; p->st = ST_WAVE; p->mid = 1; step(p); OK(!p->mid); p->st = st; g_task_who = w; }      /* only a job for the AI counts */
        p->mid = 0; step(p); OK(p->mid); press(p, x, y); for (int f = 0; f < 14; f++) { g_cx += 45; g_cy -= 12; frame(); } g_nsaid = 0; release(p);
        int hit = 0; for (int i = 0; i < 3; i++) if (!wcscmp(g_said, MIDDLE[w][i])) hit = 1; if (!hit) { mute++; printf("%ls said \"%ls\"\n", CHARS[w].name, g_said); }
    }
    OK(!mute);
    printf("tasks2: %d bad\n", bad); return bad != 0;
}
