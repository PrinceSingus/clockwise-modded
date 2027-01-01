/* The cat tail anybody can wear (Accessories, Back) is the same limb with a will of its own: slim, in his own hair colour, up with a hook at the end when he is
 * content, low when bored, a bottle brush when scared, swishing when annoyed, and the end flicks. Cici's tail is a limb of its own: a chain of joints that hangs from her hips in the world, with weight and drag. While she is well she holds it up
 * and wags it by herself (more when she is happy, all fluffed up when she is scared); limp, thrown or upside down it just goes along. The mouse
 * pushes it, and she notices when somebody touches it. Drawn behind her into her own picture. Included by core.h, after the bodies. */
enum { FT_N = 9 };                                      /* joints after the root */
static struct { int on, wag, rest, held; unsigned shown, cd, touch; double s, x[FT_N + 1], y[FT_N + 1], ox[FT_N + 1], oy[FT_N + 1], rx, ry, ph, amp, puff; int fi; int cat, set, tw, nigh; double up, upw, b, bv, vx, vy, e; uint32_t fur; } g_fts[WHO_COUNT];      /* x, y: in the world. There is only one tail */
static int g_ft_i;                                      /* whose: has_tail picks it (there can be a second Cici, see copy_of) */
#define g_ft g_fts[g_ft_i]
static const double FT_REST[FT_N] = { 28, 50, 66, 70, 58, 34, 8, -18, -40 };      /* standing: degrees below straight back, away from the root */
static const wchar_t *const FT_TOUCH[] = { L"eep!! my tail!! >_<", L"hey!! thats my TAIL :<", L"careful its fluffy!! :3", L"nyaa- i mean. HEY", L"tail is for looking not touching!!", L"hehe that tickles :3", L"did you just boop my tail", L"its soft right :3" },
    *const FT_PULL[] = { L"NOT THE TAIL NOT THE TAIL", L"OW OW OW let go of my tail ;-;", L"thats ATTACHED!!", L"my tail is not a handle >_<" }, *const FT_RUB[] = { L"hehehe okay thats nice :3", L"brushies!! :3", L"mmm fluffy tail pets", L"dont stop :3" };
static const double FT_UP[FT_N] = { 22, 8, -10, -34, -60, -80, -84, -56, -8 }, FT_LOW[FT_N] = { 35, 50, 50, 38, 14, -12, -36, -56, -70 }, FT_BRUSH[FT_N] = { 10, -8, -32, -56, -74, -84, -88, -88, -86 };      /* the cat tail */
static const wchar_t *const CT_TOUCH[] = { L"hey, my tail!", L"it's attached now. careful", L"did my tail just MOVE", L"it has a mind of its own", L"soft, right?", L"no touching the tail!" },
    *const CT_PULL[] = { L"NOT THE TAIL", L"OW OW OW it's attached!!", L"my tail is not a handle!" }, *const CT_RUB[] = { L"...okay that's nice", L"why does that feel good", L"purrr. wait" };
