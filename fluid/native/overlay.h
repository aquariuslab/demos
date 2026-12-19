// Exact, resident, capacity-bounded XOR overlays over the *logical* solver
// state. Solver scratch (voxel bins, pressure work and N5 temporary) is
// materialized only by an actual forward step. No image or XYZ snapshots.
// These corrections are information, explicitly reported by fluid_delta_bytes.
// They do not make the lossy APIC/contact map a history-free bijection.

#define OWNER_END (768u*65536u)
#define NCELLS (N/32)
#define NSTATE (NCELLS*8)
#define STAT_AT offsetof(FluidSim,physics_ms)
#define SCENE_AT offsetof(FluidSim,sim_time)
typedef struct {
    unsigned char scene[offsetof(FluidSim,tiles)-SCENE_AT];
    unsigned char summary[sizeof(FluidSim)-STAT_AT];
    AuditStats audit;
    int event_pos,date,edit,legs,emit;
    float nozzle;
} Registers;
typedef struct {
    uint32_t check,bytes,from,before,after,tiles,slots,blocks,swap;
    Registers reg;
} Edge;
static uintptr_t upper;
static int oldest,newest,primed,forward_count,inverse_count,redo_count,open_count;
static uint32_t held_bytes,delta_writes;
static inline uint32_t xor_words(const void *data,size_t size){
    typedef uint32_t Four __attribute__((vector_size(16)));
    const uint8_t *p=data;
    Four s={0};uint32_t x=0;
    for(;size>=16;size-=16,p+=16){Four q;memcpy(&q,p,16);s^=q;}
    for(;size>=4;size-=4,p+=4){uint32_t q;memcpy(&q,p,4);x^=q;}
    return s[0]^s[1]^s[2]^s[3]^x;
}
static inline void read_registers(Registers *r){
    memset(r,0,sizeof(*r));
    memcpy(r->scene,(uint8_t*)&sim+SCENE_AT,sizeof r->scene);
    memcpy(r->summary,(uint8_t*)&sim+STAT_AT,sizeof r->summary);
    r->audit=g_audit;
    r->event_pos=cursor;r->date=tick;r->edit=edited;r->legs=last_legs;
    r->emit=emit_start;r->nozzle=nozzle_x;
}
static inline void apply_registers(const Registers *delta){
    Registers r;read_registers(&r);n4_xor_buffers(&r,delta,sizeof r);
    FluidScenario target;
    memcpy(&target,r.scene+offsetof(FluidSim,scen)-SCENE_AT,sizeof target);
    set_obstacles(target.obs,target.n_obs);
    memcpy((uint8_t*)&sim+SCENE_AT,r.scene,sizeof r.scene);
    memcpy((uint8_t*)&sim+STAT_AT,r.summary,sizeof r.summary);
    g_audit=r.audit;
    cursor=r.event_pos;tick=r.date;edited=r.edit;last_legs=r.legs;
    emit_start=r.emit;nozzle_x=r.nozzle;
}
static uint32_t signature(void){
    Registers r;read_registers(&r);
    return xor_words(&r,sizeof r)^xor_words(sim.tiles,sizeof(*sim.tiles)*NCELLS)^
       xor_words(slotmap,N*4)^xor_words(sim.state_slab.blocks,NSTATE*sizeof(N4Block));
}
// The dormant suffix consists of repeated tiles. Check all 1792 bytes,
// including every APIC coefficient. Any exception extends the prefix.
static int prefix(void){
    int k=NCELLS-1;
    const FluidTile32 *last=sim.tiles+k;
    while(k>(sim.pour_cursor+31)/32&&
          !memcmp(sim.tiles+k-1,last,sizeof(*last)))--k;
    return k+1;
}
// Free drift is fl(x+fl(v*dt)). Its inverse recovers x directly when
// subtraction is exact, with a +/-1 ULP witness at a rounding ambiguity.
// Both directions are certified against the original transition. A true
// collision, insertion, rollback or non-bijective exception contributes
// a word only on the affected axis. Velocity, C and density remain lossy.
enum { LINKS=2, SPAN=(sizeof(Edge)+NCELLS*sizeof(FluidTile32)+4*N+NSTATE*(4+sizeof(N4Block)))&~127u, STALE=1u<<30 };
#ifndef LOBE
#define LOBE (SPAN/2)
#endif
_Static_assert(LOBE*2<=SPAN,"fixed two lobes");
static int wide;
typedef struct {
    Edge p;
    uint32_t paired,regular,rounded,residual,stale,legacy,words,encoded;
} Turn;
_Static_assert(sizeof(Turn)+N*(1+44+12+2)+NCELLS*8+NSTATE*(4+sizeof(N4Block)) <= SPAN,"fixed capacity");
typedef struct {
    uint16_t *map;
    uint8_t *code;
    uint32_t *body,*footer,*ids,*res;
    uint8_t *sparse;
} Axes;
static Turn *port;
static inline Turn *bond(int t){
    return (Turn*)((uint8_t*)port+(t==wide?0u:((unsigned)t%LINKS)*LOBE));
}
static inline Axes axes(Turn *q){
    Edge *p=&q->p;
    uint32_t n=p->tiles*32;
    Axes a;
    a.map=(uint16_t*)(q+1);
    a.code=(uint8_t*)(a.map+p->slots);
    a.footer=(uint32_t*)(a.code+n);
    a.ids=a.footer+2*p->tiles;
    a.body=a.ids+p->blocks;
    a.res=a.body+q->words;
    a.sparse=(uint8_t*)(a.res+q->residual);
    return a;
}
static inline size_t used(Turn *q){
    return (uintptr_t)axes(q).sparse-(uintptr_t)q+q->stale*sizeof(N4Block);
}
static void open_span(void){
    port=(Turn*)((arena+63u)&~63u);
    wide=-1;upper=(uintptr_t)port+SPAN;
    if(upper>OWNER_END)__builtin_trap();
    newest=oldest=primed=held_bytes=delta_writes=0;
    forward_count=inverse_count=redo_count=0;open_count++;
}
static void discard_future(void){
    while(newest>tick)held_bytes-=bond(--newest)->p.bytes;
}
static inline float lane_read(const FluidTile32 *t,unsigned l,unsigned k){
    float v;memcpy(&v,(const uint8_t*)t+(k*32+l)*4,4);return v;
}
static inline uint32_t lane_word(const FluidTile32 *t,unsigned l,unsigned k){
    uint32_t v;memcpy(&v,(const uint8_t*)t+(k*32+l)*4,4);return v;
}
static inline void set_lane(FluidTile32 *t,unsigned l,unsigned k,uint32_t v){
    memcpy((uint8_t*)t+(k*32+l)*4,&v,4);
}
static inline uint32_t bits(float f){uint32_t v;memcpy(&v,&f,4);return v;}
static inline float real(uint32_t v){float f;memcpy(&f,&v,4);return f;}
static inline int sealed(const FluidTile32 *t){
    return t->n3a_trit||t->dirty_flag||!sim.enable_n2_xor_diffs||!sim.enable_n3a_quiescence;
}

