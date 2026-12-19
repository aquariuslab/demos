/* cc -std=c11 -O2 -ffp-contract=off tests/basins.c -lm -o basins */
#include <assert.h>
#include <complex.h>
#include <math.h>
#include <stdio.h>
#include "../native/softspace_brot.c"

/* The independent walk takes every step, even the long return from
 * infinity. Its derivative is with respect to the initial point. */
static void compare_walk(double complex z,int d){
    double complex dz=1.;
    double step=ldexp(1.,-9);
    BasinSample s=basin_orbit(0,0,creal(z),cimag(z),d,0,128);
    assert(s.resolved);
    for(int n=0;n<4000;n++){
        double complex a=z*z;
        if(d==5)a*=a;
        double complex f=a*z-1.;
        if(cabs(f)<.0625){
            assert(n==s.count);
            double x=0.,y=0.;
            double g=basin_green(creal(f),cimag(f),d==5,&x,&y);
            double m=step*cabs((x+I*y)*d*a*dz);
            double h=ldexp(g,-(int)(n-s.first));
            double distance=(h<1.e-8?1.:sinh(h)/h)*g/m;
            assert(fabs(s.d_px/distance-1.)<1.e-6);
            return;
        }
        dz*=(d-1.)/d*(1.-1./(a*z));
        z=((d-1)*z+1./a)/d;
    }
    assert(0);
}

int main(void){
    g_uniforms[U_FAMILY]=BROT_FAM_NEWTON;
    g_uniforms[U_WIDTH]=1170.;g_uniforms[U_HEIGHT]=2532.;
    g_uniforms[U_POWER]=3.;g_uniforms[U_MAX_ITER]=128.;
    g_uniforms[U_PSCALE_MANT]=1.;g_uniforms[U_PSCALE_EXP]=-9.;
    for(int d=3;d<=5;d+=2)for(int i=0;i<16;i++){
        double complex u=cexp(I*(.11+6.283185307179586*i/16.));
        compare_walk(u*(d==3?1.e-5:1.e-3),d);
        compare_walk(u*3.e7,d);
    }
    // Known fixed points, including a slow, alternating orbit.
    // Moving c moves the fixed point by 1/(1-mu).
    for(int i=0;i<=100;i++){
        double mu=-.913+.014*i;
        double z=cbrt(1./(1.-1.5*mu));
        double c=(z-1./(z*z))/3.;
        BasinSample s=basin_orbit(0.,0.,c,0.,3,1,128);
        assert(s.resolved && s.period==1 && fabs(s.ax-z)<1.e-7);
        double slope=2./(z*z*z*z*(1.-mu));
        double want=(1.-mu*mu)*512./(2.*slope);
        assert(fabs(s.d_px/want-1.)<1.e-6);
    }
    g_uniforms[U_CENTER_RE]=-.25;g_uniforms[U_NOVA_FLAG]=1.;
    g_uniforms[U_PSCALE_MANT]=3.28/1170.;g_uniforms[U_PSCALE_EXP]=0.;
    double previous=0.;
    for(int sign=-1;sign<=1;sign+=2){
        assert(br_aim(93.,sign*96.));
        double x=g_probe_out[5],y=g_probe_out[6];
        assert(sign*y>0. && fabs(x)<585. && fabs(y)<1266.);
        assert(aim_pixel(x,y).d_px<=1.);
        if(sign>0.)assert(fabs(previous+y)<1.e-5);
        previous=y;
    }
    puts("newton and nova controls pass");
}
