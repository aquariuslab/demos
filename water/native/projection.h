/* Sparse finite-volume pressure solve. Scalar pressure and deposited
 * momentum live at cell centres. Shared normal fluxes live on faces.
 * Inside a vessel use axes fixed to the wall. Released water uses the
 * table frame. Empty neighbours above the rim are open to atmosphere. */
// Only a marker centre can carry a pressure equation. There is at most
// one per marker, plus the zero air and solid boundary values.
#define GRID_LIMIT (WSIM_N+2)
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif
// The vessel and spill share the original index budget. A central cell
// has a direct address in the moving frame. The open grid and any local
// overflow retain complete coordinates in the sparse index.
#define GRID_HASH (WSIM_N*4)
typedef struct {
    uint16_t vessel[32*32*32];
    // Low fourteen bits hold the y=0 centre. The high bits mark
    // occupancy of the y=+1 and y=-1 rows in the same column.
    uint16_t table[256*128];
    uint32_t spill[GRID_HASH];
} CellIndex;
_Static_assert(sizeof(CellIndex)<=WSIM_N*8*sizeof(uint32_t),"pressure index fits");
_Static_assert(GRID_HASH>WSIM_N,"one empty bucket after all parcels");
_Static_assert(GRID_LIMIT<=16384,"packed liquid index");
_Static_assert((GRID_HASH & (GRID_HASH-1))==0,"power-of-two hash");
typedef struct {
    int x,y,z,inside;
    float m,v[3],dv[3],supported;
    Roll roll;
    int floor;
} Node;
typedef struct {
    uint16_t adjacent[6],id;
    float rhs,inv;
} Constraint;
typedef struct {
    uint16_t cell[8];
    float weight[8],v[3];
    int count;
} Transfer;

// The four lanes are components of one sample. No two markers
// share a vector and no horizontal reduction permutes an addition.
typedef float Grid4 __attribute__((vector_size(16)));
static inline Grid4 read_grid(const Node *n,unsigned offset){
    Grid4 a;
    __builtin_memcpy(&a,(const unsigned char *)n+offset,sizeof a);
    return a;
}
static inline void add_grid(Node *n,unsigned offset,Grid4 v){
    Grid4 a=read_grid(n,offset)+v;
    __builtin_memcpy((unsigned char *)n+offset,&a,sizeof a);
}
#define GRID_M __builtin_offsetof(Node,m)
#define GRID_D __builtin_offsetof(Node,dv)
#define GRID_S __builtin_offsetof(Node,supported)
_Static_assert(GRID_M+4==__builtin_offsetof(Node,v) && GRID_M+16==GRID_D &&
               GRID_D+12==GRID_S && GRID_S+4==__builtin_offsetof(Node,roll),"pressure groups");

static int active;
#ifdef SS_WATER
#include "evaluation.h"
typedef struct {
    CellIndex index;
    Node cells[GRID_LIMIT];
    Transfer parcels[WSIM_N];
    Constraint rows[WSIM_N];
    float pressure[GRID_LIMIT];
    Roll circulation[WSIM_N];
    uint32_t live[(GRID_LIMIT+31)/32];
    uint8_t seen[GRID_LIMIT];
} PressureWork;
// Each substep carries its incoming velocity, surface mode and drift
// across three disjoint evaluations. The film, pressure and contact
// lookups each consume the same bytes. Only after the last gather
// may glass or the optical receiver borrow the whole region.
typedef struct {
    FlowWork path;
    union { FilmWork deposit; PressureWork solve; ContactBands bands; };
} LiquidWork;
typedef union {
    WaterBand output;
    LiquidWork liquid;
    ShardSupport shards;
    SsOpticsStageArena light;
} Evaluation;
_Static_assert(sizeof(Evaluation)==sizeof(WaterBand),"one observation space");
_Static_assert(sizeof(ShardSupport)<=SS_BEAM_BEGIN && sizeof(LiquidWork)<=SS_BEAM_BEGIN && sizeof(SsOpticsStageArena)<=SS_BEAM_BEGIN,
    "short evaluations cannot overwrite the admitted display");
