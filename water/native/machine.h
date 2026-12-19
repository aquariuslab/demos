/* Executing clock, admission gate and immutable cutaway read port. The
 * presenter imports the actual plate from this tick, never a second clock. */
static double epoch_ms=-1.0, frozen_at=-1.0;
static uint64_t issued;
static double lens_state[41];
SS_EXPORT void ss_v12_hold(double now,int32_t hold){
    if(hold && frozen_at<0) frozen_at=now;
    if(!hold && frozen_at>=0) {
        if(epoch_ms>=0) epoch_ms+=now-frozen_at;
        frozen_at=-1;
    }
}
SS_EXPORT uint32_t ss_v12_due(double now){
    if(frozen_at>=0)return 0;
    if(epoch_ms<0) epoch_ms=now;
    if(now<epoch_ms)return 0;
    uint64_t goal=1+(uint64_t)((now-epoch_ms)*.060);
    /* Yield between small groups. Outstanding time remains due. */
    return goal>issued ? (uint32_t)((goal-issued)>4?4:goal-issued) : 0;
}
/* In equilibrium the uncoupled lens has a closed form. Evaluate just
 * its observed endpoint. A sleeping vessel never owes hidden fluid work. */
SS_EXPORT double ss_v12_sample(double now){
    if(frozen_at>=0)return 0;
    if(epoch_ms<0)epoch_ms=now;
    if(now<epoch_ms)return 0;
    uint64_t goal=1+(uint64_t)((now-epoch_ms)*.060);
    if(goal<=issued)return 0;
    uint64_t elapsed=goal-issued;
    issued=goal;
    const double t=(double)issued/60.;
    ss_v12_set_sim_units(t*412.5,(float)t);
    return (double)elapsed;
}
SS_EXPORT uint32_t ss_v12_advance(void) {
    if(frozen_at>=0)return 0;
    if(!g_init_done)ss_v12_init();
    issued++;
    const double t=(double)issued/60.;
    ss_v12_set_sim_units(t*412.5,(float)t);
    return 1;
}
SS_EXPORT double ss_v12_phase(void){return g_sim_units;}
SS_EXPORT double *ss_v12_read(void) {
    lens_state[0]=g_sim_units;lens_state[1]=g_time_sec;lens_state[2]=g_active_mask;
    lens_state[3]=g_energy_scale;lens_state[4]=g_pulse;
    for(int j=0;j<12;j++){
        lens_state[5+j]=g_q[j];lens_state[17+j]=g_flux[j];lens_state[29+j]=g_sector_boost[j];
    }
    return lens_state;
}
SS_EXPORT double *ss_v12_lens_ptr(void){return lens_state;}
SS_EXPORT void ss_v12_observe(void){
    g_sim_units=lens_state[0];g_time_sec=(float)lens_state[1];g_active_mask=(uint32_t)lens_state[2];
    g_energy_scale=(float)lens_state[3];g_pulse=(float)lens_state[4];
    for(int j=0;j<12;j++){
        g_q[j]=lens_state[5+j];g_flux[j]=lens_state[17+j];
        g_flux_norm[j]=(float)(g_flux[j]/SS_WA);
        g_sector_boost[j]=(float)lens_state[29+j];
    }
}

#if defined(SS_WATER)
#include "visit.h"
/* Fill the resident columns once, at their material address. The child
 * reader binds an existing basis and never enters this port. */
