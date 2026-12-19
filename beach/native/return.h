/* In the mounted visit the reader owns both visible records. The
 * solver's unused record has exactly the 32 bytes per column required
 * to change the ordinary double buffers into three orientations. At
 * 120 Hz this contains both halves of a 60 Hz gesture. No image or
 * depth snapshot is taken. The path outside this interval still uses
 * the immutable arrival, the interventions and their prior evaluations.
 *
 * At date t we have w(t) = w(t-1) + D(t) + impulse(t) in Z/2^32.
 * D is the actual four limited fluxes plus the open-sea exchange.
 * Only D supplies dh/dt. The three D planes use the unoccupied tail
 * between the reader's first three hot banks and its visible record.
 * Three dates have only two crossed edges. Their realized impulses
 * use the disjoint last eight pages of the reader and solver cutaway
 * rasters, after their two hot banks. Neither raster is a published
 * record. The standalone path never uses this rotation.
 */
static_assert(sizeof br_lat.time == sizeof br_lat.rec);
struct SurfDate {
    int32_t *x,*z;
    float *head,*wet,*spin;
    uint16_t *limit;
    uint32_t *exchange,*force;
    bool forced;
    uint32_t seen,count;
    BrFootprint print[BR_MAX_FOOTPRINTS];
    float keep[BR_MAX_FOOTPRINTS];
    BrRipple injections[32];
};
static struct {
    SurfDate phase[3];
    int32_t first,last,bias;
    bool active,turn;
} cycle;
static inline void end_return(){release_turn(br_lat.clock==SS_ARRIVAL_STEP+3);cycle.active=false;}
static inline SurfDate &at_date(int t){
    return cycle.phase[((unsigned)t+cycle.bias)%3];
}
static void start_return(){
    if(cycle.active || !br_lat.init || br_lat.clock<0)return;
    BrLattice &h=br_lat;
    auto &a=h.time;
    auto *d=(uint32_t *)(banks[0]+3*room);
    for(unsigned j=0;j<3;j++){
        auto &r=cycle.phase[j];
        r.x=j==0?h.fa:j==1?h.fc:a.fx;
        r.z=j==0?h.fb:j==1?h.fd:a.fz;
        r.head=j==0?h.foam:j==1?h.foam2:a.foam;
        r.wet=j?a.wet[j-1]:h.wet;
        r.spin=j?a.vor[j-1]:h.vor;
        r.limit=j?a.s[j-1]:h.s;
        r.exchange=d+j*BR_LAT_CELLS;
        r.force=nullptr;
        r.forced=false;
    }
    // The on-disk arrival derives its incoming rate from the signed
    // drift. A hot key lacks this word. Only enter the latter's inverse
    // interval after the first complete exchange has been evaluated.
    unsigned j=h.p.fx==h.fa?0:h.p.fx==h.fc?1:2;
    const auto &r=cycle.phase[j];
    if(h.p.fz!=r.z || h.p.foam!=r.head || h.p.s!=r.limit ||
       h.p.wet!=r.wet || h.p.vor!=r.spin)return;
    cycle.bias=j+3-(unsigned)h.clock%3;
    cycle.first=h.clock+(h.clock!=SS_ARRIVAL_STEP);
    cycle.last=h.clock;
    cycle.active=true;
}
static inline const uint32_t *flow_at(int t){
    return cycle.active && t>=cycle.first && t!=SS_ARRIVAL_STEP ? at_date(t).exchange : nullptr;
}
// For an unmodified admission the hot key is a direct reference.
// When the first two edges have no splash, use that key's free bank
// and the unused impulse operands as destinations of the third kick.
// The original active fields stay in place. There is no copy on a turn.
static inline void keep_inputs(int t){
    if(cycle.turn && t==SS_ARRIVAL_STEP)return;
    auto &p=at_date(t);
    p.seen=br_fp_n_seen;
    p.count=br_lat.n_inj;
    __builtin_memcpy(p.print,br_fp_seen,sizeof p.print);
    __builtin_memcpy(p.keep,br_h_fpk.keep,sizeof p.keep);
    __builtin_memcpy(p.injections,br_lat.inj,sizeof p.injections);
}
static inline void original(SurfDate &r){
    r.x=br_lat.fa;r.z=br_lat.fb;
    r.wet=br_lat.wet;r.head=br_lat.foam;r.spin=br_lat.vor;r.limit=br_lat.s;
}
static inline void point(BrLatP &p,const SurfDate &r){
    p.fx=r.x;p.fz=r.z;p.foam=r.head;
    p.s=r.limit;p.wet=r.wet;p.vor=r.spin;
}
static inline void origin_inputs(){
    br_lat.n_inj=arrival->count;
    __builtin_memcpy(br_lat.inj,arrival->injections,sizeof br_lat.inj);
    br_fp_n_seen=arrival->seen;
    __builtin_memcpy(br_fp_seen,arrival->prints,sizeof arrival->prints);
    for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
        br_fp_seen_keep[j]=br_h_fpk.keep[j]=j<arrival->seen?arrival->keep[j]:1.f;
}
static inline bool same_entry(const SurfDate &a){
    const int k=ss_key_slot_for_clock(SS_ARRIVAL_STEP);
    if(!arrival || arrival->abi!=1 || arrival->clock!=SS_ARRIVAL_STEP ||
       !br_lat_keys[k].valid || br_lat_keys[k].clock!=SS_ARRIVAL_STEP ||
       used[k] || physical[k]!=6 || a.x!=br_lat.fa || a.count!=arrival->count ||
       a.seen!=arrival->seen ||
       __builtin_memcmp(a.print,arrival->prints,a.seen*sizeof(BrFootprint)) ||
       __builtin_memcmp(a.injections,arrival->injections,sizeof a.injections))return false;
    for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
        if(a.keep[j]!=(j<a.seen?arrival->keep[j]:1.f))return false;
    return true;
}
static void release_turn(bool retain){
    if(!cycle.turn)return;
    auto &r=at_date(SS_ARRIVAL_STEP+3);
    // An ordinary splash or manual key write before the loan ends
    // reclaims these addresses. Move only the already active fields.
    const bool live=br_lat.p.fx==r.x;
    const bool pending=br_lat.p.nfx==r.x;
    if(retain && (live || (br_lat.clock>SS_ARRIVAL_STEP+3 && cycle.last>=SS_ARRIVAL_STEP+3))){
        __builtin_memcpy(br_lat.fa,r.x,sizeof br_lat.fa);
        __builtin_memcpy(br_lat.fb,r.z,sizeof br_lat.fb);
        __builtin_memcpy(br_lat.s,r.limit,sizeof br_lat.s);
        __builtin_memcpy(br_lat.foam,r.head,sizeof br_lat.foam);
        __builtin_memcpy(br_lat.wet,r.wet,sizeof br_lat.wet);
        __builtin_memcpy(br_lat.vor,r.spin,sizeof br_lat.vor);
        if(cycle.first<SS_ARRIVAL_STEP+1)cycle.first=SS_ARRIVAL_STEP+1;
    }else if(br_lat.clock<SS_ARRIVAL_STEP+3){
        // A visitor can branch from an earlier member. The temporary
        // successor will no longer be observed. Rebind its input slot.
        if(cycle.last>SS_ARRIVAL_STEP+2)cycle.last=SS_ARRIVAL_STEP+2;
        r.count=arrival->count;
        r.seen=arrival->seen;
        __builtin_memcpy(r.injections,arrival->injections,sizeof r.injections);
        __builtin_memcpy(r.print,arrival->prints,sizeof arrival->prints);
        for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
            r.keep[j]=j<r.seen?arrival->keep[j]:1.f;
    }
    original(r);
    if(live)point(br_lat.p,r);
    if(pending){
        bool main=br_lat.p.fx==br_lat.fa;
        br_lat.p.nfx=main?br_lat.fc:br_lat.fa;
        br_lat.p.nfz=main?br_lat.fd:br_lat.fb;
        br_lat.p.nfoam=main?br_lat.foam2:br_lat.foam;
    }
    cycle.turn=false;
}
static inline void before_wash(int t){
    if(cycle.turn && (t==SS_ARRIVAL_STEP+5 || t<=SS_ARRIVAL_STEP+2))
        release_turn(false);
    keep_inputs(t);
    if(t==SS_ARRIVAL_STEP+2 && cycle.first==SS_ARRIVAL_STEP &&
       !at_date(t-1).forced && !at_date(t).forced && same_entry(at_date(t+1))){
        constexpr auto n=BR_LAT_CELLS;
        static_assert(n*(sizeof(float)*3+sizeof(uint16_t))==room);
        auto &r=at_date(t+1);
        r.x=(int32_t *)(banks[3]+2*room);
        r.z=(int32_t *)(banks[5]+2*room);
        r.head=(float *)banks[6];
        r.wet=r.head+n;r.spin=r.wet+n;
        r.limit=(uint16_t *)(r.spin+n);
        cycle.turn=true;
    }
    // D and rate remain per orientation. A shift never consumes the
    // impulse entering its oldest date. Therefore the entering edges
    // that can be crossed always have opposite parity. All bands
    // finish before a newly arrived impulse can write this address.
    static_assert(2*room+sizeof br_lat.w==4*1024*1024);
    auto &next=at_date(t+1);
    next.force=(uint32_t *)(banks[(t&1)?3:5]+2*room);
    next.forced=false;
}
static inline void ss_force(int i,uint32_t delta){
    if(!cycle.active || br_lat.clock<=cycle.first || !delta)return;
    release_turn(true);
    if(br_lat.clock<=cycle.first)return;
    auto &p=at_date(br_lat.clock);
    if(!p.forced){
        __builtin_memset(p.force,0,sizeof br_lat.w);
        p.forced=true;
    }
    p.force[i]+=delta;
}
// The displacements compose by unsigned addition. The two-tick
// address needs one pass over w in either direction. An unobserved
// intermediate height is never materialized.
static inline uint32_t displacement(const SurfDate &v,int i){
    return v.exchange[i]+(v.forced?v.force[i]:0u);
}
static inline void ss_displace(int32_t *w,const SurfDate &end,const SurfDate *middle,int dt){
    using U=SsStrip::U;
    for(int i=0;i<BR_LAT_CELLS;i+=4){
        const auto read=[&](const void *p){
            U v;__builtin_memcpy(&v,p,sizeof v);return v;
        };
        U d=read(end.exchange+i);
        if(end.forced)d+=read(end.force+i);
        if(middle){
            d+=read(middle->exchange+i);
            if(middle->forced)d+=read(middle->force+i);
        }
        U q=read(w+i);
        q=dt>0?q+d:q-d;
        __builtin_memcpy(w+i,&q,sizeof q);
    }
}
static void shift_drift(int t){
    auto &h=br_lat;
    keep_inputs(h.clock);
    const int dt=t-h.clock;
    const auto &cur=at_date(h.clock);
    const auto &p=at_date(t);
    const auto &end=dt>0?p:cur;
    const auto *mid=dt==1||dt==-1?nullptr:&at_date(h.clock+(dt>0?1:-1));
    const auto *third=dt==3||dt==-3 ? &at_date(SS_ARRIVAL_STEP+2):nullptr;
    const auto *extra=third ? &at_date(SS_ARRIVAL_STEP+1):nullptr;
    if(!third)ss_displace(h.w,end,mid,dt);
    else for(int i=0;i<BR_LAT_CELLS;i++){
        uint32_t d=displacement(end,i);
        if(third)d+=displacement(*third,i)+displacement(*extra,i);
        else if(mid)d+=displacement(*mid,i);
        h.w[i]=(int32_t)((uint32_t)h.w[i]+(dt>0?d:0u-d));
    }
    h.clock=t;
    if(cycle.turn && h.p.fx==br_lat.fa){
        h.p.nfx=br_lat.fa;h.p.nfz=br_lat.fb;h.p.nfoam=br_lat.foam;
    }else{
        h.p.nfx=cur.x;h.p.nfz=cur.z;h.p.nfoam=cur.head;
    }
    if(cycle.turn && t==SS_ARRIVAL_STEP){
        h.p.fx=br_lat.fa;h.p.fz=br_lat.fb;
        h.p.foam=br_lat.foam;h.p.wet=br_lat.wet;h.p.vor=br_lat.vor;h.p.s=br_lat.s;
        origin_inputs();
        return;
    }
    point(h.p,p);
    h.n_inj=p.count;
    br_fp_n_seen=p.seen;
    __builtin_memcpy(h.inj,p.injections,sizeof h.inj);
    __builtin_memcpy(br_fp_seen,p.print,sizeof p.print);
    __builtin_memcpy(br_fp_seen_keep,p.keep,sizeof p.keep);
    __builtin_memcpy(br_h_fpk.keep,p.keep,sizeof p.keep);
}
