/* During flight solve wall motion and liquid motion at the same time.
 * The pressure solve uses the moving wall as its boundary. Return the
 * net impulse to the coupled system as the minimum-energy rigid velocity
 * correction. All quantities here are in units of one marker's mass.
 * A hand or a supporting table can exchange momentum with the vessel. */
extern float ss_wsim_step_sub(float,int32_t,int32_t,int32_t,float,float,float,float,float,float,float,float,float,float,float,float,float,float,float);
extern uint8_t *ss_wsim_inside_ptr(void);
static int cargo[SS_OPT_MAX_ENTITIES];
typedef struct {double x,y,z,spin,px,py,pz;} Momentum;
static Momentum onboard(int count,float cx,float cy,float dt){
    float gravity=-9.80665f*dt;
    float *x=ss_wsim_px_ptr(),*y=ss_wsim_py_ptr(),*z=ss_wsim_pz_ptr();
    float *vx=ss_wsim_vx_ptr(),*vy=ss_wsim_vy_ptr(),*vz=ss_wsim_vz_ptr();
    Momentum p={0};
    for(int j=0;j<count;j++){
        int i=cargo[j];
        double u=vx[i],v=vy[i]+gravity;
        p.x+=u;p.y+=v;p.z+=vz[i];
        double rx=x[i]-cx+dt*u,ry=y[i]-cy+dt*(v-.5*gravity);
        p.px+=rx;p.py+=ry;p.pz+=z[i]+dt*vz[i];
        p.spin+=ry*u-rx*v;
    }
    return p;
}
static void recoil(int count,float cx,float cy,double mass,float inertia,Momentum before,float *pose,float floor){
    if(!count)return;
    float *x=ss_wsim_px_ptr(),*y=ss_wsim_py_ptr(),*z=ss_wsim_pz_ptr();
    float *vx=ss_wsim_vx_ptr(),*vy=ss_wsim_vy_ptr(),*vz=ss_wsim_vz_ptr();
    Momentum after=onboard(count,cx,cy,0);
    double dx=0,dy=0,I=mass*inertia,total=mass+count;
    for(int j=0;j<count;j++){
        int i=cargo[j];
        double rx=x[i]-cx,ry=y[i]-cy;
        dx+=rx;dy+=ry;I+=rx*rx+ry*ry;
    }
    dx/=total;dy/=total;I-=total*(dx*dx+dy*dy);
    double u=before.x-after.x,v=before.y-after.y;
    // Project position error onto a shared translation. This leaves all
    // liquid-to-wall distances unchanged. Respect the unilateral support.
    double tx=(before.px-after.px)/total,ty=(before.py-after.py)/total;
    double tz=(before.pz-after.pz)/total;
    if(pose[2]+ty<floor)ty=floor-pose[2];
    pose[1]+=tx;pose[2]+=ty;pose[3]+=tz;
    double shift=ty*(mass*body.v.x+before.x)-tx*(mass*body.v.y+before.y);
    double omega=(before.spin-after.spin-shift-dy*u+dx*v)/I;
    // Express the centre-of-mass correction at the shell centre.
    u=u/total-dy*omega; v=v/total+dx*omega;
    double w=(before.z-after.z)/total;
    body.v.x+=u;body.v.y+=v;body.v.z+=w;body.w+=omega;
    for(int j=0;j<count;j++){
        int i=cargo[j];
        vx[i]+=u+omega*(y[i]-cy);
        vy[i]+=v-omega*(x[i]-cx);
        vz[i]+=w;
        x[i]+=tx;y[i]+=ty;z[i]+=tz;
    }
}
int ss_flight_samples(float spacing){
    int samples=body.count ? 2 : 4;
    if(body.count){
        // After impact keep the liquid and fragments on the same clock.
        // Estimate travel over this frame, including gravity. Double the
        // subdivision if a parcel would travel over 0.74 spacings per
        // substep. The estimate is rebuilt from the restored state.
        float *x=ss_wsim_vx_ptr(),*y=ss_wsim_vy_ptr(),*z=ss_wsim_vz_ptr();
        float speed2=0;
        for(int j=0;j<SS_OPT_MAX_ENTITIES;j++){
            float s=x[j]*x[j]+y[j]*y[j]+z[j]*z[j];
            speed2=ss_fmax(speed2,s);
        }
        float travel=(ss_sqrt(speed2)+9.80665f/60)/60;
        while(samples<16 && travel>.74f*spacing*samples)samples*=2;
    }
    return samples;
}
// The aperture may read between any two solves. Each range uses the
// subdivision chosen from the incoming velocities, including after a
// fracture. No second estimate is taken from the interrupted flight.
float ss_flight(int32_t tick,float *pose,float rb,float rr,float h,float base,float wall,
                float a,float x,float y,float z,float spacing,int samples,int first,int end){
    GlassSection shell=section(rb,rr,h,base,wall);
    float mass=2.5f*(shell.base_volume+shell.wall_volume)/(spacing*spacing*spacing);
    float dt=1.f/(60*samples),energy=0;
    for(int k=first;k<end;k++){
        int steps=samples<4?4/samples:1;
        float *q=advance_glass(a,x,y,z,rb,rr,h,base,wall,shell,steps,dt/steps);
        float s=ss_sin(q[0]),c=ss_cos(q[0]);
        float cy=q[2]+shell.centre*c,cx=q[1]+shell.centre*s;
        float floor=ss_fmax(ss_abs(s)*rb,ss_abs(s)*(rr-wall*.5f)-c*h+wall*.5f);
        int airborne=!body.count && body.free && q[2]>floor+1.e-5f;
        Momentum old={0};
        int count=0;
        if(airborne){
            uint8_t *inside=ss_wsim_inside_ptr();
            for(int i=0;i<SS_OPT_MAX_ENTITIES;i++)if(inside[i])cargo[count++]=i;
            old=onboard(count,cx,cy,dt);
        }
        // In free fall use end velocities. Both liquid and wall have
        // already received the gravitational impulse for this substep.
        float ux=airborne?body.v.x-body.w*shell.centre*c:(q[1]-x)/dt;
        float uy=airborne?body.v.y+body.w*shell.centre*s:(q[2]-y)/dt;
        energy=ss_wsim_step_sub(dt,tick,1,airborne?2:!body.count,rb,rr,h,base,wall,q[0],(q[0]-a)/dt,
                                q[1],q[2],q[3],ux,uy,(q[3]-z)/dt,c,s);
        if(airborne)recoil(count,cx,cy,mass,shell.inertia,old,q,floor);
        a=q[0];x=q[1];y=q[2];z=q[3];
    }
    pose[0]=a;pose[1]=x;pose[2]=y;pose[3]=z;
    return energy;
}
