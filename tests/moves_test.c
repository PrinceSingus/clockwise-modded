/* Things pets do to each other: two of them throw a third (physics from the first touch), a round one rolls or bounces
   across the screen, and Bread's toaster. Nobody may get stuck, leave the screen or come apart.
     cc -O2 -w -Isrc tests/moves_test.c src/frames_data.c src/art_blobs.c src/puff.c -lm -o moves && for i in 0 1 2 3; do ./moves $i; done */
#define main tcm
#include "test_core.c"
#undef main
static double g_ac; static int bad;
static void frame(void)
{
    int legacy = 0, refreshed = 0; g_ac += FRAME_DT * 1000.0;
    if (g_ac >= TICK_MS) { g_ac -= TICK_MS; legacy = 1; }
    if (legacy) { refreshed = (++g_tick % 2) == 0; if (refreshed) refresh_plats(); }
    core_frame(legacy, refreshed);
}
static double joints(Pet *p)                              /* the worst gap between two limbs */
{
    double w = 0;
    for (int j = 0; j < p->nrj && p->limbs; j++) {
        double a, b, c, d; rb_local_to_world(&p->rb[p->rj[j].a], p->rj[j].lax, p->rj[j].lay, &a, &b); rb_local_to_world(&p->rb[p->rj[j].b], p->rj[j].lbx, p->rj[j].lby, &c, &d);
        if (hypot(a - c, b - d) > w) w = hypot(a - c, b - d);
    }
    return w;
}
static void only(int a, int b, int c)
{
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
    spawn(a, NULL); spawn(b, NULL); spawn(c, NULL); for (int f = 0; f < 300; f++) frame();
}
static void place(int who, double x)                    /* on the floor, on his feet, with nothing to do */
{
    Pet *p = &g_pets[who]; if (p->rb_on || p->limbs || p->dead || !p->alive) return;
    if (p->uq) uq_end(p); end_inter(p); p->pup = PUP_NONE; p->plat = 0; p->jumping = p->popping = 0; p->angle = p->hop = p->vx = p->vy = 0; p->px = x; set_state(p, ST_STAND, 300); p->py = ground_y(p) - frame_low(p, F_STAND);
}
static void stuck(const char *what, int who)
{
    for (int f = 0; f < 60 * 15; f++) frame();
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].st == ST_BRIDGE && (g_pets[i].pup == PUP_HEAVE || g_pets[i].pup == PUP_ZAP)) { bad++; printf("FAIL %ls stuck after %s of %ls\n", CHARS[i].name, what, CHARS[who].name); }
}
static void throw_(int V)
{
    only(V, (V + 7) % WHO_CUSTOM0, (V + 19) % WHO_CUSTOM0); Pet *o = &g_pets[V]; double wj = 0; int on = 0, thrown = 0, go = 0;
    for (; go < 5 && !thrown; go++) {        /* (now and then somebody stumbles on the way there, and they give up) */
    on = 0; if (g_hv.on) heave_end(); g_hv.v = -1; for (int k = 0; k < 60000 && g_hv.v != V; k++) { if (k % 900 == 300) { place(V, 640); place((V + 7) % WHO_CUSTOM0, 420); place((V + 19) % WHO_CUSTOM0, 860); } if (!g_hv.on) start_heave(); if (g_hv.on && g_hv.v != V) heave_end(); frame(); }
    for (int f = 0; f < 60 * 20 && g_hv.on; f++) {
        frame();
        if (o->st == ST_BRIDGE && o->rb_on) { on++; double j = joints(o); if (j > wj) wj = j; }
        if (o->st == ST_RAGDOLL && !thrown && on) {          /* (on 0: fell over before anybody had hold of him) */ thrown = 1; double v = hypot(o->rb[0].vx, o->rb[0].vy); int b = wj > 34 /* (Clockwise and Rock jerk Floppa to 31 for a moment) */ || v < 350 || on < 60; bad += b; printf("%s%ls thrown at %.0f after %d frames as a ragdoll, joints %.1f\n", b ? "FAIL " : "", CHARS[V].name, v, on, wj); }
    }
    }
    if (go > 1) printf("%ls: %d tries\n", CHARS[V].name, go);
    if (!thrown) { bad++; printf("FAIL %ls not thrown\n", CHARS[V].name); }
    stuck("a throw", V);
}
static void go(int who, int cmd)
{
    static int again;
    only(who, WHO_TREY, WHO_CICI); Pet *p = &g_pets[who]; for (int k = 0; k < 6000 && !uq_free(p); k++) frame();
    place(who, 640); place(WHO_TREY, 420); place(WHO_CICI, 900);
    for (int k = 0; cmd == IDM_ZAPNOW && k < 3000 && !(uq_free(p) && (zap_ok(p, &g_pets[WHO_TREY]) || zap_ok(p, &g_pets[WHO_CICI]))); k++) frame();      /* somebody has to stand there */
    handle_cmd(p, cmd); double x0 = 1e9, x1 = -1e9, y0 = 1e9; int f = 0, hit = 0;
    for (; f < 60 * 25 && p->uq; f++) {
        frame(); if (cmd != IDM_ZAPNOW && p->uq) { x0 = fmin(x0, p->uq_x); x1 = fmax(x1, p->uq_x); y0 = fmin(y0, p->uq_b); }
        hit |= g_pets[WHO_TREY].st == ST_RAGDOLL || g_pets[WHO_CICI].st == ST_RAGDOLL;
    }
    if (cmd == IDM_ZAPNOW && (!hit || f < 60) && f < 60 * 25 && again < 5) { again++; go(who, cmd); again = 0; return; }        /* (now and then the one he aims at walks off in time, or falls over by himself before it starts) */
    int b = f < 60 || f >= 60 * 25 || !hit && cmd != IDM_BOUNCE || cmd != IDM_ZAPNOW && (x0 < 0 || x1 > SW || y0 < 0 || x1 - x0 < SW * 0.8) || cmd == IDM_BOUNCE && y0 > SH * 0.4 || fabs(p->angle) > 0.01;
    bad += b; printf("%s%ls, command %d: %.1f s, from %.0f to %.0f, up to %.0f, hit somebody: %d\n", b ? "FAIL " : "", CHARS[who].name, cmd, f / 60.0, x0, x1, y0, hit);
    stuck("command", who);
}
/* "Friends may mess with your windows" switched off: not one of them is touched, whatever they do all by themselves; switched on, they are */
static void hands(void)
{
    nwins = 2; refresh_plats(); g_uq_hold_random = 0; for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
    for (int i = 0; i < 6; i++) spawn(i, NULL);
    for (int on = 0; on < 2; on++) {
        if (g_winmove != on) handle_cmd(NULL, IDM_WINMOVE); g_nudges = 0; int f = 0;
        for (; f < 60 * 240 && !(on && g_nudges); f++) { frame(); if (f % 1200 == 600) for (int i = 0; i < 6; i++) if (g_pets[i].alive && on_ground(&g_pets[i]) && g_pets[i].st == ST_STAND) { handle_cmd(&g_pets[i], i % 3 == 0 ? IDM_SHAKE : i % 3 == 1 ? IDM_PULL : IDM_STRETCH); } }
        printf("windows %s: touched %d times in %d s\n", on ? "on" : "off", g_nudges, f / 60); if ((g_nudges > 0) != on) { printf("FAIL windows\n"); bad++; }
    }
}
int main(int c, char **v)
{
    int part = c > 1 ? atoi(v[1]) : 0; srand(part); work_r = SW; work_b = WORK_B; nwins = 0; core_init(); g_size = SIZE_MEDIUM; refresh_plats(); g_cx = g_cy = 5; g_uq_hold_random = 1;
    for (int V = part % 4; V < WHO_CUSTOM0; V += 4) throw_(V);
    g_zap = 1; static const int R[] = { WHO_VERITY, WHO_BURRITO, WHO_OCTAGON };
    for (int i = 0; i < 3; i++) { go(R[i], IDM_ROLL); go(R[i], IDM_BOUNCE); }
    go(WHO_BREAD, IDM_ZAPNOW); if (part % 4 == 0) hands(); return bad != 0;
}
