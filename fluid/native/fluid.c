#include "runtime.h"
static float nozzle_x;
#include "pinned.h"
#define API __attribute__((visibility("default")))
#define N NP_SCALE_64K
#define LOG_CAP 131072
// Fixed material coordinates. Inactive slots belong to the inlet. No
// physical state is overwritten by birth, retirement or a direction change.
enum { NX=64, NY=36, NZ=6, Q=1<<24, SUB=5, INITIAL=3932, FEED=184 };
#define DT (STEP_DT/SUB)
#define UX ((float)(NX*Q)/TANK_W)
#define UY ((float)(NY*Q)/TANK_H)
#define UZ ((float)(NZ*Q)/TANK_D)
typedef struct {
    int x,y,z, u,v,w;
    // Bounded local thermal modes. Each mode couples in both directions.
    int8_t heat[32][3];
} Point;
// The original 32-byte handle has room for the substep of its grip.
// Real datesteps and all five intermediate boundaries share one cursor.
typedef struct { int at; int16_t which; uint16_t phase; FluidObstacle shape; } Event;
_Static_assert(sizeof(Event)==32,"grip layout");
typedef struct {
    Point p[N];
    uint32_t mass[(NX+1)*(NY+1)*(NZ+1)];
    FluidObstacle obs[MAX_OBSTACLES];
    int nobs,clock,count,cursor;
} Field;
static Field *field;
static Event *events;
static float *xyz,box[3]={TANK_W,TANK_H,TANK_D},inlet[3],poses[6*MAX_OBSTACLES];
static uint32_t *ids;
static unsigned opens,positive,negative,redo,high,frontier,pending;
static unsigned phase,forward_parts,inverse_parts;
static int admitted,queued_count;
static double energy;
static FluidScenario scene;
static uint32_t *material;
static inline int roundi(float x){return (int)__builtin_nearbyintf(x);}
static inline unsigned hash(unsigned a){
    a^=a>>16;a*=2246822519u;a^=a>>13;a*=3266489917u;return a^(a>>16);
}
static inline int count_at(int t){return t>=(N-INITIAL+FEED-1)/FEED?N:INITIAL+t*FEED;}
static inline float source_x(int t){return scene.pour_x+.08f*sinf((float)t*STEP_DT*2.2f);}
// Contact is a coordinate of the whole visit. Use the original joint
// wall/capsule solver for *all* claims, including light and touch. Keep
// the elastic coordinate, so the projection cannot lose a single bit.
typedef struct {int x,y,z;} Location;
static inline Location at_body(const Point *p,const FluidScenario *state){
    Location out={p->x,p->y,p->z};
    if(!state->n_obs)return out;
    float x=p->x/UX,y=p->y/UY;
    for(int j=0;j<state->n_obs;j++){
        const FluidObstacle *o=state->obs+j;
        float rad=o->r+SWEEP_PAD;
        float a=o->kind?o->x1:o->cx,b=o->kind?o->y1:o->cy;
        if(x<fminf(a,o->cx)-rad||x>fmaxf(a,o->cx)+rad||
           y<fminf(b,o->cy)-rad||y>fmaxf(b,o->cy)+rad)continue;
        float u=0,v=0,ox=x,oy=y;
        sweep_resolve_contacts(state,&x,&y,&u,&v,.00001f);
        if(x!=ox||y!=oy){
            out.x=clamp_i(roundi(x*UX),0,NX*Q-1);
            out.y=clamp_i(roundi(y*UY),0,NY*Q-1);
        }
        break;
    }
    return out;
}
static inline Location location(const Point *p){return at_body(p,&scene);}
static inline int corner(const Location *p){
    return (p->x>>24)+(NX+1)*((p->y>>24)+(NY+1)*(p->z>>24));
}
// Cloud in cell. The integer weights sum to 2^15 at every location.
// A moving point transfers its eight claims. The mesh is never drained,
// rescanned or reconstructed, in either direction.
static inline void deposit(const Location *p,int sign){
    uint32_t *m=field->mass+corner(p);
    unsigned x=(p->x>>19)&31,y=(p->y>>19)&31,z=(p->z>>19)&31;
    unsigned a=(32-x)*(32-y),b=x*(32-y),c=(32-x)*y,d=x*y;
    unsigned lo=(32-z)*sign,hi=z*sign;
    enum { Y=NX+1,Z=(NX+1)*(NY+1) };
    m[0]+=a*lo;m[1]+=b*lo;m[Y]+=c*lo;m[Y+1]+=d*lo;
    m[Z]+=a*hi;m[Z+1]+=b*hi;m[Z+Y]+=c*hi;m[Z+Y+1]+=d*hi;
}
static inline void mass_transfer(const Point *p,int sign){
    Location x=location(p);
    deposit(&x,sign);
}
// A pressure kick is a shear in phase space. No velocity is an
// argument of this force. Reflect the dual volumes at the tank walls.
static inline float cell_pressure(uint32_t m,int i,int j,int k){
    float volume=(i==0||i==NX?2.f:1.f)*(j==0||j==NY?2.f:1.f)*(k==0||k==NZ?2.f:1.f);
    const float rest=(TANK_W*TANK_H*TANK_D/(NX*NY*NZ))*N/.06048f;
    float rho=m*volume*(1.f/(32768.f*rest));
    float d=fmaxf(0.f,rho-0.88f);
    return d/(1.f+.5f*d);
}
// Every particle at a node sees the same dual volume and the same
// integer mass for a kick. Evaluate that pressure once, before moving
// any mass. The writer has exclusive use of the output until publish();
// no pressure page or time history is added to the parent.
enum { NODES=(NX+1)*(NY+1)*(NZ+1) };
_Static_assert(NODES<=3*N,"pressure must fit the closed aperture");
static inline void pressure_nodes(void){
    unsigned i=0;
    for(int z=0;z<=NZ;z++)for(int y=0;y<=NY;y++)for(int x=0;x<=NX;x++,i++)
        xyz[i]=cell_pressure(field->mass[i],x,y,z);
}
static inline float bilinear(float a,float b,float c,float d,float x,float y){
    return (1-y)*(a+x*(b-a))+y*(c+x*(d-c));
}
static inline float compress(Location *p,int *du,int *dv,int *dw){
    enum { Y=NX+1,Z=(NX+1)*(NY+1) };
    const float *m=xyz+corner(p);
    float a=m[0],b=m[1],c=m[Y],d=m[Y+1];
    float e=m[Z],f=m[Z+1],g=m[Z+Y],h=m[Z+Y+1];
    float u=(p->x&(Q-1))*(1.f/Q),v=(p->y&(Q-1))*(1.f/Q),w=(p->z&(Q-1))*(1.f/Q);
    const float c2=2.1f*2.1f*DT*DT/Q;
    *du=roundi(c2*UX*UX*bilinear(a-b,c-d,e-f,g-h,v,w));
    *dv=roundi(c2*UY*UY*bilinear(a-c,b-d,e-g,f-h,u,w));
    *dw=roundi(c2*UZ*UZ*bilinear(a-e,b-f,c-g,d-h,u,v));
    return a+b+c+d+e+f+g+h;
}
// Orthogonal exchange between resolved flow and an internal thermal
// coordinate, factored into three reversible integer shears. The internal
// modes remain part of this parcel whether it is wet, airborne or at rest.
static inline void exchange(int *v,int8_t *h,float t,float r){
    const float unit=262144.f;
    *v-=roundi(t*unit*(*h));
    // Integer heat lives between the half-unit endpoints. Reflect
    // its conjugate momentum too, so negating the three shears hits
    // the identical boundary even when the middle step crosses it.
    int transfer=roundi(r/unit*(*v));
    // At -2^31 there is no distinct opposite momentum. In this one
    // sector use the nearest whole number of heat spans. Each odd
    // crossing is a reflection, each even crossing is the identity.
    // Both are their own inverse, even when r changes sign.
    if(*v==INT32_MIN){
        int spans=((transfer<0?-transfer:transfer)+128)/256;
        if(spans&1)*h=(int8_t)(-1-*h);
        *v-=roundi(t*unit*(*h));
        return;
    }
    int next=*h+transfer;
    while(next< -128||next>127){
        next=next< -128?-257-next:255-next;
        *v=-*v;
    }
    *h=(int8_t)next;
    *v-=roundi(t*unit*(*h));
}
#ifdef FLUID_TEST
// Force the conjugate momentum onto the otherwise unpaired endpoint
// between the two heat shears, for both exchange strengths and signs.
API int check_singular(void){
    int count=0;
    const float factors[]={.47f,-.47f,.107f,-.107f};
    for(int k=0;k<4;k++)for(int a=-128;a<128;a++){
        const float t=factors[k],r=2*t/(1+t*t);
        int u=INT32_MIN+roundi(t*262144.f*a),v=u;
        int8_t h=a;
        exchange(&v,&h,t,r);
        exchange(&v,&h,-t,-r);
        if(v!=u||h!=a)return -1;
        count++;
    }
    return count;
}
API int check_heat(void){
    int count=0;
    const float t=.47f,r=2*t/(1+t*t);
    for(int a=-128;a<128;a++)for(int k=-1024;k<=1024;k+=3){
        int8_t h=a;
        int u=k*103425+1,v=u;
        exchange(&v,&h,t,r);
        exchange(&v,&h,-t,-r);
        if(v!=u||h!=a)return -1;
        count++;
    }
    return count;
}
#endif
static inline void thermal(Point *p,unsigned i,unsigned phase,int s,float coupling){
    unsigned key=hash(material[i&8191]^i^phase*0x9e3779b9u);
    int8_t *bath=p->heat[(key>>4)%32];
    float t=coupling*s,r=2*t/(1+t*t);
    exchange(&p->u,&bath[0],key&2?t:-t,key&2?r:-r);
    exchange(&p->v,&bath[1],key&4?t:-t,key&4?r:-r);
    exchange(&p->w,&bath[2],key&8?t:-t,key&8?r:-r);
}
static inline float contact(Point *p,const FluidObstacle *o,float x,float y,int s){
    float a=o->cx,b=o->cy;
    if(o->kind){
        float dx=o->x1-a,dy=o->y1-b;
        float t=clamp_f(((x-a)*dx+(y-b)*dy)/fmaxf(dx*dx+dy*dy,1.e-12f),0,1);
        a+=t*dx;b+=t*dy;
    }
    float dx=x-a,dy=y-b,d2=dx*dx+dy*dy,rad=o->r+0.016f;
    if(d2>=rad*rad)return 0;
    float d=sqrtf(d2);
    if(d<1.e-9f){dy=1;d=1;rad+=1;}
    float kick=fminf(0.024f,1.58f*(rad-d))/d;
    p->u+=s*roundi(UX*dx*kick);
    p->v+=s*roundi(UY*dy*kick);
    return 1;
}
// Half-open integer tank. Reflect about the half-unit outside each
// endpoint. Equality at an endpoint has exactly one predecessor.
static inline void slide(int *x,int *v,int bound,int s){
    // The self-negative momentum cannot carry the sign of an odd
    // reflection. Choose the nearest whole number of tank widths,
    // so the position transform itself is a permutation of order 1 or 2.
    if(*v==INT32_MIN){
        uint32_t spans=(0x80000000u+(unsigned)bound/2u)/(unsigned)bound;
        if(spans&1)*x=bound-1-*x;
        return;
    }
    int64_t q=(int64_t)*x+s*(int64_t)*v;
    while((uint64_t)q>=(uint64_t)bound){
        q=q<0?-1-q:2*(int64_t)bound-1-q;
        *v=-*v;
    }
    *x=(int)q;
}
static inline void drift_point(Point *p,Location old,int s){
    slide(&p->x,&p->u,NX*Q,s);slide(&p->y,&p->v,NY*Q,s);slide(&p->z,&p->w,NZ*Q,s);
    Location next=location(p);
    // The eight integer weights use the cell and five fractional bits.
    // No claim moves if all three addressed coordinates are unchanged.
    if(((old.x^next.x)|(old.y^next.y)|(old.z^next.z))>>19){
        deposit(&old,-1);deposit(&next,1);
    }
}
static inline void impulse(int s,unsigned phase,float ax,int move_after){
    pressure_nodes();
    const int xkick=roundi(ax*DT*DT*UX),ykick=roundi(GRAVITY_Y*DT*DT*UY);
    for(int i=0;i<field->count;i++){
        Point *p=field->p+i;
        Location q=location(p);
        float x=p->x/UX,y=p->y/UY;
        int du,dv,dw;
        float packed=compress(&q,&du,&dv,&dw);
        float hit=0;
        for(int j=0;j<field->nobs;j++)hit+=contact(p,field->obs+j,x,y,s>0);
        float coupling=hit||y<.022f||x<.01f||x>TANK_W-.01f?.47f:(packed>.24f?.107f:0.f);
        if(s<0){
            if(coupling)thermal(p,i,phase,s,coupling);
            if(hit)for(int j=0;j<field->nobs;j++)contact(p,field->obs+j,x,y,-1);
        }
        p->u+=s*(du+xkick);p->v+=s*(dv+ykick);p->w+=s*dw;
        if(s>0&&coupling)thermal(p,i,phase,s,coupling);
        if(move_after)drift_point(p,q,s);
    }
}
// The inlet occupies the same identity space as the pool. Its supply
// is materialized once, at admission, from the parent's Pass-H field.
static void load_source(void){
    const float sp=DX*.92f;
    int i=0;
    uint64_t r=splitmix64(0xF100D000ull^((uint64_t)SCEN_TEST_HERO_WATER*0x9e3779b97f4a7c15ULL)^N);
    for(float y=.03f;i<INITIAL;y+=sp)for(float x=.03f;x<TANK_W-.03f&&i<INITIAL;x+=sp)
      for(float z=.02f;z<TANK_D-.02f&&i<INITIAL;z+=sp){
        float a=x+(float)(rng_u01(&r)-.5)*.12f*sp;
        float b=y+(float)(rng_u01(&r)-.5)*.12f*sp;
        float c=z+(float)(rng_u01(&r)-.5)*.12f*sp;
        Point *p=field->p+i++;
        *p=(Point){roundi(a*UX),roundi(b*UY),roundi(c*UZ),roundi((x<.50f?.65f:.15f)*DT*UX)};
        mass_transfer(p,1);
      }
    for(;i<N;i++){
        int t=(i-INITIAL)/FEED;
        r=splitmix64((uint64_t)material[i&8191]<<32|i);
        float x=source_x(t)+(float)(rng_u01(&r)-.5)*.060f;
        float y=scene.pour_y+(float)(rng_u01(&r)-.5)*.035f;
        float z=.5f*TANK_D+(float)(rng_u01(&r)-.5)*(TANK_D*.65f);
        float u=scene.pour_vx+(float)(rng_u01(&r)-.5)*.18f;
        float v=scene.pour_vy+(float)(rng_u01(&r)-.5)*.15f;
        float w=(float)(rng_u01(&r)-.5)*.12f;
        field->p[i]=(Point){roundi(x*UX),roundi(y*UY),roundi(z*UZ),roundi(u*DT*UX),roundi(v*DT*UY),roundi(w*DT*UZ)};
    }
}
static void inlet_turn(int n){
    while(field->count<n)mass_transfer(&field->p[field->count++],1);
    while(field->count>n)mass_transfer(&field->p[--field->count],-1);
}
// Each external pose uses exactly one admitted slot. Swapping a
// handle with the obstacle is its own inverse. The same slot holds
// either the incoming pose or the displaced pose, never both.
// A sweep changes momentum, never position, until its last grip.
// Use the closed aperture first as a spatial index for those grips,
// then for nodal pressure. Neither operand survives publication.
_Static_assert(N+NX*NY<=3*N,"sweep must fit the closed aperture");
static void index_grip(void){
    int *head=(int *)(void *)xyz,*next=head+NX*NY;
    memset(head,0xff,NX*NY*sizeof(int));
    for(int i=0;i<field->count;i++){
        const Point *p=field->p+i;
        int cell=(p->x>>24)+NX*(p->y>>24);
        next[i]=head[cell];
        head[cell]=i;
    }
}
static inline int grip_cell(float x,float units,int pad,int n){
    return clamp_i((int)(x*(units/Q))+pad,0,n-1);
}
static void push_leg(const FluidObstacle *a,const FluidObstacle *b,int s){
    if(a->kind!=b->kind||a->r!=b->r)return;
    float dx=b->cx-a->cx,dy=b->cy-a->cy,d2=dx*dx+dy*dy;
    if(d2<1.e-14f)return;
    int pieces=a->kind?1+(int)ceilf(hypotf(a->x1-a->cx,a->y1-a->cy)/a->r):1;
    if(pieces>64)pieces=64;
    float gain=fminf(.84f,.021f/sqrtf(d2)),rad=a->r+.0048f;
    // Include the entire initial capsule and its translated tip. A
    // point outside this envelope sees neither contact projection
    // nor sweep. For multiple obstacles retain every joint contact.
    float left=fminf(a->cx,a->kind?a->x1:a->cx)+fminf(0,dx);
    float right=fmaxf(a->cx,a->kind?a->x1:a->cx)+fmaxf(0,dx);
    float low=fminf(a->cy,a->kind?a->y1:a->cy)+fminf(0,dy);
    float high=fmaxf(a->cy,a->kind?a->y1:a->cy)+fmaxf(0,dy);
    const float reach=rad+SWEEP_PAD;
    const bool joint=scene.n_obs>1;
    int x0=joint?0:grip_cell(left-reach,UX,-1,NX);
    int x1=joint?NX-1:grip_cell(right+reach,UX,1,NX);
    int y0=joint?0:grip_cell(low-reach,UY,-1,NY);
    int y1=joint?NY-1:grip_cell(high+reach,UY,1,NY);
    const int *head=(const int *)(const void *)xyz,*next=head+NX*NY;
    for(int row=y0;row<=y1;row++)for(int col=x0;col<=x1;col++)
      for(int i=head[row*NX+col];i>=0;i=next[i]){
        Point *p=field->p+i;
        Location q=location(p);
        float x=q.x/UX-a->cx,y=q.y/UY-a->cy,best=rad*rad;
        for(int j=0;j<pieces;j++){
            float f=pieces>1?(float)j/(pieces-1):0;
            float vx=x-f*(a->x1-a->cx),vy=y-f*(a->y1-a->cy);
            float t=clamp_f((vx*dx+vy*dy)/d2,0,1);
            vx-=t*dx;vy-=t*dy;
            best=fminf(best,vx*vx+vy*vy);
        }
        float w=gain*(1-best/(rad*rad));
        p->u+=s*roundi(dx*w*UX);p->v+=s*roundi(dy*w*UY);
      }
}
static void move(Event *event,int s){
    int id=event->which<0?0:event->which;
    int n=event->which<0?-1-event->which:field->nobs;
    FluidObstacle *old=field->obs+id, *next=&event->shape;
    bool moving=n==field->nobs&&n>0;
    if(moving&&s>0)push_leg(old,next,s);
    FluidObstacle swap=*next;*next=*old;*old=swap;
    if(event->which<0)event->which=-1-field->nobs;
    field->nobs=n;
    scene.n_obs=n;scene.obs[id]=*old;
    if(moving&&s<0)push_leg(old,next,s);
}
static inline bool at_grip(unsigned i,int t,unsigned j){
    return events[i].at==t && events[i].phase==j;
}
static void sweep(int t,unsigned j,int s){
    unsigned cursor=field->cursor;
    if(s>0 ? cursor>=frontier || !at_grip(cursor,t,j) :
             !cursor || !at_grip(cursor-1,t,j))return;
    FluidScenario previous=scene;
    index_grip();
    if(s>0){
        do move(events+cursor++,1);
        while(cursor<frontier && at_grip(cursor,t,j));
    }else{
        do move(events+--cursor,-1);
        while(cursor && at_grip(cursor-1,t,j));
    }
    field->cursor=cursor;
    // No kick reads the mass mesh during a grip. Intermediate deposits
    // cancel exactly, even for bent paths. Every leg above still contributes
    // its own momentum at its own obstacle pose, including a closed loop.
    if(previous.n_obs==scene.n_obs &&
       !memcmp(previous.obs,scene.obs,scene.n_obs*sizeof(FluidObstacle)))return;
    for(int i=0;i<field->count;i++){
        const Point *p=field->p+i;
        Location a=at_body(p,&previous),b=location(p);
        if(((a.x^b.x)|(a.y^b.y))>>19){deposit(&a,-1);deposit(&b,1);}
    }
}
static inline int valid_grip(int n,int which,int kind,float x,float y,float r,float a,float b){
    if(which< -1||which>=MAX_OBSTACLES||kind< -1||kind>1)return 0;
    if(which>=0&&(which>=n||kind<0))return 0;
    return kind<0||((r>0&&r<=TANK_H/2)&&(x>=0&&x<=TANK_W&&y>=0&&y<=TANK_H)&&
                    (!kind||(a>=0&&a<=TANK_W&&b>=0&&b<=TANK_H)));
}
static inline void admit_grip(int which,int kind,float x,float y,float r,float a,float b){
    if(kind<=0)a=b=0;
    if(kind<0)x=y=r=0;
    if(which<0)queued_count=kind<0?0:1;
    else if(!pending)queued_count=field->nobs;
    frontier=field->cursor+pending;high=field->clock;
    events[frontier++]=(Event){field->clock,which<0?(kind<0?-1:-2):which,phase,{x,y,r,kind,a,b}};
    pending++;
}
static int queue(int which,int kind,float x,float y,float r,float a,float b){
    if(field->clock==INT32_MAX||field->cursor+pending>=LOG_CAP||
       !valid_grip(pending?queued_count:field->nobs,which,kind,x,y,r,a,b))return 0;
    admit_grip(which,kind,x,y,r,a,b);
    return 1;
}
// Walk part or all of one date on the same field. No second solver,
// saved display frame or reconstructed pose participates at a cut.
static void turn(int s,unsigned n){
    int t=field->clock-(s<0&&!phase);
    float time=(float)t*STEP_DT;
    float ax=scene.slosh_amp*sinf(scene.slosh_freq*time)*expf(-.14f*time);
    if(s>0){
        pending=0;
        if(!phase)inlet_turn(count_at(t+1));
        unsigned end=phase+n;
        for(unsigned j=phase;j<end;j++){
            sweep(t,j,1);
            impulse(1,(unsigned)t*SUB+j,ax,1);
        }
        forward_parts+=n;
        phase=end;
        if(phase==SUB){
            phase=0;field->clock=t+1;
            ++positive;
            if((unsigned)t<high)++redo;else high=t+1;
        }
    }else{
        if(!phase){phase=SUB;field->clock=t;++negative;}
        unsigned end=phase-n;
        bool drift_first=true;
        for(unsigned j=phase;j-->end;){
            if(drift_first)for(int i=0;i<field->count;i++){
                Point *p=field->p+i;
                drift_point(p,location(p),-1);
            }
            // A grip lies between its drift and the next inverse
            // drift. Only fuse across a boundary with no such input.
            bool grip=field->cursor && at_grip(field->cursor-1,t,j);
            impulse(-1,(unsigned)t*SUB+j,ax,j>end&&!grip);
            if(grip)sweep(t,j,-1);
            drift_first=grip;
        }
        phase=end;
        inverse_parts+=n;
        if(!phase)inlet_turn(count_at(t));
    }
}
static int emitted_at(void){
    return field->clock-(!phase&&field->clock>0);
}
static int publish(void){
    energy=0;
    for(int i=0;i<field->count;i++){
        const Point *p=field->p+i;
        Location q=location(p);
        xyz[3*i]=q.x/UX;xyz[3*i+1]=q.y/UY;xyz[3*i+2]=q.z/UZ;
        float u=p->u/(UX*DT),v=p->v/(UY*DT),w=p->w/(UZ*DT);
        energy+=u*u+v*v+w*w;
    }
    energy*=.5*60.48/N;
    for(int i=0;i<MAX_OBSTACLES;i++){
        const FluidObstacle *o=field->obs+i;
        float *a=poses+6*i;
        a[0]=i<field->nobs?o->kind:-1;a[1]=o->cx;a[2]=o->cy;a[3]=o->r;a[4]=o->x1;a[5]=o->y1;
    }
    inlet[0]=source_x(emitted_at());
    inlet[1]=TANK_D*.5f;inlet[2]=field->count<N;
    return 1;
}
API int fluid_init(void){
    if(admitted)return 0;
    admitted=1;opens++;
    arena=(uintptr_t)&__heap_base;
    field=xalloc(sizeof(*field));
    xyz=xalloc(N*3*sizeof(float));ids=xalloc(N*sizeof(uint32_t));
    events=xalloc(LOG_CAP*sizeof(Event));
    material=(uint32_t *)(17*65536);
    memset(field->mass,0,sizeof field->mass);
    scene=get_scenario(SCEN_TEST_HERO_WATER);
    field->clock=field->cursor=0;field->count=INITIAL;field->nobs=scene.n_obs;
    memcpy(field->obs,scene.obs,sizeof(field->obs));
    for(int i=0;i<N;i++)ids[i]=i;
    load_source();
    return publish();
}
API int fluid_pose(int k,float x,float y,float r,float a,float b){return queue(-1,k,x,y,r,a,b);}
API int fluid_move(int i,int k,float x,float y,float r,float a,float b){return queue(i,k,x,y,r,a,b);}
API int fluid_seek_phase(int t,unsigned end){
    if(!admitted||t<0||end>=SUB||(t==INT32_MAX&&end))return 0;
    if(pending && (t<field->clock || (t==field->clock && end<=phase)))return 0;
    while(field->clock<t)turn(1,SUB-phase);
    while(field->clock>t){
        if(phase)turn(-1,phase);
        turn(-1,field->clock==t+1?SUB-end:SUB);
    }
    if(end>phase)turn(1,end-phase);
    else if(end<phase)turn(-1,phase-end);
    return publish();
}
API int fluid_step(void){
    if(!admitted||field->clock==INT32_MAX)return 0;
    turn(1,SUB-phase);
    return publish();
}
API int fluid_seek(int t){
    return !pending && fluid_seek_phase(t,0);
}
API unsigned fluid_phase(void){return phase;}
API unsigned fluid_parts(void){return SUB;}
API unsigned fluid_forward_parts(void){return forward_parts;}
API unsigned fluid_inverse_parts(void){return inverse_parts;}
API int fluid_clock(void){return field->clock;}
API int fluid_count(void){return field->count;}
API int fluid_obstacle_count(void){return field->nobs;}
API float *fluid_xyz(void){return xyz;}
API float *fluid_obstacle(void){return poses;}
API float *fluid_box(void){return box;}
API uint32_t *fluid_ids(void){return ids;}
API int fluid_bytes(void){return arena;}
API int fluid_events(void){return frontier;}