extern uint32_t *ss_material_words(void);
SS_EXPORT __attribute__((minsize)) void ss_water_fill(double rb,double rr,double h,double base,double wall,
                             double depth,double spacing,double full,double scale,int open){
    SSColumns *a=ss_columns();
    const unsigned layers=(unsigned)(depth/spacing+.5);
    const double slope=(rr-rb)/h, low=rb-wall+slope*base;
    const double golden=SS_PI_D*(3.-__builtin_sqrt(5.));
    unsigned idx=0;
    for(unsigned l=0;l<layers;l++){
        const double dy=depth*((l+1.)/layers), high=low+slope*dy;
        const double volume=SS_PI_D/3.*dy*(low*low+low*high+high*high);
        const unsigned end=l+1==layers ? SS_PARCELS :
            (unsigned)(SS_PARCELS*(volume/full)+.5);
        const double y=base+depth*((l+.5)/layers);
        const double radius=rb+(rr-rb)*y/h-wall;
        const double twist=l*SS_PI_D*(__builtin_sqrt(2.)-1.);
        const unsigned per=end-idx;
        for(unsigned k=0;idx<end && idx<SS_PARCELS;k++,idx++){
            const double cap=radius-.46*spacing, r0=radius*__builtin_sqrt((k+.5)/per);
            const double r=r0<cap?r0:cap;
            double s,c;
            ss_sincos_d(golden*k+twist,&s,&c);
            a->x[idx]=(float)(r*c);
            a->y[idx]=(float)y;
            a->z[idx]=(float)(r*s);
        }
    }
    __builtin_memset(a->heat,0,sizeof a->heat);
    __builtin_memset(a->n3a,0,sizeof a->n3a);
    __builtin_memset(a->inside,!open,sizeof a->inside);
    const uint32_t *words=ss_material_words();
    float *v[3]={a->vx,a->vy,a->vz};
    for(unsigned axis=0;axis<3;axis++){
        if(!scale){
            __builtin_memset(v[axis],0,sizeof a->vx);
            continue;
        }
        double sum=0;
        for(unsigned i=0;i<SS_PARCELS;i++){
            const unsigned sample=(words[i]>>(10*axis))&1023;
            v[axis][i]=(float)((sample-511.5)*scale);
            sum+=v[axis][i];
        }
        const double shift=sum/SS_PARCELS;
        for(unsigned i=0;i<SS_PARCELS;i++)v[axis][i]=(float)(v[axis][i]-shift);
    }
}
SS_EXPORT __attribute__((minsize)) void ss_water_resize(double radial,double vertical){
    SSColumns *a=ss_columns();
    for(unsigned i=0;i<SS_PARCELS;i++){
        a->x[i]=(float)(a->x[i]*radial);
        a->z[i]=(float)(a->z[i]*radial);
        double y=a->y[i]*vertical;
        a->y[i]=(float)(y<.024?.024:y);
    }
    __builtin_memset(a->n3a,2,sizeof a->n3a);
}
SS_EXPORT __attribute__((minsize)) double ss_water_heat(void){
    const SSColumns *a=ss_columns();
    double total=0;
    for(unsigned i=0;i<SS_PARCELS;i++)total+=a->heat[i];
    return total;
}
// Second radial moment at the current signed date. Preserve the
// binary64 order of the original sum, including a return through spill.
SS_EXPORT double ss_water_spread(double radius){
    const SSColumns *a=ss_columns();
    double sum=0;
    for(unsigned i=0;i<SS_PARCELS;i++){
        const double x=a->x[i],z=a->z[i];
        sum+=x*x+z*z;
    }
    const double excess=__builtin_sqrt(2.*sum/SS_PARCELS)-radius;
    return excess>0.?excess:0.;
}
/* Two 14-bit counts fit in a single read. No cached values to invalidate
 * on rewind, direct edits or a change of vessel. */
SS_EXPORT __attribute__((minsize)) unsigned ss_water_count(int open){
    const SSColumns *a=ss_columns();
    unsigned spilled=0,airborne=0;
    for(unsigned i=0;i<SS_PARCELS;i++){
        unsigned outside=open || !a->inside[i];
        spilled+=outside;
        airborne+=outside & (a->y[i]>.11);
    }
    return (airborne<<16)|spilled;
}
extern void ss_wsim_begin(uint64_t);
extern void ss_wsim_geometry(float);
extern int64_t *ss_rod_receipts_ptr(void);
extern float ss_wsim_step_sub(float,int32_t,int32_t,int32_t,float,float,float,float,float,float,float,float,float,float,float,float,float,float,float);
extern int ss_flight_samples(float);
extern float ss_flight(int32_t,float*,float,float,float,float,float,float,float,float,float,float,int,int,int);
static float last_pose[4];
SS_EXPORT float *ss_v12_pose(void){return last_pose;}
/* The same rotation law drives both the displacement and the wall.
 * At small residual angles sin(a)-sin(a+da) discards the lower digits
 * of dx. A host libm difference can then reach a parcel and accumulate
 * in its heat on a later step. The half-angle product resolves dx even
 * if the two endpoint angles round to the same value.
 * dt=0 asks for the full target pose, without advancing the actuator. */
