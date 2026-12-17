/* fig.c - dancers: skeleton, costumes, and the queue that draws them. */
#include <math.h>
#include <string.h>
#include "rast.h"
#include "pal.h"
#include "fig.h"

/* --------------------------------------------------------- proportions */
/* metres for a 1.75 m dancer; everything scales with Dancer.height */
#define THIGH   0.43f
#define SHIN    0.42f
#define ANKLE_H 0.08f
#define HIP_W   0.085f
#define WAIST_Y 0.14f
#define CHEST_Y 0.17f
#define NECK_Y  0.19f
#define NECK_L  0.07f
#define HEAD_Y  0.115f
#define SHO_W   0.185f
#define SHO_Y   0.13f
#define UARM    0.29f
#define FARM    0.25f
#define HAND    0.09f

float fig_hip_height(int group, float height)
{
    (void)group;
    return (THIGH + SHIN + ANKLE_H) * height;
}

void pose_stand(Pose *p, V3 feet, float yaw, float height)
{
    M3 m;
    int i;
    memset(p, 0, sizeof *p);
    m3roty(&m, yaw);
    p->root = vadd(feet, v3(0, (THIGH + SHIN + ANKLE_H) * height * 0.995f, 0));
    p->yaw = yaw;
    for (i = 0; i < 2; i++) {
        float sg = i ? -1.0f : 1.0f;
        p->foot[i] = vadd(feet, vadd(vscale(m.x, sg * 0.095f * height), v3(0, ANKLE_H * height, 0)));
        p->abd[i] = 0.10f; p->elbow[i] = 0.18f; p->fyaw[i] = sg * 0.12f;
    }
}

/* ------------------------------------------------------------ skeleton */

static void frame3(M3 *o, const M3 *parent, float yaw, float pitch, float roll)
{
    M3 a, b;
    m3roty(&a, yaw); m3mm(o, parent, &a);
    m3rotx(&b, pitch); m3mm(o, o, &b);
    m3rotz(&a, -roll); m3mm(o, o, &a);
}

/* two-bone reach: where the middle joint goes */
static V3 ik_mid(V3 a, V3 b, float l1, float l2, V3 pole, V3 *end)
{
    V3 d = vsub(b, a), n, perp;
    float len = vlen(d), x, h;
    if (len > (l1 + l2) * 0.999f) len = (l1 + l2) * 0.999f;
    if (len < 0.05f) len = 0.05f;
    n = vnorm(d);
    *end = vmad(a, n, len);
    x = (l1 * l1 - l2 * l2 + len * len) / (2 * len);
    h = l1 * l1 - x * x;
    h = h > 0 ? (float)sqrt(h) : 0;
    perp = vsub(pole, vscale(n, vdot(pole, n)));
    perp = vnorm(perp);
    return vadd(vmad(a, n, x), vscale(perp, h));
}

