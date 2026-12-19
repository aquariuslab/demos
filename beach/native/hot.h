/* A hot visit key retains seven complete fields. Adjacent words have
   strongly correlated high bits. For each group keep the first word
   and the byte planes of the unsigned, sign-folded differences. If a
   group does not contract, copy the entire group. No quantization. */
static constexpr size_t block=64;
static constexpr size_t room=28*65536;
static_assert(BR_LAT_CELLS%block==0);
static unsigned char *hot, *escape[BR_LAT_KEYS];
static size_t used[BR_LAT_KEYS];
// In a shared browser visit the reader observes rec and never steps a
// lattice. Its unused w..vor and the two unused offscreen cutaway rasters
// are disjoint storage. The cutaway workers own their own output. Keep
// every bit in every field. A missing evaluation is rebuilt from the
// immutable arrival and the ordered, timestamped coast inputs.
static unsigned char *banks[7];
static int physical[BR_LAT_KEYS];
static bool bound=false;
#ifdef __wasm__
extern "C" uint8_t *ss_v12_rgba_ptr(void);
SS_EXPORT uint32_t ss_coast_bind_keys(uint32_t w,uint32_t rec,uint32_t pixels){
    const auto own=(uintptr_t)ss_v12_rgba_ptr();
    constexpr size_t raster=4*1024*1024;
    static_assert(BR_LAT_KEY_BYTES<=2*room && 2*room<=raster);
    if(bound || hot || !w || !pixels || rec<w || rec-w<3*room+3*BR_LAT_CELLS*sizeof(uint32_t) ||
       (uint64_t)pixels+raster>397*65536 || (uint64_t)rec+sizeof(br_lat.rec)>397*65536 ||
       (pixels<rec && (uint64_t)pixels+raster>w) ||
       own<400*65536 || own+raster>704*65536)return 0;
    for(unsigned i=0;i<3;i++)banks[i]=(unsigned char *)(w+i*room);
    for(unsigned i=0;i<2;i++){
        banks[3+i]=(unsigned char *)(pixels+i*room);
        banks[5+i]=(unsigned char *)(own+i*room);
    }
    bound=true;
    return 1;
}
#endif
// Five quarter-turn anchors span the same five seconds. The remaining
// two banks carry the intervening near dates. The logical 20 coordinates
// and their signed-time semantics are unchanged.
static int bank_for(int32_t clock){
    int n=(clock/BR_LAT_KEY_EVERY)%BR_LAT_KEYS;
    if(n<0)n+=BR_LAT_KEYS;
    return n%4==0?n/4:5+n%2;
}
static void claim(int slot,int bank,size_t length){
    const uintptr_t a=(uintptr_t)banks[bank];
    for(int i=0;i<BR_LAT_KEYS;i++)if(br_lat_keys[i].valid){
        const uintptr_t b=(uintptr_t)banks[physical[i]];
        if(b<a+length && a<b+(used[i]?used[i]:1))br_lat_keys[i].valid=0;
    }
    physical[slot]=bank;
}
static bool start_keys(){
    if(bound)return true;
    if(!hot)hot=(unsigned char *)malloc(room*BR_LAT_KEYS);
    return hot!=nullptr;
}
template<class Word> static bool put_field(const void *field,unsigned char *&p,const unsigned char *end){
    const auto *base=(const unsigned char *)field;
    for(size_t k=0;k<BR_LAT_CELLS;k+=block){
        const auto *src=base+k*sizeof(Word);
        if((size_t)(end-p)<1+block*sizeof(Word))return false;
        Word a[block],d[block];
        __builtin_memcpy(a,src,sizeof a);
        uint32_t mask=0;
        for(size_t i=1;i<block;i++){
            const Word diff=(Word)(a[i]-a[i-1]);
            const Word z=(Word)((diff<<1)^(0u-((uint32_t)diff>>(8*sizeof(Word)-1))));
            d[i]=z;mask|=z;
        }
        const unsigned width=mask?4-__builtin_clz(mask)/8:0;
        *p++=(unsigned char)width;
        if(width==sizeof(Word)){
            __builtin_memcpy(p,src,sizeof a);p+=sizeof a;
        }else{
            __builtin_memcpy(p,a,sizeof(Word));p+=sizeof(Word);
            for(unsigned j=0;j<width;j++){
                for(size_t i=1;i<block;i++)p[i-1]=(unsigned char)(d[i]>>(8*j));
                p+=block-1;
            }
        }
    }
    return true;
}
template<class Word> static void get_field(void *field,const unsigned char *&p){
    auto *base=(unsigned char *)field;
    for(size_t k=0;k<BR_LAT_CELLS;k+=block){
        auto *dst=base+k*sizeof(Word);
        const unsigned width=*p++;
        if(width==sizeof(Word)){
            __builtin_memcpy(dst,p,block*sizeof(Word));p+=block*sizeof(Word);
        }else{
            Word a[block];
            __builtin_memcpy(a,p,sizeof(Word));p+=sizeof(Word);
            if(!width){
                for(size_t i=1;i<block;i++)a[i]=a[0];
            }else{
                for(size_t i=1;i<block;i++)a[i]=p[i-1];
                p+=block-1;
                for(unsigned j=1;j<width;j++){
                    for(size_t i=1;i<block;i++)a[i]|=(Word)((uint32_t)p[i-1]<<(8*j));
                    p+=block-1;
                }
                for(size_t i=1;i<block;i++){
                    const uint32_t z=a[i];
                    a[i]=(Word)(a[i-1]+((z>>1)^(0u-(z&1u))));
                }
            }
            __builtin_memcpy(dst,a,sizeof a);
        }
    }
}
// A visit before the opening tide can return a different wave to the
// same date. Its entry occupies one of the existing banks until the
// next signed crossing. The untouched tide still lives in arrival.
static inline bool keep_entry(int32_t date){
    const int s=ss_key_slot_for_clock(SS_ARRIVAL_STEP);
    return bound && date>SS_ARRIVAL_STEP && br_lat_keys[s].valid &&
           br_lat_keys[s].clock==SS_ARRIVAL_STEP && used[s]!=0;
}
static bool write_key(BrLattice *h,int slot){
    int bank=0;
    if(bound){
        bank=bank_for(h->clock);
        // Entry uses bank six, or five and six for uncompressed input.
        // Keep the two adjacent working banks available to the same
        // raw fallback. Both representations have identical ownership.
        if(keep_entry(h->clock) && bank>=5)bank-=2;
        if(h->clock==SS_ARRIVAL_STEP && arrival && arrival->abi==1 &&
           arrival->clock==h->clock && coast_matches(arrival)){
            // The seven original operands already have an address.
            claim(slot,bank,room);
            used[slot]=0;
            return true;
        }
        release_turn(true);
        claim(slot,bank,room);
    }
    auto *base=bound?banks[bank]:hot+room*slot;
    auto *p=base,*end=base+room;
    const BrLatP &a=h->p;
    if(put_field<uint32_t>(a.w,p,end) && put_field<uint32_t>(a.fx,p,end) &&
       put_field<uint32_t>(a.fz,p,end) && put_field<uint16_t>(a.s,p,end) &&
       put_field<uint32_t>(a.foam,p,end) && put_field<uint32_t>(a.wet,p,end) &&
       put_field<uint32_t>(a.vor,p,end)){
        used[slot]=(size_t)(p-base);
        return true;
    }
    // Retain pathological inputs too. A raw key covers every bit pattern.
    if(bound){
        // Unstructured input can still use the complete raw encoding
        // without growing memory. Only overlapping derived samples expire.
        bank=bank<3?(bank==2?1:bank):bank<5?3:5;
        claim(slot,bank,BR_LAT_KEY_BYTES);
        br_lat_key_host(h,banks[bank],0);
        used[slot]=BR_LAT_KEY_BYTES;
        return true;
    }
    if(!escape[slot])escape[slot]=(unsigned char *)malloc(BR_LAT_KEY_BYTES);
    if(!escape[slot])return false;
    br_lat_key_host(h,escape[slot],0);
    used[slot]=BR_LAT_KEY_BYTES;
    return true;
}
static void read_key(BrLattice *h,int slot){
    if(bound && !used[slot]){br_lat_key_host(h,arrival->key,1);return;}
    if(used[slot]==BR_LAT_KEY_BYTES){br_lat_key_host(h,bound?banks[physical[slot]]:escape[slot],1);return;}
    const unsigned char *p=bound?banks[physical[slot]]:hot+room*slot;
    const BrLatP &a=h->p;
    get_field<uint32_t>(a.w,p);get_field<uint32_t>(a.fx,p);
    get_field<uint32_t>(a.fz,p);get_field<uint16_t>(a.s,p);
    get_field<uint32_t>(a.foam,p);get_field<uint32_t>(a.wet,p);
    get_field<uint32_t>(a.vor,p);
}
SS_EXPORT uint32_t ss_coast_key_bytes(uint32_t i){
    return i<BR_LAT_KEYS && br_lat_keys[i].valid?(uint32_t)used[i]:0u;
}
static size_t ss_key_capacity(){
    if(bound)return 7*room;
    size_t total=BR_LAT_KEYS*room;
    for(const auto *p:escape)if(p)total+=BR_LAT_KEY_BYTES;
    return total;
}
