/* A free glass rotates about its centre of mass. The floor impulse is
 * applied at the support point of the base or lip. Fracture partitions
 * the actual tapered wall and base at impact, in their current pose.
 * All persistent fields (including every shard) are in the rewind slab. */
#define BODY_API __attribute__((visibility("default")))
#define SHARDS 384
#include "glass_section.h"
typedef struct { V3 p,v,w,a,b,c; float half; } Piece;
typedef struct { V3 a,b,c; } WallPatch;
typedef struct {
    V3 v;
    float w,free,impact,age,count;
    Piece part[SHARDS];
    // Inverse material map at fracture. Survives camera moves and rewind.
    WallPatch rest[SHARDS];
    float rb,slope,wall,height,base,groups;
    uint32_t join[SHARDS];
} Glass;
#include "live.h"
typedef struct { SSColumns liquid; Glass glass; double pose[18]; } WaterState;
_Static_assert(sizeof(Glass)==4*SS_GLASS_WORDS,"glass layout");
_Static_assert(sizeof(WaterState)==4*SS_WORDS,"visit layout");
static _Alignas(16) union { WaterState state; uint32_t words[SS_PAD]; } domains[2];
#define water (domains[ss_in_child])
SSColumns *ss_columns(void){return &water.state.liquid;}
BODY_API uint32_t *ss_n2_state(void){return water.words;}
#define body (water.state.glass)
static float next_pose[4];
BODY_API Glass *ss_glass_ptr(void){return &body;}
BODY_API unsigned ss_glass_words(void){return sizeof(body)/4;}
#include "crystal.h"
static V3 turn_z(V3 p,float s,float c){return v3(c*p.x+s*p.y,c*p.y-s*p.x,p.z);}
#include "prism.h"
#include "bond.h"
#include "shard_contact.h"
static void fragment(V3 a,V3 b,V3 c,float half){
    Piece *f=&body.part[(int)body.count++];
    f->p=v3_mul(v3_add(a,v3_add(b,c)),1.f/3);
    f->a=v3_sub(a,f->p); f->b=v3_sub(b,f->p); f->c=v3_sub(c,f->p);
    f->half=half;
}
#include "cracks.h"
#include "table.h"
static void advance_shards(float dt){
    body.age+=dt;
    bonded_index();
    for(int i=0;i<(int)body.count;i++)
        if(parent_patch[i]==i && next_patch[i]>=0)rigid_step(i,dt,0);
    for(int i=0;i<(int)body.count;i++){
        Piece *f=&body.part[i];
        if(body.join[i]){
            free_centre[i]=f->p;
            table_contact(f,dt);
            continue;
        }
        tumble(f,dt);
        f->v.y-=9.80665f*(.5f*dt);
        f->p=v3_add(f->p,v3_mul(f->v,dt));
        f->v.y-=9.80665f*(.5f*dt);
        table_contact(f,dt);
    }
    inter_shard_contacts((int)body.count);
    // Loads transmitted down a stack can press a resting corner back
    // into the support. Resolve only pieces that touched another piece.
    for(int i=0;i<(int)body.count;i++)
        if(shapes[i].exchanged)table_contact(&body.part[i],dt);
    share_impact(1);
}
static float *advance_glass(float a,float x,float y,float z,float rb,float rr,float h,
                            float base,float wall,GlassSection shell,int steps,float dt){
    V3 p=v3(x,y,z);
    float arm=shell.centre,invI=1.f/shell.inertia;
    for(int i=0;i<steps;i++){
        if(body.count){advance_shards(dt);continue;}
        if(!body.free)break;
        V3 com=v3_add(p,v3(arm*ss_sin(a),arm*ss_cos(a),0));
        body.v.y-=9.80665f*(.5f*dt);
        com=v3_add(com,v3_mul(body.v,dt));
        body.v.y-=9.80665f*(.5f*dt);
        a+=body.w*dt;
        float s=ss_sin(a),c=ss_cos(a),side=s>=0?1.f:-1.f;
        p=v3_sub(com,v3(arm*s,arm*c,0));
        float bottom=ss_abs(s)*rb,lip=ss_abs(s)*(rr-wall*.5f)-c*h+wall*.5f;
        float floor=ss_fmax(bottom,lip);
        if(p.y<=floor){
            p.y=floor;
            float lever=lip>bottom?side*(rr-wall*.5f)*c+(h-arm)*s:side*rb*c-arm*s;
            if(ss_abs(s)<.002f && ss_abs(body.w)<.09f)lever=0;
            float impact=ss_fmax(0,body.w*lever-body.v.y);
            body.impact=ss_fmax(body.impact,impact);
            /* Free-fall height, contact eccentricity and wall thickness decide failure. */
            float critical=2.55f*ss_sqrt(wall/.028f)*(lip>bottom?.78f:1.f);
            if(impact>critical){
                body.impact=impact;
                fracture(p,s,c,rb,rr,h,base,wall,v3(com.x+lever,0,p.z),critical,shell,lever);
                continue;
            }
            float J=1.19f*impact/(1+lever*lever*invI);
            body.v.y+=J; body.w-=lever*J*invI;
            body.v.x*=.82f;body.v.z*=.82f;body.w*=.92f;
            if(ss_abs(s)<.009f && c>0 && ss_abs(body.w)<.35f && ss_abs(body.v.y)<.16f){
                a=p.y=body.w=body.v.y=0;
                if(ss_abs(body.v.x)+ss_abs(body.v.z)<.003f)body.free=0;
            }
        }
    }
    next_pose[0]=a;next_pose[1]=p.x;next_pose[2]=p.y;next_pose[3]=p.z;
    return next_pose;
}

