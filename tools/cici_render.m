/* cici_render: draws Cici from the owner's picture: a cardboard box head with lashes and flaps, tall tufted fox ears, a big black
   off-the-shoulder sweater over cream fur, long dark socks. Her huge fox tail moves by itself: src/foxtail.h draws it.
   Same skeleton, poses and output as the other tools/_render.m files; writes src/cici_data.h.
     sh tools/render.sh cici   (Linux or Mac) */
#import <Cocoa/Cocoa.h>

#define GW 120
#define GH 150
#define SS 2
#define PW_ (GW * SS)
#define PH_ (GH * SS)
#define FCOUNT 26
enum { F_STAND, F_STAND_BLINK, F_IDLE2, F_WALK0, F_WALK1, F_WALK2, F_WALK3, F_WALK4, F_WALK5, F_SIT, F_SIT_BLINK, F_SLEEP, F_FALL0, F_FALL1,
       F_POP, F_LAND, F_DANGLE0, F_DANGLE1, F_DANGLE2, F_DANGLE3, F_DANGLE4, F_WAVE0, F_WAVE1, F_SURPRISED, F_PET0, F_PET1 };
enum { P_TORSO, P_HEAD, P_ARMF, P_ARMN, P_LEGF, P_LEGN, P_COUNT };
enum { J_H, J_N, J_P, J_EF, J_WF, J_EN, J_WN, J_KF, J_AF, J_KN, J_AN, J_COUNT };
typedef struct { double x, y; } V;
#define D2R(a) ((a) * M_PI / 180.0)

/* ---------------------------------------------------------------- palette */
#define C_OUT   0x0b0a0c
#define C_BOX   0xce8c5a
#define C_BOX2  0xb0713f
#define C_BOX3  0xe0a678
#define C_ORG   0xffca5c
#define C_ORG2  0xe3a63c
#define C_BRN   0x713d20
#define C_CREAM 0xffe9d8
#define C_FUR   0xffffff
#define C_KNIT  0x2f2f31
#define C_KNIT2 0x222123
#define C_KNIT3 0x4b4b50
#define C_SOCK  0x292936
#define C_SOCK2 0x1d1d28
#define C_SOCK3 0x444a5c
#define C_PAW   0x6f3b20
static const double OL = 1.0;

static CGContextRef C;
static int ONLY = -1, FLIP;            /* FLIP: this picture is mirrored afterwards, so lettering is drawn backwards */
static void fillc(uint32_t c) { CGContextSetRGBFillColor(C, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, 1); }
static void strokec(uint32_t c) { CGContextSetRGBStrokeColor(C, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, 1); }
static void path_poly(const V *p, int n) { CGContextBeginPath(C); CGContextMoveToPoint(C, p[0].x, p[0].y); for (int i = 1; i < n; i++) CGContextAddLineToPoint(C, p[i].x, p[i].y); CGContextClosePath(C); }
static void poly(const V *p, int n, uint32_t col, double ol)       /* outlined polygon */
{
    path_poly(p, n); CGContextSetLineJoin(C, kCGLineJoinRound); CGContextSetLineWidth(C, 2 * ol); strokec(C_OUT); fillc(C_OUT); CGContextDrawPath(C, kCGPathFillStroke);
    path_poly(p, n); fillc(col); CGContextFillPath(C);
}
static void line(V a, V b, double w, uint32_t col)
{
    CGContextBeginPath(C); CGContextMoveToPoint(C, a.x, a.y); CGContextAddLineToPoint(C, b.x, b.y);
    CGContextSetLineCap(C, kCGLineCapRound); CGContextSetLineWidth(C, w); strokec(col); CGContextStrokePath(C);
}
static void capsule(V a, V b, double w, uint32_t col) { line(a, b, w + 2 * OL, C_OUT); line(a, b, w, col); }
static void circle(V c, double r, uint32_t col)
{
    CGContextBeginPath(C); CGContextAddArc(C, c.x, c.y, r + OL, 0, 2 * M_PI, 0); fillc(C_OUT); CGContextFillPath(C);
    CGContextBeginPath(C); CGContextAddArc(C, c.x, c.y, r, 0, 2 * M_PI, 0); fillc(col); CGContextFillPath(C);
}
static V vadd(V a, V b, double k) { V r = { a.x + b.x * k, a.y + b.y * k }; return r; }
static V dirv(double a) { V r = { -sin(a), cos(a) }; return r; }      /* from straight down, positive = toward the front (left) */

/* ---------------------------------------------------------------- poses */
typedef struct {
    V hip; double lean, htilt, hdy; int expr;
    double arm[2][2];                    /* far, near: upper arm and forearm angles from straight down */
    int leg_ik[2]; V ank[2]; double th[2], sh[2], foot[2];
    double rot, pivy; int heart, wave;
} Pose;
static int sitting(const Pose *P) { return !P->leg_ik[0] && P->th[0] > 1.3; }
typedef struct { V neck, sh[2], el[2], wr[2], glove[2], hipj[2], knee[2], ank[2], hc; double hang; V axis, perp; } Skel;
static const double TORSO = 33, UARM = 15, FARM = 13, THIGH = 21.6, SHIN = 21.6, HK = 1.0;

