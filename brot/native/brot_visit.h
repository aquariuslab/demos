/* A resident N2 child of Brot's live 68-word port. All offsets are word
   indices inside the parent. A signed clock step has no overlay. The third
   bank of the existing 204-word register port holds the immutable origin.
   Use this visit or the legacy ss_v12_transition on one port, never both. */
#ifndef AQ_VISIT_H
#define AQ_VISIT_H
#include <stdint.h>
#ifndef SS_EXPORT
#define SS_EXPORT __attribute__((visibility("default")))
#endif
typedef uint32_t BWord;
enum { B_USED, B_HEAD, B_REDO, B_TIP, B_END, B_START, B_EDGES, B_PIN, B_PINS, B_HI_START, B_HI_END, B_HI_AT, B_RESERVED=12 };
enum { B_PARENT, B_FORWARD, B_STEP, B_MASK, B_DATA=B_MASK+3 };
enum { B_OLDER, B_SAVED_HEAD, B_SAVED_END, B_SAVED_START, B_TICKET_SIZE };
enum { B_CLOCK=67, B_WORDS=68, B_MAX_EDGE=B_DATA+B_CLOCK,
       B_MAX_NEW=2*79+B_TICKET_SIZE+2 };

/* Keep word 67 compatible. Three spare header words lift the live,
   initial and final coordinates to signed safe integers. In each edge
   the top three bits identify its type, the low three remain XOR bits,
   and 23 middle bits carry the signed end epoch. A phase record already
   has an unused word for its start epoch. Only wide tickets need extra
   space. All offsets remain relative to the same memory. */
typedef int64_t BrTime;
#define BR_LIMIT INT64_C(9007199254740991)
#define BR_REL UINT32_C(0x04000000)
#define BR_TAG UINT32_C(0xe0000000)
#define BR_WIDE UINT32_C(0x80000000)
#define BR_CHART UINT32_C(0xc0000000)
#define BR_CHART_CAP 512u
#define BR_CHART_MAGIC UINT32_C(0x44434854)

/* Reversible child-chart descriptor bound to the live visit port.
   Holds the active serialized 128-bit parent boundary seal stack (depth 0 => 4 words). */
static BWord br_chart_buf[BR_CHART_CAP];
static BWord br_chart_next[BR_CHART_CAP];
static BWord br_chart_origin[BR_CHART_CAP];
static BWord br_chart_len = 4u;
static BWord br_chart_origin_len = 4u;

SS_EXPORT BWord *br_visit_chart_ptr(void){return br_chart_buf;}
SS_EXPORT BWord *br_visit_chart_next_ptr(void){return br_chart_next;}
SS_EXPORT BWord br_visit_chart_len(void){return br_chart_len;}
SS_EXPORT int br_visit_chart_load(const BWord *src,BWord len){
    if(len<4u || len>BR_CHART_CAP || src[0]!=BR_CHART_MAGIC || src[1]!=1u)return 0;
    for(BWord i=0;i<BR_CHART_CAP;i++)br_chart_buf[i]=i<len?src[i]:0u;
    br_chart_len=len;
    return 1;
}
static inline BrTime br_join(BWord lo,BWord hi){
    return (BrTime)(int32_t)hi*INT64_C(4294967296)+lo;
}
static inline BWord br_hi(BrTime t){return (BWord)((uint64_t)t>>32);}
static inline BrTime br_at(const BWord *v,const BWord *r){return br_join(r[B_CLOCK],v[B_HI_AT]);}
static inline BrTime br_start(const BWord *v){return br_join(v[B_START],v[B_HI_START]);}
static inline BrTime br_tip(const BWord *v){return br_join(v[B_END],v[B_HI_END]);}
static inline void br_move(BWord *v,BWord *r,BrTime t){
    r[B_CLOCK]=(BWord)t;v[B_HI_AT]=br_hi(t);
}
static inline void br_publish(BWord *v,const BWord *r){
    v[B_END]=r[B_CLOCK];v[B_HI_END]=v[B_HI_AT];
}
static inline BrTime br_stop(const BWord *e){
    BWord u=(e[B_MASK+2]>>3)&0x7fffffu;
    return br_join(e[B_STEP],(u^0x400000u)-0x400000u);
}
static inline void br_set_stop(BWord *e,BrTime t){
    e[B_STEP]=(BWord)t;
    e[B_MASK+2]=(e[B_MASK+2]&(BR_TAG|BR_REL|7u))|((br_hi(t)&0x7fffffu)<<3);
}
static inline BWord br_tag(const BWord *e){return e[B_MASK+2]&BR_TAG;}
static inline BWord br_saved(const BWord *p){return p[B_SAVED_HEAD]&~BR_WIDE;}
static inline BrTime br_saved_time(const BWord *p,unsigned start){
    BWord lo=p[B_SAVED_END+start];
    return p[B_SAVED_HEAD]&BR_WIDE ? br_join(lo,p[B_TICKET_SIZE+start]):(BrTime)(int32_t)lo;
}
static inline int br_count(double d){return d>=0. && d<=(double)BR_LIMIT && __builtin_floor(d)==d;}

SS_EXPORT void br_visit_init(BWord *v,BWord *r){
    for(unsigned i=0;i<B_RESERVED;i++)v[i]=0;
    v[B_USED]=B_RESERVED;
    v[B_END]=v[B_START]=r[B_CLOCK];
    v[B_HI_AT]=v[B_HI_START]=v[B_HI_END]=br_hi((int32_t)r[B_CLOCK]);
    for(unsigned i=0;i<B_WORDS;i++)r[2*B_WORDS+i]=r[i];
    for(BWord i=0;i<BR_CHART_CAP;i++)br_chart_buf[i]=br_chart_origin[i]=br_chart_next[i]=0u;
    br_chart_buf[0]=br_chart_origin[0]=BR_CHART_MAGIC;
    br_chart_buf[1]=br_chart_origin[1]=1u;
    br_chart_len=br_chart_origin_len=4u;
}
/* A deterministic phase interval keeps the exact seed and endpoint.
   Its logical coordinate is (seed,n), hence n -> n+1 has an inverse even
   though the observed binary64 projection includes rounded additions. */
enum { B_SEED=B_DATA, B_STOP=B_DATA+3, B_RUN_SIZE=B_DATA+5 };
#define BR_RUN 0x80000000u
typedef union { double d; BWord w[2]; } BrPhase;
/* A straight dive is one continuous input. Keep its first ordered
   binary64 velocity, time, drive and exact logical endpoints. The last
   two scalars are scratch for constant-work extension at the live head. */
#define BR_FLIGHT 0x40000000u
enum { B_T0=B_RUN_SIZE, B_V0=B_T0+2, B_DRIVE=B_V0+2, B_T1=B_DRIVE+2,
       B_V1=B_T1+2, B_FLIGHT_SIZE=B_V1+2, B_ITER=B_MASK+1 };
#define BR_GLIDE 0x60000000u
enum { B_X=B_FLIGHT_SIZE, B_Y=B_X+2, B_BASE=B_Y+2, B_ANCHOR=B_BASE+2,
       B_CORR=B_ANCHOR+50, B_NFIX=B_CORR+1, B_GLIDE_SIZE=B_NFIX+1 };
