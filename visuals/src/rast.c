/* rast.c - polygons and analytic blobs into an indexed frame buffer.
   See rast.h for the model.  Inner loops are integer only. */
#include <math.h>
#include <string.h>
#include "rast.h"

u8  r_fb[SW * SH];
u16 r_zb[SW * SH];
u8  r_lum[256];
#ifdef ATW_DEV
long r_stat_pix, r_stat_prims;
#endif
#ifdef ATW_ITEMS
u16  r_item;
u16  r_item_buf[SW * SH];
long r_item_visits[R_NITEMS];
u8   r_item_edge[R_NITEMS];
#endif
Camera r_cam;

/* LOCAL functions are static unless profiling wants their names in the map */
#ifdef ATW_PROFILE
#define LOCAL
#else
#define LOCAL static
#endif

#define SQ_ASPECT 1.2f

/* Float to int by rounding to nearest, the same on every machine.  Under
   Watcom this is one FISTP; a C cast would call a helper that reloads the
   FPU control word each time. */
#ifdef __WATCOMC__
s32 ftoi(double x);
#pragma aux ftoi = "sub esp,4" "fistp dword ptr [esp]" "pop eax" parm [8087] value [eax];
#else
#include <math.h>
#define ftoi(x) ((s32)lrint(x))
#endif                 /* square space: y_sq = (y + 0.5) * 1.2 */

static u8  lut_tab[NMAT][NINT][512];
static u8  lut8_tab[6][NINT][512];
#ifdef ATW_ASM
u8 dith_tab[3][SH+1][SW];               /* amplitudes 16, 32, 64; tex_row reads the first by pixel index */
#else
static u8 dith_tab[3][SH+1][SW];        /* amplitudes 16, 32, 64 */
#endif
static u8  bank[SC_COUNT][BANK_K][BANK_N * BANK_N];
static u8  resp_d[SC_COUNT][256];      /* diffuse response over n.l = -1..1 */
static u8  resp_s[SC_COUNT][256];      /* specular response over n.h = 0..1 */
static u8  resp_r[SC_COUNT][256];      /* rim response over facing c = 0..1 */
u8  hmap[BANK_N * BANK_N];     /* 255*sqrt(1-rho^2) over the bank disc */
u8  circ64[72];                 /* 255*sqrt(1-v^2) over the 64 profile slots, guarded */
static s16 prof_v[64], prof_c[64];     /* v and sqrt(1-v^2) in 8.8 */
static u8  thin_cov[57][68], thin_sample[57][68], thin_have[57];   /* coverage across a thin limb, by radius */
u8  sqrt_q[4100];               /* sqrt of n in (1/4 px)^2, result in 1/4 px */
static u8  circ_tab[258];              /* 255*sqrt(1-t^2), t = i/256 */
s32 recip_tab[4096];            /* 31.5*65536/(i/16) */
u8  eqv[NMAT][32];              /* level (4.4) of ramp m with luminance j*8 */
static u8  dark_tab[9][256];           /* palette index scaled to k/8 of its level */

/* ---------------------------------------------------------------- camera */

void r_camera(V3 pos, V3 target, float roll, float focal)
{
    V3 f = vnorm(vsub(target, pos)), up = v3(0, 1, 0), r, u;
    float c, s;
    if (fabs(f.y) > 0.999f) up = v3(0, 0, -1);
    r = vnorm(vcross(f, up));
    u = vcross(r, f);
    c = (float)cos(roll); s = (float)sin(roll);
    r_cam.m.x = vadd(vscale(r, c), vscale(u, s));
    r_cam.m.y = vsub(vscale(u, c), vscale(r, s));
    r_cam.m.z = f;
    r_cam.pos = pos;
#ifdef ATW_ADAPT
    focal *= view_w / (float)SW;
#endif
    r_cam.focal = focal;
    r_cam.cx = view_w * 0.5f; r_cam.cy = view_h * 0.5f;
}
#ifndef ATW_ASM
V3 r_to_cam(V3 w) { return m3tmul(&r_cam.m, vsub(w, r_cam.pos)); }
V3 r_dir_to_cam(V3 d) { return m3tmul(&r_cam.m, d); }

#endif
/* ---------------------------------------------------------------- tables */

static float shade_d(int cls, float ndl)
{
    float w, d;
    switch (cls) {
    case SC_SKIN:  w = 0.35f; break;
    case SC_GLOSS: w = 0.15f; break;
    case SC_METAL: w = 0.05f; break;
    default:       w = 0.25f; break;
    }
    d = (ndl + w) / (1 + w);
    if (d < 0) d = 0;
    if (cls == SC_METAL) return 0.04f + 0.50f * d * d;
    if (cls == SC_GLOSS) return 0.05f + 0.62f * d;
    if (cls == SC_SKIN)  return 0.06f + 0.70f * (float)pow(d, 0.85);
    return 0.05f + 0.74f * d;
}
static float shade_s(int cls, float ndh)
{
    switch (cls) {
    case SC_SKIN:  return 0.16f * (float)pow(ndh, 18.0);
    case SC_GLOSS: return 0.50f * (float)pow(ndh, 40.0);
    case SC_METAL: return 0.75f * (float)pow(ndh, 22.0) + 0.25f * (float)pow(ndh, 4.0);
    default:       return 0.05f * (float)pow(ndh, 6.0);
    }
}
static float shade_r(int cls, float c)
{
    /* Broader grazing reflection, baked into both the blob bank and
       the cone response. No extra work in either span kernel. */
    float e = (float)pow(1 - c, 2.2);
    switch (cls) {
    case SC_SKIN:  return 0.22f * e;
    case SC_GLOSS: return 0.30f * e;
    case SC_METAL: return 0.61f * e;
    default:       return 0.27f * e;
    }
}

static int to_level(float v)
{
    int i = (int)(v * 240.0f + 0.5f);       /* 240 leaves room for dither */
    return i < 0 ? 0 : i > 240 ? 240 : i;
}

static void build_tables(void)
{
    int c, k, i, j, m, x, y;
    for (i = 0; i < 258; i++) {
        float t = i / 256.0f;
        circ_tab[i] = (u8)(t >= 1 ? 0 : 255.0f * sqrt(1 - t * t));
    }
    for (j = 0; j < BANK_N; j++)
        for (i = 0; i < BANK_N; i++) {
            float a = (i + 0.5f - BANK_N / 2) / BANK_R, b = (j + 0.5f - BANK_N / 2) / BANK_R;
            float rr = a * a + b * b;
            hmap[j * BANK_N + i] = (u8)(rr >= 1 ? 0 : 255.0f * sqrt(1 - rr));
        }
    for (i = 0; i < 64; i++) {
        float v = (i - 31.5f) / 31.5f, c = (float)sqrt(1 - v * v);
        prof_v[i] = (s16)(v * 256); prof_c[i] = (s16)(c * 256);
        circ64[i + 4] = (u8)(c * 255);
    }
    for (i = 0; i < 4; i++) { circ64[i] = circ64[4]; circ64[68 + i] = circ64[67]; }
    for (i = 0; i < 4100; i++) sqrt_q[i] = (u8)(sqrt((double)i) + 0.5);
    recip_tab[0] = 0x7fffffff / 4096;
    for (i = 1; i < 4096; i++) recip_tab[i] = (s32)(31.5f * 65536.0f * 16.0f / i);
    for (m = 0; m < NMAT; m++)
        for (i = 0; i < NINT; i++)
            for (x = 0; x < 512; x++) {
                int l = (x * i) >> 8;
                lut_tab[m][i][x] = (u8)(m * 16 + (l > 15 ? 15 : l));
                if (m < 6) lut8_tab[m][i][x] = (u8)(R_LAMP_BASE + m * 8 + (l > 15 ? 7 : l >> 1));
            }
    /* R2 low-discrepancy dither (Roberts 2018): even coverage, no visible cell */
    for (k = 0; k < 3; k++)
        for (y = 0; y < 64; y++)
            for (x = 0; x < SW; x++) {
                double d = x * 0.7548776662466927 + y * 0.5698402909980532;
                d -= floor(d);
                dith_tab[k][y][x] = (u8)(d * (16 << k));
            }
    for (k=0;k<3;k++) for(y=64;y<=SH;y++)
        memcpy(dith_tab[k][y],dith_tab[k][y&63],SW);
    for (c = 0; c < SC_COUNT; c++) {
        for (i = 0; i < 256; i++) {
            resp_d[c][i] = (u8)to_level(shade_d(c, (i - 127.5f) / 127.5f));
            resp_s[c][i] = (u8)to_level(shade_s(c, i / 255.0f));
            resp_r[c][i] = (u8)to_level(shade_r(c, i / 255.0f));
        }
        for (k = 0; k < BANK_K; k++) {
            float th = k * PI / (BANK_K - 1);
            float ls = (float)sin(th), lc = (float)cos(th);
            /* half vector between the light (0,ls,lc) and the eye (0,0,1) */
            float hl = (float)sqrt(ls * ls + (lc + 1) * (lc + 1));
            float hy = hl > 1e-4f ? ls / hl : 0, hz = hl > 1e-4f ? (lc + 1) / hl : 0;
            u8 *t = bank[c][k];
            for (j = 0; j < BANK_N; j++)
                for (i = 0; i < BANK_N; i++) {
                    float a = (i + 0.5f - BANK_N / 2) / BANK_R;
                    float b = (j + 0.5f - BANK_N / 2) / BANK_R;
                    float rr = a * a + b * b, cc, ndl, ndh, v;
                    if (rr > 1) { float q = 1 / (float)sqrt(rr); a *= q; b *= q; cc = 0; }
                    else cc = (float)sqrt(1 - rr);
                    ndl = b * ls + cc * lc;
                    ndh = b * hy + cc * hz;
                    if (ndh < 0) ndh = 0;
                    v = shade_d(c, ndl) + shade_s(c, ndh) + shade_r(c, cc);
                    t[j * BANK_N + i] = (u8)to_level(v);
                }
        }
    }
    for (k = 0; k <= 8; k++)
        for (i = 0; i < 256; i++)
            dark_tab[k][i] = (u8)((i & 0xf0) | (((i & 15) * k + 4) >> 3));
}