BODY_API float *ss_glass_step(float a,float x,float y,float z,float rb,float rr,float h,float base,float wall){
    return advance_glass(a,x,y,z,rb,rr,h,base,wall,section(rb,rr,h,base,wall),4,1.f/240);
}

/* Stackless spatial hierarchy for the live triangular glass prisms. A miss
 * jumps over the entire subtree, including its leaf geometry. */
static float tree[SHARDS*2][32];
static int order[SHARDS],nodes;
static float axis_value(int index,int axis){
    V3 p=body.part[index].p; return axis==0?p.x:axis==1?p.y:p.z;
}
static void put3(float *dst,V3 p){dst[0]=p.x;dst[1]=p.y;dst[2]=p.z;}
static void branch(int lo,int hi){
    float *node=tree[nodes++];
    if(hi-lo==1){
        Piece *f=&body.part[order[lo]];
        V3 v[3]={v3_add(f->p,f->a),v3_add(f->p,f->b),v3_add(f->p,f->c)};
        put3(node+8,v[0]); put3(node+12,v[1]); put3(node+16,v[2]);
        node[7]=f->half;
        node[11]=(float)order[lo];
        for(int j=0;j<3;j++){
            node[j]=ss_fmin(node[j+8],ss_fmin(node[j+12],node[j+16]))-f->half;
            node[j+4]=ss_fmax(node[j+8],ss_fmax(node[j+12],node[j+16]))+f->half;
        }
    }else{
        int dim=0;float size=-1;
        for(int k=0;k<3;k++){
            float a=1e6f,b=-1e6f;
            for(int j=lo;j<hi;j++){float x=axis_value(order[j],k);a=ss_fmin(a,x);b=ss_fmax(b,x);}
            if(b-a>size){dim=k;size=b-a;}
        }
        for(int j=lo+1;j<hi;j++){
            int t=order[j], k=j;
            while(k>lo && axis_value(order[k-1],dim)>axis_value(t,dim)){order[k]=order[k-1];k--;}
            order[k]=t;
        }
        int mid=(lo+hi)/2;
        float *l=tree[nodes];branch(lo,mid);
        float *r=tree[nodes];branch(mid,hi);
        node[7]=0;
        for(int j=0;j<3;j++){node[j]=ss_fmin(l[j],r[j]);node[j+4]=ss_fmax(l[j+4],r[j+4]);}
    }
    node[3]=(float)nodes;
}
static void index_fragments(void){
    nodes=0;
    for(int i=0;i<(int)body.count;i++)order[i]=i;
    if(body.count)branch(0,(int)body.count);
}
/* Project each moving shard along the key light. The projected area
 * controls the sampled power. Include attenuation at both glass faces. */
