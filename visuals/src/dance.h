/* dance.h - motion generators */
#ifndef DANCE_H
#define DANCE_H
#include "fig.h"
void dance_athlete_back(Pose *p, double beats, int who, float height);
void dance_mummy_lying(Pose *p, int k, float kick_l, float kick_r, float push, float height, float flat, float roll);
void dance_swimmer(Pose *p, double beats, int who, float height);
void dance_sit(Pose *p, V3 seat, int who, float height);
void dance_score(Pose *p, double beats, int shot, int group, int who, int place, float height);
V3   dance_place(int place, int who, float *yaw);
void dance_loop(Pose *p, double lap, int who, float height, int style, int entry);
void dance_ring(Pose *p, double beats, int shot, int who, float height);
void dance_swimmer_right(Pose *p, double beats, int who, float height, int shot);
void dance_athlete_pairs(Pose *p, double beats, int who, float height);
void dance_pairs(Pose *p, double beats, int skeleton, int who, float height);
#endif