void r_init(void)
{
    build_tables();
    r_camera(v3(0, 2, 10), v3(0, 1, 0), 0, 300);
}

const u8 *r_lut(int mat, int in)
{
    if (in < 0) in = 0;
    if (in > 16) in = 16;
    return lut_tab[mat][in];
}
const u8 *r_lut8(int ramp, int in)
{
    return lut8_tab[ramp][in > 16 ? 16 : in];
}
const u8 *r_dither(int in)
{
    return dith_tab[in >= 12 ? 0 : in >= 6 ? 1 : 2][0];
}

void r_set_lum(const u8 *pal)
{
    int i, m, j, l;
    for (i = 0; i < 256; i++)
        r_lum[i] = (u8)((pal[i * 3] * 77 + pal[i * 3 + 1] * 150 + pal[i * 3 + 2] * 29) >> 8);
    /* Targets are increasing. Resume at the previous crossing. */
    for (m = 0; m < NMAT; m++)
        for (l = j = 0; j < 32; j++) {
            int target = j * 8 + 4;
            for (; l < 15; l++)
                if (r_lum[m * 16 + l + 1] >= target) break;
            if (l >= 15) eqv[m][j] = 240;
            else {
                int a = r_lum[m * 16 + l], b = r_lum[m * 16 + l + 1];
                int f = b > a ? (target - a) * 16 / (b - a) : 0;
                if (f < 0) f = 0;
                if (f > 15) f = 15;
                eqv[m][j] = (u8)(l * 16 + f);
            }
        }
}

/* The lamp quads are disjoint and every bulb in the locked views is
   lit. Record each visible texel+dither and destination just once.
   Replay changes the colour lookup without disturbing the depth plane. */
typedef struct {
    u8 keep_fb[SW * SH];
    u16 keep_zb[SW * SH];
    u32 hits[SW * SH], *hit_start[65];
    u8 previous[64];
} Backdrop;
static Backdrop sets[NSETS], *bg;
u32 *hit_out;
void r_select(int slot) { bg=sets+slot; }
void r_keep(void)
{
    memcpy(bg->keep_fb,r_fb,sizeof r_fb);
    memcpy(bg->keep_zb,r_zb,sizeof r_zb);
}
void r_restore(void)
{
    memcpy(r_fb,bg->keep_fb,sizeof r_fb);
    memcpy(r_zb,bg->keep_zb,sizeof r_zb);
    STAT(r_stat_pix = r_stat_prims = 0);
#ifdef ATW_ITEMS
    memset(r_item_buf, 0, sizeof r_item_buf);
#endif
}
void r_record(void) { hit_out=bg->hits; }
void r_finish(void) { hit_out=0; }
int r_lamp(int i, int state, const u8 *lut)
{
    u32 *p;
    if (hit_out) {
        bg->hit_start[i]=hit_out;
        bg->previous[i]=(u8)state;
        return 0;
    }
    if (bg->previous[i]!=state) {
        bg->previous[i]=(u8)state;
        for (p=bg->hit_start[i];p<bg->hit_start[i+1];p++)
            bg->keep_fb[*p & 65535]=lut[*p >> 16];
    }
    return 1;
}
void r_record_end(int i) { bg->hit_start[i]=hit_out; }

void r_begin(u8 clear)
{
    memset(r_fb, clear, sizeof r_fb);
    memset(r_zb, 0, sizeof r_zb);
    STAT(r_stat_pix = r_stat_prims = 0);
#ifdef ATW_ITEMS
    memset(r_item_buf, 0, sizeof r_item_buf);
#endif
}

/* Edge pixel: mix foreground into background by coverage (0..256) without
   leaving the palette.  The brighter of the two keeps its ramp; the darker
   one only contributes its luminance. */
#ifdef ATW_ASM
u8 aa_mix(u8 fg, u8 bg, int cov);
#else
LOCAL u8 aa_mix(u8 fg, u8 bg, int cov)
{
    int lf = r_lum[fg], lb = r_lum[bg], lv, m;
    if (lf >= lb) {
        m = fg >> 4;
        lv = ((fg & 15) * 16 + 8) * cov + eqv[m][lb >> 3] * (256 - cov);
    } else {
        /* a lamp behind: down its own ramp of eight toward black */
        if ((u8)(bg - R_LAMP_BASE) < 48) return (u8)((bg & 0xf8) + (((bg & 7) * (256 - cov)) >> 8));
        m = bg >> 4;
        lv = ((bg & 15) * 16 + 8) * (256 - cov) + eqv[m][lf >> 3] * cov;
    }
    lv >>= 12;
    return (u8)(m * 16 + (lv > 15 ? 15 : lv));
}

#endif

/* Soft edges want what is behind them to be there already, which is why
   blobs used to be drawn far to near - and why every hidden pixel was
   shaded in full before something nearer painted it over.  Now the blobs
   are drawn near to far, so hidden pixels fail the depth test at once, and
   each partly covered pixel is put aside instead of mixed.  When all the
   solid pixels are down the list is played backwards, far to near, and
   each edge pixel that is still in front of what lies there is mixed in. */
#ifdef ATW_ITEMS
typedef struct { u16 at, z; u8 c, cov; u16 item; } Frag;
#else
typedef struct { u16 at, z; u8 c, cov; } Frag;
#endif
#define MAXFRAG 49152                   /* dos/spans.asm knows this number and the layout */
#ifdef ATW_ASM
Frag frags[MAXFRAG];
int nfrag, deferring;
#else
static Frag frags[MAXFRAG];
static int nfrag, deferring;
#endif

void r_defer(int on) { deferring = on; }
void r_edges(void)
{
    int i;
    for (i = nfrag - 1; i >= 0; i--) {
        const Frag *f = &frags[i];
        if (f->z > r_zb[f->at]) {
            r_fb[f->at] = aa_mix(f->c, r_fb[f->at], f->cov);
            if (f->cov >= 128) r_zb[f->at] = f->z;
#ifdef ATW_ITEMS
            r_item_edge[f->item] = 1;
#endif
        }
    }
    nfrag = 0;
}
#ifndef ATW_ASM
/* a partly covered pixel of colour c, already known to pass the depth test */
static void edge(u8 *px, u16 *zx, u8 c, int cov, u32 z)
{
    if (deferring && nfrag < MAXFRAG) {
        Frag *f = &frags[nfrag++];
        f->at = (u16)(px - r_fb); f->z = (u16)z; f->c = c; f->cov = (u8)cov;
#ifdef ATW_ITEMS
        f->item = r_item;
#endif
        return;
    }
    *px = aa_mix(c, *px, cov);
    if (cov >= 128) *zx = (u16)z;
}
#endif

/* -------------------------------------------------------------- polygons */

#define MAXV 72
static float span_l[SH], span_r[SH];

/* One polygon can leave its outline behind as a hole for the polygons under
   it: the riser's top for the floor, the drum's top for the riser.  Their
   lines then skip the stretch that is certain to be covered. */
static float hole_l[SH], hole_r[SH];
static int hole_y0, hole_y1, hole_have, hole_use, hole_rec;
void r_hole(int flags)
{
    hole_use = flags & R_HOLE_USE;
    hole_rec = flags & R_HOLE_RECORD;
    if (flags & R_HOLE_FORGET) hole_have = 0;
}

LOCAL int clip_poly(const PV *in, int n, PV *out, int plane, float kx, float ky)
{
    int i, m = 0;
    float d[MAXV];
    for (i = 0; i < n; i++) {
        const PV *p = &in[i];
        switch (plane) {
        case 0:  d[i] = p->z - ZNEAR; break;
        case 1:  d[i] = p->x + p->z * kx; break;
        case 2:  d[i] = p->z * kx - p->x; break;
        case 3:  d[i] = p->y + p->z * ky; break;
        default: d[i] = p->z * ky - p->y; break;
        }
    }
    for (i = 0; i < n; i++) {
        int j = i + 1 == n ? 0 : i + 1;
        const PV *a = &in[i], *b = &in[j];
        if (d[i] >= 0) out[m++] = *a;
        if ((d[i] >= 0) != (d[j] >= 0)) {
            float t = d[i] / (d[i] - d[j]);
            PV *o = &out[m++];
            o->x = a->x + (b->x - a->x) * t; o->y = a->y + (b->y - a->y) * t;
            o->z = a->z + (b->z - a->z) * t;
            o->u = a->u + (b->u - a->u) * t; o->v = a->v + (b->v - a->v) * t;
        }
    }
    return m;
}

#ifdef ATW_ASM
/* Compare the rounded integer against the original float in ST0 and
   correct by one with SBB. Keep Watcom's single-precision argument. */
int ifloor(float);
#pragma aux ifloor = "push eax" "fstp dword ptr [esp]" "fld dword ptr [esp]" "fist dword ptr [esp]" "ficomp dword ptr [esp]" "fnstsw ax" "sahf" "pop eax" "sbb eax,0" parm [8087] value [eax];
#define iceil(x) (-ifloor(-(x)))
#else
static int iceil(float x)
{
    int i = ftoi(x);
    return x > i ? i + 1 : i;
}
/* A C cast from float to int costs a call that reloads the FPU control
   word twice.  Pixel loops' set-up does thousands a frame, so it uses
   these instead: ftoi where the nearest integer will do, ifloor where the
   edge of a pixel is at stake. */
