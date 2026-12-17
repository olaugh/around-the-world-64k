/* stage.c - the set: a record-shaped stage.  A black outer floor, a low
   blue riser, the central drum the mummies stand on, a horseshoe of tall
   steps that climbs to a ladder at the back, and the wall of lamps.

   World space: origin at the centre of the riser top, +y up, +z toward
   the audience, the lamp wall at -z.  Angles run from the back centre,
   positive toward +x:  (x, z) = (r sin a, -r cos a).  Lengths in metres. */
#include <math.h>
#include <string.h>
#include "rast.h"
#include "pal.h"
#include "stage.h"

StageDims sd = {
    1.147f, 1.215f,            /* drum radius, height */
    1.380f, 2.120f,            /* stair inner wall, outer edge */
    2.295f, 0.405f,            /* top step height, rise */
    0.38f, 0.45f, 5,         /* top step width, step width (rad), steps a side */
    3.105f, 0.15f,            /* riser radius, height */
    4.590f, 0.50f,            /* outer floor radius, drop to the house floor */
    -13.000f, 1.731f, 0.550f,  /* lamp wall z, pitch, lamp radius */
    0.553f,                   /* height of the lowest lamp row */
    10, 5,                   /* lamps across, rows */
    -0.18f,                  /* the stairs are turned this far from back centre (toward -x) */
    2.850f                   /* outer edge of the left platforms, which are much deeper than the right steps */
};

u8 tex_floor[256 * 256];     /* light pooled on the riser and floor */
u8 tex_wood[256 * 256];      /* vertical planks */
u8 tex_lamp[64 * 64];        /* one lamp: soft disc */
u8 tex_drum[256 * 256];      /* glossy black top with glitter */
u8 lamp_state[64];           /* per lamp: which of the wall's six colours * 32 + brightness 0..16 */
int stage_rim_light, stage_overhead;
int stage_drum_light = 1;    /* how much light the side of the drum catches, 0..16 */


static void build_blocks(void);
static u32 rng = 12345;
static int rnd(void) { rng = rng * 1103515245u + 12345u; return (rng >> 16) & 0x7fff; }

#define TEX_SPAN 12.8f       /* metres across the floor texture */

