/* The pressure grid only resolves the free surface to a fraction of a
 * cell. For small waves retain the two horizontal first moments of the
 * marker volume. The first antisymmetric potential supplies the missing
 * low-frequency pressure response. There is no stored phase or clock.
 *
 * Circular cylinder dispersion and reference cases: Royon-Lebeaud,
 * Hopfinger & Cartellier, JFM 577 (2007), doi:10.1017/S0022112007004764.
 * For a tapered vessel we use its radius at the mean free surface. */

typedef struct {
    int n;
    float c,s,weight;
    double u,w,xx,xz,zz;
} FirstMode;

static float decay_kernel(float x){
    float a=wf_clamp(x,0,20)*(1.f/128.f);
    float t=(1-a)/(1+a);
    for(int i=0;i<6;i++)t*=t;
    return t;
}
static FirstMode free_surface(float dt,float gx,float gy,float gz,float c,float s,
                              float ux,float uy,float uz,float spin,
                              float rb,float slope,float base,float height){
    FirstMode m={.c=c,.s=s};
    if(c<.88f)return m;
    int n=0;
    for(int i=0;i<WSIM_N;i++)n+=g_inside[i]!=0;
    if(n<32)return m;
    float volume=n*spacing*spacing*spacing/3.141592654f;
    float a=rb+slope*base,depth=height-base,h=.75f*depth;
    for(int k=0;k<5;k++){
        float b=a+slope*h;
        h=wf_clamp(h+(volume-h*(a*a+a*b+b*b)/3)/(b*b),0,depth);
    }
    if(h<2*spacing)return m;
    float radius=a+slope*h;
    const float root=1.841183781f; // first positive zero of J1'
    float k=root/radius,e=decay_kernel(2*k*h),tanh_kh=(1-e)/(1+e);
    float omega2=9.80665f*c*k*tanh_kh;
    float omega=wf_sqrt(omega2);
    // Leave overturning waves, rapid hand motion and breaking crests to
    // the nonlinear pressure solve. The approximation is linear in slope.
    float weight=wf_clamp((.46f-wf_abs(s))/.26f,0,1)*wf_clamp(1-2*wf_abs(spin)/omega,0,1);
    if(weight<=0)return m;
    double xmoment=0,zmoment=0,vel=0,lat=0;
    double gu=0,gw=0,gxx=0,gxz=0,gzz=0;
    float inverse=1.f/(1+e);
    for(int i=0;i<WSIM_N;i++)if(g_inside[i]){
        float dx=g_px[i]-gx+dt*ux,dy=g_py[i]-gy+dt*uy;
        float u=c*dx-s*dy,y=s*dx+c*dy-base,v=g_pz[i]-gz+dt*uz;
        xmoment+=u;zmoment+=v;
        vel+=c*(g_vx[i]-ux)-s*(g_vy[i]-uy)-spin*(y+base);
        lat+=g_vz[i]-uz;
        // Gradient of (x,z) J1(k r)/(k r) cosh(k y)/cosh(k h).
        // The series is regular on the axis. Normal velocity vanishes
        // at the bottom and the derivative vanishes at the cylinder wall.
        float ly=wf_clamp(y,0,h);
        float r=a+slope*ly;
        float x=u/r,z=v/r;
        float t=.25f*root*root*wf_clamp(x*x+z*z,0,1);
        float F=1+t*(-.5f+t*(1.f/12+t*(-1.f/144+t*(1.f/2880-t/86400))));
        float D=.5f*root*root*(-.5f+t*(1.f/6+t*(-1.f/48+t*(1.f/720-t/17280))));
        float up=decay_kernel(k*(h-ly)),down=decay_kernel(k*(h+ly));
        float ch=(up+down)*inverse,sh=(up-down)*inverse;
        ModeGradient f={(F+D*x*x)*ch,D*x*z*ch,(F+D*z*z)*ch,k*F*u*sh,k*F*v*sh};
        flow_work()->mode[i]=f;
        m.xx+=f.xx;m.xz+=f.xz;m.zz+=f.zz;
        // Project the measured velocity onto both gradients in the
        // kinetic energy inner product. A sideways kick also excites
        // other modes and cannot put its entire energy in this one.
        float vx=c*(g_vx[i]-ux)-s*(g_vy[i]-uy)-spin*(y+base);
        float vy=s*(g_vx[i]-ux)+c*(g_vy[i]-uy)+spin*u;
        float vz=g_vz[i]-uz;
        gu+=f.xx*vx+f.xz*vz+f.yx*vy;
        gw+=f.xz*vx+f.zz*vz+f.yz*vy;
        gxx+=f.xx*f.xx+f.xz*f.xz+f.yx*f.yx;
        gxz+=f.xz*(f.xx+f.zz)+f.yx*f.yz;
        gzz+=f.xz*f.xz+f.zz*f.zz+f.yz*f.yz;
    }
    double gram=gxx*gzz-gxz*gxz;
    if(gram>1.e-7){
        double px=(gu*gzz-gw*gxz)/gram,pz=(gw*gxx-gu*gxz)/gram;
        double du=m.xx*px+m.xz*pz-vel, dw=m.xz*px+m.zz*pz-lat;
        // A uniform impulse hits the side wall immediately. Separate
        // the momentum that can survive in the free-surface mode from
        // the normal impulse taken up by the vessel. For small residuals
        // retain the pressure grid's mass transport.
        float ratio=(du*du+dw*dw)/(n*(double)n*9.80665*radius);
        float mix=wf_clamp(ratio/(.02f*.02f),0,1);
        vel+=mix*du;
        lat+=mix*dw;
    }
    double equilibrium=n*radius*radius*(s/c)/(4*volume/(radius*radius));
    double offset=xmoment-equilibrium;
    float amplitude=wf_sqrt(offset*offset+zmoment*zmoment)/(n*radius);
    float speed=wf_sqrt(vel*vel+lat*lat)/(n*omega*radius);
    weight*=wf_clamp((.17f-amplitude-speed)/.08f,0,1);
    m.n=n;m.weight=weight;
    // Symplectic kick. Particle advection supplies the drift, including
    // any imposed wall displacement. Dissipation is per physical second.
    float drag=1.f/(1+.02f*dt*omega);
    m.u=(vel-dt*omega2*offset)*drag+n*(c*ux-s*uy+spin*(base+h*.5f));
    m.w=(lat-dt*omega2*zmoment)*drag+n*uz;
    return m;
}
static void return_mode(FirstMode m){
    if(!m.n||m.weight<=0)return;
    double du=m.u,dw=m.w;
    for(int i=0;i<WSIM_N;i++)if(g_inside[i]){
        du-=m.c*g_vx[i]-m.s*g_vy[i];
        dw-=g_vz[i];
    }
    double det=m.xx*m.zz-m.xz*m.xz;
    if(det<1.e-7)return;
    float a=m.weight*(m.zz*du-m.xz*dw)/det,b=m.weight*(m.xx*dw-m.xz*du)/det;
    for(int i=0;i<WSIM_N;i++)if(g_inside[i]){
        ModeGradient f=flow_work()->mode[i];
        float x=f.xx*a+f.xz*b,y=f.yx*a+f.yz*b;
        g_vx[i]+=m.c*x+m.s*y;g_vy[i]+=m.c*y-m.s*x;
        g_vz[i]+=f.xz*a+f.zz*b;
    }
}
