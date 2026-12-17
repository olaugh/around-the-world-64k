/* show.c - the film: where the cuts fall, where the camera is, who is on
   stage and how the lights are set, for any moment of the 241.6 seconds. */
#include <math.h>
#include <string.h>
#include "rast.h"
#include "pal.h"
#include "stage.h"
#include "fig.h"
#include "dance.h"
#include "show.h"
#include "lampprog.h"

/* first frame of each shot at 25 fps; shot 0 is the black leader */
static const short cuts[40] = {
    0, 25, 125, 413, 630, 674, 728, 780, 881, 970, 1155, 1330, 1381, 1515, 1627, 1932,
    1966, 2039, 2201, 2441, 2751, 2804, 2877, 3122, 3445, 3742, 3931, 3977, 4273, 4376,
    4576, 4782, 4978, 5121, 5208, 5316, 5376, 5655, 6014, 6040
};

int show_start(int shot) { return cuts[shot]; }

int show_shot(double frame)
{
    int i;
    for (i = 0; i < 38; i++) if (frame < cuts[i + 1]) return i;
    return 38;
}

/* music time in beats from the first attack (121.29 BPM) */
double show_beats(double seconds) { return (seconds - 1.5045) * 121.29 / 60.0; }

/* ------------------------------------------------------------- cameras */

/* Keys are stored packed (see shots_data.h) and opened out once. */
#include "shots_data.h"
static short cam_keys[NKEYS + 1][9];   /* frame, position, look-at, roll, focal */

void show_init(void)
{
    const signed char *p = (const signed char *)cam_data;
    int c, i, v;
    for (c = 0; c < 9; c++)
        for (v = 0, i = 0; i < NKEYS; i++) {
            int d = *p++;
            if (d == -128) { d = (u8)p[0] | p[1] << 8; p += 2; }
            v += d;
            cam_keys[i][c] = (short)v;
        }
    cam_keys[NKEYS][0] = 32767;
}

static float cr(float a, float b, float c, float d, float t)
{
    /* Catmull-Rom through b..c */
    return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}

void show_camera(double frame)
{
    static const float unit[8] = { 1 / 64.0f, 1 / 64.0f, 1 / 64.0f, 1 / 64.0f, 1 / 64.0f, 1 / 64.0f, 1 / 256.0f, 1 };
    int shot = show_shot(frame), lo = cuts[shot], hi = cuts[shot + 1], i, a = 0;
    const short *k0, *k1, *km, *kp;
    float t, v[8];
    /* the last key at or before this frame, its neighbours while they are
       in the same shot: never blend across a cut */
    while (cam_keys[a + 1][0] <= frame) a++;
    k0 = k1 = cam_keys[a];
    if (k0[9] < hi && k0[0] >= lo) k1 = k0 + 9;
    km = (a > 0 && k0[-9] >= lo) ? k0 - 9 : k0;
    kp = k1[9] < hi ? k1 + 9 : k1;
    t = k1 != k0 ? (float)((frame - k0[0]) / (k1[0] - k0[0])) : 0;
    for (i = 0; i < 8; i++) v[i] = cr(km[i + 1], k0[i + 1], k1[i + 1], kp[i + 1], t) * unit[i];
    r_camera(v3(v[0], v[1], v[2]), v3(v[3], v[4], v[5]), v[6], v[7]);
}

/* -------------------------------------------------------------- lights */

/* A cue is the state of the lighting desk: the colour of the wash that
   floods the stage, the warm key on the centre, three lamp colours, and how
   much of the key reaches the dancers.  The sixteen palette ramps follow
   from the cue and each material's own colour. */
typedef struct {
    u8 wash[3], key[3], lamp[3][3];
    u8 centre;         /* 0..255: how far the centre group is in the key */
    u8 dancers;        /* 0..255: how far everyone else is in the key */
    u8 mode;           /* lamp sequencer programme */
} CueSpec;

enum { LM_ACCENT, LM_STEADY, LM_SWEEP, LM_SCATTER, LM_ROWS, LM_OUT, LM_CLUSTER, LM_MIX };

