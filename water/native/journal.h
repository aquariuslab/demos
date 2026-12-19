/* The linear memory contains a prefix of resident N2 records followed
 * by the sorted material marks. A new high-water mark moves only the
 * sparse packet table. No cached record address moves, even on a fork. */
extern uint32_t ss_mark_count(void);
extern void *ss_mark_ptr(void);
uint32_t ss_journal_extent;
typedef struct Span {
    uint32_t size, used;
    struct Span *next;
    uint32_t reserved;
} Span;
static Span *available;
static uint32_t live_bytes,mark_peak;
static inline Span *header(const void *data){return (Span *)data-1;}
static inline uint32_t length_of(const void *data){return data?header(data)->used:0;}

static void *retain(const void *data,uint32_t bytes){
    if(!bytes)return 0;
    if(bytes>UINT32_MAX-31)__builtin_trap();
    uint32_t n=(bytes+31u)&~15u;
    Span **at=&available;
    while(*at && (*at)->size<n)at=&(*at)->next;
    Span *p=*at;
    if(p){
        *at=p->next;
        if(p->size-n>=32){
            Span *rest=(Span *)((uint8_t *)p+n);
            rest->size=p->size-n;
            rest->next=*at;
            *at=rest;
            p->size=n;
        }
    }else{
        p=ss_mark_ptr();
        /* The child can be allocated while the parent is at an empty
         * prefix. Leave room for the fullest live path after the move. */
        uint32_t count=ss_mark_count();
        if(mark_peak<count)mark_peak=count;
        uint64_t marks=16ull*count;
        uint64_t need=(uintptr_t)p+(uint64_t)n+16ull*mark_peak;
        if(need>UINT32_MAX)__builtin_trap();
        uint32_t pages=(uint32_t)((need+65535)/65536);
        uint32_t capacity=__builtin_wasm_memory_size(0);
        if(pages>capacity && __builtin_wasm_memory_grow(0,pages-capacity)==(size_t)-1)__builtin_trap();
        if(marks)__builtin_memmove((uint8_t*)p+n,p,(size_t)marks);
        ss_journal_extent+=n;
        p->size=n;
    }
    p->used=bytes;
    live_bytes+=p->size;
    if(data)__builtin_memcpy(p+1,data,bytes);
    return p+1;
}
static void retire(void *data){
    if(!data)return;
    Span *p=header(data);
    live_bytes-=p->size;
    Span **at=&available,*prior=0;
    while(*at && (uintptr_t)*at<(uintptr_t)p){prior=*at;at=&prior->next;}
    if(*at && (uint8_t*)p+p->size==(uint8_t*)*at){
        p->size+=(*at)->size;
        *at=(*at)->next;
    }
    if(prior && (uint8_t*)prior+prior->size==(uint8_t*)p)prior->size+=p->size;
    else {p->next=*at; *at=p;}
}

/* Store exactly the f32 and integer arguments consumed by ss_v12_water.
 * The 18 controller registers retain all 64 bits. A cold replay never
 * factors motion from a rendered image or re-samples an input device. */
typedef struct {
    double pose[18];
    float rigid[8];
    int32_t lane, displacement, visible;
    float rb,rr,h,base,wall,a0,x0,y0,z0,da,dx,dy,dz;
    uint32_t steps;
    float spacing;
    int32_t free_body;
} Recipe;
static Recipe incoming;

/* A trajectory is a signed coordinate from its arrival plus interventions.
 * Consecutive free steps do not extend the visit. The following tables
 * are optional evaluations of that same coordinate. Evicting every slot
 * still leaves the same physical history and the same future. */
enum { STRIDE=8, NEAR=3*STRIDE, FINE=8, COARSE=16, FAR=FINE+COARSE };
typedef struct { double at; uint32_t slab[SS_WORDS]; } Sample;
static Sample near_axis[NEAR],far_axis[FAR],hint_axis[4],n2_scratch,first;

/* Fixed-size static N2 tile-XOR waypoint ring (0 dynamic heap/page growth).
 * Preserves evicted stride-8 waypoints losslessly against first.slab so
 * scrubbing across long pours replays <= 7 steps with restore_abs_err = 0. */