static int ifloor(float x)
{
    int i = ftoi(x);
    return x < i ? i - 1 : i;
}

#endif
/* inner loops: depth test, texel, dither, palette */
#ifdef ATW_ASM
void span_tex(u8 *p, u16 *zp, const u8 *dr, int n, u32 z, u32 dz, s32 u, s32 du, s32 v, s32 dv,
                     const u8 *lut, const u8 *tex);
void span_sprite(u8 *p, u16 *zp, const u8 *dr, int n, u32 z, u32 dz, s32 u, s32 du, s32 v, s32 dv,
                        const u8 *lut, const u8 *tex);
#else
LOCAL void span_tex(u8 *p, u16 *zp, const u8 *dr, int n, u32 z, u32 dz, s32 u, s32 du, s32 v, s32 dv,
                     const u8 *lut, const u8 *tex)
{
    u8 *e = p + n;
    do {
        u32 zi = z >> 16;
        if (zi > *zp) {
            *zp = (u16)zi;
            *p = lut[tex[((v >> 8) & 0xff00) | ((u >> 16) & 255)] + *dr];
            OWN(p);
        }
        z += dz; u += du; v += dv; zp++; dr++;
    } while (++p < e);
}
LOCAL void span_sprite(u8 *p, u16 *zp, const u8 *dr, int n, u32 z, u32 dz, s32 u, s32 du, s32 v, s32 dv,
                        const u8 *lut, const u8 *tex)
{
    u8 *e = p + n;
    do {
        u32 zi = z >> 16;
        if (zi > *zp) {
            s32 tu = u >> 16, tv = v >> 16;
            if ((u32)tu < 64 && (u32)tv < 64) {
                int t = tex[tv * 64 + tu];
                if (t) {
                    if (hit_out) *hit_out++=((u32)(t+*dr)<<16) | (u32)(p-r_fb);
                    *zp = (u16)zi; *p = lut[t + *dr]; OWN(p);
                }
            }
        }
        z += dz; u += du; v += dv; zp++; dr++;
    } while (++p < e);
}

#endif

#ifdef ATW_ASM
/* One textured line, perspective steps and pixels together, in
   dos/spans.asm, which knows these fields by their offsets. */
struct {
    float wz, uz, vz;                  /* 1/z, u/z, v/z at the first pixel; u and v times 65536 */
    float gw, gu, gv;                  /* their steps a pixel */
    u32   z, dz;
    s32   at, n, chunk;                /* first pixel (index into r_fb), pixels, pixels a step */
    const u8 *lut, *tex;
    s32   spare;
    s32   run, u1, v1, du, dv, spare2, dzs, count;   /* its own working space */
} trow;
void tex_row(void);
#endif

void r_poly(const PV *vin, int n, int mode, const u8 *lut, const u8 *tex)
{
    PV a[MAXV], b[MAXV];
    float sx[MAXV], sy[MAXV], iz[MAXV], q0[MAXV], q1[MAXV];
    float f = r_cam.focal, kx, ky, area, best;
    float gx[3], gy[3], g0[3];           /* gradients of iz, q0, q1 */
    int i, j, y, ymin, ymax, bi, lv0;
    u32 dzc;
    const u8 *dith = dith_tab[0][0];

    if (n > MAXV - 6) return;
    kx = (view_w * 0.5f + 1) / f; ky = (view_h * 0.5f + 1) / (f * PIX_ASPECT);
    {
        /* most polygons are wholly in view or wholly out: test before clipping */
        int in = 0, out = 31;
        for (i = 0; i < n; i++) {
            const PV *p = &vin[i];
            int c = (p->z < ZNEAR) | ((p->x < -p->z * kx) << 1) | ((p->x > p->z * kx) << 2)
                  | ((p->y < -p->z * ky) << 3) | ((p->y > p->z * ky) << 4);
            in |= c; out &= c;
        }
        if (out) return;
        /* Inside a half-space stays inside under interpolation. Only
           visit planes present in the union of the vertex outcodes. */
        if (in) {
            const PV *from = vin;
            int plane;
            for (plane=0;plane<5;plane++) if (in & (1<<plane)) {
                PV *to = from == b ? a : b;
                n = clip_poly(from,n,to,plane,kx,ky);
                if (n < 3) return;
                from = to;
            }
            vin = from;
        }
    }

    for (i = 0; i < n; i++) {
        float w = 1.0f / vin[i].z;
        sx[i] = r_cam.cx + f * vin[i].x * w;
        sy[i] = r_cam.cy - f * PIX_ASPECT * vin[i].y * w;
        iz[i] = w;
        if (mode == RP_TEX || mode == RP_SPRITE) { q0[i] = vin[i].u * w; q1[i] = vin[i].v * w; }
        else { q0[i] = vin[i].u; q1[i] = 0; }
    }
    area = 0; best = 0; bi = 1;
    for (i = 1; i + 1 < n; i++) {
        float t = (sx[i] - sx[0]) * (sy[i + 1] - sy[0]) - (sx[i + 1] - sx[0]) * (sy[i] - sy[0]);
        area += t;
        if (fabs(t) > fabs(best)) { best = t; bi = i; }
    }
    if (fabs(best) < 1e-3f) return;
    {
        float x1 = sx[bi] - sx[0], y1 = sy[bi] - sy[0];
        float x2 = sx[bi + 1] - sx[0], y2 = sy[bi + 1] - sy[0], inv = 1.0f / best;
        const float *src[3];
        src[0] = iz; src[1] = q0; src[2] = q1;
        for (i = 0; i < (mode == RP_TEX || mode == RP_SPRITE ? 3 : mode == RP_GOUR ? 2 : 1); i++) {
            float d1 = src[i][bi] - src[i][0], d2 = src[i][bi + 1] - src[i][0];
            gx[i] = (d1 * y2 - d2 * y1) * inv;
            gy[i] = (d2 * x1 - d1 * x2) * inv;
            g0[i] = src[i][0] - gx[i] * sx[0] - gy[i] * sy[0];
        }
    }
    ymin = view_h; ymax = -1;
    for (i = 0; i < n; i++) {
        float x0, y0, x1, y1, dxdy, x;
        int ya, yb, right;
        j = i + 1 == n ? 0 : i + 1;
        x0 = sx[i]; y0 = sy[i]; x1 = sx[j]; y1 = sy[j];
        right = (y1 > y0) == (area > 0);
        if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
        ya = iceil(y0 - 0.5f); yb = iceil(y1 - 0.5f);
        if (ya < 0) ya = 0;
        if (yb > view_h) yb = view_h;
        if (ya >= yb) continue;
        dxdy = (x1 - x0) / (y1 - y0);
        x = x0 + (ya + 0.5f - y0) * dxdy;
        if (ya < ymin) ymin = ya;
        if (yb - 1 > ymax) ymax = yb - 1;
        if (right) for (y = ya; y < yb; y++) { span_r[y] = x; x += dxdy; }
        else       for (y = ya; y < yb; y++) { span_l[y] = x; x += dxdy; }
    }
    STAT(r_stat_prims++);
#ifdef ATW_ASM
    trow.gw = gx[0]; trow.gu = gx[1] * 65536.0f; trow.gv = gx[2] * 65536.0f;
    trow.lut = lut; trow.tex = tex;
#endif
    dzc = (u32)ftoi(gx[0] * ZSCALE * 65536.0f);
    lv0 = ftoi(vin[0].u);
    for (y = ymin; y <= ymax; y++) {
        int x0 = iceil(span_l[y] - 0.5f), x1 = iceil(span_r[y] - 0.5f), x, xr, xe;
        float fx, fy, zf;
        u32 z, dz;
        u8 *p; u16 *zp; const u8 *dr;
        if (x0 < 0) x0 = 0;
        if (x1 > view_w) x1 = view_w;
        xr = xe = 0;
        if (hole_use && hole_have && y >= hole_y0 && y <= hole_y1) {
            /* another polygon is known to cover the middle of this line */
            int h0 = iceil(hole_l[y] - 0.5f), h1 = iceil(hole_r[y] - 0.5f);
            if (h0 < x0) h0 = x0;
            if (h1 > x1) h1 = x1;
            if (h0 < h1) { xr = h1; xe = x1; x1 = h0; }
        }
        for (;;) {
            if (x0 < x1) {
            fx = x0 + 0.5f; fy = y + 0.5f;
            zf = (g0[0] + gx[0] * fx + gy[0] * fy) * ZSCALE;
            if (zf < 1) zf = 1;
            z = (u32)ftoi(zf * 32768.0f) << 1;
            dz = dzc;
            p = r_fb + y * SW; zp = r_zb + y * SW; dr = dith + (y & 63) * SW;
            STAT(r_stat_pix += x1 - x0); VISITS(x1 - x0);
            switch (mode) {
            case RP_FLAT: {
                for (x = x0; x < x1; x++, z += dz)
                    if ((z >> 16) > zp[x]) { zp[x] = (u16)(z >> 16); p[x] = lut[lv0 + dr[x]]; OWN(p + x); }
                break; }
            case RP_GOUR: {
                s32 l = ftoi((g0[1] + gx[1] * fx + gy[1] * fy) * 65536.0f);
                s32 dl = ftoi(gx[1] * 65536.0f);
                for (x = x0; x < x1; x++, z += dz, l += dl)
                    if ((z >> 16) > zp[x]) {
                        int lv = l >> 16;
                        if (lv < 0) lv = 0;
                        if (lv > 255) lv = 255;
                        zp[x] = (u16)(z >> 16); p[x] = lut[lv + dr[x]]; OWN(p + x);
                    }
                break; }
            case RP_DARKEN: {
                const u8 *dk = dark_tab[lv0];
                for (x = x0; x < x1; x++, z += dz)
                    if ((z >> 16) + 24 > zp[x] && (z >> 16) < (u32)zp[x] + 400 && p[x] < R_SET_COLOURS) p[x] = dk[p[x]];
                break; }
            default: {
                /* perspective texture: exact every 16 pixels, linear between.
                   When depth hardly changes along the line (floors seen level,
                   the lamp wall, narrow planks) one division serves the line. */
                float wz = g0[0] + gx[0] * fx + gy[0] * fy;
                float uz = g0[1] + gx[1] * fx + gy[1] * fy;
                float vz = g0[2] + gx[2] * fx + gy[2] * fy;
                float w, dwz = gx[0] * (x1 - x0);
                s32 u, v;
                int flat = (dwz < 0 ? -dwz : dwz) < wz * 0.012f, chunk = flat ? x1 - x0 : 16;
    #ifdef ATW_ASM
                if (mode == RP_TEX) {
                    trow.wz = wz; trow.uz = uz * 65536.0f; trow.vz = vz * 65536.0f;
                    trow.z = z; trow.dz = dz;
                    trow.at = y * SW + x0; trow.n = x1 - x0; trow.chunk = chunk;
                    tex_row();
                    break;
                }
    #endif
                w = 1.0f / wz;
                u = ftoi(uz * w * 65536.0f); v = ftoi(vz * w * 65536.0f);
                x = x0;
                while (x < x1) {
                    int run = x1 - x, e;
                    s32 u1, v1, du, dv;
                    if (run > chunk) run = chunk;
                    wz += gx[0] * run; uz += gx[1] * run; vz += gx[2] * run;
                    w = 1.0f / wz;
                    u1 = ftoi(uz * w * 65536.0f); v1 = ftoi(vz * w * 65536.0f);
                    if (run == 16) { du = (u1 - u) >> 4; dv = (v1 - v) >> 4; }
                    else { du = (u1 - u) / run; dv = (v1 - v) / run; }
                    e = x + run;
                    if (mode == RP_TEX) span_tex(p + x, zp + x, dr + x, run, z, dz, u, du, v, dv, lut, tex);
                    else span_sprite(p + x, zp + x, dr + x, run, z, dz, u, du, v, dv, lut, tex);
                    z += dz * (u32)run;
                    x = e;
                    u = u1; v = v1;
                }
                break; }
            }
            }
            if (xr >= xe) break;
            x0 = xr; x1 = xe; xe = 0;       /* the stretch beyond the hole */
        }
    }
    if (hole_rec) {
        /* remember where this polygon went: what lies under it may skip that */
        hole_rec = 0; hole_have = ymin <= ymax;
        hole_y0 = ymin; hole_y1 = ymax;
        for (y = ymin; y <= ymax; y++) { hole_l[y] = span_l[y]; hole_r[y] = span_r[y]; }
    }
}