static _Alignas(16) Evaluation evaluation;
ShardSupport *ss_water_shards(void){return &evaluation.shards;}
static inline FlowWork *flow_work(void){return &evaluation.liquid.path;}
static inline Roll *roll_work(void){return evaluation.liquid.solve.circulation;}
ContactBands *ss_water_bands(void){return &evaluation.liquid.bands;}
WaterBand *ss_water_band(void){return &evaluation.output;}
SsOpticsStageArena *ss_water_light(void){return &evaluation.light;}
FilmWork *ss_water_film(void){return &evaluation.liquid.deposit;}
#define slots evaluation.liquid.solve.index
#define node evaluation.liquid.solve.cells
#define marker evaluation.liquid.solve.parcels
#define equation evaluation.liquid.solve.rows
#define potential evaluation.liquid.solve.pressure
#else
static CellIndex slots;
static Node node[GRID_LIMIT];
static Transfer marker[WSIM_N];
static Constraint equation[WSIM_N];
static float potential[GRID_LIMIT];
#endif

// The low half of the hash rejects misses without fetching a node.
// A hit still requires equality of all four coordinates.
static __attribute__((noinline)) int overflow_node(int x,int y,int z,int inside,int create){
    uint32_t key=(uint32_t)x*0x9e3779b1u + (uint32_t)y*0x85ebca77u +
        (uint32_t)z*0xc2b2ae3du + (uint32_t)inside*0x27d4eb2fu;
    unsigned bucket=(key>>16)&(GRID_HASH-1);
    unsigned tag=key<<16;
    while(slots.spill[bucket]){
        uint32_t entry=slots.spill[bucket];
        if((entry&0xffff0000u)==tag){
            int i=(uint16_t)entry;
            const Node *n=node+i;
            if(n->x==x && n->y==y && n->z==z && n->inside==inside)return i;
        }
        bucket=(bucket+1)&(GRID_HASH-1);
    }
    if(!create)return 0;
    int id=active+2;
    slots.spill[bucket]=tag|id;
    node[id]=(Node){.x=x,.y=y,.z=z,.inside=inside};
    equation[active++]=(Constraint){.id=id};
    potential[id]=0;
    return id;
}

static inline __attribute__((always_inline)) int frame_node(int x,int y,int z,int inside,int create,int detached){
    uint16_t *direct=0;
    // The vessel includes one row below the wall, so a stencil
    // straddling its base can still read all eight corners directly.
    if(inside && (unsigned)x+16u<32u && (unsigned)y+1u<32u && (unsigned)z+16u<32u){
        unsigned k=(unsigned)(x+16)|((unsigned)(y+1)<<5)|((unsigned)(z+16)<<10);
        direct=slots.vessel+k;
    }else if(!inside && (unsigned)x+128u<256u && (unsigned)z+64u<128u){
        unsigned k=(unsigned)(x+128)|((unsigned)(z+64)<<8);
        if(y==0)direct=slots.table+k;
        else if((unsigned)y+1u<=2u){
            unsigned high=y>0?0x4000:0x8000;
            if(create)slots.table[k]|=high;
            else if(!(slots.table[k]&high))return 0;
        }
    }
    // Once the shell has broken no parcel can occupy the vessel chart.
    // Its existing 32768 addresses take the first 16 airborne layers.
    if(detached && (unsigned)y-1u<16u && (unsigned)x+32u<64u && (unsigned)z+16u<32u){
        unsigned k=(unsigned)(x+32)|((unsigned)(y-1)<<6)|((unsigned)(z+16)<<10);
        direct=slots.vessel+k;
    }
    if(direct){
        int id=*direct&0x3fff;
        if(id || !create)return id;
        id=active+2;
        *direct|=(uint16_t)id;
        node[id]=(Node){.x=x,.y=y,.z=z,.inside=inside};
        equation[active++]=(Constraint){.id=id};
        potential[id]=0;
        return id;
    }
    return overflow_node(x,y,z,inside,create);
}

