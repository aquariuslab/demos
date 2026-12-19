// Logical channels 0,1,5,6 form the optical RGBA plane, 3,4 the flow
// plane. Keep rate and curvature (2,7) together for the native sampler.
// All three views are disjoint and cover the original eight words.
static_assert(BR_LAT_REC == 8);
#ifdef __wasm__
static bool br_planes = false;
#endif
static inline int br_rec_offset(int i, int k) {
#ifdef __wasm__
    if (br_planes) {
        if (k == 0 || k == 1) return 4 * i + k;
        if (k == 5 || k == 6) return 4 * i + k - 3;
        if (k == 3 || k == 4) return BR_LAT_CELLS * 4 + 2 * i + k - 3;
        return BR_LAT_CELLS * 6 + 2 * i + (k == 7);
    }
#endif
    return BR_LAT_REC * i + k;
}

#ifdef __wasm__
// share the overlapping columns of adjacent four-centre tents. each output
// still accumulates all 289 products in its original row-major order.
// the scalar and native references retain their independent traversal.
struct ShoreRoll {
    using I = int32_t __attribute__((vector_size(16)));
    using F = float __attribute__((vector_size(16)));
    static constexpr int groups = 3;
    int start = 0, end = 0;
    F sums[groups], foam[groups];
    static inline I integers(const int32_t *p){
        I a;__builtin_memcpy(&a,p,sizeof a);return a;
    }
    static inline F real(I a){return __builtin_convertvector(a,F);}
    template<int R,int N,class Fields>
    __attribute__((always_inline)) inline void gather(const Fields *p,int i) {
        F surface[N],s[N]={},f[N]={};
        for(int q=0;q<N;q++)
            surface[q]=real(integers(p->b+i+4*q))*(1.f/BR_LAT_Q)+
                        real(integers(p->w+i+4*q))*(1.f/BR_LAT_Q);
        for(int dz=-R;dz<=R;dz++){
            const int wz=R+1-(dz<0?-dz:dz);
#pragma clang loop unroll(full)
            for(int dx=-R;dx<=R+4*(N-1);dx++){
                const int j=i+dz*BR_LAT_NX+dx;
                const I w=integers(p->w+j);
                const F level=real(w+integers(p->b+j))*(1.f/BR_LAT_Q);
                F excess;__builtin_memcpy(&excess,p->foam+j,sizeof excess);
                excess-=.34f;
                excess=excess>0.f?excess:0.f;
#pragma clang loop unroll(full)
                for(int q=0;q<N;q++){
                    const int d=dx-4*q;
                    if(d>=-R && d<=R){
                        const float k=(float)(wz*(R+1-(d<0?-d:d)));
                        s[q]+=k*((w>4194)?level:surface[q]);
                        f[q]+=k*excess;
                    }
                }
            }
        }
        for(int q=0;q<N;q++){sums[q]=s[q];foam[q]=f[q];}
        start=i;end=i+4*N;
    }
    template<int R,class Fields>
    inline void read(const Fields *p,int i,float &sum,float &fsum) {
        static_assert((R+1)*(R+1)*(R+1)*(R+1)<16777216);
        if(i>=end){
            if(i%BR_LAT_NX+4*groups<=BR_LAT_NX-R)gather<R,groups>(p,i);
            else gather<R,1>(p,i);
        }
        const unsigned d=i-start;
        sum=sums[d>>2][d&3];fsum=foam[d>>2][d&3];
    }
};
#endif
