/* Equal hard rods in periodic 1-D channels. Distance is integer, collision
 * time is rational. No particle array, contact slots or external history.
 *
 * Diameter 256, natural gap 1024, speeds +/-1024 per half step. A packet's
 * comoving offset is a bounded discrete gradient on its parity class, plus
 * independent local displacements. |offset| <= 254. Subtract 256*i from
 * the physical centre of rod i: in this free coordinate equal-mass impacts
 * are crossings. Opposite packets one gap apart cross exactly once during
 * this layer, at (1024 + phase(right) - phase(left))/2048. The closest
 * other opposing packet is at least 3*1024-508 away, greater than 2048.
 * Thus the crossed pair are still neighbors and the next layer is shifted
 * one bond. The free paths determine the entire schedule and its inverse.
 */
#include <stdint.h>
#define PORT __attribute__((visibility("default")))
#define LANES 2048u
#define SITES UINT64_C(488281250000000)
#define PITCH 1280
#define GAP 1024
#define D12 12
_Static_assert(LANES*SITES == UINT64_C(1000000000000000000), "channel population");
_Static_assert((SITES & 1)==0, "opposite beams");
/* One steering actuator per lane, separate from material disturbances. The high 49 bits of an
 * origin, signed displacement and sheet together need more than 64 bits.
 * Preserve all three in the same contiguous reversible overlay. */
#ifdef SS_WATER
#include "live.h"
#define actuator (ss_columns()->actuator)
#else
static struct { uint64_t word[LANES]; uint32_t sheet[LANES]; } actuator;
#endif
#define edits actuator.word
_Static_assert(sizeof actuator==LANES*12, "actuator layout");
/* A second discrete difference across the transverse sheets makes the
 * sum over a whole block of channels exact at its two exposed faces.
 * P in [0,95] gives |phase| <= 190+63, within the same collision proof.
 * Each sheet has its own positions and hit times. Sheet zero retains
 * its original port, and every other sheet is also addressable. Products of population and gap are
 * deliberately not formed in a 64-bit register. */
static uint32_t sheets = 1;
static uint64_t sites = SITES;
PORT uint32_t ss_rod_sheets(void){ return sheets; }
PORT void ss_rod_scale(uint32_t tier){
    sheets=tier==3 ? 1000000u : tier==2 ? 1000u : 1u;
    sites=tier==0 ? SITES/1000 : SITES;
}
enum { HALVES=8, PARTS=16 };
/* A sheet is a contiguous slice in the same bottom-to-top material
 * order used by the probe. For W sheets per half, the centre of sheet s
 * relative to the centre of its half is (2*(s%W)+1-W)/W, in half
 * radii. Keep the numerator of this first moment of the perturbation.
 * The background keeps the two measured half means. No material label
 * is inferred from this projection, even when all moments cancel. */
enum { PARCELS=HALVES/2 };
typedef struct { int64_t half[HALVES], lever[PARCELS]; } Drive;
#if defined(SS_WATER)
/* Two observation coordinates. Enter and leave by switching the live
 * coordinate, with no copy out of the parent and no copy back. */
static Drive readings[2][LANES];
#define drive readings[!!ss_in_child]
#else
static Drive drive[LANES];
#endif
static int64_t receipts[D12];
static uint64_t head;
PORT uint64_t *ss_rod_edits_ptr(void) { return edits; }
PORT int64_t *ss_rod_receipts_ptr(void) { return receipts; }
PORT uint64_t ss_rod_sites(void){return sites;}
PORT uint64_t ss_rod_head(void){return head;}

static inline uint64_t add(uint64_t a,uint64_t b,uint64_t n){return a+b>=n?a+b-n:a+b;}
static inline uint64_t sub(uint64_t a,uint64_t b,uint64_t n){return a<b?a+n-b:a-b;}
static inline int64_t face(uint32_t lane,uint32_t sheet,uint64_t i){
    i ^= UINT64_C(0xd1b54a32d192ed03)*sheet;
    uint64_t x=(i ^ (UINT64_C(0x9e3779b97f4a7c15)*(lane+1u)));
    x=(x^(x>>30))*UINT64_C(0xbf58476d1ce4e5b9);
    x=(x^(x>>27))*UINT64_C(0x94d049bb133111eb);
    return (int64_t)((x^(x>>31))%96);
}
static inline int64_t endpoint(uint32_t lane,uint32_t sheet,uint64_t i){
    return face(lane,sheet+1,i)-face(lane,sheet,i);
}
static inline int32_t delta(uint64_t e){return (int32_t)((e&255u)^128u)-128;}
/* The freestanding module has no allocator. The host extends the free
 * pages only at a new contact, before exposing the new length. Keep one
 * sorted 16-byte word per displaced packet, independent of population.
 * An explicit packet takes precedence if the steering port coincides. */
typedef struct { uint64_t word; uint32_t sheet,lane; } Mark;
_Static_assert(sizeof(Mark)==16,"mark ABI");
extern unsigned char __heap_base;
#if defined(SS_WATER)
extern uint32_t ss_journal_extent;
static Mark *child_marks;
static uint32_t child_capacity;
#define marks (ss_in_child?child_marks:(Mark *)(void *)((uintptr_t)&__heap_base+ss_journal_extent))
#else
#define marks ((Mark *)(void *)&__heap_base)
#endif
#define SHEET_BITS 20
#define POINT_END (1u<<SHEET_BITS)
#define SHEET_MASK (POINT_END-1)
static uint32_t count;
/* L1d-resident O(1) N3a VACUUM bitsets for marks, strips, and actuators */
#if defined(SS_WATER)
static uint64_t lane_mark_mask[2][LANES/64];
static uint64_t lane_strip_mask[2][LANES/64];
static inline unsigned mask_ctx(void){return !!ss_in_child;}
#else
static uint64_t lane_mark_mask[1][LANES/64];
static uint64_t lane_strip_mask[1][LANES/64];
static inline unsigned mask_ctx(void){return 0u;}
#endif
_Static_assert(sizeof(lane_mark_mask[0])==256,"L1d lane mark mask");