static const CueSpec cues[] = {
    /* 0 blue opening: blue wash, warm wood, red accents on the beat */
    { { 48, 132, 255}, {255, 176,  88}, {{ 16,  84, 255}, { 12, 170, 190}, {232,  36,  16}},  40,  10, LM_ACCENT },
    /* 1 warm: the centre in amber, blue lamps behind */
    { { 60, 110, 255}, {255, 190, 120}, {{ 24,  96, 255}, { 20, 190, 150}, {255, 120,  40}}, 235, 120, LM_SCATTER },
    /* 2 red lamps, cold dancers */
    { { 70, 130, 255}, {255, 150,  90}, {{240,  36,  20}, {255, 110,  60}, {150,  90, 255}}, 150,  40, LM_STEADY },
    /* 3 pink */
    { {120, 110, 255}, {255, 170, 150}, {{255,  70, 160}, {230,  60, 255}, {255, 150, 120}}, 200, 110, LM_SWEEP },
    /* 4 green */
    { { 90, 200, 140}, {255, 200, 120}, {{ 40, 220,  60}, { 20, 180, 120}, {200, 255, 100}}, 220, 140, LM_STEADY },
    /* 5 violet and white: the finale */
    { {110, 110, 255}, {255, 220, 190}, {{120,  90, 255}, {200, 120, 255}, {255, 255, 255}}, 245, 200, LM_ROWS },
    /* 6 deep blue, mixed line */
    { { 20,  60, 255}, {200, 170, 255}, {{ 16,  40, 255}, { 90, 110, 255}, {200, 220, 255}},  90,  20, LM_SCATTER },
    /* 7 lights out: only the lamps */
#define CUE_OUT 7
    { {  8,  14,  40}, { 60,  40,  30}, {{200,  50,  20}, {120,  30,  20}, {255, 120,  60}},  20,   0, LM_OUT },
    /* 8 spot: the stage dark, the centre group in pink-white, pale lamps in clusters */
    { { 10,  22,  70}, {255, 200, 200}, {{ 60,  14,  10}, {235, 225, 255}, {255, 150, 130}}, 255,  10, LM_CLUSTER },
    /* 9 night: plain blue wall, blue floor, a warm pool on the drum and the inner wall */
    { { 40, 100, 255}, {255, 190, 120}, {{ 40, 120, 255}, {120, 160, 255}, { 40, 220, 150}}, 220,  20, LM_STEADY },
    /* 10 mixed: every lamp its own colour, changing */
    { { 50,  90, 200}, {255, 180, 110}, {{120, 190, 255}, {255,  70, 170}, {255, 110,  50}}, 200,  30, LM_MIX },
    /* 11 amber: the company in warm front light, the wall resting dim with a colour wave */
    { {120, 110, 200}, {255, 190, 110}, {{140,  70,  30}, {255, 220,  60}, {200,  90, 255}}, 240, 200, LM_SWEEP },
    /* 12 orange wall, pink floor */
    { {170, 110, 200}, {255, 180, 120}, {{255,  90,  30}, {255,  60, 150}, {255, 200, 120}}, 240, 180, LM_SWEEP }
};
#define NCUES ((int)(sizeof cues / sizeof cues[0]))

/* each material's own colour, and whether it belongs to the centre group */
static const u8 albedo[16][4] = {
    { 30,  34,  46, 0}, {150, 165, 205, 0}, {235, 125,  40, 2}, {105, 110, 160, 0},
    {  0,   0,   0, 3}, {  0,   0,   0, 3}, {  0,   0,   0, 3}, {245, 240, 228, 1},
    {235, 245, 255, 0}, { 30,  30,  42, 0}, {195, 205, 225, 0}, {225, 165, 135, 0},
    {235,  40,  50, 0}, { 50, 120, 240, 0}, {245, 185,  50, 0}, { 95,  88, 115, 0}
};