static int wears_tail(const Pet *p) { return p->acc[SLOT_BACK] == ACC_TAIL; }
static int has_tail(const Pet *p) { int cat = wears_tail(p); if (!cat && who_orig(p->who) != WHO_CICI) return 0; g_ft_i = p->who; g_ft.cat = cat; return p->alive && (cat || p->set == SET_CICI) && !p->halved; }
static void ft_measure(Pet *p)                          /* the colour, and how far behind the hips a body without legs (a ball) ends */
{
    ears_measure(p); g_ft.fur = g_ears[p->who].fur; g_ft.set = p->set; const FrameSet *fs = FS(p); const uint32_t *im = p->frm[1][F_STAND]; double k = 0.1 * p->s; g_ft.e = 5; if (!im) return;
    int x = (int)(fs->joint[1][F_STAND][J_P][0] * k), y = (int)(fs->joint[1][F_STAND][J_P][1] * k), x0 = x; if (y < 0 || y >= p->fh) return;
    while (x > 0 && x < p->fw && im[(size_t)y * p->fw + x] >> 24 > 200) x--; double e = (x0 - x) / p->s; g_ft.e = fs->rigid ? clampd(e - 3, 3, 70) : p->who == WHO_SEBITA ? 26 : p->who == WHO_PLUM ? 20 : p->who == WHO_JANIX ? 17 : clampd(e - 2, 2, 5);
}
static double ft_wide(double u)                         /* how thick it is, in grid units */
{
    if (g_ft.cat) { double r = u < 0.1 ? 3.3 + u * 9 : u < 0.8 ? 4.2 + 0.5 * sin((u - 0.1) * 4.5) : 0; if (u >= 0.8) { double q = clampd((u - 0.8) / 0.2, 0, 1); r = 4.2 * sqrt(1 - q * q * 0.98); } return u < 0 ? 3.3 : r; }
    static const double K[8][2] = { { 0, 3.2 }, { 0.12, 5.6 }, { 0.30, 10 }, { 0.48, 12.2 }, { 0.64, 11.6 }, { 0.80, 7.6 }, { 0.92, 3.8 }, { 1, 0.4 } };
    if (u <= 0) return K[0][1]; for (int i = 1; i < 8; i++) if (u <= K[i][0]) { double q = (u - K[i - 1][0]) / (K[i][0] - K[i - 1][0]); q = q * q * (3 - 2 * q) * 0.5 + q * 0.5; return K[i - 1][1] + (K[i][1] - K[i - 1][1]) * q; } return 0.4;
}
/* where it grows, in the world, and her own up (ux, uy) */
static void ft_root(Pet *p, double *x, double *y, double *ux, double *uy, int *fi)
{
    double k = 0.1 * p->s, hx, hy, nx, ny; int limp = p->limbs && p->rb_on; *fi = limp ? p->rb_fi & 1 : p->facing > 0; int fr = limp ? limb_pose_frame(p) : p->rb_on ? p->rb_frame : p->frame;
    const short (*j)[2] = FS(p)->joint[*fi][TBL(fr)]; float a = (float)(j[J_P][0] * k), b = (float)(j[J_P][1] * k), c = (float)(j[J_N][0] * k), d = (float)(j[J_N][1] * k); if (!limp) { posed_pt(p, *fi, fr, 1, &a, &b); posed_pt(p, *fi, fr, 1, &c, &d); }
    double vx = c - a, vy = d - b, l = hypot(vx, vy); if (l < 1e-6) { vx = 0; vy = -1; l = 1; } vx /= l; vy /= l; double back = *fi ? -1 : 1, behind = g_ft.cat ? g_ft.e : 5, X = a - vy * back * behind * p->s + vx * 4 * p->s, Y = b + vx * back * behind * p->s + vy * 4 * p->s;
    if (limp) { int part = p->cut && p->bidx[L_LEG_NEAR] >= 0 ? L_LEG_NEAR : L_TORSO; body_point(p, part, X, Y, x, y); body_point(p, part, a, b, &hx, &hy); body_point(p, part, c, d, &nx, &ny); }
    else { sprite_to_world(p, X, Y, x, y); sprite_to_world(p, a, b, &hx, &hy); sprite_to_world(p, c, d, &nx, &ny); }
    l = hypot(nx - hx, ny - hy); *ux = l > 1e-6 ? (nx - hx) / l : 0; *uy = l > 1e-6 ? (ny - hy) / l : -1;
}
static int ft_on(Pet *p, double x, double y)            /* is that on her tail? the joint, or 0 */
{
    if (!has_tail(p) || !g_ft.on) return 0; int best = 0; double bd = 1e18;
    for (int i = 2; i <= FT_N; i++) { double d = hypot(x - g_ft.x[i], y - g_ft.y[i]) - ft_wide((double)i / FT_N) * p->s; if (d < bd) { bd = d; best = i; } } if (bd >= (g_ft.cat ? 6 : 1.5) * p->s) return 0;      /* (the cat tail is thin) */
    double hx, hy; head_center(p, &hx, &hy); (void)hy; double ux, uy, rx, ry; int fi; ft_root(p, &rx, &ry, &ux, &uy, &fi);      /* the part that is in front of her body belongs to the body */
    double back = fi ? -1 : 1, off = ((x - rx) * -uy + (y - ry) * ux) * back; return off > (g_ft.cat ? g_ft.e : 5) * p->s || p->limbs ? best : 0;
}
static void ft_flick(Pet *p, double x, double y, double k)      /* it jumps away from there */
{
    for (int i = 2; i <= FT_N; i++) { double dx = g_ft.x[i] - x, dy = g_ft.y[i] - y, d = hypot(dx, dy) + 1; g_ft.ox[i] -= dx / d * k * p->s * i / FT_N; g_ft.oy[i] -= (dy / d - 0.9) * k * p->s * i / FT_N; } g_ft.puff = 1; g_ft.touch = g_tick + TPS;
}
/* clicked there: 1 = that was the tail, and she has said so */
static int tail_poke(Pet *p)
{
    if (!ft_on(p, p->down_x, p->down_y)) return 0;
    ft_flick(p, p->down_x, p->down_y, 7); if (p->st == ST_SIT && p->sit_sleep) p->sit_sleep = 0;
    say(p, who_orig(p->who) == WHO_CICI ? FT_TOUCH[rand() % 8] : CT_TOUCH[rand() % 6], 65); if (p->st == ST_STAND || p->st == ST_WALK || p->st == ST_SIT) { if (!p->uq && p->partner < 0) set_state(p, ST_SURPRISE, 24); } g_ft.cd = g_tick + 4 * TPS; return 1;
}
static void tail_grab(Pet *p) { if (has_tail(p)) g_ft.held = 0; if (has_tail(p) && (g_ft.held = ft_on(p, p->down_x, p->down_y))) { g_ft.puff = 1; say(p, who_orig(p->who) == WHO_CICI ? FT_PULL[rand() % 4] : CT_PULL[rand() % 3], 70); g_ft.cd = g_tick + 6 * TPS; } }
/* the mouse goes over it: stroking it is nice */
static int tail_rub(Pet *p, int cx, int cy)
{
    if (!ft_on(p, cx, cy)) return 0; int d = abs(cx - p->rub_x) + abs(cy - p->rub_y); if (p->rub_idle > 12) { p->rub_dist = 0; d = 0; } p->rub_dist += d; p->rub_x = cx; p->rub_y = cy; p->rub_idle = 0;
    if (p->rub_dist > 110 * p->s) { p->rub_dist = 0; g_ft.wag = 3 * TPS; if (g_tick >= g_ft.cd && !p->uq && !p->dead && !(p->st == ST_SIT && p->sit_sleep)) { say(p, who_orig(p->who) == WHO_CICI ? FT_RUB[rand() % 4] : CT_RUB[rand() % 3], 60); g_ft.cd = g_tick + 6 * TPS; } } return 1;
}
static void tail_tick(Pet *p)
{
    static int was[WHO_COUNT]; if (!has_tail(p)) { g_fts[p->who].on = 0; return; }
    double rx, ry, ux, uy, S = p->s, dt = FRAME_DT / 2, seg = 6.3 * S; int fi; if (dt <= 0) return; int cat = g_ft.cat; if (was[p->who] != cat) { was[p->who] = cat; g_ft.on = 0; }
    if (cat && (!g_ft.on || g_ft.s != p->s || g_ft.set != p->set)) { ft_measure(p); p->gen++; } ft_root(p, &rx, &ry, &ux, &uy, &fi); double back = fi ? -1 : 1;
    if (!g_ft.on || g_ft.s != p->s) { uint32_t fur = g_ft.fur; double e = g_ft.e; memset(&g_ft, 0, sizeof g_ft); g_ft.cat = cat; g_ft.fur = fur; g_ft.e = e; g_ft.set = p->set; g_ft.upw = 1; g_ft.on = 1; g_ft.s = p->s; for (int i = 0; i <= FT_N; i++) { g_ft.x[i] = g_ft.ox[i] = rx + back * i * seg * 0.7; g_ft.y[i] = g_ft.oy[i] = ry + i * seg * 0.5; } g_ft.rx = rx; g_ft.ry = ry; }
    double jx = rx - g_ft.rx, jy = ry - g_ft.ry; if (hypot(jx, jy) > 200 * S) for (int i = 0; i <= FT_N; i++) { g_ft.x[i] += jx; g_ft.ox[i] += jx; g_ft.y[i] += jy; g_ft.oy[i] += jy; }      /* (put somewhere else) */
    /* what she feels like */
    int limp = p->dead || (p->rb_on && p->st != ST_DRAG) || p->cut, sleep = p->st == ST_SIT && p->sit_sleep, sit = p->st == ST_SIT || p->frame == F_SIT, scared = !p->dead && (p->fright > 0 || p->frame == F_SURPRISED || g_tick < g_ft.touch), happy = p->st == ST_PET || p->st == ST_HUG || p->frame == F_PET0 || p->frame == F_PET1;
    if (--g_ft.rest <= 0) { g_ft.rest = rnd(150, 420); if (!limp && !sleep) g_ft.wag = rnd(60, 170); } if (g_ft.wag > 0) g_ft.wag--;
    double want = p->dead ? 0 : happy ? 26 : p->st == ST_DRAG ? 20 : p->b_life > 0 ? 15 : p->st == ST_WALK ? 11 : g_ft.wag > 0 ? 17 : sleep ? 2 : 0, speed = happy ? 17 : p->st == ST_DRAG ? 13 : sleep ? 1.6 : 9;
    g_ft.amp += (want - g_ft.amp) * 0.06; if (g_ft.amp < 0.4 && want == 0) g_ft.amp = 0; g_ft.ph += speed * FRAME_DT; g_ft.puff += ((scared ? 1 : 0) - g_ft.puff) * (scared ? 0.35 : 0.04); if (g_ft.puff < 0.01) g_ft.puff = 0;
    double grip = limp ? 0.004 : sleep ? 0.04 : 0.07, air = limp ? 0.985 : 0.69,      /* (less, and every joint makes the shaking of the one before it bigger) */
         fl = ground_y(p);
    int cx, cy; pointer_pos(&cx, &cy); if (!p->dragging) g_ft.held = 0;
    double tip = 0; if (cat) {                          /* a springy cat tail with moods */
        double vx = clampd(jx / FRAME_DT / S, -2500, 2500), vy = clampd(jy / FRAME_DT / S, -2500, 2500), nx = g_ft.vx + (vx - g_ft.vx) * 0.35, ny = g_ft.vy + (vy - g_ft.vy) * 0.35, ab = (nx - g_ft.vx) / FRAME_DT * back, ay = (ny - g_ft.vy) / FRAME_DT; g_ft.vx = nx; g_ft.vy = ny;
        if (!limp) { g_ft.bv += (clampd(-ab - ay * 0.8, -9000, 9000) * 0.034 - 190 * g_ft.b - 5.5 * g_ft.bv) * FRAME_DT; g_ft.b = clampd(g_ft.b + g_ft.bv * FRAME_DT, -1.1, 1.1); } else g_ft.b = g_ft.bv = 0;
        int nigh = !limp && hypot(cx - rx, cy - ry) < 130 * S; if (nigh && !g_ft.nigh && !sleep) { g_ft.tw = 26; g_ft.upw = 1; } g_ft.nigh = nigh;      /* somebody comes: up it goes */
        if (rand() % 300 == 0 && !limp) g_ft.upw = rand() % 3 != 0; if (happy || p->st == ST_WALK) g_ft.upw = 1; g_ft.up += (g_ft.upw - g_ft.up) * 0.05;
        if (g_ft.tw > 0) g_ft.tw--; else if (!limp && rand() % 170 == 0) g_ft.tw = rand() % 3 ? 13 : 26; if (g_ft.tw > 0) tip = 48 * sin(g_ft.tw * M_PI / 6.5);
        if (p->st == ST_DRAG || g_ft.held) { want = 30; speed = 12; } g_ft.amp += (want * 1.15 - g_ft.amp) * 0.05; if (fabs(g_ft.upw - g_ft.up) < 0.02) g_ft.up = g_ft.upw; if (fabs(g_ft.b) < 0.004 && fabs(g_ft.bv) < 0.04) g_ft.b = g_ft.bv = 0; grip = limp ? grip : sleep ? 0.04 : 0.085;
    }
    for (int sub = 0; sub < 2; sub++) {
        double q = (sub + 1) * 0.5, X = g_ft.rx + jx * q, Y = g_ft.ry + jy * q; if (hypot(jx, jy) > 200 * S) { X = rx; Y = ry; }
        g_ft.x[0] = g_ft.ox[0] = X; g_ft.y[0] = g_ft.oy[0] = Y;
        for (int i = 1; i <= FT_N; i++) {
            double vx = (g_ft.x[i] - g_ft.ox[i]) * air, vy = (g_ft.y[i] - g_ft.oy[i]) * air, vm = 26 * S, v = hypot(vx, vy); if (v > vm) { vx *= vm / v; vy *= vm / v; }
            g_ft.ox[i] = g_ft.x[i]; g_ft.oy[i] = g_ft.y[i]; g_ft.x[i] += vx; g_ft.y[i] += vy + (limp ? 1500 : 260) * S * dt * dt;      /* (well, she carries most of its weight) */
            /* where she would like it: "back" and "down" as her body has them */
            double a = sit ? (i < 4 ? 14 : i < 7 ? -8 : -34) : FT_REST[i - 1]; if (sleep) a = 8 - i * 2; if (g_ft.puff > 0) a -= g_ft.puff * (30 + 6 * i); if (cat) { int q = i - 1; double z = clampd(g_ft.puff, 0, 1); a = sit ? (sleep ? 12 - i * 2 : i < 5 ? 14 : i < 7 ? -6 : -34) : FT_LOW[q] + (FT_UP[q] - FT_LOW[q]) * g_ft.up; a += (FT_BRUSH[q] - a) * z; a += g_ft.b * 62 * i / FT_N; if (i > 5) a += tip * (i - 5) / 4; }
            a += g_ft.amp * sin(g_ft.ph - i * 0.55) * (0.35 + 0.9 * i / FT_N); a *= M_PI / 180;
            double bx = -uy * back, by = ux * back, tx = g_ft.x[i - 1] + (bx * cos(a) - ux * sin(a)) * seg, ty = g_ft.y[i - 1] + (by * cos(a) - uy * sin(a)) * seg, k = grip * (1.25 - 0.6 * i / FT_N);
            g_ft.x[i] += (tx - g_ft.x[i]) * k; g_ft.y[i] += (ty - g_ft.y[i]) * k;
            if (!p->pressed && !p->dragging) { double dx = g_ft.x[i] - cx, dy = g_ft.y[i] - cy, d = hypot(dx, dy), r = (ft_wide((double)i / FT_N) * 0.7 + 3) * S; if (d < r && d > 0.01) { double m = (r - d) * 0.12; g_ft.x[i] += dx / d * m; g_ft.y[i] += dy / d * m; } }
            if (g_ft.held && i <= g_ft.held) { double w = (double)i / g_ft.held; g_ft.x[i] += (X + (cx - X) * w - g_ft.x[i]) * 0.5; g_ft.y[i] += (Y + (cy - Y) * w - g_ft.y[i]) * 0.5; }
            /* one after another: as long as it is, and no sharp kinks */
            double dx = g_ft.x[i] - g_ft.x[i - 1], dy = g_ft.y[i] - g_ft.y[i - 1], d = hypot(dx, dy), L = seg; if (d < 1e-6) { dx = back; dy = 0; d = 1; } if (g_ft.held && i <= g_ft.held) L = clampd(hypot(cx - X, cy - Y) / g_ft.held, seg * 0.6, seg * 1.35);
            double px = i > 1 ? g_ft.x[i - 1] - g_ft.x[i - 2] : bx * 0.8 - ux * 0.6, py = i > 1 ? g_ft.y[i - 1] - g_ft.y[i - 2] : by * 0.8 - uy * 0.6, th = wrap_pi(atan2(dy, dx) - atan2(py, px)), lim = i == 1 ? 1.5 : 0.62;
            if (fabs(th) > lim) { double na = atan2(py, px) + (th < 0 ? -lim : lim); dx = cos(na); dy = sin(na); d = 1; }
            double ex = g_ft.x[i], ey = g_ft.y[i], keep = limp ? 0 : 0.85; g_ft.x[i] = g_ft.x[i - 1] + dx / d * L; g_ft.y[i] = g_ft.y[i - 1] + dy / d * L; g_ft.ox[i] += (g_ft.x[i] - ex) * keep; g_ft.oy[i] += (g_ft.y[i] - ey) * keep;      /* (what only keeps it together gives it no speed: that made it tremble) */
            double low = fl - ft_wide((double)i / FT_N) * 0.72 * S; if (g_ft.y[i] > low && Y < fl) { double h = low - g_ft.y[i - 1], side = g_ft.x[i] < g_ft.x[i - 1] ? -1 : 1; if (fabs(h) < L) { g_ft.y[i] = low; g_ft.x[i] = g_ft.x[i - 1] + side * sqrt(L * L - h * h); } g_ft.oy[i] = g_ft.y[i]; g_ft.ox[i] += (g_ft.x[i] - g_ft.ox[i]) * 0.25; }      /* it lies on the floor */
        }
    }
    g_ft.rx = rx; g_ft.ry = ry; g_ft.fi = fi;
    unsigned key = (unsigned)lround(g_ft.puff * 16); for (int i = 2; i <= FT_N; i++) key = key * 31u + (unsigned)(int)lround((g_ft.x[i] - rx) * 1.6) * 7u + (unsigned)(int)lround((g_ft.y[i] - ry) * 1.6); if (key != g_ft.shown) { g_ft.shown = key; p->gen++; }
}
/* behind whatever is in the picture. The root is at (x0, y0) there, and the picture is turned by ang against the world. note: what does not fit is reported (out_of) */
static void tail_draw(Pet *p, uint32_t *dst, int W, int H, const int clip[4], double x0, double y0, double ang, int note)
{
    enum { M = 36 }; double px[M + 1], py[M + 1], S = p->s, c = cos(ang), sn = sin(ang), nx[FT_N + 1], ny[FT_N + 1], len = 6.3 * S * FT_N, ol = 1.35 * S, fat = 1 + (g_ft.cat ? 1.15 : 0.32) * g_ft.puff; int cat = g_ft.cat; double lum = ((g_ft.fur >> 16 & 255) * 3 + (g_ft.fur >> 8 & 255) * 6 + (g_ft.fur & 255)) / 10.0; uint32_t line = cat ? ear_mix(g_ft.fur, 0xff0c0a10u, lum > 60 ? 0.84 : 0.7) : 0xff0b0a0cu, light = ear_mix(g_ft.fur, 0xffffffffu, lum > 60 ? 0.24 : 0.19), dark = ear_mix(g_ft.fur, 0xff1a1024u, 0.32); if (ol < 0.9) ol = 0.9;
    for (int i = 0; i <= FT_N; i++) { double dx = g_ft.x[i] - g_ft.x[0], dy = g_ft.y[i] - g_ft.y[0]; nx[i] = x0 + dx * c - dy * sn; ny[i] = y0 + dx * sn + dy * c; }
    double mnx = 1e9, mny = 1e9, mxx = -1e9, mxy = -1e9, fatq[M + 1];
    for (int k = 0; k <= M; k++) {                      /* a smooth line through the joints */
        double f = (double)k / M * FT_N; int i = (int)f; if (i >= FT_N) i = FT_N - 1; double t = f - i; int a = i > 0 ? i - 1 : 0, b = i + 2 > FT_N ? FT_N : i + 2;
        #define FT_CR(v) (0.5 * (2 * v[i] + (v[i + 1] - v[a]) * t + (2 * v[a] - 5 * v[i] + 4 * v[i + 1] - v[b]) * t * t + (3 * v[i] - v[a] - 3 * v[i + 1] + v[b]) * t * t * t))
        px[k] = FT_CR(nx); py[k] = FT_CR(ny); double fw = ft_wide((double)k / M), r = fw * fat * 1.2 * S + ol + 4; fatq[k] = fw * S * 4; mnx = fmin(mnx, px[k] - r); mxx = fmax(mxx, px[k] + r); mny = fmin(mny, py[k] - r); mxy = fmax(mxy, py[k] + r);
    }
    if (note) { out_of((int)mnx, (int)mny, W, H); out_of((int)mxx, (int)mxy, W, H); }
    int xa = (int)fmax(clip[0], mnx), xb = (int)fmin(clip[2] - 1, mxx), ya = (int)fmax(clip[1], mny), yb = (int)fmin(clip[3] - 1, mxy), left = g_ft.fi ? -1 : 1;
    for (int Y = ya; Y <= yb; Y++) for (int X = xa; X <= xb; X++) {
        uint32_t *o = &dst[(size_t)Y * W + X], D = *o; if (D >> 24 > 250) continue; double qx = X + 0.5, qy = Y + 0.5, bd = 1e18; int bi = 0;
        for (int i = 0; i <= M; i += 3) { double d = (qx - px[i]) * (qx - px[i]) + (qy - py[i]) * (qy - py[i]) - fatq[i]; if (d < bd) { bd = d; bi = i; } } if (bd > 420 * S * S * fat * fat) continue;
        for (int i = bi > 2 ? bi - 2 : 0, e = bi + 2 < M ? bi + 2 : M; i <= e; i++) { double d = (qx - px[i]) * (qx - px[i]) + (qy - py[i]) * (qy - py[i]) - fatq[i]; if (d < bd) { bd = d; bi = i; } }      /* (the thick part wins in a bend) */
        int i0 = bi > 0 ? bi - 1 : 0, i1 = bi < M ? bi + 1 : M; double tx = px[i1] - px[i0], ty = py[i1] - py[i0], tl = hypot(tx, ty); if (tl < 1e-6) continue; tx /= tl; ty /= tl;
        double al = (qx - px[bi]) * tx + (qy - py[bi]) * ty, off = (-(qx - px[bi]) * ty + (qy - py[bi]) * tx) * left, u = (double)bi / M + al / len; if (u < -0.04) continue; double uu = clampd(u, 0, 1);
        /* flicks of fur along both edges, pointing to the tip */
        double fl = uu * 5.4 + (off > 0 ? 0.45 : 0), fr = fl - floor(fl), fur = uu > 0.16 && uu < 0.86 ? (fr < 0.8 ? fr / 0.8 : (1 - fr) / 0.2) * 2.5 - 0.7 : 0, w = (ft_wide(uu) * fat + fur * (1 + g_ft.puff * (cat ? 1.6 : 0.8)) * (cat ? 0.34 : 1)) * S, d = fabs(off) - w; if (u > 1) d = hypot(fabs(off), (u - 1) * len) - 0.4 * S; else d *= uu > 0.7 ? 0.86 : 0.94;
        double body = clampd(0.5 - d, 0, 1), edge = clampd(0.5 - (d - ol), 0, 1), glow = clampd((2.4 + ol - d) / 2, 0, 1) * 0.40; if (edge <= 0 && glow <= 0.01) continue;
        double v = off / (w + 0.01), z = fabs(fmod(v * 2.3 + 7.2, 1) * 2 - 1), z2 = fabs(fmod(v * 1.6 + 5.1, 1) * 2 - 1), white = clampd((uu - (0.40 + 0.17 * z)) * len * 0.8 + 0.5, 0, 1), brown = clampd((uu - (0.80 + 0.07 * z2)) * len * 0.8 + 0.5, 0, 1);
        uint32_t org = ear_mix(0xffffca5cu, 0xffe3a63cu, clampd((v - 0.35) * 1.6, 0, 0.75)), wh = ear_mix(0xffffffffu, 0xffd3d0dcu, clampd((v - 0.30) * 1.5, 0, 0.85)), br = ear_mix(0xff7d4524u, 0xff5c3018u, clampd(v * 1.4, 0, 1));
        double st = fabs(v + 0.28 - 0.1 * sin(uu * 9)), s2 = fabs(v - 0.22 - 0.12 * sin(uu * 8 + 1)); double hair = clampd((0.75 * S - fmin(st, s2) * w) / (0.5 * S) , 0, 1) * (sin(uu * 21 + (st < s2 ? 0 : 2)) > 0.15);
        org = ear_mix(org, 0xffd9962fu, hair * 0.7); wh = ear_mix(wh, 0xffc4c0cfu, hair * 0.7); uint32_t col = ear_mix(ear_mix(org, wh, white), br, brown);
        if (cat) { col = ear_mix(g_ft.fur, v < 0 ? light : dark, clampd(fabs(v) * 1.5 - 0.35, 0, 0.9)); double ring = clampd((sin(uu * 26 + v * v * 1.4) - 0.45) * 2, 0, 1) * clampd((uu - 0.25) * 6, 0, 1); col = ear_mix(col, dark, ring * 0.45); col = ear_mix(col, light, hair * 0.5); }      /* faint rings */
        col = ear_mix(col, line, 1 - body);
        double A = edge, g = glow * (1 - A); uint32_t t = (uint32_t)((A + g) * 255 + 0.5) << 24; static const int GL[3] = { 206, 222, 236 }; for (int k = 0; k < 24; k += 8) { double q = (col >> k & 255) * A + GL[k / 8] * g; t |= (uint32_t)(q + 0.5) << k; }
        if (t >> 24 > 255) t = 0xffffffffu; *o = D >> 24 < 118 ? (A > 0.02 ? ft_over(t, D) : ft_over(D, t)) : ft_over(D, t);      /* (the pale glow of the body does not lie on the tail) */
    }
}