API float fluid_dt(void){return STEP_DT;}
API float fluid_time(void){return ((float)field->clock+(float)phase/SUB)*STEP_DT;}
API float *fluid_inlet(void){return inlet;}
API int fluid_emit_start(void){return count_at(emitted_at());}
API int fluid_emit_count(void){return field->count-fluid_emit_start();}
API double fluid_energy(void){return energy;}
API int fluid_legs(void){
    int n=0,active=field->nobs;
    FluidObstacle pose[MAX_OBSTACLES];
    memcpy(pose,field->obs,sizeof pose);
    for(int j=field->cursor-1;j>=0&&events[j].at==field->clock-!phase;j--){
        const Event *e=events+j;
        int pre=e->which<0?-1-e->which:active,slot=e->which<0?0:e->which;
        const FluidObstacle *a=&e->shape,*b=&pose[slot];
        if(active==pre&&active&&a->kind==b->kind&&a->r==b->r&&(a->cx!=b->cx||a->cy!=b->cy))n++;
        pose[slot]=*a;active=pre;
    }
    return n;
}
API int fluid_floor(void){return 0;}
API int fluid_forward_count(void){return positive;}
API int fluid_inverse_count(void){return negative;}
API int fluid_redo_count(void){return redo;}
API int fluid_open_count(void){return opens;}
API int fluid_rebuild_count(void){return opens-1;}
API int fluid_input_bytes(void){return frontier*sizeof(Event);}
API int fluid_state_bytes(void){return sizeof(*field);}
API Field *fluid_state(void){return field;}
API uint32_t *fluid_mass(void){return field->mass;}
API int fluid_mass_cells(void){return sizeof(field->mass)/4;}
API int fluid_applied(void){return field->cursor;}

