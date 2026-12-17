/* lampprog.h - the lamp wall's programme, read off the film (lampprog.c) */
#ifndef LAMPPROG_H
#define LAMPPROG_H
#include "v.h"

/* class letter of a lamp at a film frame (col 0 = audience left, row 0 = top):
   R O Y G C B V P W, '.' off, '*' mixed by the faders (then use lamp_fade) */
char lamp_class(float frame, int col, int row);
/* in a fader stretch, the lamp's red, green and blue 0..1; returns 0 elsewhere */
int lamp_fade(float frame, int col, int row, float *rgb);

#endif