void fig_joints(const Pose *p, float s, int group, Joints *j)
{
    M3 id, t, a;
    int i;
    float sho_w = SHO_W, sho_y = SHO_Y;
    if (group == G_ATHLETE) { sho_w = 0.23f; sho_y = 0.20f; }
    if (group == G_ROBOT) sho_w = 0.20f;
    m3ident(&id);
    frame3(&j->mp, &id, p->yaw, p->lean, p->side);
    frame3(&j->mc, &j->mp, p->twist, p->bend, p->sbend);
    frame3(&j->mh, &j->mc, p->hyaw, p->hpitch, p->hroll);
    j->pelvis = p->root;
    j->waist = vmad(j->pelvis, j->mp.y, WAIST_Y * s);
    j->chest = vmad(j->waist, j->mc.y, CHEST_Y * s);
    j->neck = vmad(j->chest, j->mc.y, NECK_Y * s);
    j->head = vadd(vmad(j->neck, j->mc.y, NECK_L * s), vmad(vscale(j->mh.y, HEAD_Y * s), j->mh.z, 0.012f * s));
    for (i = 0; i < 2; i++) {
        float sg = i ? -1.0f : 1.0f;
        V3 pole, end;
        /* arm */
        j->shoulder[i] = vadd(j->chest, vadd(vscale(j->mc.x, sg * sho_w * s), vscale(j->mc.y, (sho_y + p->shrug[i]) * s)));
        j->shoulder[i] = vmad(j->shoulder[i], j->mc.z, p->thrust[i] * s);
        m3rotz(&t, sg * p->abd[i]); m3mm(&a, &j->mc, &t);
        m3rotx(&t, -p->swing[i]); m3mm(&a, &a, &t);
        m3roty(&t, sg * p->atwist[i]); m3mm(&a, &a, &t);
        j->elbow[i] = vmad(j->shoulder[i], a.y, -UARM * s);
        m3rotx(&t, -p->elbow[i]); m3mm(&a, &a, &t);
        j->hand[i] = vmad(j->elbow[i], a.y, -FARM * s);
        m3rotx(&t, -p->wrist[i]); m3mm(&a, &a, &t);
        j->tip[i] = vmad(j->hand[i], a.y, -HAND * s);
        /* leg */
        j->hip[i] = vadd(j->pelvis, vadd(vscale(j->mp.x, sg * HIP_W * s), vscale(j->mp.y, -0.02f * s)));
        pole = vadd(j->mp.z, vscale(j->mp.x, sg * p->knee[i]));
        j->knee[i] = ik_mid(j->hip[i], p->foot[i], THIGH * s, SHIN * s, pole, &end);
        j->ankle[i] = end;
        {
            M3 f;
            m3roty(&f, p->yaw + p->fyaw[i]);
            m3rotx(&t, p->fpitch[i]); m3mm(&f, &f, &t);
            j->toe[i] = vadd(j->ankle[i], vadd(vscale(f.z, 0.165f * s), vscale(f.y, -0.050f * s)));
            j->heel[i] = vadd(j->ankle[i], vadd(vscale(f.z, -0.045f * s), vscale(f.y, -0.045f * s)));
        }
    }
}

/* --------------------------------------------------------------- queue */

enum { P_CONE = 1, P_SPHERE, P_ELL };          /* the costume table's CONE, BALL, EGG */
typedef struct {
    u8    type, shade, ends;   /* ends: NOA, NOB of a cone */
#ifdef ATW_ITEMS
    u16   item;
#endif
    float key;                 /* camera depth, for back-to-front order */
    V3    a, b, c, d;          /* cone: a,b ; sphere: a ; ellipsoid: a + axes b,c,d */
    float ra, rb;
} Prim;
typedef struct { V3 at; float rx, rz, yaw; int strength; } Blot;

#define MAXPRIM  2048
#define MAXSHADE 256
#define MAXBLOT  128
static Prim  prims[MAXPRIM];
static Shade shades[MAXSHADE];
static Blot  blots[MAXBLOT];
static int   nprim, nshade, nblot;
static u16   order[MAXPRIM];

/* current dancer while building */
static V3  cur_light;
static int cur_int;
static int lod;                        /* 1 = small on screen: leave out the fine parts */
static int close_up;                   /* 1 = so near that parts may be behind the lens: the
                                          part an end was left to may not be drawn, so leave nothing out */

#ifdef ATW_ITEMS
static int dancer_no;                  /* fig_add calls so far this frame */
void fig_begin(void) { nprim = nshade = nblot = dancer_no = 0; }
#else
void fig_begin(void) { nprim = nshade = nblot = 0; }
#endif

/* bias > 0 makes a shade that wins depth ties: paint on cloth */
int fig_dark;

static int shade(int mat, int cls, float bias)
{
    Shade *s;
    if (nshade >= MAXSHADE) return 0;
    if (fig_dark) mat = MAT_DARK;
    s = &shades[nshade];
    s->lut = r_lut(mat, cur_int); s->dith = r_dither(cur_int);
    s->cls = cls; s->light = cur_light; s->zbias = bias; s->band = mat == MAT_MUMMY ? 0.075f : 0;
    r_shade_prepare(s);
    return nshade++;
}

static Prim *prim(int type, int sh, V3 a)
{
    Prim *p = &prims[nprim];
    if (nprim < MAXPRIM - 1) nprim++;
    p->type = (u8)type; p->shade = (u8)sh;
    p->a = r_to_cam(a);
    p->key = p->a.z;
    return p;
}
static V3 at(V3 o, const M3 *m, float x, float y, float z)
{
    return vadd(o, vadd(vadd(vscale(m->x, x), vscale(m->y, y)), vscale(m->z, z)));
}
static void blot(V3 p, float rx, float rz, float yaw, int strength)
{
    if (nblot >= MAXBLOT) return;
    blots[nblot].at = p; blots[nblot].rx = rx; blots[nblot].rz = rz;
    blots[nblot].yaw = yaw; blots[nblot].strength = strength;
    nblot++;
}