// A short offer fits the original parent port. Continued input starts
// in unclaimed event slots. If a fork would overlap a future event or a
// writer is reading the port, the offer can extend into unused space in
// this same visit. Only events below frontier are ever read on a turn.
API Event *fluid_inputs(void){return events;}
API unsigned fluid_capacity(void){return LOG_CAP;}
API unsigned fluid_frontier(void){return high;}
static inline void read_offer(float p[7],uint32_t at,unsigned start,unsigned i){
    if(start!=2*LOG_CAP && i<32)memcpy(p,(const void *)(uintptr_t)(at+28*i),28);
    else memcpy(p,(const void *)((uintptr_t)events+(start+i)*sizeof(Event)),28);
}
// The return control names an original input slot, including after
// reversing across the touch. Forks reuse the slot at the cut.
static unsigned grip;
API unsigned fluid_grip_date(void){return grip<frontier?events[grip].at:0;}
API unsigned fluid_grip_part(void){return grip<frontier?events[grip].phase:0;}
API int fluid_receive(uint32_t at,uint32_t n,uint32_t start,unsigned begin){
    if(!admitted || at<64 || at>65536-896 || (at&3u) || pending ||
       field->clock==INT32_MAX || n>LOG_CAP-field->cursor ||
       (start!=2*LOG_CAP && (start>LOG_CAP || (n>32 && start<frontier))) ||
       (uintptr_t)events+3*LOG_CAP*sizeof(Event)>50331648u)return 0;
    // Validate the entire fork before changing a single event, including
    // the shape count after earlier changes in this same offer.
    int count=field->nobs;
    for(unsigned i=0;i<n;i++){
        float p[7];read_offer(p,at,start,i);
        if(!(p[0]>=-1 && p[0]<MAX_OBSTACLES && p[1]>=-1 && p[1]<=1) ||
           p[0]!=__builtin_truncf(p[0]) || p[1]!=__builtin_truncf(p[1]) ||
           !valid_grip(count,(int)p[0],(int)p[1],p[2],p[3],p[4],p[5],p[6]))return 0;
        if(p[0]<0)count=p[1]<0?0:1;
    }
    if(n&&(begin||grip>=field->cursor))grip=field->cursor;
    for(unsigned i=0;i<n;i++){
        float p[7];read_offer(p,at,start,i);
        admit_grip((int)p[0],(int)p[1],p[2],p[3],p[4],p[5],p[6]);
    }
    return 1;
}

