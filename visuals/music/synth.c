/* Compact instrument bank for the video edit. C89, no heap.
   The score contains only events, patch controls and harmonic magnitudes. */
#include <math.h>
#include <string.h>
#include "synth.h"
#include "events.h"
#include "../../score/vocoder.c"

#define RATE ATW_RATE
#define ROW (RATE*15.0/121.29)
#define HIT 5500
#define FX_LEN 19200
#define ECHO 5440
#define CH 9
typedef unsigned char Byte;
typedef struct {
    const Byte *next;
    int age,len,key,aux;
    unsigned phase;
    float vol,a,b;
} Voice;
static struct {
    Voice v[CH];
    short vocal[NSAMP],delay[ECHO];
    signed char drum[3*HIT+FX_LEN], wave[5][256], edge[HIT];
    unsigned seed;
    int sample,row,until,echo,early;
} m;
unsigned music_ram(void){return sizeof m;}
static double noise(void)
{
    m.seed=m.seed*1664525u+1013904223u;
    return ((int)(m.seed>>16)-32768)/32768.;
}
static double sat(double x){return x>1?1:x< -1?-1:x;}
static signed char pack8(double x){return (signed char)nearest(126*sat(x));}

/* Milliseconds and levels. All curves reach past the last sample (249.4 ms).
   The kick's pitch is in 2 Hz units. Its second harmonic outlives the thump. */
static const Byte pitch_env[]={0,220,3,170,6,130,10,96,12,82,15,74,17,70,21,66,
    25,60,29,59,34,57,44,53,60,44,80,38,105,34,132,31,155,27,180,25,205,24,250,24};
static const Byte thump[]={0,0,3,16,6,9,10,16,12,30,15,80,17,94,21,95,25,91,
    29,84,34,57,44,36,60,26,80,31,105,29,132,25,155,23,180,13,205,13,225,5,245,0,250,0};
static const Byte overtone[]={0,0,5,10,12,16,17,8,24,5,36,6,48,6,70,4,
    105,7,155,9,194,11,223,10,245,0,250,0};
static const Byte beater[]={0,0,2,30,4,85,5,207,6,120,9,35,11,79,13,153,
    14,100,16,37,21,12,30,9,52,4,72,0,250,0};
static const Byte metal[]={0,0,2,22,6,40,12,48,16,45,23,31,34,25,48,20,69,15,
    127,12,149,17,164,13,194,9,209,5,228,0,250,0};
static const Byte hands[]={0,0,1,75,3,106,5,43,8,25,10,18,11,155,13,148,16,72,
    20,41,21,95,24,81,28,57,30,69,34,56,45,48,58,40,75,33,100,20,120,12,
    150,5,190,3,224,3,237,0,250,0};
static double envelope(const Byte **cursor,double t)
{
    const Byte *p=*cursor;
    while(t>p[2])p+=2;
    *cursor=p;
    return p[1]+(t-p[0])*(p[3]-p[1])/(p[2]-p[0]);
}
/* Symmetric 31-tap noise filters, center first. Fit to band energies on
   regular beats, offbeats and backbeats. Run once before vocode() so its
   output buffer doubles as noise scratch. No filtering cost at playback. */
static const signed char taps[3][16]={
    {122,28,-25,-22,-17,-2,-4,-3,-8,-4,1,2,2,1,0,3},
    {122,-23,-18,5,-7,4,-10,2,-5,-3,-3,1,1,2,3,0},
    {122,22,-5,6,-14,-16,-16,-14,-12,-7,-2,1,2,2,1,3}
};
static void percussion(int j,const Byte *amp,int seed,double scale)
{
    const Byte *freq=pitch_env,*low=thump,*high=overtone;
    const signed char *filter=taps[j];
    int i,k;
    double p=.296;
    m.seed=seed;
    for(i=0;i<HIT+30;i++)m.vocal[i]=(short)(noise()*32768);
    for(i=0;i<HIT;i++){
        const short *s=m.vocal+i+15;
        double t=i*(1000./RATE),x;
        int sum=s[0]*filter[0];
        for(k=1;k<=15;k++)sum+=(s[-k]+s[k])*filter[k];
        x=sum*scale*envelope(&amp,t);
        if(!j){
            double body=.009*envelope(&low,t);
            p+=(2*TAU/RATE)*envelope(&freq,t);
            x+=body*oscillator(p)+.009*envelope(&high,t)*oscillator(2*p+1.1);
            m.edge[i]=pack8(body*oscillator(p+TAU*.25));
        }
        /* Faint low contact under the closed ticks and backbeats. */
        else if(t<90)x+=(j==1?.055:.042)*oscillator(t*.55)*(1-t/90);
        m.drum[j*HIT+i]=pack8(x);
    }
}

