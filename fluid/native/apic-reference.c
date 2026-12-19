#include "runtime.h"
static float nozzle_x;
#include "pinned.h"
#define API __attribute__((visibility("default")))
#define N NP_SCALE_64K
#define LOG_CAP 131072
typedef struct {
    int at;
    int which;
    FluidObstacle shape;
} Event;
static FluidSim sim;
static Event *history;
static int frontier,cursor,tick,edited,error,last_legs;
static int emit_start;
static float inlet[3];
static ObstacleSweep *motion;
#define sweep (*motion)
static uint32_t *slotmap,*ids;
static float *xyz, box[3]={TANK_W,TANK_H,TANK_D},poses[6*MAX_OBSTACLES];
static int publish(void){
    int count=sim.pour_cursor;
    if(count<0||count>N){error=1;return 0;}
    for(int i=0;i<count;i++){
        int j=slotmap[i],l=j&31;
        FluidTile32 *t=&sim.tiles[j>>5];
        if(!t->active[l]||!isfinite(t->px[l])||!isfinite(t->py[l])||!isfinite(t->pz[l])){
            error=2;return 0;
        }
        xyz[i*3]=t->px[l];xyz[i*3+1]=t->py[l];xyz[i*3+2]=t->pz[l];
    }
    for(int i=0;i<MAX_OBSTACLES;i++){
        FluidObstacle *o=&sim.scen.obs[i];
        float *v=&poses[6*i];
        v[0]=i<sim.scen.n_obs ? o->kind:-1;
        v[1]=o->cx;v[2]=o->cy;v[3]=o->r;v[4]=o->x1;v[5]=o->y1;
    }
    inlet[0]=nozzle_x;
    inlet[1]=0.5f*TANK_D;
    inlet[2]=(float)(sim.scen.has_pour && sim.pour_cursor<N);
    return !error;
}
static void set_obstacles(FluidObstacle *obs,int n){
    if(n==sim.scen.n_obs&&!memcmp(obs,sim.scen.obs,n*sizeof(*obs)))return;
    sim.scen.n_obs=n;
    memset(sim.scen.obs,0,sizeof(sim.scen.obs));
    memcpy(sim.scen.obs,obs,n*sizeof(*obs));
    int x=sim.apic.gx,y=sim.apic.gy,z=sim.apic.gz;
    uintptr_t end=arena;arena=apic_start;
    apic_alloc(&sim.apic,x,y,z,&sim.scen);
    arena=end;
}
static void apply(FluidObstacle *p,int *n,Event *e){
    if(e->which<0){
        *n=e->shape.kind<0?0:1;
        if(*n)p[0]=e->shape;
    }else p[e->which]=e->shape;
}
/* Each arrival can append at most one leg. Teleports and changes of geometry
   split a path. The earlier moving parts still act in order within this tick. */