// Standalone index queries use the unbroken frame.
static inline __attribute__((unused)) int find_node(int x,int y,int z,int inside,int create){
    return frame_node(x,y,z,inside,create,0);
}

static inline int boundary(Node *n,int x,int y,int z,float cell,float radius,float slope,float depth){
    if(y<0)return n->inside || n->floor;
    if(n->inside && (y+.5f)*cell<depth){
        float r=radius+slope*(y+.5f)*cell;
        if((float)(x*x+z*z)*cell*cell>=r*r)return 1;
    }
    return 0;
}

// A nonpositive right side and zero potential here and on all six
// faces produces +0 exactly. A positive write wakes all six neighbours
// immediately. Keep the mask monotone during this solve only.
#ifdef SS_WATER
#define live_rows evaluation.liquid.solve.live
#define notified evaluation.liquid.solve.seen
#else
static uint32_t live_rows[(GRID_LIMIT+31)/32];
static uint8_t notified[GRID_LIMIT];
#endif
static inline void wake(int id){
    live_rows[id>>5]|=1u<<(id&31);
}
static inline void wake_faces(const Constraint *q){
    const uint16_t *a=q->adjacent;
    for(int i=0;i<6;++i)wake(a[i]);
    notified[q->id]=1;
}
// A live bit already names its exact equation. Use that id directly
// and consult the monotone notification before testing a new write.
static inline __attribute__((always_inline)) float relax(const Constraint *q,int id,float omega){
    const uint16_t *a=q->adjacent;
    float old=potential[id];
    float sum=potential[a[0]]+potential[a[1]]+potential[a[2]]+
              potential[a[3]]+potential[a[4]]+potential[a[5]];
    float p=old+omega*((q->rhs+sum)*q->inv-old);
    return potential[id]=p>0?p:0;
}
static inline void ordered_solve(int passes,float omega,int outside){
    // The ordinary dense sweep costs less when nearly all rows are wet.
    if(!outside && active<2000){
        for(int pass=0;pass<passes;pass++){
            int changed=0;
            for(int j=0;j<active;++j){
                int id=equation[j].id;
                float prev=potential[id];
                float next=relax(equation+j,id,omega);
                changed|=(next!=prev);
            }
            if(pass>0 && !changed)break;
        }
        return;
    }
    int words=(active+2+31)/32;
    __builtin_memset(live_rows,0,words*sizeof *live_rows);
    __builtin_memset(notified,0,active+2);
    for(int j=0;j<active;++j){
        const Constraint *q=equation+j;
        if(outside && node[q->id].inside)continue;
        // A zero hydrostatic head can be -0. Its first clamp must
        // still store +0, the value produced by a full sweep.
        float value=potential[q->id];
        if(q->rhs>0 || value!=0 || __builtin_signbit(value))wake(q->id);
        if(value!=0)wake_faces(q);
    }
    for(int pass=0;pass<passes;pass++){
        // Bits 0 and 1 have fixed zero pressure. Keeping them in the mask
        // makes writes at a missing face harmless.
        live_rows[0]&=~3u;
        for(int block=0;block<words;block++){
            uint32_t left=live_rows[block];
            while(left){
                int slot=__builtin_ctz(left);
                int id=block*32+slot;
                const Constraint *q=equation+id-2;
                float p=relax(q,id,omega);
                left&=left-1;
                if(!notified[id] && p>0){
                    wake_faces(q);
                    // New higher bits participate now. Lower ones wait
                    // for the next pass, exactly as in an ordered walk.
                    left=live_rows[block]&(~1u<<slot);
                }
            }
        }
    }
}

// Resolve drift with a displacement, separately from the pressure impulse.
// One grid cell contains eight volumes d^3. A negative right hand side is
// available space. The unilateral constraint never pulls a free surface in.
// The neighbouring face graph and transfer weights are those of this step.