void music_init(void)
{
    int i,k;
    double z=0,last=0,air=0,wash=0,ring=0,low=0;
    memset(&m,0,sizeof m);
    m.row=-1;
    m.until=nearest(1.5045*RATE)-265;
    /* One period each for finger bass, pulse, picked string and organ. */
    for(i=0;i<256;i++){
        double a=0,b=0,c=0,d=0;
        for(k=1;k<=14;k++){
            double s=oscillator(TAU*i*k/256);
            a+=s*oscillator(.38*k)*oscillator(.51*k)/(k*(1+.028*k*k));
            if(k<=7 && (k&1))b+=s/k;
            if(k<=8)c+=s*oscillator(.42*k)*oscillator(.83*k)/k;
            if(k<=7)d+=s/k;
        }
        m.wave[0][i]=pack8(a*1.20);
        m.wave[1][i]=pack8(b);
        m.wave[2][i]=pack8(c);
        m.wave[3][i]=pack8(d*.58);
        m.wave[4][i]=pack8(.58*oscillator(TAU*i/256));
    }
    percussion(0,beater,33, 1./(32768.*67*588));
    percussion(1,metal,228, 1./(32768.*76*108));
    percussion(2,hands,382, 1./(32768.*70*369));
    /* Transition crash. Follow the upward sweep with a shortening comb.
       Darken the wash as it spills over the next downbeat. */
    for(i=0;i<FX_LEN;i++){
        double t=i/(double)RATE,n=noise(),h=n-last;
        double sweep=sat(t*2),lag=35-17*sweep;
        double env=sat(t*400)*sat((.87-t)*4);
        double f=.17+.17*sweep;
        int k=(int)lag;
        signed char *dst=m.drum+3*HIT+i;
        last=n;
        z=.69*z+.31*h;
        air+=.64*(z-air);
        wash+=.72*(air-wash);
        if(i>k)wash+=.47*(dst[-k]+(lag-k)*(dst[-k-1]-dst[-k]))/126.;
        /* A broad noisy resonance rises from about 600 to 1200 Hz. */
        low+=f*ring;
        ring+=f*(n-low)-.055*ring;
        *dst=pack8(env*((.85+.31*oscillator(10*t))*wash+
              .16*ring*sat(4*t)*(t<.35?1:1-sat((t-.35)*6))));
    }
    vocode(robot,m.vocal);
}

