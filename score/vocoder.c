/* Synthesize the two-bar loop once at load time. No FFT at playback.
   Each tick is a pitch byte followed by 16 four-bit partial levels. */
#include <math.h>
#ifdef __WATCOMC__
double oscillator(double);
#pragma aux oscillator = "fsin" parm [8087] value [8087];
int nearest(double);
#pragma aux nearest = "push eax" "fistp dword ptr [esp]" "pop eax" parm [8087] value [eax];
#else
#define oscillator sin
#define nearest(x) ((int)nearbyint(x))
#endif
#define TICKS 192
#define NSAMP 43631
#define TAU 6.283185307179586

void vocode(const unsigned char *patch, short *dst)
{
    int i,j,n,k;
    double cycles=0, phase=0, correction;
    for(i=0;i<TICKS;i++)cycles+=170+.5*patch[i*9];
    cycles*=NSAMP/(11025.0*TICKS);
    correction=(nearest(cycles)-cycles)/NSAMP;

    for(n=0;n<NSAMP;n++){
        const unsigned char *a,*b;
        double f=(double)(n*TICKS)/NSAMP;
        double sum=0;
        i=n*TICKS/NSAMP;
        f-=i;
        a=patch+9*i;
        b=patch+9*((i+1)%TICKS);
        phase+=TAU*((170+.5*(a[0]+f*(b[0]-a[0])))/11025+correction);
        if(phase>TAU)phase-=TAU;
        for(k=1;k<=16;k++){
            int shift=(k&1)*4;
            int u,v;
            j=(k+1)/2;
            u=(a[j]>>shift)&15;
            v=(b[j]>>shift)&15;
            sum+=(u*u+f*(v*v-u*u))*oscillator(k*(phase+.31*k));
        }
#ifdef CHECK_PEAK
        if(fabs(sum*100)>=32767)abort();
#endif
        dst[n]=(short)nearest(sum*100);
    }
}
