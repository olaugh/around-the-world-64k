/* lampprog.c - what the lamp wall plays, read off the film.

   Ported line for line from lamps/program.py, which was fitted to the film
   lamp by lamp (tools/lampwall.py; the account is lamps/PROGRAM.md and the
   desk's cue list lamps/DESK.md).  It matches the film's lamp colour on
   about 78% of the lamp-frames the film lets us see.

   A cue list, one line per stretch of the film, played through seven
   primitives.  A cue names its primitive, a clock (origin frame and period
   in frames) and, where needed, a stripe shape and two strings of row
   colours (unlit, lit).

     REST     every lamp shows the colour of its row
     STRIPES  stripes of lit lamps that repeat every so many columns and travel
     CROSS    STRIPES with a red cross opening from the top centre once a period
     RINGS    red wall; pink by rows from top and bottom, back to red by rings
     LEVEL    red wall draining from the bottom up and refilling, once a period
     RAINBOW  a diamond grows from the bottom centre, each lamp violet to red
     FADE     the whole wall mixed from three slow faders (red, green, blue)
     HOLD     the cue before, frozen at this cue's origin

   Columns count from the audience's left, rows from the TOP of the wall. */
#include <math.h>
#include "lampprog.h"

#define FPB   12.3670542f            /* film frames in a beat: 1500 / 121.29 */
#define BEAT0 37.6125f               /* film frame of beat 0 */
#define BAR   (4 * FPB)

enum { REST, STRIPES, CROSS, RINGS, LEVEL, RAINBOW, FADE, HOLD };

/* row colours, top row first */
static const char rows[10][6] = { "BBBBB", "BBBB.", "WWWWW", "RRRRR", ".....", "CCCCC", "GGGGG", "BVP..", "RPRR.", "BVVVV" };
enum { BLUE, WASH, WHITE, RED, DARK, TEAL, GREEN, A_OFF, A_ON, LILAC };

/* stripe shapes, positions in quarter columns */
enum { ZIG10, ZIG11, CHASE6, ARROWR, ARROWL };
static const u8 s_ncol[5] = { 34, 11, 6, 4, 4 };
static const u8 s_flags[5] = { 0x28, 0x28, 0x03, 0x14, 0x04 };     /* 1 step, 2 hold, 4 glow, 8 weak, 16 to the right */
static const u8 s_cen[5][5] = { {20, 20, 10, 0, 0}, {0, 0, 11, 22, 22}, {22, 4, 4, 12, 0}, {2, 6, 10, 6, 2}, {10, 6, 2, 6, 10} };
static const u8 s_rep[5][5] = { {40, 40, 20, 40, 40}, {44, 44, 22, 44, 44}, {24, 12, 12, 24, 24}, {20, 20, 20, 20, 20}, {20, 20, 20, 20, 20} };
static const u8 s_half[5][5] = { {2, 6, 4, 10, 8}, {2, 6, 4, 10, 8}, {4, 2, 2, 6, 0}, {4, 4, 4, 4, 4}, {4, 4, 4, 4, 4} };

/* the cue list: first frame, primitive, shape, unlit, lit, origin, period */
typedef struct { short first; u8 prim, shape, unlit, lit; float org, per; } LCue;
static const LCue cues[] = {
    {   25, CROSS,   ZIG10,  BLUE,  TEAL,  BEAT0 - 7.3f - BAR, BAR },
    {  125, CROSS,   ZIG10,  BLUE,  GREEN, BEAT0 - 4.3f,       BAR },
    {  413, CROSS,   ZIG10,  BLUE,  GREEN, BEAT0 - 3.1f,       BAR },
    {  624, REST,    0,      WHITE, 0,     0, 0 },
    {  627, REST,    0,      BLUE,  0,     0, 0 },
    { 1155, REST,    0,      WASH,  0,     0, 0 },
    { 1418, STRIPES, CHASE6, A_OFF, A_ON,  1416.605f, 12.98f },
    { 1515, STRIPES, CHASE6, A_OFF, A_ON,  1509.305f, 12.98f },
    { 1808, HOLD,    0,      0,     0,     1807.35f, 0 },
    { 1815, RINGS,   0,      0,     0,     1807.61f, 18.85f },
    { 1932, RINGS,   0,      0,     0,     1917.95f, 18.85f },
    { 1966, RINGS,   0,      0,     0,     1958.41f, 18.85f },
    { 2039, REST,    0,      RED,   0,     0, 0 },
    { 2204, STRIPES, ARROWR, DARK,  LILAC, 2203.25f, 11.5f },
    { 2804, LEVEL,   0,      0,     0,     2793.3f, 25.7f },
    { 2957, HOLD,    0,      0,     0,     2957.0f, 0 },
    { 3200, FADE,    0,      0,     0,     3200.0f, 8 * FPB },
    { 3398, STRIPES, ARROWR, DARK,  WHITE, 3397.4f, 11.5f },
    { 3445, STRIPES, ARROWR, DARK,  WHITE, 3439.825f, 11.5f },
    { 3547, STRIPES, ARROWL, DARK,  WHITE, 3546.2f, 11.5f },
    { 3600, REST,    0,      BLUE,  0,     0, 0 },
    { 3995, STRIPES, ZIG11,  BLUE,  TEAL,  3982.18f, 18.0f },
    { 4369, HOLD,    0,      0,     0,     4369.0f, 0 },
    { 4391, RAINBOW, 0,      0,     0,     4316.7f, 8 * FPB },
    { 4787, RAINBOW, 0,      0,     0,     4760.0f, 8 * FPB },
    { 4834, FADE,    0,      0,     0,     0, 0 }
};
#define NCUES ((int)(sizeof cues / sizeof cues[0]))

