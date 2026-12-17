/* dance.c - motion generators.  Each makes a Pose for a moment in time.

   The walker is the workhorse: a route is a function from step number to
   a foothold in the world, the planted foot never slides, the free foot
   arcs to the foothold after next, and the pelvis rides between them.  The
   same code climbs the stairs, circles the floor and crosses the drum. */
#include <math.h>
#include <string.h>
#include "v.h"
#include "fig.h"
#include "stage.h"
#include "dance.h"

static V3 polar(float r, float a, float y) { return v3(r * (float)sin(a), y, -r * (float)cos(a)); }

/* Where a route stands on the stairs as built: mid-tread on the right
   flight and the top, further out on the deep left platforms, on the
   half-step boxes at their outer edge.  Floor points (level 10) keep the
   radius the table gives. */
static float route_r(float table_r, float level)
{
    if (level > 9) return table_r;
    if (level < -4) return sd.stair_r1l - 0.22f;                           /* a half-step box */
    if (level < 0) return (sd.stair_r0 + sd.stair_r1l) * 0.5f + 0.15f;     /* a left platform */
    return (sd.stair_r0 + sd.stair_r1) * 0.5f;                             /* a right tread, or the top */
}

/* height of a level: 0..5 treads, -1..-3 platforms, -5/-6 the half-step
   boxes below platforms -1/-2, 10 the riser floor */
static float level_y(float level)
{
    int lv = (int)level;
    if (lv > 9) return 0;
    if (lv < -4) return stage_step_height(lv + 4) - sd.stair_rise;
    return stage_step_height(lv);
}

/* ----------------------------------------------------------- footholds */

/* Route A, the athletes' circuit: up the left platforms by way of the
   half-step boxes, over the top block, down the right flight one tread a
   step, then round the front of the outer floor and back to the left. */
#define LAP_A 28
/* The pairs return through the aisle in front of the drum. The long
   procession uses the outer floor. Both step off onto the riser first. */
static V3 hold_a_fn(int k,void *ctx)
{
    /* Negative route selects the outside of the treads during the
       overhead reaches. A numbered partner uses the two return lanes. */
    int pair=ctx!=0 && *(int*)ctx>=0;
    float a,r,side=(k&1)?-0.065f:0.065f;
    k=((k%LAP_A)+LAP_A)%LAP_A;
    if(pair)side+=(*(int*)ctx&1)?0.10f:-0.10f;
    if(k>0 && k<6){
        /* Aim at the exposed part of each platform. The little
           intermediate boxes occupy its outer corner. */
        static const signed char left[][3]={
            {0,0,0},{-3,-70,115},{-6,-62,126},
            {-2,-47,115},{-5,-40,126},{-1,-23,108}
        };
        return polar(left[k][2]*0.02f+side,sd.stair_rot+left[k][1]*0.02f,level_y(left[k][0]));
    }
    if(k>=6 && k<=11){
        int tread=k-6;
        r=pair?1.90f:ctx?1.94f:1.76f;
        return polar(r+side,stage_step_angle(tread,0),stage_step_height(tread));
    }
    if(k==12)return polar((pair?1.54f:1.84f)+side,stage_step_angle(5,0)+0.37f,0);
    if(!k)return polar((pair?2.03f:2.60f)+side,sd.stair_rot-1.70f,0);
    if(pair){
        a=2.05f+(k-12)*0.147f;
        r=1.61f+0.10f*smooth((k-22)*0.25f);
    }else{
        /* Three short steps from the last tread to the outer track,
           then peel in before the first platform at the other end. */
        a=2.62f+(k-15)*0.14f;
        r=k<15?3.55f-(15-k)*0.56f:k==27?3.07f:3.55f;
    }
    return polar(r+side,a,r>sd.riser_r?-sd.riser_h:0);
}

/* Route B. Leave the top every four beats. One step per tread down
   the flight, two more to turn into the aisle. On the ladder the
   feet face the wall and the toe rests on the rung. */
#define LAP_B 28
static V3 hold_ab_fn(int k,void *ctx)
{
    int side=k&1?1:-1;
    float a=sd.stair_rot,r;
    (void)ctx;
    k=((k%LAP_B)+LAP_B)%LAP_B;
    if(k==0 || k==27)return polar(1.91f-side*0.105f,a+0.065f,sd.stair_top);
    if(k<6)return polar(1.72f-side*0.09f,stage_step_angle(k,0),stage_step_height(k));
    if(k==6)return polar(1.76f,stage_step_angle(5,0)+0.35f,0);
    if(k==7)return polar(1.47f,a+2.33f,0);
    if(k<=13)return polar(1.25f,a+0.24f+(14-k)*0.30f,0);
    if(k<16)return polar(1.152f,a+side*0.061f,0);
    /* The four visible rungs start 10 cm above the drum. Allow
       33 mm for the toe below the ankle and the radius of the rung. */
    if(k<24)return polar(1.158f,a+side*0.047f,sd.drum_h+0.133f+(k-20)*0.285f);
    r=k==26?1.96f:1.81f;
    return polar(r,a+side*0.038f,sd.stair_top);
}

/* Move the pelvis over the supporting foot. Opposing rib-cage roll
   keeps the head steady. The ankle targets stay planted for IK. */
static void weight(Pose *p,float dx)
{
    p->root.x+=dx*(float)cos(p->yaw);
    p->root.z-=dx*(float)sin(p->yaw);
    p->side+=dx;
    p->sbend-=2*dx;
    p->twist-=dx;
    p->root.y-=0.45f*(float)fabs(dx);
}

/* --------------------------------------------------------------- walker */

typedef V3 (*HoldFn)(int k, void *ctx);

static V3 hold_swimmer(int k,void *ctx);
static V3 hold_split(int k,void *ctx);
static float phase(float t,float period);
static V3 hold_swim_right(int k,void *ctx);
static V3 hold_entry(int k,void *ctx);

static float ease(float u) { return u * u * (3 - 2 * u); }

/* t counts steps: at integer t the foot of step t has just landed.
   lift is the height of the swing arc, s the dancer scale. */
static void walk(Pose *p, float t, HoldFn hold, void *ctx, float s, float lift, float swing_amp)
{
    int k = (int)floor(t), i;
    float u = t - k, e = ease(u), hip = fig_hip_height(0, s);
    float arc=(float)sin(u*PI);
    V3 prev = hold(k - 1, ctx), stance = hold(k, ctx), next = hold(k + 1, ctx), after = hold(k + 2, ctx);
    V3 sw, mid0, mid1, c, fwd;
    int stance_i = k & 1, swing_i = stance_i ^ 1;       /* which leg is planted */
    float yaw, reach, low;
    int stair=hold==hold_swimmer || hold==hold_split || hold==hold_ab_fn || hold==hold_a_fn || hold==hold_swim_right || hold==hold_entry;
    memset(p, 0, sizeof *p);
    /* swinging foot: from the hold behind to the hold ahead, lifted */
    sw = vlerp(prev, next, e);
    if(stair && prev.y!=next.y){
        /* Lift before crossing the edge on the way up. On the way
           down keep the heel clear until the toes have passed it. */
        float rise=next.y-prev.y;
        float up=rise>0?smooth(1.55f*u):smooth(1.55f*u-0.55f);
        sw.y=prev.y+rise*up+lift*arc;
    }else sw.y+=lift*arc+0.5f*(float)fabs(next.y-prev.y)*arc*0.4f;
    if(stair && stance.y>prev.y && stance.y>next.y)
        sw.y+=(stance.y-prev.y)*arc;
    /* pelvis: over the mid-point of the feet, slightly ahead */
    mid0 = vlerp(prev, stance, 0.5f); mid1 = vlerp(stance, next, 0.5f);
    c = vlerp(mid0, mid1, u);
    low = stance.y < sw.y ? stance.y : sw.y;
    low = low + (c.y - low) * 0.55f;                    /* ride between the two levels */
    if(stair){
        float from=prev.y<stance.y?prev.y:stance.y;
        float to=next.y<stance.y?next.y:stance.y;
        low=from+(to-from)*u+(to>from?0.24f*(to-from)*arc:0);
    }
    fwd = vsub(vlerp(next, after, u), vlerp(prev, stance, u));
    fwd.y = 0;
    yaw = (float)atan2(fwd.x, fwd.z);
    p->yaw = yaw;
    p->root = v3(c.x, low + hip * 0.965f - 0.025f * s * arc, c.z);
    /* Limit against BOTH ankles on the steps. Using only the support
       foot drops the pelvis in one frame when the lower boot lands. */
    reach = (0.43f + 0.42f) * s * 0.985f;
    if(stair){
        float dx=0.085f*s*(float)cos(yaw), dz=-0.085f*s*(float)sin(yaw);
        for(i=0;i<2;i++){
            V3 d=vsub(p->root,i==stance_i?stance:sw);
            float x=d.x+(i?-dx:dx), z=d.z+(i?-dz:dz);
            float cap=reach*reach-x*x-z*z;
            float drop=d.y-0.095f*s-(cap>0?(float)sqrt(cap):0);
            if(drop>0)p->root.y-=drop;
        }
    }else{
        V3 a = vadd(stance, v3(0, 0.08f * s, 0));
        float d = vlen(vsub(p->root, a));
        if (d > reach) p->root.y -= (d - reach) * 1.2f;
    }
    p->foot[stance_i] = vadd(stance, v3(0, 0.08f * s, 0));
    p->foot[swing_i] = vadd(sw, v3(0, 0.08f * s, 0));
    p->fpitch[swing_i] = 0.45f * arc * (u < 0.6f ? 1.0f : -0.4f);
    p->lean = 0.06f + 0.10f * (float)fabs(next.y - prev.y);
    p->twist = (stance_i ? 1.0f : -1.0f) * 0.14f * (float)cos(u * PI) * swing_amp;
    weight(p,(stance_i?-0.055f:0.055f)*arc);
    for (i = 0; i < 2; i++) {
        float ph = (i == stance_i ? 1.0f : -1.0f) * (float)cos(u * PI);
        p->swing[i] = 0.45f * ph * swing_amp;
        p->abd[i] = 0.12f;
        p->elbow[i] = 0.35f + 0.25f * (ph > 0 ? ph : 0) * swing_amp;
    }
}