/* A small textured square seen more or less face on - a lamp.  It gets one
   depth and its texture is stepped linearly, so a line of it costs two
   additions and the pixel loop, where the general polygon code spends more
   on setting a short line up than on drawing it.  v: the corners in order,
   with the texture's (0,0) (64,0) (64,64) (0,64). */
void r_sprite(const PV *v, const u8 *lut, const u8 *tex)
{
    float sx[4], sy[4], f = r_cam.focal, cx = 0, cy = 0, zc = 0, e1x, e1y, e2x, e2y, det, a, b, c, d;
    float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f, dx, dy;
    int i, y, y0, y1, x0, x1;
    u32 z;
    s32 u, vv, du, dv, dub, dvb;
    const u8 *dith = dith_tab[0][0];
    for (i = 0; i < 4; i++) {
        float w;
        if (v[i].z < ZNEAR * 2) { r_poly(v, 4, RP_SPRITE, lut, tex); return; }
        w = 1.0f / v[i].z;
        sx[i] = r_cam.cx + f * v[i].x * w; sy[i] = r_cam.cy - f * PIX_ASPECT * v[i].y * w;
        cx += sx[i]; cy += sy[i]; zc += w;
        if (sx[i] < xmin) xmin = sx[i];
        if (sx[i] > xmax) xmax = sx[i];
        if (sy[i] < ymin) ymin = sy[i];
        if (sy[i] > ymax) ymax = sy[i];
    }
    if (xmax < 0 || xmin > view_w || ymax < 0 || ymin > view_h) return;
    cx *= 0.25f; cy *= 0.25f;
    /* screen pixels to a texel, along each side of the texture */
    e1x = (sx[1] - sx[0] + sx[2] - sx[3]) / 128; e1y = (sy[1] - sy[0] + sy[2] - sy[3]) / 128;
    e2x = (sx[3] - sx[0] + sx[2] - sx[1]) / 128; e2y = (sy[3] - sy[0] + sy[2] - sy[1]) / 128;
    det = e1x * e2y - e1y * e2x;
    if (fabs(det) < 1e-6f) return;
    a = e2y / det; b = -e2x / det; c = -e1y / det; d = e1x / det;
    zc *= 0.25f * ZSCALE;
    z = (u32)ftoi(zc < 1 ? 1 : zc) << 16;
    y0 = iceil(ymin - 0.5f); y1 = iceil(ymax - 0.5f);
    x0 = iceil(xmin - 0.5f); x1 = iceil(xmax - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 > view_h) y1 = view_h;
    if (x0 < 0) x0 = 0;
    if (x1 > view_w) x1 = view_w;
    if (x0 >= x1) return;
    STAT(r_stat_prims++);
    dx = x0 + 0.5f - cx; dy = y0 + 0.5f - cy;
    u = ftoi((32 + a * dx + b * dy) * 65536.0f); vv = ftoi((32 + c * dx + d * dy) * 65536.0f);
    du = ftoi(a * 65536.0f); dv = ftoi(c * 65536.0f); dub = ftoi(b * 65536.0f); dvb = ftoi(d * 65536.0f);
    for (y = y0; y < y1; y++, u += dub, vv += dvb) {
        STAT(r_stat_pix += x1 - x0); VISITS(x1 - x0);
        span_sprite(r_fb + y * SW + x0, r_zb + y * SW + x0, dith + (y & 63) * SW + x0, x1 - x0,
                    z, 0, u, du, vv, dv, lut, tex);
    }
}

/* ----------------------------------------------------------------- blobs */

void r_shade_prepare(Shade *s)
{
    float lz = -s->light.z;                 /* toward the viewer */
    float h = (float)sqrt(s->light.x * s->light.x + s->light.y * s->light.y);
    float th;
    if (lz > 1) lz = 1;
    if (lz < -1) lz = -1;
    th = (float)acos(lz);
    s->k = ftoi(th * (BANK_K - 1) / PI);
    if (h > 1e-4f) { s->lx = s->light.x / h; s->ly = s->light.y / h; }
    else { s->lx = 0; s->ly = 1; }
}

#ifdef ATW_ASM
/* One descriptor per primitive. Indexed by dos/spans.asm in dwords. */
struct {
    s32 da, db, dta, dtb;
    u32 z;
    s32 kz, kq, alpha;
    const u8 *tex, *lut, *dither;
    u32 znear;                          /* nothing of the blob is nearer than this */
} ell;
void ellipse_row(int first,int left,int right,int end,s32 a,s32 b,s32 ta,s32 tb);
#endif

/* A screen-space ellipse given by the 2x2 map from square-space pixel
   offsets to unit disc coordinates, textured from one bank table through a
   second 2x2 map.  rm is the mean radius in pixels, alpha 0..256. */