static inline void rebuild_lane_masks_for(unsigned ctx,const Mark *src,uint32_t n){
    (void)ctx;(void)src;(void)n;
}
static inline void rebuild_lane_masks(void){
    rebuild_lane_masks_for(mask_ctx(),marks,count);
}
static inline int lane_has_marks(uint32_t lane){
    (void)lane;
    return count!=0;
}
static inline int lane_has_strips(uint32_t lane){
    (void)lane;
    return count!=0;
}
static inline int lane_has_actuator(uint32_t lane){
    return edits[lane]!=0;
}
static inline int any_actuator_active(void){
    uint64_t any=0;
    for(unsigned i=0;i<LANES;i+=4)any|=edits[i]|edits[i+1]|edits[i+2]|edits[i+3];
    return any!=0;
}

/* The material ordering runs from the bottom of each parcel to the top.
 * Keep two equal halves in that ordering. With multiple sheets all eight
 * divisions coincide with sheet faces. At one sheet split the longitudinal
 * ring at the union of 12 sector faces and 8 material faces. In units of
 * 1/24 turn each quarter has cuts 0,2,3,4,6. No leaf array or second clock. */
typedef struct {
    Drive point;
    int64_t lever[PARCELS];
    int32_t gain[HALVES];
    uint32_t first;
} LaneCut;
static inline int has_wave(const LaneCut *l){
    int32_t any=0;
    for(unsigned i=0;i<HALVES;i++)any|=l->gain[i];
    if(any)return 1;
    /* Opposite displacements can cancel even within a half. */
    for(unsigned i=0;i<PARCELS;i++)if(l->lever[i])return 1;
    return 0;
}
static inline unsigned region(unsigned sheet){
    return sheets==1 ? 0 : ((sheet+1)*HALVES-1)/sheets;
}
static inline int arm(unsigned sheet,unsigned g){
    return sheets==1 ? 0 : 2*(int)sheet+1-(int)(sheets*g/HALVES+sheets*(g+1)/HALVES);
}
static inline void lift(Drive *d,unsigned lane,unsigned c,unsigned parcel,int64_t q){
    d->lever[parcel]+=((c+lane)&1)?q:-q;
}
static inline unsigned parts(void){return sheets==1 ? PARTS : D12;}
static inline unsigned groups(void){return sheets==1 ? 1 : HALVES;}
static inline unsigned sector(unsigned part){
    return sheets==1 ? 3*(part>>2)+((part&3)!=0)+((part&3)==3) : part;
}
static inline unsigned owner(unsigned group,unsigned part){
    return sheets==1 ? part/2 : group;
}
static inline uint64_t cut_at(uint64_t period,unsigned part){
    if(sheets!=1)return period*part/D12;
    unsigned x=6*(part>>2)+(part&3)+((part&3)!=0);
    return period*x/24;
}
static inline unsigned part_at(uint64_t period,uint64_t x){
    if(sheets!=1)return (unsigned)(((x+1)*D12-1)/period);
    unsigned q=(unsigned)(((x+1)*24-1)/period);
    return 4*(q/6)+(q%6>=2)+(q%6>=3)+(q%6>=4);
}
static inline void deposit(int64_t *impulse,int64_t *sectors,unsigned lane,
                           unsigned group,unsigned part,int64_t amount){
    unsigned c=sector(part);
    sectors[c]+=amount;
    impulse[owner(group,part)]+=((c+lane)&1)?amount:-amount;
}
/* Store a sparse change of the observation at a crossing, never an
 * intermediate physical state. Each bucket names the transition INTO
 * a date relative to at. Two neighbouring sectors receive opposite
 * changes. Any event outside this scratch space shortens the certified
 * interval at its own boundary. Material state is never discarded. */
enum { RADIUS=256, CAPACITY=2048 };
_Static_assert(LANES*PARTS*HALVES<=UINT32_MAX,"crossing address");
_Static_assert(SITES/2000/D12>2*RADIUS,"one frontier per beam in both directions");
typedef struct {
    int64_t amount[CAPACITY], torque[CAPACITY];
    uint32_t address[CAPACITY];
    uint16_t next[CAPACITY],bucket[2*RADIUS];
    int32_t cursor;
    uint16_t used,waves;
} Crossings;
typedef struct {
    Crossings changes;
    LaneCut lane[LANES];
    int64_t sector[D12];
    uint64_t n,at,earlier,later;
    uint32_t rows;
} ContactCut;
#if defined(SS_WATER)
static ContactCut windows[2];
static inline ContactCut *active_cut(void){return &windows[!!ss_in_child];}
#else
static ContactCut standalone;
static inline ContactCut *active_cut(void){return &standalone;}
#endif
#if defined(SS_WATER)
static struct {
    uint32_t count,sheets;
    uint64_t head,sites;
    int64_t receipts[D12];
} saved_rods;
void ss_enter_rods(void *work,uint32_t capacity,uint32_t active){
    child_marks=work;child_capacity=capacity;
    saved_rods.count=count;saved_rods.sheets=sheets;
    saved_rods.sites=sites;saved_rods.head=head;
    __builtin_memcpy(saved_rods.receipts,receipts,sizeof receipts);
    count=active;
    rebuild_lane_masks_for(1u,child_marks,active);
}
void ss_leave_rods(void){
    count=saved_rods.count;sheets=saved_rods.sheets;
    sites=saved_rods.sites;head=saved_rods.head;
    __builtin_memcpy(receipts,saved_rods.receipts,sizeof receipts);
}
#endif
PORT uint32_t ss_mark_count(void){return count;}
PORT void *ss_mark_ptr(void){return marks;}
static int resize_marks(uint32_t len){
#if defined(SS_WATER)
    if(ss_in_child && len>child_capacity)return 0;
#endif
    if((uint64_t)(uintptr_t)marks+16ull*len>65536ull*__builtin_wasm_memory_size(0))return 0;
    count=len;
    return 1;
}
PORT int ss_mark_load(uint32_t len){
    if(!resize_marks(len))return 0;
    rebuild_lane_masks();
    active_cut()->n=0;
    return 1;
}
static inline uint32_t lower(uint32_t lane,uint32_t sheet,uint64_t packet){
    uint32_t l=0,h=count;
    while(l<h){
        uint32_t mid=l+(h-l)/2;
        const Mark *a=marks+mid;
        if(a->lane<lane || (a->lane==lane && (a->sheet<sheet ||
            (a->sheet==sheet && (a->word>>8)<packet))))l=mid+1;
        else h=mid;
    }
    return l;
}
static inline int matches(uint32_t j,uint32_t lane,uint32_t sheet,uint64_t packet){
    return j<count && marks[j].lane==lane && marks[j].sheet==sheet && (marks[j].word>>8)==packet;
}
/* A packet strip stores one sign and a power of two. Its head origin
 * descends by two at each rank. The high bits of the sheet key are free
 * because the largest physical sheet has index 999999. Zero power keeps
 * the original point ABI. A zero point on a strip is explicit (0x80).
 * Strip heads do not wrap at creation. The material itself travels on
 * the periodic ring, including through the seam and signed time. */