/* The first pair bypasses the ladder, follows the inside of the left
   platforms, then turns back upstage in two lanes. Reuse the incoming
   footfalls so the support boot stays put when the route branches. */
static V3 hold_split(int k,void *ctx)
{
    int who=*(int*)ctx;
    float side=(k&1)?0.09f:-0.09f;
    float r=who?1.76f:2.56f;
    if(k<14)return hold_ab_fn(k,0);
    if(k<19)return polar(1.19f,sd.stair_rot+0.16f-(k-14)*0.36f,0);
    if(k==19)return v3(-1.31f,0,0.38f);
    if(k==20)return v3(-1.48f,0,0.82f);
    if(k==21)return v3(who?-1.63f:-2.05f,0,1.28f);
    if(k==22)return v3(-r+side,0,1.18f);
    if(k==23)return v3(-r+side,0,0.95f);
    if(k==24)return v3(-r+side,0,0.64f);
    return v3(-r+side,level_y(-3),-0.02f);
}
static void athlete_split(Pose *p,float beat,int who,float height)
{
    float t;
    if(beat<45)t=12+(beat-38.8f-who*4)*(who?2.5f:7/6.2f);
    else if(beat<47)t=(who?17.5f:19)+(beat-45)*(who?2.25f:2);
    else t=23-who+clampf((beat-47)/1.5f,0,1)*(3+who);
    if(beat>50.26f){
        float u=smooth((beat-50.26f)/1.15f);
        V3 a=vlerp(hold_split(25,&who),hold_split(26,&who),0.5f);
        V3 b=polar(who?1.96f:2.65f,sd.stair_rot-(who?1.015f:1.19f),level_y(who?-2:-6));
        V3 at=vlerp(a,b,u);
        /* Tuck both boots before travelling across the riser. */
        float tuck=(float)sin(PI*u);
        at.y+=0.14f*tuck; at.z+=0.10f*tuck;
        pose_stand(p,at,PI,height);
        p->root.y-=0.12f*(1-u);
        p->foot[0].y+=0.27f*tuck;
        p->foot[1].y+=0.27f*tuck;
    }else walk(p,t,hold_split,&who,height,0.16f,0.38f);
    if(t>=24 && t<26){
        int step=(int)t;
        p->foot[1-(step&1)].y+=0.10f*(float)sin(PI*(t-step));
    }
    if(t<20){
        float a=sd.stair_rot+0.16f-(t-14.5f)*0.36f;
        float w=1-smooth((t-18)*0.5f);
        p->yaw=(-PI-a)*w;
        p->root=vmad(p->root,polar(1,a,0),-(0.03f+0.14f*smooth((t-12)*0.5f))*(1-smooth(t-17)));
        p->knee[0]=p->knee[1]=(5-2*smooth(t-12))*w;
        p->swing[0]=p->swing[1]=-0.38f*w;
    }else{
        float dip=1-smooth((float)fabs(beat-50.26f)*3);
        p->yaw=-PI*smooth((t-20)/2.5f);
        if(beat<=50.26f)p->root.y-=dip*0.12f;
        /* Trade weight while waiting on the shared bottom tread. */
        if(beat>48.5f && beat<50.26f){
            float w=(float)sin((beat-48.5f)*PI*(2/1.76f));
            weight(p,0.07f*w);
            p->foot[w<0].y+=0.09f*(float)fabs(w);
        }
        p->bend=0.18f+dip*0.42f;
        p->swing[1]+=0.82f*(1-smooth((float)fabs(beat-49.7f)*2));
    }
}

/* Half beats from the handoff. Step over the lip before turning.
   The previous dancer has gone by the time both boots are up. */
void dance_athlete_back(Pose *p, double beats, int who, float height)
{
    static const unsigned char at[][2]={
        {0,0},{6,6},{8,8},{15,13},{17,15},{25,23},{28,25},{30,26},{32,28}
    };
    double laps=(beats-4*who)/16.0;
    float u=(float)((laps-floor(laps))*32),t,climb,fold,turn,hop;
    float high,grip,tuck,reach;
    int i=0;
    if(who<2 && beats>=38.8+who*4){athlete_split(p,(float)beats,who,height);return;}
    if(who==3 && beats>=44)u*=0.84f;
    while(i+2<(int)(sizeof at/sizeof at[0]) && u>=at[i+1][0])i++;
    t=at[i][1]+(at[i+1][1]-at[i][1])*(u-at[i][0])/(at[i+1][0]-at[i][0]);
    walk(p,t,hold_ab_fn,0,height,0.14f,0.55f);
    /* u is the clock, t is the foothold. Sidestep along the narrow
       aisle, then raise the knees outward and pull away from the wall
       once the hips are high enough to clear the drum. */
    high=smooth((t-16)*0.55f);
    climb=smooth((t-12)*0.5f)*(1-smooth(t-24));
    fold=smooth((u-22)*0.36f)*(1-smooth((u-27)*0.4f));
    turn=smooth((u-28)*0.28f);
    if(t>=8 && t<27){
        float a=sd.stair_rot+clampf(14.7f-t,0,7)*0.307f;
        float w=smooth((t-8)*0.5f);
        V3 wall=polar(1,a,0);
        float pull=w*(0.03f+climb*(0.10f+0.185f*high))*(1-smooth(t-23));
        /* Blend the shortest turn at both ends of the climb. */
        {
            float yaw=-PI-a+(1-w)*PI*0.5f-turn*(PI*0.5f+0.065f);
            float blend=smooth(t-8)*(1-smooth(t-26));
            float delta=yaw-p->yaw;
            if(delta<-PI)delta+=2*PI;
            if(delta>PI)delta-=2*PI;
            p->yaw+=blend*delta;
        }
        p->root=vmad(p->root,wall,-pull);
        p->lean=0.025f;
        p->twist*=1-w;
        p->side*=1-w;
        p->sbend*=1-w;
        /* Retract the free boot before it rises past the next rung.
           The last two swings must clear the hooked ends as well. */
        for(i=0;i<2;i++){
            float swing=i==((int)t&1)?0:(float)sin(PI*(t-(int)t));
            p->knee[i]=w*(5-4*high)*(1-smooth((t-22)*1.2f));
            p->foot[i]=vmad(p->foot[i],wall,-(t>=23?0.27f:0.17f)*swing*climb);
            p->fpitch[i]*=1-climb;
            p->fyaw[i]=PI*0.5f*w*(1-smooth(t-14));
            if(t>=23 && t<25)p->foot[i].y+=0.235f*swing;
        }
    }
    p->bend=0.13f-0.185f*smooth(t-8)*(1-smooth(t-20))+0.57f*fold;
    p->hpitch=0.1f-0.32f*climb;
    hop=(float)sin(PI*smooth(u))*0.12f;
    p->root.y+=hop;
    /* Keep elbows in on the return. Alternate hands on the ladder
       and release before folding over the platform. */
    grip=smooth((t-14.3f)*0.80f)*(1-smooth((u-21.75f)*0.63f));
    tuck=smooth(t-7)*(1-smooth(t-13.75f));
    reach=grip>0?0.23f*(float)sin(PI*t):0;
    for(i=0;i<2;i++){
        p->foot[i].y+=hop;
        p->abd[i]*=1-grip;
        p->atwist[i]=-0.14f*grip;
        p->wrist[i]=grip*(0.92f-0.49f*high);
        p->swing[i]+=(-0.40f-p->swing[i])*tuck;
        p->elbow[i]+=(0.44f-p->elbow[i])*tuck;
        p->swing[i]-=2.85f*grip*(1-grip);
        p->swing[i]+=(0.04f+0.36f*high+(i?reach:-reach)-p->swing[i])*grip;
        p->elbow[i]+=(2.41f-0.89f*high-p->elbow[i])*grip;
    }
}

