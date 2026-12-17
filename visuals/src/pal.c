/* pal.c - ramps to RGB */
#include "pal.h"
#include "rast.h"

u8 pal_rgb[768];

static int last=-1,fraction;
static void paint(int m, const Ramp *r)
{
    int i, k;
    for (i = 0; i < 16; i++) {
        /* level 0 is the shadow colour, 9 the mid colour, 15 the highlight */
        const u8 *a, *b;
        int t;
        if (i <= 9) { a = r->c[0]; b = r->c[1]; t = i * 256 / 9; }
        else { a = r->c[1]; b = r->c[2]; t = (i - 9) * 256 / 6; }
        for (k = 0; k < 3; k++)
            pal_rgb[(m * 16 + i) * 3 + k] = (u8)(a[k] + (((b[k] - a[k]) * t) >> 8));
    }
}

void pal_from_cue(const Cue *q)
{
    int m;
    last=-1;
    for(m=0;m<16;m++)paint(m,q->m+m);
    pal_rgb[0] = pal_rgb[1] = pal_rgb[2] = 0;
    r_set_lum(pal_rgb);
}

/* The pools and the suit highlights are indices even on a cached set.
   Crossfade their VGA ramps. Keep all six lamp ramps independent.
   Each colour names the midtone and the highlight. */
enum {
    OFF, NIGHT, COBALT, BLUE, ICE, CYAN, SKY, LILAC, VIOLET, PINK, ROSE,
    PEARL, WHITE, GOLD, HONEY, FIRE, RED, BRICK, UMBER, WINE, PEACH,
    TAN, STEEL, INK, SMOKE, BLACK, NAVY, JADE, GLINT, BERRY, BLUSH, GREY, ORCHID
};
static const u8 gel[][6]={
    {0,0,0, 0,0,0}, {4,9,24, 14,32,53}, {10,33,167, 18,92,255},
    {20,68,213, 65,179,255}, {72,154,251, 189,240,255},
    {23,174,227, 180,255,255}, {48,102,157, 104,225,253},
    {126,113,180, 198,183,236}, {82,32,121, 219,121,201},
    {242,92,171, 255,203,247}, {174,49,74, 255,132,172},
    {184,156,152, 255,234,219}, {214,216,224, 255,255,255},
    {244,172,70, 255,237,174}, {245,127,52, 255,204,104},
    {207,63,17, 255,143,59}, {204,21,23, 255,97,77},
    {115,26,11, 230,78,29}, {60,28,23, 137,81,54},
    {61,10,23, 164,48,64}, {243,151,117, 255,223,177},
    {135,81,57, 217,148,93}, {77,93,112, 162,184,204},
    {9,15,38, 23,56,126}, {39,39,49, 81,97,117},
    {12,11,19, 43,47,62}, {22,56,88, 65,128,184},
    {23,103,113, 120,201,188}, {8,17,25, 43,144,173},
    {125,15,75, 244,48,120},
    {232,134,129, 255,242,234}, {88,76,75, 196,167,139},
    {164,134,212, 255,232,227}
};

/* Floor, wood, treads | wraps, bones, black cloth, metal, skin |
   red, blue and gold suits, tracksuit. Silver shares metal. */