static void ik(V hip, V t, V *knee)
{
    double dx = t.x - hip.x, dy = t.y - hip.y, d = hypot(dx, dy), mx = THIGH + SHIN - 0.3;
    if (d > mx) { dx *= mx / d; dy *= mx / d; d = mx; }
    double a = (THIGH * THIGH - SHIN * SHIN + d * d) / (2 * d), h = sqrt(fmax(0, THIGH * THIGH - a * a));
    V m = { hip.x + dx / d * a, hip.y + dy / d * a }, k1 = { m.x - dy / d * h, m.y + dx / d * h }, k2 = { m.x + dy / d * h, m.y - dx / d * h };
    *knee = k1.x < k2.x ? k1 : k2;                                   /* knee points to the front (left) */
}
static void skel(const Pose *p, Skel *s)
{
    double c = cos(p->lean), sn = sin(p->lean);
    s->axis = (V){ -sn, -c }; s->perp = (V){ c, -sn };
    s->neck = vadd(p->hip, s->axis, TORSO);
    V base = vadd(s->neck, s->axis, -7);
    s->sh[0] = vadd(base, s->perp, -12.6); s->sh[1] = vadd(base, s->perp, 13.4);
    for (int i = 0; i < 2; i++) {
        s->el[i] = vadd(s->sh[i], dirv(p->arm[i][0]), UARM);
        s->wr[i] = vadd(s->el[i], dirv(p->arm[i][1]), FARM);
        s->glove[i] = vadd(s->wr[i], dirv(p->arm[i][1]), 4.5);
    }
    s->hipj[0] = vadd(p->hip, s->perp, -6.2); s->hipj[1] = vadd(p->hip, s->perp, 6.6);
    for (int i = 0; i < 2; i++) {
        if (p->leg_ik[i]) { ik(s->hipj[i], p->ank[i], &s->knee[i]); s->ank[i] = p->ank[i]; }
        else { s->knee[i] = vadd(s->hipj[i], dirv(p->th[i]), THIGH); s->ank[i] = vadd(s->knee[i], dirv(p->sh[i]), SHIN); }
    }
    s->hang = p->lean + p->htilt;
    s->hc = (V){ s->neck.x - sin(s->hang) * 17, s->neck.y - cos(s->hang) * 17 + p->hdy };
}
/* head-local (x right, y down, front = -x) -> world */
static V HL(const Skel *s, double lx, double ly) { lx *= HK; ly *= HK; double c = cos(s->hang), sn = sin(s->hang); V r = { s->hc.x + c * lx + sn * ly, s->hc.y - sn * lx + c * ly }; return r; }

/* ---------------------------------------------------------------- parts */