void stage_init(void)
{
    int x, y;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float wx = (x + 0.5f) / 256 * TEX_SPAN - TEX_SPAN / 2;
            float wz = (y + 0.5f) / 256 * TEX_SPAN - TEX_SPAN / 2;
            float r = (float)sqrt(wx * wx + wz * wz), v;
            if (r < sd.riser_r) {
                /* Two overlapping beams and a thin bounce off the drum.
                   Squared falloff gives a soft penumbra in the existing
                   light map. Only the exposed strip catches the sidelight. */
                float d=r-sd.drum_r;
                float front=smooth(1-0.23f*wx*wx-0.58f*(wz-1.83f)*(wz-1.83f));
                float side=smooth(1-0.69f*(wx-1.23f)*(wx-1.23f)-0.88f*(wz-1.96f)*(wz-1.96f));
                float rim=smooth((sd.riser_r-r)*1.6f);
                v=0.12f+0.24f*rim+0.32f*front+0.42f*side+0.36f*smooth(1-d*2.2f);
                v*=0.46f+0.54f*smooth(d*7);
                v*=0.42f+0.58f*smooth((wz+0.35f)*0.85f);
            } else {
                float e = (r - sd.riser_r) / (sd.floor_r - sd.riser_r);
                v = 0.30f - 0.24f * e;
                v *= 0.5f + 0.5f * smooth((r - sd.riser_r) / 0.3f);        /* riser shadow */
                v += ((x * 7 + y * 3) & 15) == 0 ? 0.025f : 0;               /* boards */
            }
            tex_floor[y * 256 + x] = (u8)(clampf(v, 0, 1) * 238);
        }
    for (x = 0; x < 256; x++) {
        int plank = x >> 4, tone;
        rng = (u32)plank * 2654435761u + 99;
        tone = 222 + (rnd() % 18);
        for (y = 0; y < 256; y++) {
            int e = x & 15, v = tone;
            if (e == 0) v = v * 7 / 10;                 /* seam */
            else if (e == 1 || e == 15) v = v * 9 / 10;
            v += (rnd() % 13) - 6;                      /* grain */
            /* floor bounce fades up the wall; a little dark at the foot */
            v = v * (y < 37 ? 157 + y * 3 : 268 - (y - 37) * 3 / 4) / 256;
            tex_wood[y * 256 + x] = (u8)(v < 8 ? 8 : v > 238 ? 238 : v);
        }
    }
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            /* a lamp: bright disc with a paler core, a soft rim, and a faint
               halo on the wall around it (the quad is 1.3 lamp radii) */
            float dx = (x - 31.5f) / 31.5f * 1.3f, dy = (y - 31.5f) / 31.5f * 1.3f;
            float r = (float)sqrt(dx * dx + dy * dy), v;
            if (r > 1.3f) v = 0;
            else if (r > 1.0f) v = 0.13f * (1.3f - r) / 0.3f;
            else if (r > 0.88f) v = 0.13f + (1 - r) / 0.12f * 0.65f;
            else v = 0.78f + 0.22f * (1 - r / 0.88f) * (1 - r / 0.88f);
            tex_lamp[y * 64 + x] = (u8)(v * 238);
        }
    rng = 777;
    for (y = 0; y < 256; y++)
        for (x = 0; x < 256; x++) {
            float wx = (x - 127.5f) / 127.5f, wz = (y - 127.5f) / 127.5f;
            int v = 14 + (int)(26 * (wz > 0 ? wz : 0)) + (int)(10 * wx * wx);
            if ((rnd() & 127) == 0) v += 60 + (rnd() & 63);   /* glitter */
            /* Label and off-centre glint seen from overhead. Black
               elsewhere. Reserve the high black entries for titles. */
            if(wx*wx+wz*wz<0.006f)v=172;
            else{
                float dz=wz-0.63f, d=wx*wx+dz*dz;
                if(d<0.12f)v+=(int)(150*smooth(1-d/0.12f));
            }
            tex_drum[y * 256 + x]=(u8)(v>172?172:v);
        }
    for (x = 0; x < 64; x++) lamp_state[x] = 16;
    build_blocks();
}

/* ------------------------------------------------------------ helpers */

static V3 polar(float r, float a, float y)
{
    return v3(r * (float)sin(a), y, -r * (float)cos(a));
}
/* The polygons of the set are numbered in the order the code below comes
   to them, drawn or not, so that a number means the same polygon in every
   frame: 0-183 the stage, 192-241 the lamps. */
static int piece;
#ifdef ATW_ITEMS
#define PIECE() (r_item = (u16)(R_SET_ITEM + piece++))
#else
#define PIECE() (piece++)
#endif

static void put(PV *p, V3 w, float u, float v)
{
    V3 c = r_to_cam(w);
    p->x = c.x; p->y = c.y; p->z = c.z; p->u = u; p->v = v;
}
static int facing(V3 point, V3 normal)
{
    return vdot(vsub(r_cam.pos, point), normal) > 0;
}

/* horizontal disc or ring sector, textured with the floor light map */
static void disc(float r, float y, int n, const u8 *lut, const u8 *tex, float span)
{
    PV v[64];
    int i;
    PIECE();
    if (r_cam.pos.y < y) return;
    for (i = 0; i < n; i++) {
        float a = i * 2 * PI / n;
        V3 w = polar(r, -a, y);
        put(&v[i], w, (w.x / span + 0.5f) * 256, (w.z / span + 0.5f) * 256);
    }
    r_poly(v, n, RP_TEX, lut, tex);
}

/* vertical planked wall on a cylinder of radius r from angle a0 to a1,
   seen from outside (out = 1) or from inside (out = -1) */
