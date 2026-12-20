/* An interval of translated sheets has one signed excess q per sheet.
 * Keep the original mark and cache only q, in storage already released
 * by the pressure solve. A larger set of independent interventions can
 * evaluate any uncached coefficient directly from the same origin.
 */
static inline int one_shift(unsigned lane,uint64_t p,int dx,uint64_t t){
    if(!dx || p>=sites)return 0;
    uint64_t m=sites/2;
    int sign=lane&1?1:-1;
    if(!(p&1))return -2*dx*sign*(part_at(m,add(p/2,t,m))&1?-1:1);
    uint64_t x=sub(p/2,t,m);
    return dx*sign*((part_at(m,x)&1?-1:1)+(part_at(m,sub(x,1,m))&1?-1:1));
}
static int sheet_shift(Mark a,uint64_t t){
    if(a.sheet<POINT_END){
        uint64_t p=a.word>>8;
        return one_shift(a.lane,p,point(a.word)-local_strip(a.lane,a.sheet,p),t);
    }
    int q=0;
    for(unsigned c=0;c<D12;c++){
        uint64_t x=2*cut_at(sites/2,c),len=2*cut_at(sites/2,c+1)-x;
        uint64_t y=add(x,2*t+1,sites);
        int v=((a.word>>8)&1)?arc(a,sites,y,len)+arc(a,sites,add(y,2,sites),len)
                              :-2*arc(a,sites,sub(x,2*t,sites),len);
        q+=((a.lane+c)&1)?v:-v;
    }
    return q;
}
static inline int steering_shift(unsigned l,uint64_t t){
    uint64_t v=edits[l],p=v>>8;
    uint32_t s=actuator.sheet[l];
    return v && s<sheets && !covered(l,s,p)?one_shift(l,p,delta(v),t):0;
}
static inline int span_inside(unsigned a,unsigned b,unsigned lo,unsigned hi){
    unsigned x=a>lo?a:lo,y=b<hi?b:hi;
    return y>x?(int)(y-x):0;
}
// Exact signed perturbation over a half-open sheet address, independent
// of the camera, pressure scratch and admission of any previous step.
PORT int64_t ss_rod_band(unsigned lane,uint64_t step,unsigned lo,unsigned hi){
    if(lane>=LANES || sheets==1 || hi>sheets || lo>hi)return INT64_MIN;
    uint64_t t=step%(sites/2);
    uint32_t s=actuator.sheet[lane];
    int64_t sum=s>=lo && s<hi?steering_shift(lane,t):0;
    for(unsigned j=lower(lane,0,0);j<count && marks[j].lane==lane;j++){
        Mark a=marks[j];unsigned x=a.sheet&SHEET_MASK;
        int n=span_inside(x,x+width_of(a.sheet),lo,hi);
        if(n)sum+=(int64_t)n*sheet_shift(a,t);
    }
    return sum;
}
int ss_contact_bands(void){
    if(sheets==1 || !head)return 0;
    // A quiet contact plane has no residual. Inspect the actual actuators,
    // including a child or a just-restored visit, before touching scratch.
    if(!count && !any_actuator_active())return 0;
    ContactBands *b=ss_water_bands();
    uint64_t t=(head-1)%(sites/2);
    uint32_t j=0,any=count;
    for(unsigned l=0;l<LANES;l++){
        b->start[l]=j;
        int p=lane_has_actuator(l)?steering_shift(l,t):0;
        b->port[l]=p;
        any|=(uint32_t)p;
        if(lane_has_marks(l)){
            while(j<count && marks[j].lane==l){
                if(j<SS_BAND_COEFFICIENTS)b->q[j]=sheet_shift(marks[j],t);
                j++;
            }
        }
    }
    b->start[LANES]=j;
    return !!any;
}
typedef struct { int64_t total,first,local; } BandSum;
static inline void intersect_band(BandSum *r,unsigned s,unsigned e,int v,
                                   unsigned a,unsigned b,unsigned lo,unsigned hi){
    if(!v || e<=a || s>=b)return;
    unsigned u=s>a?s:a,z=e<b?e:b;
    int64_t amount=(int64_t)v*(z-u);
    r->total+=amount;
    r->first+=amount*((int)(u+z)-(int)(a+b));
    r->local+=(int64_t)v*span_inside(u,z,lo,hi);
}
/* Equal support spheres at distance d cut a cap at cos(theta)=d/h.
 * Project the cap onto the material axis. Use the complete set of
 * intersected sheets, then remove the constant and linear parts of
 * that forcing already represented by bulk and shear. At midpoint
 * coordinate z_i=2i+1-N, E(z)=0 and E(z^2)=(N^2-1)/3 exactly.
 * The normal is reversed at the other parcel. Its independent cap
 * enters the same relative velocity and the same viscous heat law. */
float ss_contact_residual(unsigned parcel,float y,float q){
    // The last rounded separation can lie outside a tangential cap.
    if(q<=0.f)return 0;
    unsigned lane=parcel%LANES;
    const ContactBands *p=ss_water_bands();
    unsigned start=p->start[lane],end=p->start[lane+1];
    if(start==end && !p->port[lane])return 0;
    unsigned n=sheets/PARCELS,a=(parcel/LANES)*n,b=a+n;
    double c=1.-q,v=y>1?1:y< -1?-1:y;
    double r=__builtin_sqrt((1.-v*v)*(1.-c*c));
    double left=v<=-c?-1:v*c-r,right=v>=c?1:v*c+r;
    unsigned low=(unsigned)((left+1.)*(.5*n));
    unsigned high=(unsigned)__builtin_ceil((right+1.)*(.5*n));
    if(high>n)high=n;
    if(low>=high || (!low && high==n))return 0;
    BandSum w={0};
    unsigned s=actuator.sheet[lane];
    intersect_band(&w,s,s+1,p->port[lane],a,b,a+low,a+high);
    for(unsigned j=start;j<end;j++){
        Mark m=marks[j];
        unsigned x=m.sheet&SHEET_MASK;
        int z=j<SS_BAND_COEFFICIENTS?p->q[j]:sheet_shift(m,(head-1)%(sites/2));
        intersect_band(&w,x,x+width_of(m.sheet),z,a,b,a+low,a+high);
    }
    double mean=(int)(low+high)-(int)n;
    double affine=(double)w.total+3.*w.first*mean/((double)n*n-1.);
    return (float)(((double)w.local*n/(high-low)-affine)*(4./4096.));
}