static void fragment_light(void){
    float scale=g_scene.caust_scale;
    V3 light=g_scene.key_dir;
    for(int index=0;index<(int)body.count;index++){
        Piece *f=body.part+index;
        V3 u=v3_sub(f->b,f->a),v=v3_sub(f->c,f->a),n=v3_cross(u,v);
        float area=.5f*ss_abs(v3_dot(n,light))*scale*scale/-light.y;
        if(area<1.e-5f)continue;
        n=v3_norm(n);
        if(v3_dot(light,n)>0)n=v3_mul(n,-1);
        V3 q=v3_refract(light,n,1.f/1.51f);
        V3 span=v3_mul(q,2*f->half/ss_fmax(.01f,-v3_dot(q,n)));
        float r=1+v3_dot(light,n);
        float trans=1-(.041f+.959f*r*r*r*r*r);
        float power=area/36.f;
        for(int i=0;i<8;++i)for(int j=0;j<8-i;++j){
            V3 p=v3_add(v3_add(f->p,f->a),v3_add(v3_mul(u,(i+.333333f)/8),v3_mul(v,(j+.333333f)/8)));
            p=v3_add(p,v3_mul(n,f->half));
            V3 shadow=v3_add(p,v3_mul(light,-p.y/light.y));
            ss_splat_world(3,shadow.x,shadow.z,1.65f,power);
            V3 exit=v3_add(p,span);
            V3 spot=v3_add(exit,v3_mul(light,-exit.y/light.y));
            for(int k=0;k<3;k++)ss_splat_world(k,spot.x,spot.z,1.65f,power*trans*trans);
        }
    }
}
#include "shard_tree.h"
static void prepare_fragments(void){
    if(body.count)fragment_light();
    index_glass_light();
    plate.lens[52]=(float)nodes;
    bind_plane(&tree[0][0],8,nodes?(uint32_t)nodes:1,1,4,0);
}

/* Exact sphere against a finite extruded triangle. The nearest point on
 * the cross-section is on the face, a cut edge, or a corner. In the solid,
 * use the least translation to escape. */
static float prism_distance(const ShardShape *shape,V3 r,V3 *outward){
    Piece *f=shape->f;
    V3 n=shape->edge[3];
    float h=v3_dot(r,n), face=ss_abs(h)-f->half;
    V3 p=v3_sub(r,v3_mul(n,h));
    V3 corner[3]={f->a,f->b,f->c},delta=v3(0,0,0),side=v3(0,0,0);
    float outer=-1.e20f,nearest=1.e20f;
    for(int k=0;k<3;++k){
        V3 d=v3_sub(p,corner[k]),e=shape->edge[k];
        float l2=ss_fmax(v3_dot(e,e),1.e-12f);
        float edge=v3_dot(d,shape->side[k])/ss_sqrt(l2);
        if(edge>outer){outer=edge;side=v3_mul(shape->side[k],1.f/ss_sqrt(l2));}
        float t=ss_fmin(1.f,ss_fmax(0.f,v3_dot(d,e)/l2));
        V3 u=v3_sub(d,v3_mul(e,t));
        float rr=v3_dot(u,u);
        if(rr<nearest){nearest=rr;delta=u;}
    }
    if(h<0)n=v3_mul(n,-1);
    if(outer<=0){
        *outward=face>=outer?n:side;
        return ss_fmax(face,outer);
    }
    if(face>0)delta=v3_add(delta,v3_mul(n,face));
    float len=ss_sqrt(v3_dot(delta,delta));
    *outward=len>1.e-8f?v3_mul(delta,1/len):side;
    return len;
}

// Bin the interval of possible parcel centres for each leaf. The
// reference compares rounded (x+r) with lo and (x-r) with hi. Widen
// the box by one representable value on either side of the subtraction
// so even a rounded equality stays in the set. Outer bins are open.
static float up_one(float x){
    union {float f;uint32_t u;} v={x};
    if(x==0)v.u=1;
    else v.u+=x>0?1:-1;
    return v.f;
}
static unsigned cell_xz(float a,float origin,float scale){
    float q=(a-origin)*scale;
    return q<=0?0:q>=63?63:(unsigned)q;
}
static unsigned cell_y(float a){
    float q=a*32.f;
    return q<=0?0:q>=63?63:(unsigned)q;
}
static void shard_support(ShardSupport *g,float radius,float sx,float sz){
    __builtin_memset(g,0,sizeof(*g));
    int j=0;
    for(int c=0;c<nodes;c++){
        const float *b=tree[c];
        if(b[7]==0)continue;
        g->leaf[j]=c;
        float lo[3],hi[3];
        for(int k=0;k<3;k++){
            lo[k]=-up_one(up_one(-b[k])+radius);
            hi[k]=up_one(up_one(b[k+4])+radius);
        }
        unsigned x0=cell_xz(lo[0],tree[0][0],sx),x1=cell_xz(hi[0],tree[0][0],sx);
        unsigned z0=cell_xz(lo[2],tree[0][2],sz),z1=cell_xz(hi[2],tree[0][2],sz);
        unsigned y0=cell_y(lo[1]),y1=cell_y(hi[1]);
        uint64_t bit=1ull<<(j&63);
        int group=j>>6;
        for(unsigned z=z0;z<=z1;z++)for(unsigned x=x0;x<=x1;x++)
            g->xz[64*z+x][group]|=bit;
        for(unsigned y=y0;y<=y1;y++)g->y[y][group]|=bit;
        j++;
    }
}