static void wall_arc(float r, float a0, float a1, float y0, float y1, int out,
                     int segs, int intensity)
{
    int i;
    for (i = 0; i < segs; i++) {
        float aa = a0 + (a1 - a0) * i / segs, ab = a0 + (a1 - a0) * (i + 1) / segs;
        float am = (aa + ab) * 0.5f;
        V3 n = vscale(polar(1, am, 0), (float)out);
        PV v[4];
        float ua = aa * r / 1.6f * 256, ub = ab * r / 1.6f * 256;
        float va = y0 / 2.56f * 256, vb = y1 / 2.56f * 256;
        int in = intensity;
        PIECE();
        if (!facing(polar(r, am, y0), n)) continue;
        /* a touch of form: walls turned toward the front are brighter */
        in += (int)(in * (0.29f * n.z + 0.24f * n.x - 0.12f));
        put(&v[0], polar(r, aa, y1), ua, vb); put(&v[1], polar(r, ab, y1), ub, vb);
        put(&v[2], polar(r, ab, y0), ub, va); put(&v[3], polar(r, aa, y0), ua, va);
        r_poly(v, 4, RP_TEX, r_lut(MAT_WOOD, in), tex_wood);
    }
}

/* vertical planked wall in the radial plane at angle a, from r0 to r1 */
static void wall_radial(float a, float r0, float r1, float y0, float y1, int side, int intensity)
{
    V3 n = vscale(polar(1, a + PI / 2, 0), (float)side);
    PV v[4];
    float va = y0 / 2.56f * 256, vb = y1 / 2.56f * 256;
    float ua = r0 / 1.6f * 256 + 40, ub = r1 / 1.6f * 256 + 40;
    PIECE();
    if (y1 <= y0 || !facing(polar(r0, a, y0), n)) return;
    intensity += (int)(3.0f * n.z + 2.5f * n.x - 1);
    put(&v[0], polar(r0, a, y1), ua, vb); put(&v[1], polar(r1, a, y1), ub, vb);
    put(&v[2], polar(r1, a, y0), ub, va); put(&v[3], polar(r0, a, y0), ua, va);
    r_poly(v, 4, RP_TEX, r_lut(MAT_WOOD, intensity), tex_wood);
}

/* ---------------------------------------------------------- the pieces */

/* The stairs as blocks.  Right of the ladder (toward +x) five even steps
   run down to the floor.  Left of it the flight is twice as steep: three
   platforms two rises apart, each with a half-step box at its outer edge. */
typedef struct {
    float a0, a1, r0, r1, h;
    float lo0, lo1;          /* how high the block next door stands against each end wall */
} Block;
#define STEP_WR 0.37f
#define NBLOCK 11
static Block blocks[NBLOCK];
static int nblocks;

static void build_blocks(void)
{
    int k;
    float a = sd.stair_w0 * 0.5f, w = sd.stair_w, u = sd.stair_rise, rc = sd.stair_r1l - 0.45f;
    Block *b = blocks;
    b->a0 = -a; b->a1 = a; b->r0 = sd.stair_r0; b->r1 = sd.stair_r1; b->h = sd.stair_top; b++;
    for (k = 1; k <= 5; k++, b++) {
        /* the right flight is tighter: it ends level with the side of the drum */
        b->a0 = a + (k - 1) * STEP_WR; b->a1 = a + k * STEP_WR; b->r0 = sd.stair_r0; b->r1 = sd.stair_r1;
        b->h = sd.stair_top - k * u;
    }
    for (k = 1; k <= 3; k++, b++) {
        b->a0 = -(a + k * w); b->a1 = -(a + (k - 1) * w); b->r0 = sd.stair_r0; b->r1 = sd.stair_r1l;
        b->h = sd.stair_top - (2 * k - 1) * u;
    }
    for (k = 2; k <= 3; k++, b++) {          /* half-step boxes */
        b->a0 = -(a + (k - 1) * w + 0.20f); b->a1 = -(a + (k - 1) * w); b->r0 = rc; b->r1 = sd.stair_r1l;
        b->h = sd.stair_top - (2 * k - 2) * u;
    }
    nblocks = (int)(b - blocks);
    for (k = 0; k < nblocks; k++) { blocks[k].a0 += sd.stair_rot; blocks[k].a1 += sd.stair_rot; }
    /* an end wall shows only above a neighbour that stands right against all of it */
    for (k = 0; k < nblocks; k++) {
        int j;
        b = &blocks[k];
        b->lo0 = b->lo1 = 0;
        for (j = 0; j < nblocks; j++) {
            const Block *o = &blocks[j];
            if (j == k || o->r0 > b->r0 + 0.001f || o->r1 < b->r1 - 0.001f) continue;
            if ((float)fabs(o->a1 - b->a0) < 0.001f && o->h > b->lo0) b->lo0 = o->h;
            if ((float)fabs(o->a0 - b->a1) < 0.001f && o->h > b->lo1) b->lo1 = o->h;
        }
    }
}