static FluidObstacle (*states)[MAX_OBSTACLES];
static struct Segment { uint16_t from,to; uint8_t count; } *parts;
static bool same_bodies(const FluidObstacle *a,const FluidObstacle *b,const FluidObstacle *c,int n){
    for(int i=0;i<n;i++){
        bool before=a[i].cx!=b[i].cx||a[i].cy!=b[i].cy;
        bool after=b[i].cx!=c[i].cx||b[i].cy!=c[i].cy;
        if(before!=after)return false;
    }
    return true;
}
static void reset(void){
    arena=(uintptr_t)&__heap_base;
    history=xalloc(LOG_CAP*sizeof(*history));
    motion=xalloc(sizeof(*motion));
    slotmap=xalloc(2*N*sizeof(*slotmap));ids=xalloc(N*sizeof(*ids));
    xyz=xalloc(3*N*sizeof(*xyz));
    states=xalloc((SWEEP_MAX_LEGS+1)*sizeof(*states));
    parts=xalloc(SWEEP_MAX_LEGS*sizeof(*parts));
    init_cohesion();
    cursor=tick=edited=error=last_legs=0;
    g_audit=(AuditStats){0};
    fluid_init_storage(&sim,N,SCEN_TEST_HERO_WATER,1,1,genome[G_APIC_GRID_SCALE],
                       1,genome[G_SUB_N3A_ENABLE]>=.5f,1,0,.06,FLUID_SHARED);
    emit_start=sim.pour_cursor;
    nozzle_x=sim.scen.pour_x;
    for(int i=0;i<N;i++)slotmap[i]=ids[i]=i;
}
static int advance_raw(int stress){
    if(error)return 0;
    int n=sim.scen.n_obs,legs=0,previous=0,used=0;
    bool separated=true;
    memcpy(states[0],sim.scen.obs,sizeof(states[0]));
    while(cursor<frontier&&history[cursor].at==tick){
        if(used>=SWEEP_MAX_LEGS){error=5;return 0;}
        Event *e=&history[cursor++];
        int old=n, next=++used;
        memcpy(states[next],states[previous],sizeof(states[next]));
        apply(states[next],&n,e);
        if(old!=n||!obstacle_translation(states[previous],states[next],n)){
            separated=true;
        }else if(memcmp(states[previous],states[next],n*sizeof(FluidObstacle))){
            if(separated||!same_bodies(states[parts[legs-1].from],states[previous],states[next],n)||
                    obstacle_turn(states[parts[legs-1].from],states[previous],states[next],n)){
                parts[legs++]=(struct Segment){previous,next,n};
            }else parts[legs-1].to=next;
            separated=false;
        }
        previous=next;edited=1;
    }
    sweep.count=0;int moving=0;last_legs=legs;
    if(legs){
        float dt=STEP_DT/(float)legs;
        for(int j=0;j<legs;j++){
            struct Segment segment=parts[j];sweep.legs[j].count=0;
            sweep_add_leg(&sweep,states[segment.from],states[segment.to],segment.count,dt);
            moving|=sweep.legs[j].count;
        }
    }
    emit_start=sim.pour_cursor;
    FluidObstacle *target=states[previous];
    set_obstacles(target,n);
    const FluidTile32 *before=sim.tiles;
    fluid_step_with_sweep(&sim,genome,STEP_DT,1,stress,1,moving?&sweep:NULL,edited);
    // Bucket counts have finished their last read. The next sort resets
    // them before use. Preserve the old ID permutation in that same area.

    if(before!=sim.tiles&&fluid_slots_reorder(slotmap,&sim)){error=3;return 0;}
    if(g_audit.mac_errors||g_audit.rollback_memcmp_failures){error=4;return 0;}
    tick++;
    return 1;
}
static int pending,rewound;
#include "overlay.h"
static int queue(int which,int kind,float cx,float cy,float r,float x1,float y1){
    if(error||kind< -1||kind>1||which< -1||which>=MAX_OBSTACLES)return 0;
    if(kind>=0&&(!(r>0&&r<=TANK_H/2)||!(cx>=0&&cx<=TANK_W&&cy>=0&&cy<=TANK_H)||
        (kind&&!(x1>=0&&x1<=TANK_W&&y1>=0&&y1<=TANK_H))))return 0;
    if(kind<=0)x1=y1=0;
    int n=sim.scen.n_obs;
    if(!rewound){
        for(int i=cursor;i<frontier&&history[i].at==tick;i++)
            if(history[i].which<0)n=history[i].shape.kind<0?0:1;
    }
    if(which>=n||(which>=0&&kind<0))return 0;
    if(pending>=SWEEP_MAX_LEGS||(rewound?cursor:frontier)>=LOG_CAP)return 0;
    if(rewound){frontier=cursor;rewound=0;discard_future();}
    history[frontier++]=(Event){tick,which,{cx,cy,r,kind,x1,y1}};
    ++pending;
    return 1;
}
API int fluid_init(void){frontier=pending=rewound=0;reset();open_span();return publish();}
API int fluid_pose(int kind,float x,float y,float r,float x1,float y1){return queue(-1,kind,x,y,r,x1,y1);}
API int fluid_move(int index,int kind,float x,float y,float r,float x1,float y1){return queue(index,kind,x,y,r,x1,y1);}
API int fluid_step(void){pending=0;return advance(0)&&publish();}
API int fluid_seek(int date){
    if(date<0)return 0;
    if(date==tick&&!error)return 1;
    if(error)return 0;
    int earlier=date<oldest;
    if(earlier){
        // No older physical corrections are retained. This is a separately
        // counted deterministic rebuild over the admitted control stream.
        reset();oldest=newest=primed=held_bytes=0;
        rewound=1;rebuilds++;
    }else if(date<tick){
        rewound=1;while(tick>date)if(!cross(-1))return 0;
    }
    pending=0;
    while(tick<date){if(!advance(0))return 0;if(earlier)replay_steps++;}
    return publish();
}
API float fluid_dt(void){return STEP_DT;}
API int fluid_clock(void){return tick;}
API int fluid_count(void){return sim.pour_cursor;}
API int fluid_obstacle_count(void){return sim.scen.n_obs;}
API float *fluid_xyz(void){return xyz;}
API float *fluid_obstacle(void){return poses;}
API float *fluid_box(void){return box;}
API uint32_t *fluid_ids(void){return ids;}
API int fluid_n5(void){return sim.n5_rollbacks;}
API int fluid_mac_errors(void){return (int)g_audit.mac_errors;}
API int fluid_rollback_errors(void){return (int)g_audit.rollback_memcmp_failures;}
API int fluid_bytes(void){return upper;}
API int fluid_legs(void){return last_legs;}
API int fluid_events(void){return frontier;}
API int fluid_error(void){return error;}
API double fluid_energy(void){return sim.last_ke;}
#ifdef PROBE
API int fluid_stress(void){return advance(1)&&publish();}
#endif

API float *fluid_inlet(void){return inlet;}
API int fluid_emit_start(void){return emit_start;}
API int fluid_emit_count(void){return sim.pour_cursor-emit_start;}
API float fluid_time(void){return sim.sim_time;}

#include "verify.h"