static void cue_build(Cue *q, const CueSpec *c, float level)
{
    int m, k;
    for (m = 0; m < 16; m++) {
        Ramp *r = &q->m[m];
        int grp = albedo[m][3];
        if (grp == 3) {
            /* a lamp: its own colour from black through to a pale core */
            const u8 *l = c->lamp[m - MAT_LAMPA];
            for (k = 0; k < 3; k++) {
                r->c[0][k] = (u8)(l[k] * level * 0.10f);
                r->c[1][k] = (u8)(l[k] * level * 0.92f);
                r->c[2][k] = (u8)((l[k] + (255 - l[k]) * 0.45f) * level);
            }
        } else {
            /* wood always sits in the key; the centre group and the rest by the cue */
            float f = grp == 2 ? 0.92f : (grp == 1 ? c->centre : c->dancers) / 255.0f;
            float dim = grp == 2 && c->mode == LM_CLUSTER ? 0.12f : 1.0f;
            for (k = 0; k < 3; k++) {
                float light = c->wash[k] * (1 - f) + c->key[k] * f;
                float a = albedo[m][k] / 255.0f, v;
                r->c[0][k] = (u8)(a * c->wash[k] * 0.06f * level);
                v = a * light * 0.98f * level * dim;
                r->c[1][k] = (u8)(v > 255 ? 255 : v);
                v = (a * 0.55f + 0.45f) * light * 1.25f * level * dim;
                r->c[2][k] = (u8)(v > 255 ? 255 : v);
            }
        }
    }
}


/* which cue each shot plays in (index = shot number, 0 and 38 are black) */
static const u8 shot_cue[39] = {
    0, 0, 0, 1, 1, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10, 2, 3, 3, 8, 6,
    6, 2, 2, 2, 6, 6, 6, 9, 9, 9, 11, 11, 6, 5, 12, 4, 5, 5, 7
};
/* lighting changes inside a shot: from this frame, this cue */
static const short cue_change[][2] = { {1418, 10}, {3200, 9}, {4830, 6} };


static u8 wall[6][3];                  /* the wall's six colours this frame */

/* What the film's wall shows (lampprog.c), as six colours and a level per
   lamp.  Lamp k of lamp_state[] is column k % 10 from the audience's left,
   row k / 10 from the BOTTOM. */
static void wall_lamps(float frame)
{
    static const char name[10] = "ROYGCBVPW";
    static const u8 rgb[9][3] = { {235, 26, 18}, {240, 146, 52}, {250, 232, 104}, {24, 240, 57}, {38, 220, 245},
                                  { 32, 100, 245}, {155, 72, 250}, {250, 76, 188}, {232, 203, 250} };
    char cl[50];
    int n[9], slot[9], i, k, used = 0;
    float m[3];
    if (lamp_fade(frame, 0, 0, m)) {
        /* the faders: six ramps, three column groups (as their blue reads) by the top and bottom of the wall */
        static const u8 gcol[3] = { 0, 3, 6 };
        for (k = 0; k < 6; k++) {
            float v;
            lamp_fade(frame, gcol[k >> 1], k & 1 ? 3 : 1, m);
            v = m[0] > m[1] ? m[0] : m[1];
            if (m[2] > v) v = m[2];
            for (i = 0; i < 3; i++) wall[k][i] = (u8)(v > 0.01f ? m[i] / v * 255 : 0);
        }
        for (k = 0; k < 50; k++) {
            int col = k % 10, row = 4 - k / 10, g = col < 3 ? 0 : col < 6 ? 1 : 2;
            float v;
            lamp_fade(frame, col, row, m);
            v = m[0] > m[1] ? m[0] : m[1];
            if (m[2] > v) v = m[2];
            lamp_state[k] = (u8)((g * 2 + (row >= 3)) * 32 + (v < 0.15f ? 0 : (int)(v * 15 + 1.5f) > 16 ? 16 : (int)(v * 15 + 1.5f)));
        }
        return;
    }
    for (i = 0; i < 9; i++) n[i] = 0;
    for (k = 0; k < 50; k++) {
        cl[k] = lamp_class(frame, k % 10, 4 - k / 10);
        for (i = 0; i < 9; i++) if (cl[k] == name[i]) n[i]++;
    }
    /* the six most used colours get ramps; the rest take the nearest on the wheel */
    for (i = 0; i < 9; i++) slot[i] = -1;
    while (used < 6) {
        int best = -1;
        for (i = 0; i < 9; i++) if (slot[i] < 0 && n[i] && (best < 0 || n[i] > n[best])) best = i;
        if (best < 0) break;
        slot[best] = used;
        for (i = 0; i < 3; i++) wall[used][i] = rgb[best][i];
        used++;
    }
    for (k = 0; k < 50; k++) {
        int c = 0, s;
        while (c < 9 && cl[k] != name[c]) c++;
        if (c == 9) { lamp_state[k] = 0; continue; }
        s = slot[c];
        for (i = 1; s < 0 && i < 5; i++) {
            if (c < 8 && slot[(c + i) & 7] >= 0) s = slot[(c + i) & 7];
            else if (c < 8 && slot[(c + 8 - i) & 7] >= 0) s = slot[(c + 8 - i) & 7];
        }
        lamp_state[k] = (u8)((s < 0 ? 0 : s) * 32 + 15);
    }
}