/* ------------------------------------------------------------ set pieces */

/* On their backs, heads to the audience. At rest the heel centre is
   one boot radius above the drum. Roll the knee poles together while
   the hips and heels stay planted. A kick releases just that heel. */
void dance_mummy_lying(Pose *p, int k, float kick_l, float kick_r, float push, float height, float flat, float roll)
{
    float x=(k-1.5f)*0.46f;
    int i;
    memset(p,0,sizeof *p);
    p->yaw=PI; p->lean=-PI/2+0.03f;
    p->root=v3(x,sd.drum_h+0.16f*height,0.22f);
    p->hpitch=-0.05f;
    for(i=0;i<2;i++){
        float sg=i?-1.0f:1.0f, kick=i?kick_r:kick_l;
        float back=0.37f+0.49f*flat;
        float up=0.125f+0.88f*kick;
        back+=(0.06f-back)*kick;
        p->foot[i]=v3(x-sg*0.085f*height,sd.drum_h+up*height,0.22f-back*height);
        p->fpitch[i]=-0.5f;
        p->knee[i]=-sg*roll-0.075f*push;
        p->abd[i]=(k==i*3?-0.105f:-0.025f); p->elbow[i]=0.12f;
        p->thrust[i]=0.055f*push;
    }
}

/* One landing per four beats, including the two half-step boxes.
   The last line curves across the lip in front of the seated skeletons.
   Floor marks are in 1/40 m. */
static V3 swim_mark(int k)
{
    static const signed char floor_xy[][2]={
        {-97,29},{-90,57},{-76,79},{-58,98},{-43,108},{-20,112},
        {3,113},{26,111},{49,104},{69,93},{86,77},{107,57},{113,35},
        {101,13},{99,-8}
    };
    if(k<5){
        static const signed char lv[]={-1,-5,-2,-6,-3};
        static const signed char angle[]={-21,-37,-44,-60,-66};
        return polar(route_r(0,lv[k]),sd.stair_rot+angle[k]*0.02f,level_y(lv[k]));
    }
    if(k>18)k=18;
    return v3(floor_xy[k-5][0]*0.025f,0,floor_xy[k-5][1]*0.025f);
}

static V3 hold_swimmer(int k,void *ctx)
{
    int start=*(int *)ctx;
    float side=(k&1)?-0.09f:0.09f;
    V3 v=swim_mark(start+(k>0?k:0));
    if(k<=0)v.x+=side;
    else{
        v.x+=side*v.x*0.35f;
        v.z+=side*v.z*0.35f;
    }
    return v;
}

/* The arms still answer in canon. In the wide shot both boots clear
   the riser together. Hold the landing until the next two-arm accent. */
void dance_swimmer(Pose *p, double beats, int who, float height)
{
    /* Gold, blue, red, silver. Walking tempo in steps per 100 beats. */
    static const unsigned char start[]={0,2,4,5};
    static const unsigned char rate[]={180,158,142,180};
    float t=(float)beats, u=t<18?9:phase(t-18,4);
    float v=u-1.25f-who*0.5f;
    float both=smooth(u*5)*(1-smooth((u-0.5f)/0.35f));
    float one=smooth(v*5)*(1-smooth((v-0.5f)/0.35f));
    float stride=t-43.12f-(3-who)*0.115f;
    float facing=smooth(stride*1.4f);
    float dip=(1-smooth((float)fabs(beats-floor(beats)-0.55)*3))*(1-facing);
    int i,k=start[who];
    if(stride>0){
        k+=4;
        walk(p,stride*rate[who]*0.01f,hold_swimmer,&k,height,0.14f,0.60f);
        p->yaw*=facing;
        p->side*=facing;
        p->twist*=facing;
    }else{
        V3 at;
        float jump=0.08f*both*height,land=0;
        if(t>=30){
            int n=(int)((t-30)/4);
            float f=clampf((u-0.08f)*(n==3?1.25f:0.94f),0,1);
            k+=n;
            at=vlerp(swim_mark(k),swim_mark(k+1),ease(f));
            jump=0.15f*(float)sin(PI*f);
            land=0.12f*(1-smooth((float)fabs(u-1.15f)*3));
        }else at=swim_mark(k);
        /* Silver starts on the floor and jumps in place first. */
        if(who==3 && t<31.15f)at=swim_mark(6);
        at.y+=jump;
        pose_stand(p,at,0,height);
        p->root.y-=land+0.025f;
        p->bend=land*2;
        p->root.z+=0.045f*dip*height;
        p->root.y-=0.06f*dip*height;
        p->lean-=0.10f*dip;
        weight(p,0.075f*(float)sin(PI*t));
    }
    if(t>=42)one=0;
    if(t>=43)both=0;
    p->bend+=0.25f*both; p->hpitch-=0.25f*both;
    for(i=0;i<2;i++){
        float lift=both+(i?one:0);
        p->swing[i]+=2.3f*both+(i?2*one:0);
        p->abd[i]=0.10f+0.12f*lift+0.11f*facing;
        p->elbow[i]=0.18f-0.10f*lift+0.21f*facing;
        p->knee[i]=0.15f*dip;
    }
}

/* Skeletons sitting on the floor with their backs to the drum, knees up,
   slumped like dropped puppets and each a little different: folded right
   over, upright with the head up, propped on an arm with the head tipped,
   turned side-on with the head dropped.  seat is the floor under the
   pelvis.  The pelvis tips back and the chest folds forward over it. */
void dance_sit(Pose *p, V3 seat, int who, float height)
{
    /* heading, chest bend, head pitch, head roll, arm raise L R, elbow L R: 1/32 rad */
    static const signed char slump[4][8] = {
        {  0, 45, 19,  0, 16, 16, 13, 13 },
        {  0, 18, -3,  0, 29, 29, 16, 16 },
        { -5, 26,  6, 13, 35, 26, 64, 16 },
        { 38, 32, 22,  0, 22, 22, 16, 16 }
    };
    const signed char *v = slump[who & 3];
    float yaw = v[0] / 32.0f;
    int i;
    pose_stand(p, vadd(seat, v3(0.42f * height * (float)sin(yaw), 0, 0.42f * height * (float)cos(yaw))), yaw, height);
    p->root = vadd(seat, v3(0, 0.12f * height, 0));
    p->lean = -0.5f; p->bend = v[1] / 32.0f; p->hpitch = v[2] / 32.0f; p->hroll = v[3] / 32.0f;
    for (i = 0; i < 2; i++) {
        p->swing[i] = v[4 + i] / 32.0f; p->elbow[i] = v[6 + i] / 32.0f;
        p->abd[i] = 0.15f; p->knee[i] = 0.15f;
    }
}

/* ------------------------------------------------------------- routines */

/* --------------------------- score (see choreo/beat-map.md)
   One row = 1/4 beat. A cue gives the time to ARRIVE, not the start
   of the move. Attacks take the preceding quarter beat (3 frames).
   Sustains have no automatic bounce, including across camera cuts. */
typedef unsigned char Byte;
static float phase(float t,float period)
{
    return t-period*(float)floor(t/period);
}
static float hit(float t) { return smooth(1+4*t); }

/* Arm from shoulder to hand, 1/32 radian. The elbow plane matters:
   a sideways upper arm can carry the hand over the head or to the hip. */
enum { DOWN,HIP,THIGH,WIDE,GOAL,VEE,HIGH,ROOF,REACH,CARRY,WING,HOOK,LOW,POINT,CUP,FLAT,REACH_UP,HOOK_UP };
static const signed char arm[][5] = {
    { 0,4,5,0,0}, {-5,25,59,-43,0}, {1,14,23,-31,0}, {0,50,1,0,0},
    {0,50,50,50,-35}, {0,75,4,0,-31}, {0,94,2,0,-24}, {0,68,57,46,26},
    {50,2,0,0,0}, {0,6,48,0,0}, {0,49,45,-49,24}, {25,19,56,0,-24},
    {0,24,3,0,0}, {0,46,0,0,0},
    /* Upper arms stay spread. The last angle flips the palm in or out. */
    {0,71,64,50,16}, {0,69,4,50,-26}, {0,83,8,50,-42}, {0,62,70,50,18}
};
enum { REST,HIPS,SQUAT,TILT,BOW,CROUCH,STEP,POST,OPEN,UP,CAP,LEAN,
       OUT,FORWARD,WAIT,WINGED,SNAP,PALMS,WHIP,SIGN,ROLL,DROP,SLANT,
       LOWV,FLEX,SWEEP,STRETCH,ARCH,OTHER,HUDDLE,RISE,FLICK,CLASP,FAN,LEFT,ARC,RIGHT };
