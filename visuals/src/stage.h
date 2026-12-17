/* stage.h - the set */
#ifndef STAGE_H
#define STAGE_H
#include "v.h"

typedef struct {
    float drum_r, drum_h;
    float stair_r0, stair_r1;
    float stair_top, stair_rise;
    float stair_w0, stair_w;
    int   stair_n;
    float riser_r, riser_h;
    float floor_r, floor_drop;
    float wall_z, lamp_pitch, lamp_r;
    float lamp_y0;
    int   lamp_cols, lamp_rows;
    float stair_rot;
    float stair_r1l;
} StageDims;
extern StageDims sd;
extern u8 lamp_state[64];             /* per lamp: which of the wall's six colours * 32 + brightness 0..16 */
/* The material each lamp channel is drawn in.  Three are the lamps' own.
   The other five belong to dancers and are lent to the wall when the stage
   is dark and the dancers are silhouettes (see show_lights, shot 37). */
extern int stage_drum_light, stage_rim_light, stage_overhead;

void  stage_init(void);
enum { STAGE_ALL, STAGE_SET, STAGE_RECORD, STAGE_REPLAY };
void  stage_draw(int what);
void  stage_back(void);
float stage_step_height(int i);
float stage_step_angle(int i, float *half);

#endif