/* ------------------------------------------------------------ costumes */
/* A costume is a list of primitives hung on the skeleton, stored as bytes.

   shades:  a count, then one byte each: material | class << 4, + PAINT for
            a shade that lies on top of the cloth, + SUIT for the swimmer's
            own colour.
   records: op, then its points and radii, until a zero op.
            op = CONE | BALL | EGG, + MIR to draw it on both sides, + FINE
            to leave it out when the dancer is small, + S(shade number),
            + IN(frame) for the frame an egg's axes lie in.
            CONE: point, radius, point, radius.  BALL: point, radius.
            EGG: point, half sizes side, up, front.
   point:   a joint (J), a joint plus an offset in one of the three body
            frames (AT), or a place between two joints (MIX).
   Radii are in millimetres, offsets in units of 4 mm, both for a 1.75 m
   dancer.  On the mirrored side paired joints and x offsets swap over. */

enum { J_PELVIS, J_WAIST, J_CHEST, J_NECK, J_HEAD, J_SHO, J_SHO_R, J_ELB, J_HAND = 9, J_TIP = 11,
       J_HIP = 13, J_KNEE = 15, J_ANKLE = 17, J_TOE = 19, J_HEEL = 21 };
enum { F_PELVIS = 1, F_CHEST, F_HEAD };
#define CONE 1
#define BALL 2
#define EGG  3
#define MIR  4
#define FINE 8
#define S(n)  ((n) << 4)
#define IN(f) ((f) << 6)
#define NOA   0x40          /* a cone whose first end never shows: leave that sphere out */
#define NOB   0x80          /* the same for its second end */
#define PAINT 0x40
#define SUIT  0x80
#define Q(v)  (u8)(((v) + ((v) < 0 ? -2 : 2)) / 4)
#define AT(j, f, x, y, z)  (j) | (f) << 5, Q(x), Q(y), Q(z)
#define MIX(a, b, t)       (a) | 0x80, (b), (u8)((t) * 256 / 100)
/* the parts every costume has: four limb cones a side, and the trunk.  The
   trunk is two chains of round cones side by side, hip to chest: the pair
   gives a body that is wider than deep, and the shallow groove where they
   meet reads as breastbone and spine. */
/* NOA and NOB come from a survey of the whole film (tools/hints.sh): the
   knee end of the shin and the elbow end of the forearm repeat the thigh's
   and the upper arm's, the shoulder end of the arm is inside the shoulder
   girdle, the waist end of the lower trunk repeats the upper trunk's. */
#define LIMBS(sh, th0, th1, sh1, ua0, ua1, fa1) \
    CONE | MIR | sh, J_HIP, th0, J_KNEE, th1,         CONE | MIR | NOA | sh, J_KNEE, th1, J_ANKLE, sh1, \
    CONE | MIR | NOA | sh, J_SHO, ua0, J_ELB, ua1,    CONE | MIR | NOA | sh, J_ELB, ua1, J_HAND, fa1
#define TRUNK(sh, px, pr, bx, br, cx, cr) \
    CONE | MIR | NOB | sh, AT(J_PELVIS, F_PELVIS, px, 10, 0), pr, AT(J_WAIST, F_CHEST, bx, 24, 0), br, \
    CONE | MIR | sh, AT(J_WAIST, F_CHEST, bx, 24, 0), br, AT(J_CHEST, F_CHEST, cx, 55, 4), cr
/* shoulder girdle and the rise to the neck */
#define SHOULDERS(sh, girdle, top, neck) \
    CONE | sh, J_SHO, girdle, J_SHO_R, girdle, \
    CONE | sh, AT(J_CHEST, F_CHEST, 0, 55, 0), top, J_NECK, neck
