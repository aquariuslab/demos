/* aquarius, A4. See paper/lean/Aquarius/EulerClosure.lean in
 * aquariuslab/computer at 3a0f01d. The vertical coordinate here is y.
 * The closed, steady solution supplies an interior basis. The moving
 * wall, free surface, residual flow and contact remain numerical. */
typedef struct { float x,y,z; } Roll;
#ifdef SS_WATER
static inline Roll *roll_work(void);
#else
static inline Roll *roll_work(void){static Roll basis[WSIM_N];return basis;}
#endif
static inline double a4_pressure(double x,double y,double z,double R,double H,
                                 double U,double rho,double mu){
    double u=(x*x+z*z)/(R*R),w=y*y/(H*H);
    return rho*U*U*(w-.5*w*w-.5*(R*R)/(H*H)*u*(1-u))
          -2*mu*U*(4/(R*R)+1/(H*H))*y;
}
// Differentiate the stream function, including the derivative of its
// cutoff. Multiplying the velocity by a bump alone introduces divergence.
static inline Roll a4_mode(float x,float y,float z,float ir2,float ih2){
    float u=(x*x+z*z)*ir2,t=1-u-y*y*ih2;
    if(t<=0)return (Roll){0};
    float F=t,D=1;
    if(t<.32f){
        float a=t*(1.f/.32f);
        F=t*a*a*(3-2*a);
        D=a*a*(9-8*a);
    }
    float radial=y*ih2*D;
    return (Roll){radial*x,F-u*D,radial*z};
}
// A pressure probe in the analytic ellipsoid, with zero gauge at its
// centre. Useful for checking signs, units and viscous pressure balance.
SS_EXPORT double ss_a4_pressure(double x,double y,double z,double R,double H,
                                double U,double rho,double mu){
    return a4_pressure(x,y,z,R,H,U,rho,mu);
}
/* The peak of the actual compact A4 impulse selects the parcel whose
 * contact is moved. The simultaneous edit shares the splash checkpoint. */
static int tap_parcel=-1;
SS_EXPORT int ss_a4_parcel(void){return tap_parcel;}
SS_EXPORT int ss_a4_tap(float gx,float gy,float gz,float c,float s,
                        float x0,float y0,float z0,float R,float H,float U,int inside){
    tap_parcel=-1;
    float peak=0;
    if(!(R>0 && H>0 && R<100 && H<100 && wf_abs(U)<100))return 0;
    int n=0;
    float ir2=1.f/(R*R),ih2=1.f/(H*H);
    for(int i=0;i<WSIM_N;i++){
        if(inside && !g_inside[i])continue;
        float dx=g_px[i]-gx,dy=g_py[i]-gy;
        Roll b=a4_mode(c*dx-s*dy-x0,s*dx+c*dy-y0,g_pz[i]-gz-z0,ir2,ih2);
        if(b.x==0 && b.y==0 && b.z==0)continue;
        float w=b.x*b.x+b.y*b.y+b.z*b.z;
        if(w>peak){peak=w;tap_parcel=i;}
        // A zero-amplitude query locates the strongest material
        // contribution without changing velocity or dirty state.
        if(U==0.f)continue;
        g_vx[i]+=U*(c*b.x+s*b.y);
        g_vy[i]+=U*(c*b.y-s*b.x);
        g_vz[i]+=U*b.z;
        g_n3a[i]=2;
        n++;
    }
    return n;
}
// Estimate an interior spheroid from the retained volume. This leaves
// the analytic mode strictly inside both walls of a tapered vessel.
static double measure_roll(float dt,float gx,float gy,float gz,float c,float s,
                           float r0,float slope,float base,float height,
                           float ux,float uy,float uz){
    int n=0;
    for(int i=0;i<WSIM_N;i++)n+=g_inside[i]!=0;
    if(n<64)return 0;
    float volume=n*spacing*spacing*spacing/3.141592654f;
    float a=r0+slope*base,h=.75f*(height-base);
    for(int j=0;j<5;j++){
        float b=a+slope*h;
        h=wf_clamp(h+(volume-h*(a*a+a*b+b*b)/3)/(b*b),0,height-base);
    }
    float H=.49f*h,R=.98f*(a+(slope<0?slope*h:0));
    if(H<2*spacing||R<2*spacing)return 0;
    float ir2=1/(R*R),ih2=1/(H*H);
    double mx=0,my=0,mz=0,norm=0;
    int count=0;
    for(int i=0;i<WSIM_N;i++){
        roll_work()[i]=(Roll){0};
        if(!g_inside[i])continue;
        float dx=g_px[i]-(gx-dt*ux),dy=g_py[i]-(gy-dt*uy);
        Roll v=a4_mode(c*dx-s*dy,s*dx+c*dy-base-.5f*h,g_pz[i]-(gz-dt*uz),ir2,ih2);
        if(v.x==0 && v.y==0 && v.z==0)continue;
        roll_work()[i]=v;mx+=v.x;my+=v.y;mz+=v.z;count++;
    }
    if(count<32)return 0;
    // Remove the sampling bias of the discrete marker positions. A pure
    // translation cannot generate a circulation or receive an impulse.
    float x=mx/count,y=my/count,z=mz/count;
    for(int i=0;i<WSIM_N;i++){
        Roll v=roll_work()[i];
        if(v.x==0 && v.y==0 && v.z==0)continue;
        v.x-=x;v.y-=y;v.z-=z;
        norm+=v.x*v.x+v.y*v.y+v.z*v.z;
        roll_work()[i]=v;
    }
    return norm>1.e-6?1/norm:0;
}