static CGMutablePathRef PT;
static void m(double x, double y) { PT = CGPathCreateMutable(); CGPathMoveToPoint(PT, NULL, x, y); }
static void l(double x, double y) { CGPathAddLineToPoint(PT, NULL, x, y); }
static void q(double cx, double cy, double x, double y) { CGPathAddQuadCurveToPoint(PT, NULL, cx, cy, x, y); }
static void shape(uint32_t col, double w)           /* outlined, then forgotten */
{
    CGPathCloseSubpath(PT); CGContextSetLineJoin(C, kCGLineJoinRound); CGContextSetLineWidth(C, 2 * w); strokec(C_OUT);
    CGContextAddPath(C, PT); CGContextStrokePath(C); CGContextAddPath(C, PT); fillc(col); CGContextFillPath(C); CGPathRelease(PT);
}
static void oval(double x, double y, double rx, double ry, uint32_t col, double w)
{
    CGRect r = CGRectMake(x - rx, y - ry, 2 * rx, 2 * ry);
    if (w > 0) { CGContextSetLineWidth(C, 2 * w); strokec(C_OUT); CGContextStrokeEllipseInRect(C, r); }
    fillc(col); CGContextFillEllipseInRect(C, r);
}
static void ink(double x0, double y0, double cx, double cy, double x1, double y1, double w)
{
    CGContextBeginPath(C); CGContextMoveToPoint(C, x0, y0); CGContextAddQuadCurveToPoint(C, cx, cy, x1, y1);
    CGContextSetLineCap(C, kCGLineCapRound); CGContextSetLineWidth(C, w); strokec(C_OUT); CGContextStrokePath(C);
}
static void clipped(uint32_t col) { CGContextAddPath(C, PT); fillc(col); CGContextFillPath(C); CGPathRelease(PT); }   /* no outline */
static void wave(double x0, double y0, double cx, double cy, double x1, double y1, double w, uint32_t col)
{ CGContextBeginPath(C); CGContextMoveToPoint(C, x0, y0); CGContextAddQuadCurveToPoint(C, cx, cy, x1, y1); CGContextSetLineCap(C, kCGLineCapRound); CGContextSetLineWidth(C, w); strokec(col); CGContextStrokePath(C); }
static void in_head(const Skel *s) { CGContextSaveGState(C); CGContextTranslateCTM(C, s->hc.x, s->hc.y); CGContextRotateCTM(C, -s->hang); }
static void in_body(const Pose *P) { CGContextSaveGState(C); CGContextTranslateCTM(C, P->hip.x, P->hip.y); CGContextRotateCTM(C, -P->lean); }
/* a bent limb: a then b then c, one smooth tube; outline first, then colour */
static void tube(V a, V b, V c, double w, uint32_t col, double ol)
{
    CGContextSetLineJoin(C, kCGLineJoinRound); CGContextSetLineCap(C, kCGLineCapButt);
    for (int pass = 0; pass < 2; pass++) { CGContextBeginPath(C); CGContextMoveToPoint(C, a.x, a.y); CGContextAddLineToPoint(C, b.x, b.y); CGContextAddLineToPoint(C, c.x, c.y); CGContextSetLineWidth(C, w + (pass ? 0 : 2 * ol)); strokec(pass ? col : C_OUT); CGContextStrokePath(C); }
}
static V mix(V a, V b, double t) { V r = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t }; return r; }
static void draw_head(const Pose *P, const Skel *s)
{
    if (ONLY >= 0 && ONLY != P_HEAD) return;
    in_head(s); int e = P->expr;
    /* her ears are alive: src/catears.h draws them */
    /* fluff behind the box and the two bottom flaps */
    m(13, -6); l(18.4, -4); l(16.6, -1.6); l(18, 1); l(13, 1.6); shape(C_ORG, 0.8); m(-13, -7); l(-18, -4); l(-15.6, -3); l(-17, 0); l(-13, 0); shape(C_ORG, 0.8);
    m(-13, 11.6); l(-21.6, 17.2); l(-18.2, 20.4); l(-11, 13.4); shape(C_BOX, OL); ink(-13, 13, -16, 15.6, -19.8, 18.8, 0.8);
    m(13.4, 11.6); l(21.4, 17.8); l(17.8, 20.8); l(11, 13.4); shape(C_BOX, OL); ink(13.4, 13, 16, 15.8, 19.6, 19.3, 0.8);
    /* the box */
    m(-14.6, -11.6); q(0, -13.8, 14.4, -13); q(14.8, 0, 14, 12.8); q(0, 12.8, -13.6, 12.4); q(-14, 0, -14.6, -11.6); shape(C_BOX, 1.15);
    m(11, -12.6); l(13.9, -12.5); q(14.3, 0, 13.5, 12.3); l(10.6, 12.3); q(11.4, 0, 11, -12.6); clipped(C_BOX2);
    wave(-13, -10.6, 0, -12.4, 10, -12, 1.0, C_BOX3);
    /* blush with little hatches */
    CGContextSetAlpha(C, 0.55); oval(-9.4, 5, 2.6, 1.3, 0xc9543a, 0); oval(9, 5, 2.6, 1.3, 0xc9543a, 0); CGContextSetAlpha(C, 1);
    for (int k = 0; k < 3; k++) { ink(-10.8 + k * 1.4, 5.8, -10.3 + k * 1.4, 5, -9.8 + k * 1.4, 4.2, 0.65); ink(7.4 + k * 1.4, 4.2, 7.9 + k * 1.4, 5, 8.4 + k * 1.4, 5.8, 0.65); }
    /* eyes: tall black ovals under big lashes */
    for (int k = 0; k < 2; k++) {
        double d = k ? 1 : -1, x = k ? 6.2 : -6.6;
        if (e == 4 || e == 6) { ink(x - 2.8, 0.4, x, 3.2, x + 2.8, 0.4, 1.2); ink(x + d * 2.6, 0.8, x + d * 4, 1, x + d * 5, 0.4, 0.8); }
        else if (e == 5) { ink(x - 2.8, 1.8, x, -3, x + 2.8, 1.8, 1.3); ink(x + d * 2.8, 1, x + d * 4.2, 0.4, x + d * 4.8, -0.6, 0.8); }
        else {
            double r = e == 1 ? 0.8 : 1;
            oval(x + d * 0.5, -0.4, 3, 4, C_BOX3, 0.7); oval(x - d * 0.5, 0, 1.75 * r, 3.4 * r, C_OUT, 0); oval(x - d * 0.5 - 0.5, -1.7 * r, 0.6, 0.8, 0xffffff, 0);
            ink(x - d * 2.6, -3, x + d * 1, -6.2, x + d * 3.8, -2.4, 1.35); ink(x + d * 2.6, -4, x + d * 4.4, -4.4, x + d * 5.6, -5.6, 0.85); ink(x + d * 3.6, -2.6, x + d * 5.2, -2.6, x + d * 6.4, -3.4, 0.85);
            if (e == 2 || e == 3) ink(x - d * 1.6, -7.4, x + d * 1, -7.6, x + d * 3.4, -6.4, 0.9);
        }
    }
    oval(-0.2, 3.6, 0.5, 0.5, C_OUT, 0);
    if (e == 1) oval(0, 8.4, 2, 2.6, 0x7d3a28, 0.9);
    else if (e == 2 || e == 3) ink(-2.6, 8.6, 0, 6.2, 2.6, 8.6, 1.1);
    else if (e == 4) ink(-1.8, 7.6, 0, 9, 1.8, 7.6, 1.1);
    else { m(-3, 6.2); q(0, 7.4, 3, 6.2); q(3, 11.6, 0.2, 11.6); q(-2.6, 11.6, -3, 6.2); shape(0xa84a34, 0.95); oval(0.2, 10.2, 1.5, 0.9, 0xe88a74, 0); }
    CGContextRestoreGState(C);
}
static void draw_torso(const Pose *P, const Skel *s)
{
    if (ONLY >= 0 && ONLY != P_TORSO) return;
    in_body(P); double k = sitting(P) ? 0.35 : 1;
    /* neck and chest fur, ruffled at the shoulders */
    m(-3, -39); l(3.4, -39); l(3.8, -34); l(10, -35.4); l(7.6, -32.8); l(13.4, -30.4); l(12, -22); l(-10, -26); l(-12.6, -32.6); l(-8, -33); l(-9.6, -36); l(-3.4, -34); shape(C_CREAM, OL);
    ink(-2, -37.4, -1.6, -34.6, -2.6, -33, 0.8); ink(2.2, -37.4, 1.8, -34.6, 2.6, -33, 0.8); ink(-6.4, -31.4, -2, -30.6, 0, -28.6, 0.9); ink(0.4, -28.6, 3, -30.8, 7, -30.6, 0.9);
    /* the sweater: loose, slipping off one shoulder */
    m(-12.8, -32.4); q(-4, -24.6, 13.2, -26); q(13.6, -12, 14.4, 5 * k); q(6, 10 * k, 0, 8.4 * k); q(-8, 6.4 * k, -13.4, 2.4 * k); q(-12.6, -14, -12.8, -32.4); shape(C_KNIT, OL);
    m(-12.8, -32.4); q(-4, -24.6, 13.2, -26); l(13.4, -22.4); q(-5, -20.6, -12.9, -28.4); shape(C_KNIT2, 0.75);
    m(-13.4, 2.4 * k); q(-8, 6.4 * k, 0, 8.4 * k); q(6, 10 * k, 14.4, 5 * k); l(14.2, 1.6 * k); q(6, 6 * k, 0, 4.6 * k); q(-8, 2.8 * k, -13.2, -1.4 * k); shape(C_KNIT2, 0.75);
    wave(-8, -19, -7, -12, -8.6, -5, 1.0, C_KNIT3); wave(8.4, -17, 7.4, -10, 8.8, -4, 1.0, C_KNIT3); wave(-2, -9, 0, -6, 3, -5.4, 0.9, C_KNIT3);
    CGContextRestoreGState(C);
}
static void draw_arm(const Pose *P, const Skel *s, int i)
{
    if (ONLY >= 0 && ONLY != P_ARMF + i) return;
    V f = dirv(P->arm[i][1]), q1 = { f.y, -f.x }, w = s->wr[i]; double d = i ? -1 : 1;
    V h = vadd(w, f, 4.6);
    capsule(vadd(h, q1, d * 2), vadd(vadd(h, q1, d * 3.8), f, 1.4), 2.6, C_PAW); circle(h, 3.7, C_PAW);
    line(vadd(h, q1, d * 1.6), vadd(vadd(h, q1, d * 3.6), f, 1.3), 2.4, C_PAW);
    tube(vadd(w, f, -3), vadd(w, f, 0), vadd(w, f, 2.4), 8.4, C_KNIT2, OL);                                /* cuff */
    V sh = s->sh[i], el = s->el[i], end = vadd(w, f, -1.2);
    for (int pass = 0; pass < 2; pass++) { double ww = pass ? 11 : 13; uint32_t c = pass ? (i ? C_KNIT : 0x29292b) : C_OUT; line(sh, el, ww, c); CGContextBeginPath(C); CGContextMoveToPoint(C, el.x, el.y); V e = vadd(end, f, pass ? 0 : 1); CGContextAddLineToPoint(C, e.x, e.y); CGContextSetLineCap(C, kCGLineCapButt); CGContextSetLineWidth(C, ww); strokec(c); CGContextStrokePath(C); }
    if (i) { V u = dirv(P->arm[i][0]), pu = { u.y, -u.x }; line(vadd(vadd(sh, pu, -3), u, 1), vadd(vadd(sh, pu, -3), u, 8), 1.0, C_KNIT3); }
}
static void draw_leg(const Pose *P, const Skel *s, int i)
{
    if (ONLY >= 0 && ONLY != P_LEGF + i) return;
    V a = s->hipj[i], k = s->knee[i], n = s->ank[i]; double f = P->foot[i];
    if (!P->leg_ik[i]) f = atan2(n.y - k.y, n.x - k.x) - M_PI / 2 + D2R(24);
    uint32_t c = i ? C_SOCK : C_SOCK2; V top = mix(a, k, 0.62);
    if (ONLY >= 0) { V h = { k.x - a.x, k.y - a.y }; double g = hypot(h.x, h.y); h.x /= g; h.y /= g; a = vadd(a, h, i ? 8.6 : 6.4); }     /* a loose leg is laid over the body: start it below the hem */
    V b1 = mix(a, top, 0.6), b2 = vadd(top, dirv(0), 0);
    tube(a, b1, b2, 9.4, i ? C_ORG : C_ORG2, OL);
    /* a socked foot */
    CGContextSaveGState(C); CGContextTranslateCTM(C, n.x, n.y); CGContextRotateCTM(C, f);
    m(-4.4, -4); l(4.4, -4); q(4.6, 1, 5.4, 4.6); q(0, 5.6, -8.4, 5.2); q(-9.6, 2.6, -4.4, -0.6); shape(c, OL); CGContextRestoreGState(C);
    tube(top, k, n, 9.8, c, OL);
    CGContextSaveGState(C); CGContextTranslateCTM(C, n.x, n.y); CGContextRotateCTM(C, f); m(-4, -5); l(4, -5); l(4.4, 2); l(-4.4, 2); clipped(c); CGContextRestoreGState(C);
    V d = { k.x - a.x, k.y - a.y }; double L = hypot(d.x, d.y); V p1 = { d.y / L, -d.x / L }; line(vadd(top, p1, -4.6), vadd(top, p1, 4.6), 1.1, C_OUT);
    CGContextSetAlpha(C, 0.7); line(vadd(k, p1, i ? 1 : -1), vadd(mix(k, n, 0.22), p1, i ? 1 : -1), 2.6, C_SOCK3); CGContextSetAlpha(C, 1);
}
static void draw_all(const Pose *P)
{
    Skel s; skel(P, &s);
    draw_arm(P, &s, 0); draw_leg(P, &s, 0); draw_leg(P, &s, 1); draw_torso(P, &s); draw_head(P, &s); draw_arm(P, &s, 1);
    if (P->heart && ONLY < 0) {
        V h = vadd(s.hc, (V){ 1, 0 }, 24 + 0); h.y = s.hc.y - 30 - 3 * (P->heart - 1);
        fillc(0xff3a6a);
        CGContextBeginPath(C); CGContextMoveToPoint(C, h.x, h.y + 6); CGContextAddCurveToPoint(C, h.x - 10, h.y - 1, h.x - 5, h.y - 8, h.x, h.y - 3);
        CGContextAddCurveToPoint(C, h.x + 5, h.y - 8, h.x + 10, h.y - 1, h.x, h.y + 6); fillc(0xff5a8a); CGContextFillPath(C);
    }
}
static void joints(const Pose *P, double J[J_COUNT][2])
{
    Skel s; skel(P, &s);
    V v[J_COUNT] = { s.hc, s.neck, P->hip, s.el[0], s.wr[0], s.el[1], s.wr[1], s.knee[0], s.ank[0], s.knee[1], s.ank[1] };
    double c = cos(P->rot), sn = sin(P->rot);
    for (int i = 0; i < J_COUNT; i++) {
        double dx = v[i].x - 60, dy = v[i].y - P->pivy;
        J[i][0] = 60 + dx * c - dy * sn; J[i][1] = P->pivy + dx * sn + dy * c;
    }
}