/* SHEET_BITS / POINT_END / SHEET_MASK defined above for L1d lane masks. */
/* A stroke can recursively scatter equal and opposite sub-strokes.
 * F(0)=[d], F(k+1)=[F(k),-F(k)]. The low six bits above the sheet
 * select the total run length. The next six select how many further
 * recursive splits follow the first pair. Old alternating strips have
 * exactly the same encoding and propagation as before.
 *
 * Descending a right child reverses the sign. Count right turns in the
 * rank with one popcount. A contiguous aperture has no contribution
 * from whole pairs, only its two possible exposed ends. */
static inline uint32_t order_of(uint32_t key){return (key>>SHEET_BITS)&63;}
/* Tags 0..46 retain their original longitudinal meaning. Tags 47..63
 * carry a fully split row across 2..131072 successive sheets. Only
 * the perturbation is repeated. Every sheet retains its own face
 * difference and collision phase. Clip exactly to the requested prefix. */
static inline uint32_t width_of(uint32_t key){
    uint32_t tag=key>>26;
    return tag<47 ? 1u : 1u<<(tag-46);
}
static inline int extent(uint32_t key,uint32_t end){
    uint32_t start=key&SHEET_MASK,width=width_of(key);
    return end<=start ? 0 : (int)(end-start<width?end-start:width);
}
static inline uint32_t tree_depth(uint32_t key){
    uint32_t tag=key>>26;
    return tag<47?tag+1:order_of(key);
}
static inline int leaf(Mark a,uint64_t rank){
    uint32_t depth=tree_depth(a.sheet);
    uint64_t mask=(UINT64_C(1)<<depth)-1;
    int d=delta(a.word);
    return (__builtin_popcountll(rank&mask)&1)?-d:d;
}
static inline uint64_t tail(uint64_t head,uint32_t power){
    return head-2*((1ull<<power)-1);
}
static inline int point(uint64_t word){return (word&255u)==128u ? 0 : delta(word);}
static inline int local_strip(uint32_t lane,uint32_t sheet,uint64_t p){
    if(!lane_has_strips(lane))return 0;
    for(uint32_t j=lower(lane,POINT_END,0);j<count && marks[j].lane==lane;j++){
        Mark a=marks[j]; uint64_t h=a.word>>8;
        if(sheet-(a.sheet&SHEET_MASK)<width_of(a.sheet) && h>=p && !((p^h)&1) &&
           p>=tail(h,order_of(a.sheet)))
            return leaf(a,(h-p)>>1);
    }
    return 0;
}
PORT int ss_mark_raw(uint32_t lane,uint32_t sheet,uint64_t p){
    if(lane>=LANES || !lane_has_marks(lane))return 0;
    uint32_t j=lower(lane,sheet,p);
    return matches(j,lane,sheet,p) ? (int)(marks[j].word&255) : 0;
}
PORT int ss_mark_parent(uint32_t lane,uint32_t sheet,uint64_t p){
    return local_strip(lane,sheet,p);
}
PORT int ss_mark_dx(uint32_t lane,uint32_t sheet,uint64_t p){
    int raw=ss_mark_raw(lane,sheet,p);
    return raw ? point(raw) : local_strip(lane,sheet,p);
}
static inline int covered(uint32_t lane,uint32_t sheet,uint64_t p){
    return ss_mark_raw(lane,sheet,p) || local_strip(lane,sheet,p);
}
// Sum on [0,b) in packet-origin space. Lower ranks start at the
// large end. The first unpaired rank is the entire remainder.
static inline int prefix(Mark a,uint64_t b){
    uint64_t h=a.word>>8,lo=tail(h,order_of(a.sheet));
    if(b<=lo || b>h)return 0;
    uint64_t rank=((h-b)>>1)+1;
    return (rank&1)?leaf(a,rank):0;
}
static inline int arc(Mark a,uint64_t n,uint64_t start,uint64_t length){
    if((start^(a.word>>8))&1)return 0;
    uint64_t stop=start+length;
    return (stop>=n?prefix(a,n)+prefix(a,stop-n):prefix(a,stop))-prefix(a,start);
}
static void amend_point(uint32_t lane,uint32_t sheet,uint64_t packet,
                        uint64_t prior,uint64_t current,int shift);
/* One signed byte XORs the old displacement into the new one. The
 * identical operation runs on inverse and on a cold reconstruction. */
