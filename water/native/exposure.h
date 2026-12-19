/* The light, free water, shards and film are zero outside their occupied rows.
 * The consumer still sees the same rectangular lattice and the original
 * texture filter. A missing region is a proof of equal bits between the
 * current field and the field last admitted to this particular texture.
 *
 * The issuer owns one optical command. Its pressure and photon scratch
 * is free after preparation. Pack one exposed box at a time in that same
 * space. The caller consumes a box before asking for the next one. */
typedef struct {uint16_t x0,y0,z0,x1,y1,z1;} Support;
typedef struct {
    uint32_t ptr,x,y,z,w,h,d;
} FieldBox;
enum { MAX_BOXES=64 };

static FieldBox field_box;
_Static_assert(sizeof(g_stage)>=SHEET_POOL/8,"density partition");
_Static_assert(sizeof(g_stage)>=SS_OPT_CAUSTIC_CELLS*4*sizeof(float),"beam map");
_Static_assert(sizeof(g_stage)>=FILM_AREA*sizeof(float),"film");
static __attribute__((noinline)) Support combine_support(Support a,Support b){
    if(!a.x1)return b;
    if(!b.x1)return a;
    return (Support){
        (uint16_t)lo(a.x0,b.x0),(uint16_t)lo(a.y0,b.y0),(uint16_t)lo(a.z0,b.z0),
        (uint16_t)hi(a.x1,b.x1),(uint16_t)hi(a.y1,b.y1),(uint16_t)hi(a.z1,b.z1)
    };
}
/* Byte-level comparison also respects the sign of zero in float fields.
 * x0 and x1 are byte offsets, rounded out to whole texels and to the
 * four-byte row alignment required by the density sampler. */
static __attribute__((noinline)) Support occupied_box(const uint8_t *field,int stride,int slice_bytes,int depth,
                                   int x0,int x1,int y0,int y1,int bytes){
    int left=x1,right=0,bottom=y1,top=0,front=depth,back=0;
    for(int z=0;z<depth;z++){
        const uint8_t *row=field+z*slice_bytes+y0*stride;
        for(int y=y0;y<y1;y++,row+=stride){
            int a=x0,b=x1;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(row+a)))a+=16;
            if(a==b)continue;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(row+b-16)))b-=16;
            while(a<b && !row[a])a++;
            if(a==b)continue;
            while(!row[b-1])b--;
            left=lo(left,a);right=hi(right,b);
            bottom=lo(bottom,y);top=hi(top,y+1);
            front=lo(front,z);back=z+1;
        }
    }
    if(!right)return (Support){0};
    int align=hi(bytes,4);
    return (Support){
        (uint16_t)(((left&-align)/bytes)),
        (uint16_t)bottom,
        (uint16_t)front,
        (uint16_t)((((right+align-1)&-align)/bytes)),
        (uint16_t)top,
        (uint16_t)back
    };
}

typedef struct {
    uint16_t width,height,capacity,depth;
} Admission;
static Admission prior_support[6];
_Static_assert(SHEET_ROW%8==0,"volume band height");
/* A lens can move between observations. Only material preparation
 * changes these boxes and the matching clipping planes. */
static Support field_support[3][8];
static inline unsigned field_index(int plane){return plane==5?2:(unsigned)(plane-1);}
static inline int support_partitions(int plane){
    if(plane==2 && plate.plane[2].width>=16)return 8;
    if(plane==1 || (plane==5 && plate.plane[5].width==FILM_SIDE))return 4;
    return 0;
}
static void describe_support(int plane){
    int count=support_partitions(plane);
    if(!count)return;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
    int bytes=p->channels?(int)p->channels*4:1;
    int stride=(int)p->width*bytes,plane_bytes=stride*(int)p->height;
    int w=stride/(count/4),h=(int)p->height/4;
    Support *rows=field_support[field_index(plane)];
    for(int i=0;i<count;i++){
        int x=(i/4)*w,y=(i%4)*h;
        rows[i]=occupied_box(src,stride,plane_bytes,(int)p->depth,x,x+w,y,y+h,bytes);
    }
}

/* Keep the smaller optical supports before upload grants coalesce. */
enum { BEAM_BANDS=16 };
static Support beam_change[BEAM_BANDS];
static Support dirty_boxes[6][MAX_BOXES];
static uint8_t dirty_counts[6],dirty_full[6];
static int mapped_light;
static void field_supports(void){
    mapped_light=0;
    for(int i=0;i<6;i++){dirty_counts[i]=0;dirty_full[i]=1;}
    for(int i=84;i<128;i++)plate.lens[i]=0;
    describe_support(1);describe_support(2);describe_support(5);
    for(int i=0;i<4;i++){
        if(plate.lens[39]==2){
            Support a=combine_support(field_support[1][i],field_support[1][i+4]);
            float *p=plate.lens+84+i;
            if(a.x1){
                p[0]=(a.x0+crop_x-2)/512.f;p[4]=(a.x1+crop_x+1)/512.f;
                p[8]=(a.y0+crop_y-2)/512.f;p[12]=(a.y1+crop_y+1)/512.f;
                p[16]=(a.z0+crop_z-2)/512.f;p[20]=(a.z1+crop_z+1)/512.f;
            }
        }
        if(film.peak>0){
            Support a=field_support[2][i];
            float *p=plate.lens+108+i;
            if(a.x1){
                p[0]=film.x+film.cell*(a.x0-2);p[4]=film.x+film.cell*(a.x1+1);
                p[8]=film.z+film.cell*(a.y0-2);p[12]=film.z+film.cell*(a.y1+1);
            }
        }
    }
}

/* The exact words last accepted by the receiving texture of each planar
 * float field remain in the band tail so cutaway overwrite renewal holds.
 * Static receivers outside the band hold the 3D density atlas and shard BVH. */