_Static_assert(B_MAX_NEW>=2*B_GLIDE_SIZE+B_TICKET_SIZE && B_GLIDE_SIZE>=B_MAX_EDGE,"Brot reservation");
static inline int br_glide(const BWord *e){return br_tag(e)==BR_GLIDE;}
static inline int br_flight(const BWord *e){return br_tag(e)==BR_FLIGHT || br_glide(e);}
/* A Julia interval carries exact endpoint pairs, each expressed in the
   engine that issued it. Explicit travel advances phase. The live path
   instead reads q[0],q[3] at the corresponding independent parent tick. */
#define BR_JULIA 0x20000000u
#define BR_LIVE  0xa0000000u
enum { B_J0=B_RUN_SIZE, B_J1=B_J0+4, B_JSIZE=B_J1+4,
       B_ISSUE=B_JSIZE, B_LSIZE=B_ISSUE+2 };
_Static_assert(B_LSIZE<=B_MAX_EDGE,"Julia fits ordinary reservation");
static inline int br_live(const BWord *e){return br_tag(e)==BR_LIVE;}
static inline int br_julia(const BWord *e){return br_tag(e)==BR_JULIA || br_live(e);}
static inline unsigned br_jsize(const BWord *e){return br_live(e)?B_LSIZE:B_JSIZE;}
static inline int br_run(const BWord *e){return br_tag(e)==BR_RUN || br_flight(e) || br_julia(e);}
static inline double br_read(const BWord *p){
    BrPhase x={.w={p[0],p[1]}};
    return x.d;
}
static inline void br_write(BWord *p,double d){
    BrPhase x={.d=d};
    p[0]=x.w[0];p[1]=x.w[1];
}
static inline double br_velocity(double t,double v,double drive){
    double target=drive*(t<0.75?t/0.75:1.);
    return v+(target-v)*0.18;
}
// The family is invariant along a steering interval. Its reversible
// position uses the same iteration rule as an individual camera edit.
static inline BWord br_budget(double z,BWord iter,BWord family){
    if(family==1 || family==2)return iter;
    if(family==7){
        BWord b=128u+64u*(BWord)__builtin_ceil(z>1.75?(z-1.75)/4.:0.);
        return b>iter?b:iter;
    }
    double raw=512.+(z>0.?z:0.)*80.;
    if(raw>2147483392.)raw=2147483392.;
    BWord b=(BWord)__builtin_ceil(raw/256.)*256u;
    return b>iter?b:iter;
}
/* Exact first-return map of ((phase+.025) % (2*Math.PI)) in binary64.
   After each wrap x=phase*2^50 is integral in [0,D). The return subtracts
   R modulo D, taking 251 steps at x>=R and 252 below it. The one exception
   is x=0, which subtracts one more lattice unit. Derivation and complete
   binade partition accompany the patch. No fast-math or contraction. */
#define BR_D UINT64_C(28147497671066)
#define BR_R UINT64_C(9215836590949)
#define BR_INV UINT64_C(1404212428951)
static inline uint64_t br_zero_hit(uint64_t x){
    /* x*R^-1 mod D without a wide product. Three 15-bit limbs. */
    uint64_t a=((x>>30)*BR_INV)%BR_D;
    a=(a*32768+((x>>15)&32767)*BR_INV)%BR_D;
    return (a*32768+(x&32767)*BR_INV)%BR_D;
}
static inline uint64_t br_turns(uint64_t x,uint64_t hit,uint64_t k,uint64_t *out){
    /* Divide k*R by D with three base-65536 limbs. k < 2^47 over the
       entire supported signed interval. After hitting zero the rotation
       meets zero again in D - inverse(R) turns. Each such visit subtracts
       one extra lattice unit before the next turn. */
    uint64_t q=0,t=0;
    for(int s=32;s>=0;s-=16){
        t=t*65536+((k>>s)&65535)*BR_R;
        q=q*65536+t/BR_D;t%=BR_D;
    }
    uint64_t extra=k>hit?1+(k-hit-1)/(BR_D-BR_INV):0;
    t+=extra+(BR_D-1-x);
    *out=BR_D-1-t%BR_D;
    return 251*k+q+t/BR_D;
}
static inline double br_rotor(double phase,uint64_t n){
    const double turn=0x1.921fb54442d18p+2;
    /* One partial revolution admits an arbitrary valid binary64 seed. */
    while(n){
        phase+=0.025;n--;
        if(phase>=turn){phase-=turn;break;}
    }
    if(n>=251){
        const uint64_t x=(uint64_t)(phase*0x1p50),hit=br_zero_hit(x);
        /* The discrepancy of the rotation count is strictly below one
           step. A neighbouring integer check resolves the rounded estimate. */
        uint64_t k=(uint64_t)((double)n/(251.0+(double)BR_R/(double)BR_D)),y;
        uint64_t used=br_turns(x,hit,k,&y);
        if(used>n)used=br_turns(x,hit,k-1,&y);
        else if(n-used>=251){
            uint64_t z,next=br_turns(x,hit,k+1,&z);
            if(next<=n){used=next;y=z;}
        }
        phase=(double)y*0x1p-50;
        n-=used;
    }
    while(n--){phase+=0.025;if(phase>=turn)phase-=turn;}
    return phase;
}
static inline void br_phase(BWord *state,uint64_t n){
    BrPhase p={.w={state[64],state[65]}};
    p.d=br_rotor(p.d,n);
    state[64]=p.w[0];state[65]=p.w[1];state[66]+=(BWord)n;
}
/* Projection in signed Q32.736. A binary64 scale witness from the live
   pixel aperture certifies each accepted sample before it joins the run.
   Wide Horner for 2^f on [0,1). Coefficients are split ln(2)^i/i!,
   i=1..18, each residual rounded separately. The analytical remainder
   is below 2*ln(2)^19/19!. Actual rounding is witnessed, never assumed. */
typedef union { double d; uint64_t u; } BrBits;
static inline double br_fraction(double f,int correction){
    BrBits fh={.d=f};fh.u&=UINT64_C(0xfffffffff8000000);
    double fl=f-fh.d,h=0x1.f7176bdb43696p-63,l=-0x1.4668963b45e1bp-118;
#define BR_TERM(U,V) do { \
        BrBits a={.d=h};a.u&=UINT64_C(0xfffffffff8000000); \
        double b=h-a.d,p=f*h; \
        double low=(((fh.d*a.d-p)+fl*a.d)+fh.d*b)+fl*b+f*l; \
        double s=(U)+p,d=((U)-s)+p+(V)+low; \
        h=s+d;l=(s-h)+d; \
    } while(0)
    BR_TERM(0x1.98444b41c25a8p-58,-0x1.54f13bff8403fp-113);
    BR_TERM(0x1.38e89ae79f8b4p-53,-0x1.b71c06c4d9c88p-107);
    BR_TERM(0x1.c36e843b04022p-49,-0x1.984ea80e5635bp-105);
    BR_TERM(0x1.314964d5878a9p-44,0x1.cfc50d89572bbp-98);
    BR_TERM(0x1.816193166d0f9p-40,0x1.8a06b0c03dc6cp-94);
    BR_TERM(0x1.c3bd650fc2986p-36,-0x1.d4a9781e85d12p-92);
    BR_TERM(0x1.e8cac7351bb25p-32,-0x1.f8543350dc6f6p-87);
    BR_TERM(0x1.e4cf5158b8ecap-28,-0x1.204bc4d5a312dp-85);
    BR_TERM(0x1.b5253d395e7c4p-24,-0x1.2dac78d2d8038p-79);
    BR_TERM(0x1.62c0223a5c824p-20,-0x1.3800cfc92c41ep-79);
    BR_TERM(0x1.ffcbfc588b0c7p-17,-0x1.e53ab8cde09c6p-71);
    BR_TERM(0x1.430912f86c787p-13,0x1.bd2c2a261ac8dp-67);
    BR_TERM(0x1.5d87fe78a6731p-10,0x1.0717f69a514bfp-66);
    BR_TERM(0x1.3b2ab6fba4e77p-7,0x1.4e65df05a9f75p-62);
    BR_TERM(0x1.c6b08d704a0c0p-5,-0x1.d331627513351p-59);
    BR_TERM(0x1.ebfbdff82c58fp-3,-0x1.5e43a53e44da3p-57);
    BR_TERM(0x1.62e42fefa39efp-1,0x1.abc9e3b39803fp-56);
    BR_TERM(1.,0.);