PORT int ss_mark_flip(uint32_t lane,uint32_t sheet,uint64_t packet,uint32_t bits){
    uint32_t power=order_of(sheet),extra=sheet>>26;
    if(lane>=LANES || (sheet&SHEET_MASK)>=1000000 || packet>=SITES || bits>255 ||
       power>47 || (extra && (extra<47 ? extra>=power : !power)) ||
       (sheet&SHEET_MASK)+width_of(sheet)>1000000 || packet<2*((1ull<<power)-1))return 0;
    uint32_t j=lower(lane,sheet,packet);
    int found=matches(j,lane,sheet,packet);
    uint64_t prior=found?marks[j].word:(packet<<8);
    uint64_t word=prior^bits;
    if((power || (word&255)!=128) && (delta(word)<-63 || delta(word)>63))return 0;
    if(power && !found && bits){
        for(uint32_t k=lower(lane,POINT_END,0);k<count && marks[k].lane==lane;k++){
            Mark a=marks[k]; uint64_t h=a.word>>8;
            uint32_t x=sheet&SHEET_MASK,y=a.sheet&SHEET_MASK;
            if(x>=y+width_of(a.sheet)||y>=x+width_of(sheet)||((packet^h)&1))continue;
            if(h>=tail(packet,power) && packet>=tail(h,order_of(a.sheet)))return 0;
        }
    }
    if(!bits)return 1;
    if(!delta(word)){
        if(found){
            count--;
            for(uint32_t k=j;k<count;k++)marks[k]=marks[k+1];
            rebuild_lane_masks();
        }
    }else{
        if(!found){
            if(!resize_marks(count+1))return 0;
            for(uint32_t k=count-1;k>j;k--)marks[k]=marks[k-1];
        }
        marks[j]=(Mark){word,sheet,lane};
        unsigned ctx=mask_ctx();
        lane_mark_mask[ctx][lane>>6]|=1ull<<(lane&63u);
        if(sheet>=POINT_END)lane_strip_mask[ctx][lane>>6]|=1ull<<(lane&63u);
    }
    if(power || !count)active_cut()->n=0;
    else amend_point(lane,sheet,packet,prior,word,((word&255)!=0)-found);
    return 1;
}
static inline int32_t phase(uint32_t lane,uint32_t sheet,uint64_t n,uint64_t origin) {
    const uint64_t e=edits[lane];
    int raw=ss_mark_raw(lane,sheet,origin);
    int dx=local_strip(lane,sheet,origin);
    return (int32_t)(endpoint(lane,sheet,add(origin,2,n))-endpoint(lane,sheet,origin))+
        (raw?point(raw):dx?dx:(sheet==actuator.sheet[lane] && (e>>8)==origin?delta(e):0));
}
static inline uint64_t origin_at(uint64_t n,uint64_t layer,uint64_t site){
    return ((site^layer)&1u) ? add(site,layer,n) : sub(site,layer,n);
}
PORT uint64_t ss_rod_origin(uint64_t n,uint64_t layer,uint64_t site) {
    if(n<4 || n>SITES || (n&1u) || site>=n)return UINT64_MAX;
    return origin_at(n,layer%n,site);
}
PORT int32_t ss_sheet_edit(uint32_t sheet,uint32_t lane,uint64_t packet,int32_t dx) {
    if(sheet>=sheets || lane>=LANES || packet>=sites || dx< -63 || dx>63)return 0;
    actuator.sheet[lane]=dx?sheet:0;
    edits[lane]=dx ? (packet<<8)|((uint64_t)dx&255u) : 0;
    return 1;
}
PORT int32_t ss_rod_edit(uint32_t lane,uint64_t packet,int32_t dx) {
    return ss_sheet_edit(0,lane,packet,dx);
}
PORT int64_t ss_sheet_position(uint32_t sheet,uint32_t lane,uint64_t n,uint64_t layer,uint64_t site){
    const uint64_t origin=ss_rod_origin(n,layer,site);
    if(sheet>=sheets || lane>=LANES || origin==UINT64_MAX)return INT64_MIN;
    return (int64_t)site*PITCH+phase(lane,sheet,n,origin);
}
PORT int32_t ss_sheet_hit(uint32_t sheet,uint32_t lane,uint64_t n,uint64_t layer,uint64_t left){
    if(sheet>=sheets || lane>=LANES || n<4 || n>SITES || (n&1u) || left>=n || ((layer^left)&1u))return -1;
    layer%=n;
    return GAP+phase(lane,sheet,n,add(add(left,1,n),layer,n))-phase(lane,sheet,n,sub(left,layer,n));
}
/* A substep is one 2048th of a half layer. At speed 1024 the
 * centre travels exactly half a length unit per substep. The identity
 * stays at the site. The packet crosses the bond. Resolve the cusp
 * before rounding anything to a physical coordinate. */
PORT int32_t ss_sheet_offset2(uint32_t sheet,uint32_t lane,uint64_t layer,
                              uint64_t site,uint32_t substep){
    if(sheet>=sheets || lane>=LANES || site>=sites || substep>2048)return INT32_MIN;
    uint64_t k=layer%sites, origin=origin_at(sites,k,site);
    int32_t here=phase(lane,sheet,sites,origin);
    if(!substep)return 2*here;
    int sign=(origin&1)?-1:1;
    uint64_t other=sign>0?add(site,1,sites):sub(site,1,sites);
    int32_t there=phase(lane,sheet,sites,origin_at(sites,k,other));
    int32_t hit=GAP+sign*(there-here), dt=(int32_t)substep;
    return 2*here+sign*(dt<=hit?dt:2*hit-dt);
}
PORT int64_t ss_rod_position(uint32_t lane,uint64_t n,uint64_t layer,uint64_t site){
    return ss_sheet_position(0,lane,n,layer,site);
}
PORT int32_t ss_rod_hit(uint32_t lane,uint64_t n,uint64_t layer,uint64_t left){
    return ss_sheet_hit(0,lane,n,layer,left);
}
/* Exact sum of the excess hit-time numerators. Each contiguous run of
 * packet origins advances by two, including across the periodic seam.
 * Its discrete gradient telescopes; keep the localized correction. */