typedef struct {
    uint8_t surface[sizeof g_surf_h], light[sizeof g_caustic], film_data[sizeof film.height];
} Receiver;
_Static_assert(sizeof(Receiver)==SS_HELD_BYTES,"one receiver in band tail");
static uint8_t admitted_atlas[SHEET_POOL];
static uint8_t admitted_tree[sizeof tree];
static unsigned released_planes;
void ss_release_plates(void){
    beams_ready=0;
    released_planes=(1u<<0)|(1u<<1)|(1u<<2)|(1u<<3)|(1u<<5);
}
#define SS_HELD ((Receiver *)(void *)(*ss_water_band()+SS_HELD_BEGIN))
#define admitted_surface SS_HELD->surface
#define admitted_light SS_HELD->light
#define admitted_film SS_HELD->film_data
_Static_assert(sizeof admitted_surface==SS_SURF_N*SS_SURF_N*sizeof(float),"surface words");
_Static_assert(sizeof admitted_light==SS_OPT_CAUSTIC_CELLS*4*sizeof(float),"light words");
_Static_assert(sizeof admitted_film==FILM_AREA*sizeof(float),"film words");
_Static_assert(SS_OPT_CAUSTIC_N%8==0 && FILM_SIDE%8==0 && SS_SURF_N%4==0,"tile grids");

static uint8_t *admitted_field(int plane){
    if((unsigned)plane>5u)return 0;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    if(plane==2){
        int cap=(int)plate.lens[80];
        if(p->channels==0 && p->depth>=2 && cap>=2 &&
           (uint64_t)p->width*p->height*(uint64_t)cap<=SHEET_POOL)
            return admitted_atlas;
        return 0;
    }
    if(p->depth!=1)return 0;
    if(plane==0 && p->channels==1 && p->width==SS_SURF_N && p->height==SS_SURF_N)
        return admitted_surface;
    if(plane==1 && p->channels==4 && p->width==SS_OPT_CAUSTIC_N && p->height==SS_OPT_CAUSTIC_N)
        return admitted_light;
    if(plane==3 && p->channels==4 && p->width==8 && p->height>=1 && p->height<=SHARDS*2)
        return admitted_tree;
    if(plane==5 && p->channels==1 &&
       ((p->width==FILM_SIDE && p->height==FILM_SIDE) || (p->width==1 && p->height==1)))
        return admitted_film;
    return 0;
}

static inline int deliveries(int plane){
    if(!admitted_field(plane))return 0;
    if(plane==0)return 16;
    if(plane==1 || plane==2)return 64;
    if(plane==3)return lo(16,(int)plate.plane[3].height);
    if(plane==5)return plate.plane[5].width==FILM_SIDE?64:1;
    return 0;
}

/* Bounding box of the bytes in [x0, x1) x [y0, y1) that differ from the
 * admitted words. Integer comparison respects signed zero and NaN payloads. */
static inline Support changed_tile_2d(const uint8_t *field,const uint8_t *held,int stride,
                                      int x0,int x1,int y0,int y1,int bytes){
    int left=x1,right=0,bottom=y1,top=0;
    const uint8_t *row=field+y0*stride,*old=held+y0*stride;
    for(int y=y0;y<y1;y++,row+=stride,old+=stride){
        int a=x0,b=x1;
        while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
            wasm_v128_load(row+a),wasm_v128_load(old+a))))a+=16;
        if(a==b)continue;
        while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
            wasm_v128_load(row+b-16),wasm_v128_load(old+b-16))))b-=16;
        while(a<b && row[a]==old[a])a++;
        if(a==b)continue;
        while(row[b-1]==old[b-1])b--;
        left=lo(left,a);right=hi(right,b);
        bottom=lo(bottom,y);top=y+1;
    }
    if(!right)return (Support){0};
    int align=hi(bytes,4);
    return (Support){
        (uint16_t)((left&-align)/bytes),
        (uint16_t)bottom,
        0,
        (uint16_t)(((right+align-1)&-align)/bytes),
        (uint16_t)top,
        1
    };
}

static inline int changed_slice_2d(const uint8_t *field,const uint8_t *held,int stride,
                                   int plane_bytes,int cur_depth,int z,
                                   int x0,int x1,int y0,int y1,Support *out){
    int left=x1,right=0,bottom=y1,top=0;
    const uint8_t *old=held+z*plane_bytes+y0*stride;
    if(z<cur_depth){
        const uint8_t *row=field+z*plane_bytes+y0*stride;
        for(int y=y0;y<y1;y++,row+=stride,old+=stride){
            int a=x0,b=x1;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
                wasm_v128_load(row+a),wasm_v128_load(old+a))))a+=16;
            if(a==b)continue;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_xor(
                wasm_v128_load(row+b-16),wasm_v128_load(old+b-16))))b-=16;
            while(a<b && row[a]==old[a])a++;
            if(a==b)continue;
            while(row[b-1]==old[b-1])b--;
            left=lo(left,a);right=hi(right,b);
            bottom=lo(bottom,y);top=hi(top,y+1);
        }
    }else{
        for(int y=y0;y<y1;y++,old+=stride){
            int a=x0,b=x1;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(old+a)))a+=16;
            if(a==b)continue;
            while(a+16<=b && !wasm_v128_any_true(wasm_v128_load(old+b-16)))b-=16;
            while(a<b && !old[a])a++;
            if(a==b)continue;
            while(!old[b-1])b--;
            left=lo(left,a);right=hi(right,b);
            bottom=lo(bottom,y);top=hi(top,y+1);
        }
    }
    if(!right)return 0;
    *out=(Support){
        (uint16_t)(left&~3),
        (uint16_t)bottom,
        (uint16_t)z,
        (uint16_t)((right+3)&~3),
        (uint16_t)top,
        (uint16_t)(z+1)
    };
    return 1;
}

