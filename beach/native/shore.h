/* The pressure solver uses a cell average of the same heel, arch, ball
 * and toe lobes as picking. Work only over their compact supports. */
struct ShoreBed {
    BrFootprint prints[BR_MAX_FOOTPRINTS];
    float keep[BR_MAX_FOOTPRINTS];
    uint32_t n;
    float x0,z0;
};
static ShoreBed shore;
struct ShoreBox { int x0,x1,z0,z1; };
static ShoreBox shore_box(const BrLatP *p,const BrFootprint *f) {
    const float r=1.9f*f->radius;
    int x0=(int)floorf((f->x-r-p->x0)*BR_LAT_INV_DX);
    int z0=(int)floorf((f->z-r-p->z0)*BR_LAT_INV_DX);
    int x1=(int)floorf((f->x+r-p->x0)*BR_LAT_INV_DX)+1;
    int z1=(int)floorf((f->z+r-p->z0)*BR_LAT_INV_DX)+1;
    return {x0<0?0:x0,x1>BR_LAT_NX?BR_LAT_NX:x1,z0<0?0:z0,z1>BR_LAT_NZ?BR_LAT_NZ:z1};
}
static void shore_base(BrLatP *p,const BrFootprint *f){
    ShoreBox b=shore_box(p,f);
    for(int z=b.z0;z<b.z1;z++)for(int x=b.x0;x<b.x1;x++){
        const float cx=p->x0+(x+.5f)*BR_LAT_DX, cz=p->z0+(z+.5f)*BR_LAT_DX;
        p->b[z*BR_LAT_NX+x]=(int32_t)floorf(br_sand_macro(cx,cz,NULL,NULL)*BR_LAT_Q+.5f);
    }
}
static void shore_stamp(BrLatP *p,const BrWorldState *ws,uint32_t j,
                        int direction=1,float previous=0.f){
    const float keep=direction<0?previous:br_fp_keep(j);
    if(keep<=0)return;
    const ShoreBox b=shore_box(p,ws->footprints+j);
    // Keep the full stride for heading. Integrate each stamp separately.
    // For a deposit preserve its crown and balance the surrounding cut.
    const int sign=ws->footprints[j].depth<0?-1:1;
    const int polarity=direction*sign;
    int64_t cut=0,rim=0;
    // bq is still part of the last water exchange. The rate in rec[2]
    // needs it even when the bed changes without a physical step.
    // Keep ordinary strides local. For a larger print integrate twice
    // over the same support, with no allocation or truncation.
    if(ws->footprints[j].depth==0 || b.x1<=b.x0 || b.z1<=b.z0)return;
    int32_t relief[256];
    const bool local=(b.x1-b.x0)*(b.z1-b.z0)<=256;
    SsDropBed *drop=sign<0?&ss_drop_bed(p,ws->footprints+j):nullptr;
    const auto lobe=[&](int x,int z) {
        float dh=0;
        if(sign<0){
            dh=-ws->footprints[j].depth*keep*drop->at(x,z);
            return -(int32_t)floorf(dh*BR_LAT_Q+.5f);
        }
        for(int v=0;v<2;v++)for(int u=0;u<2;u++){
            const float cx=p->x0+(x+.25f+.5f*u)*BR_LAT_DX;
            const float cz=p->z0+(z+.25f+.5f*v)*BR_LAT_DX;
            dh+=ss_stamp_dh(j,keep,cx,cz,ws,NULL);
        }
        return (int32_t)floorf(dh*(BR_LAT_Q*.25f)+.5f);
    };
    int cursor=0;
    for(int z=b.z0;z<b.z1;z++)for(int x=b.x0;x<b.x1;x++){
        const int32_t q=lobe(x,z);
        if(local)relief[cursor++]=q;
        if(q<0)cut-=q;else rim+=q;
    }
    if(!rim || !cut)return;
    // Integer error diffusion deposits exactly the removed volume, even
    // when the final lobe straddles the periodic or open grid boundary.
    int64_t residual=rim/2;
    cursor=0;
    for(int z=b.z0;z<b.z1;z++)for(int x=b.x0;x<b.x1;x++){
        const int i=z*BR_LAT_NX+x;
        const int32_t q=local ? relief[cursor++] : lobe(x,z);
        if(q<=0)p->b[i]+=polarity*q;
        else {
            residual+=cut*q;
            p->b[i]+=polarity*(int32_t)(residual/rim);
            residual%=rim;
        }
    }
}
// Only endpoints in a restored or applied footprint can raise the
// global bound. The opposite endpoint lies two cells away. Retaining a
// previous maximum is conservative: the additional exact section calls
// above the actual half-rise all return the same depth.
static void shore_raise(const BrLatP *p,const BrFootprint *f){
    ShoreBox b=shore_box(p,f);
    const int32_t *bed=p->b;
    int32_t r=ss_rise_bound;
    for(int z=b.z0;z<b.z1;z++)for(int x=b.x0;x<b.x1;x++){
        const int i=z*BR_LAT_NX+x;
        const auto survey=[&](int j){
            const int d=__builtin_abs(bed[i]-bed[j])/4;
            if(d>r)r=d;
        };
        if(x>=2)survey(i-2);
        if(x+2<BR_LAT_NX)survey(i+2);
        if(z>=2)survey(i-2*BR_LAT_NX);
        if(z+2<BR_LAT_NZ)survey(i+2*BR_LAT_NX);
    }
    ss_rise_bound=r;
}
static void shore_project(BrLattice *h,const BrWorldState *ws,bool force=false){
    BrLatP *p=&h->p;
    const uint32_t n=ws->n_footprints;
    const bool same=!force && shore.n==n && shore.x0==p->x0 && shore.z0==p->z0 &&
                    !memcmp(shore.prints,ws->footprints,n*sizeof(BrFootprint));
    if(same){
        if(!memcmp(shore.keep,br_h_fpk.keep,n*sizeof(float)))return;
        // The bed is an integer sum of separately balanced stamps.
        // Subtract exactly the previous contribution of each washing
        // stamp, then add its new one. Leave every other contact intact.
        for(uint32_t i=0;i<n;i++)if(shore.keep[i]!=br_h_fpk.keep[i]){
            shore_stamp(p,ws,i,-1,shore.keep[i]);
            shore_stamp(p,ws,i);
        }
        for(uint32_t i=0;i<n;i++)if(shore.keep[i]!=br_h_fpk.keep[i])
            shore_raise(p,ws->footprints+i);
        memcpy(shore.keep,br_h_fpk.keep,n*sizeof(float));
        return;
    }
    // Erase only the old support, then recompose overlapping prints.
    for(uint32_t i=0;i<shore.n;i++)shore_base(p,shore.prints+i);
    for(uint32_t i=0;i<n;i++)shore_base(p,ws->footprints+i);
    for(uint32_t i=0;i<n;i++)shore_stamp(p,ws,i);
    if(force || shore.x0!=p->x0 || shore.z0!=p->z0 || ss_rise_bound==0x7fffffff)
        ss_survey(p->b);
    else {
        for(uint32_t i=0;i<shore.n;i++)shore_raise(p,shore.prints+i);
        for(uint32_t i=0;i<n;i++)shore_raise(p,ws->footprints+i);
    }
    shore.n=n;shore.x0=p->x0;shore.z0=p->z0;
    memcpy(shore.prints,ws->footprints,n*sizeof(BrFootprint));
    memcpy(shore.keep,br_h_fpk.keep,n*sizeof(float));
}
// Restore the bed at the saved date. The incoming request can already
// contain later positions. Matching those here would reset the wash
// of the previous positions before their final kicks are replayed.
static void shore_restore(){
    BrWorldState old=g_ws;
    old.n_footprints=br_fp_n_seen;
    __builtin_memcpy(old.footprints,br_fp_seen,sizeof br_fp_seen);
    shore_project(&br_lat,&old);
}
static void shore_tick(BrLattice *h,const BrWorldState *ws){
    br_fp_wash(h,ws,1,0);
    shore_project(h,ws);
}
// The helper bands exchange just one integer probe per active print
// through the existing first-phase barrier, regardless of band ownership.
SS_EXPORT int32_t ss_shore_cell(uint32_t j){
    if(j>=g_ws.n_footprints)return -1;
    const BrFootprint *f=g_ws.footprints+j;
    int x=(int)floorf((f->x-br_lat.p.x0)*BR_LAT_INV_DX);
    int z=(int)floorf((f->z-br_lat.p.z0)*BR_LAT_INV_DX);
    return x>=0 && x<BR_LAT_NX && z>=0 && z<BR_LAT_NZ?z*BR_LAT_NX+x:-1;
}
SS_EXPORT void ss_shore_start(int helper){
    if(helper){
        br_fp_n_seen=g_ws.n_footprints;
        memcpy(br_fp_seen,g_ws.footprints,br_fp_n_seen*sizeof(BrFootprint));
        memcpy(br_fp_seen_keep,br_h_fpk.keep,br_fp_n_seen*sizeof(float));
    }else br_fp_wash(&br_lat,&g_ws,0,0);
    shore_project(&br_lat,&g_ws);
}
SS_EXPORT void ss_shore_tick(){
#ifdef __wasm__
    remember_shore();
#endif
    shore_tick(&br_lat,&g_ws);
}
