/* pal.h - the palette as a lighting desk: 16 materials x 16 levels, each
   material a ramp through three colours that a lighting cue supplies. */
#ifndef PAL_H
#define PAL_H
#include "v.h"

enum {
    MAT_BLACK, MAT_FLOOR, MAT_WOOD, MAT_STEP,
    MAT_LAMPA, MAT_LAMPB, MAT_LAMPC, MAT_MUMMY,
    MAT_BONE, MAT_DARK, MAT_SILVER, MAT_SKIN,
    MAT_SUIT1, MAT_SUIT2, MAT_SUIT3, MAT_TRACK
};
/* Entries 13 to 15, the top of MAT_BLACK's ramp, are never reached by the
   film and belong to the credits (chyron.c) while those are on screen. */

/* one ramp: shadow colour, mid colour, highlight colour (0..255 each) */
typedef struct { u8 c[3][3]; } Ramp;
typedef struct { Ramp m[16]; } Cue;

extern u8 pal_rgb[768];
void pal_from_cue(const Cue *q);

void pal_stage(int frame);
#endif