/* Left arm, right arm, trunk pitch and roll, squat, extra stance, shrug,
   twist and head turn. Lengths in 1/32 m, angles in 1/32 radian. */
static const signed char shapes[][9]={
    {DOWN,DOWN,0,0,0,0,0,0,0}, {HIP,HIP,0,0,3,7,1,0,0},
    {THIGH,THIGH,16,0,10,9,2,0,0}, {WIDE,WIDE,2,14,5,8,0,0,-8},
    {DOWN,DOWN,48,0,5,2,0,0,0}, {THIGH,THIGH,24,0,9,0,1,0,0},
    {THIGH,THIGH,5,0,2,0,1,0,0}, {GOAL,GOAL,0,0,0,0,0,0,0},
    {VEE,VEE,0,0,0,0,0,0,0}, {HIGH,HIGH,0,0,0,0,0,0,-8},
    {ROOF,ROOF,0,0,1,0,1,0,-9}, {VEE,ROOF,0,10,1,0,0,0,10},
    {WIDE,WIDE,0,0,0,0,0,0,0}, {REACH,REACH,0,0,0,0,0,0,0},
    {CARRY,CARRY,1,0,0,0,0,0,0}, {DOWN,WING,0,10,3,6,2,0,28},
    {DOWN,DOWN,0,0,1,4,2,0,-24}, {HOOK,HOOK,-3,0,1,2,0,0,0},
    {DOWN,WING,4,-5,4,0,1,0,0}, {DOWN,POINT,0,0,0,0,0,0,0},
    {DOWN,CARRY,35,-8,6,2,0,-10,0}, {DOWN,DOWN,15,0,12,6,0,0,0},
    {DOWN,DOWN,6,-10,4,6,0,0,0}, {LOW,LOW,0,0,0,0,0,0,0},
    {VEE,GOAL,0,0,0,0,0,0,0}, {HIP,WIDE,5,-14,7,8,0,0,-8},
    {REACH,DOWN,-4,0,3,2,1,0,15}, {HIP,ROOF,-3,11,3,3,1,-6,8},
    {ROOF,HOOK,-4,-15,4,4,2,8,-10}, {DOWN,DOWN,37,0,15,1,0,0,0},
    {CUP,CUP,0,0,1,3,1,0,0}, {WING,WING,0,0,0,0,0,0,0},
    {CARRY,CARRY,0,0,0,0,0,-23,0},
    {FLAT,FLAT,0,0,0,3,1,0,0}, {REACH_UP,REACH_UP,-3,-5,0,3,0,-4,-15},
    {CUP,CUP,1,-4,0,3,0,-4,-12}, {FLAT,HOOK_UP,-2,8,1,3,0,6,19}
};

static void shape(Pose *p, int a, int b, float mix)
{
    float v[9];
    int i,k;
    M3 m;
    m3roty(&m,p->yaw);
    for(i=0;i<2;i++){
        const signed char *x=arm[(int)shapes[a][i]], *y=arm[(int)shapes[b][i]];
        for(k=0;k<5;k++)v[k]=(x[k]+(y[k]-x[k])*mix)/32;
        p->swing[i]=v[0]; p->abd[i]=v[1]; p->elbow[i]=v[2]; p->atwist[i]=v[3]; p->wrist[i]=v[4];
    }
    for(i=2;i<9;i++)v[i]=(shapes[a][i]+(shapes[b][i]-shapes[a][i])*mix)/32;
    p->bend=v[2]; p->side=v[3]; p->root.y-=v[4]; p->twist=v[7]; p->hyaw=v[8];
    for(i=0;i<2;i++){
        p->foot[i]=vmad(p->foot[i],m.x,i?-v[5]:v[5]);
        p->shrug[i]=v[6]; p->knee[i]=v[5]*2;
    }
}
/* Time/shape pairs ending in 255. Each score starts with the held pose. */
static void track(Pose *p,float t,const Byte *s)
{
    t*=4;
    while(s[2]!=255 && t>=s[2])s+=2;
    if(s[2]==255)shape(p,s[1],s[1],0);
    else shape(p,s[1],s[3],smooth(1+t-s[2]));
}
static void counts(Pose *p,float t,const Byte *seq)
{
    int b=(int)floor(t);
    shape(p,seq[b&3],seq[(b+1)&3],hit(t-b-1));
}

/* A hand-off down the stairs, not four copies of the same loop. The
   three pickups differ. Hat freezes at the top while the two middle
   men curl and roll through. The lowest holds his right arm seven beats. */
static void worm(Pose *p,float t,int who)
{
    static const Byte hat[]={0,WAIT,2,STRETCH,6,WAIT,10,CLASP,12,HIPS,26,LOWV,
        30,CLASP,36,STRETCH,42,WAIT,46,HIPS,54,PALMS,60,LOWV,68,WAIT,74,LOWV,96,REST,255};
    static const Byte upper[]={0,REST,14,ROLL,16,REST,17,WHIP,18,SIGN,22,CLASP,
        46,ROLL,48,REST,50,DROP,52,REST,54,PALMS,78,WAIT,80,ROLL,82,DROP,84,FLICK,86,REST,88,PALMS,255};
    static const Byte lower[]={0,REST,20,PALMS,21,ROLL,24,SLANT,51,WAIT,52,PALMS,
        54,ROLL,56,SLANT,83,WAIT,85,ROLL,87,POST,89,SLANT,255};
    static const Byte end[]={0,REST,25,WHIP,26,SIGN,56,REST,57,WHIP,58,SIGN,
        87,REST,89,WHIP,90,SIGN,255};
    float u=phase(t,8);
    track(p,t,who==0?hat:who==1?upper:who==2?lower:end);
    if(!who){
        p->foot[0].y+=0.32f*(hit(u-3)-hit(u-5.5f));
        p->yaw+=PI*smooth(t-24);
    }
    if(who==2 && t>8){
        float hop=0.15f*(float)sin(PI*smooth((u-4.5f)*1.3f));
        p->root.y+=hop; p->foot[0].y+=hop; p->foot[1].y+=hop;
    }
}

/* A quarter turn to the dancer's left centred on 3-and.
   The wah's count-three answer becomes a kick in the second circuit. */
static void walls(Pose *p,float t,V3 at,float height)
{
    static const Byte first[]={0,SQUAT,6,SQUAT,8,WINGED,10,REST,21,REST,23,WAIT,
        26,HIPS,33,HIPS,34,SNAP,36,REST,39,HIPS,41,FORWARD,43,REST,55,REST,56,STRETCH,59,HIPS,255};
    static const Byte second[]={0,HIPS,4,BOW,6,BOW,8,OUT,10,REST,12,HIPS,255};
    float u=phase(t,4);
    int k=(int)(t/4);
    pose_stand(p,at,(k+hit((u-2.75f)*0.5f))*PI*0.5f,height);
    track(p,t<16?t:u,t<16?first:second);
    if(t>=16){
        float kick=hit(u-2)-hit(u-2.5f);
        p->foot[1].y+=kick*0.77f;
        p->foot[1].x-=kick*0.68f*(float)cos(p->yaw);
        p->foot[1].z+=kick*0.68f*(float)sin(p->yaw);
    }
}

/* Skeletons and swimmers. Beat 286.5 starts the front rows. A moving
   dancer steps through the gap over the preceding half beat. Only the
   upper-body accent has the much shorter attack of a tracker row. */