/* The wall's six colours into the palette: eight steps each, black through
   the colour to a pale core (levels 1, 3 .. 15 of a full ramp). */
static void wall_palette(int level)
{
    static const u8 own[8] = { 49, 96, 142, 189, 236, 204, 172, 141 }, white[8] = { 0, 0, 0, 0, 0, 38, 77, 115 };
    int h, k, i;
    for (h = 0; h < 6; h++)
        for (k = 0; k < 8; k++) {
            u8 *e = pal_rgb + (R_LAMP_BASE + h * 8 + k) * 3;
            for (i = 0; i < 3; i++) e[i] = (u8)((((wall[h][i] * own[k] + 255 * white[k]) >> 8) * level) >> 8);
            r_lum[R_LAMP_BASE + h * 8 + k] = (u8)((e[0] * 77 + e[1] * 150 + e[2] * 29) >> 8);
        }
}

void show_lights(double seconds)
{
    double frame = seconds * 25.0;
    int shot = show_shot(frame), i;
    CueSpec cs;
    const CueSpec *c = &cs;
    Cue q;
    float level = 1.0f;
    cs = cues[shot_cue[shot] < NCUES ? shot_cue[shot] : 0];
    for (i = 0; i < 3; i++)
        if (frame >= cue_change[i][0] && show_shot(cue_change[i][0]) == shot) cs = cues[cue_change[i][1]];
    fig_dark = 0;
    if (shot == 37) {
        /* Lights out: the stage light dies over a second, the wall plays on */
        float dark = 1.0f - 0.94f * smooth((float)((frame - 5771) / 30.0));
        for (i = 0; i < 3; i++) { cs.wash[i] = (u8)(cs.wash[i] * dark); cs.key[i] = (u8)(cs.key[i] * dark); }
        fig_dark = frame >= 5801;
    }
    if (shot == 0 || shot == 38) level = 0;
    {
        static CueSpec old;
        static float last_level=-1;
        if (level!=last_level || memcmp(&old,c,sizeof old) || shot == 37) {
            cue_build(&q,c,level);
            pal_from_cue(&q);
            old=*c;
            last_level=level;
        }
    }
    wall_lamps((float)frame);
    wall_palette(level > 0 ? 256 : 0);
    stage_drum_light = c->centre > 128 ? 9 : 1;
}

/* Use the same set exposure while baking, drawing and replaying. */
void show_expose(double t)
{
    int shot=show_shot(t*25.0);
    show_lights(t);
    pal_stage((int)(t*25.0+0.00001));
    stage_drum_light=shot<=2 || (shot>=8 && shot<=11) ? 1 : 11;
    stage_overhead=shot==29 || shot==32;
    stage_rim_light=(shot>=13 && shot<=17) ? 9 :
                    shot>=24 && shot<=29 ? 1 : 4;
}

/* ---------------------------------------------------------------- cast */


/* Key from the sides on the outer ring. At the front this puts the
   highlight on the shoulder facing the drum, leaving a dark silhouette.
   Choose the direction once per dancer, before the normal shade lookup. */
static void add(int group, int variant, const Pose *p, float height, int intensity, int shot)
{
    Dancer d;
    float x=p->root.x, z=p->root.z;
    float r2=x*x+z*z;
    V3 key=v3(-0.50f,0.82f,0.56f);
    if(shot==3 && group!=G_ROBOT)key=v3(0.63f,0.80f,0.38f);
    if(shot>=13 && shot<=20 && group==G_ROBOT)
        key=v3(0.78f,0.92f,-0.18f);
    if(shot==18 || shot>=33)key=v3(0.82f,0.73f,0.42f);
    if(shot==21 || shot==22)key=v3(-0.88f,0.62f,0.45f);
    if(shot>=23 && shot<=27)key=v3(-0.38f,0.85f,0.61f);
    if(shot>=23 && r2>9){
        float edge=smooth((r2-9)*0.22f);
        /* Two exceptions to the dim outer path. The helmet crosses
           the key at the start of the line dance. The whole company
           steps into the warm front wash at the distant wide shot. */
        if(shot==24 && group==G_ROBOT)edge*=1-0.80f*smooth(z);
        if(shot==30 || shot==31)edge*=0.40f;
        key=vlerp(key,v3(-0.25f*x,0.48f,-0.33f*z),edge);
        intensity-=(int)(edge*8);
    }
    d.group=group; d.variant=variant; d.height=height;
    d.light=vnorm(key); d.intensity=intensity;
    d.spot=group==G_ROBOT && shot==3;
    fig_add(&d,p);
}