static int displaced;
static void volume_projection(float cell){
    int overfilled=0;
    displaced=0;
    for(int j=0;j<active;++j){
        Constraint *q=equation+j;
        Node *n=node+q->id;
        potential[q->id]=0;
        if(n->inside)continue;
        float residual=n->m*.125f-1.f;
        q->rhs=wf_clamp(residual,-1,.5f);
        overfilled+=residual>0;
    }
    if(!overfilled)return;
    displaced=1;
    ordered_solve(12,1.48f,1);
    for(int j=0;j<active;++j){
        Constraint *q=equation+j;
        Node *n=node+q->id;
        if(n->inside)continue;
        // A compressed cell can have equal and opposite fluxes at its
        // two faces. Averaging them would erase the whole correction.
        // Retain both the value at the centre and the change across
        // the cell. The velocity gather has finished with n->v.
        float value=potential[q->id];
        for(int k=0;k<3;k++){
            int l=q->adjacent[k*2],r=q->adjacent[k*2+1];
            float low=l==1?0:potential[l]-value;
            float high=r==1?0:value-potential[r];
            n->dv[k]=.5f*(low+high);
            n->v[k]=high-low;
        }
    }
    for(int i=0;i<WSIM_N;i++){
        Transfer *t=marker+i;
        float s=0,dx=0,dy=0,dz=0;
        // Sample each local linear displacement at the marker before
        // blending the surrounding cells. The floor sits half a cell
        // below the first row of pressure samples.
        float x=g_px[i]/cell,y=g_py[i]/cell-.5f,z=g_pz[i]/cell;
        for(int j=0;j<t->count;j++){
            Node *n=node+t->cell[j];
            if(n->inside)continue;
            float w=t->weight[j];
            dx+=w*(n->dv[0]+(x-n->x)*n->v[0]);
            dy+=w*(n->dv[1]+(y-n->y)*n->v[1]);
            dz+=w*(n->dv[2]+(z-n->z)*n->v[2]);
            s+=w;
        }
        float length=dx*dx+dy*dy+dz*dz;
        // Limit the correction smoothly to half a cell. The supported
        // share already has its volume represented by a water column.
        float f=(s && length>0)?cell*(1-film.share[i])/wf_sqrt(s*s+4*length):0;
        float *delta=flow_work()->displacement[i];
        delta[0]=f*dx;delta[1]=f*dy;delta[2]=f*dz;
    }
}