static const unsigned short cutoff[]={0,175,60,175,64,260,70,400,80,540,96,780,112,1280,128,2400,192,3200};
static const unsigned short kicklp[]={0,342,60,342,66,905,80,1510,96,2380,112,3350,128,4980,148,6700,192,7400};
static double curve(const unsigned short *p,double r)
{
    if(r>=192)return p==cutoff?3200:7400;
    while(r>p[2])p+=2;
    return p[1]+(p[3]-p[1])*(r-p[0])/(p[2]-p[0]);
}
static void row_start(void)
{
    /* Load early percussion separately. Replacing a sounding pitched
       voice 265 samples before the grid used to chop off its release. */
    int j,step;
    m.early=!m.early;
    if(m.early)m.row++;
    step=m.row;
    if(step<1920)for(j=0;j<CH;j++){
        Voice *v=m.v+j;
        const Byte *e;
        if(m.early!=(j<3||j==8))continue;
        if(!(step&15))v->next=events+offsets[order[step/16*CH+j]];
        e=v->next;
        if(*e!=(step&15))continue;
        v->next=e+5;
        v->key=e[1];v->aux=e[4];v->phase=0;
        v->age=m.early?nearest(e[4]*.001*RATE)-265:0;
        if(j==3 && step>=1536 && (step&3))v->age=-309;
        v->len=j==6?2*NSAMP:nearest(ROW*e[2]/16);
        v->vol=e[3]*.01f;
    }
    m.until=m.early?265:nearest(1.5045*RATE+(step+1)*ROW-((step+1)>=192?.011*RATE:0))-265-m.sample;
}
/* Coefficients once per short control block. Keep the filter across notes. */
static const float gain[CH]={155,29,96,53,10.5f,68,.14f,7.6f,62};
static const float pan[CH]={.034f,-.06f,-.11f,.075f,-.045f,.025f,-.01f,.285f,-.04f};
/* Add only the change to each partial. The rest of the organ stays up. */
static double partial(const signed char *p,double w)
{
    return pow(10,.05*(p[0]+(p[2]-p[0])*w))-1;
}
static double spread(int k,double t)
{
    return (swing[k]+t*(swing[k+2]-swing[k]))*.03;
}
static void mix(int j,float *bus,int count,double row)
{
    Voice *v=m.v+j;
    int i,age=v->age,len=v->len;
    double t,u,vol,fc=0,q=.78,g=0,d=0,lr=pan[j],pitch=v->key;
    double width=0,left,right,loPan=0,hiPan=0;
    int harmony=row>=1408 && row<1536;
    double fundamental=0,octave=0;
    double hook=row>=1536 && row<1728?row-1536:row;
    unsigned step=0,ph=v->phase;
    const signed char *table;
    float a=v->a,b=v->b;
    if(!len)return;
    v->age+=count;
    if(age>=len && j!=4){v->len=0;v->a=v->b=0;return;}
    t=(age+.5*count)/RATE;
    if(t<0)t=0;
    u=t*RATE/len;
    vol=gain[j]*v->vol;
    if(j<3||j==8){
        table=m.drum+(j==8?3:j)*HIT;
        if(j==1 && v->key==3)vol*=1.52*exp(-24*t);
        if(j==0 && v->key)vol*=1.48*exp(-6*t);
        if(j<3 && row<192){
            fc=curve(kicklp,row);
            /* Bring the beater through as the opening filter rises. */
            if(j==0 && row>60 && t<.024)
                vol*=1+.28*sat((row-60)/40)*sat((192-row)/32)*sat((.024-t)*55);
        }
        /* The tight hat figures also narrow the drum image. In the
           break the percussion is almost mono. Set once per block. */
        if(j==0){
            width=.140;
            /* Tight hats coincide with a muted first impact. */
            if(m.v[1].key==3 && row<1728 && !v->key && t<.010)
                vol*=.27+73*t;
            if(row<192){lr=row<64?.174:row<128?.133:.094;vol*=.87;width=.126;}
            else if(row>=1536){vol*=1.025;lr=.041;width=.135;}
            else if(m.v[1].key==3)width=.127;
        }else if(j==8){
            width=v->key?.41:.37;
            if(v->key){
                /* Broad hiss persists into bar 81. */
                double tail=t-.57;
                vol*=1+.55*exp(-tail*tail*48);
            }
        }
        else{
            int bar=m.row/16+1;
            width=j==1?.33:.35;
            if((bar>=37 && bar<45)||(bar>=49 && bar<57)||
               (bar>=69 && bar<73)||(bar>=97 && bar<109))width*=.5;
            if(bar>=81 && bar<97){
                lr=0;width=.036;
                if(j==1)vol*=v->vol<.60f?1.89:1.39;
                else{
                    /* The exposed backbeat has little snap and a softer swell. */
                    fc=3150;
                    vol*=sat(t*39)*(t<.110?1:1-sat((t-.110)*28))*1.46;
                }
            }else if(j==1 && v->key==3 && v->vol<.60f)vol*=.32;
        }
    }else if(j!=6){
        int k=j==7?3:j-3;
        table=m.wave[k];
        if(j==3){
            /* The four-bar funk grooves sit higher than the repeated turn. */
            double beat=row/4-floor(row/4);
            /* Anticipate the kick across the last 30 ms of the beat.
               Otherwise block rounding makes the first cycle pop. */
            if(beat>.94)beat=(1-beat)*(0.5/.06);
            if(m.row>=1536){
                /* Deep duck under each kick. Keep the G ringing as
                   its level recovers, through the missing offbeat. */
                double rise=sat(t*RATE/(2*ROW));
                if(v->key==31)vol*=.012+.88*rise*rise*rise;
                else if(v->key==42)vol*=.04+.74*rise;
                else if(v->key==38 || v->key==35)vol*=.02+1.5*rise*rise;
                else vol*=.93+.14*exp(-t*22);
            }else vol*=(.24+.76*sat(beat*2))*(1+.55*exp(-40*t))*exp(-t*1.9);
            width=.034;
            if(row<192 || row>=1536){lr=.115;width=.092;}
            if(row>=60 && row<192)vol*=.92;
            if(row<60)vol*=1.24;
            else if(row>=192 && row<1280)vol*=1.34;
            if(v->aux){
                /* Tracker time, independent of gate. Hold the last knot. */
                const Byte *p=bends+v->aux;
                double tick=t*(RATE*64/ROW);
                while(p[2] && tick>p[2])p+=2;
                pitch=p[1];
                if(p[2] && tick>p[0])
                    pitch+=(p[3]-p[1])*(tick-p[0])/(p[2]-p[0]);
            }
            fc=curve(cutoff,row);
            if(fc>1050)fc=640+510*exp(-t*32);
            q=1.05;
            if(row>=896 && row<1280){
                /* Octave figure. Keep the low notes articulate. The high
                   D and E need more fundamental and less third harmonic. */
                int high=v->key>=45;
                fc=(high?194:254)+70*exp(-t*70);
                q=.75;
                fundamental=high?.57:.29;octave=high?.36:0;
                vol*=high?(v->key==52?1.19:v->key==47?.72:1.):.87;
            }
        }else if(j==4){
            const Byte *s=sweeps+4*v->aux;
            int index=u<1?(int)(u*3):2;
            fc=100*(s[index]+(s[index+1]-s[index])*(u<1?u*3-index:1));
            if(hook<192){
                double f=curve(opening,hook);
                if(f<fc)fc=f;
                vol*=hook<60?.44:.84;
            }
            if(row>=896 && row<1280)vol*=.84;
            q=2.4;
            if(v->key==69 && hook<192 && (m.row&15)==14)pitch-=2*(1-sat(u*1.8));
        }else if(j==5){
            double foot=v->aux?.12+.78*(1-fabs(1-2*sat(u))):.03;
            fc=450*pow(2,2.3*foot);
            q=pow(2,3-2*foot);
            vol*=exp(-14*t);
            if(hook<192)vol*=hook<60?.21:.36;
            if(row>=896 && row<1280)vol*=.91;
        }else{
            if(row<1536){
                double beat=(row-1410)*.25;
                int knot;
                if(beat<0)beat=0;
                if(beat>31)beat+=beat-31;
                knot=(int)beat;
                fundamental=partial(organ+2*knot,beat-knot);
                octave=.5*partial(organ+2*knot+1,beat-knot);
                /* Independent pan for the two moving low harmonics. */
                fundamental=1.06*fundamental+.04;
                octave=1.06*octave+.03;
                loPan=(1+fundamental)*(spread(2*knot,beat-knot)-lr);
                hiPan=(.5+octave)*(spread(2*knot+1,beat-knot)-lr);
                width=1;
            }
            else width=.46;
            vol*=.94*exp(-.25*t);
        }
        step=(unsigned)(4294967296.*440*pow(2,(pitch-69)/12.)/RATE);
    }else{
        table=m.drum;
        /* A short stereo tap of the same robot opens with the harmony. */
        width=.11;
        if(harmony){
            lr=.002;width=.26;
        }else if(row>=1536){
            lr=.02;width=.25-.03*sat(row-1728);
        }
        /* Cross the tap changes at zero side level. */
        if(row>1407 && row<1537)
            width*=sat(4*fabs(row-1408))*sat(4*fabs(row-1536));
        if(row>=1280 && row<1536)vol*=1.09;
    }
    if(fc>0){
        /* TPT low-pass with a bounded frequency warp. */
        g=3.14159265*fc/RATE;
        g*=1+.55*g*g;
        d=1/(1+g*(g+1/q));
    }
    /* Add equal and opposite side signals so mono keeps the original
       center. The gain pair is constant for this control block. */
    width*=vol;left=vol*(1-lr);right=vol*(1+lr);
    for(i=0;i<count;i++,age++){
        double x=0,side=0;
        if(age>=0&&age<len){
            if(j==0 && v->key){
                /* Half-speed tail under the last crash of the break. */
                int k=365+(age>>1);
                x=table[k];
                if(age&1)x=.5*(x+table[k+1]);
                if(age<120)x*=age*(1./120);
                if(len-age<180)x*=(len-age)*(1./180);
            }else if(j<3||j==8){
                x=table[age];
                if(j==0)side=m.edge[age];
                else if(age>=30)side=table[age-30];
            }
            else if(j==6){
                int k=age>>1;
                x=m.vocal[k];
                if((age&1) && k+1<NSAMP)x=(x+m.vocal[k+1])*.5;
                if(harmony){
                    /* An odd pair of taps keeps each syllable centered. */
                    if(k>=3 && k+4<NSAMP){
                        side=m.vocal[k+3]-m.vocal[k-3];
                        if(age&1)side=.5*(side+m.vocal[k+4]-m.vocal[k-2]);
                    }
                }else if(k>=44)side=(age&1)?.5*(m.vocal[k-44]+m.vocal[k-43]):m.vocal[k-44];
            }
            else{
                x=table[ph>>24];
                if(j==3 || (j==7 && row>=1536))
                    side=table[(ph+0x40000000u)>>24];
                if(j==7 || (j==3 && fundamental)){
                    double lo=m.wave[4][ph>>24],hi=m.wave[4][(ph<<1)>>24];
                    x+=fundamental*lo+octave*hi;
                    if(j==7 && row<1536)
                        side=loPan*lo+hiPan*hi+.30*m.wave[4][(ph+0x40000000u)>>24]
                            +.14*m.wave[4][((ph<<1)+0x40000000u)>>24];
                }
                ph+=step;
            }
        }
        if(fc>0){
            double band=(a+g*(x-b))*d,low=b+g*band;
            a=(float)(2*band-a);b=(float)(2*low-b);
            x=j==5?.18*x+band*.56:low;
        }
        /* Ramp through the exact boundary even inside a control block.
           Do this before the echo send so the return can ring out. */
        if(j>=3 && j<=7){
            if(age<0 || age>=len)x=side=0;
            else if(age<52){x*=age*(1./52);side*=age*(1./52);}
            else if(len-age<112){x*=(len-age)*(1./112);side*=(len-age)*(1./112);}
        }
        if(j==8 && v->key && age>=9000 && age<len){
            /* Slow down two disjoint stretches of the noise bank.
               Roughly 170 Hz sample rate, interpolated and tapered. */
            int k=(age-9000)>>7;
            double f=((age-9000)&127)/128.;
            const signed char *h=m.drum+HIT+k;
            double env=.24*sat((age-9000)/1900.)*sat((len-age)/4500.);
            x+=env*(h[0]+f*(h[1]-h[0]));
            side+=env*1.63*(h[140]+f*(h[141]-h[140]));
        }
        side*=width;
        if(j==4){
            double ret=.345*m.delay[m.echo];
            m.delay[m.echo]=(short)nearest(sat((x*vol+ret)/32767)*32767);
            if(++m.echo==ECHO)m.echo=0;
            /* Only send the last A and E farther right. Leave feedback
               and the other echo returns alone. */
            if(row>=1280 && row<1284){
                bus[2*i]+=(float)(.38*ret);
                bus[2*i+1]+=(float)(2.45*ret);
            }else{
                bus[2*i]+=(float)(.54*ret);
                bus[2*i+1]+=(float)(1.46*ret);
            }
        }
        bus[2*i]+=(float)(x*left-side);
        bus[2*i+1]+=(float)(x*right+side);
    }
    v->phase=ph;v->a=a;v->b=b;
}
void music_frame(short *dst)
{
    int left=ATW_BLOCK;
    while(left){
        float bus[64];
        int i,n=left>32?32:left;
        double row,fade=1;
        if(!m.until)row_start();
        if(n>m.until)n=m.until;
        row=(m.sample-1.5045*RATE+(m.row>=192?.011*RATE:0))/ROW;
        if(row<0)row=0;
        memset(bus,0,sizeof bus);
        for(i=0;i<CH;i++)mix(i,bus,n,row);
        if(row>=1920)fade=0;
        else if(row>=1840){
            double pos=(row-1840)/8;
            int k=(int)pos;
            fade=.01*(fade_out[k]+(fade_out[k+1]-fade_out[k])*(pos-k));
        }
        for(i=0;i<2*n;i++)*dst++=(short)nearest(32767*sat(bus[i]*fade/32767));
        m.sample+=n;m.until-=n;left-=n;
    }
}
