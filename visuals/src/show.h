/* show.h - the film's timeline */
#ifndef SHOW_H
#define SHOW_H
void   show_init(void);
int    show_start(int shot);
int    show_shot(double frame);
double show_beats(double seconds);
void   show_camera(double frame);
void   show_lights(double seconds);
void   show_expose(double seconds);  /* wall, stage palette and cached set levels */
void   show_cast(double seconds);
#endif
