/* Compact Lagrangian liquid. Every solve starts from the saved positions
 * and velocities, including on a cold rewind. No warm-start state. */
// The same prefix table counts, packs and delimits all contact runs.
#ifdef SS_WATER
static inline ContactIndex *contact_index(void){return &ss_water_bands()->index;}
#else
static inline ContactIndex *contact_index(void){static ContactIndex index;return &index;}
#endif
// Packed centres and contact coefficients share the retired pressure
// workspace. Only live lanes of each run can interact.
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif
#ifdef SS_WATER
#define bpx (ss_water_bands()->cx)
#define bpy (ss_water_bands()->cy)
#define bpz (ss_water_bands()->cz)
#else
static float bpx[WSIM_N], bpy[WSIM_N], bpz[WSIM_N];
#endif

static float spacing=.105f/1.34f, support=.105f;
SS_EXPORT uint32_t ss_wsim_count(void){return WSIM_N;}
void ss_wsim_geometry(float d){
    spacing=d;
    support=1.34f*d;
}

static inline int address(int x,int y,int z){
    return (x&31)|((y&31)<<5)|((z&31)<<10);
}

/* Only the positive half of the 26 adjacent offsets is needed. Distinct
 * cells can share a bucket on a long spill. The Euclidean distance test
 * still rejects the distant ones, and the opposite offset is never used. */
// Translate x cyclically so the common neighbourhood around zero is
// contiguous. A row still wraps at precisely one bucket boundary.
static int bin_liquid(float inv_h){
    ContactIndex *index=contact_index();
    int used=0;
    __builtin_memset(index->ends,0,sizeof index->ends);
    for(int i=0;i<WSIM_N;++i){
        int b=address((wf_floor(g_px[i]*inv_h)&31)^16,wf_floor(g_py[i]*inv_h),
                      wf_floor(g_pz[i]*inv_h));
        index->slot[i]=b;
        if(!index->ends[b+1]++)index->occupied[used++]=b;
    }

    int offset=0;
    // Pack each horizontal row in increasing x. The order of first
    // visits and the order within each cell are unchanged. Depositing
    // the last parcel moves each cursor exactly to its exclusive end.
    for(int b=1;b<=SS_CONTACT_BUCKETS;++b){
        int count=index->ends[b];
        index->ends[b]=offset;
        offset+=count;
    }
    for(int i=0;i<WSIM_N;++i){
        int slot=index->ends[index->slot[i]+1]++;
        index->order[slot]=i;
        bpx[slot]=g_px[i];bpy[slot]=g_py[i];bpz[slot]=g_pz[i];
    }
    return used;
}

// Joules irreversibly transferred out of resolved normal pair motion.
// The energy is carried by the material point. Use doubles so a small
// exchange after impact is not lost when added to the running integral.
#define viscous_heat (ss_columns()->heat)
SS_EXPORT double *ss_wsim_heat_ptr(void){return viscous_heat;}
typedef struct {float inv_h, h2, viscosity, tension, repulsion; double half_mass;} Coeff;
static inline double normal_heat(double half_mass,double vn,double gamma){
    // Two equal masses. Ordered before the conservative impulse, viscosity
    // takes vn to (1-2 gamma)vn. Split m/4 times the loss in vn^2 equally.
    return half_mass*gamma*(1.-gamma)*vn*vn;
}
// Smooth, stationary table. For a no-slip base and stress-free surface
// a parabolic profile gives 3 nu U/h^2. At higher Reynolds number use
// the smooth-bed Blasius stress Cf U^2/h with hydraulic diameter 4h
// (doi:10.1017/jfm.2025.10636, eq. 2.13). Join at equal drag.
// Freeze the rate for this substep and integrate the loss implicitly.
static inline float table_drag(float h,float speed2,float share,float dt){
    const float nu=1.004e-6f; // water at 20 degrees C, m^2/s
    if(!(h>0 && speed2>0))return 1;
    float re=wf_sqrt(speed2)*h/nu;
    float shear=3;
    if(re>0){
        float b=(.316f/8.f)*re/wf_sqrt(wf_sqrt(4*re));
        if(b>shear)shear=b;
    }
    return 1.f/(1.f+dt*share*(shear*nu/(h*h)));
}
static inline void table_shear(int i,float h,float share,float dt,float *x,float *z){
    float drag=table_drag(h,(*x)*(*x)+(*z)*(*z),share,dt);
    if(drag==1)return;
    double u=*x,v=*z;
    *x*=drag;*z*=drag;
    // Use the actual, rounded velocities on the two sides of the step.
    double loss=(u-*x)*(u+*x)+(v-*z)*(v+*z);
    viscous_heat[i]+=.5*998.2*spacing*spacing*spacing*loss;
}
/* At the two poles of the contact sphere the prescribed material
 * velocity relative to the centre is +/- surface_speed along (1,1,0).
 * Use the affine extension to the contact normal n. The other parcel
 * faces -n. The extra relative normal velocity is therefore
 * -(speed_i+speed_j) n_y (n_x+n_y). Swapping i,j leaves it unchanged.
 * Compute the viscous loss in that moving contact frame. In the lab
 * frame the material also does work on the centres. No spin, face
 * velocity or pair history is an independent input to a later step. */
#ifndef SS_WATER
static float surface_speed[WSIM_N];
#else
#define surface_speed (flow_work()->speed)
static float band_scale;
#endif
/* Radial impulses cancel pairwise. Normal viscosity dissipates relative
 * motion, including at impact, without resisting free fall or solid-body
 * rotation. The cohesive potential and its derivative vanish at cutoff. */