void dance_pairs(Pose *p,double beats,int sk,int who,float height)
{
    static const Byte bones[]={0,HIPS,4,SQUAT,10,HIPS,12,TILT,16,REST,27,CROUCH,
        31,REST,32,HIPS,44,TILT,48,REST,58,CROUCH,62,REST,64,HIPS,255};
    static const Byte girls[]={0,HIPS,16,STEP,32,HIPS,50,CROUCH,62,HIPS,255};
    static const Byte entry[]={0,HIPS,8,SWEEP,11,HIPS,24,SWEEP,27,HIPS,255};
    /* Subtract in double before rounding. x87 can keep a cast in an
       extended register, which otherwise shifts the fast tilt on native. */
    float t=(float)(beats-286.5), u=phase(t,16), x=(who-1.5f)*1.04f;
    float w=smooth((t+3.25f)*0.5f), a=0, line=0, right=0, z;
    int k;
    if(beats<275.5){
        float up=smooth((float)(beats-252.5)*0.7f);
        x+=sk?0.26f:-0.26f;
        pose_stand(p,v3(x,0,sd.drum_r+0.75f-0.13f*x*x),0,height);
        shape(p,sk?DROP:HUDDLE,REST,up);
        if(beats>=254.5){
            float sway=(float)sin(PI*(beats-255));
            float high=hit((float)(beats-255))-hit((float)(beats-272));
            shape(p,REST,RISE,high);
            weight(p,0.082f*sway*high);
        }
        return;
    }
    if(t>=-0.5f){
        float q=clampf(t,0,32)*0.25f;
        k=(int)q;
        a=k+smooth((q-k-0.875f)*8);
        line=(k&1)?1-(a-k):a-k;
        right=(k&2)?-line:line;
    }
    z=sd.drum_r+1.2f+(sk?1:-1)*(0.34f*(2*w-1)*(1-line));
    x+=(sk?1:-1)*(-0.22f*(1-line)+0.26f*right);
    pose_stand(p,v3(x,0,z),sk?a*PI*0.5f:0,height);
    if(t<0) {
        if(sk)shape(p,REST,HIPS,hit(t+0.5f));
        else track(p,t+11,entry);
    }else if(t<32){
        track(p,u,sk?bones:girls);
        weight(p,(sk?0.10f:0.085f)*(float)sin(PI*u));
        if(!sk && u>=4 && u<8){
            k=(int)(u*2);
            p->foot[k&1].y+=0.25f*(float)sin((2*u-k)*PI);
        }
    }
    if(t<32){
        float lift=sk?line*(1-line)*0.50f:0;
        if(sk && w>0 && w<1)lift=0.14f*(float)fabs(sin(2*PI*w));
        p->foot[((int)floor(beats))&1].y+=lift;
    }
}

/* Two concentric marches, opposite directions. The feet alternate
   across the centre line, with a foothold fixed for each whole beat. */
typedef struct { float a0, da, r, y; } Arc;
static V3 hold_arc(int k, void *ctx)
{
    Arc *g = (Arc *)ctx;
    /* Left foot is on the outer track only on the clockwise route. */
    return polar(g->r + ((k&1) == (g->da>0) ? -0.10f : 0.10f), g->a0 + k * g->da, g->y);
}

/* Shot 27. Bring each line onto its own marks in the blackout.
   A foot already planted on the circuit stays there as the next
   foot joins it. The first two marks are the opening stance. */
typedef struct { int first,last; V3 start; Arc *drum; } Entry;
static V3 hold_entry(int k,void *ctx)
{
    Entry *e=(Entry *)ctx;
    V3 end;
    if(k<=e->first){
        V3 foot=e->start;
        foot.x+=(k&1)?-0.09f:0.09f;
        return foot;
    }
    if(k>=e->last)
        return e->drum?hold_arc(k,e->drum):hold_a_fn(k,0);
    end=e->drum?hold_arc(e->last,e->drum):hold_a_fn(e->last,0);
    {
        float u=(float)(k-e->first)/(e->last-e->first);
        V3 q=vlerp(e->start,end,u);
        if(e->last-e->first==6)q.z-=0.38f*(float)sin(PI*u);
        return q;
    }
}

static void join_file(Pose *p,float t,float height,Entry *e)
{
    float turn=smooth((t-e->first+0.35f)*1.6f);
    walk(p,t<e->first?e->first:t,hold_entry,e,height,0.15f,0.65f);
    p->yaw*=turn;
    if(turn<1)shape(p,REST,REST,0);
}

/* Shots 14–16. Half-beats from 142. Positions along the apron in
   sixteenths of a metre, then quarter turns. -1 faces screen left,
   -2 shows the back, -3 looks right. Each pair passes right shoulders
   in separate depth lanes. Keep identities through the helmet cut. */
static const signed char marks[][9]={
    { 0,-24,-8, 9,25, -1,-1,-1,-1},
    { 2,-26,-9, 9,25, -2,-1,-1,-1},
    { 4,-25,-12,7,24, -3,-1,-1,-1},
    { 6,-21,-16,5,22, -3,-1,-1,-1},  /* left, 1831 */
    { 8,-27,-10,3,21, -2,-2,-2,-2},
    {11,-32,-5, 0,20, -2,-3,-1,-1},  /* centre, 1862 */
    {14,-34,-11,8,20, -2,-2, 0,-1},
    {16,-31,-17,13,19,-3,-1, 1,-1},  /* right, 1894 */
    {18,-29,-21,8,22, -3,-1, 0,-1},  /* left, 1906 */
    {20,-29,-14,4,24, -2,-2,-2,-2},
    {22,-29,-10, 6,24, -2,-3,-1,-2},
    {24,-29,-5, 2,24, -2,-3,-1,-2},  /* centre, 1942 */
    {25,-29,-9, 6,24, -2,-3,-1,-2},
    {26,-29,-10,8,24, -2,-2,-2,-2},
    {28,-35,-21,7,28, -3,-1,-3,-1},
    {31,-35,-23,15,21,-3,-2,-3,-1},
    {33,-35,-20,7,26, -2,-2,-3,-1},
    {36,-35,-20,5,26, -1,-1,-2,-1},
    {38,-38,-25,-4,16,-1,-1,-1,-1}
};
static const signed char (*mark_at(int k))[9]
{
    const signed char (*m)[9]=marks;
    while(m+1<marks+sizeof marks/sizeof marks[0] && k>=m[1][0])m++;
    return m;
}

static V3 robot_step(int k,void *ctx)
{
    int who=*(int *)ctx;
    const signed char (*a)[9]=mark_at(k);
    float x=a[0][1+who], r=3.58f+(who&1?-0.26f:0.26f)*smooth((k+4)*0.25f);
    /* Two beats per step. R2 and R4 plant the opposite boot.
       Keep the final half stride common to the first pivot. */
    if(k<-1)x-=(k+1-(who&1))*7;
    else if(k<0)x+=3.5f;
    else if(k<38)x+=(a[1][1+who]-x)*(k-a[0][0])/(a[1][0]-a[0][0]);
    if(a[0][5+who]==-1)k++;
    return polar(r+(k&1?0.095f:-0.095f),PI-x/57,-sd.riser_h);
}

/* The forward hold is shorter than the back hold. Transfer across
   even beats, delay alternate transfers by 1.5 frames, let the elbow
   settle after the boots stop. R2 and R4 can lead on the other foot.
   Only shot 14 releases the last lock into the bump routine. */
static float march(Pose *p,float tick,int lead,HoldFn hold,void *ctx,float height,float lock,float rate)
{
    float clock=tick*0.5f-0.04f, n=(float)floor(clock+0.5f);
    float u=clock-n-((int)n&1?0.06f:0);
    float plant=n-1+lead+smooth(rate*u+0.5f);
    float elbow=1.55f-lock*(0.17f-0.10f*smooth(1-5*(float)fabs(u-0.21f)));
    float step=hold==robot_step ? tick+0.5f+lock*(plant-tick-0.5f) : plant;
    int i;
    walk(p,step,hold,ctx,height,0.09f,-1.45f*lock);
    p->lean-=0.12f*lock+0.45f*p->twist;
    p->bend=0.06f;
    for(i=0;i<2;i++){
        p->abd[i]=0.18f;
        p->swing[i]-=0.16f;
        p->elbow[i]=elbow;
    }
    return plant;
}

static void robots(Pose *p,float t,int who,float height)
{
    float tick=(t-142)*(t<142?1:2);
    int k=(int)floor(tick),i;
    const signed char (*a)[9]=mark_at(k);
    /* Tick of closest approach, index of the left partner. */
    static const Byte hits[][2]={{6,0},{11,1},{16,2},{18,0},{24,1},{31,2}};
    float turn=a[0][5+who],step,bump=0;
    if(tick<0){
        float lock=smooth(-tick);
        float plant=march(p,tick,who&1,robot_step,&who,height,lock,2);
        p->yaw=-PI/2+0.65f*smooth((-plant-2)*0.20f)*lock;
        return;
    }
    if(k<38)
        turn+=(a[1][5+who]-turn)*smooth(1+tick-a[1][0]);
    walk(p,tick+0.5f,robot_step,&who,height,0.09f,0);
    p->yaw=turn*(PI/2);
    step=(float)sin(PI*tick);
    for(i=0;i<6;i++)
        if((unsigned)(who-hits[i][1])<2)
            bump+=(1-smooth((float)fabs(tick-hits[i][0])))*(i==4?1.34f:hits[i][1]==2?0.68f:1);
    p->root.z+=(who&1?0.044f:-0.044f)*bump;
    p->bend=0.06f+0.18f*bump+0.32f*smooth(t-160);
    p->root.y-=0.045f*bump;
    if(who==2)p->hyaw=0.78f*bump;
    for(i=0;i<2;i++){
        /* Outside arm chops. Draw the passing arm back at the bump. */
        p->abd[i]=0.18f;
        p->swing[i]=(i?-step:step)*0.20f-0.16f;
        if(i==(who==1 || who==2))p->swing[i]-=0.59f*smooth(tick);
        p->elbow[i]=1.55f;
    }
}