/* ---------------------------------------------------------------- pose list */
static const double ANK_Y = 140.6;      /* feet rest at the same line as the others (ground 146, shoe is 4 thick) */
static void base_stand(Pose *p)
{
    memset(p, 0, sizeof *p);
    p->hip = (V){ 60, 98.4 }; p->lean = D2R(-1.5); p->pivy = 28;
    p->arm[0][0] = D2R(9); p->arm[0][1] = D2R(11); p->arm[1][0] = D2R(-8); p->arm[1][1] = D2R(-5);
    p->leg_ik[0] = p->leg_ik[1] = 1; p->ank[0] = (V){ 52.6, ANK_Y }; p->ank[1] = (V){ 67.4, ANK_Y };
}
static void frame_pose(int f, Pose *p)
{
    base_stand(p);
    if (f == F_IDLE2) p->hip.y += 0.8;
    if (f >= F_WALK0 && f <= F_WALK5) {
        double ph = (f - F_WALK0) / 6.0, stride = 13.0;
        for (int i = 0; i < 2; i++) {
            double q = fmod(ph + (i ? 0.5 : 0.0), 1.0), base = i ? 67 : 53;
            if (q < 0.5) { double t = q / 0.5; p->ank[i] = (V){ base - stride / 2 + stride * t, ANK_Y }; p->foot[i] = 0; }
            else { double t = (q - 0.5) / 0.5; p->ank[i] = (V){ base + stride / 2 - stride * (0.5 - 0.5 * cos(M_PI * t)), ANK_Y - 5 * sin(M_PI * t) }; p->foot[i] = D2R(-18) * sin(M_PI * t); }
        }
        double sw = sin(2 * M_PI * ph);
        p->hip.y += 1.0 - 1.4 * fabs(cos(2 * M_PI * ph)); p->lean = D2R(-4);
        p->arm[0][0] = D2R(-18 * sw + 4); p->arm[0][1] = D2R(-8 * sw + 24); p->arm[1][0] = D2R(18 * sw + 2); p->arm[1][1] = D2R(18 * sw + 26);
    }
    if (f == F_SIT || f == F_SIT_BLINK || f == F_SLEEP) {
        p->hip = (V){ 72, 135.5 }; p->lean = D2R(5); p->hdy = 0.5;
        p->arm[0][0] = D2R(40); p->arm[0][1] = D2R(70); p->arm[1][0] = D2R(34); p->arm[1][1] = D2R(60);
        for (int i = 0; i < 2; i++) { p->leg_ik[i] = 0; p->th[i] = D2R(i ? 80 : 84); p->sh[i] = D2R(i ? 84 : 88); p->foot[i] = D2R(78); }
        if (f == F_SLEEP) { p->htilt = D2R(14); p->hdy = 3; p->expr = 4; p->lean = D2R(8); }
    }
    if (f == F_FALL0 || f == F_FALL1) {
        int k = f == F_FALL1; double a = k ? -1 : 1;
        p->hip = (V){ 60, 106 }; p->lean = D2R(3); p->expr = 1;
        p->arm[0][0] = D2R(-160 - 12 * a); p->arm[0][1] = D2R(-170 - 16 * a); p->arm[1][0] = D2R(-150 + 12 * a); p->arm[1][1] = D2R(-165 + 14 * a);
        for (int i = 0; i < 2; i++) { p->leg_ik[i] = 0; p->th[i] = D2R(i ? 28 - 10 * a : 46 + 10 * a); p->sh[i] = D2R(i ? -10 + 12 * a : 18 - 12 * a); p->foot[i] = D2R(i ? 40 : 20); }
    }
    if (f == F_POP) {
        p->hip = (V){ 60, 102 }; p->lean = D2R(-3); p->expr = 1;
        p->arm[0][0] = D2R(-160); p->arm[0][1] = D2R(-172); p->arm[1][0] = D2R(-130); p->arm[1][1] = D2R(-160);
        for (int i = 0; i < 2; i++) { p->leg_ik[i] = 0; p->th[i] = D2R(i ? 14 : 24); p->sh[i] = D2R(i ? -6 : 4); p->foot[i] = D2R(30); }
    }
    if (f == F_LAND) {
        p->hip = (V){ 60, 108 }; p->lean = D2R(14); p->expr = 2; p->hdy = 2;
        p->arm[0][0] = D2R(-70); p->arm[0][1] = D2R(-52); p->arm[1][0] = D2R(60); p->arm[1][1] = D2R(70);
        p->ank[0] = (V){ 50, ANK_Y }; p->ank[1] = (V){ 68, ANK_Y };
    }
    if (f >= F_DANGLE0 && f <= F_DANGLE4) {
        static const double ang[5] = { 15, 7.5, 0, -7.5, -15 };
        double a = ang[f - F_DANGLE0], k = a / 15;
        p->hip = (V){ 60, 100 }; p->lean = 0; p->expr = 3; p->rot = D2R(a); p->pivy = 28;
        p->arm[0][0] = D2R(8 + 8 * k); p->arm[0][1] = D2R(14 + 6 * k); p->arm[1][0] = D2R(2 + 8 * k); p->arm[1][1] = D2R(10 + 6 * k);
        for (int i = 0; i < 2; i++) { p->leg_ik[i] = 0; p->th[i] = D2R(-4 + 14 * k + (i ? 6 : 0)); p->sh[i] = D2R(2 + 12 * k); p->foot[i] = D2R(55); }
    }
    if (f == F_WAVE0 || f == F_WAVE1) {
        double s = f == F_WAVE0 ? 1 : -1;
        p->arm[1][0] = D2R(-150); p->arm[1][1] = D2R(-175 + 22 * s);
    }
    if (f == F_SURPRISED) {
        p->hip.y -= 1; p->expr = 1; p->lean = D2R(-6);
        p->arm[0][0] = D2R(-78); p->arm[0][1] = D2R(-92); p->arm[1][0] = D2R(70); p->arm[1][1] = D2R(80);
    }
    if (f == F_PET0 || f == F_PET1) {
        int k = f == F_PET1; p->expr = 5; p->htilt = D2R(k ? 2 : 6); p->heart = 1 + k; p->hip.y += 0.4 * k;
        p->arm[0][0] = D2R(-8); p->arm[0][1] = D2R(14); p->arm[1][0] = D2R(26); p->arm[1][1] = D2R(60);
    }
    if (f == F_STAND_BLINK || f == F_SIT_BLINK) p->expr = 6;
}