enum {
    N2_RING_WORDS = 3014656,
    N2_META_CAP = 128,
    N2_HDR_WORDS = (SS_TILES + 15) / 16
};
typedef struct { double at, ref_at; uint32_t offset, len; } N2Waypoint;
static N2Waypoint n2_entries[N2_META_CAP];
static uint32_t n2_ring_data[N2_RING_WORDS];
static uint32_t n2_meta_tail, n2_meta_head, n2_write_pos;
static double n2_peak_at;

static void n2_clear(void){
    n2_meta_tail=n2_meta_head=n2_write_pos=0;
    n2_peak_at=0;
    n2_scratch.at=-1;
}
static int n2_has_waypoint(double t){
    for(uint32_t k=n2_meta_tail;k<n2_meta_head;k++){
        if(n2_entries[k%N2_META_CAP].at==t)return 1;
    }
    return 0;
}
static int in_coarse_axis(double t){
    for(unsigned j=0;j<COARSE;j++)if(far_axis[j].at==t)return 1;
    return 0;
}
static const Sample *n2_pick_anchor(double t,double *ref_at_out){
    const Sample *best=&first;
    double best_at=0;
    for(unsigned j=0;j<COARSE;j++){
        const Sample *p=far_axis+j;
        if(p->at>best_at && p->at<t && ((uint64_t)p->at%128ull)==0){
            best=p;best_at=p->at;
        }
    }
    *ref_at_out=best_at;
    return best;
}
static void n2_store_waypoint(double t,const uint32_t *state){
    if(ss_in_child || t<=0 || n2_has_waypoint(t))return;
    double ref_at=0;
    const uint32_t *ref_slab=n2_pick_anchor(t,&ref_at)->slab;
    uint32_t hdr[N2_HDR_WORDS];
    __builtin_memset(hdr,0,sizeof hdr);
    uint8_t *payload=(uint8_t *)(void *)ss_patch;
    uint32_t byte_pos=0;
    for(unsigned tile=0;tile<SS_TILES;tile++){
        unsigned start=tile*SS_TILE;
        unsigned words_in_tile=start+SS_TILE<=SS_WORDS?SS_TILE:(SS_WORDS-start);
        if(words_in_tile==SS_TILE){
            uint8_t dx_buf[256];
            uint16_t masks[16];
            unsigned nz=0;
#if defined(__wasm_simd128__)
            const v128_t zero=wasm_i8x16_splat(0);
            v128_t any=zero;
            const uint8_t *sa=(const uint8_t *)(const void *)(state+start);
            const uint8_t *sb=(const uint8_t *)(const void *)(ref_slab+start);
            for(unsigned g=0;g<16;g++){
                v128_t dx=wasm_v128_xor(wasm_v128_load(sa+g*16),wasm_v128_load(sb+g*16));
                any=wasm_v128_or(any,dx);
                wasm_v128_store(dx_buf+g*16,dx);
                uint16_t m=(uint16_t)wasm_i8x16_bitmask(wasm_i8x16_ne(dx,zero));
                masks[g]=m;
                nz+=(unsigned)__builtin_popcount(m);
            }
            if(!wasm_v128_any_true(any))continue;
#else
            const uint8_t *sa=(const uint8_t *)(const void *)(state+start);
            const uint8_t *sb=(const uint8_t *)(const void *)(ref_slab+start);
            for(unsigned g=0;g<16;g++){
                uint16_t m=0;
                for(unsigned b=0;b<16;b++){
                    uint8_t d=sa[g*16+b]^sb[g*16+b];
                    dx_buf[g*16+b]=d;
                    if(d){m|=(uint16_t)(1u<<b);nz++;}
                }
                masks[g]=m;
            }
            if(!nz)continue;
#endif
            if(32u+nz<256u){
                hdr[tile/16]|=1u<<((tile%16)*2);
                __builtin_memcpy(payload+byte_pos,masks,32);
                byte_pos+=32;
                for(unsigned g=0;g<16;g++){
                    uint32_t m=masks[g];
                    const uint8_t *chunk=dx_buf+g*16;
                    while(m){
                        payload[byte_pos++]=chunk[__builtin_ctz(m)];
                        m&=m-1;
                    }
                }
            }else{
                hdr[tile/16]|=2u<<((tile%16)*2);
                __builtin_memcpy(payload+byte_pos,dx_buf,256);
                byte_pos+=256;
            }
        }else{
            unsigned diff=0;
            for(unsigned j=0;j<words_in_tile;j++)diff|=state[start+j]^ref_slab[start+j];
            if(!diff)continue;
            hdr[tile/16]|=2u<<((tile%16)*2);
            for(unsigned j=0;j<words_in_tile;j++){
                uint32_t w=state[start+j]^ref_slab[start+j];
                __builtin_memcpy(payload+byte_pos,&w,4);
                byte_pos+=4;
            }
        }
    }
    while(byte_pos&3u)payload[byte_pos++]=0;
    uint32_t payload_words=byte_pos>>2;
    uint32_t total_len=N2_HDR_WORDS+payload_words;
    if(total_len>N2_RING_WORDS)return;
    if(n2_write_pos+total_len>N2_RING_WORDS){
        while(n2_meta_tail<n2_meta_head && n2_entries[n2_meta_tail%N2_META_CAP].offset>=n2_write_pos)
            n2_meta_tail++;
        n2_write_pos=0;
    }
    while(n2_meta_tail<n2_meta_head &&
          (n2_meta_head-n2_meta_tail>=N2_META_CAP ||
           (n2_entries[n2_meta_tail%N2_META_CAP].offset<n2_write_pos+total_len &&
            n2_entries[n2_meta_tail%N2_META_CAP].offset+n2_entries[n2_meta_tail%N2_META_CAP].len>n2_write_pos))){
        n2_meta_tail++;
    }
    __builtin_memcpy(n2_ring_data+n2_write_pos,hdr,N2_HDR_WORDS*4);
    if(payload_words)__builtin_memcpy(n2_ring_data+n2_write_pos+N2_HDR_WORDS,payload,(size_t)payload_words*4);
    n2_entries[n2_meta_head%N2_META_CAP]=(N2Waypoint){t,ref_at,n2_write_pos,total_len};
    n2_meta_head++;
    n2_write_pos+=total_len;
}
// The signed standing wave uses only these admitted mode operands.
// No glass, control, heat or other parcel column is kept for a reset.
static struct {
    float x[SS_PARCELS],y[SS_PARCELS],vy[SS_PARCELS];
} arrival;
// Only physical steps without a material involution use a near slot.
// Date gaps can be arbitrarily long. A calendar modulus would evict a
// useful ordinate for every gap of 24 non-stride dates.
static Sample *recent(double t){
    Sample *oldest=near_axis;
    for(unsigned i=0;i<NEAR;i++){
        Sample *p=near_axis+i;
        if(p->at==t)return p;
        if(p->at<oldest->at)oldest=p;
    }
    // A fine slot without a stride endpoint can extend the active run.
    // Leave all established waypoints and future hints at their addresses.
    for(unsigned i=COARSE;i<FAR;i++){
        Sample *p=far_axis+i;
        if(p->at==t)return p;
        if(p->at<oldest->at && (p->at<0 || (uint64_t)p->at%STRIDE))oldest=p;
    }
    return oldest;
}
static void store_sample(Sample *dst,double t,const uint32_t *state){
#if defined(__wasm_simd128__)
    /* N2 sparse tile write: skip unchanged 64-word tiles to cut memory write traffic */
    unsigned w=0;
    for(;w+4u<=SS_WORDS;w+=4u){
        v128_t s=wasm_v128_load(state+w);
        v128_t d=wasm_v128_load(dst->slab+w);
        if(wasm_v128_any_true(wasm_v128_xor(s,d)))wasm_v128_store(dst->slab+w,s);
    }
    for(;w<SS_WORDS;w++)if(dst->slab[w]!=state[w])dst->slab[w]=state[w];
#else
    __builtin_memcpy(dst->slab,state,4*SS_WORDS);
#endif
    dst->at=t;
}
/* Nested dyadic evaluations cover the visit all the way to its arrival.
 * When the extent doubles, the even endpoints are already present.
 * Replace an odd endpoint only when a new coarse sample needs its slot.
 * A scratch ring retains the intervening endpoints from a cold crossing.
 * It cannot evict any of the long intervals or a live near observation. */