/* Two quick anticlockwise side steps, then close on the quarters.
   The support marks follow the accelerating camera roll underneath. */
static float quarter(float step)
{
    float b=clampf(step,0,15);
    float v=phase(b,8);
    return 0.52f+0.022f*b+0.0046f*b*b-0.16f*smooth((b-12)*0.34f)
         -0.56f*(smooth((v-1.25f)*1.2f)-smooth((v-2.65f)*1.45f));
}

/* Looking down on the drum, F4376–4575. The two eight-count phrases
   differ. Fold in between reaches, form a square on the second pass
   and turn the last spread through 90 degrees to make a cross.
   Each key has a film-frame offset, extended arm bits, chest turn,
   sideways lean and forward bend. Angles are in 1/32 radians. */
static void overhead(Pose *p,float t,int who,float height)
{
    static const Byte frames[]={
         0,14,24,29,34,39,49,54,62,68,76,81,85,91,100,105,111,
         118,124,130,134,138,147,153,159,164,169,175,180,184,189,195,199};
    static const signed char keys[][4]={
        {0,0,0,26},{0,0,0,24},{2,0,-4,1},{2,0,-3,0},
        {0,15,-5,4},{1,28,-5,-6},{1,28,-5,-6},{0,0,0,6},
        {0,0,0,6},{2,-9,-9,0},{2,-9,-9,0},{0,0,0,5},{0,0,0,5},
        {1,-5,5,0},{1,-5,5,0},{0,0,0,7},{0,0,0,7},
        {3,12,0,0},{3,12,0,0},{1,32,-5,-5},{1,32,-5,-5},
        {3,0,0,0},{3,0,0,0},{0,0,0,5},{0,0,0,5},
        {2,-8,-8,1},{2,-8,-8,1},{0,0,0,4},{0,0,0,4},
        {0,26,0,3},{3,49,0,0},{3,49,0,0},{0,38,0,6}
    };
    float f=(t-350.80f)*(1500/121.29f);
    float step=clampf((t-352)*2,0,30);
    float k=(float)floor(step), u=step-k, a, mix, high;
    int j=0,i;
    const signed char *l,*r;
    /* Short side steps follow the accelerating roll. One sole holds
       while the other traverses two half-steps to its next mark. */
    a=who*PI*0.5f+quarter(step*0.5f);
    pose_stand(p,polar(0.91f,a,sd.drum_h),-a,height);
    for(i=0;i<2;i++){
        int swing=i!=((int)k&1);
        float n=k+(swing?2*ease(u)-1:0);
        float b=who*PI*0.5f+quarter(n*0.5f);
        p->foot[i]=polar(i?0.82f:0.99f,b+(i?-0.13f:0.13f),sd.drum_h+0.08f*height);
        if(swing)p->foot[i].y+=0.06f*(float)sin(PI*u);
    }
    while(j+2<(int)sizeof frames && f>=frames[j+1])j++;
    mix=smooth((f-frames[j])/(frames[j+1]-frames[j]));
    l=keys[j];r=keys[j+1];
    /* Lift above the ladder hooks as the file passes the top step. */
    high=0.36f*smooth((f-109)*0.14f)*(1-smooth((f-136)*0.17f));
    for(i=0;i<2;i++){
        float x=(float)((l[0]>>i)&1), y=(float)((r[0]>>i)&1);
        float out=x+(y-x)*mix, fold=1-out;
        /* Lower the upper arm first, then fold at the elbow. Otherwise
           the hands sweep through the next dancer as the square closes. */
        p->abd[i]=0.09f+1.48f*out+high;
        p->swing[i]=0.08f*fold;
        p->elbow[i]=2.23f*fold*fold;
        p->atwist[i]=-0.46f*fold;
        p->wrist[i]=-0.38f*fold;
    }
    p->twist=(l[1]+(r[1]-l[1])*mix)/32;
    p->sbend=(l[2]+(r[2]-l[2])*mix)/32;
    p->bend=(l[3]+(r[3]-l[3])*mix)/32;
    p->root.y-=0.07f+0.04f*p->bend;
}