static inline int64_t span(uint32_t lane,uint64_t n,uint64_t start,uint64_t length,uint32_t end){
    const uint64_t stop=add(start,length,n),e=edits[lane],packet=e>>8;
    int64_t sum=face(lane,end,stop)-face(lane,0,stop)
               -face(lane,end,start)+face(lane,0,start);
    for(uint32_t j=lower(lane,0,0);j<count && marks[j].lane==lane;j++){
        Mark m=marks[j];
        if((m.sheet&SHEET_MASK)>=end)continue;
        if(m.sheet>=POINT_END){sum+=extent(m.sheet,end)*arc(m,n,start,length);continue;}
        uint64_t p=m.word>>8;
        if(p<n && !((p^start)&1u) && sub(p,start,n)<length)
            sum+=point(m.word)-local_strip(lane,m.sheet,p);
    }
    if(e && actuator.sheet[lane]<end && packet<n && !covered(lane,actuator.sheet[lane],packet) && !((packet^start)&1u) && sub(packet,start,n)<length)sum+=delta(e);
    return sum;
}
static inline int64_t moment(uint32_t lane,uint64_t n,uint64_t k,uint64_t from,uint64_t to,uint32_t end){
    uint64_t a=from*2+(k&1u);
    uint64_t length=2*(to-from);
    return span(lane,n,add(add(a,1,n),k,n),length,end)-span(lane,n,sub(a,k,n),length,end);
}
PORT int64_t ss_rod_sum(uint32_t lane,uint64_t n,uint64_t layer,uint64_t from,uint64_t to){
    if(lane>=LANES || n<4 || n>SITES || (n&1u) || from>to || to>n/2)return INT64_MIN;
    return (int64_t)(to-from)*GAP+moment(lane,n,layer%n,from,to,1);
}
PORT int64_t ss_sheet_excess(uint32_t lane,uint64_t n,uint64_t layer,uint64_t from,uint64_t to,uint32_t end){
    if(!end || end>sheets || lane>=LANES || n<4 || n>SITES || (n&1u) || from>to || to>n/2)return INT64_MIN;
    return moment(lane,n,layer%n,from,to,end);
}
/* Preserve the measured first moment through nested optical entry,
 * parking and restore. Conversion belongs at the fluid consumer. */
PORT int64_t ss_rod_half_exact(uint32_t parcel,unsigned upper){
    if(parcel>=4*LANES || upper>1)return 0;
    return drive[parcel%LANES].half[2*(parcel/LANES)+upper];
}
PORT int64_t ss_rod_parcel_exact(uint32_t parcel){
    return ss_rod_half_exact(parcel,0)+ss_rod_half_exact(parcel,1);
}
PORT int64_t ss_rod_channel_exact(uint32_t lane){
    int64_t sum=0;
    if(lane<LANES)for(unsigned i=0;i<HALVES;i++)sum+=drive[lane].half[i];
    return sum;
}
PORT int32_t ss_rod_channel(uint32_t lane){
    int64_t q=ss_rod_channel_exact(lane);
    return q>INT32_MAX?INT32_MAX:q<INT32_MIN?INT32_MIN:(int32_t)q;
}
/* The material clock has period sites/2. On its two half layers an
 * even origin p=2r occupies slots r+t, r+t. An odd origin p=2r+1
 * occupies r-t, r-t-1. Each contribution is fixed until a slot leaves
 * [floor(M*c/12),floor(M*(c+1)/12)). Intersect these validity intervals
 * in BOTH time directions. This also covers a jump across phase zero.
 * Actuators are independently mutable and stay outside this sum. */
static inline int crossing(Crossings *q,int date,unsigned lane,unsigned group,unsigned seam,int amount,int64_t torque){
    uint16_t *slot=&q->bucket[RADIUS-1+date];
    unsigned address=(lane*PARTS+seam)*HALVES+group;
    if(*slot && q->address[*slot-1]==address){
        q->amount[*slot-1]+=amount;
        q->torque[*slot-1]+=torque;
        return 1;
    }
    if(q->used+q->waves==CAPACITY)return 0;
    unsigned at=q->used++;
    q->address[at]=address;
    q->amount[at]=amount;
    q->torque[at]=torque;
    q->next[at]=*slot;
    *slot=at+1;
    return 1;
}
static inline void cross_date(ContactCut *cut,int date,int direction){
    Crossings *q=&cut->changes;
    for(int j=(int)q->bucket[RADIUS-1+date]-1;j>=0;j=(int)q->next[j]-1){
        unsigned key=q->address[j],group=key%HALVES,x=key/HALVES,lane=x/PARTS,c=x%PARTS;
        int64_t v=direction*q->amount[j];
        Drive *d=&cut->lane[lane].point;
        deposit(d->half,cut->sector,lane,group,c,-v);
        deposit(d->half,cut->sector,lane,group,(c+1)%parts(),v);
        /* Adjacent sectors have opposite signs. In a single sheet
         * the transverse arm is zero, including at a material seam. */
        lift(d,lane,c,group/2,-2*direction*q->torque[j]);
    }
}
static inline void transport(ContactCut *cut,uint64_t t){
    Crossings *q=&cut->changes;
    if(!q->used)return;
    uint64_t r=sub(t,cut->at,sites/2);
    int forward=r<=cut->later;
    if(!forward)r=sites/2-r;
    int goal=(int)(r>RADIUS?RADIUS:r)*(forward?1:-1);
    while(q->cursor<goal)cross_date(cut,++q->cursor,1);
    while(q->cursor>goal)cross_date(cut,q->cursor--,-1);
}
static inline void admit_point(ContactCut *cut,uint32_t lane,unsigned group,uint64_t x,
                                  int amount,int backwards,int height){
    uint64_t period=cut->n/2;
    unsigned c=part_at(period,x);
    uint64_t left=x-cut_at(period,c),right=cut_at(period,c+1)-1-x;
    uint64_t earlier=backwards?right:left,later=backwards?left:right;
    /* Moving right through seam c sends amount from c to c+1.
     * The other direction negates the transfer across the same seam.
     * A recorded crossing extends that side of the interval to the
     * scheduling horizon, strictly before a second possible crossing. */
    unsigned prior=c?c-1:parts()-1;
    int v=backwards?-amount:amount;
    if(earlier<RADIUS && earlier<cut->earlier &&
       crossing(&cut->changes,-(int)earlier,lane,group,backwards?c:prior,v,(int64_t)v*height))earlier=RADIUS;
    if(later<RADIUS && later<cut->later &&
       crossing(&cut->changes,(int)later+1,lane,group,backwards?prior:c,v,(int64_t)v*height))later=RADIUS;
    if(earlier<cut->earlier)cut->earlier=earlier;
    if(later<cut->later)cut->later=later;
    Drive *d=&cut->lane[lane].point;
    deposit(d->half,cut->sector,lane,group,c,amount);
    lift(d,lane,c,group/2,(int64_t)amount*height);
}
static inline void project_point(ContactCut *cut,unsigned lane,unsigned sheet,uint64_t p,int dx){
    if(!dx)return;
    uint64_t t=cut->at,period=cut->n/2;
    unsigned group=region(sheet);
    int height=arm(sheet,group);
    if(p&1){
        uint64_t x=sub(p/2,t,period);
        admit_point(cut,lane,group,x,dx,1,height);
        admit_point(cut,lane,group,sub(x,1,period),dx,1,height);
    }else admit_point(cut,lane,group,add(p/2,t,period),-2*dx,0,height);
}
/* Apply just the new input to the observation. Point records precede
 * all waves of the same lane. A table insertion or removal therefore
 * moves the indices of that lane's waves and of all subsequent waves.
 * Rebase to the original date before changing its crossing schedule.
 * Never alter the reading for the last completed physical interval. */