#undef BR_TERM
    BrBits result={.d=h};result.u+=(uint64_t)(int64_t)correction;
    return result.d;
}
// Use the identical mantissa for steering and for the inverse. Browser
// pow implementations may round the last bit differently. Historical
// glides retain their original corrections across reloads.
SS_EXPORT double br_visit_fraction(double f){return br_fraction(f,0);}
/* Only a nonzero, observed one-ulp residual occupies an extra word.
   Record its signed direction at this ordinal, in increasing order.
   Prefix tickets share the sealed tail by relative word displacement. */
static inline const BWord *br_fixes(const BWord *e){
    return e+(int32_t)e[B_CORR];
}
static inline int br_correction(const BWord *e,BWord n){
    BWord lo=0,hi=e[B_NFIX];
    if(!hi)return 0;
    const BWord *p=br_fixes(e);
    while(lo<hi){
        BWord mid=lo+(hi-lo)/2,k=p[mid]>>1;
        if(k<n)lo=mid+1;
        else if(k>n)hi=mid;
        else return p[mid]&1?1:-1;
    }
    return 0;
}
enum { BR_WRITE=0, BR_COMPARE=1, BR_XOR=2 };
static inline BWord br_limb(uint64_t m,int shift,int index){
    int k=(24-index)*32-shift;
    return k>=64||k<=-32?0:(BWord)(k>=0?m>>k:m<<(-k));
}
/* Exact signed Q32.736 addition, including near-zero half-up rounding
   of the scaled displacement. Work one limb at a time, MSW at index 1. */
static inline int br_axis(BWord *out,const BWord *a,double val,int exponent,int mode,uint64_t *offset){
    BrBits b={.d=val};
    int raw=(int)((b.u>>52)&2047);
    uint64_t m=b.u&UINT64_C(0xfffffffffffff);
    if(raw)m|=UINT64_C(1)<<52;
    int shift=736+(raw?raw-1075:-1074)+exponent;
    if(shift<0){
        int k=-shift;
        m=k>60?0:(m+(UINT64_C(1)<<(k-1)))>>k;
        shift=0;
    }
    if(m && shift>715)return 0;
    BWord neg=(BWord)(b.u>>63),minus=a[0]^neg,flip=0;
    // the display already holds the exact anchor. give it only the
    // rounded offset used below, as 54 signed bits and a 10-bit shift.
    if(offset)*offset=m?((neg?0-m:m)<<10)|(unsigned)shift:0;
    if(minus){
        for(int i=1;i<=24;i++){
            BWord d=br_limb(m,shift,i);
            if(d!=a[i]){flip=d>a[i];break;}
        }
    }
    BWord any=0,carry=0;
    for(int i=24;i>0;i--){
        uint64_t u=a[i],d=br_limb(m,shift,i);
        uint64_t v=minus?(flip?d-u-carry:u-d-carry):u+d+carry;
        carry=(BWord)(v>>(minus?63:32));
        BWord lo=(BWord)v;
        any|=lo;
        if(mode==BR_WRITE)out[i]=lo;
        else if(mode==BR_XOR)out[i]^=lo;
        else if(out[i]!=lo)return 0;
    }
    if(carry)return 0;
    BWord sign=any?(a[0]^flip):0;
    if(mode==BR_WRITE)out[0]=sign;
    else if(mode==BR_XOR)out[0]^=sign;
    else if(out[0]!=sign)return 0;
    return 1;
}
static inline int br_project(BWord *out,const BWord *a,const BWord *e,double log,int mode,int correction){
    double z=br_read(e+B_BASE)-log*0x1.71547652b82fep+0*0x1.26bb1bbb55516p+1;
    double k=__builtin_floor(z);
    double scale=-br_fraction(z-k,correction);
    if(((out[53]==0||out[53]==3) && log>208.) || ((out[53]==1||out[53]==2) && log>210.))k+=__builtin_floor(log*0x1.71547652b82fep+0*0x1.26bb1bbb55516p+1)-640.;
    int exp=(int)k;
    return br_axis(out,a,br_read(e+B_X)*scale,exp,mode,0) &&
           br_axis(out+25,a+25,br_read(e+B_Y)*scale,exp,mode,0);
}
/* Once velocity is stationary the lift is z <- round64(z + d).
   Inside a binade that is a fixed integer translation. Take one literal
   addition before measuring its stride so a half-way case has even
   parity. Handle sign changes, crossings, and the lower power-of-two
   endpoint with the original addition. No multiplication of d by n. */
