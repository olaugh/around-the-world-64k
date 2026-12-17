/* scene.c - top level frame */
#include <math.h>
#include <string.h>
#include "rast.h"
#include "pal.h"
#include "stage.h"
#include "fig.h"
#include "show.h"
#include "scene.h"
#include "chyron.h"

#ifdef ATW_DEV
int scene_flags;
static int cam_forced;
static float cam_f[8];

void scene_override_camera(const float *c)
{
    int i;
    for (i = 0; i < 8; i++) cam_f[i] = c[i];
    cam_forced = 1;
}
#endif

#ifdef ATW_ADAPT
int view_w=SW, view_h=SH;
#ifdef ATW_ASM
void stretch_line(u8 *dst,const u8 *src,const u16 *map);
#endif

/* Centre-sampled nearest neighbour. Expand backwards over the same
   buffer, so source pixels are always read before they are overwritten. */
static void stretch(void)
{
    int x,y,sy;
    u16 map[SW];
    if (view_w==SW) return;
    for(x=0;x<SW;x++) map[x]=(u16)(((2*x+1)*view_w)/(2*SW));
    for(y=SH-1;y>=0;y--) {
        u8 *dst=r_fb+y*SW;
        sy=((2*y+1)*view_h)/(2*SH);
        if (y+1<SH && sy==((2*y+3)*view_h)/(2*SH))
            memcpy(dst,dst+SW,SW);
        else {
            const u8 *src=r_fb+sy*SW;
#ifdef ATW_ASM
            stretch_line(dst,src,map);
#else
            for(x=SW-1;x>=0;x--) dst[x]=src[map[x]];
#endif
        }
    }
}

static void viewport(int shot)
{
    /* One width per camera cut, in 8-pixel units (height in fives). */
    static const u8 widths[39]={
        25,40,19,34,40,24,29,27,22,18,
        19,25,26,25,22,13,24,17,18,20,
        34,26,23,24,14,20,38,19,23,26,
        25,20,40,36,36,29,19,25,24
    };
    view_w=widths[shot]*8;
    view_h=widths[shot]*5;
}
#else
#define viewport(shot) ((void)0)
#endif

/* Only the eight fixed cameras benefit from saving a background. Bake
   them before starting the clock, including the first lamp states. */
static const u8 locked[NSETS]={1,3,20,26,28,32,33,34};
static Camera cameras[NSETS];
static int drums[NSETS];

/* Shot 15, the pass close in front of the helmets, costs twice what any
   other shot does and lasts 34 film frames.  It is drawn once at start-up
   and played back: 2.2 MB, and its share of the wait before the music. */
#define PRE_SHOT 15
#define PRE_N    34
static u8 pre[PRE_N][SW * SH];
static int pre_ready;
static void draw(double t);

#ifdef ATW_DEV
/* Palette entry 12 is free (see pal.h) and is made white for the figures. */
void scene_counter(double t)
{
    /* 3x5 glyphs, a bit a pixel, top row first: 0-9, S, F */
    static const unsigned short glyph[12] = {
        075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717, 034216, 074644
    };
    signed char text[9];
    int frame = (int)(t * 25.0 + 1e-6), shot = show_shot(frame), i, x, y;
    text[0] = 10; text[1] = (signed char)(shot / 10); text[2] = (signed char)(shot % 10); text[3] = -1;
    text[4] = 11;
    for (i = 0; i < 4; i++) { text[8 - i] = (signed char)(frame % 10); frame /= 10; }
    pal_rgb[36] = pal_rgb[37] = pal_rgb[38] = 255;
    /* bottom right: clear of the credits, and of a player's title bar and controls */
    for (y = SH - 16; y < SH - 2; y++) memset(r_fb + y * SW + SW - 78, 0, 9 * 8 + 2);
    for (i = 0; i < 9; i++)
        if (text[i] >= 0)
            for (y = 0; y < 10; y++)
                for (x = 0; x < 6; x++)
                    if (glyph[text[i]] >> (14 - (y / 2) * 3 - x / 2) & 1)
                        r_fb[(SH - 14 + y) * SW + SW - 76 + i * 8 + x] = 12;
}
#endif

