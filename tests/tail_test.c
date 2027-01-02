/* Cici's tail: it hangs on her hips, moves by itself, goes along when she is thrown, never comes off or folds up, and she notices when it is touched.
 * With an argument: pictures of it. */
#define main test_core_main
#include "test_core.c"
#undef main
static double g_ac; static int bad;
#define OK(x) do { if (!(x)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static FILE *film; static int fx, fy; enum { A = 220, NX = 9, NY = 5 };
static void frame(void)
{
    int l = 0, r = 0; g_ac += FRAME_DT * 1000.0; if (g_ac >= TICK_MS) { g_ac -= TICK_MS; l = 1; } if (l) { r = (++g_tick % 2) == 0; if (r) refresh_plats(); } core_frame(l, r);
    Pet *p = P(WHO_CICI); if (!has_tail(p) || !g_ft.on) return;      /* (hers: others have one too) */ double x, y, ux, uy; int fi; ft_root(p, &x, &y, &ux, &uy, &fi); if (p->st != ST_BYE && hypot(x - g_ft.x[0], y - g_ft.y[0]) > 260 * p->s) { bad++; printf("FAIL the tail came off: %.0f px, st %d\n", hypot(x - g_ft.x[0], y - g_ft.y[0]), p->st); }
    for (int i = 1; i <= FT_N; i++) { double d = hypot(g_ft.x[i] - g_ft.x[i - 1], g_ft.y[i] - g_ft.y[i - 1]) / (6.3 * p->s); if (!(d > 0.5 && d < 1.45)) { bad++; printf("FAIL joint %d: %.2f long\n", i, d); return; } }
}
static void shot(void)
{
    if (!film) return; static unsigned char o[A * NY][A * NX][3]; compose(); double hx, hy, ux, uy; int fi; ft_root(P(WHO_CICI), &hx, &hy, &ux, &uy, &fi);
    for (int y = 0; y < A; y++) for (int x = 0; x < A; x++) { int X = (int)hx - A / 2 + x, Y = (int)hy - A / 2 - 25 + y; uint32_t c = X < 0 || Y < 0 || X >= SW || Y >= SH ? 0 : fb[Y][X]; unsigned char *q = o[fy * A + y][fx * A + x]; q[0] = c >> 16; q[1] = c >> 8; q[2] = c; }
    if (++fx == NX) { fx = 0; if (++fy == NY) { fprintf(film, "P6 %d %d 255\n", A * NX, A * NY); fwrite(o, 1, sizeof o, film); fclose(film); film = NULL; } }
}
static void calm(Pet *p) { for (int f = 0; f < 9000 && !(p->st == ST_STAND && !p->uq && p->partner < 0 && p->st_t > 30); f++) frame(); }
static int heard(const wchar_t *const *l, int n) { for (int i = 0; i < n; i++) if (!wcscmp(g_heard[WHO_CICI], l[i])) return 1; return 0; }
int main(int c, char **v)
{
    work_r = SW; work_b = WORK_B; nwins = 0; core_init(); g_size = SIZE_BIG; bl_init(&g_blood, SW, WORK_B, 1.0f); refresh_plats(); g_cx = g_cy = 5; g_uq_hold_random = 1; srand(4);
    if (c > 1) film = fopen(v[1], "wb");
    spawn(WHO_CICI, NULL); Pet *p = P(WHO_CICI); for (int f = 0; f < 500; f++) frame(); calm(p); p->px = 640;
    /* standing about: it moves, and it also keeps still */
    double lo = 1e9, hi = -1e9; int moves = 0, n = 0; for (int f = 0; f < 3600; f++) { int g = p->gen; frame(); if (p->st != ST_STAND || p->uq) continue; n++; moves += p->gen != g; double y = g_ft.y[FT_N] - g_ft.y[0]; lo = fmin(lo, y); hi = fmax(hi, y); if (n % 60 == 0 && n < 540) shot(); if (getenv("V") && f % 6 == 0 && f < 600) printf("  t %d fr %d uq %d amp %.1f puff %.2f wag %d root %.0f %.0f tip %.0f %.0f mid %.0f %.0f face %d\n", f, p->frame, p->uq, g_ft.amp, g_ft.puff, g_ft.wag, g_ft.x[0], g_ft.y[0], g_ft.x[9] - g_ft.x[0], g_ft.y[9] - g_ft.y[0], g_ft.x[4] - g_ft.x[0], g_ft.y[4] - g_ft.y[0], p->facing); }
    printf("standing: the tip goes from %.0f to %.0f, %d of %d frames drawn again\n", lo, hi, moves, n); OK(hi - lo > 8); OK(moves > n / 20 && moves < n * 98 / 100);      /* (the tail alone is up to 96%, the ears twitch too) */
    calm(p); p->facing = 1; set_state(p, ST_WALK, 200); p->px = 300; for (int f = 0; f < 72; f++) { frame(); if (f % 8 == 0) shot(); } calm(p); set_state(p, ST_SIT, 400); for (int f = 0; f < 60; f++) frame();
    /* touched */
    calm(p); int said = 0; for (int k = 0; k < 3; k++) { calm(p); for (int f = 0; f < 300; f++) frame(); calm(p); p->down_x = (int)g_ft.x[6]; p->down_y = (int)g_ft.y[6]; OK(ft_on(p, p->down_x, p->down_y)); poke(p); said += heard(FT_TOUCH, 8); for (int f = 0; f < 27; f++) { frame(); if (k == 0 && f % 3 == 0) shot(); } }
    OK(said == 3); calm(p); double hx, hy; head_center(p, &hx, &hy); p->down_x = (int)hx; p->down_y = (int)hy; OK(!ft_on(p, hx, hy)); poke(p); OK(!heard(FT_TOUCH, 8));
    for (int f = 0; f < 400; f++) frame(); calm(p); for (int f = 0; f < 90; f++) { g_cx = (int)g_ft.x[6] + (f / 5 % 2 ? 9 : -9); g_cy = (int)g_ft.y[6]; rub(p, g_cx, g_cy); frame(); } OK(heard(FT_RUB, 4)); g_cx = g_cy = 5;
    /* carried off by it, swung about, dropped */
    for (int f = 0; f < 400; f++) frame(); calm(p); p->down_x = g_cx = (int)g_ft.x[6]; p->down_y = g_cy = (int)g_ft.y[6]; p->pressed = 1; begin_drag(p); OK(g_ft.held); OK(heard(FT_PULL, 4));
    for (int f = 0; f < 180; f++) { g_cx = 640 + (int)(150 * sin(f * 0.09)); g_cy += (300 - g_cy) / 8; frame(); if (f % 20 == 0) shot(); } p->pressed = 0; end_drag(p); g_cx = g_cy = 5; for (int f = 0; f < 400; f++) { frame(); if (f % 7 == 0 && f < 63) shot(); }
    for (int s = 0; s < 3; s++) { calm(p); g_size = (int[]){ SIZE_TINY, SIZE_MEDIUM, SIZE_BIG }[s]; for (int k = 0; k < 6; k++) { calm(p); pet_knock(p, rnd(-1500, 1500), -rnd(300, 1500), 0); for (int f = 0; f < 300; f++) frame(); } }
    spawn(WHO_TREY, NULL); spawn(WHO_VERITY, NULL); g_uq_hold_random = 0; for (int f = 0; f < 60 * 100; f++) { frame(); if (f % 1700 == 900) start_unique(p); }
    if (film) { fy = NY; fx = 0; while (film) { fy = NY - 1; fx = NX - 1; shot(); } }
    printf("%d bad\n", bad); return bad != 0;
}