static int changed_tile_3d_runs(const uint8_t *field,const uint8_t *held,int stride,
                                int plane_bytes,int cur_depth,int max_depth,
                                int x0,int x1,int y0,int y1,Support runs[4]){
    int n=0,clean=0;
    Support cur={0};
    for(int z=0;z<max_depth;z++){
        Support sl;
        if(changed_slice_2d(field,held,stride,plane_bytes,cur_depth,z,x0,x1,y0,y1,&sl)){
            if(cur.x1 && clean>=3 && n<3){
                runs[n++]=cur;
                cur=sl;
            }else{
                cur=combine_support(cur,sl);
            }
            clean=0;
        }else if(cur.x1){
            clean++;
        }
    }
    if(cur.x1)runs[n++]=cur;
    return n;
}

/* Outside a granted box the two fields already agree. */
static inline void admit_box_2d(uint8_t *held,const uint8_t *field,int stride,int bytes,Support s){
    int n=bytes*(s.x1-s.x0);
    const uint8_t *at=field+s.y0*stride+s.x0*bytes;
    uint8_t *to=held+s.y0*stride+s.x0*bytes;
    if(n==stride){
        __builtin_memcpy(to,at,(size_t)n*(s.y1-s.y0));
        return;
    }
    for(int j=s.y0;j<s.y1;j++,at+=stride,to+=stride)__builtin_memcpy(to,at,(size_t)n);
}

static inline void admit_box_3d(uint8_t *held,const uint8_t *field,int stride,int plane_bytes,
                                int cur_depth,Support s){
    int n=s.x1-s.x0;
    for(int z=s.z0;z<s.z1;z++){
        uint8_t *to=held+z*plane_bytes+s.y0*stride+s.x0;
        if(z>=cur_depth){
            for(int y=s.y0;y<s.y1;y++,to+=stride)__builtin_memset(to,0,(size_t)n);
        }else{
            const uint8_t *at=field+z*plane_bytes+s.y0*stride+s.x0;
            for(int y=s.y0;y<s.y1;y++,at+=stride,to+=stride)__builtin_memcpy(to,at,(size_t)n);
        }
    }
}

static Support delivery[6][MAX_BOXES];

__attribute__((visibility("default"))) int ss_plate_boxes(int plane,int empty){
    int count=deliveries(plane);
    if(!count)return 0;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    uint8_t *held=admitted_field(plane);
    int capacity=plane==2?(int)plate.lens[80]:1;
    Admission *previous=&prior_support[plane];
    if(previous->width!=p->width||previous->height!=p->height||previous->capacity!=capacity)empty=1;
    previous->width=(uint16_t)p->width;
    previous->height=(uint16_t)p->height;
    previous->capacity=(uint16_t)capacity;

    const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
    unsigned bit=1u<<plane;
    int replace=!empty&&(released_planes&bit);
    released_planes&=~bit;

    if(plane==2){
        int stride=(int)p->width,plane_bytes=stride*(int)p->height;
        int cur_d=(int)p->depth;
        int prev_d=empty?0:(int)previous->depth;
        if(cur_d>prev_d){
            __builtin_memset(held+(size_t)plane_bytes*prev_d,0,(size_t)plane_bytes*(cur_d-prev_d));
        }
        int max_d=hi(cur_d,prev_d);
        Support tile_runs[64][4];
        uint8_t tile_n[64];
        int active_tiles=0;
        for(int ty=0;ty<8;ty++){
            int y0=(ty*(int)p->height)/8,y1=((ty+1)*(int)p->height)/8;
            for(int tx=0;tx<8;tx++){
                int x0=((tx*stride)/8)&~3;
                int x1=tx==7?stride:(((tx+1)*stride)/8)&~3;
                int part=ty*8+tx;
                tile_n[part]=0;
                if(x0<x1 && y0<y1 && max_d>0){
                    if(replace){
                        Support a=occupied_box(src,stride,plane_bytes,cur_d,x0,x1,y0,y1,1);
                        Support b=occupied_box(held,stride,plane_bytes,max_d,x0,x1,y0,y1,1);
                        Support s=combine_support(a,b);
                        if(s.x1){tile_runs[part][0]=s;tile_n[part]=1;}
                    }else{
                        tile_n[part]=(uint8_t)changed_tile_3d_runs(
                            src,held,stride,plane_bytes,cur_d,max_d,x0,x1,y0,y1,tile_runs[part]);
                    }
                    if(tile_n[part])active_tiles++;
                }
            }
        }
        int extra_budget=MAX_BOXES-active_tiles;
        uint8_t dn=0;
        for(int part=0;part<64;part++){
            int rn=tile_n[part];
            if(!rn)continue;
            Support *runs=tile_runs[part];
            while(rn>1 && rn-1>extra_budget){
                int best_i=0,best_cost=0x7fffffff;
                for(int r=0;r<rn-1;r++){
                    Support m=combine_support(runs[r],runs[r+1]);
                    int vol_m=(m.x1-m.x0)*(m.y1-m.y0)*(m.z1-m.z0);
                    int vol_a=(runs[r].x1-runs[r].x0)*(runs[r].y1-runs[r].y0)*(runs[r].z1-runs[r].z0);
                    int vol_b=(runs[r+1].x1-runs[r+1].x0)*(runs[r+1].y1-runs[r+1].y0)*(runs[r+1].z1-runs[r+1].z0);
                    int cost=vol_m-(vol_a+vol_b);
                    if(cost<best_cost){best_cost=cost;best_i=r;}
                }
                runs[best_i]=combine_support(runs[best_i],runs[best_i+1]);
                for(int r=best_i+1;r<rn-1;r++)runs[r]=runs[r+1];
                rn--;
            }
            extra_budget-=(rn-1);
            for(int r=0;r<rn;r++){
                Support send=runs[r];
                admit_box_3d(held,src,stride,plane_bytes,cur_d,send);
                delivery[2][dn]=send;
                dirty_boxes[2][dn]=send;
                dn++;
            }
        }
        for(int part=dn;part<64;part++)delivery[2][part]=(Support){0};
        dirty_full[2]=(uint8_t)(replace!=0);
        dirty_counts[2]=dn;
        previous->depth=(uint16_t)cur_d;
        return 64;
    }

    int bytes=(int)p->channels*4;
    int stride=(int)p->width*bytes;
    if(replace){
        dirty_full[plane]=1;dirty_counts[plane]=0;
        __builtin_memcpy(held,src,(size_t)stride*p->height);
        return 0;
    }
    if(empty)__builtin_memset(held,0,(size_t)stride*p->height);
    if(plane==1){
        for(int b=0;b<BEAM_BANDS;b++)beam_change[b]=(Support){0};
        mapped_light=!empty;
    }

    int nx=1,ny=count;
    if(plane==0){nx=4;ny=4;}
    else if(plane==1 || (plane==5 && count==64)){nx=8;ny=8;}

    int cells=0;
    uint8_t dn=0;
    for(int ty=0;ty<ny;ty++){
        int y0=(ty*(int)p->height)/ny,y1=((ty+1)*(int)p->height)/ny;
        for(int tx=0;tx<nx;tx++){
            int x0=((tx*(int)p->width)/nx)*bytes;
            int x1=(((tx+1)*(int)p->width)/nx)*bytes;
            int part=ty*nx+tx;
            Support send={0};
            if(plane==1){
                int ym=y0+8;
                Support q0=changed_tile_2d(src,held,stride,x0,x1,y0,ym,bytes);
                Support q1=changed_tile_2d(src,held,stride,x0,x1,ym,y1,bytes);
                beam_change[2*ty]=combine_support(beam_change[2*ty],q0);
                beam_change[2*ty+1]=combine_support(beam_change[2*ty+1],q1);
                send=combine_support(q0,q1);
            }else{
                send=changed_tile_2d(src,held,stride,x0,x1,y0,y1,bytes);
            }
            delivery[plane][part]=send;
            if(send.x1){
                cells+=(send.x1-send.x0)*(send.y1-send.y0);
                dirty_boxes[plane][dn++]=send;
            }
        }
    }
    dirty_full[plane]=0;
    dirty_counts[plane]=dn;
    if(!cells)return count;

    if(20u*(unsigned)cells>=19u*p->width*p->height){
        Support span={0};
        for(int i=0;i<count;i++)span=combine_support(span,delivery[plane][i]);
        __builtin_memcpy(held,src,(size_t)stride*p->height);
        if((unsigned)(span.x1-span.x0)==p->width && (unsigned)(span.y1-span.y0)==p->height)return 0;
        delivery[plane][0]=span;
        for(int i=1;i<count;i++)delivery[plane][i]=(Support){0};
        return 1;
    }
    for(int i=0;i<count;i++){
        Support send=delivery[plane][i];
        if(send.x1)admit_box_2d(held,src,stride,bytes,send);
    }
    return count;
}