/* ---------------------------------------------------------------- output */
static uint32_t *render(const Pose *P, int only, int mirror)
{
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(NULL, PW_, PH_, 8, PW_ * 4, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(cs);
    C = c; ONLY = only; FLIP = mirror;
    CGContextSetShouldAntialias(c, true); CGContextSetAllowsAntialiasing(c, true);
    CGContextTranslateCTM(c, 0, PH_); CGContextScaleCTM(c, SS, -SS);
    if (P->rot) { CGContextTranslateCTM(c, 60, P->pivy); CGContextRotateCTM(c, P->rot); CGContextTranslateCTM(c, -60, -P->pivy); }
    draw_all(P);
    uint32_t *out = (uint32_t *)malloc((size_t)PW_ * PH_ * 4);
    memcpy(out, CGBitmapContextGetData(c), (size_t)PW_ * PH_ * 4);
    CGContextRelease(c);
    if (mirror) for (int y = 0; y < PH_; y++) for (int x = 0; x < PW_ / 2; x++) { uint32_t t = out[y * PW_ + x]; out[y * PW_ + x] = out[y * PW_ + PW_ - 1 - x]; out[y * PW_ + PW_ - 1 - x] = t; }
    return out;
}
static void halo(uint32_t *im)
{
    int n = PW_ * PH_;
    float *a = calloc(n, sizeof(float)), *b = calloc(n, sizeof(float));
    for (int i = 0; i < n; i++) a[i] = (im[i] >> 24) / 255.0f;
    for (int y = 0; y < PH_; y++) for (int x = 0; x < PW_; x++) { float m = 0; for (int d = -2; d <= 2; d++) { int xx = x + d; if (xx >= 0 && xx < PW_ && a[y * PW_ + xx] > m) m = a[y * PW_ + xx]; } b[y * PW_ + x] = m; }
    for (int y = 0; y < PH_; y++) for (int x = 0; x < PW_; x++) { float m = 0; for (int d = -2; d <= 2; d++) { int yy = y + d; if (yy >= 0 && yy < PH_ && b[yy * PW_ + x] > m) m = b[yy * PW_ + x]; } a[y * PW_ + x] = m; }
    for (int y = 0; y < PH_; y++) for (int x = 0; x < PW_; x++) {
        float sacc = 0; int k = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { int xx = x + dx, yy = y + dy; if (xx >= 0 && xx < PW_ && yy >= 0 && yy < PH_) { sacc += a[yy * PW_ + xx]; k++; } }
        float ha = sacc / k * 0.42f; uint32_t o = im[y * PW_ + x]; float ia = 1.0f - (o >> 24) / 255.0f; if (ia <= 0) continue;
        unsigned A = (o >> 24) + (unsigned)(ha * ia * 255 + 0.5f), R = ((o >> 16) & 255) + (unsigned)(236 * ha * ia + 0.5f);
        unsigned G = ((o >> 8) & 255) + (unsigned)(222 * ha * ia + 0.5f), B = (o & 255) + (unsigned)(206 * ha * ia + 0.5f);
        im[y * PW_ + x] = ((A > 255 ? 255 : A) << 24) | ((R > 255 ? 255 : R) << 16) | ((G > 255 ? 255 : G) << 8) | (B > 255 ? 255 : B);
    }
    free(a); free(b);
}
static uint32_t *W_; static int NW, CAP;
static int store(const uint32_t *im)
{
    int n = PW_ * PH_, start = NW;
    if (NW + n * 2 + 16 > CAP) { CAP = (NW + n * 2 + 16) * 2; W_ = realloc(W_, (size_t)CAP * 4); }
    int i = 0, lit = -1;
    while (i < n) {
        int j = i; while (j < n && im[j] == im[i]) j++;
        if (j - i >= 3) { lit = -1; W_[NW++] = (uint32_t)(j - i); W_[NW++] = im[i]; i = j; }
        else { if (lit < 0) { lit = NW; W_[NW++] = 0x80000000u; } for (int k = i; k < j; k++) { W_[NW++] = im[k]; W_[lit]++; } i = j; }
    }
    return start;
}
static short S10(double v) { return (short)lround(v * 10); }
#include "fit_pose.h"
int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) return 1;
        static int off[2][FCOUNT]; static short head[2][FCOUNT][2], jt[2][FCOUNT][J_COUNT][2];
        static int loff[6][P_COUNT]; static short lj[6][5][2];
        uint32_t *sheet = NULL; int cols = 13;
        if (argc > 2) sheet = calloc((size_t)PW_ * cols * PH_ * 4, 4);
        for (int fi = 0; fi < 2; fi++)
            for (int f = 0; f < FCOUNT; f++) {
                Pose P; frame_pose(f, &P); fit_pose(f, &P);
                uint32_t *im = render(&P, -1, fi); halo(im); off[fi][f] = store(im);
                if (sheet) for (int y = 0; y < PH_; y++) for (int x = 0; x < PW_; x++) { uint32_t v = im[y * PW_ + x]; if (v >> 24) sheet[(size_t)(((fi * 2 + f / cols) * PH_ + y) * PW_ * cols) + (f % cols) * PW_ + x] = v; }
                free(im);
                double J[J_COUNT][2]; joints(&P, J);
                for (int k = 0; k < J_COUNT; k++) { double x = fi ? GW - J[k][0] : J[k][0]; jt[fi][f][k][0] = S10(x); jt[fi][f][k][1] = S10(J[k][1]); }
                head[fi][f][0] = jt[fi][f][J_H][0]; head[fi][f][1] = jt[fi][f][J_H][1];
            }
        /* ragdoll parts for the falling, sitting and standing layouts */
        static const int rowpose[3] = { F_FALL0, F_SIT, F_STAND };
        for (int row = 0; row < 3; row++) for (int fi = 0; fi < 2; fi++) {
            Pose P; frame_pose(rowpose[row], &P); fit_pose(rowpose[row], &P); Skel s; skel(&P, &s);
            for (int l = 0; l < P_COUNT; l++) { uint32_t *im = render(&P, l, fi); loff[row * 2 + fi][l] = store(im); free(im); }
            V pts[5] = { s.neck, s.sh[0], s.sh[1], s.hipj[0], s.hipj[1] };
            for (int j = 0; j < 5; j++) { double x = fi ? GW - pts[j].x : pts[j].x; lj[row * 2 + fi][j][0] = S10(x); lj[row * 2 + fi][j][1] = S10(pts[j].y); }
        }
        FILE *o = fopen(argv[1], "w");
        fprintf(o, "/* generated by tools/cici_render.m: Cici's frames, ragdoll parts and joint tables (run-length words, like frames_z.c) */\n#pragma once\n");
        fprintf(o, "static const uint32_t CICI_W[%d] = {", NW);
        for (int i = 0; i < NW; i++) fprintf(o, "%s0x%x,", i % 14 ? "" : "\n", W_[i]);
        fprintf(o, "\n};\nstatic const FrameSet CICI_FS = {\n  .words = %d,\n  .off = {", NW);
        for (int fi = 0; fi < 2; fi++) { fprintf(o, "{"); for (int f = 0; f < FCOUNT; f++) fprintf(o, "%d,", off[fi][f]); fprintf(o, "},"); }
        fprintf(o, "},\n  .head = {");
        for (int fi = 0; fi < 2; fi++) { fprintf(o, "{"); for (int f = 0; f < FCOUNT; f++) fprintf(o, "{%d,%d},", head[fi][f][0], head[fi][f][1]); fprintf(o, "},"); }
        fprintf(o, "},\n  .grab_y10 = 310, .head_r10 = 150, .head_top10 = 260, .half_w = 20,\n  .joint = {");
        for (int fi = 0; fi < 2; fi++) { fprintf(o, "{"); for (int f = 0; f < FCOUNT; f++) { fprintf(o, "{"); for (int k = 0; k < J_COUNT; k++) fprintf(o, "{%d,%d},", jt[fi][f][k][0], jt[fi][f][k][1]); fprintf(o, "},"); } fprintf(o, "},"); }
        fprintf(o, "},\n  .loff = {");
        for (int r = 0; r < 6; r++) { fprintf(o, "{"); for (int l = 0; l < P_COUNT; l++) fprintf(o, "%d,", loff[r][l]); fprintf(o, "},"); }
        fprintf(o, "},\n  .ljoint = {");
        for (int r = 0; r < 6; r++) { fprintf(o, "{"); for (int j = 0; j < 5; j++) fprintf(o, "{%d,%d},", lj[r][j][0], lj[r][j][1]); fprintf(o, "},"); }
        fprintf(o, "},\n  .rigid = 0, .acc_r10 = 135, .acc_top10 = 130, .acc_eye10 = 10,\n};\n");
        fclose(o);
        fprintf(stderr, "%d words\n", NW);
        if (sheet) {
            CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
            CGContextRef c = CGBitmapContextCreate(NULL, PW_ * cols, PH_ * 4, 8, PW_ * cols * 4, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
            CGContextSetRGBFillColor(c, 0.25, 0.3, 0.4, 1); CGContextFillRect(c, CGRectMake(0, 0, PW_ * cols, PH_ * 4));
            CGDataProviderRef dp = CGDataProviderCreateWithData(NULL, sheet, (size_t)PW_ * cols * PH_ * 4 * 4, NULL);
            CGImageRef im = CGImageCreate(PW_ * cols, PH_ * 4, 8, 32, PW_ * cols * 4, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little, dp, NULL, false, kCGRenderingIntentDefault);
            CGContextDrawImage(c, CGRectMake(0, 0, PW_ * cols, PH_ * 4), im);
            CGImageRef out = CGBitmapContextCreateImage(c);
            NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:out];
            [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:@(argv[2]) atomically:YES];
        }
    }
    return 0;
}
