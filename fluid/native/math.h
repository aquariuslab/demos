#include "coefficients.h"
typedef union {float f;uint32_t u;} Word;
static inline float sine_polynomial(float arg){
    double x=arg;
    int wide=x>=120.;
    int k=(int)__builtin_nearbyint(x*(wide?0.31830988618379067154:0.63661977236758134308));
    if(wide)k*=2;
    double r=(x-k*0x1.921fb544p+0)-k*(wide?0x1.0b4611a626331p-34:0x1.921fb54442d18p+0-0x1.921fb544p+0);
    double z=r*r;
    const double *a=p[wide?2:k&1];
    double s=((a[3]*z+a[2])*z+a[1])*z+a[0];
    double y=(k&1)?1.+z*s:r+(z*r)*s;
    return (float)((k&2)?-y:y);
}
static inline float exponential_polynomial(float arg){
    if(arg<=-104.f)return 0.f;
    double x=arg;
    int k=(int)__builtin_nearbyint(x*184.66496523378731614);
    double r=((x-k*(0x1.62e42fep-1/128.))-k*(0x1.f473de6af278fp-30/128.))*(256./0.693147180559945309417);
    double y=p[3][0]+r*(p[3][1]+r*p[3][2]);
    union {uint64_t u;double d;} q={.d=exp128[k&127]};
    q.u+=(uint64_t)(k>>7)<<52;
    return (float)(q.d+q.d*y);
}
