/* vmath.c - small vector library */
#include <math.h>
#include "v.h"

#ifndef ATW_ASM
V3 v3(float x, float y, float z) { V3 r; r.x = x; r.y = y; r.z = z; return r; }
V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
V3 vscale(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
V3 vmad(V3 a, V3 b, float s) { return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s); }
#endif
float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 vcross(V3 a, V3 b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
float vlen(V3 a) { return (float)sqrt(vdot(a, a)); }
V3 vnorm(V3 a)
{
    float l = vlen(a);
    if (l < 1e-9f) return v3(0, 1, 0);
    return vscale(a, 1.0f / l);
}
V3 vlerp(V3 a, V3 b, float t) { return vmad(a, vsub(b, a), t); }
#ifndef ATW_ASM
V3 m3mul(const M3 *m, V3 v)
{
    return v3(m->x.x * v.x + m->y.x * v.y + m->z.x * v.z,
              m->x.y * v.x + m->y.y * v.y + m->z.y * v.z,
              m->x.z * v.x + m->y.z * v.y + m->z.z * v.z);
}
V3 m3tmul(const M3 *m, V3 v) { return v3(vdot(m->x, v), vdot(m->y, v), vdot(m->z, v)); }
#endif
void m3mm(M3 *o, const M3 *a, const M3 *b)
{
    M3 r;
    r.x = m3mul(a, b->x); r.y = m3mul(a, b->y); r.z = m3mul(a, b->z);
    *o = r;
}
void m3ident(M3 *m) { m->x = v3(1, 0, 0); m->y = v3(0, 1, 0); m->z = v3(0, 0, 1); }
/* rotation by a about axis 0, 1 or 2 (x, y, z) */
void m3rot(M3 *m, int axis, float a)
{
    float *f = &m->x.x, c = (float)cos(a), s = (float)sin(a);
    int i = (axis + 1) % 3 * 3, j = (axis + 2) % 3;
    m3ident(m);
    f[i + i / 3] = c; f[i + j] = s; f[j * 3 + i / 3] = -s; f[j * 4] = c;
}
float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
float smooth(float t)
{
    t = clampf(t, 0, 1);
    return t * t * (3 - 2 * t);
}
