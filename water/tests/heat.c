// Exercise the production contact operator in isolation. With only normal
// viscosity enabled, the kinetic energy deficit must reach the two parcels.
#include <stdint.h>
#include <math.h>
#include <assert.h>
#include <stdio.h>
#include "../native/live.h"
static SSColumns state;
SSColumns *ss_columns(void){return &state;}
#define WSIM_N 2
#define SS_EXPORT
static float g_px[2],g_py[2],g_pz[2],g_vx[2],g_vy[2],g_vz[2];
static uint32_t interactions;
static inline float wf_clamp(float v,float lo,float hi){return fmaxf(lo,fminf(hi,v));}
static inline float wf_sqrt(float v){return sqrtf(v);}
static inline int wf_floor(float v){return (int)floorf(v);}
#include "../native/pressure.h"
static double sq(double v){return v*v;}
static double kinetic(double m){
    double k=0;
    for(int i=0;i<2;i++) k+=(sq(g_vx[i])+sq(g_vy[i])+sq(g_vz[i]))*.5*m;
    return k;
}
int main(void){
    (void)local_contacts;
    int cases=0; double worst=0;
    for(int axis=0;axis<3;axis++) for(int k=0;k<4;k++)
    for(int j=-10;j<=10;j++) for(int t=0;t<17;t++){
        double mass=.00005*(1<<k);
        float q=t/16.f;
        Coeff c={1,1,.32f,0,0,.5*mass};
        g_px[1]=axis==0;g_py[1]=axis==1;g_pz[1]=axis==2;
        g_vx[0]=1;g_vy[0]=-1;g_vz[0]=2;
        g_vx[1]=1+(axis==0?j:3);g_vy[1]=-1+(axis==1?j:2);g_vz[1]=2+(axis==2?j:-2);
        double sx=g_vx[0]+g_vx[1],sy=g_vy[0]+g_vy[1],sz=g_vz[0]+g_vz[1];
        viscous_heat[0]=viscous_heat[1]=0;
        double before=kinetic(mass);
        exchange(0,1,q,1,c);
        double heat=viscous_heat[0]+viscous_heat[1];
        double r=fabs(before-kinetic(mass)-heat)/before;
        worst=fmax(r,worst);
        assert(r<1.e-6 && heat>=0 && viscous_heat[0]==viscous_heat[1]);
        assert((heat==0)==(j==0||t==0));
        assert(fabs(g_vx[0]+g_vx[1]-sx)<2e-6&&fabs(g_vy[0]+g_vy[1]-sy)<2e-6&&fabs(g_vz[0]+g_vz[1]-sz)<2e-6);
        ++cases;
    }
    printf("checked %d isolated normal impulses, maximum relative energy residual %.10g\n",cases,worst);
    // Isolated moving faces. Compute the two incident surface velocities
    // first, using the actual opposite normals. Work of the moving faces
    // must equal the change in centre kinetic energy plus viscous heat.
    int moving=0;double error=0;
    for(int x=-2;x<=2;x++)for(int y=-2;y<=2;y++)for(int z=-2;z<=2;z++)
    for(int lo=-2;lo<=2;lo++)for(int hi=-2;hi<=2;hi++){
        if(!(x||y||z))continue;
        double mass=.002,r=sqrt(x*x+y*y+z*z),nx=x/r,ny=y/r,nz=z/r;
        Coeff c={1,1,.25f,0,0,.5*mass};
        surface_speed[0]=lo*.25f;surface_speed[1]=hi*.25f;
        g_px[1]=x;g_py[1]=y;g_pz[1]=z;
        g_vx[0]=.25f;g_vy[0]=-.5f;g_vz[0]=.125f;
        g_vx[1]=.75f;g_vy[1]=.25f;g_vz[1]=-.125f;
        double vi=(.25+lo*.25*ny)*nx+(-.5+lo*.25*ny)*ny+.125*nz;
        double vj=(.75-hi*.25*ny)*nx+(.25-hi*.25*ny)*ny-.125*nz;
        double u=vj-vi,f=-.25*u,work=mass*f*(hi+lo)*.25*ny*(nx+ny);
        viscous_heat[0]=viscous_heat[1]=0;
        double before=kinetic(mass);
        exchange(0,1,1,1/r,c);
        double heat=viscous_heat[0]+viscous_heat[1];
        double e=fabs(kinetic(mass)-before+heat-work)/mass;
        assert(fabs(heat/mass-.25*.75*u*u)<5e-7 && e<5e-7);
        assert(fabs(g_vx[1]-.75-f*nx)<3e-7 && fabs(g_vy[1]-.25-f*ny)<3e-7);
        assert(fabs(g_vz[1]+.125-f*nz)<3e-7);
        assert(fabs(g_vx[0]+g_vx[1]-1)<2e-7 && fabs(g_vy[0]+g_vy[1]+.25)<2e-7);
        assert(fabs(g_vz[0]+g_vz[1])<2e-7);
        error=fmax(error,e);moving++;
    }
    printf("checked %d moving contact pairs, maximum work residual %.10g J/kg\n",moving,error);
    // The table is stationary. Check depth, direction, partial support,
    // wall loss and both drag laws separately from the pair exchange.
    double mw=.5*998.2*spacing*spacing*spacing;
    int shear_cases=0;
    for(int k=-5;k<=4;k++)for(int i=-5;i<=5;i++)for(int j=0;j<=10;j++){
        float h=ldexpf(.001f,k),u=ldexpf(.125f,i),share=.1f*j;
        float x=.6f*u,z=-.8f*u,dt=1.f/240.f;
        double old=sq(x)+sq(z),speed=sqrt(old),nu=1.004e-6;
        double re=4*h*speed/nu;
        double rate=fmax(3*nu/(h*h),.316/8*speed/h/sqrt(sqrt(re)));
        double scale=1/(1+share*dt*rate);
        viscous_heat[0]=0;
        table_shear(0,h,share,dt,&x,&z);
        double now=sq(x)+sq(z);
        assert(fabs(now/old-scale*scale)<5e-7);
        assert(fabs(mw*(old-now)-viscous_heat[0])<1e-13*mw*old);
        assert(now<=old && viscous_heat[0]>=0);
        if(!j)assert(now==old && viscous_heat[0]==0);
        ++shear_cases;
    }
    printf("checked %d table shear impulses and heat transfers\n",shear_cases);
}