// wall-clock sampling is independent of the reversible physical date.
// the original float duration is promoted before either operation.
static double deadline_ms;
enum { SAMPLE, SEEK, RELATIVE, NEXT_DATE };
enum { PAUSED=1, BACKWARD=2, RESTART=4 };
enum { REFUSED, OBSERVED, WAIT, AT_INLET, TOUCH_FIRST };

static int checked_turn(double target,int status){
    if(!(target>=0 && target<=(double)INT32_MAX*SUB && target==__builtin_floor(target)))return REFUSED;
    const int64_t at=(int64_t)field->clock*SUB+phase;
    const int64_t to=(int64_t)target,distance=to-at;
    const unsigned forward=forward_parts,inverse=inverse_parts;
    if(!fluid_seek_phase((int)(to/SUB),(unsigned)(to%SUB)) || opens!=1 ||
       (int64_t)field->clock*SUB+phase!=to ||
       forward_parts-forward!=(unsigned)(distance>0?distance:0) ||
       inverse_parts-inverse!=(unsigned)(distance<0?-distance:0))return REFUSED;
    return status;
}

API int fluid_request(unsigned action,unsigned flags,double now,double date,double part){
    if(!admitted || (flags&~7u))return REFUSED;
    if(flags&RESTART)deadline_ms=0;
    const double at=(double)field->clock*SUB+phase;
    if(action==NEXT_DATE)return checked_turn(((double)field->clock+1)*SUB,OBSERVED);
    if(action==RELATIVE){
        if(!isfinite(date) || date!=__builtin_floor(date))return REFUSED;
        double t=(double)field->clock+date;
        return checked_turn(t<0?0:t*SUB+phase,OBSERVED);
    }
    if(action!=SAMPLE && action!=SEEK)return REFUSED;
    // a gesture belongs to the next positive drift, before any turn.
    // a deferred scrub still gets its own observation on the next grant.
    if(action==SAMPLE && pending && ((flags&BACKWARD)||date!=-1))
        return checked_turn(at+1,TOUCH_FIRST);
    if(action==SEEK || date!=-1){
        if(!(date>=0 && date<=INT32_MAX && date==__builtin_floor(date) &&
             part>=0 && part<SUB && part==__builtin_floor(part)))return REFUSED;
        return checked_turn(date*SUB+part,OBSERVED);
    }
    if(flags&PAUSED)return pending?checked_turn(((double)field->clock+1)*SUB,OBSERVED):WAIT;
    if((flags&BACKWARD)&&!at)return AT_INLET;
    if(!isfinite(now))return REFUSED;
    const double period=1000.*(double)STEP_DT/SUB;
    if(!deadline_ms)deadline_ms=now-period;
    double due=__builtin_floor((now-deadline_ms+.001)/period);
    if(pending && due<1)due=1;
    if(due<1)return WAIT;
    deadline_ms+=due*period;
    const double target=(flags&BACKWARD)?at-due:at+due;
    return checked_turn(target<0?0:target,OBSERVED);
}
