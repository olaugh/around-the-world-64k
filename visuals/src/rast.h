/* rast.h - the software renderer.

   Two families of primitive share one frame buffer and one 16-bit depth
   buffer (depth is stored as scaled 1/z, larger = nearer):

   - convex polygons for the set (flat, Gouraud, perspective textured)
   - analytic "blobs" for the dancers: spheres, ellipsoids and round cones
     (two spheres and the cone between them), drawn as exact screen-space
     shapes with distance-based antialiasing and lit-sphere shading.

   The palette is 16 materials x 16 levels (index = material*16 + level).
   Every pixel is written as  lut[level + dither]  where level is 0..255,
   so intensity scaling, the material and the dither all cost one lookup. */
#ifndef RAST_H
#define RAST_H
#include "v.h"

/* Optional preview with a smaller viewport inside the same VGA buffer.
   Logical size varies, pitch stays SW. The default uses the full screen. */
#ifdef ATW_ADAPT
extern int view_w,view_h;
#else
#define view_w SW
#define view_h SH
#endif
#define ZNEAR   0.20f
#define ZSCALE  (60000.0f * ZNEAR)        /* depth value = ZSCALE / z */

#define NMAT    16
#define R_SET_COLOURS (7 * 16)             /* palette entries below this are the set's materials (pal.h):
                                              a shadow darkens those and leaves a dancer's foot alone */
#define NINT    17                         /* intensity steps 0..16 */

/* shading classes: how a surface answers the light */
enum { SC_MATTE, SC_SKIN, SC_GLOSS, SC_METAL, SC_COUNT };

#define BANK_K  32                         /* light elevations per class */
#define BANK_N  64                         /* texels across */
#define BANK_R  30.0f                      /* radius of the unit disc in texels */

extern u8  r_fb[SW * SH];
extern u16 r_zb[SW * SH];
extern u8  r_lum[256];                     /* luminance of each palette entry */
#ifdef ATW_DEV
extern long r_stat_pix, r_stat_prims;      /* counters for profiling */
#define STAT(x) (x)
#else
#define STAT(x) ((void)0)
#endif

/* ATW_ITEMS (analysis builds only, see tools/hints.sh): every pixel
   remembers which item drew it, and every item counts the pixels it
   visited, so that parts which never show can be found and left out. */
#ifdef ATW_ITEMS
#define R_SET_ITEM 20480                   /* dancer*1024 + (record*2 + side)*4 + part below this, */
#define R_NITEMS (R_SET_ITEM + 256)        /* then the pieces of the set as stage.c numbers them */
extern u16  r_item;                        /* the item being drawn; 0 is the set */
extern u16  r_item_buf[SW * SH];           /* who owns each pixel */
extern long r_item_visits[R_NITEMS];       /* pixels each item went over */
extern u8   r_item_edge[R_NITEMS];         /* it mixed a soft edge pixel into the picture */
#define OWN(px)    (r_item_buf[(px) - r_fb] = r_item)
#define VISITS(n)  (r_item_visits[r_item] += (n))
#else
#define OWN(px)    ((void)0)
#define VISITS(n)  ((void)0)
#endif

/* camera */
typedef struct {
    V3    pos;
    M3    m;          /* x = right, y = up, z = forward */
    float focal;      /* in pixels, for the 320 wide frame */
    float cx, cy;     /* principal point in pixels (usually 160,100) */
} Camera;
extern Camera r_cam;
void r_camera(V3 pos, V3 target, float roll, float focal);
V3   r_to_cam(V3 world);                   /* world -> camera space */
V3   r_dir_to_cam(V3 dir);

void r_init(void);                         /* build tables (slow, once) */
void r_begin(u8 clear);                    /* clear colour and depth */
#define NSETS 8
void r_select(int slot);
void r_keep(void);
void r_restore(void);
void r_record(void);
void r_finish(void);
int r_lamp(int i, int state, const u8 *lut);
void r_record_end(int i);
void r_set_lum(const u8 *pal);             /* call after changing the palette */

const u8 *r_lut(int mat, int intensity);   /* intensity 0..16 */
/* The lamp wall's own colours: six ramps of eight levels, sharing the 48
   palette entries of the three lamp materials (R_LAMP_BASE + ramp*8 + level). */
#define R_LAMP_BASE 64
const u8 *r_lut8(int ramp, int intensity);
const u8 *r_dither(int intensity);

/* --- polygons (camera space) ------------------------------------------- */
typedef struct { float x, y, z, u, v; } PV;
enum {
    RP_FLAT,     /* level = v[0].u                                   */
    RP_GOUR,     /* level = u, interpolated linearly on screen        */
    RP_TEX,      /* 256x256 wrapped texture of levels, perspective    */
    RP_SPRITE,   /* 64x64 clamped texture, level 0 is transparent     */
    RP_DARKEN    /* multiply what is there (shadows): level = v[0].u   */
};
void r_poly(const PV *v, int n, int mode, const u8 *lut, const u8 *tex);
/* Holes: RECORD makes the next textured polygon leave its outline behind,
   USE makes textured polygons skip the outline left, FORGET drops it.  For
   a flat thing lying over another, seen from above. */
enum { R_HOLE_USE = 1, R_HOLE_RECORD = 2, R_HOLE_FORGET = 4 };
void r_hole(int flags);
/* a small square of 64x64 clamped texture seen nearly face on, four corners */
void r_sprite(const PV *v, const u8 *lut, const u8 *tex);

/* --- blobs (camera space) ---------------------------------------------- */
typedef struct {
    const u8 *lut;       /* r_lut(material, intensity) */
    const u8 *dith;      /* r_dither(intensity)        */
    int       cls;       /* SC_*                        */
    V3        light;     /* unit vector toward the key light, camera space */
    float     zbias;     /* metres toward the eye, for paint on a surface */
    float     band;      /* metres between dark wraps along a limb, 0 = none */
    /* derived by r_shade_prepare */
    int       k;         /* bank elevation */
    float     lx, ly;    /* in-plane light direction on screen (y up) */
} Shade;
void r_shade_prepare(Shade *s);
/* While deferring, blobs put their partly covered pixels aside; r_edges
   mixes them in, last drawn first.  So: draw blobs near to far, then call
   r_edges once everything solid is down. */
void r_defer(int on);
void r_edges(void);
void r_sphere(V3 c, float r, const Shade *s);
/* ends: 0x40 leaves out the sphere at a, 0x80 the one at b, when the
   caller knows another primitive covers that end */
void r_cone(V3 a, float ra, V3 b, float rb, const Shade *s, int ends);
/* ellipsoid with half-axis vectors ax, ay, az (camera space, not unit) */
void r_ellipsoid(V3 c, V3 ax, V3 ay, V3 az, const Shade *s);
/* soft dark ellipse on a horizontal plane (contact shadow), world space */
void r_shadow(V3 centre, float rx, float rz, float yaw, int strength);

#endif