static double pivot_step[3];
SS_EXPORT const double *ss_v12_pivot(double a,double target,double speed,
                                     double height,double radius,double dt){
    const double w=5.2,b=1+w*dt;
    double da=target-a;
    if(dt>0)da=dt*(speed+w*w*dt*da)/(b*b);
    double sh,ch,sm,cm,sy,cy;
    ss_sincos_d(.5*da,&sh,&ch);
    ss_sincos_d(a+.5*da,&sm,&cm);
    ss_sincos_d(dt>0?a+da:target,&sy,&cy);
    pivot_step[0]=da;
    pivot_step[1]=-.96*height*cm*sh;
    pivot_step[2]=radius*__builtin_fabs(sy);
    return pivot_step;
}
SS_EXPORT void ss_v12_water_phase(uint64_t tick){
    const int64_t *moment=ss_rod_receipts_ptr();
    for(unsigned c=0;c<12;c++)g_sector_boost[c]=ss_clamp_f(ss_fabs_f((float)moment[c])*.000085f,0,1.5f);
    ss_v12_set_sim_units((double)tick*6.875,(float)tick/60.f);
}
/* The re-entry point holds a scalar cursor, not a duplicate liquid.
 * A synchronous optical observation can interrupt the existing sequence
 * between two pressure solves. The journal still receives one recipe and
 * one final state. Neither the visit clock nor any integral is repeated. */
