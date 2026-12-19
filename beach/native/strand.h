// One contact per owned MAC face. All lengths are Q10.22 metres.
// Geometry is reconstructed from the actual, volume-conserving bed after
// the current wash and stamp. No state, per-face table or history.
static inline int32_t ss_crest(const BrLatP *L,int a,int b){
    return L->b[a]>L->b[b]?L->b[a]:L->b[b];
}
static inline int32_t ss_half_rise(const BrLatP *L,int a,int b,int32_t h){
    int stride=1;
    if(b-a==1||a-b==1){
        if(a<BR_LAT_NX||a>=BR_LAT_CELLS-BR_LAT_NX)return 0;
        stride=BR_LAT_NX;
    }else if(a%BR_LAT_NX==0||a%BR_LAT_NX==BR_LAT_NX-1)return 0;
    const int32_t l=ss_crest(L,a-stride,b-stride),r=ss_crest(L,a+stride,b+stride);
    int32_t s=(r-l)/4;
    if(r>h&&h>l){if(s>r-h)s=r-h;return s>h-l?h-l:s;}
    if(r<h&&h<l){if(s<r-h)s=r-h;return s<h-l?h-l:s;}
    return 0;
}
// Integral of max(0,d-rise*(2*v-1)) over a face of unit width.
// When the toe alone is wet, its section is a triangle, rounded once.
static inline int32_t ss_section(int32_t d,int32_t rise){
    const int32_t r=rise<0?-rise:rise;
    if(d<=-r)return 0;
    if(d>=r)return d;
    int64_t u=(int64_t)d+r;
    return (int32_t)((u*u+2*(int64_t)r)/(4*(int64_t)r));
}
// max is 1-Lipschitz in the infinity norm. Thus every transverse
// half-rise is bounded by a quarter of the largest two-cell bed
// difference in either direction. Certify the edited bed once, then
// whole wet faces take an exact constant-depth fast path.
static int32_t ss_rise_bound=0x7fffffff;
static void ss_survey(const int32_t *b){
    int32_t r=0;
    for(int z=0;z<BR_LAT_NZ;z++){
        const int32_t *line=b+z*BR_LAT_NX;
        for(int x=0;x<BR_LAT_NX-2;x++){
            int32_t v=__builtin_abs(line[x+2]-line[x]);
            if(v>r)r=v;
        }
    }
    for(int i=0;i<BR_LAT_CELLS-2*BR_LAT_NX;i++){
        int32_t v=__builtin_abs(b[i+2*BR_LAT_NX]-b[i]);
        if(v>r)r=v;
    }
    ss_rise_bound=r<4?1:r/4;
}
static __attribute__((noinline)) int32_t ss_partial(const BrLatP *L,int a,int b,int32_t h,int32_t d){
    return ss_section(d,ss_half_rise(L,a,b,h));
}
static inline __attribute__((always_inline)) int32_t ss_mobile(const BrLatP *L,int a,int b,int32_t level){
    const int32_t h=ss_crest(L,a,b),d=level-h;
    // A blocked donor cannot drain merely because the dry landward
    // cell's centre is above a level lake.
    if((uint32_t)(d-1)>=(uint32_t)(ss_rise_bound-1))return d;
    return ss_partial(L,a,b,h,d);
}
static inline __attribute__((always_inline)) int32_t br_lat_face_depth(const BrLatP *L,int a,int b){
    const int32_t sa=L->b[a]+L->w[a],sb=L->b[b]+L->w[b];
    return ss_mobile(L,a,b,sa>sb?sa:sb);
}
// Reflect dry high sand in the curvature stencil. A horizontal lake
// touching a slope then has zero curvature at its final wetted cell.
static inline int32_t ss_neighbour(const BrLatP *L,int i,int32_t c){
    int32_t s=L->b[i]+L->w[i];
    return L->w[i]<=0&&s>c?c:s;
}