static inline double br_drift(double z,double d,BWord n){
    const uint64_t mask=(UINT64_C(1)<<52)-1;
    while(n){
        BrBits x={.d=z},a={.d=z+d};
        z=a.d;n--;
        if(!n || x.u==a.u)break;
        if(n<3 || ((x.u^a.u)&~mask))continue;
        BrBits b={.d=z+d};
        if((b.u^a.u)&~mask)continue;
        if(b.u==a.u)break;
        uint64_t m=a.u&mask;
        int up=b.u>a.u;
        uint64_t stride=up?b.u-a.u:a.u-b.u;
        uint64_t room=up?mask-m:(m?m-1:0);
        uint64_t steps=room/stride;
        if(steps>n)steps=n;
        a.u=up?a.u+stride*steps:a.u-stride*steps;
        z=a.d;n-=(BWord)steps;
    }
    return z;
}
static inline BrTime br_first(const BWord *e){
    return !br_flight(e)?br_join(e[B_MASK],e[B_MASK+1]):br_stop(e)-(BWord)(e[B_STEP]-e[B_MASK]);
}
static inline void br_position(BWord *vessel,BWord *r,const BWord *e,BrTime at){
    if(br_flight(e)){
        double t=br_read(e+B_T0),v=br_read(e+B_V0),drive=br_read(e+B_DRIVE);
        int relative=(e[B_MASK+2]&BR_REL)!=0;
        double anchor=relative?t:0.;
        if(relative)t=.75; /* gain has saturated for this entire run */
        double log=br_read(e+B_SEED);
        BWord iter=e[B_SEED+2],n=at-br_first(e);
        for(BWord i=0;i<n;i++){
            if(i){
                t+=1./60.;
                double next=br_velocity(t,v,drive);
                if(!relative && t>=.75 && v==next){
                    /* Constant velocity is monotone. Peak iteration demand
                       occurs at one endpoint, including a reverse run. */
                    log=br_drift(log,v/60.,n-i);
                    iter=br_budget(log,iter,r[53]);
                    break;
                }
                v=next;
            }
            log+=v/60.;
            if(relative)log=anchor+(log-anchor);
            iter=br_budget(log,iter,r[53]);
        }
        if(br_glide(e))br_project(r,e+B_ANCHOR,e,log,BR_WRITE,br_correction(e,n));
        br_write(r+50,log);r[52]=iter;br_move(vessel,r,at);
        return;
    }
    for(unsigned i=0;i<3;i++)r[64+i]=e[B_SEED+i];
    br_move(vessel,r,at);
    if(br_live(e))r[66]+=(BWord)(at-br_first(e));
    else br_phase(r,at-br_first(e));
    if(br_julia(e)){
        const BWord *z=e+(at==br_stop(e)?B_J1:B_J0);
        for(unsigned i=0;i<4;i++)r[56+i]=z[i];
    }
}
static inline int br_interior(const BWord *e,BrTime at){
    return br_run(e) && at>br_first(e) && at<br_stop(e);
}
static inline void br_end(BWord *e,const BWord *r,const BWord *v){
    unsigned j=br_flight(e)?50:64;
    br_set_stop(e,br_at(v,r));e[B_STOP]=r[j];e[B_STOP+1]=r[j+1];
    if(j==50)e[B_ITER]=r[52];
    if(br_julia(e))for(unsigned i=0;i<4;i++)e[B_J1+i]=r[56+i];
}
static inline BWord br_prefix(BWord *v,const BWord *r){
    BWord next=v[B_REDO];
    if(!next || !br_interior(v+next,br_at(v,r)))return v[B_HEAD];
    /* A bookmark on an unfinished run already owns this exact prefix.
       Reuse it on a second pin or a fork. Ignore active redo scratch. */
    const BWord *src=v+next;
    for(BWord q=v[B_PIN];q;q=v[q+B_OLDER]){
        if(br_saved_time(v+q,0)!=br_at(v,r) || br_saved_time(v+q,1)!=br_start(v))continue;
        BWord saved=br_saved(v+q);
        if(!saved)continue;
        const BWord *old=v+saved;
        if(((old[B_MASK+2]^src[B_MASK+2])&(BR_TAG|BR_REL))!=0)continue;
        if(br_julia(src)){
            unsigned k=0;
            while(k<4 && old[B_J0+k]==src[B_J0+k] && old[B_J1+k]==r[56+k])k++;
            if(k<4)continue;
            if(br_live(src) && (old[B_ISSUE]!=src[B_ISSUE] || old[B_ISSUE+1]!=src[B_ISSUE+1]))continue;
        }
        unsigned j=br_flight(src)?50:64;
        if(j==50){
            if(old[B_ITER]!=r[52])continue;
            unsigned k=B_T0;
            while(k<B_T1 && old[k]==src[k])k++;
            if(k<B_T1)continue;
            if(br_glide(src)){
                k=B_X;
                while(k<B_CORR && old[k]==src[k])k++;
                if(k<B_CORR)continue;
                if((old[B_NFIX] || src[B_NFIX]) && br_fixes(old)!=br_fixes(src))continue;
            }
        }
        if(br_stop(old)==br_at(v,r) && old[B_PARENT]==src[B_PARENT] &&
           br_first(old)==br_first(src) && old[B_SEED]==src[B_SEED] &&
           old[B_SEED+1]==src[B_SEED+1] && old[B_SEED+2]==src[B_SEED+2] &&
           old[B_STOP]==r[j] && old[B_STOP+1]==r[j+1])return saved;
    }
    BWord off=v[B_USED],*e=v+off;
    unsigned size=br_glide(src)?B_GLIDE_SIZE:br_flight(src)?B_FLIGHT_SIZE:
                  br_julia(src)?br_jsize(src):B_RUN_SIZE;
    for(unsigned i=0;i<size;i++)e[i]=src[i];
    if(br_glide(src)){
        e[B_CORR]=(BWord)(br_fixes(src)-e);
        while(e[B_NFIX] && (br_fixes(e)[e[B_NFIX]-1]>>1)>br_at(v,r)-br_first(e))e[B_NFIX]--;
    }
    if(br_flight(src))br_write(e+B_T1,-1.); /* sealed prefix */
    e[B_FORWARD]=0;br_end(e,r,v);
    v[B_USED]+=size;v[B_EDGES]++;
    return off;
}
static inline void br_xor(BWord *r,const BWord *edge){
    if(br_tag(edge)==BR_CHART){
        br_chart_len^=edge[B_DATA];
        BWord pairs=edge[B_DATA+1];
        unsigned pos=B_DATA+2;
        for(unsigned k=0;k<3;k++){
            BWord mask=edge[B_MASK+k]&(k==2?7u:0xffffffffu);
            while(mask){
                unsigned j=32*k+(unsigned)__builtin_ctz(mask);
                r[j]^=edge[pos++];
                mask&=mask-1;
            }
        }
        for(BWord p=0;p<pairs;p++){
            BWord idx=edge[pos++];
            BWord val=edge[pos++];
            if(idx<BR_CHART_CAP)br_chart_buf[idx]^=val;
        }
        return;
    }
    if(br_flight(edge)){
        if(br_glide(edge)){
            br_project(r,edge+B_ANCHOR,edge,br_read(edge+B_SEED),BR_XOR,0);
            br_project(r,edge+B_ANCHOR,edge,br_read(edge+B_STOP),BR_XOR,
                       br_correction(edge,(BWord)(br_stop(edge)-br_first(edge))));
        }
        r[50]^=edge[B_SEED]^edge[B_STOP];
        r[51]^=edge[B_SEED+1]^edge[B_STOP+1];
        r[52]^=edge[B_SEED+2]^edge[B_ITER];
        return;
    }
    if(br_run(edge)){
        if(br_julia(edge))for(unsigned i=0;i<4;i++)
            r[56+i]^=edge[B_J0+i]^edge[B_J1+i];
        r[64]^=edge[B_SEED]^edge[B_STOP];
        r[65]^=edge[B_SEED+1]^edge[B_STOP+1];
        BWord t=edge[B_SEED+2];
        r[66]^=t^(t+((BWord)(br_stop(edge)-br_first(edge))));
        return;
    }
    unsigned pos=B_DATA;
    for(unsigned k=0;k<3;k++){
        BWord mask=edge[B_MASK+k]&(k==2?7u:0xffffffffu);
        while(mask){
            unsigned j=32*k+(unsigned)__builtin_ctz(mask);
            r[j]^=edge[pos++];
            mask&=mask-1;
        }
    }
}
/* Only actual differences occupy a child slot. No clock or image history. */
static inline unsigned br_edge(BWord *v,const BWord *before,const BWord *after,BrTime when){
    BWord off=v[B_USED],*e=v+off;
    unsigned n=B_DATA;
    e[B_MASK]=e[B_MASK+1]=e[B_MASK+2]=0;
    for(unsigned j=0;j<B_CLOCK;j++){
        BWord x=before[j]^after[j];
        if(x){
            e[B_MASK+j/32]|=1u<<(j%32);
            e[n++]=x;
        }
    }
    if(n==B_DATA)return 0;
    br_set_stop(e,when);e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
    v[B_HEAD]=off;v[B_USED]+=n;v[B_EDGES]++;
    return off;
}
static inline BWord br_save(BWord *v,BWord tip,BrTime end,BrTime start){
    /* Returning to a named future is allocation-free. */
    for(BWord q=v[B_PIN];q;q=v[q+B_OLDER]){
        const BWord *t=v+q;
        if(br_saved(t)==tip && br_saved_time(t,0)==end && br_saved_time(t,1)==start)return q;
    }
    BWord off=v[B_USED],*p=v+off;
    p[B_OLDER]=v[B_PIN];p[B_SAVED_HEAD]=tip;
    p[B_SAVED_END]=end;p[B_SAVED_START]=start;
    if(end!=(int32_t)end || start!=(int32_t)start){
        p[B_SAVED_HEAD]|=BR_WIDE;
        p[B_TICKET_SIZE]=br_hi(end);p[B_TICKET_SIZE+1]=br_hi(start);
        v[B_USED]+=2;
    }
    v[B_PIN]=off;v[B_PINS]++;v[B_USED]+=B_TICKET_SIZE;
    return off;
}
/* A checked capacity preflight happens before any mutation. */
SS_EXPORT BWord br_visit_need(const BWord *v){return v[B_USED]+B_MAX_NEW;}
SS_EXPORT BWord br_visit_pin(BWord *v,const BWord *r,BWord capacity){
    if(capacity<br_visit_need(v)||br_at(v,r)<br_start(v))return 0;
    return br_save(v,br_prefix(v,r),br_at(v,r),br_start(v));
}
SS_EXPORT int br_visit_commit(BWord *v,BWord *r,BWord capacity){
    if(capacity<br_visit_need(v))return -1;
    if(r[B_WORDS+B_CLOCK]!=r[B_CLOCK]+1u)return -2;
    BrTime now=br_at(v,r);
    if(now>=BR_LIMIT)return -2;
    const int prior=now<br_start(v);
    if(prior||br_at(v,r)!=br_tip(v)||v[B_REDO])
        br_save(v,v[B_TIP],br_tip(v),br_start(v));
    if(prior){
        v[B_HEAD]=0;
        /* Bridge the analytic pre-arrival coordinate to the same origin. */
        br_edge(v,r+2*B_WORDS,r,now);
        v[B_START]=r[B_CLOCK];v[B_HI_START]=v[B_HI_AT];
    }
    if(!prior)v[B_HEAD]=br_prefix(v,r);
    unsigned delta=br_edge(v,r,r+B_WORDS,now+1);
    if(delta)br_xor(r,v+delta);
    br_move(v,r,br_at(v,r)+1);
    v[B_TIP]=v[B_HEAD];br_publish(v,r);v[B_REDO]=0;
    return delta!=0;
}
SS_EXPORT BWord br_visit_need_chart(const BWord *v,BWord next_len){
    BWord span=next_len>br_chart_len?next_len:br_chart_len;
    if(span>BR_CHART_CAP)span=BR_CHART_CAP;
    return v[B_USED]+B_MAX_NEW+2u+2u*span;
}
SS_EXPORT int br_visit_commit_chart(BWord *v,BWord *r,BWord capacity,BWord next_len){
    if(next_len<4u || next_len>BR_CHART_CAP || br_chart_next[0]!=BR_CHART_MAGIC || br_chart_next[1]!=1u)return -3;
    BWord span=next_len>br_chart_len?next_len:br_chart_len;
    if(capacity<v[B_USED]+B_MAX_NEW+2u+2u*span)return -1;
    if(r[B_WORDS+B_CLOCK]!=r[B_CLOCK]+1u)return -2;
    BrTime now=br_at(v,r);
    if(now>=BR_LIMIT)return -2;
    const int prior=now<br_start(v);
    if(prior||br_at(v,r)!=br_tip(v)||v[B_REDO])
        br_save(v,v[B_TIP],br_tip(v),br_start(v));
    if(prior){
        v[B_HEAD]=0;
        br_edge(v,r+2*B_WORDS,r,now);
        v[B_START]=r[B_CLOCK];v[B_HI_START]=v[B_HI_AT];
    }
    if(!prior)v[B_HEAD]=br_prefix(v,r);
    BWord off=v[B_USED],*e=v+off;
    e[B_MASK]=e[B_MASK+1]=e[B_MASK+2]=0;
    e[B_DATA]=br_chart_len^next_len;
    unsigned pos=B_DATA+2;
    for(unsigned j=0;j<B_CLOCK;j++){
        BWord x=r[j]^r[B_WORDS+j];
        if(x){
            e[B_MASK+j/32]|=1u<<(j%32);
            e[pos++]=x;
        }
    }
    BWord pairs=0u;
    for(BWord i=0;i<span;i++){
        BWord a=i<br_chart_len?br_chart_buf[i]:0u;
        BWord b=i<next_len?br_chart_next[i]:0u;
        BWord x=a^b;
        if(x){
            e[pos++]=i;
            e[pos++]=x;
            pairs++;
        }
    }
    e[B_DATA+1]=pairs;
    if(pos==B_DATA+2 && e[B_DATA]==0u){
        br_move(v,r,now+1);
        v[B_TIP]=v[B_HEAD];br_publish(v,r);v[B_REDO]=0;
        return 0;
    }
    e[B_MASK+2]|=BR_CHART;
    br_set_stop(e,now+1);e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
    v[B_HEAD]=off;v[B_USED]+=pos;v[B_EDGES]++;
    br_xor(r,e);
    br_move(v,r,now+1);
    v[B_TIP]=v[B_HEAD];br_publish(v,r);v[B_REDO]=0;
    return 1;
}
/* The browser composes an absolute zoom through its gesture anchor.
   On inversion from great depth the ordered subtraction and addition
   can move the result by many ulps. Once gain is one, t0 no longer
   changes any velocity, so that slot can carry the original anchor.
   Select a law only when it matches the actual observed bits. */
