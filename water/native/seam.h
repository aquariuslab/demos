/* Native geometric conformance port. Lengths in 1/64 m. Velocities in
 * 1/64 m/s. All contacts found from swept intervals. The common positive
 * denominator scales positions and the clock. No float comparisons.
 * Inputs [denominator, x,y,z,vx,vy,vz per cube]. Receipt rows below.
 * This diagnostic never contributes to the fluid or rod contact counts. */
typedef struct { int64_t n,d; } Gap;
typedef struct { Gap t; int a,b,axis,ambiguous; } Entrance;
static int64_t cubes[1+6*3], logbook[1+8*32];
SS_EXPORT int64_t *ss_v12_cubes(void){return cubes;}
SS_EXPORT int64_t *ss_v12_logbook(void){return logbook;}
static int earlier(Gap a,Gap b){return a.n*b.d<b.n*a.d;}
static int equal_time(Gap a,Gap b){return a.n*b.d==b.n*a.d;}
static int64_t gcd64(int64_t a,int64_t b){
    if(a<0)a=-a;
    while(b){int64_t r=a%b;a=b;b=r;}
    return a;
}
static void consider(Entrance *hit,Gap t,int a,int b,int axis,int ambiguous){
    if(t.n<0 || earlier(hit->t,t))return;
    if(hit->a>=0 && equal_time(t,hit->t)){
        /* The four expanded jambs overlap. Coincident copies of one wall
         * are one normal. Other simultaneous contacts require a joint solve. */
        if(hit->a!=a||hit->b!=b||hit->axis!=axis||ambiguous)hit->ambiguous=1;
        return;
    }
    hit->a=a; hit->b=b; hit->t=t; hit->axis=axis; hit->ambiguous=ambiguous;
}
static void sweep(Entrance *hit,int a,int b,const int *box,int64_t D){
    const int64_t *A=cubes+1+6*a, *B=b>=0?cubes+1+6*b:0;
    Gap enter={-1,1},leave={0,1};
    int axis=-1,tie=0,haveExit=0,grazing=0;
    for(int j=0;j<3;j++){
        int64_t x=A[j]-(B?B[j]:0),v=A[3+j]-(B?B[3+j]:0);
        int64_t lo=D*box[j*2]-x,hi=D*box[j*2+1]-x;
        if(!v){
            if(lo>0||hi<0)return;
            if(!lo||!hi)grazing=1;
            continue;
        }
        Gap in=v>0?(Gap){lo,v}:(Gap){-hi,-v};
        Gap out=v>0?(Gap){hi,v}:(Gap){-lo,-v};
        if(axis<0||earlier(enter,in)){enter=in;axis=j;tie=0;}
        else if(equal_time(enter,in))tie=1;
        if(!haveExit||earlier(out,leave)){leave=out;haveExit=1;}
    }
    if(axis<0||enter.n<0||earlier(leave,enter))return;
    consider(hit,enter,a,b,axis,tie||grazing||equal_time(leave,enter));
}
SS_EXPORT int ss_v12_sweep(int count,int seconds){
    if(frozen_at>=0)return -1;
    if(count<1||count>3||seconds<1||seconds>32||cubes[0]<1||cubes[0]>1000000000)return -2;
    const int wall[4][6]={{60,68,-4,28,-4,68},{60,68,36,68,-4,68},
                          {60,68,-4,68,-4,28},{60,68,-4,68,36,68}};
    const int shell[3]={188,60,60},pair[6]={-8,8,-8,8,-8,8};
    int64_t D=cubes[0],clock=0;
    logbook[0]=0;
    for(int i=0;i<count;i++)for(int j=0;j<3;j++){
        const int64_t *x=cubes+1+6*i;
        if(x[j]<4*D||x[j]>shell[j]*D||x[j+3]>128||x[j+3]<-128)return -2;
    }
    while(clock<seconds*D){
        Entrance next={{seconds*D-clock,1},-1,-1,-1,0};
        for(int i=0;i<count;i++){
            const int64_t *x=cubes+1+6*i;
            for(int j=0;j<3;j++){
                const int64_t v=x[j+3];
                if(v)consider(&next,v>0?(Gap){D*shell[j]-x[j],v}:(Gap){x[j]-4*D,-v},i,-2,j,0);
            }
            for(int k=0;k<4;k++)sweep(&next,i,-1,wall[k],D);
            for(int k=i+1;k<count;k++)sweep(&next,i,k,pair,D);
        }
        if(next.ambiguous)return -3;
        if(next.a>=0&&logbook[0]>=32)return -4;
        int64_t n=next.t.n,d=next.t.d,f=gcd64(n,d);n/=f;d/=f;
        clock=clock*d+n;
        D*=d;
        f=gcd64(D,clock);
        for(int i=0;i<count;i++)for(int j=0;j<3;j++){
            int64_t *x=cubes+1+6*i+j;
            *x=*x*d+x[3]*n;
            f=gcd64(*x,f);
        }
        D/=f; clock/=f; cubes[0]=D;
        for(int i=0;i<count;i++)for(int j=0;j<3;j++)cubes[1+6*i+j]/=f;
        if(D>1000000000)return -5;
        if(next.a<0)break;
        int64_t *a=cubes+4+6*next.a+next.axis,*b=next.b>=0?cubes+4+6*next.b+next.axis:0;
        int64_t *row=logbook+1+8*logbook[0]++;
        row[0]=clock;row[1]=D;row[2]=next.a;row[3]=next.b;row[4]=next.axis;
        row[5]=*a;row[6]=b?*b:0;row[7]=cubes[1+6*next.a+next.axis];
        if(b){int64_t tmp=*a;*a=*b;*b=tmp;}else *a=-*a;
    }
    return (int)logbook[0];
}