/* tread index: 0 = top, 1..5 right flight, -1..-3 left platforms */
float stage_step_height(int i)
{
    if (i > 5 || i < -3) return 0;
    if (i >= 0) return sd.stair_top - i * sd.stair_rise;
    return sd.stair_top - (-2 * i - 1) * sd.stair_rise;
}
float stage_step_angle(int i, float *half)
{
    float w = i == 0 ? sd.stair_w0 : i > 0 ? STEP_WR : sd.stair_w, a;
    int k = i < 0 ? -i : i;
    a = k == 0 ? 0 : sd.stair_w0 * 0.5f + (k - 0.5f) * w;
    if (half) *half = w * 0.5f;
    return (i < 0 ? -a : a) + sd.stair_rot;
}
static void stairs(void)
{
    int i, j;
    for (i = 0; i < nblocks; i++) {
        const Block *b = &blocks[i];
        float a0 = b->a0, a1 = b->a1, h = b->h, am = (a0 + a1) * 0.5f;
        PV v[8];
        int n = 0, segs = 2;
        PIECE();
        if (r_cam.pos.y > h) {
            /* sheen: the paint mirrors the lamp wall at grazing angles */
            V3 mid = polar((b->r0 + b->r1) * 0.5f, am, h);
            V3 e = vnorm(vsub(mid, r_cam.pos));
            float graze = 1 - (float)fabs(e.y), toward = -e.z > 0 ? -e.z : 0;
            int lv = 64 + (int)(130 * graze * graze * toward) + ((i * 37) & 7);
            for (j = 0; j <= segs; j++) put(&v[n++], polar(b->r0, a0 + (a1 - a0) * j / segs, h), (float)lv, 0);
            for (j = segs; j >= 0; j--) put(&v[n++], polar(b->r1, a0 + (a1 - a0) * j / segs, h), (float)lv, 0);
            v[0].u = (float)lv;
            r_poly(v, n, RP_FLAT, r_lut(MAT_STEP, 16), 0);
        }
        wall_arc(b->r0, a0, a1, 0, h, -1, 2, 14);
        wall_arc(b->r1, a0, a1, 0, h, 1, 2, 8);
        wall_radial(a0, b->r0, b->r1, b->lo0, h, -1, 9);
        wall_radial(a1, b->r0, b->r1, b->lo1, h, 1, 9);
    }
}

static void ladder(void)
{
    /* two rails against the inner wall at the top block, hooked over it */
    float r = sd.stair_r0 - 0.03f, half = 0.20f, top = sd.stair_top + 0.15f, da = half / r;
    Shade sh;
    int i, side;
    sh.lut = r_lut(MAT_SILVER, 16); sh.dith = r_dither(16); sh.cls = SC_METAL;
    sh.light = r_dir_to_cam(vnorm(v3(0.2f, 0.7f, 0.7f))); sh.zbias = 0; sh.band = 0;
    r_shade_prepare(&sh);
    for (side = -1; side <= 1; side += 2) {
        /* a rail: up the wall, then hooked over the top (out, up) */
        static const float hook[4][2] = { {0, 0}, {0.16f, 0.10f}, {0.32f, -0.02f}, {0.32f, -0.15f} };
        float an = sd.stair_rot + side * da;
        V3 a, b = r_to_cam(polar(r, an, sd.drum_h));
        for (i = 0; i < 4; i++) {
            a = b; b = r_to_cam(polar(r + hook[i][0], an, top + hook[i][1]));
            r_cone(a, 0.022f, b, 0.022f, &sh, 0);
        }
    }
    for (i = 0; i < 4; i++) {
        float y = sd.drum_h + 0.10f + i * 0.285f;
        r_cone(r_to_cam(polar(r, sd.stair_rot - da, y)), 0.016f, r_to_cam(polar(r, sd.stair_rot + da, y)), 0.016f, &sh, 0);
    }
}