__attribute__((visibility("default"))) FieldBox *ss_plate_box(int plane,unsigned part){
    if((unsigned)plane>5u || part>=(unsigned)deliveries(plane))return 0;
    const typeof(plate.plane[0]) *p=&plate.plane[plane];
    const uint8_t *src=(const uint8_t *)(uintptr_t)p->ptr;
    int bytes=p->channels?(int)p->channels*4:1;
    int stride=(int)p->width*bytes,plane_bytes=stride*(int)p->height;
    Support send=delivery[plane][part];
    if(!send.x1 || send.x1>p->width || send.y1>p->height ||
       send.z1>(plane==2?(unsigned)plate.lens[80]:1u))return 0;
    uint8_t *dst=(uint8_t *)(void *)&g_stage;
    field_box=(FieldBox){(uint32_t)(uintptr_t)dst,send.x0,send.y0,send.z0,
        (uint32_t)(send.x1-send.x0),(uint32_t)(send.y1-send.y0),(uint32_t)(send.z1-send.z0)};
    /* Whole rows of a 2D map already occupy a contiguous span. */
    if(plane!=2 && field_box.w==p->width){
        field_box.ptr=p->ptr+send.y0*(uint32_t)stride;
        return &field_box;
    }
    int n=bytes*(int)field_box.w;
    /* If a logical stack shrinks, clear the former upper layers now.
     * Reopening those layers on a rewind must recover dry addresses. */
    for(unsigned z=send.z0;z<send.z1;z++){
        if(z>=p->depth){
            __builtin_memset(dst,0,(size_t)n*field_box.h*(send.z1-z));
            break;
        }
        const uint8_t *at=src+(size_t)z*(size_t)plane_bytes+send.y0*stride+send.x0*bytes;
        for(int j=send.y0;j<send.y1;j++,at+=stride,dst+=n)__builtin_memcpy(dst,at,(size_t)n);
    }
    return &field_box;
}

/* The optical command owns the dependency footprint. Project strictly the
 * changed supports (previous and present where moved, XOR diffs where
 * lattice-fixed) into up to two disjoint horizontal spans per strip so
 * stationary darkroom and tabletop pixels between active zones stay N3a=0. */
enum { STRIPS=32 };
typedef struct { int left,right; } Span;
typedef struct { Span s[2]; } Strip;
static Strip present[STRIPS];
static int stride_y,full_field,max_projected_y;