LOCAL void blob_ellipse(float cx, float cy, const float *ti, float rm, u32 z16, s32 kz,
                         const float *tm, const u8 *tex, const Shade *sh, int alpha)
{
    float A = ti[0] * ti[0] + ti[2] * ti[2];
    float B = ti[0] * ti[1] + ti[2] * ti[3];
    float C = ti[1] * ti[1] + ti[3] * ti[3];
    float det = A * C - B * B, ko, kin, ymaxd;
    int y, y0, y1, kq;
    s32 da, db, dta, dtb;
    if (det < 1e-12f || rm < 0.05f) return;
    ko = 1 + 1 / rm; if (ko > 4) ko = 4;
    if ((cx < 0 && cx*cx*det > C*ko) ||
        (cx > view_w && (cx-view_w)*(cx-view_w)*det > C*ko)) return;
    kin = 1 - 1 / rm;
    ymaxd = (float)sqrt(A * ko / det);
    y0 = iceil((cy - ymaxd) / SQ_ASPECT - 0.5f);
    y1 = ifloor((cy + ymaxd) / SQ_ASPECT - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 >= view_h) y1 = view_h - 1;
    kq = ifloor(rm * 128.0f);
    da = ftoi(ti[0] * 16384.0f); db = ftoi(ti[2] * 16384.0f);
    dta = ftoi(tm[0] * 65536.0f); dtb = ftoi(tm[2] * 65536.0f);
#ifdef ATW_ASM
    ell.da=da; ell.db=db; ell.dta=dta; ell.dtb=dtb;
    ell.z=z16; ell.kz=kz; ell.kq=kq; ell.alpha=alpha;
    ell.tex=tex; ell.lut=sh->lut; ell.dither=sh->dith;
    ell.znear=z16+(u32)kz;
#endif
    STAT(r_stat_prims++);
    for (y = y0; y <= y1; y++) {
        float dy = (y + 0.5f) * SQ_ASPECT - cy;
        float disc = A * ko - det * dy * dy, mid, hw, hi = -1;
        int xo0, xo1, xi0, xi1;
        s32 a, b, ta, tb;
#ifndef ATW_ASM
        int x;
        u8 *p; u16 *zp; const u8 *dr;
#endif
        if (disc <= 0) continue;
        mid = cx - B * dy / A;
        hw = (float)sqrt(disc) / A;
        xo0 = iceil(mid - hw - 0.5f); xo1 = ifloor(mid + hw - 0.5f) + 1;
        if (xo0 < 0) xo0 = 0;
        if (xo1 > view_w) xo1 = view_w;
        if (xo0 >= xo1) continue;
        if (kin > 0) {
            disc = A * kin - det * dy * dy;
            if (disc > 0) hi = (float)sqrt(disc) / A;
        }
        if (hi > 0 && alpha >= 256) {
            xi0 = iceil(mid - hi - 0.5f); xi1 = ifloor(mid + hi - 0.5f) + 1;
            if (xi0 < xo0) xi0 = xo0;
            if (xi1 > xo1) xi1 = xo1;
            if (xi0 > xi1) xi0 = xi1 = xo1;
        } else xi0 = xi1 = xo1;
        {
            float px = xo0 + 0.5f - cx;
            a = ftoi((ti[0] * px + ti[1] * dy) * 16384.0f);
            b = ftoi((ti[2] * px + ti[3] * dy) * 16384.0f);
            ta = ftoi((BANK_N / 2 + tm[0] * px + tm[1] * dy) * 65536.0f);
            tb = ftoi((BANK_N / 2 + tm[2] * px + tm[3] * dy) * 65536.0f);
        }
        STAT(r_stat_pix += xo1 - xo0); VISITS(xo1 - xo0);
#ifdef ATW_ASM
        ellipse_row(y*SW+xo0,y*SW+xi0,y*SW+xi1,y*SW+xo1,a,b,ta,tb);
#else
        p = r_fb + y * SW; zp = r_zb + y * SW; dr = sh->dith + (y & 63) * SW;
        x = xo0;
        for (;;) {
            int end = x < xi0 ? xi0 : xo1;
            for (; x < end; x++, a += da, b += db, ta += dta, tb += dtb) {
                s32 rr, cov, tu, tv;
                u32 z;
                u8 c;
                if (z16 + (u32)kz <= zp[x]) continue;
                rr = (a * a + b * b) >> 12;                /* 16.16 of rho^2 */
                cov = 128 + (((65536 - rr) * kq) >> 16);
                if (cov <= 0) continue;
                if (cov > 256) cov = 256;
                cov = (cov * alpha) >> 8;
                tu = ta >> 16; tv = tb >> 16;
                if (tu < 0) tu = 0;
                if (tu > BANK_N - 1) tu = BANK_N - 1;
                if (tv < 0) tv = 0;
                if (tv > BANK_N - 1) tv = BANK_N - 1;
                z = z16 + ((hmap[tv * BANK_N + tu] * kz) >> 8);
                if (z <= zp[x]) continue;
                c = sh->lut[tex[tv * BANK_N + tu] + dr[x]];
                if (cov >= 250) { p[x] = c; zp[x] = (u16)z; OWN(p + x); }
                else edge(p + x, zp + x, c, cov, z);
            }
            if (x >= xo1) break;
            /* solid interior: depth is the surface of the blob itself */
            for (; x < xi1; x++, ta += dta, tb += dtb) {
                int ti_;
                u32 z;
                if (z16 + (u32)kz <= zp[x]) continue;      /* nothing of this blob is that near */
                ti_ = (tb >> 16) * BANK_N + (ta >> 16);
                z = z16 + ((hmap[ti_] * kz) >> 8);
                if (z > zp[x]) {
                    zp[x] = (u16)z;
                    p[x] = sh->lut[tex[ti_] + dr[x]];
                    OWN(p + x);
                }
            }
            a += da * (xi1 - xi0); b += db * (xi1 - xi0);
            xi0 = xo1;                                     /* then the right edge */
        }
#endif
    }
}

static u32 depth16(float z)
{
    float v = ZSCALE / z;
    if (v > 60000) v = 60000;
    if (v < 1) v = 1;
    return (u32)ftoi(v);
}
/* depth units gained by coming r metres nearer at depth z */
static s32 bulge16(float z, float r)
{
    float v = r * ZSCALE / (z * z);
    if (v > 5000) v = 5000;
    return ftoi(v);
}

void r_sphere(V3 c, float r, const Shade *s)
{
    float w, R, ti[4], tm[4], k;
    int alpha = 256;
    if (c.z - r < ZNEAR) return;
    w = r_cam.focal / c.z;
    R = r * w;
    if (fabs(c.x*w) > view_w*.5f+R+2 || fabs(c.y*w) > view_h*.6f+R+2) return;
    if (R < 1.0f) { alpha = (int)(R * R * 256.0f); R = 1.0f; if (alpha < 8) return; }
    ti[0] = 1 / R; ti[1] = 0; ti[2] = 0; ti[3] = 1 / R;
    k = BANK_R / R;
    /* bank coords: a' = (dx*ly + dy*lx)/R, b' = (dx*lx - dy*ly)/R */
    tm[0] = s->ly * k; tm[1] = s->lx * k;
    tm[2] = s->lx * k; tm[3] = -s->ly * k;
    blob_ellipse(r_cam.cx + c.x * w, (r_cam.cy - c.y * w * PIX_ASPECT) * SQ_ASPECT,
                 ti, R, depth16(c.z - s->zbias), bulge16(c.z, r), tm, bank[s->cls][s->k], s, alpha);
}

/* Ellipsoid: the silhouette is an ellipse and the shading is that of a
   sphere lit from the light direction carried into the ellipsoid's own
   unit-sphere space, so tilt and stretch move the highlight correctly. */
void r_ellipsoid(V3 c, V3 ax, V3 ay, V3 az, const Shade *s)
{
    float w, q00, q01, q11, tr, dt, sq, t00, t01, t11, td, R1, R2, rm;
    float ti[4], tm[4], lx, ly, lh, k;
    V3 kv, lp, e1, e2, n1, n2;
    float i00, i01, i11, l1, l2, l3;
    Shade loc;
    float rmax = vlen(ax), t;
    int alpha = 256;
    t = vlen(ay); if (t > rmax) rmax = t;
    t = vlen(az); if (t > rmax) rmax = t;
    if (c.z - rmax < ZNEAR) return;
    w = r_cam.focal / c.z;
    if (fabs(c.x*w)> view_w*.5f+2*rmax*w+4 || fabs(c.y*w)>view_h*.6f+2*rmax*w+4) return;
    /* Q = M2 M2^T, M2 = xy rows of [ax ay az] (y up), scaled to pixels */
    q00 = (ax.x * ax.x + ay.x * ay.x + az.x * az.x) * w * w;
    q01 = (ax.x * ax.y + ay.x * ay.y + az.x * az.y) * w * w;
    q11 = (ax.y * ax.y + ay.y * ay.y + az.y * az.y) * w * w;
    /* T = sqrt(Q), symmetric: (Q + sqrt(det) I) / sqrt(trace + 2 sqrt(det)) */
    dt = q00 * q11 - q01 * q01;
    if (dt < 1e-9f) return;
    sq = (float)sqrt(dt);
    tr = (float)sqrt(q00 + q11 + 2 * sq);
    t00 = (q00 + sq) / tr; t01 = q01 / tr; t11 = (q11 + sq) / tr;
    td = t00 * t11 - t01 * t01;
    R1 = (float)sqrt(q00 > q11 ? q00 : q11); R2 = sq / R1;
    rm = (float)sqrt(sq);
    if (rm < 1.0f) { alpha = (int)(rm * rm * 256.0f); if (alpha < 8) return; t00 /= rm; t01 /= rm; t11 /= rm; td /= rm * rm; rm = 1; }
    (void)R2;
    /* inverse of T: disc coords (a right, b up) from pixel offsets (y up) */
    i00 = t11 / td; i01 = -t01 / td; i11 = t00 / td;
    /* canonical frame of the unit sphere: n = n1*a + n2*b + kv*c, where
       n1,n2 = M2^+ T columns and kv spans the null space, facing the eye */
    kv = vnorm(vcross(v3(ax.x, ay.x, az.x), v3(ax.y, ay.y, az.y)));
    if (kv.x * ax.z + kv.y * ay.z + kv.z * az.z > 0) kv = vscale(kv, -1);
    /* M2^+ = M2^T Q^-1 ;  columns of M2^+ T = M2^T (Q^-1 T) = M2^T T^-1 / w */
    e1 = v3(ax.x, ay.x, az.x); e2 = v3(ax.y, ay.y, az.y);
    n1 = vscale(vadd(vscale(e1, i00), vscale(e2, i01)), w);
    n2 = vscale(vadd(vscale(e1, i01), vscale(e2, i11)), w);
    /* light in unit-sphere space: L' = M^-1 L, by Cramer on [ax ay az] */
    {
        V3 cx_ = vcross(ay, az), cy_ = vcross(az, ax), cz_ = vcross(ax, ay);
        float d = vdot(ax, cx_);
        if (fabs(d) < 1e-12f) return;
        lp = vscale(v3(vdot(cx_, s->light), vdot(cy_, s->light), vdot(cz_, s->light)), 1 / d);
        lp = vnorm(lp);
    }
    l1 = vdot(lp, n1); l2 = vdot(lp, n2); l3 = vdot(lp, kv);
    loc = *s;
    if (l3 > 1) l3 = 1;
    if (l3 < -1) l3 = -1;
    loc.k = ftoi((float)acos(l3) * (BANK_K - 1) / PI);
    lh = (float)sqrt(l1 * l1 + l2 * l2);
    if (lh > 1e-4f) { lx = l1 / lh; ly = l2 / lh; } else { lx = 0; ly = 1; }
    /* square-space pixel offsets are (dx, dy down): flip the y column */
    ti[0] = i00; ti[1] = -i01; ti[2] = i01; ti[3] = -i11;
    k = BANK_R;
    /* a' = a*ly - b*lx ; b' = a*lx + b*ly */
    tm[0] = (ti[0] * ly - ti[2] * lx) * k; tm[1] = (ti[1] * ly - ti[3] * lx) * k;
    tm[2] = (ti[0] * lx + ti[2] * ly) * k; tm[3] = (ti[1] * lx + ti[3] * ly) * k;
    blob_ellipse(r_cam.cx + c.x * w, (r_cam.cy - c.y * w * PIX_ASPECT) * SQ_ASPECT,
                 ti, rm, depth16(c.z - s->zbias), bulge16(c.z, (float)sqrt(ax.z * ax.z + ay.z * ay.z + az.z * az.z)), tm, bank[s->cls][loc.k], &loc, alpha);
}