static void amend_point(uint32_t lane,uint32_t sheet,uint64_t packet,
                        uint64_t prior,uint64_t current,int shift){
    ContactCut *cut=active_cut();
    if(!cut->n)return;
    if(shift){
        for(unsigned i=lane;i<LANES;i++){
            if(has_wave(&cut->lane[i]))cut->lane[i].first+=shift;
        }
    }
    if(sheet>=cut->rows || packet>=cut->n)return;
    /* A change of scale can hide the old projection. Keep it
     * invalid until the first observation at the new scale. */
    if(cut->rows!=sheets || cut->n!=sites){cut->n=0;return;}
    int inherited=shift?local_strip(lane,sheet,packet):0;
    int before=(prior&255)?point(prior):inherited;
    int after=(current&255)?point(current):inherited;
    if(before!=after){
        transport(cut,cut->at);
        project_point(cut,lane,sheet,packet,after-before);
    }
}
#define MIXED_WAVES INT32_MIN
/* A pair of opposing leaves sums to zero. All the leaves in a
 * mixed strip vanish from the moment while the whole strip fits
 * between the same two sector edges on both half layers. The odd
 * beam covers one more slot on its left and travels backwards.
 * Intersect the exact clearance in both directions. Within one
 * scheduling radius of either edge retain the original wave now
 * to avoid reopening the family one input at a time.
 *
 * The existing crossing scratch has two ends. Point transfers use
 * low entries. A mixed lane can borrow high entries for a list of
 * exposed rows, relative to its first wave so independent point
 * insertions only move the base. A wasm32 16-byte record index
 * cannot have the top bit set. In that mode gain[0] names the one-based
 * list head. If scratch fills, keep the uncontracted lane intact. */
#define EXPOSED_ROWS UINT32_C(0x80000000)
_Static_assert(CAPACITY<=UINT16_MAX,"wave list link");
static void project_mixed(ContactCut *cut,LaneCut *out,uint32_t end){
    Crossings *q=&cut->changes;
    uint32_t saved=q->waves,link=0;
    uint64_t earlier=cut->earlier,later=cut->later,period=cut->n/2;
    for(uint32_t j=out->first;j<end;j++){
        Mark a=marks[j];
        if(!extent(a.sheet,cut->rows))continue;
        uint64_t p=a.word>>8;
        if(p<cut->n){
            int odd=p&1;
            uint64_t x=odd?sub(p/2,cut->at,period):add(p/2,cut->at,period);
            unsigned c=part_at(period,x);
            uint64_t reach=(UINT64_C(1)<<order_of(a.sheet))-1+odd;
            uint64_t left=x-cut_at(period,c),right=cut_at(period,c+1)-1-x;
            if(left>=reach+RADIUS && right>=RADIUS){
                left-=reach;
                uint64_t prior=odd?right:left,after=odd?left:right;
                if(prior<earlier)earlier=prior;
                if(after<later)later=after;
                continue;
            }
        }
        if(q->used+q->waves==CAPACITY){q->waves=saved;return;}
        uint32_t slot=CAPACITY-1-q->waves++;
        q->amount[slot]=j-out->first;
        q->next[slot]=(uint16_t)link;
        link=slot+1;
    }
    cut->earlier=earlier;
    cut->later=later;
    out->gain[0]=(int32_t)link;
    if(link)out->first|=EXPOSED_ROWS;
}
/* Intersect the half-open stroke with each material half. Group
 * zero represents the unsplit row at one sheet. In that case the
 * sector, rather than the transverse owner, selects the parcel. */