static uint32_t exposed;
static uint64_t exposed_step;
SS_EXPORT uint32_t ss_v12_exposed(void){return exposed;}
uint32_t ss_v12_divisions(void){
    return incoming.free_body && exposed?2*exposed:incoming.steps;
}
static float liquid_range(uint64_t step,uint32_t first,uint32_t end,float lastY){
    const Recipe *r=&incoming;
    const uint32_t steps=r->steps;
    const int32_t visible=r->visible;
    const float rb=r->rb,rr=r->rr,h=r->h,base=r->base,wall=r->wall;
    const float a0=r->a0,x0=r->x0,y0=r->y0,z0=r->z0;
    const float da=r->da,dx=r->dx,dy=r->dy,dz=r->dz;
    float energy=0;
    for(uint32_t i=first;i<=end;i++) {
        float t=(float)i/(float)steps,a=a0+t*da;
        double ds,dc; ss_sincos_d((double)a,&ds,&dc);
        float c=(float)dc,s=(float)ds,side=ss_fabs_f(s);
        float floor=ss_fmax_f(side*rb,side*(rr-wall*.5f)-c*h+wall*.5f);
        float y=ss_fmax_f(floor,y0+t*dy);
        energy=ss_wsim_step_sub(1.f/(60*steps),(int32_t)step,1,visible,rb,rr,h,base,wall,a,da*60,
            x0+t*dx,y,z0+t*dz,dx*60,(y-lastY)*60*steps,dz*60,c,s);
        lastY=y;
    }
    float t=(float)end/(float)steps;
    last_pose[0]=a0+t*da;last_pose[1]=x0+t*dx;last_pose[2]=lastY;last_pose[3]=z0+t*dz;
    return energy;
}
SS_EXPORT float ss_v12_water(uint64_t step, int32_t visible, float rb,float rr,float h,float base,float wall,
                            float a0,float x0,float y0,float z0, float da,float dx,float dy,float dz,uint32_t steps,float spacing,int free_body,uint32_t cut){
    if(frozen_at>=0 || steps<1 || exposed)return -1.f;
    incoming=(Recipe){.visible=visible,.rb=rb,.rr=rr,.h=h,.base=base,.wall=wall,
        .a0=a0,.x0=x0,.y0=y0,.z0=z0,.da=da,.dx=dx,.dy=dy,.dz=dz,.steps=steps,
        .spacing=spacing,.free_body=free_body};
    __builtin_memcpy(incoming.rigid,ss_current+SS_WORDS-36-SS_GLASS_WORDS,sizeof incoming.rigid);
    ss_wsim_geometry(spacing);
    ss_wsim_begin(step);
    ss_v12_water_phase(step+1);
    if(free_body){
        int samples=ss_flight_samples(spacing);
        // Flight always has an even number of solves. Its midpoint
        // determines the original count without another stored word.
        if(cut && !ss_in_child){exposed=samples/2;exposed_step=step;}
        return ss_flight((int32_t)step,last_pose,rb,rr,h,base,wall,a0,x0,y0,z0,spacing,
                         samples,0,exposed?(int)exposed:samples);
    }
    if(cut && cut<steps && !ss_in_child){
        exposed=cut;exposed_step=step;
        return liquid_range(step,1,cut,y0);
    }
    return liquid_range(step,1,steps,y0);
}
SS_EXPORT float ss_v12_resume(void){
    if(!exposed)return -1.f;
    uint32_t first=exposed+1;
    exposed=0;
    if(incoming.free_body){
        const Recipe *r=&incoming;
        int start=(int)first-1, end=2*start;
        return ss_flight((int32_t)exposed_step,last_pose,r->rb,r->rr,r->h,r->base,r->wall,
                         last_pose[0],last_pose[1],last_pose[2],last_pose[3],r->spacing,end,start,end);
    }
    return liquid_range(exposed_step,first,incoming.steps,last_pose[2]);
}
extern int32_t ss_rod_edit(uint32_t,uint64_t,int32_t);
extern uint64_t ss_rod_sites(void);
extern uint64_t ss_rod_origin(uint64_t,uint64_t,uint64_t);
SS_EXPORT unsigned ss_visit_rebuild(uint64_t step,const Recipe *source){
    if(!ss_in_child || length_of(source)!=sizeof(Recipe))return 0;
    Recipe r=*source;
    __builtin_memcpy(ss_current+SS_WORDS-36-SS_GLASS_WORDS,r.rigid,sizeof r.rigid);
    if(r.lane>=0){
        uint64_t n=ss_rod_sites(),boundary=n*(r.lane%12)/24*2;
        ss_rod_edit(r.lane,ss_rod_origin(n,step*2,boundary),r.displacement);
    }
    if(ss_v12_water(step,r.visible,r.rb,r.rr,r.h,r.base,r.wall,r.a0,r.x0,r.y0,r.z0,
                    r.da,r.dx,r.dy,r.dz,r.steps,r.spacing,r.free_body,0)<0)return 0;
    __builtin_memcpy(ss_current+SS_WORDS-36,r.pose,sizeof r.pose);
    ss_visit_sync();
    return 1;
}
// Suspend only the quantities visible from the parent. Material,
// projection, clock and input records stay in this instance. A historical
// observation cannot perturb the live rod receipt or the optical lens.
extern void ss_enter_rods(void*,uint32_t,uint32_t);
extern void ss_leave_rods(void);
extern void ss_enter_liquid(void);
extern void ss_leave_liquid(void);
extern void ss_rod_scale(uint32_t);
static double saved_modes[41],saved_lens[41];
static float saved_pose[4];
static void *work_marks;
static uint32_t work_capacity,work_count;
SS_EXPORT void ss_visit_enter(uint32_t peak){
    if(ss_in_child || peak>UINT32_MAX/16)__builtin_trap();
    if(work_capacity<peak){
        void *next=retain(0,16*peak);
        if(work_count)__builtin_memcpy(next,work_marks,work_count*16);
        retire(work_marks);work_marks=next;work_capacity=peak;
    }
    __builtin_memcpy(saved_lens,lens_state,sizeof saved_lens);
    __builtin_memcpy(saved_modes,ss_v12_read(),sizeof saved_modes);
    __builtin_memcpy(saved_pose,last_pose,sizeof saved_pose);
    ss_enter_rods(work_marks,work_capacity,work_count);
    ss_enter_liquid();
    ss_in_child=1;
    const double *pose=(const double*)(ss_current+SS_WORDS-36);
    ss_rod_scale((uint32_t)pose[14]);
}
SS_EXPORT void ss_visit_leave(void){
    if(!ss_in_child)__builtin_trap();
    work_count=ss_mark_count();
    ss_in_child=0;
    ss_leave_liquid();
    ss_leave_rods();
    __builtin_memcpy(lens_state,saved_modes,sizeof saved_modes);
    ss_v12_observe();
    __builtin_memcpy(lens_state,saved_lens,sizeof saved_lens);
    __builtin_memcpy(last_pose,saved_pose,sizeof saved_pose);
}
#elif defined(SS_BROT)
extern uint32_t ss_brot_build_ref_bla(int32_t,int32_t);
extern double *ss_brot_ref_orbit_ptr(void);
SS_EXPORT uint32_t ss_v12_reference(int family,int limit) {
    const uint32_t count=ss_brot_build_ref_bla(family,limit);
    const double *z=ss_brot_ref_orbit_ptr();
    double energy[12]={0};
    for(uint32_t k=0;k<count;k++) energy[k%12]+=z[2*k]*z[2*k]+z[2*k+1]*z[2*k+1];
    if(frozen_at<0)for(int i=0;i<12;i++)g_sector_boost[i]=ss_clamp_f((float)(energy[i]*12/(1+count)),0,1.5f);
    return count;
}
static uint32_t registers[68*3];
SS_EXPORT uint32_t *ss_v12_registers(void){return registers;}
SS_EXPORT int ss_v12_transition(int inverse){
    if(frozen_at>=0)return 0;
    for(int sector=0;sector<12;sector++)for(int i=sector;i<68;i+=12){
        if(!inverse) registers[i+136]=registers[i]^registers[i+68];
        registers[i]^=registers[i+136];
    }
    return 1;
}
#elif defined(SS_BEACH)
extern void ss_beach_lat_phase_a_rows(int,int);
extern void ss_beach_lat_phase_b_rows(int,int,int);
extern void ss_beach_lat_phase_c_rows(int,int);
extern int ss_beach_lat_clock(void);
extern int ss_beach_lat_update(void);
extern int32_t *ss_beach_lat_fz_ptr(void);
SS_EXPORT int ss_v12_coast(int stage,int lo,int hi) {
    if(frozen_at>=0 || lo<0 || hi>256 || lo>=hi)return -1;
    if(stage==0)ss_beach_lat_phase_a_rows(lo,hi);
    else if(stage==1)ss_beach_lat_phase_b_rows(lo,hi,1);
    else if(stage==2)ss_beach_lat_phase_c_rows(lo,hi);
    else if(stage==3)return ss_beach_lat_update();
    else return -1;
    return 1;
}
SS_EXPORT double *ss_v12_coast_read(void) {
    int32_t step=ss_beach_lat_clock();
    ss_v12_set_sim_units((double)step*3.4375,(float)step/120.f);
    const int32_t *flux=ss_beach_lat_fz_ptr();
    /* This plane is the cross-shore seam of the master partition. */
    for(int c=0;c<12;c++){
        int64_t sum=0;
        for(int col=(c*512)/12;col<((c+1)*512)/12;col++)
            sum+=flux[99*512+col];
        const float flow=ss_fabs_f((float)sum)/(4194304.f*42.666667f);
        g_sector_boost[c]=1.5f*flow/(flow+.085f);
    }
    return ss_v12_read();
}
#endif