/* Thin limbs - most limbs in most shots are a few pixels wide.  For those
   everything a pixel needs comes from one small table across the limb:
   coverage and shade by signed distance from the axis, in quarter pixels.
   Along the body the table index is linear in x, so the loop is a depth
   test and two lookups.  The rounded ends reuse the table by true distance
   from the end point; they are a handful of pixels. */
#ifndef ATW_ASM
LOCAL void thin_body(u8 *p, u16 *zp, const u8 *dr, int n, u32 zrow, u32 dz, s32 wf, s32 dwf,
                     const u8 *cov, const u8 *shade, const u8 *lut, u32 size)
{
    do {
        u32 z = zrow >> 16;
        if (z > *zp && (u32)(wf >> 16) < size) {
            s32 idx = wf >> 16, cv = cov[idx];
            if (cv) {
                u8 c = lut[shade[idx] + *dr];
                if (cv >= 250) { *p = c; *zp = (u16)z; OWN(p); }
                else edge(p, zp, c, cv, z);
            }
        }
        zrow += dz; wf += dwf; p++; zp++; dr++;
    } while (--n);
}

#endif

typedef struct {
    s32 ds, dw, Lq, sclA, sclB;
    u32 dz;
    int c4, n;
    const u8 *cov, *shade, *lut;
#ifdef ATW_ASM
    const u8 *dither;
    s32 taper,z0,zs,sfirst,wfirst;
#endif
} ThinK;

#ifdef ATW_ASM
ThinK thin;
void thin_row(int x, int xb0, int xb1, int end, int row);
#else
LOCAL void thin_ends(const ThinK *k, u8 *p, u16 *zp, const u8 *dr, int x, int x1, s32 s, s32 w, u32 zrow)
{
    s32 ds = k->ds, dw = k->dw, Lq = k->Lq;
    for (; x < x1; x++, s += ds, w += dw, zrow += k->dz) {
        s32 idx, cv, e, e4, w4, d2, d;
        u32 z = zrow >> 16;
        u8 c;
        if (z <= zp[x]) continue;
        if (s < 0) e = s; else if (s > Lq) e = s - Lq; else e = 0;
        e4 = e >> 6; w4 = w >> 6; d2 = e4 * e4 + w4 * w4;
        if (d2 > 4095) continue;
        d = (sqrt_q[d2] * (s < 0 ? k->sclA : k->sclB)) >> 12;
        idx = w < 0 ? k->c4 - d : k->c4 + d;
        if ((u32)idx >= (u32)k->n) continue;
        cv = k->cov[idx];
        if (!cv) continue;
        c = k->lut[k->shade[idx] + dr[x]];
        if (cv >= 250) { p[x] = c; zp[x] = (u16)z; OWN(p + x); }
        else edge(p + x, zp + x, c, cv, z);
    }
}

#endif

LOCAL void cone_thin(float ax, float ay, float Ra, float bx, float by, float Rb, float L,
                     float dx, float dy, float za, float dzs, const Shade *sh, int alpha,
                     const u8 *prof)
{
    u8 shade_t[80], cov_a[80];
    const u8 *cov_t;
    float Rm = Ra > Rb ? Ra : Rb, px = -dy, py = dx, inv_px, inv_dx, ymin, ymax, xmin, xmax, R1;
    float w0, s0, dW, dS;              /* w and s at x = 0 on the first line, and their step per line */
    float cap;
    int n, c4, i, y, y0, y1, rq;
    s32 vf, dvf, dscl, s0q, w0q, dSq, dWq, zs, z0q;
#ifdef ATW_ASM
#define k thin
#else
    u8 *p; u16 *zp; const u8 *dr;
    ThinK k;
#endif
    /* the radius is taken to the nearest eighth of a pixel: one coverage
       table per radius is built once and kept */
    rq = ftoi(Rm * 8.0f);
    if (rq < 6) rq = 6;
    if (rq > 56) rq = 56;
    Rm = rq * 0.125f; R1 = Rm + 0.75f;
    k.ds = ftoi(dx * 256.0f); k.dw = ftoi(px * 256.0f); k.Lq = ftoi(L * 256.0f);
    k.dz = (u32)ftoi(dzs * dx * 65536.0f);
    k.sclA = ftoi(Rm / Ra * 4096.0f); k.sclB = ftoi(Rm / Rb * 4096.0f);
    dscl = ftoi((Rm / Rb - Rm / Ra) / L * 4096.0f * 256.0f);    /* per pixel of s, .12 << 8 */
    c4 = (rq + 6) / 2 + 1; n = c4 * 2 + 1;
    k.c4 = c4; k.n = n; k.lut = sh->lut;
    cov_t = thin_cov[rq];
    if (!thin_have[rq]) {
        u8 *t = thin_cov[rq];
        /* The quarter-pixel shade addresses depend only on radius. */
        dvf = ftoi(31.5f * 0.25f / Rm * 65536.0f);
        vf = (36 << 16) + 32768 - c4 * dvf;
        for (i = 0; i < n; i++) {
            float d = (i - c4) * 0.25f, ad = d < 0 ? -d : d, cv = 0.5f + (Rm - ad);
            int vi = vf >> 16;
            thin_sample[rq][i] = (u8)(vi < 4 ? 4 : vi > 67 ? 67 : vi);
            vf += dvf;
            if (cv > 1) cv = 1;
            if (cv < 0) cv = 0;
            t[i] = (u8)ftoi(cv * 255.0f);
        }
        thin_have[rq] = 1;
    }
    if (alpha < 256) {                 /* hairline: the same shape, fainter */
        for (i = 0; i < n; i++) cov_a[i] = (u8)((cov_t[i] * alpha) >> 8);
        cov_t = cov_a;
    }
    for (i = 0; i < n; i++) shade_t[i] = prof[thin_sample[rq][i]];
    k.cov = cov_t; k.shade = shade_t;
    ymin = (ay < by ? ay : by) - R1; ymax = (ay > by ? ay : by) + R1;
    xmin = (ax < bx ? ax : bx) - R1; xmax = (ax > bx ? ax : bx) + R1;
    y0 = iceil(ymin / SQ_ASPECT - 0.5f); y1 = ftoi(ymax / SQ_ASPECT - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 >= view_h) y1 = view_h - 1;
    if (y0 > y1) return;
    inv_px = px > 0.02f || px < -0.02f ? 1.0f / px : 0;
    inv_dx = dx > 0.02f || dx < -0.02f ? 1.0f / dx : 0;
    cap = (Rm < 1.3f ? 0.5f : R1) * (inv_dx < 0 ? -inv_dx : inv_dx);
    {
        float Y0 = (y0 + 0.5f) * SQ_ASPECT;
        w0 = (0.5f - ax) * px + (Y0 - ay) * py; s0 = (0.5f - ax) * dx + (Y0 - ay) * dy;   /* at the centre of pixel 0 */
        dW = py * SQ_ASPECT; dS = dy * SQ_ASPECT;
    }
    /* the same in fixed point for the pixel loops (24.8), and depth at s = 0 */
    s0q = ftoi(s0 * 256.0f); w0q = ftoi(w0 * 256.0f); dSq = ftoi(dS * 256.0f); dWq = ftoi(dW * 256.0f);
    zs = ftoi(dzs * 256.0f);                 /* depth per pixel of s, 24.8 */
    z0q = ftoi(za * 256.0f);
#ifdef ATW_ASM
    k.taper=dscl>>4; k.z0=z0q; k.zs=zs;
#else
    p = r_fb + y0 * SW; zp = r_zb + y0 * SW; dr = sh->dith + (y0 & 63) * SW;
#endif
    STAT(r_stat_prims++);
    for (y = y0; y <= y1; y++, w0 += dW, s0 += dS, s0q += dSq, w0q += dWq
#ifndef ATW_ASM
                              , p += SW, zp += SW, dr = sh->dith + ((y + 1) & 63) * SW
#endif
                              ) {
        float lo = xmin, hi = xmax, a, b, t;
        int x, x1, xb0, xb1;
#ifndef ATW_ASM
        s32 s, w;
        u32 zrow;
#endif
        if (inv_px != 0) {
            /* the slab |w| <= R1 crosses this line between two x */
            a = (-R1 - w0) * inv_px; b = (R1 - w0) * inv_px;
            if (a > b) { t = a; a = b; b = t; }
            if (a + 0.5f > lo) lo = a + 0.5f;
            if (b + 0.5f < hi) hi = b + 0.5f;
        } else if (w0 > R1 || w0 < -R1) continue;
        /* and the stretch where s runs from one end to the other */
        if (inv_dx != 0) {
            a = -s0 * inv_dx + 0.5f; b = (L - s0) * inv_dx + 0.5f;
            if (a > b) { t = a; a = b; b = t; }
            if (a - cap > lo) lo = a - cap;
            if (b + cap < hi) hi = b + cap;
        } else { a = s0 >= 0 && s0 <= L ? -1e9f : 1e9f; b = -a; }
        x = iceil(lo - 0.5f); x1 = ftoi(hi) + 1;
        if (x < 0) x = 0;
        if (x1 > view_w) x1 = view_w;
        if (x >= x1) continue;
        /* body pixels: centres with 0 <= s <= L (a limb too thin to show
           round ends is all body) */
        if (a < -1e8f || Rm < 1.3f) { xb0 = x; xb1 = x1; }
        else if (a > 1e8f) { xb0 = xb1 = x1; }
        else {
            xb0 = iceil(a - 0.5f) + 1; xb1 = ftoi(b - 0.5f);
            if (xb0 < x) xb0 = x;
            if (xb1 > x1) xb1 = x1;
            if (xb0 >= xb1) xb0 = xb1 = x1;
        }
#ifdef ATW_ASM
        k.sfirst=s0q; k.wfirst=w0q;
        /* The C loop increments y before computing the next dither row. */
        k.dither=sh->dith+(y!=y0 ? SW : 0);
        STAT(r_stat_pix += x1 - x); VISITS(x1 - x);
        thin_row(x,xb0,xb1,x1,y*SW);
#else
        s = s0q + x * k.ds; w = w0q + x * k.dw;
        zrow = (u32)(z0q + ((s >> 4) * zs >> 4)) << 8;
        STAT(r_stat_pix += x1 - x); VISITS(x1 - x);
        if (xb0 > x) thin_ends(&k, p, zp, dr, x, xb0, s, w, zrow);
        if (xb1 > xb0) {
            /* taper: one scale for the run, taken at its middle */
            int k0 = xb0 - x, mid = (xb0 + xb1) >> 1;
            s32 sm = s + (mid - x) * k.ds, scl, wq, dwq;
            if (sm < 0) sm = 0;
            if (sm > k.Lq) sm = k.Lq;
            scl = k.sclA + (((sm >> 4) * (dscl >> 4)) >> 8);
            /* quarter pixels in 16.16: w(24.8) * scl(.12) / 4 */
            wq = (c4 << 16) + 32768 + (((w + k0 * k.dw) * scl) >> 2); dwq = (k.dw * scl) >> 2;
            thin_body(p + xb0, zp + xb0, dr + xb0, xb1 - xb0, zrow + (u32)k0 * k.dz, k.dz, wq, dwq,
                      cov_t, shade_t, k.lut, (u32)n);
        }
        if (x1 > xb1 && xb1 >= xb0 && xb0 < x1) {
            int k1 = xb1 - x;
            thin_ends(&k, p, zp, dr, xb1, x1, s + k1 * k.ds, w + k1 * k.dw, zrow + (u32)k1 * k.dz);
        }
#endif
    }
#ifdef ATW_ASM
#undef k
#endif
}