static void fine(double t){
    Sample *p=far_axis+COARSE+((uint64_t)t/STRIDE)%FINE;
    if(p->at==t)return;
    // A newly needed waypoint displaces the oldest ordinary date,
    // which can be different from the one borrowing its slot.
    if(!ss_in_child && p->at>=0 && (uint64_t)p->at%STRIDE){
        Sample *out=recent(t);
        if(out!=p)store_sample(out,p->at,p->slab);
    }else if(p->at>0 && (uint64_t)p->at%STRIDE==0 && !in_coarse_axis(p->at)){
        n2_store_waypoint(p->at,p->slab);
    }
    store_sample(p,t,ss_previous);
}
static void checkpoint(double t){
    uint64_t grain=STRIDE;
    while(t>COARSE*grain)grain*=2;
    if((uint64_t)t%grain){fine(t);return;}
    for(unsigned j=0;j<COARSE;j++){
        Sample *p=far_axis+j;
        if(p->at<0 || (p->at<t && (uint64_t)p->at%grain)){
            if(p->at>0)n2_store_waypoint(p->at,p->slab);
            store_sample(p,t,ss_previous);
            return;
        }
    }
    /* A fork can inherit a partial coarse grid from a longer visit. */
    fine(t);
}
// A branch cut may clear the coarse suffix. Refill its dyadic grid
// on the first cold crossing, without displacing any later anchor.
SS_EXPORT void ss_visit_waypoint(double t){
    if(!ss_in_child)__builtin_trap();
    if((uint64_t)t%STRIDE==0)checkpoint(t);
}
static Sample *locate(double t){
    if(t<0)return 0;
    if(!t)return &first;
    if(n2_scratch.at==t)return &n2_scratch;
    for(unsigned i=0;i<NEAR;i++)if(near_axis[i].at==t)return near_axis+i;
    unsigned start=(uint64_t)t%STRIDE ? COARSE : 0;
    for(unsigned i=start;i<FAR;i++)if(far_axis[i].at==t)return far_axis+i;
    return 0;
}
SS_EXPORT unsigned ss_visit_window(void){return NEAR;}
SS_EXPORT unsigned ss_visit_stride(void){return STRIDE;}
SS_EXPORT uint32_t ss_visit_bytes(void){
    return live_bytes+sizeof(near_axis)+sizeof(far_axis)+sizeof(first)+sizeof(arrival)+sizeof(incoming);
}
SS_EXPORT void ss_visit_cut(double t){
    for(unsigned j=0;j<NEAR;j++)if(near_axis[j].at>t)near_axis[j].at=-1;
    for(unsigned j=0;j<FAR;j++)if(t<0 || far_axis[j].at>t)far_axis[j].at=-1;
    if(t<0 || n2_scratch.at>t)n2_scratch.at=-1;
    if(t<0){
        for(unsigned j=0;j<4;j++)hint_axis[j].at=-1;
        n2_clear();
    }else{
        for(uint32_t k=n2_meta_tail;k<n2_meta_head;k++){
            if(n2_entries[k%N2_META_CAP].at>t)n2_entries[k%N2_META_CAP].at=-1;
        }
        while(n2_meta_head>n2_meta_tail && n2_entries[(n2_meta_head-1)%N2_META_CAP].at<0)
            n2_meta_head--;
        if(n2_peak_at>t)n2_peak_at=t;
    }
}
SS_EXPORT void ss_visit_sync(void){__builtin_memcpy(ss_previous,ss_current,4*SS_WORDS);}
static void reset_paths(void);
SS_EXPORT void ss_visit_start(void){
    reset_paths();
    ss_visit_cut(-1);
    ss_visit_sync();
    const SSColumns *a=ss_columns();
    __builtin_memcpy(arrival.x,a->x,sizeof arrival.x);
    __builtin_memcpy(arrival.y,a->y,sizeof arrival.y);
    __builtin_memcpy(arrival.vy,a->vy,sizeof arrival.vy);
}
static inline uint32_t phase_word(float x){
    uint32_t w;
    __builtin_memcpy(&w,&x,4);
    return w;
}
// A signed change of standing-wave phase. For each component the
// rounded endpoint words are operands. Swapping the two endpoints
// cancels the update on the current field, including a perturbed bit.
SS_EXPORT void ss_visit_slosh(double base,double height,double omega,
        double c0,double s0,double c1,double s1,int active){
    uint32_t *now=ss_current,*prior=ss_previous;
    for(unsigned i=0;i<SS_PARCELS;i++){
        const double y=arrival.y[i];
        const double h=(y-base)/height;
        const double amp=.088*(double)arrival.x[i]*h;
        const double v=amp*omega;
        const uint32_t dy=phase_word((active&1)?(float)(y+amp*c0):arrival.y[i]) ^
                          phase_word((active&2)?(float)(y+amp*c1):arrival.y[i]);
        const uint32_t dv=phase_word((active&1)?(float)(v*s0):arrival.vy[i]) ^
                          phase_word((active&2)?(float)(v*s1):arrival.vy[i]);
        now[SS_PARCELS+i]^=dy;
        prior[SS_PARCELS+i]^=dy;
        now[4*SS_PARCELS+i]^=dv;
        prior[4*SS_PARCELS+i]^=dv;
    }
}
SS_EXPORT void ss_visit_signed_pose(void){
    __builtin_memcpy(ss_previous+SS_WORDS-36,ss_current+SS_WORDS-36,36*4);
}
SS_EXPORT void ss_visit_begin(void){n2_clear();store_sample(&first,0,ss_previous);}
SS_EXPORT void ss_visit_load(void){__builtin_memcpy(ss_current,ss_previous,4*SS_WORDS);}
SS_EXPORT int ss_visit_join(void){
    for(unsigned i=0;i<SS_WORDS;i++)if(ss_previous[i]!=first.slab[i])return 0;
    return 1;
}
SS_EXPORT void ss_visit_advance(double t){
    if(t>n2_peak_at)n2_peak_at=t;
    ss_visit_sync();
    if((uint64_t)t%STRIDE==0)checkpoint(t);
    else store_sample(recent(t),t,ss_previous);
}
SS_EXPORT uint32_t *ss_visit_at(double t){
    Sample *p=locate(t);
    return p?p->slab:0;
}
SS_EXPORT double ss_visit_floor(double t){
    double best=0;
    for(unsigned i=0;i<FAR;i++)if(far_axis[i].at>best && far_axis[i].at<=t)best=far_axis[i].at;
    for(unsigned i=0;i<NEAR;i++)if(near_axis[i].at>best && near_axis[i].at<=t)best=near_axis[i].at;
    return best;
}
SS_EXPORT double ss_visit_n2_floor(double index){
    if(!ss_in_child || !(n2_peak_at>2.0*(double)(COARSE*STRIDE)))return 0;
    double base=ss_visit_floor(index);
    const N2Waypoint *best=0;
    const Sample *best_ref=0;
    for(uint32_t k=n2_meta_tail;k<n2_meta_head;k++){
        const N2Waypoint *wp=&n2_entries[k%N2_META_CAP];
        if(wp->at>base && wp->at<=index){
            const Sample *ref=wp->ref_at>0?locate(wp->ref_at):&first;
            if(!ref)continue;
            if(!best || wp->at>best->at){best=wp;best_ref=ref;}
        }
    }
    if(!best)return 0;
    const uint32_t *hdr=n2_ring_data+best->offset;
    const uint8_t *payload=(const uint8_t *)(const void *)(hdr+N2_HDR_WORDS);
    uint32_t byte_pos=0;
    __builtin_memcpy(ss_previous,best_ref->slab,4*SS_WORDS);
    for(unsigned tile=0;tile<SS_TILES;tile++){
        unsigned code=(hdr[tile/16]>>((tile%16)*2))&3u;
        if(!code)continue;
        unsigned start=tile*SS_TILE;
        unsigned words_in_tile=start+SS_TILE<=SS_WORDS?SS_TILE:(SS_WORDS-start);
        uint8_t *dst=(uint8_t *)(void *)(ss_previous+start);
        if(code==1u){
            uint16_t masks[16];
            __builtin_memcpy(masks,payload+byte_pos,32);
            byte_pos+=32;
            for(unsigned g=0;g<16;g++){
                uint32_t m=masks[g];
                uint8_t *chunk=dst+g*16;
                while(m){
                    chunk[__builtin_ctz(m)]^=payload[byte_pos++];
                    m&=m-1;
                }
            }
        }else{
            unsigned nb=words_in_tile*4;
            for(unsigned b=0;b<nb;b++)dst[b]^=payload[byte_pos+b];
            byte_pos+=nb;
        }
    }
    __builtin_memcpy(n2_scratch.slab,ss_previous,4*SS_WORDS);
    n2_scratch.at=best->at;
    ss_visit_load();
    return best->at;
}
SS_EXPORT void ss_visit_refill(double t,double focus){
    if(!ss_in_child)__builtin_trap();
    if((uint64_t)t%STRIDE==0){fine(t);return;}
    // A child approaches a missing date from its predecessor. Keep
    // both sides of the turn. Replacing the oldest sample here evicts
    // the very neighbour that this child just made available for undo.
    // Measure every eviction from the requested turn, never from a
    // moving intermediate date. The last samples of a long gap must
    // not evict the first samples from the same window.
    if(!(focus>=t))focus=t;
    Sample *away=near_axis;
    for(unsigned j=0;j<NEAR;j++){
        Sample *p=near_axis+j;
        if(p->at==t)return;
        if(p->at<0){away=p;break;}
        const double d=focus-p->at,old=focus-away->at;
        // Keep the preceding window first. Break ties elsewhere by
        // distance, retaining the nearest points on the return side.
        const int keep=d>=0 && d<NEAR, other=old>=0 && old<NEAR;
        if(keep<other || (keep==other && __builtin_fabs(d)>__builtin_fabs(old)))away=p;
    }
    store_sample(away,t,ss_previous);
}
SS_EXPORT int ss_visit_restore(double t){
    Sample *p=locate(t);
    if(!p)return 0;
    __builtin_memcpy(ss_previous,p->slab,4*SS_WORDS);
    ss_visit_load();
    return 1;
}
/* Detect inputs at the solver entrance. A new pose or grip has a small
 * exact call descriptor. Direct writes to material need the complete N2
 * residual for the edge. Ordinary free motion has no input at all. */