static void add_strip_span(Strip *st,int a,int b){
    if(a>=b)return;
    const int gap_merge=16;
    int e0=st->s[0].left>=st->s[0].right;
    int e1=st->s[1].left>=st->s[1].right;
    if(e0){st->s[0]=(Span){a,b};return;}
    if(a<=st->s[0].right+gap_merge && b+gap_merge>=st->s[0].left){
        st->s[0].left=lo(st->s[0].left,a);
        st->s[0].right=hi(st->s[0].right,b);
        if(!e1 && st->s[0].right+gap_merge>=st->s[1].left){
            st->s[0].left=lo(st->s[0].left,st->s[1].left);
            st->s[0].right=hi(st->s[0].right,st->s[1].right);
            st->s[1]=(Span){0,0};
        }
        return;
    }
    if(e1){
        if(a<st->s[0].left){
            st->s[1]=st->s[0];
            st->s[0]=(Span){a,b};
        }else{
            st->s[1]=(Span){a,b};
        }
        return;
    }
    if(a<=st->s[1].right+gap_merge && b+gap_merge>=st->s[1].left){
        st->s[1].left=lo(st->s[1].left,a);
        st->s[1].right=hi(st->s[1].right,b);
        if(st->s[0].right+gap_merge>=st->s[1].left){
            st->s[0].left=lo(st->s[0].left,st->s[1].left);
            st->s[0].right=hi(st->s[0].right,st->s[1].right);
            st->s[1]=(Span){0,0};
        }
        return;
    }
    Span p[3]={st->s[0],st->s[1],{a,b}};
    for(int i=0;i<2;i++)for(int j=i+1;j<3;j++)if(p[j].left<p[i].left){
        Span tmp=p[i];p[i]=p[j];p[j]=tmp;
    }
    int g0=p[1].left-p[0].right,g1=p[2].left-p[1].right;
    if(g0<=g1){
        st->s[0]=(Span){p[0].left,hi(p[0].right,p[1].right)};
        st->s[1]=p[2];
    }else{
        st->s[0]=p[0];
        st->s[1]=(Span){p[1].left,hi(p[1].right,p[2].right)};
    }
}

static void project_box(float x0,float x1,float z0,float z1,float low,float high){
    const float *c=plate.lens;
    if(full_field || x0>x1 || z0>z1 || low>high)return;
    float xMin=1.f,xMax=-1.f,yMin=1.f,yMax=-1.f;
    for(int i=0;i<8;i++){
        float x=(i&1?x1:x0)-c[0],y=(i&2?high:low)-c[1],z=(i&4?z1:z0)-c[2];
        float depth=c[4]*x+c[5]*y+c[6]*z;
        if(!(depth>.03f)){full_field=1;return;}
        float u=(c[8]*x+c[9]*y+c[10]*z)/(depth*c[11]);
        float v=(c[12]*x+c[13]*y+c[14]*z)/(depth*c[15]);
        xMin=ss_fmin(u,xMin);xMax=ss_fmax(u,xMax);
        yMin=ss_fmin(v,yMin);yMax=ss_fmax(v,yMax);
    }
    if(xMax<-1.05f || xMin>1.05f || yMax<-1.05f || yMin>1.05f)return;
    int width=(int)c[3],height=(int)c[7];
    int a=hi(0,ss_ifloor((1+ss_fmax(-1,xMin))*.5f*c[3])-8)&~1;
    int b=lo(width,(ss_ifloor((1+ss_fmin(1,xMax))*.5f*c[3])+10)&~1);
    int bottom=hi(0,ss_ifloor((1+ss_fmax(-1,yMin))*.5f*c[7])-8);
    int top=lo(height,(ss_ifloor((1+ss_fmin(1,yMax))*.5f*c[7])+10)&~1);
    if(a>=b || bottom>=top)return;
    max_projected_y=hi(max_projected_y,top);
    for(int j=bottom/stride_y;j<STRIPS && j*stride_y<top;j++){
        add_strip_span(&present[j],a,b);
    }
}

static int same_shard_box(ShardBox a,ShardBox b){
    const uint32_t *u=(const uint32_t *)(const void *)&a;
    const uint32_t *v=(const uint32_t *)(const void *)&b;
    for(int k=0;k<6;k++)if(u[k]!=v[k])return 0;
    return 1;
}
typedef struct { float x0,x1,z0,z1,y0,y1; int valid; } WorldBox;
static void note_dirty_xz(WorldBox *acc,float x0,float x1,float z0,float z1){
    if(!acc->valid){
        *acc=(WorldBox){x0,x1,z0,z1,0,0,1};
    }else{
        acc->x0=ss_fmin(acc->x0,x0);acc->x1=ss_fmax(acc->x1,x1);
        acc->z0=ss_fmin(acc->z0,z0);acc->z1=ss_fmax(acc->z1,z1);
    }
}

static struct {
    uint32_t cam_words[16];
    uint32_t mat_words[4];
    uint32_t ves_words[15];
    uint32_t surf_words[7];
    uint32_t caust_words[3];
    uint32_t vol_words[17];
    uint32_t film_words[4];
    int kind,wet,had_vessel,shard_count;
    float vessel_box[6];
    float ao_box[4];
    WorldBox caustic_boxes[4];
    WorldBox vol_boxes[4];
    WorldBox film_boxes[4];
    float film_peak;
    ShardBox shard_boxes[SHARDS];
} previous_view;

static int diff_words(uint32_t *dst,const uint32_t *src,unsigned n){
    int diff=0;
    for(unsigned i=0;i<n;i++){
        diff|=(dst[i]!=src[i]);
        dst[i]=src[i];
    }
    return diff;
}

