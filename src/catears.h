/* Cat ears that are alive: drawn in the wearer's own hair colour, with fluff inside, and each one is a springy flap on the head. It lags behind when
 * the head moves, overshoots, flops over when the head hangs down, folds back when falling, and twitches now and then. Included by core.h. */
typedef struct { double bend, bv, tip, tv, len, lv; int twitch; } Ear;      /* bend: at the root, tip: how much more towards the tip (both to the right of the head's own up), len: stretched */
static struct { int on, set, shown; double s, hx, hy, vx, vy, up, spin, lx, ly, top[2]; uint32_t fur; Ear e[2]; float ux, uy; } g_ears[WHO_COUNT];
static void head_center(Pet *p, double *hx, double *hy);

/* the colour of the hair (what there is most of on top of the head, outlines left out), and how high it goes where the ears are */
static void ears_measure(Pet *p)
{
    const FrameSet *fs = FS(p); const uint32_t *im = p->frm[1][F_STAND]; double k = 0.1 * p->s, cx = fs->joint[1][F_STAND][J_H][0] * k, cy = fs->joint[1][F_STAND][J_H][1] * k, r = fs->acc_r10 * k, mid = head_top(p, 0) * k;
    int w = p->who; g_ears[w].fur = 0xff3a3a44u; g_ears[w].top[0] = g_ears[w].top[1] = mid; if (!im) return;
    static int cnt[512]; static unsigned sum[512][3]; memset(cnt, 0, sizeof cnt); memset(sum, 0, sizeof sum);
    for (int y = (int)(cy - mid); y < cy - mid * 0.45; y++) for (int x = (int)(cx - 0.75 * r); x < cx + 0.75 * r; x++) {
        if (x < 0 || y < 0 || x >= p->fw || y >= p->fh) continue; uint32_t c = im[(size_t)y * p->fw + x]; if (c >> 24 < 250) continue;
        int R = c >> 16 & 255, G = c >> 8 & 255, B = c & 255, q = R >> 5 << 6 | G >> 5 << 3 | B >> 5; cnt[q]++; sum[q][0] += R; sum[q][1] += G; sum[q][2] += B;
    }
    int best = -1, all = 0; for (int q = 0; q < 512; q++) all += cnt[q];
    for (int q = 1; q < 512; q++) if (best < 0 || cnt[q] > cnt[best]) best = q;       /* (0: outlines, and hair that is as black as they are) */
    if (cnt[best] * 5 < all) best = 0;
    if (cnt[best]) g_ears[w].fur = 0xff000000u | sum[best][0] / cnt[best] << 16 | sum[best][1] / cnt[best] << 8 | sum[best][2] / cnt[best];
    for (int e = 0; e < 2; e++) {
        double low = 1e9; for (int j = -2; j <= 2; j++) { int x = (int)(cx + ((e ? 0.56 : -0.56) + j * 0.07) * r), y = 0; if (x < 0 || x >= p->fw) continue; while (y < cy && im[(size_t)y * p->fw + x] >> 24 < 200) y++; if (cy - y < low) low = cy - y; }
        g_ears[w].top[e] = clampd(low, 0.55 * r, mid);
    }
}
static double ear_noise(int i) { double v = sin(i * 12.9898) * 43758.5453; return v - floor(v); }
static uint32_t ear_mix(uint32_t a, uint32_t b, double t) { uint32_t o = 0xff000000u; for (int k = 0; k < 24; k += 8) o |= (uint32_t)((a >> k & 255) * (1 - t) + (b >> k & 255) * t + 0.5) << k; return o; }
/* one of them: the middle line starts at (x, y), and bends on its way to the tip. side -1 left, 1 right (of the picture) */
static void ear_draw(uint32_t *dst, int W, int H, int stride, double x, double y, double ux, double uy, double r, int side, const Ear *e, uint32_t fur, int fox)   /* fox: Cici's own, tall, brown tips, white inside */
{
    enum { N = 22 }; double px[N + 1], py[N + 1], L = r * (fox ? 2.15 : 1.32) * e->len, w0 = r * (fox ? 0.54 : 0.52) / sqrt(e->len), ol = r * 0.085, base = atan2(ux, -uy) + side * (fox ? (side < 0 ? 0.14 : 0.52) : 0.20); if (ol < 0.9) ol = 0.9;
    double lum = ((fur >> 16 & 255) * 3 + (fur >> 8 & 255) * 6 + (fur & 255)) / 10.0; uint32_t line = ear_mix(fur, 0xff0c0a10u, lum > 60 ? 0.84 : 0.7), light = ear_mix(fur, 0xffffffffu, lum > 60 ? 0.22 : 0.17), dark = ear_mix(fur, 0xff1a1024u, 0.34), tuft = ear_mix(fur, 0xfffff4f2u, 0.72);
    px[0] = x; py[0] = y; double mnx = x, mxx = x, mny = y, mxy = y;
    for (int i = 1; i <= N; i++) { double u = (i - 0.5) / N, a = base + e->bend * (0.35 + 0.65 * u) + e->tip * u * u - side * 0.10 * u; px[i] = px[i - 1] + sin(a) * L / N; py[i] = py[i - 1] - cos(a) * L / N; mnx = fmin(mnx, px[i]); mxx = fmax(mxx, px[i]); mny = fmin(mny, py[i]); mxy = fmax(mxy, py[i]); }
    double pad = w0 + ol + 4; int x0 = (int)fmax(0, mnx - pad), x1 = (int)fmin(W - 1, mxx + pad), y0 = (int)fmax(0, mny - pad), y1 = (int)fmin(H - 1, mxy + pad);
    for (int Y = y0; Y <= y1; Y++) for (int X = x0; X <= x1; X++) {
        double qx = X + 0.5, qy = Y + 0.5, bd = 1e18, u = 0, off = 0; int bi = 0;
        for (int i = 0; i <= N; i++) { double d = (qx - px[i]) * (qx - px[i]) + (qy - py[i]) * (qy - py[i]); if (d < bd) { bd = d; bi = i; } }
        int i0 = bi > 0 ? bi - 1 : 0, i1 = bi < N ? bi + 1 : N; double tx = px[i1] - px[i0], ty = py[i1] - py[i0], tl = hypot(tx, ty); if (tl < 1e-6) continue; tx /= tl; ty /= tl;
        double al = (qx - px[bi]) * tx + (qy - py[bi]) * ty; off = -(qx - px[bi]) * ty + (qy - py[bi]) * tx; u = (double)bi / N + al / L;     /* along the ear, and to the right of it */
        if (u < -0.22) continue;
        double uu = clampd(u, 0, 1), wid = w0 * pow(1 - uu, 0.62) * (1 + 0.10 * sin(uu * M_PI)) * (0.74 + 0.26 * sin(clampd((u + 0.14) / 0.30, 0, 1) * M_PI / 2)), out = off * side > 0 ? 1.06 : 0.94, d = fabs(off) - wid * out;       /* < 0: inside */
        if (u > 1) d = hypot(fabs(off), (u - 1) * L); else d *= 0.88 - 0.24 * uu;             /* (the edge leans, so it is nearer than straight across) */
        double root = clampd((u + 0.20) / 0.17, 0, 1), body = clampd(0.5 - d, 0, 1), edge = clampd(0.5 - (d - ol), 0, 1), glow = clampd((2.6 + ol - d) / 2.2, 0, 1) * 0.36;
        if (edge <= 0 && glow <= 0) continue;
        /* fur: lighter along the outer side, darker at the root, and thin strands */
        double q = clampd(off * side / (wid + 0.01), -1, 1), st = ear_noise((int)(q * 9 + 40) + side * 50); uint32_t c = ear_mix(fur, light, clampd(q * 0.9 + 0.15 + (st - 0.5) * 0.5, 0, 1)); c = ear_mix(c, dark, clampd(0.5 - fabs(uu - 0.2) * 2.4 + (st - 0.5) * 0.2, 0, 0.3) * clampd((u - 0.02) * 7, 0, 1));
        /* the inside: pink, deeper towards the root, with an edge of tufts that grow in from the inner side */
        double iw = wid * 0.62 - r * 0.03, io = off + side * wid * 0.10, in = clampd((iw - fabs(io)) * 0.9 + 0.5, 0, 1) * clampd((u - 0.06) * r * 0.9, 0, 1) * clampd((0.86 - u) * r, 0, 1);
        if (in > 0) { uint32_t pk = fox ? 0xfffff6efu : ear_mix(0xffd9708au, 0xffffb9c4u, clampd(uu * 1.5, 0, 1)); double fl = -io * side / (iw + 0.01);      /* 1 at the inner side */
            pk = ear_mix(pk, fox ? 0xffe8c9a8u : 0xffb04e6cu, clampd((fabs(io) - iw + r * 0.10) / (r * 0.10), 0, 1) * 0.45);
            double reach = 0.10 + 0.95 * (0.5 + 0.5 * cos(uu * 24 + fl * 2.4)) * (1 - uu) * 0.9, tu = clampd((fl - (1 - reach)) * iw * 0.8 + 0.3, 0, 1) * (uu < 0.62); pk = ear_mix(pk, tuft, tu * 0.92); c = ear_mix(c, pk, in); }
        if (fox && uu > 0.60 + 0.07 * fabs(sin(q * 5.5))) c = 0xff713d20u;        /* the dark tip, jagged */
        double lineq = 1 - body; c = ear_mix(c, line, lineq * clampd((u + 0.02) * 12, 0, 1)); double A = (edge > body ? edge * clampd((u + 0.10) * 9, 0, 1) : body); if (A < body) A = body; A *= root;
        uint32_t *o = &dst[(size_t)Y * stride + X], D = *o, R = 0; double da = (D >> 24) / 255.0; if (u < 0.05) A *= 1 - (1 - da) * clampd((0.05 - u) * r * 0.6, 0, 1);      /* below the hairline only on the head itself */
        double g = glow * root * (1 - A) * (1 - da); static const int GL[3] = { 206, 222, 236 };
        for (int k = 0; k < 3; k++) { double v = (c >> 8 * k & 255) * A + (D >> 8 * k & 255) * (1 - A) + GL[k] * g; R |= (uint32_t)(v > 255 ? 255 : v + 0.5) << 8 * k; }
        double a = A + da * (1 - A) + g; unsigned ia = (unsigned)(a > 1 ? 255 : a * 255 + 0.5); for (int k = 0; k < 24; k += 8) if ((R >> k & 255) > ia) R = (R & ~(255u << k)) | ia << k;
        *o = ia << 24 | R;
    }
}
static int cat_ears(const Pet *p) { return p->acc[SLOT_HEAD] == ACC_EARS && !p->evil && !(p->cworn && p->cslot == SLOT_HEAD && p->cimg); }
static int fox_ears(const Pet *p) { return p->set == SET_CICI && !g_skin[SET_CICI] && !p->evil; }        /* Cici's own */
static int has_ears(const Pet *p) { return cat_ears(p) || fox_ears(p); }
static void ears_need(Pet *p) { int w = p->who; if (!g_ears[w].on || g_ears[w].set != p->set || g_ears[w].s != p->s) { memset(&g_ears[w], 0, sizeof g_ears[w]); g_ears[w].on = 1; g_ears[w].set = p->set; g_ears[w].s = p->s; g_ears[w].e[0].len = g_ears[w].e[1].len = 1; g_ears[w].lx = -1e9; ears_measure(p); } }
static void ears_draw(Pet *p, uint32_t *dst, int W, int H, int stride, double hx, double hy, double ux, double uy, int fi)
{
    ears_need(p); int w = p->who; double r = FS(p)->acc_r10 * 0.1 * p->s, rx = -uy, ry = ux; g_ears[w].ux = (float)ux; g_ears[w].uy = (float)uy;
    for (int k = 0; k < 2; k++) {                       /* her own first, then a worn pair */
        int fox = !k; if (fox ? !fox_ears(p) : !(cat_ears(p) && p->wear[SLOT_HEAD].px)) continue;
        for (int e = 0; e < 2; e++) {
            int side = e ? 1 : -1; double t = g_ears[w].top[fi ? e : !e] - 0.10 * r, out = (fox ? 0.74 : 0.56) * r, x = hx + rx * side * out + ux * t, y = hy + ry * side * out + uy * t;
            ear_draw(dst, W, H, stride, x, y, ux, uy, r, side, &g_ears[w].e[e], fox ? 0xffffca5cu : g_ears[w].fur, fox);
        }
    }
}
/* once per frame: the head pulls the ears along */
static void ears_tick(Pet *p)
{
    if (!has_ears(p)) { g_ears[p->who].on = 0; return; }
    ears_need(p); int w = p->who, moved = 0; double hx, hy, dt = FRAME_DT, S = 60 * p->s; if (dt <= 0) return; head_center(p, &hx, &hy);
    double up = atan2(g_ears[w].ux, -g_ears[w].uy); if (!p->limbs) up -= p->angle;       /* the picture itself is turned, too */
    double jump = hypot(hx - g_ears[w].lx, hy - g_ears[w].ly); if (g_ears[w].lx < -1e8 || jump > 220 * p->s) { g_ears[w].lx = hx; g_ears[w].ly = hy; g_ears[w].vx = g_ears[w].vy = 0; g_ears[w].up = up; }
    double vx = (hx - g_ears[w].lx) / dt, vy = (hy - g_ears[w].ly) / dt, nx = g_ears[w].vx + (vx - g_ears[w].vx) * 0.35, ny = g_ears[w].vy + (vy - g_ears[w].vy) * 0.35, ax = clampd((nx - g_ears[w].vx) / dt / S, -90, 90), ay = clampd((ny - g_ears[w].vy) / dt / S, -90, 90);
    double turn = wrap_pi(up - g_ears[w].up), sp = g_ears[w].spin + (clampd(turn / dt, -25, 25) - g_ears[w].spin) * 0.35, sa = clampd((sp - g_ears[w].spin) / dt, -220, 220);
    g_ears[w].lx = hx; g_ears[w].ly = hy; g_ears[w].vx = nx; g_ears[w].vy = ny; g_ears[w].up = up; g_ears[w].spin = sp;
    double c = cos(up), s = sin(up), side_a = ax * c + ay * s, up_a = ax * s - ay * c, side_v = (nx * c + ny * s) / S, up_v = (nx * s - ny * c) / S, g = s * 9;      /* in the head's own directions; g: hanging over */
    int scared = p->frame == F_SURPRISED || p->fright > 0;
    for (int e = 0; e < 2; e++) {
        Ear *q = &g_ears[w].e[e]; int side = e ? 1 : -1; double hz = e ? 1.06 : 0.95, K = 420 * hz, D = 6.6, rest = side * (clampd(up_v * 0.075, -0.25, 0.85) + (scared ? 0.45 : 0) + (p->st == ST_SIT && p->frame == F_SLEEP ? 0.35 : 0) + (c < 0 ? -c * 0.25 : 0) + (p->frame == F_PET0 || p->frame == F_PET1 ? 0.4 : 0));      /* rushing up or being scared: folded to the sides */
        if (q->twitch > 0) { q->twitch--; if (q->twitch % 9 == 8) q->bv += side * 9; } else if (rand() % 420 == 0 && !p->dead) q->twitch = rand() % 3 ? 9 : 18;
        double f = clampd(-side_a * 4.5 - sa * 0.3 - side_v * 2.2, -330, 330) + g * 7; q->bv += (f - K * (q->bend - rest) * (1 + 1.6 * q->bend * q->bend) - D * q->bv) * dt; q->bend = clampd(q->bend + q->bv * dt, -1.25, 1.25);
        q->tv += ((q->bend - rest) * 260 + f * 0.8 - 440 * hz * q->tip * (1 + q->tip * q->tip) - 9 * q->tv - q->bv * 9) * dt; q->tip = clampd(q->tip + q->tv * dt, -1.5, 1.5);
        q->lv += (-up_a * 2.0 - 520 * (q->len - 1) * (1 + 14 * (q->len - 1) * (q->len - 1)) - 6.5 * q->lv) * dt; q->len = clampd(q->len + q->lv * dt, 0.72, 1.32);
        moved = moved * 31 + (int)lround(q->bend * 45) + 97 * (int)lround(q->tip * 40) + 9973 * (int)lround(q->len * 60);
    }
    if (moved != g_ears[w].shown) { g_ears[w].shown = moved; p->gen++; }
}