/* Body of a wide round cone: the frustum between the two seam circles.
   The spherical ends are drawn as spheres; true per-pixel depth makes the
   three pieces meet without any bookkeeping.  A body pixel is real when
   the point it shows lies between the seams, which in screen terms is
   s - ez*R*sqrt(1-v^2) within [s0, s1]. */
typedef struct {
    s32 s0q, s1q, h0q, dhq, ezRa, ezRd, cphiq, kzM, band;
    s32 ds, dw;
    u32 dzx;
    const u8 *lut;
    u8  prof[72];
} ConeK;

#ifdef ATW_ASM
void cone_span(const ConeK *k, u8 *p, u16 *zp, const u8 *dr, int x, int x1,
                     s32 s, s32 w, u32 zrow, s32 hq, int aa);
#else
LOCAL void cone_span(const ConeK *k, u8 *p, u16 *zp, const u8 *dr, int x, int x1,
                     s32 s, s32 w, u32 zrow, s32 hq, int aa)
{
    s32 rc = recip_tab[hq >> 4 > 4095 ? 4095 : hq >> 4] >> 8;
    s32 vf = (36 << 16) + 32768 + w * rc, dv = k->dw * rc, kz = k->kzM;
    s32 ds = k->ds, dw = k->dw, s0 = k->s0q, len = k->s1q - k->s0q + 896, ezR = (k->ezRa * (hq >> 4)) >> 12;
    u32 dz = k->dzx;
    const u8 *prof = k->prof, *lut = k->lut;
    for (; x < x1; x++, vf += dv, zrow += dz, s += ds, w += dw) {
        s32 vi = vf >> 16, ci;
        u32 z;
        if ((zrow >> 16) + (u32)kz <= zp[x]) continue;     /* nothing of this limb is that near */
        if (vi < 2) vi = 2;
        if (vi > 69) vi = 69;
        ci = circ64[vi];
        if ((u32)(s - s0 - ((ci * ezR) >> 8) + 448) > (u32)len) continue;
        z = (zrow >> 16) + ((ci * kz) >> 8);
        if (z <= zp[x]) continue;
        if (aa) {
            s32 aw = w < 0 ? -w : w, cov = 128 + (((hq - aw) * k->cphiq) >> 8);
            u8 c;
            if (cov <= 0) continue;
            c = lut[prof[vi] + dr[x]];
            if (cov >= 250) { p[x] = c; zp[x] = (u16)z; OWN(p + x); }
            else edge(p + x, zp + x, c, cov, z);
        } else if (k->band && !((((s + (w >> 1)) >> 4) * k->band >> 16) & 7)) {
            /* a wrap of bandage: a darker line slanting round the limb */
            zp[x] = (u16)z; p[x] = lut[((prof[vi] * 3) >> 2) + dr[x]]; OWN(p + x);
        } else { zp[x] = (u16)z; p[x] = lut[prof[vi] + dr[x]]; OWN(p + x); }
    }
}

#endif

/* Round cone: the hull of two spheres.  Local coordinates s (along the
   screen axis from A) and w (across) drive everything. */
