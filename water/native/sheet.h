/* Local free-water reconstruction. The covariance footprint in the
 * colony web optics branch (1a72f5c) becomes a spatial ellipsoid here.
 * Weighted neighbourhoods follow Yu & Turk, Reconstructing Surfaces of
 * Particle-Based Fluids Using Anisotropic Kernels (2013).
 *
 * 64^3 virtual bricks, each 8 cells wide. Only bricks touched by a kernel
 * have backing storage. Each stores 9^3 samples, including the common
 * boundary, so hardware filtering cannot bleed between unrelated bricks.
 */
#include <wasm_simd128.h>
#define SHEET_SLOTS 4096
#define SHEET_ROW 144
#define SHEET_PLANE (SHEET_ROW*SHEET_ROW)
#define SHEET_POOL (SHEET_PLANE*SHEET_ROW)
#define SHEET_GRID (64*64*64)
#define SHEET_HASH 32768
static float pages[SHEET_GRID];
static unsigned char atlas[SHEET_POOL+16];
// Up to three padding lanes per nonempty bin. The sum is bounded
// by four times the number of parcels, independent of the scene.
typedef float Lane __attribute__((vector_size(16)));
typedef struct { int first, cursor; } SheetBin;
static SheetBin sbin[SHEET_HASH];
static int bins[SS_OPT_MAX_ENTITIES];
static uint16_t sheet_occ[SS_OPT_MAX_ENTITIES];
static int sheet_prev_occ;
static float positions[3][4*SS_OPT_MAX_ENTITIES];
static inline float total4(Lane v){return (v[0]+v[1])+(v[2]+v[3]);}
static inline Lane load4(const float *p){return (Lane)wasm_v128_load(p);}
typedef struct {V3 c,r;float xx,yy,zz,xy,xz,yz,gain;} Kernel;
static Kernel kernels[SS_OPT_MAX_ENTITIES];
static int sheet_page[SHEET_SLOTS];
static int tiles,depth_used,compact;
static int row_width,row_height,slice,crop_x,crop_y,crop_z;
// WebGL 2 guarantees 256. Longer volumes may still fit the same storage
// when the device permits an axis to follow the full 512-cell lattice.
static int max_axis=256;
__attribute__((visibility("default"))) void ss_plate_max_axis(int size){
    max_axis=size<256?256:size>512?512:size;
}
static inline int cell_id(int x,int y,int z){return (x&31)|((y&31)<<5)|((z&31)<<10);}
static V3 parcel(int i){return v3(g_position[0][i],g_position[1][i],g_position[2][i]);}
static inline float root3(float x){
    // Both the covariance determinant and the unsplit volume fraction
    // are positive. Eight steps cover even a remainder of 2^-24.
    float factor=1;
    if(x<.125f){
        for(int i=0;i<8 && x<.125f;i++){x*=8;factor*=.5f;}
    }
    float a=.7f;
    for(int i=0;i<5;i++)a=(a+a+x/(a*a))*(1.f/3.f);
    return a*factor;
}
static inline int hi(int x,int y){return x>y?x:y;}
static inline int lo(int x,int y){return x<y?x:y;}
static inline float between(float a,float b,float u){return a+(b-a)*u;}
static inline float layer_depth(float x,float z){
    if(!film.peak)return 0;
    float u=(x-film.x)/film.cell,v=(z-film.z)/film.cell;
    if(!(u>=0&&v>=0&&u<FILM_SIDE-1&&v<FILM_SIDE-1))return 0;
    int i=(int)u,j=(int)v;
    const float *a=film.height+i+FILM_SIDE*j;
    return between(between(a[0],a[1],u-i),between(a[FILM_SIDE],a[FILM_SIDE+1],u-i),v-j);
}
static double free_volume;
static int make_kernels(float d,float bend,float smooth,int whole){
    for(int i=0;i<sheet_prev_occ;i++){
        int b=sheet_occ[i];
        sbin[b].cursor=0;
        sbin[b].first=0;
    }
    int occ=0;
    float inv=1.f/(3.25f*d);
    for(int i=0;i<SS_OPT_MAX_ENTITIES;i++)if(g_contained[i]<=whole && film.share[i]<1.f){
        V3 p=v3_mul(parcel(i),inv);
        int b=cell_id(ss_ifloor(p.x),ss_ifloor(p.y),ss_ifloor(p.z));
        bins[i]=b;
        if(!sbin[b].cursor++)sheet_occ[occ++]=(uint16_t)b;
    }
    sheet_prev_occ=occ;
    int n=0,used=0;
    free_volume=0;
    for(int k=0;k<occ;k++){
        int b=sheet_occ[k];
        int len=sbin[b].cursor;
        sbin[b].first=used;
        sbin[b].cursor=used;
        used+=(len+3)&~3;
        if(len&3){
            for(int j=0;j<3;j++)wasm_v128_store(positions[j]+used-4,wasm_f32x4_splat(1.e5f));
        }
    }
    for(int i=0;i<SS_OPT_MAX_ENTITIES;i++)if(g_contained[i]<=whole && film.share[i]<1.f){
        int slot=sbin[bins[i]].cursor++;
        V3 a=parcel(i);
        positions[0][slot]=a.x;positions[1][slot]=a.y;positions[2][slot]=a.z;
    }
    for(int i=0;i<SS_OPT_MAX_ENTITIES;i++)if(g_contained[i]<=whole && film.share[i]<1.f){
        V3 p=parcel(i),pc=v3_mul(p,inv);
        int x=ss_ifloor(pc.x),y=ss_ifloor(pc.y),z=ss_ifloor(pc.z);
        Lane weight={0},mx={0},my={0},mz={0},aa={0},bb={0},cc={0},ab={0},ac={0},bc={0};
        for(int c=z-1;c<=z+1;c++)for(int b=y-1;b<=y+1;b++)for(int a=x-1;a<=x+1;a++){
            int bucket=cell_id(a,b,c);
            int f0=sbin[bucket].first,c0=sbin[bucket].cursor;
            if(f0==c0)continue;
            int end=(c0+3)&~3;
            for(int j=f0;j<end;j+=4){
                Lane u=(load4(positions[0]+j)-p.x)*inv;
                Lane v=(load4(positions[1]+j)-p.y)*inv;
                Lane w=(load4(positions[2]+j)-p.z)*inv;
                Lane t=1.f-(u*u+v*v+w*w);
                // Keep all four lanes in flight through the same reductions.
                // Rejected neighbours have zero weight, including bin padding.
                t=(Lane)wasm_v128_and((v128_t)(t>0.f),(v128_t)t);
                Lane k=t*t,dx=u*k,dy=v*k,dz=w*k;
                weight+=k;mx+=dx;my+=dy;mz+=dz;
                aa+=dx*u;bb+=dy*v;cc+=dz*w;
                ab+=dx*v;ac+=dx*w;bc+=dy*w;
            }
        }
        float sum=total4(weight),xx=total4(aa),yy=total4(bb),zz=total4(cc);
        float xy=total4(ab),xz=total4(ac),yz=total4(bc);
        V3 mean=v3(total4(mx),total4(my),total4(mz));
        float iw=1/sum;
        mean=v3_mul(mean,iw);
        xx=xx*iw-mean.x*mean.x;yy=yy*iw-mean.y*mean.y;zz=zz*iw-mean.z*mean.z;
        xy=xy*iw-mean.x*mean.y;xz=xz*iw-mean.x*mean.z;yz=yz*iw-mean.y*mean.z;
        float confidence=ss_sat((sum-1.f)*.46f);
        float mix=bend*confidence,scale=3*mix/ss_fmax(.0001f,xx+yy+zz);
        xx=xx*scale+1-mix;yy=yy*scale+1-mix;zz=zz*scale+1-mix;
        xy*=scale;xz*=scale;yz*=scale;
        float A=yy*zz-yz*yz,B=xx*zz-xz*xz,C=xx*yy-xy*xy;
        float D=xz*yz-xy*zz,E=xy*yz-xz*yy,F=xy*xz-yz*xx;
        float det=ss_fmax(.0001f,xx*A+xy*D+xz*E);
        // Keep support volume fixed while stretching along the flow.
        float h=1.14f+(1.90f-1.14f)*confidence;
        float r=h*d/ss_sqrt(root3(det));
        // The volume already in the wet layer does not belong to the jet.
        float residual=1-film.share[i];
        free_volume+=residual;
        if(residual<1)r*=root3(residual);
        float factor=1/(r*r*det);
        Kernel *k=kernels+n++;
        k->c=v3_add(p,v3_mul(mean,confidence*smooth/inv));
        k->xx=A*factor;k->yy=B*factor;k->zz=C*factor;
        k->xy=D*(2*factor);k->xz=E*(2*factor);k->yz=F*(2*factor);
        k->r=v3_mul(v3(ss_sqrt(xx),ss_sqrt(yy),ss_sqrt(zz)),r);
        // At a horizontal solid, a draining drop spreads along both
        // tangents. Preserve the ellipsoid volume and flatten its base.
        float contact=ss_sat(1.5f-1.8f*p.y/d);
        if(contact>0){
            float extent=1.f+.39f*contact,inv=1.f/extent;
            k->xx*=inv*inv;k->xz*=inv*inv;k->zz*=inv*inv;
            k->xy*=extent;k->yz*=extent;
            k->yy*=extent*extent*extent*extent;
            k->r.x*=extent;k->r.z*=extent;k->r.y*=inv*inv;
            k->c.y*=inv*inv;
        }
        // Only the remaining part of a parcel belongs to the free
        // boundary. Its centre cannot lie inside the supporting pool.
        if(k->c.y<film.peak+d){
            float bottom=layer_depth(k->c.x,k->c.z);
            if(bottom>0)k->c.y=ss_fmax(k->c.y,bottom+.5f*k->r.y/h);
        }
        k->gain=1.56668147f/(h*h*h); // 315/(64 pi) normalised poly6
    }
    return n;
}
// The final unsigned saturating narrow also clamps negative values to
// zero. Only the partial quartet at the end needs an explicit lane mask.
static inline v128_t quartet(int x,float centre,float step,float q,float a,float xx,float gain){
    const Lane lanes={0,1,2,3};
    Lane u=((lanes+(float)x)-centre)*step;
    Lane t=q-u*(a+u*xx);
    return wasm_i32x4_trunc_sat_f32x4((v128_t)(.5f+gain*t*t*t));
}
static inline v128_t tail_mask(int n){
    const Lane lanes={0,1,2,3};
    return (v128_t)(lanes<=(float)n);
}

