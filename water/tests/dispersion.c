// Verify the horizontal force of a known sinusoidal compression in a
// uniform layer. Compare to finite-depth gravity waves in the linear limit.
// Pressure only. Exclude viscosity, surface tension and particle contact.
#include "../native/film.h"
#include <math.h>
#include <stdio.h>
#include <assert.h>
#define N SS_OPT_MAX_ENTITIES
static float x[N],y[N],z[N];
static uint8_t inside[N];
static const double pi=3.141592653589793;
static float xx[N],zz[N];
static int modes;
static double mean_error,mean_residual,worst_residual;
static void mode(float d,float depth,float lam,int angle,int phase,int turn,double offset){
    // A rectangular population with mass per area d^3/(sx*sz).
    double sx=d,sz=d/depth;
    int nx=88,nz=fmin(88,floor(88*depth));
    int ox=nx/2,oz=nz/2;
    double k=2*pi/(lam*d),a=.016*d,theta=angle*pi/180;
    double s=sin(theta),c=cos(theta),H=d*depth;
    double ref=tanh(k*H)/(k*H),gain=0,leak=0,sigma=0,norm=0;
    for(int j=0;j<N;j++)y[j]=3*d;
    for(int dir=-1;dir<=1;dir+=2){
        for(int j=0;j<nz;j++)for(int i=0;i<nx;i++){
            int p=j*nx+i;
            double u=(i-ox)*sx,v=(j-oz)*sz;
            if(turn){double t=u;u=-v;v=t;}
            double dx=dir*a*sin(k*(c*u+s*v)+offset);
            x[p]=u+c*dx+phase*d*.14;z[p]=v+s*dx+phase*d*.065;
            y[p]=.46*d;
        }
        table_layer(d,0,inside,x,y,z,1);
        for(int j=0;j<nz;j++)for(int i=0;i<nx;i++){
            int p=j*nx+i;
            if(dir<0){xx[p]=film.slope_x[p];zz[p]=film.slope_z[p];continue;}
            double u=(i-ox)*sx,v=(j-oz)*sz;
            if(fabs(u)>30*d||fabs(v)>13*d)continue;
            if(turn){double t=u;u=-v;v=t;}
            double exact=H*k*k*a*sin(k*(c*u+s*v)+offset);
            double dx=.5*(film.slope_x[p]-xx[p]),dz=.5*(film.slope_z[p]-zz[p]);
            double along=c*dx+s*dz,side=s*dx-c*dz;
            double diff=along-exact*ref;
            gain+=exact*along;leak+=side*side;norm+=exact*exact;
            sigma+=diff*diff;
        }
    }
    // Orthogonal projection onto the applied sinusoid measures the
    // in-phase restoring force. Also count all off-axis and local noise.
    double error=fabs(gain/(norm*ref)-1);
    double residual=sqrt((sigma+leak)/norm)/ref;
    assert(isfinite(error)&&isfinite(residual));
    mean_error+=error;mean_residual+=residual;
    worst_residual=fmax(worst_residual,residual);
    modes++;
}
static void report(void){
    printf("%d modes, mean relative force error %.7f, mean normalized vector RMS %.7f, worst %.7f\n",
        modes,mean_error/modes,mean_residual/modes,worst_residual);
    assert(mean_error/modes<.04);
    assert(mean_residual/modes<.07);
    assert(worst_residual<.55);
    mean_error=mean_residual=worst_residual=0;
    modes=0;
}
int main(void){
    float depth[]={.5,.75,1,1.25,1.5},wave[]={6,8,12,16,24,32,48,64};
    for(int h=0;h<5;h++)for(int w=0;w<8;w++)for(int a=0;a<4;a++)for(int p=0;p<2;p++)
        mode(.045f,depth[h],wave[w],a*15,p,p,.31);
    report();
    // Other material spacings, depths, wavelengths, directions and phases.
    float other[]={.56,.69,.81,.92,1.11,1.22,1.37,1.46};
    float lengths[]={7,9,11,14,17,21,29,35,47,60};
    for(int h=0;h<8;h++)for(int w=0;w<10;w++)for(int a=0;a<3;a++)for(int p=0;p<2;p++)
        mode(p?.034f:.0586f,other[h],lengths[w],9+a*29,p?3:2,p==0,.83);
    report();
}
