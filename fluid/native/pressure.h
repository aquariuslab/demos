// A pressure operator over the existing MAC/FLIP coordinates. Each stage
// toggles a target by a function of unchanged coordinates. Inverse order
// restores every input bit. There is no per-sweep tape or correction LUT.
typedef struct {
    uint32_t *cell;
    float *diag;
    int first,second;
} RedBlack;
static float transfer_dt;
static int pressure_active;
static inline void combine(float *at,float value){
    uint32_t x,v; memcpy(&x,at,4);memcpy(&v,&value,4);x^=v;memcpy(at,&x,4);
}
static inline void transfer(float *at,float original,float pressure){
    // For the canonical pair, this becomes exactly fl(original-pressure).
    float result=original-pressure;
    uint32_t x,v,y;memcpy(&x,at,4);memcpy(&v,&original,4);memcpy(&y,&result,4);
    x^=v^y;memcpy(at,&x,4);
}
static RedBlack stencil(ApicGrid *a,float rest){
    const int gx=a->gx,gy=a->gy,gz=a->gz,area=gx*gy;
    const float mass=.05f*(rest*a->cell_vol);
    const float xx=a->inv_hx*a->inv_hx,yy=a->inv_hy*a->inv_hy,zz=a->inv_hz*a->inv_hz;
    if(a->n_cells>=0x1000000 || a->n_cells>a->nu || a->n_cells>a->nv || a->n_cells>a->nw)__builtin_trap();
    // wu,wv,ww are the retired master weights. P2G uses separate tbuf.
    RedBlack b={(uint32_t*)a->wv,a->ww,0,a->n_cells};
    uint8_t *type=a->cell_type;
    for(int i=0;i<a->n_cells;i++)type[i]=a->solid_mask[i]?2:a->mass[i]>mass;
    for(int k=0;k<gz;k++)for(int j=0;j<gy;j++)for(int i=0;i<gx;i++){
        int c=k*area+j*gx+i;
        if(type[c]!=1)continue;
        uint32_t mask=0;float d=0.f;
        if(i>0    &&type[c-1]!=2)    {mask|=1; d+=xx;}
        if(i+1<gx &&type[c+1]!=2)    {mask|=2; d+=xx;}
        if(j>0    &&type[c-gx]!=2)   {mask|=4; d+=yy;}
        if(j+1<gy &&type[c+gx]!=2)   {mask|=8; d+=yy;}
        if(k>0    &&type[c-area]!=2) {mask|=16;d+=zz;}
        if(k+1<gz &&type[c+area]!=2) {mask|=32;d+=zz;}
        int n=(i+j+k)&1 ? --b.second : b.first++;
        b.cell[n]=(mask<<24)|(uint32_t)c;
        b.diag[n]=d;
    }
    pressure_active=b.first+(a->n_cells-b.second);
    return b;
}
static void walls(ApicGrid *a){
    int gx=a->gx,gy=a->gy,gz=a->gz;
    // Domain walls first. Each interior blocked face has a single owner.
    for(int k=0;k<gz;k++){
        for(int j=0;j<gy;j++){
            int u=(k*gy+j)*(gx+1);
            combine(&a->u[u],a->u_prev[u]);combine(&a->u[u+gx],a->u_prev[u+gx]);
        }
        for(int i=0;i<gx;i++){
            int v=k*(gy+1)*gx+i;
            combine(&a->v[v],a->v_prev[v]);combine(&a->v[v+gx*gy],a->v_prev[v+gx*gy]);
        }
    }
    for(int w=0;w<gx*gy;w++){
        int top=w+gx*gy*gz;
        combine(&a->w[w],a->w_prev[w]);combine(&a->w[top],a->w_prev[top]);
    }
    for(int k=0;k<gz;k++)for(int j=0;j<gy;j++)for(int i=0;i<gx;i++){
        int c=(k*gy+j)*gx+i;
        if(a->cell_type[c]!=2)continue;
        int u=c+k*gy+j,v=c+k*gx;
        if(i>0   &&a->cell_type[c-1]!=2)combine(&a->u[u],a->u_prev[u]);
        if(i+1<gx)combine(&a->u[u+1],a->u_prev[u+1]);
        if(j>0   &&a->cell_type[c-gx]!=2)combine(&a->v[v],a->v_prev[v]);
        if(j+1<gy)combine(&a->v[v+gx],a->v_prev[v+gx]);
    }
}
static void divergence(ApicGrid *a,RedBlack s,float rest,float dt){
    const int gx=a->gx,gy=a->gy,area=gx*gy;
    const float inv=1.f/a->cell_vol;
    for(int j=0;j<pressure_active;j++){
        int c=(int)(s.cell[j<s.first?j:a->n_cells-1-(j-s.first)]&0xffffffu);
        int u=c+c/gx,v=c+(c/area)*gx;
        float d=(a->u[u+1]-a->u[u])*a->inv_hx+
                (a->v[v+gx]-a->v[v])*a->inv_hy+
                (a->w[c+area]-a->w[c])*a->inv_hz;
        float rho=a->mass[c]*inv;
        float drift=clamp_f((rho-rest)/rest,-.25f,.55f);
        if(drift>0.f)d-=.45f*drift/dt;
        combine(a->div_rhs+c,d);
    }
}
static void pressure(ApicGrid *a,RedBlack s){
    const int gx=a->gx,area=gx*a->gy;
    const float xx=a->inv_hx*a->inv_hx,yy=a->inv_hy*a->inv_hy,zz=a->inv_hz*a->inv_hz;
    float *work=a->wu;
    memset(work,0,a->n_cells*4);
    for(int sweep_id=0;sweep_id<14;sweep_id++){
        for(int j=0;j<pressure_active;j++){
            int n=j<s.first?j:a->n_cells-1-(j-s.first);
            uint32_t word=s.cell[n];unsigned m=word>>24;
            int c=(int)(word&0xffffffu);
            float sum=0.f;
            if(m&1) sum+=work[c-1]*xx;
            if(m&2) sum+=work[c+1]*xx;
            if(m&4) sum+=work[c-gx]*yy;
            if(m&8) sum+=work[c+gx]*yy;
            if(m&16)sum+=work[c-area]*zz;
            if(m&32)sum+=work[c+area]*zz;
            if(s.diag[n]>1e-8f){
                float target=(sum-a->div_rhs[c])/s.diag[n];
                work[c]+=1.62f*(target-work[c]);
            }
        }
    }
    for(int j=0;j<pressure_active;j++){
        int c=(int)(s.cell[j<s.first?j:a->n_cells-1-(j-s.first)]&0xffffffu);
        combine(a->p+c,work[c]);
    }
}
static void gradient(ApicGrid *a,RedBlack s){
    const int gx=a->gx,area=gx*a->gy;
    const float *p=a->p;
    for(int j=0;j<pressure_active;j++){
        uint32_t word=s.cell[j<s.first?j:a->n_cells-1-(j-s.first)];
        unsigned m=word>>24;int c=(int)(word&0xffffffu);
        int u=c+c/gx,v=c+(c/area)*gx;
        // A lower face belongs to this cell, an upper face to the
        // neighbour unless the neighbour is air. Solids are masked out.
        if(m&1)transfer(a->u+u,a->u_prev[u],(p[c]-p[c-1])*a->inv_hx);
        if((m&2)&&a->cell_type[c+1]!=1)transfer(a->u+u+1,a->u_prev[u+1],(p[c+1]-p[c])*a->inv_hx);
        if(m&4)transfer(a->v+v,a->v_prev[v],(p[c]-p[c-gx])*a->inv_hy);
        if((m&8)&&a->cell_type[c+gx]!=1)transfer(a->v+v+gx,a->v_prev[v+gx],(p[c+gx]-p[c])*a->inv_hy);
        if(m&16)transfer(a->w+c,a->w_prev[c],(p[c]-p[c-area])*a->inv_hz);
        if((m&32)&&a->cell_type[c+area]!=1)transfer(a->w+c+area,a->w_prev[c+area],(p[c+area]-p[c])*a->inv_hz);
    }
}
static void pressure_lift(ApicGrid *a,float rest,float dt,int backwards){
    RedBlack s=stencil(a,rest);
    if(backwards){gradient(a,s);pressure(a,s);divergence(a,s,rest,dt);walls(a);}
    else{walls(a);divergence(a,s,rest,dt);pressure(a,s);gradient(a,s);}
}