/* P, plus the upper body of O. Group here is the blocking column. */
void dance_score(Pose *p,double beats,int shot,int g,int who,int place,float height)
{
    static const Byte arms[]={UP,OUT,REST,FORWARD};
    static const Byte finish[][4]={
        {FAN,LEFT,ARC,RIGHT},{FAN,LEFT,ARC,RIGHT},{POST,FLEX,CAP,RIGHT},{OUT,POST,OUT,POST}
    };
    /* Above the pairs the first T opens to a V, the next two to goalposts. */
    static const Byte posts[]={0,REST,4,OUT,9,OPEN,12,REST,19,OUT,28,POST,36,REST,48,OUT,50,POST,255};
    /* The arches bracket the wide fling. The first release goes into
       a full fold, the second gives the feet two counts to pivot. */
    static const Byte arches[]={0,ARCH,2,OUT,4,OTHER,7,LOWV,9,BOW,12,REST,
        14,LOWV,16,ARCH,18,OUT,20,OTHER,23,LOWV,24,REST,27,WAIT,30,LOWV,32,ARCH,255};
    float t=(float)beats, u=phase(t,4), yaw, v;
    int i;
    V3 at;
    /* On these cuts the swimmers descend in single file before
       the two pairs cross above them. Count from the first plant
       on the upper left platform. */
    if(place=='d'){
        float step=t-(shot==13?120:175);
        if(g==1){
            float lead=clampf(step+1,0,12);
            walk(p,10.5f+lead*0.48f-who*1.27f,hold_a_fn,0,height,0.19f,0.28f);
        }else{
            float top=step-(shot==13?4:11);
            float k=6+(top>0?top:top*(shot==13?0.19f:0.56f))-who*1.47f;
            walk(p,k,hold_a_fn,&who,height,0.18f,0.24f);
            p->bend=0.4f;
        }
        return;
    }
    if(shot==29 && g==0){overhead(p,t,who,height);return;}
    if(place=='h'){robots(p,t,who,height);return;}
    if(!place && shot<28)goto shoulders;
    if(place){
        at=dance_place(place,shot>=35 && g==1?3-who:who,&yaw);
        if(shot>=35 || shot==21 || shot==22)yaw=0;
        if(g==0 && shot==14)yaw=PI*(1-smooth(t-142));
        if(g==0 && shot==30)yaw=(who==2?-1:who==3?2:who)*PI*0.5f;
        if(g==0 && shot>=18 && t<221){
            /* The nearer right mummy leads by a couple of film frames. */
            t+=who==2?0.125f:who&1?-0.125f:0;
            yaw=PI*(smooth(t-181.5f)+smooth((t-189.75f)*1.5f)
                    +smooth(t-197.5f)+smooth(t-209.5f));
        }
        if(g==0 && (shot==28 || shot==31 || shot==27)){
            Arc drum;
            drum.a0=who*PI*0.5f;
            drum.da=-PI/8;
            drum.r=shot==31?0.56f:0.74f;
            drum.y=sd.drum_h;
            if(shot==27){
                static const Byte lane[]={3,0,2,1};
                Entry e;
                e.start=at; e.first=-2; e.last=0; e.drum=&drum;
                drum.a0=lane[who]*PI*0.5f;
                join_file(p,t-326.5f,height,&e);
            }else walk(p,shot==28 && t>349.5f?23:t-326.5f,hold_arc,&drum,height,0.16f,0.6f);
            goto phrase;
        }
        if(g==4 && shot<=3){
            at=v3(3.18f+who*0.52f,1.03f,-2.15f+who*0.53f);
            yaw=-0.14f;
        }else if(g==4 && shot<=11){
            yaw=-0.22f;
            /* Match the elevated rail behind the swimmers in the two
               views from the foot of the right stairs. */
            if(shot==5 || shot==7){
                at.x+=0.82f; at.z+=0.42f; at.y+=0.42f;
            }
        }
        if(g==3 && shot<=11){at.x*=1.32f;at.z+=0.13f;}
        if(shot>=37 && g==4){
            static const signed char rear[]={-25,8,23,35};
            at=polar(4.1f,rear[who]/32.0f,-sd.riser_h);
        }
        if(shot==35 && g==0)
            at.x+=(who&1?-1:1)*0.22f*(1-smooth((t-428)*0.5f));
        if(g==3 && shot>=35){
            /* A shallow arc in the close shot, then farther out on
               the riser rim in the wide, with room for the lunge. */
            if(shot==37){
                at.x=(who-1.5f)*1.10f-0.12f;
                at.z=2.79f-0.21f*at.x*at.x;
            }else{
                at.x=(who-1.5f)*1.27f;
                at.z=1.74f-0.08f*at.x*at.x;
            }
        }
        if(shot>=37 && g==0){at.x=(who-1.5f)*0.50f;at.z=0;}
        if(shot<37)pose_stand(p,at,yaw,height);
    }
phrase:
    if(shot>=37){
        /* Alternate fronts and backs. Both pivots pass through +x. */
        float back=phase(t,8)<4?0:PI;
        v=smooth((u-1)*2);
        yaw=PI*0.5f+(PI*0.5f-back)*v*(1-smooth((u-3.5f)*2));
        pose_stand(p,at,yaw,height);
        v=hit(u*0.5f-0.25f)-smooth((u-1)*2);
        shape(p,REST,g==1?FORWARD:WAIT,v);
        p->bend+=0.48f*v; p->root.y-=0.20f*v;
        p->root.x-=0.115f*v;
        if(g==3){
            /* Turn the rib cages with the rim, eyes still on the cue. */
            p->twist=0.23f*at.x;
            p->hyaw=-p->twist;
            p->foot[1].x-=0.44f*v; p->foot[0].x+=0.23f*v;
        }
    }else if(shot>=35){
        /* The quarter-beat transition straddles the and. The front
           pair breaks the wrist first. Cut short the last lean. */
        if(g==0)t+=(who&1?-0.0625f:0.0625f);
        if(t<447)counts(p,t+0.375f,finish[g]);
        else shape(p,finish[g][3],REST,smooth((t-447)*2));
    }else if(shot>=28){
        if(shot==30){
            /* The reach starts on the count. Hold high over frame 4600
               and arrive at the T on the and (4607), down one beat later. */
            counts(p,t-0.5f,arms);
            if(g==0)p->foot[(int)u&1].y+=0.19f*(float)fabs(sin(PI*u));
        }
        if(g==0 && shot==31)shape(p,WAIT,FORWARD,0.35f);
        if(shot==28 && t>=349 && g!=4)shape(p,REST,BOW,hit((float)(beats-350)*0.5f));
        if(shot>=32 && t<422 && g!=1 && g!=4)shape(p,WAIT,BOW,hit(u-2.75f)-hit(u-4));
    }else if(g==2 && (shot==21 || shot==22)){
        worm(p,t-224,who);
    }else if(g==3 && shot==9 && t>=79.5f && t<80){
        shape(p,HIPS,SQUAT,smooth((t-79.5f)*2));
    }else if(g==3 && t>=80 && t<108){
        walls(p,t-80,at,height);
    }else if(g==0 && shot>=18 && t<221){
        track(p,phase(t+0.125f,8),arches);
    }else if(g==0 && shot>=20 && shot<=23){
        /* Drop onto the shins at 222. The hands trace a ring above
           the head before each bow. Rise hips first on the last one. */
        static const Byte kneel[]={0,ARCH,2,ARC,5,ARC,7,CROUCH,11,CROUCH,
                                    12,WAIT,14,PALMS,16,ARCH,255};
        if(t<250){
            if(t<223.25f)shape(p,OTHER,STEP,smooth((t-221)*2));
            else track(p,t>249.25f?1.25f:u,kneel);
        }else if(t<254.5f){
            if(t<251)shape(p,ARC,BOW,smooth(t-250));
            else shape(p,BOW,REST,smooth(t-253.25f));
        }else shape(p,REST,RISE,hit(t-255)-hit(t-272));
        v=smooth(t-221)-smooth(t-250);
        p->root.y-=0.37f*v;
        for(i=0;i<2;i++)p->foot[i].z-=0.39f*v;
    }else if(g==0 && shot==24)track(p,(float)(beats-286.5),posts);
    else if(g==0 && shot>=25 && t<327)shape(p,POST,REST,hit(t-327));
    else if(g==4){
        if(shot<=11){
            p->foot[0].x+=0.13f;
            p->foot[1].x-=0.13f;
            p->elbow[0]=p->elbow[1]=shot<=3?0.35f:1.20f;
            p->hyaw=who?-0.1f:0.32f;
        }else shape(p,WAIT,WAIT,0);
    }
    else if(place=='c' && t<146)shape(p,HIPS,HIPS,0);
shoulders:
    if(t<447 && ((g==0 && t>=174 && (t<250 || (t>=255 && t<327) || (t>=367 && shot!=31))) ||
        (g==3 && t>=80 && t<175) || shot==35 || shot==36)){
        /* Hip accents settle with the arms in the closing phrase. */
        float pulse=(float)cos(PI*t);
        if(t>=426){
            float lane=phase(t+0.375f,4);
            pulse=2*(hit(lane-1)-hit(lane-3))-1;
        }
        weight(p,(g==0?0.105f:0.060f)*pulse);
    }
    /* A short double hunch on the two eighths, then release. */
    if(g==3 && ((t>=80 && t<175) || (t>=275 && t<318.5f))){
        v=phase(t,0.5f);
        v=0.063f*(1-smooth(v*3));
        for(i=0;i<2;i++){p->shrug[i]+=v; p->thrust[i]=v*0.7f;}
        p->hpitch+=v*4;
    }
}
/* Where a group of four stands: a place letter and which of the four. */
V3 dance_place(int place, int who, float *yaw)
{
    float a;
    *yaw = 0;
    switch (place) {
    case 'a': return v3((who - 1.5f) * 0.44f, sd.drum_h, (who&1?-0.28f:0.28f));
    case 'b': a = PI * 0.25f + who * PI * 0.5f; *yaw = (float)atan2(sin(a), -cos(a)) * 0.35f;
              return polar(sd.drum_r * 0.50f, a, sd.drum_h);
    case 'c': return v3((who - 1.5f) * 0.85f, 0, sd.drum_r + 1.05f);
    case 'e': *yaw = 0.35f;
              return polar((sd.stair_r0 + sd.stair_r1) * 0.5f, stage_step_angle(1 + who, 0), stage_step_height(1 + who));
    case 'f': *yaw = -0.3f;
              if (who == 0) return polar((sd.stair_r0 + sd.stair_r1) * 0.5f, sd.stair_rot - 0.08f, sd.stair_top);
              return polar((sd.stair_r0 + sd.stair_r1l) * 0.5f, stage_step_angle(-who, 0), stage_step_height(-who));
    case 'g': *yaw = -1.1f; return polar(4.15f, 0.91f + 0.28f * who, 1.10f);
    case 'i': return v3((who - 1.5f) * 0.62f, 0, sd.drum_r + 0.20f);
    default:  *yaw = 1.6f; return polar(4.0f, -1.9f - 0.25f * who, -sd.riser_h);
    }
}

/* The procession: one loop for everybody but the mummies - up the left
   platforms, over the top block, down the right stairs, across the front
   from right to left.  lap is 0..1 round the loop for the leader; the file
   follows a little over a step apart.  style: 0 plain, 1 robot, 2 athlete. */
void dance_loop(Pose *p, double lap, int who, float height, int style, int entry)
{
    float t = (float)((lap - floor(lap)) * LAP_A) - who * (style==1?1.46f:style?1.84f:1.52f) + LAP_A;
    if(entry>0){
        static const Byte marks[]={16,15,14,13,24,22,21,19};
        int sk=entry==3;
        Entry e;
        e.start=v3((who-1.5f)*1.04f+(sk?-0.22f:0.22f),0,sd.drum_r+(sk?1.54f:0.86f));
        /* Keep the foothold index increasing through the lap boundary. */
        if(lap>=16)t+=LAP_A;
        e.last=marks[4*sk+who]+LAP_A;
        e.first=e.last-(sk?3:6);
        e.drum=0;
        join_file(p,t,height,&e);
    }else{
        walk(p,t,hold_a_fn,entry?&entry:0,height,style==1?0.10f:0.17f,style==1?0:0.8f);
        if(style==1)shape(p,WAIT,WAIT,0);
    }
}

/* Outer floor. Each cut has a different starting mark and stride.
   Anchor beat divided by two, leader angle (1/50 rad), stride and separation
   (1/100 rad), radius (cm above 3 m). */