__attribute__((visibility("default"))) int ss_plate_clip(int kind,int reset){
    const float *l=plate.lens;
    int w=(int)l[3],h=(int)l[7];
    stride_y=2*hi(1,(h+2*STRIPS-1)/(2*STRIPS));
    full_field=0;
    max_projected_y=0;
    for(int j=0;j<STRIPS;j++)present[j]=(Strip){{{w,0},{w,0}}};

    if(l[1]<.02f || l[9]!=0 || !(l[15]>0) || !(l[11]>0) || !(l[34]>0) ||
       (l[39]>.5f && !(l[40]>0))){
        full_field=1;
    }

    const uint32_t *lw=(const uint32_t *)(const void *)plate.lens;
    uint32_t cam_w[16],mat_w[4],ves_w[15],surf_w[7],caust_w[3],vol_w[17],film_w[4];
    __builtin_memcpy(cam_w,lw,16*4);
    __builtin_memcpy(mat_w,lw+44,4*4);
    __builtin_memcpy(ves_w,lw+16,12*4);
    __builtin_memcpy(ves_w+12,lw+48,3*4);
    __builtin_memcpy(surf_w,lw+28,4*4);
    surf_w[4]=lw[51];surf_w[5]=lw[81];surf_w[6]=lw[82];
    __builtin_memcpy(caust_w,lw+32,3*4);
    __builtin_memcpy(vol_w,lw+36,8*4);
    vol_w[8]=lw[53];
    __builtin_memcpy(vol_w+9,lw+56,5*4);
    __builtin_memcpy(vol_w+14,lw+76,3*4);
    __builtin_memcpy(film_w,lw+68,4*4);

    int wet=l[71]>0;
    int has_vessel=l[19]>.5f;
    float curr_vessel[6]={0},curr_ao[4]={0};
    if(has_vessel){
        float pad=wet?.16f:.08f;
        float r=ss_fmax(l[20],l[20]+l[21]*(l[23]+l[27]))+l[22]+l[27]+pad;
        float half=(l[23]+l[27])*.5f;
        float vx=l[16]+l[25]*half,vy=l[17]+l[24]*half;
        float rx=ss_abs(l[24])*r+ss_abs(l[25])*half+pad;
        float ry=ss_abs(l[25])*r+ss_abs(l[24])*half+pad;
        float vhigh=ss_abs(vy)+ry;
        float vlow=(kind==1 || wet)?-vhigh:(vy-ry);
        curr_vessel[0]=vx-rx;curr_vessel[1]=vx+rx;
        curr_vessel[2]=l[18]-r;curr_vessel[3]=l[18]+r;
        curr_vessel[4]=vlow;curr_vessel[5]=vhigh;
        float ao_r=l[20]+.56f;
        curr_ao[0]=l[16]-ao_r;curr_ao[1]=l[16]+ao_r;
        curr_ao[2]=l[18]-ao_r;curr_ao[3]=l[18]+ao_r;
    }

    WorldBox curr_caust[4]={{0}};
    if(l[34]>0){
        float pixel=1.f/l[34];
        for(int i=0;i<4;i++){
            Support a=field_support[0][i];
            if(a.x1){
                curr_caust[i]=(WorldBox){
                    l[32]+(a.x0-2)*pixel,l[32]+(a.x1+1)*pixel,
                    l[33]+(a.y0-2)*pixel,l[33]+(a.y1+1)*pixel,
                    0,0,1
                };
            }
        }
    }

    WorldBox curr_vol[4]={{0}};
    if(l[39]>.5f && l[40]>0){
        if(l[39]==2){
            float scale=1.f/l[40],e=4.f*l[59];
            for(int i=0;i<4;i++){
                if(l[88+i]>l[84+i]){
                    curr_vol[i]=(WorldBox){
                        l[36]+l[84+i]*scale-e,l[36]+l[88+i]*scale+e,
                        l[38]+l[100+i]*scale-e,l[38]+l[104+i]*scale+e,
                        l[37]+l[92+i]*scale-e,l[37]+l[96+i]*scale+e,
                        1
                    };
                }
            }
        }else{
            float scale=1.f/l[40],e=4.f*l[59];
            curr_vol[0]=(WorldBox){
                l[36]+l[56]*scale-e,l[36]+l[60]*scale+e,
                l[38]+l[58]*scale-e,l[38]+l[62]*scale+e,
                l[37]+l[57]*scale-e,l[37]+l[61]*scale+e,
                1
            };
        }
    }

    WorldBox curr_film[4]={{0}};
    if(wet){
        float pad2=3.f*l[70];
        for(int i=0;i<4;i++){
            if(field_support[2][i].x1){
                curr_film[i]=(WorldBox){
                    l[108+i]-pad2,l[112+i]+pad2,
                    l[116+i]-pad2,l[120+i]+pad2,
                    0,l[71],1
                };
            }
        }
    }

    int cam_diff=diff_words(previous_view.cam_words,cam_w,16);
    int mat_diff=diff_words(previous_view.mat_words,mat_w,4);
    int ves_diff=diff_words(previous_view.ves_words,ves_w,15) || (has_vessel!=previous_view.had_vessel);
    int surf_diff=diff_words(previous_view.surf_words,surf_w,7);
    int caust_win_diff=diff_words(previous_view.caust_words,caust_w,3);
    int vol_grid_diff=diff_words(previous_view.vol_words,vol_w,17);
    int film_grid_diff=diff_words(previous_view.film_words,film_w,4) || (wet!=previous_view.wet);

    int changed=reset || !mapped_light || kind!=previous_view.kind || cam_diff || mat_diff || full_field;
    int n_shards=(kind>=2 && l[52]>0)?(int)body.count:0;

    if(!changed){
        int p0_dirty=dirty_full[0] || dirty_counts[0]>0;
        int p1_dirty=dirty_full[1] || dirty_counts[1]>0;
        int p2_dirty=kind>=2 && (dirty_full[2] || dirty_counts[2]>0);
        int p3_dirty=kind>=2 && (dirty_full[3] || dirty_counts[3]>0 || n_shards!=previous_view.shard_count);
        int p5_dirty=kind>=2 && (dirty_full[5] || dirty_counts[5]>0);
        WorldBox dirty_xz={0};

        /* 1. Caustics on y = 0 (plus refraction pad when shallow film covers the stone) */
        float caust_high=(kind>=2 && (wet || previous_view.wet))?ss_fmax(l[71],previous_view.film_peak):0.f;
        float caust_pad=1.25f*caust_high;
        if(caust_win_diff || dirty_full[1]){
            for(int i=0;i<4;i++){
                if(previous_view.caustic_boxes[i].valid){
                    WorldBox b=previous_view.caustic_boxes[i];
                    project_box(b.x0-caust_pad,b.x1+caust_pad,b.z0-caust_pad,b.z1+caust_pad,0,caust_high);
                    note_dirty_xz(&dirty_xz,b.x0-caust_pad,b.x1+caust_pad,b.z0-caust_pad,b.z1+caust_pad);
                }
                if(curr_caust[i].valid){
                    WorldBox b=curr_caust[i];
                    project_box(b.x0-caust_pad,b.x1+caust_pad,b.z0-caust_pad,b.z1+caust_pad,0,caust_high);
                    note_dirty_xz(&dirty_xz,b.x0-caust_pad,b.x1+caust_pad,b.z0-caust_pad,b.z1+caust_pad);
                }
            }
        }else if(dirty_counts[1]>0 && l[34]>0){
            float pixel=1.f/l[34];
            for(int i=0;i<dirty_counts[1];i++){
                Support a=dirty_boxes[1][i];
                float x0=l[32]+(a.x0-2)*pixel-caust_pad,x1=l[32]+(a.x1+1)*pixel+caust_pad;
                float z0=l[33]+(a.y0-2)*pixel-caust_pad,z1=l[33]+(a.y1+1)*pixel+caust_pad;
                project_box(x0,x1,z0,z1,0,caust_high);
                note_dirty_xz(&dirty_xz,x0,x1,z0,z1);
            }
        }

        /* 2. 2D Table Film (kind >= 2) */
        if(kind>=2 && (wet || previous_view.wet)){
            float fhigh=ss_fmax(l[71],previous_view.film_peak);
            if(film_grid_diff || dirty_full[5]){
                for(int i=0;i<4;i++){
                    if(previous_view.film_boxes[i].valid){
                        WorldBox b=previous_view.film_boxes[i];
                        project_box(b.x0,b.x1,b.z0,b.z1,0,fhigh);
                        note_dirty_xz(&dirty_xz,b.x0,b.x1,b.z0,b.z1);
                    }
                    if(curr_film[i].valid){
                        WorldBox b=curr_film[i];
                        project_box(b.x0,b.x1,b.z0,b.z1,0,fhigh);
                        note_dirty_xz(&dirty_xz,b.x0,b.x1,b.z0,b.z1);
                    }
                }
            }else if(dirty_counts[5]>0){
                float fc=l[70],fpad=3.f*fc;
                for(int i=0;i<dirty_counts[5];i++){
                    Support a=dirty_boxes[5][i];
                    float x0=l[68]+a.x0*fc-fpad,x1=l[68]+a.x1*fc+fpad;
                    float z0=l[69]+a.y0*fc-fpad,z1=l[69]+a.y1*fc+fpad;
                    project_box(x0,x1,z0,z1,0,fhigh);
                    note_dirty_xz(&dirty_xz,x0,x1,z0,z1);
                }
            }
        }

        /* 3. 3D Free-Water Volume (kind >= 2) */
        if(kind>=2){
            int had_vol=previous_view.vol_boxes[0].valid || previous_view.vol_boxes[1].valid ||
                        previous_view.vol_boxes[2].valid || previous_view.vol_boxes[3].valid;
            if(l[39]>.5f || had_vol){
                if(vol_grid_diff || dirty_full[2] || l[39]==1){
                    for(int i=0;i<4;i++){
                        if(previous_view.vol_boxes[i].valid){
                            WorldBox b=previous_view.vol_boxes[i];
                            project_box(b.x0,b.x1,b.z0,b.z1,b.y0,b.y1);
                            note_dirty_xz(&dirty_xz,b.x0,b.x1,b.z0,b.z1);
                        }
                        if(curr_vol[i].valid){
                            WorldBox b=curr_vol[i];
                            project_box(b.x0,b.x1,b.z0,b.z1,b.y0,b.y1);
                            note_dirty_xz(&dirty_xz,b.x0,b.x1,b.z0,b.z1);
                        }
                    }
                }else if(l[39]==2){
                    if(dirty_counts[2]>0){
                        float cell=l[59],pad3=4.f*cell;
                        for(int i=0;i<dirty_counts[2];i++){
                            Support s=dirty_boxes[2][i];
                            float x0=l[36]+(s.x0+l[76])*cell-pad3,x1=l[36]+(s.x1+l[76])*cell+pad3;
                            float y0=l[37]+(s.y0+l[77])*cell-pad3,y1=l[37]+(s.y1+l[77])*cell+pad3;
                            float z0=l[38]+(s.z0+l[78])*cell-pad3,z1=l[38]+(s.z1+l[78])*cell+pad3;
                            project_box(x0,x1,z0,z1,y0,y1);
                            note_dirty_xz(&dirty_xz,x0,x1,z0,z1);
                        }
                    }
                    if(dirty_xz.valid){
                        for(int i=0;i<4;i++)if(curr_vol[i].valid){
                            WorldBox b=curr_vol[i];
                            float reach=.5f*ss_fmax(0.f,b.y1)+.06f;
                            if(b.x1+reach>=dirty_xz.x0 && b.x0-reach<=dirty_xz.x1 &&
                               b.z1+reach>=dirty_xz.z0 && b.z0-reach<=dirty_xz.z1){
                                project_box(b.x0,b.x1,b.z0,b.z1,b.y0,b.y1);
                            }
                        }
                    }
                }
            }
        }

        /* 4. Shards BVH leaves (kind >= 2) */
        if(kind>=2 && (n_shards>0 || previous_view.shard_count>0)){
            for(int id=n_shards;id<previous_view.shard_count;id++){
                ShardBox s=previous_view.shard_boxes[id];
                project_box(s.low[0]-.01f,s.high[0]+.01f,s.low[2]-.01f,s.high[2]+.01f,
                            s.low[1]-.01f,s.high[1]+.01f);
            }
            for(int id=0;id<n_shards;id++){
                ShardBox s=box[id];
                int moved=(id>=previous_view.shard_count) ||
                          !same_shard_box(s,previous_view.shard_boxes[id]);
                if(moved){
                    if(id<previous_view.shard_count){
                        ShardBox old=previous_view.shard_boxes[id];
                        project_box(old.low[0]-.01f,old.high[0]+.01f,old.low[2]-.01f,old.high[2]+.01f,
                                    old.low[1]-.01f,old.high[1]+.01f);
                    }
                    project_box(s.low[0]-.01f,s.high[0]+.01f,s.low[2]-.01f,s.high[2]+.01f,
                                s.low[1]-.01f,s.high[1]+.01f);
                }else if(dirty_xz.valid){
                    float reach=.08f+ss_fmax(0.f,s.high[1]);
                    if(s.high[0]+reach>=dirty_xz.x0 && s.low[0]-reach<=dirty_xz.x1 &&
                       s.high[2]+reach>=dirty_xz.z0 && s.low[2]-reach<=dirty_xz.z1){
                        project_box(s.low[0]-.01f,s.high[0]+.01f,s.low[2]-.01f,s.high[2]+.01f,
                                    s.low[1]-.01f,s.high[1]+.01f);
                    }
                }
            }
        }

        /* 5. Vessel, Floor Contact AO & Tabletop Reflection */
        if(ves_diff){
            if(previous_view.had_vessel){
                const float *vb=previous_view.vessel_box,*ab=previous_view.ao_box;
                project_box(vb[0],vb[1],vb[2],vb[3],vb[4],vb[5]);
                project_box(ab[0],ab[1],ab[2],ab[3],0,0);
            }
            if(has_vessel){
                project_box(curr_vessel[0],curr_vessel[1],curr_vessel[2],curr_vessel[3],
                            curr_vessel[4],curr_vessel[5]);
                project_box(curr_ao[0],curr_ao[1],curr_ao[2],curr_ao[3],0,0);
            }
            if(kind>=2 && wet){
                for(int i=0;i<4;i++)if(curr_film[i].valid){
                    WorldBox b=curr_film[i];
                    project_box(b.x0,b.x1,b.z0,b.z1,0,b.y1);
                }
            }
        }else if(has_vessel && (p0_dirty || surf_diff || p1_dirty || caust_win_diff ||
                                p2_dirty || vol_grid_diff || p5_dirty || film_grid_diff || p3_dirty)){
            project_box(curr_vessel[0],curr_vessel[1],curr_vessel[2],curr_vessel[3],
                        curr_vessel[4],curr_vessel[5]);
        }
    }

    previous_view.kind=kind;
    previous_view.wet=wet;
    previous_view.had_vessel=has_vessel;
    previous_view.film_peak=wet?l[71]:0.f;
    __builtin_memcpy(previous_view.vessel_box,curr_vessel,sizeof curr_vessel);
    __builtin_memcpy(previous_view.ao_box,curr_ao,sizeof curr_ao);
    __builtin_memcpy(previous_view.caustic_boxes,curr_caust,sizeof curr_caust);
    __builtin_memcpy(previous_view.vol_boxes,curr_vol,sizeof curr_vol);
    __builtin_memcpy(previous_view.film_boxes,curr_film,sizeof curr_film);
    previous_view.shard_count=n_shards;
    if(n_shards>0)__builtin_memcpy(previous_view.shard_boxes,box,(size_t)n_shards*sizeof(ShardBox));

    if(changed || full_field){
        for(int j=0;j<STRIPS;j++)present[j]=(Strip){{{0,w},{w,0}}};
        return h;
    }
    return lo(h,(max_projected_y+2)&~1);
}