void scene_init(void)
{
    int i;
    r_init();
    stage_init();
    show_init();
    chyron_init();
    for (i=0;i<NSETS;i++) {
        double frame=show_start(locked[i])+0.25;
        viewport(locked[i]);
        show_expose(frame/25.0);
        show_camera(frame);
        cameras[i]=r_cam;
        drums[i]=stage_drum_light;
#ifdef ATW_DEV
        if (sd.lamp_r*2.6f>=sd.lamp_pitch) {
            drums[i]=-1;
            continue;
        }
#endif
        r_select(i);
        r_begin(0);
        stage_draw(STAGE_SET);
        r_record();
        stage_draw(STAGE_RECORD);
        r_finish();
        r_keep();
    }
    for (i = 0; i < PRE_N && show_start(PRE_SHOT) + i < show_start(PRE_SHOT + 1); i++) {
        draw((show_start(PRE_SHOT) + i) / 25.0);
        memcpy(pre[i], r_fb, sizeof pre[i]);
    }
    pre_ready = 1;
}

void scene_render(double t)
{
    double frame = t * 25.0;
    int n = (int)(frame + 0.5) - show_start(PRE_SHOT);      /* the nearest film frame */
#ifdef ATW_DEV
    if (!cam_forced && !scene_flags)
#endif
    if (pre_ready && show_shot(frame) == PRE_SHOT) {
        if (n < 0) n = 0;
        if (n >= PRE_N) n = PRE_N - 1;
        show_expose(t);                 /* the palette */
        memcpy(r_fb, pre[n], sizeof pre[n]);
        chyron_draw(frame);
        return;
    }
    draw(t);
    chyron_draw(frame);
}

static void draw(double t)
{
    double frame = t * 25.0;
    int i, shot=show_shot(frame);
    viewport(shot);
    show_expose(t);
    show_camera(frame);
#ifdef ATW_DEV
    if (cam_forced)
        r_camera(v3(cam_f[0], cam_f[1], cam_f[2]), v3(cam_f[3], cam_f[4], cam_f[5]), cam_f[6], cam_f[7]);
#endif
    /* The dancers' solid pixels go down first and the set behind them, so
       that what they cover is rejected by the depth test instead of drawn.
       A saved set has to be put back whole, so there the order is the old one. */
    fig_begin();
#ifdef ATW_DEV
    if (scene_flags & 1) {
        /* line-up: two of each group on the riser, for costume work */
        int g, v;
        for (g = 0; g < G_COUNT; g++)
            for (v = 0; v < 2; v++) {
                Dancer d; Pose p;
                float x = (g - 2) * 0.72f + v * 0.36f, z = 1.75f - v * 0.75f;
                d.group = g; d.variant = g + v; d.height = g == G_ATHLETE ? 1.10f : 1.0f;
                d.light = vnorm(v3(-0.35f, 0.8f, 0.5f)); d.intensity = 16; d.spot = 0;
                pose_stand(&p, v3(x, 0, z), v ? 2.4f : 0.25f * (g - 2), d.height);
                if (v == 0) { p.swing[0] = 0.5f; p.elbow[0] = 0.9f; p.abd[1] = 0.5f; p.twist = 0.25f; p.hyaw = -0.3f; }
                fig_add(&d, &p);
            }
    } else
#endif
    if (!(scene_flags & 2))
        show_cast(t);
    for (i=0;i<NSETS && locked[i]!=shot;i++) {}
    if (i<NSETS && drums[i]==stage_drum_light && !(scene_flags & 4)
        && !memcmp(&cameras[i],&r_cam,sizeof r_cam)) {
        r_select(i);
        stage_draw(STAGE_REPLAY);
        r_restore();
        fig_solid();
    } else {
        r_begin(0);
        fig_solid();
        if(shot==37)stage_back();
        stage_draw(STAGE_ALL);
    }
    fig_finish();
#ifdef ATW_ADAPT
    stretch();
#endif
}