static void project_grid(float dt,int visible,float gx,float gy,float gz,float c,float s,
                         float r0,float slope,float base,float height,
                         float ux,float uy,float uz,float spin){
    /* Every active pressure starts at zero in frame_node. The two
     * fixed boundary values do not pass through that constructor. */
    potential[0]=potential[1]=0;
    __builtin_memset(&slots,0,sizeof(slots));
    active=0;
    int column_height=0, supported=0, contained=0;
    float vertical_sum=0;
    float cell=2.f*spacing, inv=1.f/cell;
    double norm=visible==1 ? measure_roll(dt,gx,gy,gz,c,s,r0,slope,base,height,ux,uy,uz):0;
    double coefficient=0,leak=0;
    for(int i=0;i<WSIM_N;i++){
        Transfer *t=marker+i;
        int local=visible && g_inside[i];
        float x=g_px[i],y=g_py[i],z=g_pz[i];
        float vx=g_vx[i],vy=g_vy[i],vz=g_vz[i];
        if(local){
            float dx=x-(gx-dt*ux),dy=y-(gy-dt*uy);
            x=c*dx-s*dy;y=s*dx+c*dy-base;z-=gz-dt*uz;
            float rx=vx-ux-spin*dy,ry=vy-uy+spin*dx;
            vx=c*rx-s*ry;vy=s*rx+c*ry;vz-=uz;
        }
        Roll b=norm?roll_work()[i]:(Roll){0};
        coefficient+=vx*b.x+vy*b.y+vz*b.z;
        t->v[0]=vx;t->v[1]=vy;t->v[2]=vz;
        x*=inv;y=y*inv-.5f;z*=inv;
        int ix=(int)__builtin_floorf(x),iy=(int)__builtin_floorf(y),iz=(int)__builtin_floorf(z);
        x-=ix;y-=iy;z-=iz;
        int corner=(x>=.5f)+2*(y>=.5f)+4*(z>=.5f);
        int center=frame_node(ix+(corner&1),iy+((corner>>1)&1),iz+(corner>>2),local,1,!visible);
        t->cell[0]=center;t->cell[1]=corner;
        t->weight[0]=x;t->weight[1]=y;t->weight[2]=z;
        if((iy+y+.5f)*cell+dt*vy <= .49f*spacing)node[center].floor=1;
        if(local){
            int top=node[center].y+1;
            if(top>column_height)column_height=top;
            supported|=node[center].floor;
            vertical_sum+=vy;
            ++contained;
        }
    }
    // A face is shared by at most two occupied cells. Fill both directions
    // from one lookup. Missing faces are classified separately below.
    for(int j=0;j<active;j++){
        int id=j+2;
        Node *n=node+id;
        uint16_t *a=equation[j].adjacent;
        for(int k=0;k<3;k++){
            int b=frame_node(n->x+(k==0),n->y+(k==1),n->z+(k==2),n->inside,0,!visible);
            a[2*k+1]=b;
            if(b)equation[b-2].adjacent[2*k]=id;
        }
    }
    // Deposit on exactly the occupied subset of each trilinear stencil,
    // preserving marker order for the scatter and corner order for gather.
    for(int i=0;i<WSIM_N;i++){
        Transfer *t=marker+i;
        int id=t->cell[0],corner=t->cell[1];
        Node *home=node+id;
        const uint16_t *a=equation[id-2].adjacent;
        int x0=home->x,y0=home->y,z0=home->z;
        int x1=x0+1-2*(corner&1),y1=y0+1-2*((corner>>1)&1),z1=z0+1-2*(corner>>2);
        int local=home->inside;
        float x=t->weight[0],y=t->weight[1],z=t->weight[2];
        int live=0;
        int ix=x0-(corner&1),iy=y0-((corner>>1)&1),iz=z0-(corner>>2);
        // If all four columns are empty one level either side of the
        // table, half this stencil is provably absent. Keep x,y,z
        // multiplication and the original order of the other four.
        if(!local && y0==0 && (unsigned)ix+128u<255u && (unsigned)iz+64u<127u){
            const uint16_t *p=slots.table+(ix+128)+256*(iz+64);
            uint32_t u,v;
            __builtin_memcpy(&u,p,4);__builtin_memcpy(&v,p+256,4);
            if(!((u|v)&0xc000c000u)){
                float wy=(corner&2)?y:1-y;
                float l=(1-x)*wy,r=x*wy;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                int a=p[0],b=p[1],c=p[256],d=p[257];
#else
                int a=(uint16_t)u,b=u>>16,c=(uint16_t)v,d=v>>16;
#endif
                t->cell[0]=a;t->weight[0]=l*(1-z);live=a!=0;
                t->cell[live]=b;t->weight[live]=r*(1-z);live+=b!=0;
                t->cell[live]=c;t->weight[live]=l*z;live+=c!=0;
                t->cell[live]=d;t->weight[live]=r*z;live+=d!=0;
                goto deposit;
            }
        }
        if(local && (unsigned)ix+16u<31u && (unsigned)iy+1u<31u && (unsigned)iz+16u<31u){
            const uint16_t *p=slots.vessel+(ix+16)+32*(iy+1)+1024*(iz+16);
            __builtin_memcpy(t->cell,p,4);__builtin_memcpy(t->cell+2,p+32,4);
            __builtin_memcpy(t->cell+4,p+1024,4);__builtin_memcpy(t->cell+6,p+1056,4);
        }else if(!visible && (unsigned)ix+32u<63u && (unsigned)iy<16u && (unsigned)iz+16u<31u){
            // Upper face at iy+1. At the table the lower face belongs
            // to the original column ids, excluding the layer flags.
            const uint16_t *p=slots.vessel+(ix+32)+64*iy+1024*(iz+16);
            __builtin_memcpy(t->cell+2,p,4);__builtin_memcpy(t->cell+6,p+1024,4);
            if(iy){
                __builtin_memcpy(t->cell,p-64,4);__builtin_memcpy(t->cell+4,p+960,4);
            }else{
                const uint16_t *q=slots.table+(ix+128)+256*(iz+64);
                t->cell[0]=q[0]&0x3fff;t->cell[1]=q[1]&0x3fff;
                t->cell[4]=q[256]&0x3fff;t->cell[5]=q[257]&0x3fff;
            }
        }else{
            // Reflect each corner about the centre. Only the four diagonals
            // require a lookup. The three axial neighbours are already known.
            t->cell[corner]=id;
            t->cell[corner^1]=a[(corner&1)^1];
            t->cell[corner^2]=a[3-((corner>>1)&1)];
            t->cell[corner^4]=a[5-(corner>>2)];
            t->cell[corner^3]=frame_node(x1,y1,z0,local,0,!visible);
            t->cell[corner^5]=frame_node(x1,y0,z1,local,0,!visible);
            t->cell[corner^6]=frame_node(x0,y1,z1,local,0,!visible);
            t->cell[corner^7]=frame_node(x1,y1,z1,local,0,!visible);
        }
        // Four corners of one fixed-z plane. Keep all the
        // original products and only compact if there are actual holes.
        Grid4 xy=(Grid4){1-x,x,1-x,x}*(Grid4){1-y,1-y,y,y};
        Grid4 lo=xy*(1-z),hi=xy*z;
        __builtin_memcpy(t->weight,&lo,sizeof lo);
        __builtin_memcpy(t->weight+4,&hi,sizeof hi);
#if defined(__wasm_simd128__)
        if(wasm_i16x8_all_true(wasm_v128_load(t->cell)))live=8;
        else
#endif
        for(int j=0;j<8;j++){
            int c=t->cell[j];
            t->weight[live]=t->weight[j];
            t->cell[live]=c;
            live+=c!=0;
        }
deposit: ;
        Grid4 velocity={1.f,t->v[0],t->v[1],t->v[2]};
        float support=film.share[i];
        if(norm){
            Roll b=roll_work()[i];
            Grid4 lift={support,b.x,b.y,b.z};
            for(int j=0;j<live;j++){
                Node *n=node+t->cell[j];
                float w=t->weight[j];
                add_grid(n,GRID_M,velocity*w);
                add_grid(n,GRID_S,lift*w);
            }
        }else{
            for(int j=0;j<live;j++){
                Node *n=node+t->cell[j];
                float w=t->weight[j];
                add_grid(n,GRID_M,velocity*w);
                n->supported+=w*support;
            }
        }
        t->count=live;
    }
    float scale=coefficient*norm;
    /* A hydrostatic initial guess greatly reduces the residual of tall
     * columns. Its slope comes from this step's relative velocity. In
     * free fall there is no head. Reconstruct it on every solve. */
    float head=contained && supported ? wf_clamp(-vertical_sum/contained,0,9.80665f*dt) : 0;
    for(int j=0;j<active;++j){
        Node *n=node+equation[j].id;
        if(n->inside)potential[equation[j].id]=head*(column_height-n->y);
        float r=1.f/n->m;
        // Remove the gravity impulse already carried by the shallow
        // pressure field from the vertical flux only. Keep n->v intact
        // for velocity transfer and material viscosity.
        n->supported*=9.80665f*dt*r;
        for(int k=0;k<3;k++)n->v[k]*=r;
        if(norm){n->roll.x*=r;n->roll.y*=r;n->roll.z*=r;}
    }
    for(int j=0;j<active;++j){
        Constraint *q=equation+j;
        Node *n=node+q->id;
        float div=0;
        int open=0;
        for(int k=0;k<3;k++)for(int side=0;side<2;side++){
            int sign=2*side-1;
            int b=q->adjacent[2*k+side];
            if(!b)b=boundary(n,n->x+(k==0?sign:0),n->y+(k==1?sign:0),n->z+(k==2?sign:0),
                              cell,r0+slope*base,slope,height-base);
            q->adjacent[2*k+side]=b;
            if(b==1)continue;
            ++open;
            float u=b ? .5f*(node[b].v[k]+n->v[k]) : n->v[k];
            if(k==1)u+=b ? .5f*(node[b].supported+n->supported) : n->supported;
            div+=sign*u;
        }
        /* Inside the moving vessel the pressure and wall reactions
         * remain coupled. Outside it, resolve drift after the gather. */
        float surplus=wf_clamp(n->m*(1.f/8.f)-1.10f,0,.5f);
        q->rhs=-div+(n->inside?.06f*cell/dt*surplus:0);
        q->inv=open?1.f/open:0;
    }
    ordered_solve(28,1.71f,0);
    /* The difference of neighbouring pressures corrects the common
     * face flux. Interpolate these changes back to the markers. */
    for(int j=0;j<active;++j){
        Constraint *q=equation+j;
        Node *n=node+q->id;
        float p=potential[q->id];
        for(int k=0;k<3;k++){
            int l=q->adjacent[2*k],r=q->adjacent[2*k+1];
            float stop=-n->v[k]-(k==1?n->supported:0);
            float dl=l==1 ? stop : potential[l]-p;
            float dr=r==1 ? stop : p-potential[r];
            n->dv[k]=.5f*(dl+dr);
        }
    }
    for(int i=0;i<WSIM_N;i++){
        Transfer *t=marker+i;
        // Blend a little more of the neighbours' velocity into the
        // supported column. Preserve momentum detail in spray and flight.
        float mix=(visible==1 && g_inside[i])?.19f:.08f;
        // Deflate the resolved circulation on both sides of the PIC
        // smoothing operator. Pressure acts on the full measured velocity.
        float sum=0;
        Grid4 drift={0},flux={0};
        Grid4 initial={0,t->v[0],t->v[1],t->v[2]};
        if(norm){
            Roll b=roll_work()[i];
            Grid4 spin0={0,b.x,b.y,b.z};
            for(int j=0;j<t->count;j++){
                Node *n=node+t->cell[j];
                float w=t->weight[j];
                sum+=w;
                drift+=w*read_grid(n,GRID_D);
                flux+=w*((read_grid(n,GRID_M)-initial)-scale*(read_grid(n,GRID_S)-spin0));
            }
            sum=1/sum;
            leak+=mix*sum*(b.x*flux[1]+b.y*flux[2]+b.z*flux[3]);
        }else{
            for(int j=0;j<t->count;j++){
                Node *n=node+t->cell[j];
                float w=t->weight[j];
                sum+=w;
                drift+=w*read_grid(n,GRID_D);
                flux+=w*(read_grid(n,GRID_M)-initial);
            }
            sum=1/sum;
        }
        float vx=drift[0],vy=drift[1],vz=drift[2],fx=flux[1],fy=flux[2],fz=flux[3];
        // The residual includes the force of falling water striking the
        // pool. It acts on the whole column. Add the hydrostatic
        // acceleration only to the fraction represented by the sheet.
        float fraction=film.share[i];
        if(fraction>0){
            g_vx[i]-=9.80665f*dt*fraction*film.slope_x[i];
            g_vz[i]-=9.80665f*dt*fraction*film.slope_z[i];
        }
        vx+=mix*fx;vy+=mix*fy;vz+=mix*fz;
        if(visible && g_inside[i]){
            g_vx[i]+=sum*(c*vx+s*vy);
            g_vy[i]+=sum*(c*vy-s*vx);
        }else{
            g_vx[i]+=sum*vx;
            g_vy[i]+=sum*vy;
        }
        g_vz[i]+=sum*vz;
    }
    volume_projection(cell);
    if(norm){
        float correction=leak*norm;
        for(int i=0;i<WSIM_N;i++){
            Roll b=roll_work()[i];
            g_vx[i]-=correction*(c*b.x+s*b.y);
            g_vy[i]-=correction*(c*b.y-s*b.x);
            g_vz[i]-=correction*b.z;
        }
    }
}

#undef GRID_M
#undef GRID_D
#undef GRID_S
#ifdef SS_WATER
#undef live_rows
#undef notified
#undef slots
#undef node
#undef marker
#undef equation
#undef potential
#endif