enum {
    DARK, OPEN, TURN, PARADE, AMBER, STAIRS, DRUM, FILES, ROBOTS, FLOOD,
    RING, SPOT, SOLO, SIDE, TRACK, LINE, UV, MAGENTA, PULSE, GHOST,
    MOON, OVER, HOUSE, LOW, HIGH, FINALE, AFTER, EMBER
};
static const u8 looks[][12]={
    {OFF,OFF,OFF, OFF,OFF,OFF,OFF,OFF, OFF,OFF,OFF,OFF},
    {COBALT,FIRE,NAVY, BLUE,SKY,BLACK,ICE,SKY, BERRY,BLUE,JADE,NAVY},
    {BLUE,HONEY,LILAC, ICE,SKY,BLACK,ICE,PEACH, RED,BLUE,GOLD,TAN},
    {BRICK,FIRE,TAN, PINK,BLUSH,BLACK,SKY,ROSE, RED,JADE,FIRE,BRICK},
    {FIRE,FIRE,PEARL, PEACH,WHITE,BLACK,CYAN,PEACH, RED,JADE,GOLD,TAN},
    {VIOLET,FIRE,LILAC, PEARL,ICE,INK,CYAN,BLUSH, BERRY,JADE,HONEY,TAN},
    {VIOLET,HONEY,LILAC, PEARL,CYAN,BLACK,CYAN,PEACH, RED,BLUE,GOLD,NAVY},
    {BLUE,HONEY,LILAC, WHITE,CYAN,BLACK,SKY,SKY, RED,JADE,GOLD,NAVY},
    {NIGHT,UMBER,INK, WHITE,WHITE,BLACK,CYAN,NAVY, WINE,NAVY,TAN,SMOKE},
    {HONEY,FIRE,STEEL, HONEY,PEARL,BLACK,CYAN,PEACH, RED,JADE,GOLD,TAN},
    {ICE,FIRE,STEEL, HONEY,WHITE,BLACK,CYAN,PEACH, RED,JADE,GOLD,STEEL},
    {NIGHT,NIGHT,INK, ROSE,INK,NIGHT,INK,NIGHT, INK,INK,INK,NIGHT},
    {NIGHT,NIGHT,INK, ORCHID,INK,NIGHT,INK,NIGHT, INK,INK,INK,NIGHT},
    {SKY,BRICK,ICE, PEACH,CYAN,BLACK,CYAN,SKY, RED,SKY,GOLD,UMBER},
    {NAVY,FIRE,STEEL, ICE,ICE,BLACK,ICE,PEARL, RED,BLUE,GOLD,GREY},
    {SKY,UMBER,SKY, PEARL,CYAN,INK,CYAN,ICE, BERRY,BLUE,JADE,SKY},
    {COBALT,NIGHT,COBALT, SKY,ICE,INK,CYAN,BLUE, VIOLET,BLUE,COBALT,INK},
    {VIOLET,WINE,VIOLET, BRICK,PINK,BLACK,ICE,PINK, RED,BERRY,ROSE,WINE},
    {ROSE,FIRE,ROSE, HONEY,WHITE,BLACK,ICE,PEACH, RED,VIOLET,HONEY,UMBER},
    {OFF,OFF,NIGHT, NIGHT,NIGHT,OFF,GLINT,NIGHT, NIGHT,NIGHT,NIGHT,NIGHT},
    {COBALT,WINE,BLUE, ICE,ICE,BLACK,ICE,BLUE, BERRY,BLUE,JADE,INK},
    {BLUE,BRICK,BLUE, ORCHID,ICE,BLACK,CYAN,PEACH, RED,BLUE,HONEY,SMOKE},
    {LILAC,FIRE,STEEL, BLUSH,WHITE,BLACK,ICE,PEACH, RED,BLUE,GOLD,TAN},
    {BLUE,WINE,COBALT, BLUE,ICE,BLACK,BLUE,COBALT, WINE,BLUE,NAVY,INK},
    {BLUE,BRICK,BLUE, BLUSH,ICE,BLACK,ICE,BLUE, RED,BLUE,JADE,NAVY},
    {ROSE,FIRE,TAN, BLUSH,WHITE,BLACK,ICE,PEACH, RED,JADE,GOLD,TAN},
    {OFF,OFF,OFF, NIGHT,NIGHT,GLINT,GLINT,NIGHT, OFF,OFF,OFF,OFF},
    {BRICK,BRICK,INK, HONEY,GOLD,BLACK,CYAN,NAVY, RED,JADE,TAN,SMOKE}
};

/* Frame at full level, look, fade length in film frames. A zero is a
   cut. Read from absolute time so skipped frames can't delay a cue. */
static const struct {u16 frame; u8 look,fade;} plot[]={
    {0,DARK,0},{25,OPEN,0},{293,TURN,40},{413,PARADE,0},{623,AMBER,24},
    {674,STAIRS,0},{881,DRUM,0},{1046,FILES,12},{1418,ROBOTS,16},
    {1815,FLOOD,27},{1844,EMBER,22},{1919,FLOOD,22},{2039,RING,0},
    {2201,AMBER,0},{2215,DARK,9},{2229,SPOT,7},{2241,SOLO,12},
    {2441,SIDE,0},{2803,HOUSE,16},{2804,TRACK,0},
    {3122,LINE,0},{3197,GHOST,12},{3218,HOUSE,18},{3430,LINE,20},
    {3601,HOUSE,9},{3612,UV,10},
    {3665,MAGENTA,24},{3686,PULSE,18},{3699,UV,8},
    {3770,MAGENTA,21},{3787,PULSE,16},{3799,UV,8},
    {3870,MAGENTA,25},{3887,PULSE,16},{3899,UV,8},
    {3972,MAGENTA,23},{3985,PULSE,13},{4016,GHOST,25},{4092,MOON,40},
    {4376,OVER,0},{4576,HOUSE,0},{4848,LOW,12},{4902,HIGH,31},
    {4929,LOW,15},{4968,HIGH,25},{4978,OVER,0},{5121,FINALE,9},
    {5155,PULSE,10},{5183,FINALE,13},{5789,AFTER,17},{5850,DARK,38},
    {65535,DARK,0}
};

void pal_stage(int f)
{
    int i=0, mix=0, m,k;
    if(f<25 || f>=6014)return;
    while(plot[i+1].frame<=f)i++;
    if(plot[i+1].frame-f<plot[i+1].fade)
        mix=256-(plot[i+1].frame-f)*256/plot[i+1].fade;
    if(last==i && fraction==mix)return;
    last=i; fraction=mix;
    for(m=1;m<16;m++){
        int j;
        Ramp ramp;
        const u8 *a,*b;
        if(m>=MAT_LAMPA && m<=MAT_LAMPC)continue;
        j=m<MAT_MUMMY?m-1:m-4;
        a=gel[looks[plot[i].look][j]];
        b=gel[looks[plot[i+1].look][j]];
        for(k=0;k<3;k++){
            int v=a[k]+(((b[k]-a[k])*mix)>>8);
            ramp.c[0][k]=(u8)(v>>5);
            ramp.c[1][k]=(u8)v;
            ramp.c[2][k]=(u8)(a[k+3]+(((b[k+3]-a[k+3])*mix)>>8));
        }
        paint(m,&ramp);
    }
    /* The previous frame may have left title whites in entries 13–15.
       Exclude them from the AA brightness table even on a random seek. */
    for(k=13*3;k<16*3;k++)pal_rgb[k]=0;
    r_set_lum(pal_rgb);
}
