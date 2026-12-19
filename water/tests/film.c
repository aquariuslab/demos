// clang -std=c11 -O2 -ffp-contract=off tests/film.c native/film.c -o /tmp/film && /tmp/film
#include "../native/film.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define N SS_OPT_MAX_ENTITIES
static float x[N],y[N],z[N];
static uint8_t inside[N];
static unsigned state=1;
static float u(void){state=1664525u*state+1013904223u;return (state>>8)/16777216.f;}
static double worst_mass,worst_center,worst_impulse;
static unsigned cases;
static void check(float d){
    table_layer(d,1,inside,x,y,z,1);
    double total=0,mx=0,mz=0,dx=0,dz=0,norm=0;
    for(int i=0;i<N;i++){
        double w=film.share[i];
        assert(w>=0&&w<=1);
        if(inside[i]||y[i]>2.35*d)assert(w==0);
        total+=w;mx+=w*x[i];mz+=w*z[i];
        if(w){
            dx+=w*film.slope_x[i];dz+=w*film.slope_z[i];
            norm+=w*hypot(film.slope_x[i],film.slope_z[i]);
        }
    }
    assert(fabs(total-film.equivalent)<1e-8);
    double impulse=hypot(dx,dz)/fmax(1,norm);
    assert(impulse<.000003);
    worst_impulse=fmax(worst_impulse,impulse);
    table_layer(d,1,inside,x,y,z,0);
    assert(film.equivalent==total);
    if(!total){assert(!film.peak);return;}
    double mass=0,ix=0,iz=0,cell=film.cell;
    float peak=0;
    for(int i=0;i<FILM_SIDE;i++)for(int j=0;j<FILM_SIDE;j++){
        float h=film.height[i*FILM_SIDE+j];assert(isfinite(h)&&h>=0);
        if(i==0||j==0||i==FILM_SIDE-1||j==FILM_SIDE-1)assert(h==0);
        if(h>peak)peak=h;
        double sub=h*cell*cell/((double)d*d*d);
        mass+=sub;
        ix+=sub*(film.x+j*cell);
        iz+=sub*(film.z+i*cell);
    }
    assert(peak==film.peak);
    double residual=fabs(mass/total-1);
    double shift=hypot(ix/mass-mx/total,iz/mass-mz/total)/d;
    assert(residual<.000002 && shift<.0001);
    worst_mass=fmax(worst_mass,residual);worst_center=fmax(worst_center,shift);cases++;
}
int main(void){
    float d=.045f;
    for(int i=0;i<N;i++)y[i]=3*d;
    // A hanging drop cannot join a film under some other drop.
    y[0]=.46f*d;y[1]=1.13f*d;x[1]=14*d;
    check(d);
    assert(film.share[0]==1&&film.share[1]==0);
    inside[0]=1;check(d);assert(!film.equivalent);
    // Displace the same layer by fractions of a texel, change pitch,
    // mix free jets with material inside a wall and wet several islands.
    for(int r=0;r<88;r++){
        d=.009f+.073f*u();
        float span=18+r*3;
        for(int i=0;i<N;i++){
            inside[i]=i%17==0;
            x[i]=(u()-.45f)*d*span;z[i]=(u()-.55f)*d*span;
            y[i]=d*(r%4==0?.46f:.46f+2.5f*u());
        }
        check(d);
    }
    printf("%u wet states, peak relative volume %.9g, centroid %.9g spacings, net lateral pressure %.9g\n",cases,worst_mass,worst_center,worst_impulse);
}