static inline void add_rows(int64_t *gain,int64_t *lever,uint32_t key,int dx){
    if(sheets==1){gain[0]+=extent(key,1)*dx;return;}
    int prev=0;
    for(unsigned j=0;j<HALVES;j++){
        int last=extent(key,sheets*(j+1)/HALVES);
        /* On the clipped interval [u,v) the linear arms have mean
         * u+v-a-b for half [a,b). Sum before rounding, even for a
         * 2^61-leaf strip clipped on either side of a material seam. */
        int64_t q=(int64_t)(last-prev)*dx;
        gain[j]+=q;
        int mean=arm(key&SHEET_MASK,j)+prev+last-1;
        lever[j/2]+=q*mean;
        prev=last;
    }
}
static void contract_marks(ContactCut *cut,uint64_t t){
    uint64_t period=sites/2;
    cut->n=sites;cut->rows=sheets;cut->at=t;
    cut->earlier=cut->later=period-1;
    cut->changes.used=cut->changes.waves=0;cut->changes.cursor=0;
    __builtin_memset(cut->changes.bucket,0,sizeof cut->changes.bucket);
    __builtin_memset(cut->lane,0,sizeof cut->lane);
    __builtin_memset(cut->sector,0,sizeof cut->sector);
    for(uint32_t i=0;i<count;){
        uint32_t lane=marks[i].lane,begin=i;
        LaneCut *out=&cut->lane[lane];
        while(i<count && marks[i].lane==lane && marks[i].sheet<POINT_END)i++;
        uint32_t first=out->first=i;
        int64_t gain[HALVES]={0};
        while(i<count && marks[i].lane==lane){
            Mark a=marks[i++],b=marks[first];
            /* Only identical longitudinal origins, lengths and sign
             * laws share a wave. Preserve a mixed family in full. */
            if((a.word>>8)!=(b.word>>8) || order_of(a.sheet)!=order_of(b.sheet) ||
               tree_depth(a.sheet)!=tree_depth(b.sheet))out->gain[0]=MIXED_WAVES;
            /* Equal waves have disjoint sheet intervals. Once two
             * longitudinal patterns differ, their raw row coefficients
             * have no common meaning and must not be accumulated. */
            if(out->gain[0]!=MIXED_WAVES)add_rows(gain,out->lever,a.sheet,delta(a.word));
        }
        for(int k=0;k<HALVES;k++)if(gain[k]>INT32_MAX || gain[k]<=INT32_MIN)out->gain[0]=MIXED_WAVES;
        if(out->gain[0]==MIXED_WAVES){
            __builtin_memset(out->lever,0,sizeof out->lever);
            project_mixed(cut,out,i);
        }
        else for(int k=0;k<HALVES;k++)out->gain[k]=(int32_t)gain[k];
        for(uint32_t j=begin;j<first;j++){
            Mark a=marks[j];
            uint64_t p=a.word>>8;
            if(a.sheet>=sheets || p>=sites)continue;
            int dx=point(a.word);
            if(first<i)dx-=local_strip(lane,a.sheet,p);
            project_point(cut,lane,a.sheet,p,dx);
        }
    }
}
static inline int valid_at(const ContactCut *cut,uint64_t t){
    return cut->n==sites && cut->rows==sheets &&
        (sub(t,cut->at,sites/2)<=cut->later || sub(cut->at,t,sites/2)<=cut->earlier);
}
/* A diagnostic read of the actual admission predicate. No material
 * or clock changes, including on a rejected look-ahead. */
PORT int ss_rod_cut_contains(uint64_t step){
    return !count || valid_at(active_cut(),step%(sites/2));
}
static inline void wave_drive(Drive *d,Mark a,const LaneCut *combined,
                              uint64_t *lo,uint64_t *hi,uint64_t *next){
    int64_t gain[HALVES]={0},lever[PARCELS]={0};
    if(combined){
        for(unsigned g=0;g<HALVES;g++)gain[g]=combined->gain[g];
        for(unsigned g=0;g<PARCELS;g++)lever[g]=combined->lever[g];
    }else add_rows(gain,lever,a.sheet,delta(a.word));
    a.word=(a.word&~UINT64_C(255))|1;
    const int odd=(a.word>>8)&1;
    for(unsigned c=0;c<parts();c++){
        uint64_t len=2*(cut_at(sites/2,c+1)-cut_at(sites/2,c));
        int signed_count=odd?arc(a,sites,hi[c],len)+arc(a,sites,next[c],len):
                             -2*arc(a,sites,lo[c],len);
        if(!signed_count)continue;
        for(unsigned g=0;g<groups();g++)
            deposit(d->half,receipts,a.lane,g,c,gain[g]*signed_count);
        if(sheets>1)for(unsigned g=0;g<PARCELS;g++)
            lift(d,a.lane,c,g,lever[g]*signed_count);
    }
}
static inline int64_t surface(unsigned lane,unsigned row,uint64_t h,uint64_t k,uint64_t l){
    return face(lane,row,h)+face(lane,row,k)-2*face(lane,row,l);
}

/* background terms belong to this date only. the two opposite
 * directions and both half steps have already met at surface().
 * with one sheet, four arcs give three receipt sectors. the middle
 * pair shares a sign and its interior face cancels from the receipt.
 * the two material halves on that quarter still see the face. */
static inline int32_t pair_surface(unsigned i,uint64_t h,uint64_t k,uint64_t l){
    return (int32_t)(surface(i,1,h,k,l)-surface(i,0,h,k,l));
}
static inline void ring_drive(Drive *d,unsigned i,const uint64_t *hi,const uint64_t *next,const uint64_t *lo){
    int32_t first=pair_surface(i,hi[0],next[0],lo[0]),a=first;
    int sign=(i&1)?1:-1;
    for(unsigned j=0;j<4;j++){
        unsigned c=4*j;
        int32_t b=pair_surface(i,hi[c+1],next[c+1],lo[c+1]);
        int32_t m=pair_surface(i,hi[c+2],next[c+2],lo[c+2]);
        int32_t e=pair_surface(i,hi[c+3],next[c+3],lo[c+3]);
        int32_t f=j<3?pair_surface(i,hi[c+4],next[c+4],lo[c+4]):first;
        receipts[j*3]+=b-a;
        receipts[j*3+1]+=e-b;
        receipts[j*3+2]+=f-e;
        d->half[j*2]+=sign*(2*b-a-m);
        d->half[j*2+1]+=sign*(f+m-2*e);
        sign=-sign;
        a=f;
    }
}
/* for multiple sheets, alternating adjacent differences around the
 * even sector ring are twice the alternating sum of its boundary
 * values. each row sees that phase once. the unsigned sector receipts
 * telescope across rows, so only the two outer rows contribute.
 * a face is in [0,95], a surface in [-190,190]. even the combined
 * outer rows over all lanes fit exactly in signed 32 bits. */