static inline void exchange(int i,int j,float q,float invr,Coeff k){
    float x=g_px[j]-g_px[i],y=g_py[j]-g_py[i];
    float z=g_pz[j]-g_pz[i];
    float vn=((g_vx[j]-g_vx[i])*x+(g_vy[j]-g_vy[i])*y+(g_vz[j]-g_vz[i])*z)*invr;
    vn-=(surface_speed[i]+surface_speed[j])*(y*invr)*((x+y)*invr);
#ifdef SS_WATER
    if(band_scale){
        float ny=y*invr;
        float relative=ss_contact_residual((unsigned)j,-ny,q)-ss_contact_residual((unsigned)i,ny,q);
        vn+=relative*band_scale*((x+y)*invr);
    }
#endif
    double dq=normal_heat(k.half_mass,vn,q*q*k.viscosity);
    viscous_heat[i]+=dq;
    viscous_heat[j]+=dq;
    float core=wf_clamp(q-.29f,0,1);
    float surface=q*(1-q);
    float impulse=k.repulsion*core*core
        - k.tension*surface*surface - vn*q*q*k.viscosity;
    float f=impulse*invr;
    g_vx[i]-=f*x; g_vx[j]+=f*x;
    g_vy[i]-=f*y; g_vy[j]+=f*y;
    g_vz[i]-=f*z; g_vz[j]+=f*z;
}

static int walk(int used,Coeff k){
    int n=0;
    const ContactIndex *index=contact_index();
    const uint16_t *ends=index->ends,*list=index->order;
    for(int cell=0;cell<used;++cell){
        int a=index->occupied[cell], x=a&31,y=(a>>5)&31,z=a>>10;
        int a0=ends[a],a1=ends[a+1];
        // Every shared endpoint sees the same impulses in the same
        // order. Adjacent partner cells are disjoint, so a later centre
        // can visit them after an earlier centre has crossed the run.
        // The triangular self pairs also precede that centre's first
        // external pair. Never join the last and first x across a wrap.
        for(int row=0;row<5;++row){
            // At the current depth, visit this row and y+1. At z+1
            // visit y-1, y and y+1 in that order.
            int yz=row==0?(a&~31):address(0,y+(row==1?1:row-3),z+(row>=2));
            int lo=row?x-1:x;
            do{
                int first=lo&31, num=x+2-lo;
                if(first+num>32)num=32-first;
                lo+=num;
                int b=yz+first;
                int b0=ends[b],b1=ends[b+num];
                if(b0==b1)continue;
                for(int l=a0;l<a1;++l){
                    int i=list[l];
                    float px=bpx[l],py=bpy[l],pz=bpz[l];
                    int r=(a==b?l+1:b0);
#if defined(__wasm_simd128__)
                    const v128_t vpx=wasm_f32x4_splat(px),vpy=wasm_f32x4_splat(py),vpz=wasm_f32x4_splat(pz);
                    const v128_t vh2=wasm_f32x4_splat(k.h2),veps=wasm_f32x4_splat(1.e-8f);
                    for(;r<b1 && r<=WSIM_N-4;r+=4){
                        v128_t rx=wasm_f32x4_sub(wasm_v128_load(bpx+r),vpx);
                        v128_t ry=wasm_f32x4_sub(wasm_v128_load(bpy+r),vpy);
                        v128_t rz=wasm_f32x4_sub(wasm_v128_load(bpz+r),vpz);
                        v128_t d2=wasm_f32x4_add(wasm_f32x4_add(wasm_f32x4_mul(rx,rx),wasm_f32x4_mul(ry,ry)),wasm_f32x4_mul(rz,rz));
                        v128_t ok=wasm_v128_and(wasm_f32x4_lt(d2,vh2),wasm_f32x4_gt(d2,veps));
                        int mask=wasm_i32x4_bitmask(ok);
                        if(!mask)continue;
                        // At the end of a short run the vector can contain
                        // live centres from the next one. Only admit this run.
                        if(r+4>b1)mask&=(1<<(b1-r))-1;
                        if(!mask)continue;
                        float d2a[4];
                        wasm_v128_store(d2a,d2);
                        while(mask){
                            int lane=__builtin_ctz(mask);
                            mask&=mask-1;
                            float d=wf_sqrt(d2a[lane]),q=1-d*k.inv_h;
                            exchange(i,list[r+lane],q,1/d,k);
                            ++n;
                        }
                    }
#endif
                    for(;r<b1;++r){
                        float rx=bpx[r]-px,ry=bpy[r]-py,rz=bpz[r]-pz;
                        float d2=rx*rx+ry*ry+rz*rz;
                        if(d2>=k.h2||d2<=1.e-8f)continue;
                        float d=wf_sqrt(d2),q=1-d*k.inv_h;
                        exchange(i,list[r],q,1/d,k);
                        ++n;
                    }
                }
            }while(lo<=x+1);
        }
    }
    return n;
}

/* Local cohesion, short range contact and normal viscosity act on top
 * of the pressure projection. All pairs are visited, even on collapse. */
static void local_contacts(float dt){
    float ih=1.f/support, ratio=dt*ih, lambda=100.f*ratio*ratio;
    double half_mass=.5*998.2*spacing*spacing*spacing;
    Coeff k={ih,support*support,.33f*ratio/(ratio+.105f),
             dt*0.55f,.18f*lambda/((.5f+lambda)*ratio),half_mass};
    interactions+=(uint32_t)walk(bin_liquid(ih),k);
}

#ifdef SS_WATER
#undef bpx
#undef bpy
#undef bpz
#endif