#define HANDS(sh, r0, r1)     CONE | MIR | FINE | sh, J_HAND, r0, J_TIP, r1
#define FEET(sh, r0, r1, r2)  CONE | MIR | sh, J_HEEL, r0, J_TOE, r1, \
                              BALL | MIR | FINE | sh, MIX(J_ANKLE, J_HEEL, 30), r2

static const u8 c_robot[] = {
    2, MAT_SILVER | SC_METAL << 4, MAT_DARK | SC_GLOSS << 4,
    LIMBS(S(0), 104, 86, 74, 68, 60, 52),
    TRUNK(S(0), 70, 125, 57, 118, 85, 140), SHOULDERS(S(0), 78, 129, 75),
    BALL | MIR | S(0), J_SHO, 92,
    BALL | MIR | FINE | S(1), J_KNEE, 94,
    BALL | MIR | FINE | S(1), J_ELB, 66,
    CONE | MIR | S(0), AT(J_HEAD, F_HEAD, 90, 110, -20), 8, AT(J_HEAD, F_HEAD, 190, 360, -60), 6,   /* antennae */
    EGG | IN(F_CHEST) | S(2), AT(J_CHEST, F_CHEST, 0, 30, 95), 150, 120, 70,                        /* chest plate */
    CONE | FINE | S(1), AT(J_CHEST, F_CHEST, -75, 90, 160), 11, AT(J_CHEST, F_CHEST, 75, 90, 160), 11,   /* vents */
    CONE | FINE | S(1), AT(J_CHEST, F_CHEST, -75, 40, 160), 11, AT(J_CHEST, F_CHEST, 75, 40, 160), 11,
    CONE | FINE | S(1), AT(J_CHEST, F_CHEST, -75, -10, 160), 11, AT(J_CHEST, F_CHEST, 75, -10, 160), 11,
    BALL | S(2), J_HEAD, 155,                                                                        /* helmet */
    EGG | IN(F_HEAD) | S(1), AT(J_HEAD, F_HEAD, 0, -12, 85), 118, 70, 85,                           /* visor */
    HANDS(S(1), 46, 36), FEET(S(1), 60, 49, 63), 0
};
/* Joint and head pieces are shared. Run only the visible print
   after the suit, chosen by the chest normal in camera space. */