/* The staging area was released by the final texture upload. A single
 * vertex submission expands up to 64 disjoint spans (2 per strip) into
 * exact pixel ranges. gl_FragCoord still addresses the full physical sensor. */
__attribute__((visibility("default"))) float *ss_plate_wake(int ox,int oy,int w,int h,int rows){
    float *out=(float *)(void *)&g_stage;
    int width=(int)plate.lens[3],height=(int)plate.lens[7];
    int n=0;
    int slot[2]={0,0},left[2]={0,0},right[2]={0,0},bottom[2]={0,0},top[2]={0,0};
    for(int j=0;j<STRIPS;j++){
        if(j*stride_y>=height)break;
        int y0=j==0?0:hi(0,j*stride_y-oy);
        int y1=(j+1)*stride_y>=height?h:lo(h,(j+1)*stride_y-oy);
        y1=lo(rows,y1);
        if(y1<=y0)continue;
        for(int k=0;k<2;k++){
            Span a=present[j].s[k];
            if(a.left>=a.right){slot[k]=0;continue;}
            int x0=a.left==0?0:hi(0,a.left-ox);
            int x1=a.right==width?w:lo(w,a.right-ox);
            if(x1<=x0){slot[k]=0;continue;}
            if(!slot[k] || x0!=left[k] || x1!=right[k] || top[k]!=y0){
                if(n>=64)break;
                slot[k]=++n;
                bottom[k]=y0;left[k]=x0;right[k]=x1;
            }
            top[k]=y1;
            int idx=slot[k];
            out[4*idx-3]=(float)left[k]*2/w-1;
            out[4*idx-2]=(float)bottom[k]*2/h-1;
            out[4*idx-1]=(float)right[k]*2/w-1;
            out[4*idx]=(float)top[k]*2/h-1;
        }
    }
    out[0]=(float)n;
    return out;
}