SS_EXPORT int ss_visit_input_kind(void){
    const uint32_t *a=ss_current,*b=ss_previous;
    unsigned base=SS_WORDS-36-SS_GLASS_WORDS, change=0;
    for(unsigned i=0;i<base;i++)change|=a[i]^b[i];
    for(unsigned i=base+8;i<SS_WORDS-36;i++)change|=a[i]^b[i];
    if(change)return 2;
    for(unsigned i=0;i<8;i++)change|=a[base+i]^b[base+i];
    for(unsigned i=SS_WORDS-36;i<SS_WORDS;i++)change|=a[i]^b[i];
    return !!change;
}
SS_EXPORT void *ss_visit_exception(void){
    uint32_t words=ss_n2_commit();
    // Most packet edits change only the ordered mark table. An empty
    // N2 bitmap carries no physical information.
    return words==SS_BITMAP ? 0 : retain(ss_patch,words*4);
}
SS_EXPORT void *ss_visit_steer(int lane,int dx){
    incoming.lane=lane;incoming.displacement=dx;
    __builtin_memcpy(incoming.pose,ss_current+SS_WORDS-36,sizeof incoming.pose);
    return retain(&incoming,sizeof incoming);
}
SS_EXPORT void *ss_visit_events(unsigned n){
    return n<=UINT32_MAX/4?retain(0,n*4):0;
}
SS_EXPORT int ss_visit_apply(const uint32_t *p){
    if(!ss_in_child || !apply_overlay(p,length_of(p)/4))return 0;
    ss_visit_load();
    return 1;
}
SS_EXPORT uint32_t ss_visit_size(void *p){return length_of(p);}
SS_EXPORT void ss_visit_release(void *p){retire(p);}

#include "paths.h"