static const u8 front_bones[] = {
    /* ribs, breastbone, hip bones */
    CONE | MIR | S(1), AT(J_CHEST, F_CHEST, 22, 120, 94), 13, AT(J_CHEST, F_CHEST, 105, 108, 70), 11,
    CONE | MIR | FINE | S(1), AT(J_CHEST, F_CHEST, 22, 62, 94), 13, AT(J_CHEST, F_CHEST, 117, 50, 70), 11,
    CONE | MIR | S(1), AT(J_CHEST, F_CHEST, 22, 4, 94), 13, AT(J_CHEST, F_CHEST, 129, -8, 70), 11,
    CONE | MIR | FINE | S(1), AT(J_CHEST, F_CHEST, 22, -54, 94), 13, AT(J_CHEST, F_CHEST, 141, -66, 70), 11,
    CONE | S(1), AT(J_CHEST, F_CHEST, 0, 150, 90), 14, AT(J_PELVIS, F_PELVIS, 0, 60, 85), 16,
    EGG | MIR | IN(F_PELVIS) | S(1), AT(J_PELVIS, F_PELVIS, 70, 30, 85), 58, 48, 20,
    0
};
static const u8 back_bones[] = {
    /* Reverse print, frame 3700. Shoulder blades taper inward, with
       three pairs of ribs below them and a broken line to the sacrum. */
    CONE | MIR | S(1), AT(J_CHEST, F_CHEST, 119, 136, -80), 46, AT(J_CHEST, F_CHEST, 42, 83, -96), 16,
    CONE | MIR | S(1), AT(J_CHEST, F_CHEST, 20, 45, -96), 14, AT(J_CHEST, F_CHEST, 151, 16, -62), 14,
    CONE | MIR | FINE | S(1), AT(J_CHEST, F_CHEST, 20, -10, -96), 14, AT(J_CHEST, F_CHEST, 145, -36, -59), 14,
    CONE | MIR | S(1), AT(J_CHEST, F_CHEST, 20, -65, -90), 14, AT(J_CHEST, F_CHEST, 131, -88, -55), 14,
    CONE | S(1), AT(J_CHEST, F_CHEST, 0, 166, -90), 19, AT(J_CHEST, F_CHEST, 0, -31, -95), 17,
    CONE | S(1), AT(J_CHEST, F_CHEST, 0, -96, -90), 19, AT(J_PELVIS, F_PELVIS, 0, 60, -92), 16,
    EGG | MIR | IN(F_PELVIS) | S(1), AT(J_PELVIS, F_PELVIS, 78, 26, -89), 69, 50, 21,
    0
};
static const u8 c_skeleton[] = {
    3, MAT_DARK | SC_MATTE << 4, MAT_BONE | SC_MATTE << 4 | PAINT, MAT_BONE | SC_MATTE << 4,
    LIMBS(S(0), 82, 54, 36, 44, 36, 28),
    TRUNK(S(0), 60, 105, 42, 88, 63, 102), SHOULDERS(S(0), 51, 94, 56),
    BALL | MIR | FINE | S(0), J_SHO, 52,
    /* long bones, painted down the middle of each limb */
    CONE | MIR | S(1), J_HIP, 30, J_KNEE, 24,
    BALL | MIR | FINE | S(1), MIX(J_HIP, J_KNEE, 97), 34,
    CONE | MIR | S(1), MIX(J_KNEE, J_ANKLE, 8), 24, J_ANKLE, 18,
    CONE | MIR | S(1), MIX(J_SHO, J_ELB, 8), 20, J_ELB, 17,
    CONE | MIR | S(1), MIX(J_ELB, J_HAND, 8), 17, J_HAND, 14,
    /* skull: pale mask with dark sockets */
    EGG | IN(F_HEAD) | S(2), J_HEAD, 92, 112, 102,
    EGG | IN(F_HEAD) | S(2), AT(J_HEAD, F_HEAD, 0, -85, 35), 60, 50, 60,
    BALL | MIR | S(0), AT(J_HEAD, F_HEAD, 36, 5, 86), 26,
    BALL | FINE | S(0), AT(J_HEAD, F_HEAD, 0, -40, 98), 12,
    HANDS(S(2), 34, 27), FEET(S(2), 46, 38, 48), 0
};
static const u8 c_mummy[] = {
    1, MAT_MUMMY | SC_MATTE << 4,
    LIMBS(S(0), 116, 90, 70, 76, 66, 56),
    TRUNK(S(0), 68, 142, 56, 134, 70, 145), SHOULDERS(S(0), 87, 133, 94),
    CONE | NOA | NOB | S(0), J_NECK, 75, J_HEAD, 75,
    EGG | IN(F_HEAD) | S(0), J_HEAD, 120, 140, 130,
    BALL | MIR | FINE | S(0), J_SHO, 78,
    CONE | MIR | S(0), J_HAND, 52, J_TIP, 48,
    CONE | MIR | S(0), J_HEEL, 64, J_TOE, 56, 0
};
static const u8 c_swimmer[] = {
    3, MAT_SKIN | SC_SKIN << 4, SC_GLOSS << 4 | SUIT, MAT_SILVER | SC_GLOSS << 4,
    LIMBS(S(0), 82, 54, 36, 44, 36, 28),
    TRUNK(S(1), 60, 105, 42, 88, 63, 102), SHOULDERS(S(1), 51, 94, 56),
    CONE | NOA | NOB | S(0), J_NECK, 45, J_HEAD, 45,
    BALL | MIR | FINE | S(0), J_SHO, 50,
    BALL | MIR | S(1), AT(J_CHEST, F_CHEST, 70, 50, 75), 62,
    BALL | MIR | FINE | S(0), J_KNEE, 54,
    EGG | IN(F_HEAD) | S(0), J_HEAD, 86, 112, 98,
    /* bathing cap: a shell over the crown and the back of the head */
    EGG | IN(F_HEAD) | S(1), AT(J_HEAD, F_HEAD, 0, 22, -16), 92, 104, 100,
    BALL | FINE | S(0), AT(J_HEAD, F_HEAD, 0, -30, 96), 16,                     /* nose */
    HANDS(S(0), 30, 23), FEET(S(2), 42, 34, 44), 0
};
/* a huge sweater that rises above the real shoulders, a small false head on top */
static const u8 c_athlete[] = {
    4, MAT_TRACK | SC_MATTE << 4, MAT_SKIN | SC_SKIN << 4, MAT_BONE | SC_MATTE << 4, MAT_WOOD | SC_MATTE << 4,
    LIMBS(S(0), 105, 85, 75, 68, 60, 52),
    TRUNK(S(0), 70, 125, 65, 150, 100, 165), SHOULDERS(S(0), 78, 152, 63),
    BALL | MIR | S(0), J_SHO, 105,
    /* stripes down the outside of the trousers */
    CONE | MIR | S(3), AT(J_HIP, F_PELVIS, 96, 0, 0), 30, AT(J_KNEE, F_PELVIS, 83, 0, 0), 26,
    CONE | MIR | S(3), AT(J_KNEE, F_PELVIS, 83, 0, 0), 26, AT(J_ANKLE, F_PELVIS, 69, 0, 0), 22,
    EGG | IN(F_CHEST) | S(0), AT(J_CHEST, F_CHEST, 0, 220, 0), 225, 140, 150,
    EGG | IN(F_HEAD) | S(1), AT(J_CHEST, F_CHEST, 0, 420, 10), 70, 85, 78,
    EGG | IN(F_HEAD) | S(0), AT(J_CHEST, F_CHEST, 0, 455, -8), 74, 62, 80,      /* cap */
    HANDS(S(1), 40, 31), FEET(S(2), 58, 48, 61), 0
};
static const u8 *const costumes[G_COUNT] = { c_robot, c_skeleton, c_mummy, c_swimmer, c_athlete };

