/* scene.h - top level: one call renders the frame for a moment of the film */
#ifndef SCENE_H
#define SCENE_H
void scene_init(void);
void scene_render(double seconds); /* film time; frame = seconds * 25 */

/* ATW_DEV adds what the preview hosts and the benchmark need and the intro
   does not: debug switches, a camera override, counters. */
#ifdef ATW_DEV
extern int scene_flags;            /* 1 costume line-up, 2 hide the dancers, 4 no set cache, 16 draw shot 15 live */
void scene_override_camera(const float *cam8);
/* TEMPORARY, for pointing at problems: stamp the shot and the film frame
   (25 a second, the numbering every tool here uses) into the bottom right of
   a finished frame, "S07 F0780" */
void scene_counter(double seconds);
#else
#define scene_flags 0
#endif
#endif