static void lamps(int cache)
{
    int i, j;
    piece = 192;
    if (r_cam.pos.z < sd.wall_z) return;
    for (j = 0; j < sd.lamp_rows; j++)
        for (i = 0; i < sd.lamp_cols; i++) {
            int st = (PIECE(), lamp_state[j * sd.lamp_cols + i]);
            float x = (i - (sd.lamp_cols - 1) * 0.5f) * sd.lamp_pitch;
            float y = sd.lamp_y0 + j * sd.lamp_pitch, r = sd.lamp_r * 1.3f;
            PV v[4];
            const u8 *lut = r_lut8(st >> 5, st & 31);
            if (cache && r_lamp(j*sd.lamp_cols+i,st,lut)) continue;
            if ((st & 31) == 0) continue;
            put(&v[0], v3(x - r, y + r, sd.wall_z), 0, 0);
            put(&v[1], v3(x + r, y + r, sd.wall_z), 64, 0);
            put(&v[2], v3(x + r, y - r, sd.wall_z), 64, 64);
            put(&v[3], v3(x - r, y - r, sd.wall_z), 0, 64);
            r_sprite(v, lut, tex_lamp);
        }
    if (cache==STAGE_RECORD) r_record_end(sd.lamp_rows*sd.lamp_cols);
}

/* The outer fascia catches blue light at the lip, independently of the riser. */
static void rim(float r, float y0, float y1, float l0, float l1, int mat, int intensity)
{
    int i;
    for (i = 0; i < 40; i++) {
        float aa = i * 2 * PI / 40, ab = (i + 1) * 2 * PI / 40, am = (aa + ab) * 0.5f;
        V3 nrm = polar(1, am, 0);
        PV v[4];
        PIECE();
        if (!facing(polar(r, am, 0), nrm)) continue;
        put(&v[0], polar(r, aa, y0), l0, 0); put(&v[1], polar(r, ab, y0), l0, 0);
        put(&v[2], polar(r, ab, y1), l1, 0); put(&v[3], polar(r, aa, y1), l1, 0);
        r_poly(v, 4, RP_GOUR, r_lut(mat, intensity), 0);
    }
}

/* Shot 37 looks across the black rear skirt. A single depth-tested
   polygon approximates its curved edge, behind the moving file.
   The lamp centres stay registered to the camera throughout the push. */
void stage_back(void)
{
    PV v[15];
    int i;
    for(i=-6;i<=6;i++)
        put(v+6+i,v3(i,1.85f-0.037f*i*i,-5.4f),0,0);
    put(v+13,v3(6,-1,-5.4f),0,0);
    put(v+14,v3(-6,-1,-5.4f),0,0);
    r_poly(v,15,RP_FLAT,r_lut(MAT_BLACK,0),0);
}

void stage_draw(int what)
{
    int n = 24;
    /* near things first: the depth test then rejects what they hide before
       any texel is fetched */
    if (what >= STAGE_RECORD) { lamps(what); return; }
#ifdef ATW_ITEMS
    r_item = 0;
#endif
    piece = 0;
    ladder();
    stairs();
    wall_arc(sd.drum_r, 0, 2 * PI, 0, sd.drum_h, 1, n, stage_drum_light);
    /* each disc hides the middle of the one below it */
    r_hole(R_HOLE_RECORD | R_HOLE_FORGET);
    disc(sd.drum_r, sd.drum_h, 32, r_lut(stage_overhead?MAT_SILVER:MAT_BLACK, 16), tex_drum, sd.drum_r * 2);
    r_hole(R_HOLE_USE | R_HOLE_RECORD);
    disc(sd.riser_r, 0, 40, r_lut(MAT_FLOOR, 16), tex_floor, TEX_SPAN);
    r_hole(0);
    rim(sd.riser_r, 0, -sd.riser_h, 88, 32, MAT_FLOOR, 12);
    r_hole(R_HOLE_USE);
    disc(sd.floor_r, -sd.riser_h, 40, r_lut(MAT_BLACK, 16), tex_floor, TEX_SPAN);
    r_hole(R_HOLE_FORGET);
    /* rim of the stage, catching the lamp colour */
    rim(sd.floor_r, -sd.riser_h, -sd.riser_h - sd.floor_drop, 184, 5, MAT_SILVER, stage_rim_light);
    if (what == STAGE_ALL) lamps(0);
}
