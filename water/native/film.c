#include "film.h"

// One material population. Near the table the support normal is known,
// so transfer the supported fraction of each parcel into a column. The
// complement remains in the 3D field. Both are rebuilt from the same pose.
// Cf. Härdi, Schreiner & Janoske, CMAME 358, 112639 (2020).
#define N FILM_SIDE
#define SIZE FILM_AREA
#define PARCELS SS_OPT_MAX_ENTITIES
Film film;
#ifdef SS_WATER
#include "evaluation.h"
#define temp (ss_water_film()->tmp)
#define weighted (ss_water_film()->wide)
#define narrow (ss_water_film()->thin)
#else
static float temp[SIZE],weighted[SIZE],narrow[SIZE];
#endif
typedef struct {float a,b,c,d;} Basis;
typedef struct {int k;Basis u,v;} Stencil;
static Stencil grid[PARCELS];
static int mobile[PARCELS];
static inline float sat(float a){return a<0?0:a>1?1:a;}
static inline float ramp(float a){float t=sat(a);return t*t*(3-2*t);}
static inline float high(float a,float b){return a>b?a:b;}
static inline float low(float a,float b){return a<b?a:b;}

// Cubic cardinal splines reproduce constant and linear fields. Compute the
// four weights only once per axis, then use the transpose for every gather.
static inline Basis weights(float x){
    float y=1-x;
    return (Basis){y*y*y/6.f,2.f/3.f-.5f*x*x*(2-x),2.f/3.f-.5f*y*y*(2-y),x*x*x/6.f};
}
static inline void spread(float *p,Basis b,float w){
    p[-1]+=b.a*w;p[0]+=b.b*w;p[1]+=b.c*w;p[2]+=b.d*w;
}
static inline float get(const float *p,Basis b){
    return p[-1]*b.a+p[0]*b.b+p[1]*b.c+p[2]*b.d;
}
static inline void deposit(float *field,Stencil s,float h){
    Basis u=s.u,v=s.v;
    float *p=field+s.k;
    spread(p-N,u,h*v.a);spread(p,u,h*v.b);spread(p+N,u,h*v.c);spread(p+2*N,u,h*v.d);
}
static inline float sample(const float *field,Stencil s,int off){
    Basis u=s.u,v=s.v;
    const float *p=field+s.k+off;
    return v.a*get(p-N,u)+v.b*get(p,u)+v.c*get(p+N,u)+v.d*get(p+2*N,u);
}
// Separable, symmetric and nonnegative. All stencils stay within the
// dry margin. Each pass preserves the spatial integral and centroid.
// All cubic deposits fit in [lo,hi). A horizontal pass leaves this
// interval unchanged. Its vertical partner extends it by 2*s on each
// side. The 18-cell dry margin also covers the cubic and gradient taps.
typedef struct {int lo,hi;} Rows;
static inline Rows widen(Rows a,int n){return (Rows){a.lo-n,a.hi+n};}
static inline void clear_rows(float *p,Rows a){
    __builtin_memset(p+a.lo*N,0,(a.hi-a.lo)*N*sizeof(*p));
}
static inline Rows smooth(float *p,int s,Rows a){
    Rows b=widen(a,2*s),read=widen(b,2*s);
    // Scratch may have just held a pressure solve or a different pool.
    clear_rows(temp,(Rows){read.lo,a.lo});
    clear_rows(temp,(Rows){a.hi,read.hi});
    for(int k=a.lo*N;k<a.hi*N;k++)
        temp[k]=.0625f*((p[k-2*s]+p[k+2*s])+4*(p[k-s]+p[k+s])+6*p[k]);
    s*=N;
    for(int k=b.lo*N;k<b.hi*N;k++)
        p[k]=.0625f*((temp[k-2*s]+temp[k+2*s])+4*(temp[k-s]+temp[k+s])+6*temp[k]);
    return b;
}
static inline void broad(float *p,Rows a){
    smooth(p,2,smooth(p,1,a));
}
// Long-wave limit of the gravity-wave dispersion relation. For depth H,
// omega^2/(g H k^2) = tanh(kH)/(kH) = 1 - (kH)^2/3 + O((kH)^4).
// The two binomial filters cost 5/2, two cubic transfers 1/3 and the
// central difference 1/6 in the coefficient of (k cell)^2. Recover that
// loss without turning off smoothing at the parcel scale.
//
// Let G be the skew pressure gradient formed from spread and gather and
// L the symmetric negative grid Laplacian. Apply A G L + G L A, with
// diagonal A = a(H/cell) at each parcel, so the two sides of a contact
// get opposite impulses even across a depth change. Around constant depth
// t = H/cell the coefficient 2a + t a' = 3/(1+t^2/18)^2 has expansion
// 3 - t^2/3. This bounded approximation is for a shallow supported layer.
static void curvature(const float *field,Rows a){
    // Three nodes keep the short correction away from grid-scale noise.
    const int h=3;
    // Only the cross sample adds an extra row to the cubic stencil.
    for(int k=(a.lo-1)*N;k<(a.hi+1)*N;k++){
        const float *q=field+k;
        temp[k]=(4*q[0]-(q[h]+q[-h]+q[N*h]+q[-N*h]))*(1.f/(h*h));
    }
}
// Evaluate horizontal cubic rows at x-1, x, x+1 together. The centre
// lane is reused at three vertical offsets. No reassociation of a sum.
typedef float Row __attribute__((vector_size(16)));
static inline Row stripe(const float *p){
    Row r;
    __builtin_memcpy(&r,p,sizeof r);
    return r;
}
static inline Row row(const float *p,Basis u){
    return stripe(p-2)*u.a+stripe(p-1)*u.b+stripe(p)*u.c+stripe(p+1)*u.d;
}
typedef struct {float value,x,z;} Cross;
static inline Cross cross_sample(const float *field,Stencil s){
    const float *p=field+s.k;
    Basis u=s.u,v=s.v;
    Row a=row(p-N,u),b=row(p,u),c=row(p+N,u),d=row(p+2*N,u);
    Row mid=v.a*a+v.b*b+v.c*c+v.d*d;
    float low_z=v.a*get(p-2*N,u)+v.b*a[1]+v.c*b[1]+v.d*c[1];
    float high_z=v.a*b[1]+v.b*c[1]+v.c*d[1]+v.d*get(p+3*N,u);
    return (Cross){mid[1],mid[2]-mid[0],high_z-low_z};
}
static void layer_pressure(int n,float delta,Rows rows){
    float inv=1/film.cell,s=.5f*inv;
    curvature(film.height,rows);
    clear_rows(weighted,widen(rows,1));
    for(int j=0;j<n;j++){
        int i=mobile[j];
        if(!film.share[i])continue;
        Stencil p=grid[i];
        Cross h=cross_sample(film.height,p),q=cross_sample(temp,p);
        film.depth[i]=h.value;
        float t=h.value*inv;
        float a=1.5f/(1+t*t/18);
        film.slope_x[i]=s*(h.x+a*q.x);
        film.slope_z[i]=s*(h.z+a*q.z);
        deposit(weighted,p,film.share[i]*delta*a);
    }
    broad(weighted,rows);
    curvature(weighted,rows);
    for(int j=0;j<n;j++){
        int i=mobile[j];
        if(!film.share[i])continue;
        Stencil p=grid[i];
        Cross q=cross_sample(temp,p);
        film.slope_x[i]+=s*q.x;
        film.slope_z[i]+=s*q.z;
    }
}
// The pressure stencil deliberately smooths over several cells. At a
// steep bank its tails would show a wet surface well beyond the water.
// Narrow the optical footprint where there is a contiguous layer. Leave
// isolated parcels broad. Partition each volume *before* filtering so
// both kernels keep its mass and centre, even across a change of width.
static void optical_layer(int n,float d,float delta,Rows rows){
    clear_rows(narrow,widen(rows,4));
    clear_rows(weighted,widen(rows,1));
    for(int k=0;k<n;k++){
        int i=mobile[k];
        if(!film.share[i])continue;
        Stencil p=grid[i];
        float v=film.share[i]*delta;
        // Only sharpen the bank. Look three parcel widths outward
        // along eight directions on the fine lattice. The interior
        // keeps the broad filter even when the pool is deep.
        float h=sample(film.height,p,0);
        float a=ramp(2.f*h/d-.5f);
        if(a>0){
            const int offsets[]={6,6*N,4*N+4,4*N-4};
            float across=h;
            for(int k=0;k<4;k++){
                int j=offsets[k];
                across=low(across,low(sample(film.height,p,j),sample(film.height,p,-j)));
            }
            a*=ramp(1.35f-2.f*across/h);
        }
        deposit(narrow,p,v*a);
        deposit(weighted,p,v*(1-a));
    }
    // Apply the common final pass once. The other band has twice its stride.
    Rows wide=smooth(weighted,2,rows);
    for(int k=wide.lo*N;k<wide.hi*N;k++)film.height[k]=narrow[k]+weighted[k];
    clear_rows(film.height,(Rows){wide.lo-1,wide.lo});
    clear_rows(film.height,(Rows){wide.hi,wide.hi+1});
    Rows full=smooth(film.height,1,wide);
    for(int k=full.lo*N;k<full.hi*N;k++)film.peak=high(film.peak,film.height[k]);
}
void table_layer(float d,int vessel,const uint8_t *inside,
                 const float *x,const float *y,const float *z,int for_pressure){
    film.equivalent=0;
    film.peak=0;
    film.cell=d*.5f;
    film.x=film.z=0;
    __builtin_memset(film.share,0,sizeof film.share);
    int n=0,roots=0;
    float xa=1e5f,xb=-1e5f,za=xa,zb=xb;
    for(int i=0;i<PARCELS;i++){
        if((vessel&&inside[i]) || !(y[i]<2.35f*d&&y[i]>=0) ||
           !(x[i]*x[i]+z[i]*z[i]<9999))continue;
        xa=low(xa,x[i]);xb=high(xb,x[i]);za=low(za,z[i]);zb=high(zb,z[i]);
        if(y[i]<.91f*d)roots++;
        mobile[n++]=i;
    }
    if(!roots || !(d>.0001f)){film.height[0]=0;return;}
    // Fixed world pitch through ordinary motion. Expand only if the wet
    // footprint would otherwise outrun the integration domain.
    float cell=film.cell,span=high(xb-xa,zb-za);
    while(span>cell*(N-36))cell*=1.25f;
    float inv=1/cell,delta=d*d*d*inv*inv;
    float x0=__builtin_floorf(.5f*(xa+xb)*inv)-N/2;
    float z0=__builtin_floorf(.5f*(za+zb)*inv)-N/2;
    Rows rows={N,0};
    film.x=x0*cell;film.z=z0*cell;film.cell=cell;
    __builtin_memset(film.height,0,sizeof film.height);
    for(int k=0;k<n;k++){
        int i=mobile[k];
        float u=x[i]*inv-x0,v=z[i]*inv-z0;
        int a=(int)u,b=(int)v;
        if(b-1<rows.lo)rows.lo=b-1;
        if(b+3>rows.hi)rows.hi=b+3;
        Stencil s=grid[i]=(Stencil){b*N+a,weights(u-a),weights(v-b)};
        float root=ramp((.91f-y[i]/d)/.35f);
        film.share[i]=root;
        if(root>0)deposit(film.height,s,root*delta);
    }
    // Only a column connected to the table can collect overlying water.
    // An airborne bead near a dry part of the floor remains a free surface.
    broad(film.height,rows);
    for(int k=0;k<n;k++){
        int i=mobile[k];
        float anchored=ramp(sample(film.height,grid[i],0)/(.23f*d));
        float contact=ramp((2.35f-y[i]/d)/.91f);
        float w=high(film.share[i],anchored*contact);
        film.share[i]=w;
        film.equivalent+=w;
    }
    clear_rows(film.height,widen(rows,6));
    for(int k=0;k<n;k++){
        int i=mobile[k];
        if(film.share[i]>0)deposit(film.height,grid[i],film.share[i]*delta);
    }
    broad(film.height,rows);
    if(for_pressure)layer_pressure(n,delta,rows);
    else optical_layer(n,d,delta,rows);
}