static const u8 *point(const u8 *c, const Joints *j, int side, float s, V3 *out)
{
    const V3 *jt = &j->pelvis;
    int b = *c++, k = b & 31, f = (b >> 5) & 3;
    *out = jt[k >= J_SHO ? k + side : k];
    if (b & 0x80) {
        k = *c++;
        *out = vlerp(*out, jt[k >= J_SHO ? k + side : k], *c++ * (1 / 256.0f));
    } else if (f) {
        float u = 0.004f * s;
        *out = at(*out, &j->mp + (f - 1), (side ? -u : u) * (signed char)c[0], u * (signed char)c[1], u * (signed char)c[2]);
        c += 3;
    }
    return c;
}

static void dress(const Dancer *d, const Joints *j)
{
    static const u8 suit_mat[4] = { MAT_SUIT1, MAT_SUIT2, MAT_SUIT3, MAT_SILVER };
    const u8 *c = costumes[d->group], *q;
    float s = d->height, mm = 0.001f * s;
    int sh[4], i, n, op;
#ifdef ATW_ITEMS
    int rec;
#endif
    cur_light = r_dir_to_cam(d->light); cur_int = d->intensity;
    for (n = *c++, i = 0; i < n; i++) {
        int b = *c++;
        sh[i] = shade(b & SUIT ? suit_mat[d->variant & 3] : b & 15, (b >> 4) & 3, b & PAINT ? 0.10f * s : 0);
    }
    /* Borrow the warm centre ramp for the plate and helmet only.
       Keep the metal response and skip the bandage texture. */
    if(d->group==G_ROBOT){
        sh[2]=sh[0];
        if(d->spot){
            sh[2]=shade(MAT_SILVER,SC_METAL,0);
            shades[sh[2]].lut=r_lut(MAT_MUMMY,cur_int);
        }
    }
#ifdef ATW_ITEMS
    rec = -1;
#endif
    for (;;) {
        op = *c++;
        if (!op) {
            if (d->group != G_SKELETON || c != c_skeleton + sizeof c_skeleton) break;
            c = vdot(j->mc.z,vsub(r_cam.pos,j->chest)) < 0 ? back_bones : front_bones;
            continue;
        }
#ifdef ATW_ITEMS
        rec++;
#endif
        for (i = 0; i <= ((op & MIR) != 0); i++) {
            V3 a, b;
            Prim *p;
            int at0 = nprim;
            q = point(c, j, i, s, &a);
            p = prim(op & 3, sh[(op >> 4) & 3], a);
            p->ends = (u8)((op & 3) == CONE && !close_up ? op & (NOA | NOB) : 0);
#ifdef ATW_ITEMS
            p->item = (u16)((dancer_no - 1) * 1024 + (rec * 2 + i) * 4);
#endif
            p->ra = *q++ * mm;
            if ((op & 3) == CONE) {
                q = point(q, j, i, s, &b);
                p->b = r_to_cam(b); p->rb = *q++ * mm;
                p->key = (p->a.z + p->b.z) * 0.5f;
            } else if ((op & 3) == EGG) {
                const M3 *m = &j->mp + ((op >> 6) - 1);
                p->b = r_dir_to_cam(vscale(m->x, p->ra));
                p->c = r_dir_to_cam(vscale(m->y, *q++ * mm));
                p->d = r_dir_to_cam(vscale(m->z, *q++ * mm));
            }
            if (lod && (op & FINE)) nprim = at0;
        }
        c = q;
    }
}

