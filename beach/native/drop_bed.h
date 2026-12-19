// The local integral depends on geometry alone. Retention changes every
// tick, so keep the unit-height weights, never a snapshot of the bed.
// A larger disk uses exactly the same face integral without a size limit.
struct SsDropBed {
    float x,z,r,ox,oz;
    int x0,z0,x1,z1;
    float cell[256];
    bool local;
    // (1-s)^3 (1-5s) = div((x,z) (1-s)^4 / 2), s=x*x+z*z.
    // A disk inside a single cell has zero net volume. Only descendants
    // reaching a face need a visit. Neighbours use the same face flux.
    static double primitive(double t,double c){
        const double u=t*t;
        return t*(c*c*c*c+u*(-(4./3.)*c*c*c+u*((6./5.)*c*c+u*(-(4./7.)*c+u/9.))));
    }
    // Distances in radii. axis=0 integrates along z, axis=1 along x.
    static double face(double d,double lo,double hi,unsigned axis,uint32_t key,int levels){
        if(d<=-1.||d>=1.||d==0.||lo>=1.||hi<=-1.)return 0.;
        const double c=1.-d*d,span=__builtin_sqrt(c);
        if(lo>=span||hi<=-span)return 0.;
        double flux=.5*d*(primitive(hi<span?hi:span,c)-primitive(lo>-span?lo:-span,c));
        if(levels==1)return flux;
        // Children are addressed in their parent's folded quadrant. A
        // reflection across the normal changes the sign of the flux.
        const double scale=.285f;
        const double absD=d<0.?-d:d;
        if(absD<.014||absD>.679)return flux;
        for(unsigned side=0;side<2;side++){
            const double a=side?-hi:lo,b=side?-lo:hi;
            if(b<.014||a>.679)continue;
            const unsigned child=((d<0.?1u:0u)<<axis)|(side<<(1-axis));
            const uint32_t k=(key^(key>>16u)^child)*0x7feb352du+0x9e3779b9u;
            const double shift=.300f+float((k>>(8+8*axis))&31u)*.003f;
            const double along=.300f+float((k>>(16-8*axis))&31u)*.003f;
            const double gain=.28f+float((k>>24u)&31u)*.004f;
            flux+=(d<0.?-gain:gain)*scale*scale*
                face((absD-shift)/scale,(a-along)/scale,(b-along)/scale,axis,k,levels-1);
        }
        return flux;
    }
    int depth(double cells)const{
        // Absolute area of the root is bounded by its enclosing square.
        // Per generation 4*.285^2*.404 < .132. Include the whole tail
        // down to 2^-38 of unit height, well below one Q10.22 step.
        int n=1;
        double tail=4.*cells*cells*.132/(1.-.132);
        while(tail>0x1p-38){tail*=.132;++n;}
        return n;
    }
    uint32_t address()const{
        return uint32_t(int(x*2048.f))*0x85ebca6bu^uint32_t(int(z*2048.f))*0xc2b2ae35u
                          ^uint32_t(int(r*4096.f))*0x9e3779b9u;
    }
    float integrate(int i,int j)const{
        const uint32_t key=address();
        const double R=1.9f*r, cells=R/BR_LAT_DX;
        const double a=(double(ox)-x+i*double(BR_LAT_DX))/R,b=(double(ox)-x+(i+1)*double(BR_LAT_DX))/R;
        const double c=(double(oz)-z+j*double(BR_LAT_DX))/R,d=(double(oz)-z+(j+1)*double(BR_LAT_DX))/R;
        const int levels=depth(cells);
        return cells*cells*((face(b,c,d,0,key,levels)-face(a,c,d,0,key,levels))+
                            (face(d,a,b,1,key,levels)-face(c,a,b,1,key,levels)));
    }
    int offset(int i,int j)const{return (j-z0)*(x1-x0)+i-x0;}
    float at(int i,int j)const{return local?cell[offset(i,j)]:integrate(i,j);}
    void prepare(const BrLatP *p,const BrFootprint *f){
        if(x==f->x&&z==f->z&&r==f->radius&&ox==p->x0&&oz==p->z0)return;
        x=f->x;z=f->z;r=f->radius;ox=p->x0;oz=p->z0;
        float support=1.9f*r;
        x0=(int)floorf((x-support-ox)*BR_LAT_INV_DX);
        z0=(int)floorf((z-support-oz)*BR_LAT_INV_DX);
        x1=(int)floorf((x+support-ox)*BR_LAT_INV_DX)+1;
        z1=(int)floorf((z+support-oz)*BR_LAT_INV_DX)+1;
        if(x0<0)x0=0;
        if(z0<0)z0=0;
        if(x1>BR_LAT_NX)x1=BR_LAT_NX;
        if(z1>BR_LAT_NZ)z1=BR_LAT_NZ;
        local=x0<x1&&z0<z1&&(x1-x0)*(z1-z0)<=256;
        if(!local)return;
        // Reuse each shared edge once. The row is transient. Only the
        // existing unit coefficients survive a change of wash or time.
        const double R=1.9f*r, cells=R/BR_LAT_DX;
        const int levels=depth(cells);
        const uint32_t key=address();
        double row[256];
        for(int j=z0;j<z1;j++){
            const double c=(double(oz)-z+j*double(BR_LAT_DX))/R,d=(double(oz)-z+(j+1)*double(BR_LAT_DX))/R;
            double left=face((double(ox)-x+x0*double(BR_LAT_DX))/R,c,d,0,key,levels);
            for(int i=x0;i<x1;i++){
                const double a=(double(ox)-x+i*double(BR_LAT_DX))/R,b=(double(ox)-x+(i+1)*double(BR_LAT_DX))/R;
                const double right=face(b,c,d,0,key,levels);
                const double bottom=j==z0?face(c,a,b,1,key,levels):row[i-x0];
                const double top=face(d,a,b,1,key,levels);
                cell[offset(i,j)]=float(cells*cells*((right-left)+(top-bottom)));
                left=right;
                row[i-x0]=top;
            }
        }
    }
    float water(const BrLattice *h,const BrFootprint *f){
        prepare(&h->p,f);
        float mass=0,wet=0;
        // Each wet part of the raised body contributes its own capped
        // exposure. A single dry centre cannot protect an immersed edge.
        for(int j=z0;j<z1;j++)for(int i=x0;i<x1;i++){
            const float a=at(i,j);
            if(a<=0.f)continue;
            const float w=h->w[j*BR_LAT_NX+i]*(1.f/BR_LAT_Q);
            mass+=a;
            if(w>.01f)wet+=a*br_sat(w*30.f);
        }
        return mass>0.f?wet/mass:0.f;
    }
};
static uint64_t ss_drop_bed_valid = 0ULL;
static uint64_t ss_drop_bed_ref = 0ULL;
static uint32_t ss_drop_bed_hand = 0u;
struct SsDropBedCache {
    SsDropBed slots[64];
    SsDropBed &operator()(const BrLatP *p,const BrFootprint *f){
        const uint32_t h = uint32_t(int(f->x*2048.f))*0x85ebca6bu
                         ^ uint32_t(int(f->z*2048.f))*0xc2b2ae35u
                         ^ uint32_t(int(f->radius*4096.f))*0x9e3779b9u;
        const uint32_t base = (h ^ (h >> 16u) ^ (h >> 24u)) & 63u;
        for(uint32_t k=0u;k<64u;k++){
            const uint32_t idx=(base+k)&63u;
            const uint64_t bit=1ULL<<idx;
            if((ss_drop_bed_valid&bit) &&
               slots[idx].x==f->x && slots[idx].z==f->z &&
               slots[idx].r==f->radius &&
               slots[idx].ox==p->x0 && slots[idx].oz==p->z0){
                ss_drop_bed_ref|=bit;
                return slots[idx];
            }
        }
        uint32_t victim=base;
        if(ss_drop_bed_valid==~0ULL){
            for(;;){
                const uint32_t idx=ss_drop_bed_hand&63u;
                ss_drop_bed_hand=(idx+1u)&63u;
                const uint64_t bit=1ULL<<idx;
                if(ss_drop_bed_ref&bit)ss_drop_bed_ref&=~bit;
                else{victim=idx;break;}
            }
        }else if(ss_drop_bed_valid&(1ULL<<victim)){
            for(uint32_t k=0u;k<64u;k++){
                const uint32_t idx=(base+k)&63u;
                if(!(ss_drop_bed_valid&(1ULL<<idx))){victim=idx;break;}
            }
        }
        ss_drop_bed_valid|=(1ULL<<victim);
        ss_drop_bed_ref|=(1ULL<<victim);
        slots[victim].r=-1.f;
        slots[victim].prepare(p,f);
        return slots[victim];
    }
};
static SsDropBedCache ss_drop_bed;
static_assert(sizeof(ss_drop_bed)==64*sizeof(SsDropBed));