// C_a xor C_b is an involution. Move the sign to bit zero. The
// magnitude exponents tend to agree, but a jet crossing a binade must
// still be able to code all 32 bits. A 3 bit prefix selects the exact
// payload width. The reservoir is flushed in complete 32 bit words.
typedef struct {uint64_t buf;unsigned bits;uint32_t *ptr;} Stream;
static inline void put(Stream *r,uint32_t d){
    unsigned v=(d<<1)|(d>>31);
    unsigned n=v?32-__builtin_clz(v):0;
    unsigned tag=n==0?0:n<=20?1:n<=23?2:n<=24?3:n<=25?4:n<=26?5:n<=28?6:7;
    const uint8_t widths[8]={0,20,23,24,25,26,28,32};
    unsigned size=widths[tag]+3;
    // At most 31+35 bits. Consume the header before shifting the payload.
    r->buf|=(uint64_t)tag<<r->bits;r->bits+=3;
    if(r->bits>=32){*r->ptr++=(uint32_t)r->buf;r->buf>>=32;r->bits-=32;}
    r->buf|=(uint64_t)v<<r->bits;r->bits+=size-3;
    if(r->bits>=32){*r->ptr++=(uint32_t)r->buf;r->buf>>=32;r->bits-=32;}
}
static inline uint32_t take(Stream *r){
    if(r->bits<3){r->buf|=(uint64_t)*r->ptr++<<r->bits;r->bits+=32;}
    unsigned tag=r->buf&7;
    r->buf>>=3;r->bits-=3;
    const uint8_t widths[8]={0,20,23,24,25,26,28,32};
    unsigned n=widths[tag];
    if(r->bits<n){r->buf|=(uint64_t)*r->ptr++<<r->bits;r->bits+=32;}
    uint32_t v=r->buf&((1ull<<n)-1);
    r->buf>>=n;r->bits-=n;
    return (v>>1)|(v<<31);
}
static inline int pair(Turn *q,size_t room){
    Edge *p=&q->p;
    Axes a=axes(q);
    unsigned n=p->tiles*32;
    Stream stream={0,0,a.body};
    uintptr_t stop=(uintptr_t)q+room;
    if((uintptr_t)a.body>stop)return 0;
    // Three axes per lane. This temporary physically replaces a dead
    // voxel payload and is never allocated or consumed by playback.
    uint32_t *tmp=(uint32_t*)voxel_scratch(&sim,n*12);
    for(unsigned i=0;i<n;i++){
        if((uintptr_t)stream.ptr+48>stop)return 0;
        unsigned j=i;
        if(p->swap){
            j=slotmap[N+i];
            if(j>=n)__builtin_trap();
            a.map[i]=j;
        }
        const FluidTile32 *x=sim.tiles_alt+(i>>5),*y=sim.tiles+(j>>5);
        unsigned l=i&31,m=j&31;
        unsigned tag=((x->active[l]^y->active[m])<<6)|((x->band[l]^y->band[m])<<7);
        int paired=x->active[l]&&y->active[m];
        q->paired+=paired;
        for(unsigned k=0;k<3;k++){
            float vx=lane_read(y,m,k+3)*STEP_DT;
            float x0=lane_read(x,l,k),x1=lane_read(y,m,k);
            uint32_t e=bits(x0)-bits(x1-vx);
            if((e+1u)<=2u&&bits(x0+vx)==bits(x1)){
                if(e){tag|=(e==1?1u:2u)<<(2*k);q->rounded+=paired;}
                else q->regular+=paired;
            }else{
                tag|=3u<<(2*k);tmp[q->residual++]=bits(x0)^bits(x1);
            }
        }
        a.code[i]=tag;
        for(unsigned k=3;k<13;k++)put(&stream,lane_word(x,l,k)^lane_word(y,m,k));
    }
    for(unsigned i=0;i<p->tiles;i++){
        uint64_t x,y;
        memcpy(&x,&sim.tiles[i].hilbert_key,8);memcpy(&y,&sim.tiles_alt[i].hilbert_key,8);
        x^=y;memcpy(a.footer+i*2,&x,8);
    }
    if(stream.bits)*stream.ptr++=(uint32_t)stream.buf;
    q->words=stream.ptr-a.body;
    q->encoded=q->words*4;
    a=axes(q);
    if((uintptr_t)a.sparse>stop)return 0;
    memcpy(a.res,tmp,q->residual*4);
    // If both endpoints are actual N4 seals, one can re-evaluate the
    // exact target block. A quiescent tile can carry an older seal. It
    // alone needs the ordinary N2 correction. Never overwrite its state.
    a=axes(q);
    for(unsigned i=0;i<p->blocks;i++){
        unsigned b=sim.frame_diff.blk_idx[i],t=b>>3;
        if(!sealed(sim.tiles+t)||!sealed(sim.tiles_alt+(t<p->tiles?t:p->tiles-1))){
            if((uintptr_t)a.sparse+(q->stale+1)*sizeof(N4Block)>stop)return 0;
            memcpy(a.sparse+q->stale++*sizeof(N4Block),sim.frame_diff.xor_blk+i,sizeof(N4Block));
            b|=STALE;
        }
        a.ids[i]=b;
    }
    p->bytes=used(q);
    q->legacy=sizeof(Edge)+p->tiles*sizeof(FluidTile32)+(p->swap?sim.pour_cursor*4:0)+p->blocks*(sizeof(N4Block)+4);
    p->check=xor_words(q,p->bytes);
    return 1;
}
static int cross(int direction){
    const int back=direction<0;
    int at=tick-back;
    if(error||at<oldest||at>=newest)return 0;
    Turn *q=bond(at);
    Edge *p=&q->p;
    if(p->from!=(uint32_t)at||!p->tiles||p->tiles>NCELLS||p->swap>1||
       p->slots!=(p->swap?p->tiles*32:0)||p->blocks>NSTATE||q->stale>p->blocks||
       q->residual>p->tiles*96||p->bytes!=used(q)||p->bytes>(at==wide?SPAN:LOBE)||
       xor_words(q,p->bytes)||signature()!=(back?p->after:p->before)){
        error=6;return 0;
    }
    Axes a=axes(q);
    FluidTile32 *src=sim.tiles,*dst=p->swap?sim.tiles_alt:src;
    unsigned n=p->tiles*32,r=0;
    Stream stream={0,0,a.body};
    if(p->swap)detach_checkpoint(&sim);
    for(unsigned i=0;i<n;i++){
        unsigned j=p->swap?a.map[i]:i;
        if(j>=n){error=7;return 0;}
        if(p->swap&&back)sim.radix_cnt[j]=i;
        unsigned u=back?j:i,v=back?i:j;
        const FluidTile32 *x=src+(u>>5);FluidTile32 *y=dst+(v>>5);
        unsigned l=u&31,m=v&31;
        unsigned tag=a.code[i];
        uint32_t dv[3];dv[0]=take(&stream);dv[1]=take(&stream);dv[2]=take(&stream);
        for(unsigned k=0;k<3;k++){
            unsigned c=(tag>>(2*k))&3u;
            uint32_t value;
            if(c==3){
                if(r>=q->residual){error=7;return 0;}
                value=lane_word(x,l,k)^a.res[r++];
            }else{
                uint32_t vf=lane_word(x,l,k+3);
                if(!back)vf^=dv[k];
                float d=real(vf)*STEP_DT,position=lane_read(x,l,k);
                value=back?bits(position-d)+(c==1?1u:c==2?~0u:0u):bits(position+d);
            }
            set_lane(y,m,k,value);
        }
        for(unsigned k=3;k<6;k++)set_lane(y,m,k,lane_word(x,l,k)^dv[k-3]);
        for(unsigned k=6;k<13;k++)set_lane(y,m,k,lane_word(x,l,k)^take(&stream));
        y->active[m]=x->active[l]^((tag>>6)&1);
        y->band[m]=x->band[l]^(tag>>7);
    }
    if(stream.ptr!=a.body+q->words||r!=q->residual){error=7;return 0;}
    for(unsigned i=0;i<p->tiles;i++){
        uint64_t x,y;memcpy(&x,&src[i].hilbert_key,8);memcpy(&y,a.footer+i*2,8);
        if(p->swap)memset((uint8_t*)(dst+i)+offsetof(FluidTile32,hilbert_key)+8,0,56);
        x^=y;memcpy(&dst[i].hilbert_key,&x,8);
    }
    if(p->swap){
        sim.tiles=dst;sim.tiles_alt=src;rebind_checkpoint(&sim);
        for(unsigned i=0;i<n;i++)slotmap[i]=back?sim.radix_cnt[slotmap[i]]:a.map[slotmap[i]];
    }
    const FluidTile32 *last=dst+p->tiles-1;
    for(unsigned i=p->tiles;i<NCELLS;i++)
        if(memcmp(dst+i,last,sizeof(*last)))memcpy(dst+i,last,sizeof(*last));
    unsigned stale=0;
    for(unsigned i=0;i<p->blocks;i++){
        uint32_t block=a.ids[i],b=block&~STALE;
        if(b>=NSTATE){error=7;return 0;}
        N4Block *out=sim.state_slab.blocks+b;
        if(block&STALE){
            if(stale>=q->stale){error=7;return 0;}
            n4_xor_buffers(out,a.sparse+stale++*sizeof(N4Block),sizeof(N4Block));
        }else{
            FluidTile32 *t=dst+(b>>3);
            const float *channel=(const float*)((uint8_t*)t+128*(b&7));
            n4_encode_block(channel,sim.state_slab.base_id+b,t->n3a_trit,out);
        }
    }
    apply_registers(&p->reg);
    if(stale!=q->stale||signature()!=(back?p->before:p->after)){error=8;return 0;}
    if(back)inverse_count++;else redo_count++;
    return 1;
}
static int advance(int stress){
    if(error)return 0;
    if(tick<newest&&!stress)return cross(1);
    discard_future();
    if(!primed){fluid_pack_n4(&sim,1);primed=1;}
    Registers prior;read_registers(&prior);
    unsigned previous=tick,hash=signature();
    const FluidTile32 *old=sim.tiles;
    before_tiles=prefix();
    memcpy(sim.tiles_alt,sim.tiles,before_tiles*sizeof(*old));
    if(!advance_raw(stress))return 0;
    forward_count++;
    if(newest-oldest==LINKS)held_bytes-=bond(oldest++)->p.bytes;
    if(wide>=0){
        // A non-compressible step took both lobes. The next grant retires
        // it, leaving the ordinary immutable input route for earlier time.
        oldest=newest;held_bytes=0;wide=-1;
    }
    Turn *q=bond(previous);memset(q,0,sizeof(*q));Edge *p=&q->p;
    p->from=previous;p->before=hash;p->after=signature();p->swap=old!=sim.tiles;
    read_registers(&p->reg);n4_xor_buffers(&p->reg,&prior,sizeof prior);
    unsigned last=prefix();p->tiles=before_tiles>last?before_tiles:last;
    for(unsigned i=before_tiles;i<p->tiles;i++)sim.tiles_alt[i]=sim.tiles_alt[before_tiles-1];
    p->slots=p->swap?p->tiles*32:0;
    p->blocks=sim.frame_diff.n_active;
    if(!pair(q,LOBE)){
        // Capacity is an exact switch of inverse interval only. No word
        // is truncated. Every time remains reachable by the input route.
        Edge frozen=*p;oldest=newest;held_bytes=0;wide=previous;
        q=bond(previous);memset(q,0,sizeof(*q));p=&q->p;*p=frozen;
        if(!pair(q,SPAN)){error=10;return 0;}
    }
    held_bytes+=p->bytes;
    delta_writes+=p->bytes+before_tiles*sizeof(*old)*(p->swap?3:1);
    newest=tick;
    return 1;
}
API int fluid_span(void){return SPAN;}
API int fluid_floor(void){return oldest;}
API int fluid_frontier(void){return newest;}
API int fluid_forward_count(void){return forward_count;}
API int fluid_inverse_count(void){return inverse_count;}
API int fluid_redo_count(void){return redo_count;}
API int fluid_open_count(void){return open_count;}
API int fluid_delta_bytes(void){return held_bytes;}
API int fluid_delta_writes(void){return delta_writes;}
API int fluid_core_end(void){return arena;}
API int fluid_tiles(void){return (int)(uintptr_t)sim.tiles;}
API int fluid_seal(void){return (int)(uintptr_t)sim.state_slab.blocks;}
API int fluid_order(void){return (int)(uintptr_t)slotmap;}
API int fluid_overlay(int date){return date>=oldest&&date<newest?(int)(uintptr_t)bond(date):0;}
static int rebuilds,replay_steps;
API int fluid_rebuild_count(void){return rebuilds;}
API int fluid_replay_count(void){return replay_steps;}
API int fluid_turn(int date,int k){
    if(date<oldest||date>=newest)return -1;
    Turn *q=bond(date);Edge *p=&q->p;
    uint32_t values[]={p->bytes,q->legacy,q->paired,q->regular,q->rounded,q->residual,q->stale,
      sizeof(Turn),p->slots*2,p->tiles*32,q->encoded,p->tiles*8,p->blocks*4,q->residual*4,q->stale*sizeof(N4Block)};
    return k<0||k>=sizeof(values)/sizeof(*values)?-1:values[k];
}