static inline int br_zoom(const BWord *v,double t,double raw,double anchor,double observed){
    BrBits a={.d=raw},b={.d=observed};
    if(t>=.75 && anchor>=-1. && anchor<0x1p50){
        BrBits c={.d=anchor+(raw-anchor)};
        if(c.u==b.u && (a.u!=b.u || (v[B_HEAD] && (v[v[B_HEAD]+B_MASK+2]&BR_REL))))return BR_REL;
    }
    return a.u==b.u?0:-1;
}
static inline int br_same_zoom(const BWord *e,int law,double anchor){
    return (e[B_MASK+2]&BR_REL)==(BWord)law && (!law || br_read(e+B_T0)==anchor);
}
/* Called only for an unchanged exact centre and a live one-finger
   Mandelbrot dive. Check the original log10(pow10(...)) result bitwise.
   Clamps or a different rounding route to the ordinary reversible edit.
   A zero return leaves every byte of the parent and child untouched. */
SS_EXPORT int br_visit_flight(BWord *v,BWord *r,BWord capacity,
                               double t,double speed,double drive,double observed,double anchor){
    if(capacity<br_visit_need(v) || v[B_REDO] || br_at(v,r)!=br_tip(v) ||
       br_at(v,r)>=BR_LIMIT || r[53]>7 || !(t>0.) ||
       !(drive>=-9. && drive<=9.) || !(speed>=-9. && speed<=9.) ||
       !(observed>=-1. && observed<0x1p50))return 0;
    BrPhase x={.d=observed};
    int law=br_zoom(v,t,br_read(r+50)+speed/60.,anchor,observed);
    if(law<0 || observed==br_read(r+50))return 0;
    BWord off=v[B_HEAD],*e=v+off;
    if(!off || br_tag(e)!=BR_FLIGHT || !br_same_zoom(e,law,anchor) || off+B_FLIGHT_SIZE!=v[B_USED] ||
       br_stop(e)!=br_at(v,r) || br_stop(e)-br_first(e)>=0x7fffffff || br_read(e+B_DRIVE)!=drive ||
       br_read(e+B_T1)+1./60.!=t || br_velocity(t,br_read(e+B_V1),drive)!=speed){
        off=v[B_USED];e=v+off;
        e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
        e[B_MASK]=r[B_CLOCK];e[B_MASK+2]=BR_FLIGHT|law;
        for(unsigned i=0;i<3;i++)e[B_SEED+i]=r[50+i];
        br_write(e+B_T0,law?anchor:t);br_write(e+B_V0,speed);br_write(e+B_DRIVE,drive);
        v[B_USED]+=B_FLIGHT_SIZE;v[B_EDGES]++;
    }
    br_write(e+B_T1,t);br_write(e+B_V1,speed);
    r[50]=x.w[0];r[51]=x.w[1];r[52]=br_budget(x.d,r[52],r[53]);br_move(v,r,br_at(v,r)+1);
    br_end(e,r,v);
    v[B_TIP]=v[B_HEAD]=off;br_publish(v,r);
    return 1;
}
/* Reuse the existing proposal bank as the immutable anchor for this
   gesture. A sample supplies steering and an exact scale witness. All 50
   Q words are produced in the parent. No camera-state packet is needed.
   A declined sample leaves the live cursor and its records intact. */
