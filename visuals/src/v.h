/* v.h - shared types, vector maths and the public interface of the
   Around the World visuals.  Portable C89: builds with Open Watcom for
   DOS and with any host compiler for previews. */
#ifndef V_H
#define V_H

typedef unsigned char  u8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned int   u32;
typedef signed int     s32;

#define SW 320
#define SH 200
#define PIX_ASPECT (5.0f / 6.0f)   /* 320x200 shown at 4:3: pixels are tall */
#define PI 3.14159265358979f

typedef struct { float x, y, z; } V3;
typedef struct { V3 x, y, z; } M3;     /* three axis vectors (columns) */

V3    v3(float x, float y, float z);
V3    vadd(V3 a, V3 b);
V3    vsub(V3 a, V3 b);
V3    vscale(V3 a, float s);
V3    vmad(V3 a, V3 b, float s);       /* a + b*s */
float vdot(V3 a, V3 b);
V3    vcross(V3 a, V3 b);
float vlen(V3 a);
V3    vnorm(V3 a);
V3    vlerp(V3 a, V3 b, float t);
V3    m3mul(const M3 *m, V3 v);        /* x*m.x + y*m.y + z*m.z */
V3    m3tmul(const M3 *m, V3 v);       /* dot with each axis */
void  m3mm(M3 *o, const M3 *a, const M3 *b);
void  m3ident(M3 *m);
void  m3rot(M3 *m, int axis, float a);  /* rotation about x (0), y (1) or z (2) */
#define m3rotx(m, a) m3rot(m, 0, a)
#define m3roty(m, a) m3rot(m, 1, a)
#define m3rotz(m, a) m3rot(m, 2, a)
float clampf(float x, float lo, float hi);
float smooth(float t);                 /* smoothstep on 0..1, clamped */

#endif