void fig_add(const Dancer *d, const Pose *p)
{
    Joints j;
    int i;
#ifdef ATW_ITEMS
    dancer_no++;
#endif
    {
        /* how big is this dancer on screen, and is it on screen at all? */
        V3 c = r_to_cam(vadd(p->root, v3(0, 0.1f, 0)));
        float reach = 1.3f * d->height, w;
        if (c.z < -reach) return;
        w = r_cam.focal / (c.z < 0.3f ? 0.3f : c.z);
        if (c.z > reach) {
            if ((c.x - reach) * w > view_w / 2 || (c.x + reach) * w < -view_w / 2) return;
            if ((c.y - reach) * w * PIX_ASPECT > view_h / 2 || (c.y + reach) * w * PIX_ASPECT < -view_h / 2) return;
        }
        lod = 1.75f * d->height * w < 64.0f;
        close_up = c.z < 1.8f * d->height;
    }
    fig_joints(p, d->height, d->group, &j);
    dress(d, &j);
    /* contact shadows where the feet meet the ground */
    for (i = 0; i < 2; i++) {
        V3 m = vlerp(j.heel[i], j.toe[i], 0.5f);
        float lift = j.ankle[i].y - p->foot[i].y;       /* unused reach */
        (void)lift;
        blot(v3(m.x, j.heel[i].y - 0.05f * d->height, m.z), 0.13f * d->height, 0.21f * d->height, p->yaw + p->fyaw[i], 5);
    }
}

/* Draw the solid pixels of everything queued, near to far: what is hidden
   fails the depth test straight away.  Soft edge pixels are kept back; the
   set can be drawn next, behind the dancers, and fig_finish mixes the edges
   in over whatever ended up behind them. */
void fig_solid(void)
{
    int i, k, n = nprim;
    static u16 tmp[MAXPRIM];
    static int count[257];
    float zmin = 1e9f, zmax = -1e9f, sc;
    r_defer(1);
    if (!n) return;
    for (i = 0; i < n; i++) {
        if (prims[i].key < zmin) zmin = prims[i].key;
        if (prims[i].key > zmax) zmax = prims[i].key;
    }
    sc = zmax > zmin ? 255.99f / (zmax - zmin) : 0;
    memset(count, 0, sizeof count);
    for (i = 0; i < n; i++) { k = (int)((prims[i].key - zmin) * sc); tmp[i] = (u16)k; count[k + 1]++; }
    for (i = 0; i < 256; i++) count[i + 1] += count[i];
    for (i = 0; i < n; i++) order[--count[tmp[i] + 1]] = (u16)i;      /* within a bin, last queued first */
    for (k = 0; k < n; k++) {
        const Prim *p = &prims[order[k]];
        const Shade *s = &shades[p->shade];
#ifdef ATW_ITEMS
        r_item = p->item;
#endif
        if (p->type == P_CONE) r_cone(p->a, p->ra, p->b, p->rb, s, p->ends);
        else if (p->type == P_SPHERE) r_sphere(p->a, p->ra, s);
        else r_ellipsoid(p->a, p->b, p->c, p->d, s);
    }
}

/* contact shadows on the set under every dancer, then the soft edges */
void fig_finish(void)
{
    int i;
#ifdef ATW_ITEMS
    r_item = 0;
#endif
    for (i = 0; i < nblot; i++)
        r_shadow(blots[i].at, blots[i].rx, blots[i].rz, blots[i].yaw, blots[i].strength);
    r_defer(0);
    r_edges();
}