static __attribute__((address_space(1))) uint64_t hold_dx,hold_dy;
SS_EXPORT int64_t br_hold_dx(void){return (int64_t)hold_dx;}
SS_EXPORT int64_t br_hold_dy(void){return (int64_t)hold_dy;}
static int br_steer(BWord *v,BWord *r,BWord capacity,
        double t,double speed,double drive,double x,double y,double base,
        double observed,double mant,int exponent,double anchor,int local){
    if(capacity<br_visit_need(v) || v[B_REDO] || br_at(v,r)!=br_tip(v) ||
       br_at(v,r)>=BR_LIMIT || r[53]>7 || !(t>0.) ||
       !(drive>=-9. && drive<=9.) || !(speed>=-9. && speed<=9.) ||
       !(base>=-64. && base<=32.) || !(x>=-65536. && x<=65536.) ||
       !(y>=-65536. && y<=65536.) || !(observed>=-1. && observed<0x1p50))return 0;
    double old=br_read(r+50);
    BrBits z={.d=observed};
    int law=br_zoom(v,t,old+speed/60.,anchor,observed);
    if(!(old>=-1. && old<0x1p50) || law<0 || z.d==old)return 0;
    double power=base-z.d*0x1.71547652b82fep+0*0x1.26bb1bbb55516p+1;
    double p0=__builtin_floor(power);
    double scale=(((r[53]==0||r[53]==3) && z.d>208.) || ((r[53]==1||r[53]==2) && z.d>210.))?__builtin_floor(z.d*0x1.71547652b82fep+0*0x1.26bb1bbb55516p+1)-640.:0.;
    if(local)exponent=(int)(p0+scale);
    else if(p0+scale!=(double)exponent)return 0;
    BrBits bend={.d=br_fraction(power-p0,0)},exact={.d=mant};
    int correction=0;
    if(local)mant=bend.d;
    else if(bend.u!=exact.u){
        if(bend.u+1==exact.u)correction=1;
        else if(bend.u-1==exact.u)correction=-1;
        else return 0;
    }
    BWord off=v[B_HEAD],*e=v+off;
    const BWord *origin=r+B_WORDS;
    int extend=off && br_glide(e) && br_same_zoom(e,law,anchor) && off+B_GLIDE_SIZE+e[B_NFIX]==v[B_USED] &&
       br_stop(e)==br_at(v,r) && br_read(e+B_DRIVE)==drive &&
       br_read(e+B_T1)+1./60.==t && br_velocity(t,br_read(e+B_V1),drive)==speed &&
       br_read(e+B_X)==x && br_read(e+B_Y)==y && br_read(e+B_BASE)==base;
    if(extend){
        if(br_at(v,r)-br_first(e)>=0x7fffffffu)return 0;
        for(unsigned j=0;j<50;j++)if(origin[j]!=e[B_ANCHOR+j])return 0;
    }else{
        off=v[B_USED];e=v+off;
        br_write(e+B_BASE,base);br_write(e+B_X,x);br_write(e+B_Y,y);
        if(!br_project(r,origin,e,old,BR_COMPARE,0))return 0;
    }
    /* Use spare capacity only until both signed coordinates have passed. */
    BWord *next=v+v[B_USED]+B_GLIDE_SIZE;
    uint64_t dx,dy;
    if(!br_axis(next,origin,-x*mant,exponent,BR_WRITE,&dx) ||
       !br_axis(next+25,origin+25,-y*mant,exponent,BR_WRITE,&dy))return 0;
    hold_dx=dx;hold_dy=dy;
    if(!extend){
        e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
        e[B_MASK]=r[B_CLOCK];e[B_MASK+2]=BR_GLIDE|law;
        e[B_CORR]=B_GLIDE_SIZE;e[B_NFIX]=0;
        for(unsigned i=0;i<3;i++)e[B_SEED+i]=r[50+i];
        for(unsigned i=0;i<50;i++)e[B_ANCHOR+i]=origin[i];
        br_write(e+B_T0,law?anchor:t);br_write(e+B_V0,speed);br_write(e+B_DRIVE,drive);
        v[B_USED]+=B_GLIDE_SIZE;v[B_EDGES]++;
    }
    br_write(e+B_T1,t);br_write(e+B_V1,speed);
    for(unsigned j=0;j<50;j++)r[j]=next[j];
    br_write(r+50,z.d);r[52]=br_budget(z.d,r[52],r[53]);br_move(v,r,br_at(v,r)+1);
    if(correction){
        BWord ordinal=(BWord)(r[B_CLOCK]-e[B_MASK]);
        v[v[B_USED]++]=(ordinal<<1)|(correction>0);
        e[B_NFIX]++;
    }
    br_end(e,r,v);
    v[B_TIP]=v[B_HEAD]=off;br_publish(v,r);
    return 1;
}
SS_EXPORT int br_visit_steer(BWord *v,BWord *r,BWord capacity,
        double t,double speed,double drive,double x,double y,double base,
        double observed,double mant,int exponent,double anchor){
    return br_steer(v,r,capacity,t,speed,drive,x,y,base,observed,mant,exponent,anchor,0);
}
// one transient hold per live machine. the existing signed visit owns
// the reversible edges and their witnesses. these words are overwritten
// on each new finger, never appended to the visit or a saved branch.
// clang 23 can turn a constant or bit copy into i64 for global.set.
// the two local volatile loads keep zero and previous typed as f64.
// as with the lane pointer, each wasm instance owns its registers.
// attached workers cannot overwrite a held finger on the shared heap.
#define BR_PRIVATE __attribute__((address_space(1)))
static BR_PRIVATE double hold_target,hold_previous,hold_speed,hold_elapsed;
static BR_PRIVATE double hold_next,hold_origin,hold_x0,hold_y0;
static BR_PRIVATE double hold_y,hold_follow,hold_drive,hold_raw;
static BR_PRIVATE double hold_anchor,hold_limit;
#undef BR_PRIVATE
static inline double br_clip(double lo,double x,double hi){
    return x<lo?lo:x>hi?hi:x;
}
/* A lift between two dates can leave a final position edge after
   the steering interval. Borrow the anchor from that same interval
   without walking the visit or adding a record to it. */