/* Two letters per group in shot order. Mummies, swimmers, athletes,
   skeletons, robots. P + place selects dance_score. O procession,
   G ring, g offscreen, L/F lying, K seated, W/U left/right stairs,
   B/C ladder/pairs circuit, R/Q crouch and two-row dance.
   Places a/b drum row/square, c front, d crossing, e/f stairs right/left,
   g rear walkway, h front rank, i drum foot, j far left. */
static const char blocking[39 * 10 + 1] =
    /*  0 */ "L-W-B-K-Pg" "L-W-B-K-Pg" "L-W-B-K-Pg" "L-W-B-K-Pg" "L-U-C-K-Pg"
    /*  5 */ "L-U-g-K-Pg" "L-U-C-K-Pg" "L-U-C-K-Pg" "F-U-C-K-Pg" "L-U-C-PcPg"
    /* 10 */ "L-U-C-PcPg" "L-U-C-PcPg" "L-U-C-g-G-" "L-PdPdPcG-" "PaPePfPcPh"
    /* 15 */ "PaPePfPcPh" "PaPePfPcPh" "PaPePfPcG-" "PaPdPdK-G-" "PaR-PfR-G-"
    /* 20 */ "PaR-C-R-G-" "PaR-PfR-g-" "PaR-PfR-g-" "PaR-PfR-G-" "PaQ-PfQ-G-"
    /* 25 */ "PaQ-PfQ-Pj" "PaQ-PfQ-Pj" "PaO-O-O-O-" "PbO-O-O-O-" "PbO-O-O-O-"
    /* 30 */ "PaO-O-O-O-" "PbO-O-O-O-" "PbO-O-O-G-" "PbO-O-O-G-" "PbO-O-O-G-"
    /* 35 */ "PaPePfPcG-" "PaPePfPcG-" "PaPePfPcPg" "PaPePfPcPg";