static inline void sheet_drive(Drive *d,unsigned i,const uint64_t *hi,const uint64_t *next,const uint64_t *lo,int32_t *outer){
    int32_t prior=0;
    const int sign=(i&1)?-2:2;
    for(unsigned r=0;r<=HALVES;r++){
        unsigned row=sheets*r/HALVES;
        int32_t sum=0;
        for(unsigned c=0;c<D12;c+=2){
            int32_t a=(int32_t)surface(i,row,hi[c],next[c],lo[c]);
            int32_t b=(int32_t)surface(i,row,hi[c+1],next[c+1],lo[c+1]);
            sum+=a-b;
            if(r==0){outer[c]-=a;outer[c+1]-=b;}
            if(r==HALVES){outer[c]+=a;outer[c+1]+=b;}
        }
        if(r)d->half[r-1]+=sign*(sum-prior);
        prior=sum;
    }
}
/* Each PMMA sector owns a contiguous arc of each channel. Both half-steps
 * contribute to the antisymmetric thermal drive. Ring total impulse is
 * independent of phase; its first temporal moment is not. */
void ss_rod_begin(uint64_t step) {
    uint64_t t=step%(sites/2),even=t*2;
    ContactCut *cut=count?active_cut():0;
    if(cut){
        if(valid_at(cut,t))transport(cut,t);
        else contract_marks(cut,t);
    }
    /* Neighbouring sectors share a boundary. At boundary x the left
     * origins of the two half-steps coincide (x-even), and the right
     * origins are x+even+1 and x+even+3. Evaluate those three transverse
     * sheet differences once. Taking the difference between adjacent
     * boundaries gives exactly the sum of both moments, even at wrap.
     * A displaced packet
     * changes one collision per half layer. Locate those two arcs directly
     * after evaluating the unedited span. No repeat scans of edited lanes. */
    uint64_t lo[PARTS],hi[PARTS],next[PARTS];
    for(unsigned c=0;c<D12;c++)receipts[c]=cut?cut->sector[c]:0;
    unsigned arcs=parts();
    int32_t outer[D12]={0};
    for(unsigned c=0;c<arcs;c++){
        uint64_t x=2*cut_at(sites/2,c);
        lo[c]=sub(x,even,sites);
        hi[c]=add(x,even+1,sites);
        next[c]=add(hi[c],2,sites);
    }

    for(unsigned i=0;i<LANES;i++){
        Drive result={0};
        if(cut)result=cut->lane[i].point;
        if(sheets==1)ring_drive(&result,i,hi,next,lo);
        else sheet_drive(&result,i,hi,next,lo,outer);
        if(cut && has_wave(&cut->lane[i])){
            const LaneCut *wave=&cut->lane[i];
            if(wave->first&EXPOSED_ROWS){
                Crossings *q=&cut->changes;
                uint32_t first=wave->first&~EXPOSED_ROWS;
                for(int j=wave->gain[0]-1;j>=0;j=(int)q->next[j]-1){
                    Mark a=marks[first+(uint32_t)q->amount[j]];
                    wave_drive(&result,a,0,lo,hi,next);
                }
            }else if(wave->gain[0]!=MIXED_WAVES){
                wave_drive(&result,marks[wave->first],wave,lo,hi,next);
            }else{
                for(uint32_t j=wave->first;j<count && marks[j].lane==i;j++){
                    Mark a=marks[j];
                    if(extent(a.sheet,sheets))wave_drive(&result,a,0,lo,hi,next);
                }
            }
        }
        uint64_t port=edits[i],packet=port>>8;
        if(port && packet<sites && actuator.sheet[i]<sheets &&
           !covered(i,actuator.sheet[i],packet)){
            const int right=packet&1u;
            const int correction=right?delta(port):-delta(port);
            for(unsigned j=0;j<2;j++){
                uint64_t k=even+j;
                uint64_t left=right?sub(sub(packet,k,sites),1,sites):add(packet,k,sites);
                unsigned c=part_at(sites/2,left/2);
                unsigned g=region(actuator.sheet[i]);
                deposit(result.half,receipts,i,g,c,correction);
                lift(&result,i,c,g/2,(int64_t)correction*arm(actuator.sheet[i],g));
            }
        }
        drive[i]=result;
    }
    if(sheets!=1)for(unsigned c=0;c<D12;c++)
        receipts[c]+=outer[c+1<D12?c+1:0]-outer[c];
    head=step+1;
}
/* Equal masses. A quarter carries a quarter of the mass, so its
 * specific impulse has four times the conversion of the whole lane.
 * Averaging the four unrounded accelerations recovers the previous
 * lane acceleration exactly. */
float ss_rod_drive(unsigned parcel){return (float)ss_rod_parcel_exact(parcel)*(4.f/4096.f);}
/* Each child has half the parcel mass. With conversion k for the parent
 * the child drives are 2kL,2kU. The centre is k(L+U), the uncorrected
 * departure at the upper face k(U-L). A displacement above a half
 * centre changes the relative
 * speed at the poles without changing the net drive. An equal change
 * on every sheet recovers the original two-half profile exactly. */
PORT int64_t ss_rod_lever_exact(uint32_t parcel){
    if(parcel>=4*LANES)return 0;
    return drive[parcel%LANES].lever[parcel/LANES];
}
float ss_rod_shear(unsigned parcel){
    int64_t base=ss_rod_half_exact(parcel,1)-ss_rod_half_exact(parcel,0);
    int64_t z=ss_rod_lever_exact(parcel);
    if(!z)return (float)base*(4.f/4096.f);
    int64_t width=sheets>=HALVES ? sheets/HALVES : 1;
    return (float)((double)(base*width+z)/(double)width)*(4.f/4096.f);
}

#ifdef SS_WATER
#include "contact_band.h"
#endif

PORT void ss_rod_restore(uint64_t tick) {
    if(tick){ss_rod_begin(tick-1);return;}
    for(unsigned c=0;c<D12;c++)receipts[c]=0;
    __builtin_memset(drive,0,sizeof drive);
    head=0;
}
