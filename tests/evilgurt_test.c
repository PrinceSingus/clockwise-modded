/* Evil Gurt: runs over on all fours, pounces and throws, or smacks people right across the screen; only while he is evil, and nobody stays in his paws.
 * evilgurt_test [seeds] [picture.ppm] */
#define main test_core_main
#include "test_core.c"
#undef main
static double g_ac; static int bad;
#define OK(x) do { if (!(x)) { bad++; printf("FAIL seed %d line %d: %s\n", seed, __LINE__, #x); } } while (0)
static FILE *film; static int fx, fy; enum { AW = 330, AH = 230, NX = 6, NY = 6 };
static void frame(void)
{
    int l = 0, r = 0; g_ac += FRAME_DT * 1000.0; if (g_ac >= TICK_MS) { g_ac -= TICK_MS; l = 1; } if (l) { r = (++g_tick % 2) == 0; if (r) refresh_plats(); } core_frame(l, r);
}
static void shot(Pet *p)
{
    if (!film || fy >= NY) return; static unsigned char o[AH * NY][AW * NX][3]; compose();
    for (int y = 0; y < AH; y++) for (int x = 0; x < AW; x++) { int X = (int)p->px - AW / 2 + x, Y = SH - AH - 20 + y; uint32_t c = X < 0 || Y < 0 || X >= SW || Y >= SH ? 0 : fb[Y][X]; unsigned char *q = o[fy * AH + y][fx * AW + x]; q[0] = c >> 16; q[1] = c >> 8; q[2] = c; }
    if (++fx == NX) { fx = 0; if (++fy == NY) { fprintf(film, "P6 %d %d 255\n", AW * NX, AH * NY); fwrite(o, 1, sizeof o, film); fclose(film); film = NULL; } }
}
static void ready(Pet *p, Pet *o) { for (int f = 0; f < 60 * 40 && !(uq_free(p) && zap_ok(p, o) && uq_free(o)); f++) { sp_up(p); sp_up(o); frame(); } }
int main(int c, char **v)
{
    int n = c > 1 ? atoi(v[1]) : 6; if (c > 2) film = fopen(v[2], "wb"); work_r = SW; work_b = WORK_B; nwins = 0; core_init(); bl_init(&g_blood, SW, WORK_B, 1.0f); refresh_plats(); g_cx = g_cy = 5; g_uq_hold_random = 1;
    for (int seed = 0; seed < n; seed++) {
        srand(seed + 1); g_size = seed % 3 == 1 ? SIZE_TINY : seed % 3 == 2 ? SIZE_BIG : SIZE_MEDIUM; for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive) despawn(&g_pets[i]);
        spawn(WHO_GURT, NULL); spawn(WHO_MANGOS, NULL); Pet *p = P(WHO_GURT), *o = P(WHO_MANGOS); ready(p, o); OK(!hunt_begin(p, WHO_MANGOS, 1)); OK(alter_item(p) && !wcscmp(alter_item(p), L"Turn into Evil Gurt"));
        handle_cmd(p, IDM_ZANDRO); int f; for (f = 0; f < 60 * 40 && !(zd_on(p) && !p->uq); f++) { frame(); if (!seed && p->uq == UQ_ZANDRO && p->uq_t % 14 == 0 && fx < 5 && !fy) { static int at; if (at != p->uq_t) shot(p); at = p->uq_t; } } OK(zd_on(p)); frame(); frame(); OK(CHARS[WHO_GURT].idle.v == EG_IDLE); if (!seed) while (fx) shot(p);
        for (int how = 1; how <= 2; how++) {
            g_alt[1].bold = 1 << 30; g_alt[1].until = g_tick + 100000; ready(p, o); set_state(p, ST_STAND, 60); p->px = 300; o->px = 800; int b = hunt_begin(p, WHO_MANGOS, how); OK(b); if (!b) continue;
            int fours = 0, held = 0, k = 0; double x0 = o->px, far = 0, up = 0; int fell = 0; for (f = 0; f < 60 * 14 && (p->uq == UQ_HUNT || f < 60 * 8); f++) {
                frame(); fell += p->rb_on; fours += p->frame >= XF_ANIM(AN_FOURS, 0) && p->frame <= XF_ANIM(AN_FOURS2, 1); held += puppet_of(o->who, PUP_HUNT); far = fmax(far, fabs(o->px - x0)); up = fmax(up, 700 - o->py); if (!seed && (p->uq_ph >= HU_RUN || f == 10) && k++ % (how == 1 ? 10 : 11) == 0 && (how == 1 ? fy < 4 : fy < 5 && (p->uq_ph != HU_RUN || k % 22 == 0))) shot(p); }
            if (how == 1 && !seed) while (fx) shot(p);
            printf("seed %d %s: %d frames on all fours, held %d, thrown %.0f px\n", seed, how == 1 ? "pounce" : "smack ", fours, held, far); OK(fours > 40); if (how == 2) OK(fell == 0); OK((held > 0) == (how == 1)); OK(far > 250 * fmin(1, p->s)); OK(!puppet_of(o->who, PUP_HUNT)); OK(p->uq != UQ_HUNT); if (o->dead) revive(o);
        }
        /* taken out of his paws, or he is grabbed in the middle of it */
        for (int k = 0; k < 6; k++) { for (int i = 0; i < 2; i++) if (P(i ? WHO_GURT : WHO_MANGOS)->dead) revive(P(i ? WHO_GURT : WHO_MANGOS)); ready(p, o); p->px = 400; o->px = 700; if (!hunt_begin(p, WHO_MANGOS, 1)) { OK(0); continue; } for (f = 0; f < 600 && p->uq_ph != HU_LEAP + k % 3; f++) frame(); for (f = 0; f < 5; f++) frame(); if (k < 3) uq_end(p); else pet_knock(p, 300, -300, 0); for (f = 0; f < 60 * 5; f++) frame(); OK(!puppet_of(o->who, PUP_HUNT)); OK(o->rb_on || fabs(o->angle) < 0.01); OK(p->rb_on || p->st == ST_EVENT || fabs(p->hop) < 1); }
        /* left alone he does it by himself, and one day he is Gurt again */
        spawn(WHO_TREY, NULL); g_alt[1].bold = 0; int did = 0; for (f = 0; f < 60 * 100; f++) { static int in; frame(); did += p->uq == UQ_HUNT && !in; in = p->uq == UQ_HUNT; } printf("seed %d: %d by himself\n", seed, did); OK(did > 0);
        g_alt[1].until = g_tick; for (f = 0; f < 60 * 90 && (zd_on(p) || p->uq == UQ_ZANDRO); f++) { frame(); if (p->dead) revive(p); g_alt[1].until = g_tick; } OK(!zd_on(p)); frame(); OK(CHARS[WHO_GURT].idle.v == GU_IDLE);
        /* and the duck burns a mouse */
        despawn(P(WHO_TREY)); if (o->dead) revive(o); for (f = 0; f < 60 * 40 && !uq_free(o); f++) { sp_up(o); frame(); } start_unique(o); OK(o->uq == UQ_BURN); for (f = 0; f < 60 * 12 && o->uq; f++) { frame(); if (!seed && f % 45 == 20) shot(o); } OK(!o->uq);
    }
    printf("%d bad\n", bad); return bad != 0;
}