SS_EXPORT const BWord *br_hold_anchor(const BWord *v){
    BWord edge=v[B_HEAD];
    if(edge && !br_glide(v+edge))edge=v[edge+B_PARENT];
    return edge && br_glide(v+edge)?v+edge+B_ANCHOR:0;
}
SS_EXPORT double br_hold_read(BWord i){
    switch(i){
        case 0:return hold_target;
        case 1:return hold_previous;
        case 2:return hold_speed;
        case 3:return hold_elapsed;
        case 4:return hold_next;
        case 5:return hold_origin;
        default:return 0.;
    }
}
SS_EXPORT void br_hold_begin(const BWord *r,double u,double y,double x0,double y0,
                             double left,double width,int follow){
    hold_x0=x0;hold_y0=y0;hold_y=y;
    hold_target=u;hold_origin=left+u*width;
    hold_follow=follow;
    volatile double z=br_read(r+50);hold_previous=z;hold_next=hold_previous+1.25;
    volatile double zero=0.;hold_elapsed=hold_speed=hold_drive=zero;
}
SS_EXPORT int br_hold_focus_due(const BWord *r){
    return hold_follow && br_read(r+50)>=hold_next && hold_speed>0.;
}
SS_EXPORT void br_hold_focus(const BWord *r,int found){
    hold_next=br_read(r+50)+(found?1.25:.25);
}
// translate the grabbed ray in css pixels. normalize only once, including
// a lift between two ticks. the observation cannot advance the hold.
SS_EXPORT double br_hold_x(double finger,double left,double width){
    if(!(width>0.))return hold_target;
    double px=finger+(hold_origin-hold_x0);
    double x=(px-left)/width;
    return x<=0.?0.:x>1.?1.:x;
}
SS_EXPORT double br_hold_slide(const BWord *r,double x,double y,double left,double width,
                                double height,double bottom,double viewport,double anchor,double limit){
    double down=(bottom<viewport?bottom:viewport)-hold_y0;
    double travel=height*.22;
    if(travel<90.)travel=90.;
    double rise=hold_y0-y;
    double slide=rise/(y<=hold_y0?travel:br_clip(24.,down*.62,travel));
    double drive=hold_drive=br_clip(-9.,3.6+8.*slide,9.);
    double t=hold_elapsed+=1./60.;
    double speed=hold_speed=br_velocity(t,hold_speed,drive);
    hold_target=br_hold_x(x,left,width);
    volatile double z=br_read(r+50);hold_previous=z;
    hold_anchor=anchor;hold_limit=limit;
    double raw=hold_previous+speed/60.;
    if(raw<-.6)raw=-.6;
    if(raw>limit)raw=limit;
    hold_raw=raw;
    double delta=hold_raw-anchor;
    return __builtin_fabs(delta)>280.?0.:delta;
}
// the browser supplies only the rounding of log10(10**delta) on that
// engine. larger spans take the direct unbounded path without overflow.
SS_EXPORT double br_hold_arrive(double rounded){
    if(__builtin_fabs(hold_raw-hold_anchor)>280.)return hold_raw;
    double v=hold_anchor+rounded;
    if(v<-.6)v=-.6;
    if(v>hold_limit)v=hold_limit;
    return v;
}
SS_EXPORT double br_hold_display(const BWord *r,double remaining_ms){
    double z=br_read(r+50),part=br_clip(0.,remaining_ms*.06,1.);
    return z+(hold_previous-z)*part;
}
SS_EXPORT int br_hold_commit(BWord *v,BWord *r,BWord capacity,double observed,
                             double base,double width,double height,double mant,int exp){
    double t=hold_elapsed,speed=hold_speed,drive=hold_drive,anchor=hold_anchor;
    if(hold_target==.5 && hold_y==.5)
        return br_visit_flight(v,r,capacity,t,speed,drive,observed,anchor);
    double x=(hold_target-.5)*width,y=(.5-hold_y)*height;
    // Rotate the portrait planes, and reflect the ship, in the
    // same coordinates used by picking and the fractional display.
    if(r[53]==1 || r[53]==2){double a=x;x=-y;y=a;}
    else if(r[53]==3)y=-y;
    return br_steer(v,r,capacity,t,speed,drive,x,y,base,observed,mant,exp,anchor,r[53]==0);
}
/* Compose a quiet interval in one integer operation at its exact deadline. */
SS_EXPORT int br_visit_span(BWord *v,BWord *r,double ticks){
    if(!br_count(ticks)||v[B_REDO]||br_at(v,r)!=br_tip(v))return 0;
    BrTime t=br_at(v,r)+(BrTime)ticks;
    if(t>BR_LIMIT || t-br_start(v)>BR_LIMIT)return 0;
    br_move(v,r,t);br_publish(v,r);
    return 1;
}
SS_EXPORT int br_visit_phase(BWord *v,BWord *r,double ticks,BWord capacity){
    if(!br_count(ticks)||!ticks||v[B_REDO]||br_at(v,r)!=br_tip(v)||capacity<br_visit_need(v))return 0;
    BrTime n=(BrTime)ticks,t=br_at(v,r)+n;
    if(t>BR_LIMIT || t-br_start(v)>BR_LIMIT)return 0;
    BWord off=v[B_HEAD],*e=v+off;
    /* A ticket, intervening edit or gap seals the old run. */
    if(!off || br_tag(e)!=BR_RUN || off+B_RUN_SIZE!=v[B_USED] || br_stop(e)!=br_at(v,r)){
        off=v[B_USED];e=v+off;
        e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
        e[B_MASK]=r[B_CLOCK];e[B_MASK+1]=v[B_HI_AT];e[B_MASK+2]=BR_RUN;
        for(unsigned i=0;i<3;i++)e[B_SEED+i]=r[64+i];
        v[B_USED]+=B_RUN_SIZE;v[B_EDGES]++;
    }
    br_phase(r,n);br_move(v,r,t);br_end(e,r,v);
    v[B_TIP]=v[B_HEAD]=off;br_publish(v,r);
    return 1;
}
/* Append one maximal Julia law. A cut, mode switch, hidden parent gap,
   pin or observation of a different physical time starts its own child.
   No loop proportional to unobserved time. The endpoint witness uses
   the same ECMAScript library as the original visitor. */