void show_cast(double seconds)
{
    static const int group[5] = { G_MUMMY, G_SWIMMER, G_ATHLETE, G_SKELETON, G_ROBOT };
    /* Percent scale by dancer. Follow the suit through turns and cuts.
       See choreo/measurements.md for the two repeatable height orders. */
    static const u8 tall[5][4] = {
        {100,100,100,100}, {100,98,96,94}, {110,110,110,110},
        {104,100,101,95}, {102,102,102,102}
    };
    static const u8 bright[5] = { 16, 15, 12, 15, 16 };
    static const u8 suit[4] = { 2, 1, 0, 3 };              /* gold, blue, red, silver: top to bottom */
    /* where each group's leader is on the loop at frame 4376; a lap is eight bars */
    static const float loop_at[5] = { 0, 0.355f, 0.93f, 0.59f, 0.14f };
    double beats = show_beats(seconds);
    int shot = show_shot(seconds * 25.0), g, i;
    int f=(int)(seconds*25+0.5);
    const char *b = blocking + shot * 10;
    Pose p;
    for (g = 0; g < 5; g++, b += 2)
        for (i = 0; i < 4; i++) {
            float h = tall[g][i] / 100.0f, yaw;
            V3 at;
            switch (b[0]) {
            case 'P':
                dance_score(&p, beats, shot, g, i, b[1], h);
                break;
            case 'O':
                dance_loop(&p, ((shot==28 && beats>349.5?349.5:beats)-351)/32.0 + loop_at[g] + 16, i, h, g==4?1:g==2?2:0,
                           shot==27 && (g==1 || g==3)?g:shot==29?-1:0);
                dance_score(&p, beats, shot, g, i, 0, h);
                break;
            case 'g': continue; /* outside this close stair view */
            case 'G':
                dance_ring(&p, beats, shot, i, h);
                break;
            case 'L': case 'F': {
                /* One slot on count 3-and. R = right leg, A = arms,
                   B = both. The shoulder pulse follows the opening kick. */
                static const char slots[] = "-RRRAA----RR-RR---RRR-----BRA---";
                int bar = (int)floor(beats/4);
                int cue = bar>=0 && bar<32 ? slots[bar] : '-';
                float u=(float)(beats-4*bar);
                float kick=smooth((u-2.25f)*4)*(1-smooth((u-2.75f)*3));
                float push=beats<0?0:1-smooth((float)fabs(beats-floor(beats)-0.50)*3);
                /* Both knees travel together. At the cut to shot 10 the
                   first roll is to the LEFT. The feet never leave the top. */
                float roll=0;
                float flat=b[0]=='F'?1:smooth((float)(beats-126));
                if(shot==3){
                    float n=(float)f+(i==2?1:0);
                    roll=1.25f*(smooth((n-411)/7)-smooth((n-420)/6));
                }
                if(shot==10)
                    roll=smooth((f-1153)/6.0f)*(-1.5f+0.22f*i)*(1-smooth((f-1164)/9.0f))
                         +0.95f*(smooth((f-1203)/7.0f)-smooth((f-1217)/6.0f));
                if(shot==11){
                    kick=smooth((f-1351)/6.0f)-smooth((f-1358)/9.0f);
                    cue='B';
                }
                if(shot==1 && i==3)kick=0;
                dance_mummy_lying(&p,i,cue=='B'?kick:0,cue=='R'||cue=='B'?kick:0,push,h,flat,roll);
                if(cue=='A')p.swing[0]=p.swing[1]=1.7f*kick;
                break; }
            case 'K':
                at = dance_place('i', i, &yaw);
                dance_sit(&p, at, i, h);
                break;
            case 'W': dance_swimmer(&p, beats, i, h); break;
            case 'U': dance_swimmer_right(&p, beats, i, h, shot); break;
            case 'B': dance_athlete_back(&p, beats, i, h); break;
            case 'R': case 'Q':
                dance_pairs(&p, beats, g == 3, i, h);
                dance_score(&p, beats, shot, g, i, 0, h);
                break;
            default:  dance_athlete_pairs(&p, beats, i, h); break;
            }
            {
                int light=bright[g];
                if(g==4 && shot<=3){
                    /* Chest plate brightness at 25 Hz from F608. */
                    static const u8 rise[]={1,2,3,4,6,7,9,10,11,12,13,13,14,15,15,16,16,16,16,13,10,7};
                    light=f<608?1:rise[f>629?21:f-608];
                }
                if(g==4 && shot>=4 && shot<=11)
                    light=(shot==5 || shot==7)?(i<2?12:1):(i<2?14:2);
                if(g==0 && shot==3){
                    /* White accents across the knee row at 5 Hz from F413. */
                    static const u8 wash[]={13,13,13,13,13,13,13,13,13,14,16,16,14,13,13,13,14,13,13,13,
                        14,15,14,13,13,14,14,13,13,13,15,16,15,14,14,15,16,15,14,14,13,13,13,13};
                    light=wash[(f-413)/5];
                    if(f>=450 && f<=608 && light<16)light++;
                }
                /* The front line and the top of the drum have separate
                   specials. A passing dancer can leave the pool. */
                if(g==2){
                    if(shot==3)light=14;
                    if(shot==21 || shot==22)light=16;
                }
                if((g==1 || g==3) && shot>=23)light=16;
                if(shot==14 && g!=4){
                    float up=smooth((f-1782)/27.0f);
                    light=(int)(light*(0.26f+0.74f*up));
                }
                if(shot==18 && g!=0)light=3;
                if(shot>=24 && shot<=27 && g==0){
                    float peak=smooth((f-3580)/32.0f)-smooth((f-4058)/31.0f);
                    light-=(int)(peak*11);
                    /* Second swell catches the wrapped dancers as well. */
                    if(f>=3850 && f<3900)
                        light+=(int)(10*(smooth((f-3850)/20.0f)-smooth((f-3891)/9.0f)));
                }
                add(group[g], g==1?suit[i]:i, &p, h, light, shot);
            }
        }
}
