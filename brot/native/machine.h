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
/* Milliseconds to the next native tick. A delayed observer cannot
 * discard outstanding ticks or advance the clock by reading this port. */
SS_EXPORT double ss_v12_until(double now){
    if(frozen_at>=0 || epoch_ms<0) return 0.;
    return epoch_ms+(double)issued/.060-now;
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
extern void ss_wsim_begin(uint64_t);
extern int64_t *ss_rod_receipts_ptr(void);
extern float ss_wsim_step_sub(float,int32_t,int32_t,int32_t,float,float,float,float,float,float,float,float,float,float,float,float,float,float,float);
static float last_pose[4];
SS_EXPORT float *ss_v12_pose(void){return last_pose;}
SS_EXPORT void ss_v12_water_phase(uint64_t tick){
    const int64_t *moment=ss_rod_receipts_ptr();
    for(unsigned c=0;c<12;c++)g_sector_boost[c]=ss_clamp_f(ss_fabs_f((float)moment[c])*.000085f,0,1.5f);
    ss_v12_set_sim_units((double)tick*6.875,(float)tick/60.f);
}
SS_EXPORT float ss_v12_water(uint64_t step, int32_t visible, float rb,float rr,float h,float base,float wall,
                            float a0,float x0,float y0,float z0, float da,float dx,float dy,float dz,uint32_t steps){
    if(frozen_at>=0 || steps<1)return -1.f;
    ss_wsim_begin(step);
    ss_v12_water_phase(step+1);
    float energy=0, lastY=y0;
    for(uint32_t i=1;i<=steps;i++) {
        float t=(float)i/(float)steps,a=a0+t*da;
        double ds,dc; ss_sincos_d((double)a,&ds,&dc);
        float c=(float)dc,s=(float)ds,side=ss_fabs_f(s);
        float floor=ss_fmax_f(side*rb,side*(rr-wall*.5f)-c*h+wall*.5f);
        float y=ss_fmax_f(floor,y0+t*dy);
        energy=ss_wsim_step_sub(1.f/(60*steps),(int32_t)step,1,visible,rb,rr,h,base,wall,a,da*60,
            x0+t*dx,y,z0+t*dz,dx*60,(y-lastY)*60*steps,dz*60,c,s);
        lastY=y;
    }
    last_pose[0]=a0+da; last_pose[1]=x0+dx; last_pose[2]=lastY; last_pose[3]=z0+dz;
    return energy;
}
#elif defined(SS_BROT)
#include "brot_visit.h"
/* A read of the live Julia path has a canonical lower endpoint in
   both directions. Keep all ordinary edits and law changes discrete.
   Only this three-double observation port is written. */
static double br_view[3];
static inline uint64_t br_parent_at(const BWord *e,BrTime step){
    return (uint64_t)br_join(e[B_ISSUE],e[B_ISSUE+1])+(uint64_t)(step-br_first(e));
}
SS_EXPORT const double *br_visit_view(const BWord *v,const BWord *r,int dir,BWord part){
    if(r[53]!=4 || (dir!=1 && dir!=-1) || part>16777216u)return 0;
    const BrTime at=br_at(v,r),lo=at-(dir<0);
    if(lo<br_start(v) || lo>=BR_LIMIT || lo-br_start(v)>=BR_LIMIT)return 0;
    BWord theta=r[66]-(dir<0);
    if(theta==UINT32_MAX)return 0;
    uint64_t tick;
    if(dir>0 && !v[B_REDO] && at==br_tip(v)){
        const BWord *e=v+v[B_HEAD];
        if(!v[B_HEAD] || !br_live(e) || br_stop(e)!=lo || br_parent_at(e,lo)!=issued)return 0;
        tick=issued;
    }else{
        BWord off=v[B_REDO];
        if(dir<0 && (!off || !br_live(v+off) || lo<br_first(v+off)))off=v[B_HEAD];
        const BWord *e=v+off;
        if(!off || !br_live(e) || lo<br_first(e) || lo>=br_stop(e))return 0;
        tick=br_parent_at(e,lo);
        if(lo==br_first(e)){
            const BWord *prev=v+e[B_PARENT];
            if(!e[B_PARENT] || !br_live(prev) || br_stop(prev)!=lo ||
                br_parent_at(prev,lo)!=tick)return 0;
        }
    }
    const double u=(double)part/16777216.;
    /* Evaluate the seven modes between the two native integer phases.
       Lift the periodic seam before taking the fractional coordinate.
       Preserve the exact existing operation order at each endpoint. */
    int64_t a=(int64_t)ss_v12_wrapped(((double)tick/60.)*412.5);
    int64_t b=(int64_t)ss_v12_wrapped(((double)(tick+1)/60.)*412.5);
    if(b<a)b+=2250000;
    double oh[7];
    for(int j=0;j<7;j++){
        int64_t h=g_harm_h[j];
        double m=ss_pos_mod(h*(a-SS_BR),SS_UNITS)+(double)(h*(b-a))*u;
        if(m>=SS_UNITS)m-=SS_UNITS;
        double s,c;
        ss_sincos_d(SS_TWO_PI_D*m/(double)SS_UNITS,&s,&c);
        oh[j]=g_harm_wm[j]*s;
    }
    br_view[0]=(double)theta+u;
    br_view[1]=ss_v12_mode(0,oh);
    br_view[2]=ss_v12_mode(3,oh);
    return br_view;
}

/* Resolve every unobserved deadline between the two parent coordinates.
   Each of the seven harmonics depends only on the absolute issued tick.
   Cap the live suffix at the child's final representable coordinate so
   its last q0 and q3 come from that tick, even at the end of the range. */
SS_EXPORT double ss_brot_advance_due(double now,double limit){
    if(frozen_at>=0 || epoch_ms<0 || !(now>=epoch_ms && now-epoch_ms<=BR_LIMIT) ||
       !br_count(limit) || limit<1)return 0;
    uint64_t goal=1+(uint64_t)((now-epoch_ms)*.060);
    if(goal<=issued)return 0;
    uint64_t n=goal-issued;
    if(n>(uint64_t)limit)n=(uint64_t)limit;
    issued+=n;
    double t=(double)issued/60.;
    ss_v12_set_sim_units(t*412.5,(float)t);
    return (double)n;
}

/* A document can be reconstructed at the same entry. Work in its first
   performance time coordinate, including the interval without a display. */
SS_EXPORT double ss_v12_epoch(void){return epoch_ms;}
SS_EXPORT double ss_v12_resume(double epoch,double ticks,double now,int paused){
    if(epoch_ms>=0 || issued || frozen_at>=0 || !(epoch>=0 && epoch<=now) ||
       !(ticks>=1 && ticks<=0x1.fffffffffffffp+52) || ticks!=__builtin_floor(ticks) ||
       !(now-epoch<=0x1.fffffffffffffp+52))return -1.;
    uint64_t goal=1+(uint64_t)((now-epoch)*.060);
    if((uint64_t)ticks>goal+1)return -1.;
    ss_v12_observe();
    epoch_ms=epoch;issued=(uint64_t)ticks;
    /* While the visitor has paused the child, the parent ring has no
       step-dependent input. Its seven harmonics resolve at the absolute
       deadline. Live children instead receive every outstanding tick. */
    if(paused && goal>issued){
        issued=goal;
        const double t=(double)issued/60.;
        ss_v12_set_sim_units(t*412.5,(float)t);
    }
    return (double)issued;
}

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