SS_EXPORT int br_visit_julia(BWord *v,BWord *r,double ticks,BWord capacity,
                             double re,double im,int live){
    if(!br_count(ticks)||!ticks||r[53]!=4||v[B_REDO]||br_at(v,r)!=br_tip(v)||
       capacity<br_visit_need(v)||!(re>=-2. && re<=2. && im>=-2. && im<=2.))return 0;
    BrTime n=(BrTime)ticks,t=br_at(v,r)+n;
    if(t>BR_LIMIT || t-br_start(v)>BR_LIMIT || (live && (uint64_t)n>issued))return 0;
    BWord off=v[B_HEAD],*e=v+off;
    unsigned size=live?B_LSIZE:B_JSIZE;
    BWord kind=live?BR_LIVE:BR_JULIA;
    if(!off || br_tag(e)!=kind || off+size!=v[B_USED] || br_stop(e)!=br_at(v,r) ||
       (live && (uint64_t)br_join(e[B_ISSUE],e[B_ISSUE+1])+
                (uint64_t)(t-br_first(e))!=issued)){
        off=v[B_USED];e=v+off;
        e[B_PARENT]=v[B_HEAD];e[B_FORWARD]=0;
        e[B_MASK]=r[B_CLOCK];e[B_MASK+1]=v[B_HI_AT];e[B_MASK+2]=kind;
        for(unsigned i=0;i<3;i++)e[B_SEED+i]=r[64+i];
        for(unsigned i=0;i<4;i++)e[B_J0+i]=r[56+i];
        if(live){
            const uint64_t base=issued-(uint64_t)n;
            e[B_ISSUE]=(BWord)base;e[B_ISSUE+1]=(BWord)(base>>32);
        }
        v[B_USED]+=size;v[B_EDGES]++;
    }
    if(live)r[66]+=(BWord)n;else br_phase(r,n);
    br_write(r+56,re);br_write(r+58,im);
    br_move(v,r,t);br_end(e,r,v);
    v[B_TIP]=v[B_HEAD]=off;br_publish(v,r);
    return 1;
}
static inline void br_back(BWord *v,BWord off){
    v[off+B_FORWARD]=v[B_REDO];v[B_REDO]=off;v[B_HEAD]=v[off+B_PARENT];
}
static inline void br_forward(BWord *v,BWord off){
    v[B_HEAD]=off;v[B_REDO]=v[off+B_FORWARD];
}
/* Jump over quiet clock spans. Touch only the records intersecting
   the requested interval. The forward link is active-path scratch. */
SS_EXPORT int br_visit_walk(BWord *v,BWord *r,int dir,double ticks){
    if((dir!=1&&dir!=-1)||!br_count(ticks))return -1;
    BrTime n=(BrTime)ticks;
    const int back=dir<0;
    if(n>(back?br_at(v,r)-br_start(v):br_tip(v)-br_at(v,r)))return -1;
    int changed=0;
    while(n){
        BrTime at=br_at(v,r);BWord off=v[back?B_HEAD:B_REDO],*e=v+off;
        if(back&&v[B_REDO]&&br_interior(v+v[B_REDO],at)){
            e=v+v[B_REDO];
            BrTime k=at-br_first(e);if(k>n)k=n;
            br_position(v,r,e,at-k);n-=k;changed=1;
            continue;
        }
        if(!off){br_move(v,r,at+dir*n);break;}
        BrTime edge=back?br_stop(e):(br_run(e)?br_first(e):br_stop(e)-1);
        BrTime gap=back?at-edge:edge-at;
        if(!back && br_interior(e,at))gap=0;
        if(gap){
            BrTime k=n<gap?n:gap;
            br_move(v,r,at+dir*k);n-=k;
            continue;
        }
        changed=1;
        if(br_run(e)){
            BrTime k=back?at-br_first(e):br_stop(e)-at;
            if(k>n)k=n;
            if(back){br_back(v,off);br_position(v,r,e,at-k);}
            else{
                if(br_flight(e)){
                    if(at+k==br_stop(e)){
                        if(br_glide(e))br_project(r,e+B_ANCHOR,e,br_read(e+B_STOP),BR_WRITE,
                                                   br_correction(e,(BWord)(br_stop(e)-br_first(e))));
                        r[50]=e[B_STOP];r[51]=e[B_STOP+1];r[52]=e[B_ITER];br_move(v,r,at+k);
                    }else br_position(v,r,e,at+k);
                }else if(br_julia(e))br_position(v,r,e,at+k);
                else{br_phase(r,k);br_move(v,r,at+k);}
                if(br_at(v,r)==br_stop(e))br_forward(v,off);
            }
            n-=k;
        }else{
            br_xor(r,e);
            if(back)br_back(v,off);else br_forward(v,off);
            br_move(v,r,at+dir);n--;
        }
    }
    /* Only an interior landing needs the host's original pair of trig
       operations. Finish synchronously before publishing the observation.
       No read of the current parent may stand in for its historical tick. */
    if(changed && v[B_REDO]){
        const BWord *e=v+v[B_REDO];
        if(br_julia(e)&&br_interior(e,br_at(v,r))){
            if(!br_live(e))return 2;
            uint64_t tick=(uint64_t)br_join(e[B_ISSUE],e[B_ISSUE+1])+
                          (uint64_t)(br_at(v,r)-br_first(e));
            double q0,q3;
            ss_v12_julia_at(tick,&q0,&q3);
            br_write(r+56,q0);br_write(r+58,q3);
            return 3;
        }
    }
    return changed;
}
SS_EXPORT int br_visit_cross(BWord *v,BWord *r,int dir){
    return br_visit_walk(v,r,dir,1);
}
SS_EXPORT BWord br_visit_ticket(const BWord *v,BWord index){
    BWord off=v[B_PIN];
    while(off && index){off=v[off+B_OLDER];index--;}
    return off;
}
SS_EXPORT int br_visit_open(BWord *v,BWord *r,BWord ticket,BWord capacity){
    if(!ticket || capacity<br_visit_need(v))return 0;
    BWord q=v[B_PIN];
    while(q&&q!=ticket)q=v[q+B_OLDER];
    if(!q)return 0;
    const BWord *p=v+q;
    if(v[B_TIP]!=br_saved(p)||br_tip(v)!=br_saved_time(p,0)||br_start(v)!=br_saved_time(p,1))
        br_save(v,v[B_TIP],br_tip(v),br_start(v));
    v[B_HEAD]=v[B_TIP]=br_saved(p);v[B_REDO]=0;
    v[B_START]=p[B_SAVED_START];v[B_END]=p[B_SAVED_END];
    v[B_HI_START]=br_hi(br_saved_time(p,1));v[B_HI_END]=br_hi(br_saved_time(p,0));
    for(unsigned j=0;j<B_CLOCK;j++)r[j]=r[2*B_WORDS+j];
    for(BWord i=0;i<BR_CHART_CAP;i++)br_chart_buf[i]=i<br_chart_origin_len?br_chart_origin[i]:0u;
    br_chart_len=br_chart_origin_len;
    for(BWord at=v[B_HEAD];at;at=v[at+B_PARENT])br_xor(r,v+at);
    br_move(v,r,br_tip(v));
    return 1;
}
#endif