/* RAINBOW */
#define RB_STEP (1.0f / 18.0f)
#define RB_ON   0.51f
static const char rb_seq[8] = "VBCGYOR";
static const u8 rb_age[6] = { 21, 46, 51, 62, 81, 97 };            /* 256ths of the period */

/* FADE: faders as (frame, level in 32nds) joined by straight lines */
static const short fade_r[][2] = {
    {3200, 0}, {4834, 0}, {4983, 0}, {4988, 26}, {5034, 29}, {5069, 0}, {5120, 0}, {5121, 12}, {5130, 23}, {5133, 23},
    {5145, 9}, {5167, 0}, {5207, 0}, {5208, 9}, {5235, 26}, {5274, 22}, {5320, 2}, {5343, 8}, {5375, 33}, {5376, 22},
    {5453, 24}, {5494, 12}, {5512, 14}, {5557, 3}, {5706, 1}, {5748, 34}, {5840, 30}, {5846, 26}, {5857, 2}, {5911, 1},
    {5932, 28}, {6013, 28} };
static const short fade_g[][2] = {
    {3200, 19}, {3216, 23}, {3237, 26}, {3240, 32}, {3275, 33}, {3277, 31}, {3288, 22}, {3299, 19},
    {4834, 0}, {5061, 0}, {5086, 24}, {5120, 11}, {5121, 0}, {5148, 0}, {5179, 16}, {5201, 0}, {5242, 2}, {5315, 22},
    {5375, 33}, {5376, 20}, {5396, 18}, {5432, 0}, {5506, 6}, {5564, 14}, {5581, 30}, {5586, 18}, {5629, 8}, {5654, 10},
    {5658, 17}, {5703, 13}, {5718, 2}, {5738, 7}, {5755, 22}, {5765, 21}, {5780, 34}, {5820, 14}, {5842, 11}, {5860, 20},
    {5901, 14}, {5915, 2}, {6013, 2} };
static const short fade_b[][2] = {
    {3200, 61}, {3237, 48}, {3245, 15}, {3270, 11}, {3279, 50}, {3299, 64},
    {4834, 0}, {4983, 0}, {4984, 44}, {5003, 5}, {5016, 0}, {5103, 0}, {5130, 37}, {5163, 0}, {5246, 0}, {5271, 55},
    {5298, 61}, {5315, 16}, {5326, 0}, {5375, 0}, {5376, 10}, {5405, 2}, {5456, 1}, {5514, 54}, {5561, 33}, {5568, 16},
    {5586, 10}, {5613, 51}, {5653, 30}, {5665, 0}, {5700, 0}, {5725, 34}, {5739, 13}, {5760, 2}, {5801, 2}, {5811, 22},
    {5826, 96}, {5843, 28}, {5861, 1}, {5902, 0}, {5925, 42}, {5937, 15}, {5960, 1}, {5992, 1}, {6013, 9} };
static const u8 blue_gain[10] = { 6, 6, 6, 15, 15, 15, 10, 10, 10, 10 };

static float wrap(float x, float per) { return x - per * (float)floor(x / per); }

static int lit(float t, float per, int shape, int col, int row)
{
    float x = wrap(t, per) * s_ncol[shape] / per, d;
    int rep = s_rep[shape][row];
    if (s_flags[shape] & 1) x = (float)floor(x);
    d = wrap(4.0f * (col + (s_flags[shape] & 16 ? -x : x)) - s_cen[shape][row], (float)rep);
    if (d > rep - d) d = rep - d;
    return d < s_half[shape][row];
}

