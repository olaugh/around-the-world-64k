/* fig.h - procedural dancers.

   A dancer is a pose on a shared skeleton plus a costume that turns the
   skeleton into round cones, spheres and ellipsoids.  Nothing is stored
   per character beyond its group and a few proportions. */
#ifndef FIG_H
#define FIG_H
#include "v.h"

enum { G_ROBOT, G_SKELETON, G_MUMMY, G_SWIMMER, G_ATHLETE, G_COUNT };

/* Body frame: +x is the dancer's left, +y up, +z the way they face.
   Angles in radians.  Arms are forward kinematics, legs reach for the
   ankle positions with two-bone inverse kinematics. */
typedef struct {
    V3    root;                 /* centre of the pelvis, world space */
    float yaw, lean, side;      /* pelvis: heading, forward pitch, roll to the left */
    float twist, bend, sbend;   /* chest relative to pelvis */
    float hyaw, hpitch, hroll;  /* head relative to chest (pitch + = look down) */
    float swing[2], abd[2];     /* upper arm: forward raise, sideways raise */
    float atwist[2], elbow[2];  /* turn of the bending plane, bend of the elbow */
    float wrist[2];             /* hand droop */
    V3    foot[2];              /* ankle targets, world space */
    float fyaw[2], fpitch[2];   /* foot heading (relative to pelvis), toe-down pitch */
    float knee[2];              /* knee turn-out, added to the forward pole */
    float shrug[2];             /* shoulders lifted toward the ears, in dancer heights (0.03 is a shrug) */
    float thrust[2];            /* shoulders pushed forward of the chest, the same units */
} Pose;

typedef struct {
    int   group;
    int   variant;              /* which of the four in the group */
    float height;               /* scale: 1 = 1.75 m */
    V3    light;                /* world direction toward the key light */
    int   intensity;            /* 0..16 */
    int   spot;                 /* warm key on helmet and chest plate */
} Dancer;

/* joint positions the choreography may need (hands for contact, etc.) */
typedef struct {
    V3 pelvis, waist, chest, neck, head;
    V3 shoulder[2], elbow[2], hand[2], tip[2];
    V3 hip[2], knee[2], ankle[2], toe[2], heel[2];
    M3 mp, mc, mh;              /* pelvis, chest, head frames */
} Joints;

void pose_stand(Pose *p, V3 feet_centre, float yaw, float height);
void fig_joints(const Pose *p, float height, int group, Joints *j);
extern int fig_dark;                               /* 1: every dancer is a silhouette, in the dark material */
void fig_begin(void);                              /* start collecting a frame */
void fig_add(const Dancer *d, const Pose *p);      /* queue a dancer */
void fig_solid(void);                              /* draw the solid pixels of everything queued */
void fig_finish(void);                             /* then shadows and soft edges, once the set is down */
float fig_hip_height(int group, float height);     /* standing pelvis height */

#endif