/* Query the same spatial hierarchy used to trace the glass. The water and
 * shard exchange equal opposite impulses with a torque at the contact. */
void ss_shard_contacts(float *x,float *y,float *z,float *vx,float *vy,float *vz,int n,float radius,uint8_t *supported){
    if(!body.count)return;
    index_fragments();
    bonded_index();
    float spacing=radius/.46f;
    for(int k=0;k<(int)body.count;++k){
        Piece *f=&body.part[k];
        ShardShape *s=&shapes[k];
        shard_shape(s,f);
        V3 cross=v3_cross(s->edge[0],s->edge[1]);
        /* Prism volume times the density ratio, in parcel masses. */
        float mass=2.5f*ss_sqrt(v3_dot(cross,cross))*f->half/(spacing*spacing*spacing);
        s->inv_mass=1.f/ss_fmax(mass,1.e-6f);
    }
    ShardSupport *g=ss_water_shards();
    const float sx=63.f/ss_fmax(.125f,tree[0][4]-tree[0][0]);
    const float sz=63.f/ss_fmax(.125f,tree[0][6]-tree[0][2]);
    shard_support(g,radius,sx,sz);
    const int words=((int)body.count+63)>>6;
    for(int i=0;i<n;++i){
        int group=0;
        uint64_t suffix=~0ull;
        // A collision can change the cell of the parcel. Query the new
        // location before visiting the following leaf, never an earlier one.
        while(group<words){
            unsigned col=64*cell_xz(z[i],tree[0][2],sz)+cell_xz(x[i],tree[0][0],sx),row=cell_y(y[i]);
            uint64_t hits=g->xz[col][group]&g->y[row][group]&suffix;
            while(!hits && ++group<words)
                hits=g->xz[col][group]&g->y[row][group];
            if(!hits)break;
            unsigned k=__builtin_ctzll(hits);
            suffix=(~1ull)<<k;
            const float *b=tree[g->leaf[group*64+k]];
            if(x[i]+radius<b[0] || x[i]-radius>b[4] ||
               y[i]+radius<b[1] || y[i]-radius>b[5] ||
               z[i]+radius<b[2] || z[i]-radius>b[6])continue;
            ShardShape *s=&shapes[(int)b[11]];
            Piece *f=s->f;
            V3 r=v3_sub(v3(x[i],y[i],z[i]),f->p),outward;
            float distance=prism_distance(s,r,&outward);
            if(distance>=radius)continue;
            supported[i]=1;
            r=v3_sub(r,v3_mul(outward,distance));
            V3 vel=v3_sub(v3(vx[i],vy[i],vz[i]),v3_add(f->v,v3_cross(f->w,r)));
            float vn=v3_dot(vel,outward);
            float shift=radius-distance;
            x[i]+=outward.x*shift;
            y[i]=ss_fmax(radius,y[i]+outward.y*shift);
            z[i]+=outward.z*shift;
            if(vn>=0)continue;
            V3 torque=v3_cross(r,outward);
            V3 dw=v3_mul(inverse_inertia(&s->axes,torque),s->inv_mass);
            float j=-vn/(1+s->inv_mass+v3_dot(torque,dw));
            vx[i]+=outward.x*j;vy[i]+=outward.y*j;vz[i]+=outward.z*j;
            f->v=v3_sub(f->v,v3_mul(outward,j*s->inv_mass));
            f->w=v3_sub(f->w,v3_mul(dw,j));
        }
    }
    share_impact(0);
}