/* 0 unlit, 1 lit, 2 red (a second step of drive, or the ember of a lamp gone out) */
static int stripes(float t, float per, int shape, int col, int row)
{
    int f = s_flags[shape];
    if ((f & 8) && row == 2 && (col == 0 || col == 1 || col == 3)) return 1;
    if (f & 2) {
        float step = per / s_ncol[shape];
        if (wrap(t, per) < step && lit(t - step, per, shape, col, row)) return 2;
    }
    if (lit(t, per, shape, col, row)) return 1;
    if (f & 4) {
        if (lit(t - 1, per, shape, col, row)) return 1;
        if (lit(t - 2, per, shape, col, row) || lit(t - 3, per, shape, col, row)) return 2;
    }
    return 0;
}

static float fader(const short (*k)[2], int n, float frame)
{
    int i = 1;
    while (i < n - 1 && k[i][0] < frame) i++;
    if (frame <= k[i - 1][0]) return k[i - 1][1] / 32.0f;
    if (frame >= k[i][0]) return k[i][1] / 32.0f;
    return (k[i - 1][1] + (k[i][1] - k[i - 1][1]) * (frame - k[i - 1][0]) / (float)(k[i][0] - k[i - 1][0])) / 32.0f;
}

int lamp_fade(float frame, int col, int row, float *rgb)
{
    int i = NCUES - 1, c;
    while (i > 0 && cues[i].first > frame) i--;
    if (cues[i].prim != FADE) return 0;
    if (cues[i].per > 0) frame = cues[i].org + wrap(frame - cues[i].org, cues[i].per);
    rgb[0] = fader(fade_r, sizeof fade_r / sizeof fade_r[0], frame);
    rgb[1] = fader(fade_g, sizeof fade_g / sizeof fade_g[0], frame) * (1.0f - 0.05f * row);
    rgb[2] = fader(fade_b, sizeof fade_b / sizeof fade_b[0], frame) * blue_gain[col] / 10.0f;
    for (c = 0; c < 3; c++) if (rgb[c] > 1) rgb[c] = 1;
    return 1;
}

char lamp_class(float frame, int col, int row)
{
    int i = NCUES - 1, prim, k;
    float t, per, u;
    const LCue *q;
    while (i > 0 && cues[i].first > frame) i--;
    if (cues[i].prim == HOLD) { frame = cues[i].org; i--; }
    q = &cues[i]; prim = q->prim; per = q->per;
    if (prim == REST) return rows[q->unlit][row];
    if (prim == FADE) return '*';                   /* the caller mixes it: lamp_fade() */
    t = frame - q->org;
    if (prim == CROSS) {
        int s = (int)(wrap(t, per) * 8 / per);
        if (s <= 4) {
            int across = row == s, down = col == 4 - s || col == 5 + s;
            if (across && down) return 'W';
            if (across || down) return 'R';
        }
        prim = STRIPES;
    }
    if (prim == STRIPES) {
        if (q->shape == CHASE6 && col == 9 && (row == 1 || row == 2)) return 'B';
        k = stripes(t, per, q->shape, col, row);
        return k == 1 ? rows[q->lit][row] : k == 2 ? 'R' : rows[q->unlit][row];
    }
    t = wrap(t, per) / per;
    if (prim == RINGS) {
        int d = row < 2 ? row : 4 - row, e = col < 5 ? col : 9 - col, m;
        u = t * 7;
        if (u < d) return u >= e ? '.' : 'R';
        if (e < 3) { m = d < e ? d : e; return u < 2 + m ? 'P' : 'R'; }
        m = d < e - 2 ? d : e - 2;
        return u < 4 + m ? 'P' : 'R';
    }
    if (prim == LEVEL) {
        float d = t < 0.5f ? t : 1 - t, v = 0;
        if (d < 9.5f / 25.7f) v = 1 - d / (9.5f / 25.7f);
        v += 0.29f * (4 - row) + (col == 4 || col == 5 ? 0.20f : 0);
        return v >= 0.25f ? 'R' : '.';
    }
    {   /* RAINBOW */
        int dc = col > 4 ? col - 5 : 4 - col;
        float age = wrap(t - RB_STEP * (dc - row), 1.0f), qa;
        if (age >= RB_ON) return row == 0 ? 'R' : '.';
        qa = (age + 0.5f * RB_STEP * dc) * 256;
        k = 0;
        while (k < 6 && qa >= rb_age[k]) k++;
        return rb_seq[k];
    }
}