// A compact pour fits contiguously in the same storage. The shader
// can walk it with one trilinear lookup per step and no page indirection.
// The two layouts have identical quantisation and world-space pitch.
static void raster_rows(Kernel k,V3 pc,float cell,int xl,int xh,int yl,int yh,int zl,int zh,int offset){
    float gain=154.f*k.gain;
    // A row whose peak rounds to zero cannot alter the 8-bit density.
    // Bias the cube root down to keep rows near a rounding boundary.
    float slack=.99f*root3(.5f/gain);
    float inv=.25f/k.xx;
    float inv_cell=1.f/cell, inv_xx=1.f/k.xx;
    for(int z=zl;z<=zh;z++){
        float f=(z-pc.z)*cell;
        for(int y=yl;y<=yh;y++){
            float e=(y-pc.y)*cell;
            float q=1.f-(f*f*k.zz+e*e*k.yy+e*f*k.yz);
            float a=e*k.xy+f*k.xz;
            // Exact quadratic x-span clipping: skip ~50% empty ellipsoid corners.
            float disc=q-slack+inv*a*a;
            if(disc<0.f)continue;
            float u_mid=-2.f*inv*a;
            float du=ss_sqrt(disc*inv_xx);
            int rx0=hi(xl,ss_ifloor(pc.x+(u_mid-du)*inv_cell));
            int rx1=lo(xh,ss_ifloor(pc.x+(u_mid+du)*inv_cell)+1);
            if(rx0>rx1)continue;
            int off=offset+slice*z+row_width*y;
            const v128_t zero=wasm_i32x4_splat(0);
            for(int x=rx0;x<=rx1;x+=8){
                unsigned char *dst=atlas+(off+x);
                v128_t left=quartet(x,pc.x,cell,q,a,k.xx,gain);
                if(rx1-x<4){
                    left=wasm_v128_and(left,tail_mask(rx1-x));
                    v128_t pack=wasm_u16x8_narrow_i32x4(left,zero);
                    v128_t sum=wasm_u8x16_add_sat(wasm_v128_load32_zero(dst),wasm_u8x16_narrow_i16x8(pack,zero));
                    wasm_v128_store32_lane(dst,sum,0);
                }else{
                    v128_t right=quartet(x+4,pc.x,cell,q,a,k.xx,gain);
                    right=wasm_v128_and(right,tail_mask(rx1-x-4));
                    v128_t pack=wasm_u16x8_narrow_i32x4(left,right);
                    v128_t sum=wasm_u8x16_add_sat(wasm_v128_load64_zero(dst),wasm_u8x16_narrow_i16x8(pack,zero));
                    wasm_v128_store64_lane(dst,sum,0);
                }
            }
        }
    }
}
static int add_kernel(Kernel k,V3 origin,float cell){
    V3 pc=v3_mul(v3_sub(k.c,origin),1/cell),r=v3_mul(k.r,1/cell);
    int x0=hi(0,ss_ifloor(pc.x-r.x)+1),x1=lo(512,ss_ifloor(pc.x+r.x));
    int y0=hi(0,ss_ifloor(pc.y-r.y)+1),y1=lo(512,ss_ifloor(pc.y+r.y));
    int z0=hi(0,ss_ifloor(pc.z-r.z)+1),z1=lo(512,ss_ifloor(pc.z+r.z));
    if(x1<x0||y1<y0||z1<z0)return 1;
    if(compact){
        int offset=-crop_x-row_width*crop_y-slice*crop_z;
        raster_rows(k,pc,cell,x0,x1,y0,y1,z0,z1,offset);
        return 1;
    }
    for(int bz=hi(z0-1,0)/8;bz<=lo(z1/8,63);bz++)
    for(int by=hi(y0-1,0)/8;by<=lo(y1/8,63);by++)
    for(int bx=hi(x0-1,0)/8;bx<=lo(x1/8,63);bx++){
        int slot=bx+64*(by+64*bz);
        int index=(int)pages[slot]-1;
        if(index<0){
            if(tiles==SHEET_SLOTS)return 0;
            index=tiles++;pages[slot]=(float)tiles;sheet_page[index]=slot;
            if(!(index&255))__builtin_memset(atlas+(index>>8)*9*SHEET_PLANE,0,9*SHEET_PLANE);
        }
        int base=9*((index&15)+SHEET_ROW*((index>>4)&15)+SHEET_PLANE*(index>>8));
        int offset=base-8*(bx+SHEET_ROW*by+SHEET_PLANE*bz);
        raster_rows(k,pc,cell,hi(x0,bx*8),lo(x1,bx*8+8),
            hi(y0,by*8),lo(y1,by*8+8),hi(z0,bz*8),lo(z1,bz*8+8),offset);
    }
    return 1;
}
// Tube radius, flattening, and neighbourhood relaxation.
#ifndef SURFACE_STEP
#define SURFACE_STEP .44f
#define SURFACE_BEND .88f
#define SURFACE_BLEND .30f
#endif
// A long narrow stream can fit in less storage than a compact cube.
// Keep the same world lattice and arithmetic for all three layouts.
// Cropping changes only the integer address of the first stored sample.
// Two dry nodes enclose the filter support. Round strides for texture reuse.
static int fit_window(V3 mn,V3 mx,V3 origin,float cell){
    V3 lo=v3_mul(v3_sub(mn,origin),1/cell);
    V3 hi=v3_mul(v3_sub(mx,origin),1/cell);
    int x=ss_ifloor(lo.x)-2,y=ss_ifloor(lo.y)-2,z=ss_ifloor(lo.z)-2;
    int w=(ss_ifloor(hi.x)+4-x+31)&~31;
    int h=(ss_ifloor(hi.y)+4-y+15)&~15;
    int d=ss_ifloor(hi.z)+4-z;
    if(w>max_axis || h>max_axis || d>max_axis || w*h*d>SHEET_POOL)return 0;
    row_width=w;row_height=h;slice=w*h;depth_used=d;
    crop_x=x;crop_y=y;crop_z=z;
    optic_vector(19,v3(x,y,z),(float)(d-1));
    plate.lens[80]=(float)(SHEET_POOL/slice<max_axis?SHEET_POOL/slice:max_axis);
    __builtin_memset(atlas,0,slice*d);
    return 1;
}
#include "isovolume.h"
static void sheet_field(void){
    const SsVessel *v=&g_scene.ves;
    // The surface may fold and overturn while pouring. Follow the same
    // field through the neck of the vessel and out into the air.
    int whole=v->on && (ss_abs(v->s)>.31f || v->c<0 || g_scene.has_volume);
    tiles=compact=0;depth_used=2;
    row_width=row_height=4;slice=16;
    // Empty placeholders must not depend on the last visited instant.
    __builtin_memset(atlas,0,32);
    __builtin_memset(pages,0,8*sizeof *pages);
    optic_vector(19,v3(0,0,0),1);
    plate.lens[80]=2;
    plate.lens[53]=(float)whole;
    plate.lens[54]=plate.lens[73]=0;
    plate.lens[59]=plate.lens[63]=0;
    if(!g_scene.has_volume&&!whole)return;
    float d=g_uniforms[SS_U_SPLAT_RAD]/1.32f;
    if(d<.0001f)d=.035f;
    int n=make_kernels(d,SURFACE_BEND,SURFACE_BLEND,whole);
    int covered=0;
    for(int i=0;i<SS_OPT_MAX_ENTITIES;i++)if(film.share[i]==1)covered++;
    plate.lens[54]=(float)(n+covered);
    plate.lens[73]=(float)n;
    if(!n){plate.lens[39]=0;return;}
    V3 mn=kernels[0].c,mx=mn;
    for(int i=0;i<n;i++){
        Kernel k=kernels[i];
        V3 a=v3_sub(k.c,k.r),b=v3_add(k.c,k.r);
        mn=v3(ss_fmin(mn.x,a.x),ss_fmin(mn.y,a.y),ss_fmin(mn.z,a.z));
        mx=v3(ss_fmax(mx.x,b.x),ss_fmax(mx.y,b.y),ss_fmax(mx.z,b.z));
    }
    float width=ss_fmax(mx.x-mn.x,ss_fmax(mx.y-mn.y,mx.z-mn.z));
    float cell=d*SURFACE_STEP;
    while(width>504*cell)cell*=1.25f;
    V3 origin;
    for(;;){
        // Quantise the origin to the world lattice. Moving the bounding
        // box by a fraction of a cell would make a stationary drop flicker.
        V3 c=v3_mul(v3_add(mx,mn),.5f/cell);
        origin=v3_mul(v3(ss_ifloor(c.x)-256,ss_ifloor(c.y)-256,ss_ifloor(c.z)-256),cell);
        if(width<=(SHEET_ROW-8)*cell)
            origin=v3_mul(v3(ss_ifloor(mn.x/cell)-3,ss_ifloor(mn.y/cell)-3,ss_ifloor(mn.z/cell)-3),cell);
        compact=fit_window(mn,mx,origin,cell);
        if(!compact){
            row_width=row_height=SHEET_ROW;slice=SHEET_PLANE;
            plate.lens[80]=SHEET_ROW;
            __builtin_memset(pages,0,sizeof pages);
        }
        tiles=0;
        int j=0;
        for(;j<n;j++)if(!add_kernel(kernels[j],origin,cell))break;
        if(j==n)break;
        cell*=1.25f;
    }
    float inv=1/(512*cell);
    if(!compact)depth_used=9*hi(1,(tiles+255)>>8);
    optic_vector(9,origin,compact?2:(tiles?1:0));
    optic_vector(10,v3(inv,inv,inv),liquid_level(free_volume,d,cell,origin));
    V3 fringe=v3(cell,cell,cell);
    optic_vector(14,v3_mul(v3_sub(v3_sub(mn,fringe),origin),inv),cell);
    optic_vector(15,v3_mul(v3_sub(v3_add(mx,fringe),origin),inv),(float)tiles);
}