void dance_ring(Pose *p,double beats,int shot,int who,float height)
{
    static const Byte route[][5]={
        { 56, 73,12,26, 95}, /* 12 */
        { 60,119,11,25, 58}, /* 13 */
        { 81,205,22,36, 49}, /* 17 */
        { 97,227,22,31, 65}, /* 19 */
        {109, 65,14,24, 63}, /* 20 */
        {124,168,10,33, 90}, /* 23 */
        {137,213,19,30, 96}, /* 24 */
        {207,235,16,32,138}, /* 32-33 */
        {215,130,16,28, 96}  /* 34-36 */
    };
    /* Indexed by shot number. Only the G entries in blocking use this. */
    static const Byte index[37]={
         0,0,0,0,0,0,0,0,0,0,
         0,0,0,1,0,0,0,2,0,3,
         4,0,0,5,6,0,0,0,0,0,
         0,0,7,7,8,8,8
    };
    const Byte *row=route[index[shot]];
    int lead=shot==24 ? 0 : (shot==13)^(who&1);
    float t=(float)beats, tick=t-2*row[0], a=row[1]*0.02f-who*row[3]*0.01f;
    float v;
    Arc g;
    if(shot==18){
        /* Keep the background exit and the approach to the procession. */
        float step=(float)(beats-119.5), k=(float)floor(step), u=step-k;
        int i;
        g.da=2*PI/120; g.a0=1.5f-who*0.30f-1000*g.da;
        g.r=3.9f; g.y=-sd.riser_h;
        u=u<0.55f?u/0.55f:1;
        walk(p,k+u*0.999f+1000,hold_arc,&g,height,0.08f,0);
        for(i=0;i<2;i++){
            p->swing[i]=((int)k&1)==i?0.5f:-0.2f;
            p->elbow[i]=1.3f;
            p->abd[i]=0.22f;
        }
        return;
    }
    g.r=3+row[4]*0.01f; g.y=-sd.riser_h; g.da=row[2]*0.01f;
    if(shot==12 && tick < -1)tick = -1;
    if(shot==23){
        /* Edge out in pairs, pause at the rim and return. */
        v=clampf(t-255,0,4)-clampf(t-263,0,4);
        tick=clampf(t-248,1,7)+(who<2?v:-v)+clampf(t-267,0,8);
    }
    if(shot==24 && tick>11)tick=11;
    if(shot>=32){
        /* Faster crossing. Interrupt the pass at 414 and 430. */
        float d=tick;
        if(d>20.5f)d=20.5f;
        tick=1+2*(d-clampf(d,-0.5f,0.5f));
    }
    g.a0=a+(0.5f-lead)*g.da;
    v=march(p,tick,lead,hold_arc,&g,height,1,shot>=32?1.25f:2)-lead;
    /* Alternate travel and facing out. The boots stay on the arc. */
    if(shot==13)p->yaw+=0.95f*(1-(float)fabs(phase(v,2)-1));
    if(shot==17){
        float look=1-smooth((float)fabs(a+v*g.da-3.94f)*4);
        p->hyaw=-0.65f*look;
        p->hpitch=0.24f*look;
    }
    if(shot==19)p->lean+=0.24f;
    if(shot==23)p->yaw-=1.40f*smooth(t-254);
    if(shot==20){
        /* The white stair shot has a folded guard between two carries. */
        v=smooth(t-220)*(1-smooth(t-222));
        shape(p,WAIT,WAIT,0);
        p->atwist[0]=p->atwist[1]=-1.25f*v;
        p->elbow[0]+=0.44f*v;
        p->hpitch=0.27f*smooth(t-221);
    }
}

/* Swimmers on the right stairs, shots 5 to 12: a tight block of four, two
   and two, going up and down the flight.  Level 0 is the floor at the foot,
   1 to 5 the treads from the lowest up.  A foothold is half a level: both
   feet come to every tread. The close approaches take one step
   per tread. In the wider view they wait on the apron at the right. */
typedef struct { float r; int close,apron; } Block4;
static V3 hold_swim_right(int k, void *ctx)
{
    const Block4 *b = (const Block4 *)ctx;
    int lv=b->close?k:k/2;
    float side=(k&1)?0.05f:-0.05f;
    /* A single path in both directions. Turning swaps the facing,
       never the two footholds under a dancer. */
    if(b->apron && k<=0){
        float x=b->r+side+(k==0?0.43f:0.56f);
        float z=0.73f-k*0.33f;
        return v3(x,0,z);
    }
    if(k<=0){
        float out=clampf(-k*0.5f,0,1);
        return v3(b->r+side+out*(b->r-1.3f)*0.55f,0,0.92f-0.50f*k);
    }
    if(lv<1)return polar(b->r+side,stage_step_angle(5,0)+0.36f,0);
    if(lv>5)lv=5;
    return polar(b->r+side,stage_step_angle(6-lv,0),stage_step_height(6-lv));
}
/* Half-beats from the first kick. Hold through the wait at each end.
   The high bit turns both ranks round. */
static const Byte swim_at[][2]={
    {96,0},{103,0},{108,5},{112,7},{119,8},{120,136},{124,128},{134,128},
    {135,0},{143,8},{146,8},{147,136},{158,128},{165,128},{166,0},{177,8},
    {178,136},{189,128},{198,128},{199,0},{210,8},{212,136},{220,128},
    {255,128}
};
void dance_swimmer_right(Pose *p, double beats, int who, float height,int shot)
{
    Block4 b;
    float lv,t,turn,moving,half=(float)beats*2;
    int i=0,k,down;
    b.r=sd.stair_r0+(who&1?0.57f:0.13f);
    b.close=shot==7 || shot==12;
    b.apron=shot==9 || shot==10;
    if(b.close){
        /* Down to camera, turn away through profile, unwind and hold,
           then climb with the rear pair leading. Shot 12 repeats the
           phrase with a second approach and an inward turn at 115. */
        int repeat=shot==12;
        float beat=(float)beats-(repeat?110:62);
        float back=repeat?2:1.5f, exit=5;
        float away=repeat?2:1;
        float lead=beat+(who>>1)*0.10f;
        float first=smooth((lead+0.30f)*1.7f);
        float second=smooth((lead-back+0.55f)*1.8f);
        float last=smooth((lead-exit+0.55f)*1.8f);
        t=-3-clampf(beat+0.15f,-2,0)*1.65f
            +away*clampf((beat-0.1f)/(back-0.5f),0,1);
        if(repeat)t-=away*clampf(beat-back,0,1);
        t+=clampf(lead-exit+(repeat?0.10f:-0.35f),0,2.55f)*1.50f;
        if(repeat)t+=clampf(lead-7.55f,0,2.5f)*0.75f;
        /* Finish the approach on two planted feet. */
        t+=(who>>1)*2;
        walk(p,t,hold_swim_right,&b,height,0.18f,0.25f);
        turn=-first+second+(repeat && !(who&1)?last:-last);
        p->yaw=PI*turn+0.25f*smooth(t);
        p->hyaw=-0.35f*(first*(1-first)-second*(1-second))*4;
        moving=beat<back || beat>=exit || (repeat && beat<3);
    }else{
        while(i+2<(int)(sizeof swim_at/sizeof swim_at[0]) && half>=swim_at[i+1][0])i++;
        lv=(half-swim_at[i][0])/(swim_at[i+1][0]-swim_at[i][0]);
        lv=(swim_at[i][1]&127)+((swim_at[i+1][1]&127)-(swim_at[i][1]&127))*lv;
        down=swim_at[i][1]>>7;
        t=1+lv+2*(who>>1);
        if(b.apron)t-=3*(1-lv*0.125f);
        walk(p,t,hold_swim_right,&b,height,0.21f,0.3f);
        turn=i && (swim_at[i-1][1]>>7)!=down?1-smooth(half-swim_at[i][0]):0;
        p->yaw+=PI*(down?1-turn:turn);
        moving=(swim_at[i][1]&127)!=(swim_at[i+1][1]&127);
    }
    k=(int)floor(half);
    if(!moving)p->foot[k&1].y+=0.14f*height*(float)sin((half-k)*PI);
    weight(p,(b.close?0.095f:0.055f)*(float)cos(half*PI));
    /* elbows back, hands flexed out flat at hip height like flippers */
    for (k = 0; k < 2; k++) { p->swing[k] = -0.25f; p->abd[k] = shot==5?0.19f:0.30f; p->elbow[k] = 0.45f; p->wrist[k] = -0.9f; }
}

/* the athletes' own circuit in the first half: two pairs chasing round */
void dance_athlete_pairs(Pose *p, double beats, int who, float height)
{
    /* The second pair is half a lap behind the first.
       Top at 60 + 16k. The five descending notes are half beats.
       Take the long way back, waiting on each left platform. */
    float u=phase((float)beats-60+(who>>1)*16-(who&1)*0.85f,32);
    float t=u<3?6+2*u:u<19?9+u:28+(u-19)*(6.0f/13);
    float hop=(float)sin(PI*smooth((u-31.5f)*2));
    t-=(who&1)*(1.65f*smooth((u-3)*0.25f)-0.85f*smooth((u-17)*0.25f)-0.80f*smooth((u-29)*0.4f));
    /* Keep the new pair on their marks through the cut at F674. */
    if(who<2 && beats<51.43){athlete_split(p,(float)beats,who,height);return;}
    walk(p, t, hold_a_fn, &who, height, 0.20f, 0.8f);
    p->bend=u<3?0.47f:0.16f;
    p->root.y+=0.14f*hop; p->foot[0].y+=0.21f*hop; p->foot[1].y+=0.21f*hop;
}