void r_cone(V3 pa, float ra, V3 pb, float rb, const Shade *sh, int ends)
{
    float wa, wb, ax, ay, bx, by, Ra, Rb, L, dx, dy, px, py, sphi, cphi;
    float len3, ez, ct, s0, s1, h0, h1, dh, Rmax, t;
    float za, zb, dzs, inv_px, inv_dx, m0, m1, hmax, ymin, ymax;
    ConeK k;
    int y, y0, y1, i, alpha = 256;

    if (pa.z - ra < ZNEAR || pb.z - rb < ZNEAR) return;
    wa = r_cam.focal / pa.z; wb = r_cam.focal / pb.z;
    ax = r_cam.cx + pa.x * wa; ay = (r_cam.cy - pa.y * wa * PIX_ASPECT) * SQ_ASPECT;
    bx = r_cam.cx + pb.x * wb; by = (r_cam.cy - pb.y * wb * PIX_ASPECT) * SQ_ASPECT;
    Ra = ra * wa; Rb = rb * wb;
    Rmax = Ra > Rb ? Ra : Rb;
    /* off the screen: nothing to do, and no tables to build */
    if ((ax < bx ? ax : bx) - Rmax > view_w + 1 || (ax > bx ? ax : bx) + Rmax < -1) return;
    if ((ay < by ? ay : by) - Rmax > view_h * SQ_ASPECT + 1 || (ay > by ? ay : by) + Rmax < -1) return;
    if (Rmax < 0.75f) {                    /* hairline: keep width, fade */
        alpha = ftoi(Rmax * (256.0f / 0.75f));
        t = 0.75f / Rmax; Ra *= t; Rb *= t; Rmax = 0.75f;
        if (alpha < 12) return;
    }
    dx = bx - ax; dy = by - ay;
    L = (float)sqrt(dx * dx + dy * dy);
    if (L < 0.35f || L <= (float)fabs(Ra - Rb) + 0.01f) {
        /* one end hides the other: a single sphere will do */
        if (Ra * pb.z >= Rb * pa.z || L < 0.35f) r_sphere(pa, ra > rb ? ra : rb, sh);
        else r_sphere(pb, rb, sh);
        return;
    }
    dx /= L; dy /= L; px = -dy; py = dx;
    sphi = (Ra - Rb) / L; cphi = (float)sqrt(1 - sphi * sphi);
    len3 = vlen(vsub(pb, pa));
    ez = len3 > 1e-6f ? (pb.z - pa.z) / len3 : 0;      /* + = B is farther */
    ct = (float)sqrt(1 - ez * ez);
    za = ZSCALE / (pa.z - sh->zbias); zb = ZSCALE / (pb.z - sh->zbias);
    if (za > 58000) za = 58000;
    if (zb > 58000) zb = 58000;
    dzs = (zb - za) / L;
    if ((za < zb ? za : zb) - (float)fabs(dzs) * (Rmax + 2) < 2) { za = za > zb ? za : zb; dzs = 0; }

    /* profile across the body.  Normal at v: v*p + sqrt(1-v^2)*q with
       q = (ez*d, -ct) in camera space (z away), y of the screen down.
       Integer: the three responses are indexed by linear forms in v and c. */
    {
        float lpx = sh->light.x * px - sh->light.y * py;   /* light . p  (p has y down) */
        float ldx = sh->light.x * dx - sh->light.y * dy;   /* light . d */
        float lq = ez * ldx - ct * sh->light.z;            /* light . q */
        float hl = (float)sqrt(sh->light.x * sh->light.x + sh->light.y * sh->light.y
                               + (sh->light.z - 1) * (sh->light.z - 1));
        float hx = hl > 1e-4f ? sh->light.x / hl : 0, hy = hl > 1e-4f ? sh->light.y / hl : 0;
        float hz = hl > 1e-4f ? (sh->light.z - 1) / hl : -1;
        float hp = hx * px - hy * py, hd = hx * dx - hy * dy, hq = ez * hd - ct * hz;
        const u8 *rd = resp_d[sh->cls], *rs = resp_s[sh->cls], *rr = resp_r[sh->cls];
        s32 Lp = ftoi(lpx * cphi * 127.5f), Lq = ftoi(lq * cphi * 127.5f), Ls = ftoi(sphi * ldx * 127.5f + 127.5f);
        s32 Hp = ftoi(hp * cphi * 255.0f), Hq = ftoi(hq * cphi * 255.0f), Hs = ftoi(sphi * hd * 255.0f);
        s32 Rq = ftoi(cphi * ct * 255.0f);
        int step = Rmax < 4 ? 4 : Rmax < 10 ? 2 : 1;
        if (Rmax < 1.6f) {
            /* too thin to show a gradient: the shade of the facing strip */
            s32 a = ((prof_c[32] * Lq) >> 8) + Ls, b = ((prof_c[32] * Hq) >> 8) + Hs, lv;
            if (a < 0) a = 0;
            if (a > 255) a = 255;
            if (b < 0) b = 0;
            if (b > 255) b = 255;
            lv = rd[a] + rs[b] + rr[Rq];
            if (lv > 240) lv = 240;
            memset(k.prof, lv, sizeof k.prof);
            step = 64;
        }
        for (i = step >> 1; i < 64; i += step) {
            s32 v = prof_v[i], c = prof_c[i], a, b, lv;
            a = ((v * Lp + c * Lq) >> 8) + Ls;
            b = ((v * Hp + c * Hq) >> 8) + Hs;
            if (a < 0) a = 0;
            if (a > 255) a = 255;
            if (b < 0) b = 0;
            if (b > 255) b = 255;
            lv = rd[a] + rs[b] + rr[(c * Rq) >> 8];
            if (lv > 240) lv = 240;
            k.prof[i + 4] = (u8)lv;
            if (step > 1) {
                k.prof[i + 3] = (u8)lv;
                if (step > 2) { k.prof[i + 2] = (u8)lv; k.prof[i + 5] = (u8)lv; }
            }
        }
        for (i = 0; i < 4; i++) { k.prof[i] = k.prof[4]; k.prof[68 + i] = k.prof[67]; }
    }
    if (Rmax < 7.0f) {
        /* bring the limb a little toward the eye so it lies on the trunk */
        float lift = (bulge16(pa.z, ra) + bulge16(pb.z, rb)) * 0.3f;
        cone_thin(ax, ay, Ra, bx, by, Rb, L, dx, dy, za + lift, dzs, sh, alpha, k.prof);
        return;
    }
    s0 = Ra * sphi; s1 = L + Rb * sphi;
    h0 = Ra * cphi; h1 = Rb * cphi;
    dh = (h1 - h0) / (s1 - s0);
    /* the ends */
#ifdef ATW_ITEMS
    r_item += 1; if (!(ends & 0x40)) r_sphere(pa, ra, sh);
    r_item += 1; if (!(ends & 0x80)) r_sphere(pb, rb, sh);
    r_item -= 2;
#else
    if (!(ends & 0x40)) r_sphere(pa, ra, sh);
    if (!(ends & 0x80)) r_sphere(pb, rb, sh);
#endif
    /* the body */
    k.lut = sh->lut;
    k.s0q = ftoi(s0 * 256.0f); k.s1q = ftoi(s1 * 256.0f);
    k.h0q = ftoi(h0 * 256.0f); k.dhq = ftoi(dh * 65536.0f);
    k.ezRa = ftoi(ez / cphi * 65536.0f);        /* times the half width of a run, 16.16 */
    k.cphiq = ftoi(cphi * 256.0f);
    k.ds = ftoi(dx * 256.0f); k.dw = ftoi(px * 256.0f);
    k.dzx = (u32)ftoi(dzs * dx * 65536.0f);
    k.kzM = ftoi((bulge16(pa.z, ra) + bulge16(pb.z, rb)) * 0.5f * ct);
    k.band = sh->band > 0 ? ftoi(8.0f * 65536.0f / 16.0f / (sh->band * (wa + wb) * 0.5f)) : 0;
    hmax = (h0 > h1 ? h0 : h1) + 0.5f;
    m0 = s0 - (float)fabs(ez) * Ra - 0.5f; m1 = s1 + (float)fabs(ez) * Rb + 0.5f;   /* reach along the axis */
    inv_px = px > 0.01f || px < -0.01f ? 1.0f / px : 0;
    inv_dx = dx > 0.01f || dx < -0.01f ? 1.0f / dx : 0;
    {
        /* vertical extent of the box [m0,m1] x [-hmax,hmax] in (s,w) */
        float c0 = m0 * dy, c1 = m1 * dy, e = hmax * (py < 0 ? -py : py);
        ymin = ay + (c0 < c1 ? c0 : c1) - e; ymax = ay + (c0 > c1 ? c0 : c1) + e;
    }
    y0 = iceil(ymin / SQ_ASPECT - 0.5f); y1 = ftoi(ymax / SQ_ASPECT - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 >= view_h) y1 = view_h - 1;
    STAT(r_stat_prims++);
    for (y = y0; y <= y1; y++) {
        float Y = (y + 0.5f) * SQ_ASPECT, lo = -1.0f, hi = view_w + 1.0f, sf, wf, a, b, s_at0, w_at0;
        int x, x1, xa, xb;
        s32 s, w, hq;
        u32 zrow;
        u8 *p; u16 *zp; const u8 *dr;
        /* on this line s and w are linear in x: intersect the two slabs */
        s_at0 = (0 - ax) * dx + (Y - ay) * dy; w_at0 = (0 - ax) * px + (Y - ay) * py;
        if (inv_px != 0) {
            a = (-hmax - w_at0) * inv_px; b = (hmax - w_at0) * inv_px;
            if (a > b) { t = a; a = b; b = t; }
            if (a > lo) lo = a;
            if (b < hi) hi = b;
        } else if (w_at0 > hmax || w_at0 < -hmax) continue;
        if (inv_dx != 0) {
            a = (m0 - s_at0) * inv_dx; b = (m1 - s_at0) * inv_dx;
            if (a > b) { t = a; a = b; b = t; }
            if (a > lo) lo = a;
            if (b < hi) hi = b;
        } else if (s_at0 < m0 || s_at0 > m1) continue;
        x = iceil(lo - 0.5f); x1 = ftoi(hi) + 1;
        if (x < 0) x = 0;
        if (x1 > view_w) x1 = view_w;
        if (x >= x1) continue;
        sf = s_at0 + (x + 0.5f) * dx; wf = w_at0 + (x + 0.5f) * px;
        s = ftoi(sf * 256.0f); w = ftoi(wf * 256.0f);
        zrow = (u32)ftoi((za + dzs * sf) * 32768.0f) << 1;
        /* half width at the middle of the run stands for the run */
        hq = k.h0q + ((((s + ((x1 - x) >> 1) * k.ds) - k.s0q) * (k.dhq >> 4)) >> 12);
        if (hq < 64) hq = 64;
        p = r_fb + y * SW; zp = r_zb + y * SW; dr = sh->dith + (y & 63) * SW;
        STAT(r_stat_pix += x1 - x); VISITS(x1 - x);
        /* three pixels at each end may be partly covered; the rest are solid */
        xa = x + 3; xb = x1 - 3;
#ifdef ATW_ASM
        /* vf, s and z are affine across all three spans with the same
           hq. One call per row, with a three-pixel fringe on either end. */
        cone_span(&k,p,zp,dr,x,x1,s,w,zrow,hq,xa>=xb || (px<0.2f && px> -0.2f));
#else
        if (xa >= xb || (px < 0.2f && px > -0.2f)) cone_span(&k, p, zp, dr, x, x1, s, w, zrow, hq, 1);
        else {
            cone_span(&k, p, zp, dr, x, xa, s, w, zrow, hq, 1);
            cone_span(&k, p, zp, dr, xa, xb, s + 3 * k.ds, w + 3 * k.dw, zrow + 3 * k.dzx, hq, 0);
            cone_span(&k, p, zp, dr, xb, x1, s + (xb - x) * k.ds, w + (xb - x) * k.dw,
                      zrow + (u32)(xb - x) * k.dzx, hq, 1);
        }
#endif
    }
}

/* Contact shadow: darken what lies on the horizontal plane through
   `centre` inside a soft ellipse.  Drawn as three nested polygons. */
void r_shadow(V3 centre, float rx, float rz, float yaw, int strength)
{
    PV v[8];
    int ring, i;
    float c = (float)cos(yaw), s = (float)sin(yaw);
    V3 cc = r_to_cam(centre);
    float w;
    if (cc.z < ZNEAR + rz) return;
    w = r_cam.focal / cc.z;
    if (cc.x * w > view_w / 2 + rz * w || cc.x * w < -view_w / 2 - rz * w) return;
    if (cc.y * w * PIX_ASPECT > view_h / 2 + rz * w || cc.y * w * PIX_ASPECT < -view_h / 2 - rz * w) return;
    if (rz * w < 1.5f) return;                       /* too small to see */
    for (ring = 0; ring < 2; ring++) {
        float k = 1.0f - ring * 0.42f;
        for (i = 0; i < 8; i++) {
            float a = i * (2 * PI / 8), ex = (float)cos(a) * rx * k, ez = (float)sin(a) * rz * k;
            V3 cp = r_to_cam(v3(centre.x + ex * c + ez * s, centre.y, centre.z - ex * s + ez * c));
            v[i].x = cp.x; v[i].y = cp.y; v[i].z = cp.z; v[i].u = (float)(8 - strength); v[i].v = 0;
        }
        r_poly(v, 8, RP_DARKEN, 0, 0);
    }
}
