// Only the pre-kick fields enter face depth and velocity. Three rows
// of this band are enough to evaluate every adjacent transport and
// viscous contact. No mutable storage crosses a worker barrier.
struct SsStrip {
    int32_t d[BR_LAT_NX];
    float u[BR_LAT_NX];
    using I=int32_t __attribute__((vector_size(16)));
    using F=float __attribute__((vector_size(16)));
    using U=uint32_t __attribute__((vector_size(16)));
    static inline I read(const int32_t *p){I r;__builtin_memcpy(&r,p,sizeof r);return r;}
    template<int dir> inline void fill(const BrLatP *L,int z){
        if(z<0 || z>=BR_LAT_NZ-dir)return;
        const int32_t *flux=dir?L->fz:L->fx;
        const int stride=dir?BR_LAT_NX:1;
        const int n=BR_LAT_NX-(1-dir);
        int x=0;
        for(;x+4<=n;x+=4){
            const int a=z*BR_LAT_NX+x,b=a+stride;
            I l=read(L->b+a),r=read(L->b+b);
            I sa=l+read(L->w+a),sb=r+read(L->w+b);
            I h=l>r?l:r;
            I v=(sa>sb?sa:sb)-h;
            if(__builtin_reduce_or((U)(v-1)<(uint32_t)(ss_rise_bound-1))){
                for(int k=0;k<4;k++)if((uint32_t)(v[k]-1)<(uint32_t)(ss_rise_bound-1))
                    v[k]=ss_partial(L,a+k,b+k,h[k],v[k]);
            }
            __builtin_memcpy(d+x,&v,sizeof v);
            F w=__builtin_convertvector(read(flux+a),F)/__builtin_convertvector(v>420?v:(I){1,1,1,1},F);
            __builtin_memcpy(u+x,&w,sizeof w);
        }
        for(;x<n;x++){
            int a=z*BR_LAT_NX+x;
            d[x]=br_lat_face_depth(L,a,a+stride);
            u[x]=d[x]>420?(float)flux[a]/(float)d[x]:0.f;
        }
    }
    inline float vel(int x)const{return d[x]>41943?u[x]:0.f;}
    inline float visc(int x,float D,float v)const{
        if(d[x]<=420)return 0.f;
        const float f=(float)d[x];
        return (f<D?f:D)*(u[x]-v);
    }
};

// adjacent deep columns share the source surfaces and face depths for
// the limiter, foam transport, breaking and vorticity. the scalar law
// owns every edge, thin column, partial section and active limiter.
static inline bool ss_exchange4(const BrLatP *p,int i){
    using I=SsStrip::I;using F=SsStrip::F;using U=SsStrip::U;
    constexpr int row=BR_LAT_NX;
    const auto read=SsStrip::read;
    const auto real=[](I v){return __builtin_convertvector(v,F);};
    const I w=read(p->w+i),r=read(p->w+i+1),u=read(p->w+i+row),q=read(p->w+i+row+1);
    const I l=read(p->w+i-1),d=read(p->w+i-row);
    if(__builtin_reduce_or((w<=83886)|(r<=83886)|(u<=83886)|(q<=83886)|
                           (l<=4194)|(d<=4194)))return false;
    const I tx=read(p->tx+i),tz=read(p->tz+i),left=read(p->tx+i-1),down=read(p->tz+i-row);
    // four nonnegative terms fit in unsigned 32 bits on this branch.
    const auto wide=[](I v){return (U)v+0x3fffffffu>0x7ffffffeu;};
    if(__builtin_reduce_or(wide(tx)|wide(tz)|wide(left)|wide(down)))return false;
    const U out=(U)(tx>0?tx:0)+(U)(tz>0?tz:0)-(U)(left<0?left:0)-(U)(down<0?down:0);
    if(__builtin_reduce_or(out>(U)w))return false;
    const I b=read(p->b+i),br=read(p->b+i+1),bu=read(p->b+i+row),bq=read(p->b+i+row+1);
    const auto max=[](I x,I y){return x>y?x:y;};
    const I s=b+w,sr=br+r,su=bu+u,sq=bq+q;
    const I de=max(sr,sq)-max(br,bq),dw=max(s,su)-max(b,bu);
    const I dn=max(su,sq)-max(bu,bq),ds=max(s,sr)-max(b,br);
    const int limit=ss_rise_bound>41944?ss_rise_bound:41944;
    if(__builtin_reduce_or((de<limit)|(dw<limit)|(dn<limit)|(ds<limit)))return false;
    // the same four velocities now need neither another crest nor another rise.
    const F vo=(real(read(p->fz+i+1))/real(de)-real(read(p->fz+i))/real(dw))
              -(real(read(p->fx+i+row))/real(dn)-real(read(p->fx+i))/real(ds));
    const F iw=1.f/real(w);
    const F ux=.5f*(real(tx)+real(left))*iw,uz=.5f*(real(tz)+real(down))*iw;
    const auto mag=[](F x){return __builtin_elementwise_abs(x);};
    const F ax=mag(ux)>.5f?.5f:mag(ux),az=mag(uz)>.5f?.5f:mag(uz);
    const auto sample=[&](int j){F a;__builtin_memcpy(&a,p->foam+j,sizeof a);return a;};
    const auto interp=[&](int j){
        return (1.f-ax)*sample(j)+ax*(ux>0.f?sample(j-1):sample(j+1));
    };
    F f=(1.f-az)*interp(i)+az*(uz>0.f?interp(i-row):interp(i+row));
    const float dt=1.f/BR_LAT_RATE;
    f-=dt*(f*(1.f/3.2f)+(f>.4f?(f-.4f)*2.2f:0.f));
    const F si=real(s);
    F pw={};
    const auto power=[&](I sj){
        const F dh=mag(si-real(sj))*(1.f/BR_LAT_Q);
        const F ex=dh-BR_LAT_S0*BR_LAT_DX;
        pw=ex>0.f?pw+ex*dh:pw;
    };
    power(read(p->b+i-1)+l);power(sr);
    power(read(p->b+i-row)+d);power(su);
    pw*=.5f*BR_LAT_K1*9.81f*BR_LAT_RATE;
    const F brk=BR_LAT_KB*pw*dt;
    f=brk>0.f?f+(brk<1.f?brk:1.f)*(1.f-f):f;
    f=f>1.f?1.f:f;
    const I zero={};const uint64_t full=0x8000800080008000ULL;
    __builtin_memcpy(p->bq+i,&zero,sizeof zero);
    __builtin_memcpy(p->s+i,&full,sizeof full);
    __builtin_memcpy(p->nfoam+i,&f,sizeof f);
    __builtin_memcpy(p->vor+i,&vo,sizeof vo);
    return true;
}
