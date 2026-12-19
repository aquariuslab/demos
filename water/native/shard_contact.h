/* Finite thickness is shared with the optical intersector. Rebuild scratch
 * data in index order each substep so a restored frame has no hidden cache. */
typedef struct {
    Piece *f;
    V3 edge[4], side[3], lo, hi;
    Principal axes;
    int exchanged;
    float inv_mass, rad;
    uint8_t n3a;
} ShardShape;
static ShardShape shapes[SHARDS];
static int sweep[SHARDS];

static float glass_mass(float double_area, float half) {
    return ss_fmax(1.e-7f,double_area*half*6650.f);
}
static void shard_shape(ShardShape *s, Piece *f) {
    s->f=f;
    s->exchanged=0;
    s->edge[0]=v3_sub(f->b,f->a);
    s->edge[1]=v3_sub(f->c,f->b);
    s->edge[2]=v3_sub(f->a,f->c);
    V3 cross=v3_cross(s->edge[0],s->edge[1]);
    float area=ss_sqrt(v3_dot(cross,cross));
    V3 n=v3_mul(cross,1.f/ss_fmax(1.e-8f,area));
    s->edge[3]=n;
    for(int k=0;k<3;++k)s->side[k]=v3_cross(s->edge[k],n);
    s->inv_mass=1.f/glass_mass(area,f->half);
    s->axes=principal(f);
    V3 r=v3_mul(v3(ss_abs(n.x),ss_abs(n.y),ss_abs(n.z)),f->half);
    float r2a=v3_dot(f->a,f->a),r2b=v3_dot(f->b,f->b),r2c=v3_dot(f->c,f->c);
    s->rad=ss_sqrt(ss_fmax(r2a,ss_fmax(r2b,r2c)))+f->half;
    float sp2=v3_dot(f->v,f->v)+v3_dot(f->w,f->w);
    s->n3a=(sp2>1.e-4f)?1u:0u;
    s->lo=v3_sub(v3_add(f->p,v3(ss_fmin(f->a.x,ss_fmin(f->b.x,f->c.x)),
                                ss_fmin(f->a.y,ss_fmin(f->b.y,f->c.y)),
                                ss_fmin(f->a.z,ss_fmin(f->b.z,f->c.z)))),r);
    s->hi=v3_add(v3_add(f->p,v3(ss_fmax(f->a.x,ss_fmax(f->b.x,f->c.x)),
                                ss_fmax(f->a.y,ss_fmax(f->b.y,f->c.y)),
                                ss_fmax(f->a.z,ss_fmax(f->b.z,f->c.z)))),r);
}
typedef struct { float depth; V3 n; } Overlap;
static int overlap_on(const ShardShape *a,const ShardShape *b,V3 axis,Overlap *best) {
    float l2=v3_dot(axis,axis);
    if(l2<1.e-14f)return 1;
    Piece *f=a->f,*g=b->f;
    float u=v3_dot(f->a,axis),v=v3_dot(f->b,axis),w=v3_dot(f->c,axis);
    float x=v3_dot(g->a,axis),y=v3_dot(g->b,axis),z=v3_dot(g->c,axis);
    float offset=v3_dot(v3_sub(g->p,f->p),axis);
    float width=f->half*ss_abs(v3_dot(a->edge[3],axis))+g->half*ss_abs(v3_dot(b->edge[3],axis));
    float pos=ss_fmax(u,ss_fmax(v,w))-ss_fmin(x,ss_fmin(y,z))+width-offset;
    float neg=ss_fmax(x,ss_fmax(y,z))-ss_fmin(u,ss_fmin(v,w))+width+offset;
    float d=ss_fmin(pos,neg);
    if(d<=0)return 0;
    if(d*d<best->depth*best->depth*l2) {
        float inv=1.f/ss_sqrt(l2);
        best->n=v3_mul(axis,pos<neg?inv:-inv);
        best->depth=d*inv;
    }
    return 1;
}
/* Centre the contact on the common volume. Clip the nine edges of one
 * triangular prism against the five planes of the other, in both directions.
 * A corner strike then applies its impulse away from the centre of mass. */
static void clip_edges(const ShardShape *a,const ShardShape *b,V3 *sum,int *count) {
    Piece *f=a->f,*g=b->f;
    V3 t=v3_sub(f->p,g->p),r=v3_mul(a->edge[3],f->half);
    V3 p[3]={f->a,f->b,f->c};
    V3 planes[5]={b->edge[3],v3_mul(b->edge[3],-1),b->side[0],b->side[1],b->side[2]};
    float bound[5]={g->half,g->half,v3_dot(g->a,planes[2]),v3_dot(g->b,planes[3]),v3_dot(g->c,planes[4])};
    for(int i=0;i<9;++i) {
        int k=i%3;
        V3 start=v3_add(v3_add(t,p[k]),i<3?r:v3_mul(r,-1));
        V3 dir=i<6?a->edge[k]:v3_mul(r,2);
        float low=0,high=1;
        for(int j=0;j<5;++j){
            /* Include a shared edge on both faces despite a one-ulp dot
             * product difference. Losing just one edge adds spurious torque. */
            float dist=bound[j]-v3_dot(planes[j],start)+1.e-7f,rate=v3_dot(planes[j],dir);
            if(rate>1.e-9f)high=ss_fmin(high,dist/rate);
            else if(rate< -1.e-9f)low=ss_fmax(low,dist/rate);
            else if(dist<0)high=-1;
            if(low>high)break;
        }
        if(low>high)continue;
        *sum=v3_add(*sum,v3_add(g->p,v3_add(start,v3_mul(dir,(low+high)*.5f))));
        ++*count;
    }
}
static V3 at_contact(Piece *f,V3 arm) {
    return v3_add(f->v,v3_cross(f->w,arm));
}
static float axis_impulse(ShardShape *a,ShardShape *b,V3 r,V3 s,V3 n,float dv,float limit) {
    V3 x=v3_cross(r,n),y=v3_cross(s,n);
    V3 dw1=v3_mul(inverse_inertia(&a->axes,x),a->inv_mass);
    V3 dw2=v3_mul(inverse_inertia(&b->axes,y),b->inv_mass);
    float inv=a->inv_mass+b->inv_mass+v3_dot(x,dw1)+v3_dot(y,dw2);
    float j=ss_fmin(limit,dv/inv);
    a->f->v=v3_sub(a->f->v,v3_mul(n,j*a->inv_mass));
    b->f->v=v3_add(b->f->v,v3_mul(n,j*b->inv_mass));
    a->f->w=v3_sub(a->f->w,v3_mul(dw1,j));
    b->f->w=v3_add(b->f->w,v3_mul(dw2,j));
    return j;
}
static void shard_pair(ShardShape *a,ShardShape *b) {
    Overlap m={1.e6f,{0,0,0}};
    if(!overlap_on(a,b,a->edge[3],&m)||!overlap_on(a,b,b->edge[3],&m))return;
    for(int i=0;i<3;++i)
        if(!overlap_on(a,b,a->side[i],&m)||!overlap_on(a,b,b->side[i],&m))return;
    for(int i=0;i<4;++i)for(int j=0;j<4;++j)
        if(!overlap_on(a,b,v3_cross(a->edge[i],b->edge[j]),&m))return;

    a->exchanged=b->exchanged=1;
    Piece *f=a->f,*g=b->f;
    V3 centre=v3(0,0,0);int count=0;
    clip_edges(a,b,&centre,&count);clip_edges(b,a,&centre,&count);
    centre=count?v3_mul(centre,1.f/count):v3_mix(f->p,g->p,.5f);
    V3 r=v3_sub(centre,f->p),s=v3_sub(centre,g->p);
    V3 v=v3_sub(at_contact(g,s),at_contact(f,r));
    float vn=v3_dot(v,m.n);
    if(vn<0) {
        float bounce=vn<-.18f?.29f:0;
        float j=axis_impulse(a,b,r,s,m.n,-(1+bounce)*vn,1.e8f);
        v=v3_sub(at_contact(g,s),at_contact(f,r));
        V3 tangent=v3_sub(v,v3_mul(m.n,v3_dot(v,m.n)));
        float speed=ss_sqrt(v3_dot(tangent,tangent));
        if(speed>1.e-6f)axis_impulse(a,b,r,s,v3_mul(tangent,-1/speed),speed,.28f*j);
    }
    /* Split position correction from velocity. Never add bounce energy for
     * a resting stack, or push the lowest fragment through the tabletop. */
    float shift=.62f*ss_fmax(0,m.depth-.00035f)/(a->inv_mass+b->inv_mass);
    f->p=v3_sub(f->p,v3_mul(m.n,shift*a->inv_mass));
    g->p=v3_add(g->p,v3_mul(m.n,shift*b->inv_mass));
}
static void inter_shard_contacts(int n) {
    for(int i=0;i<n;++i) {
        shard_shape(&shapes[i],&body.part[i]);
        int j=i;
        while(j && shapes[sweep[j-1]].lo.x>shapes[i].lo.x) {
            sweep[j]=sweep[j-1];--j;
        }
        sweep[j]=i;
    }
    extern int ss_water_interactive;
    const int fast_shards = ss_water_interactive;
    for(int i=0;i<n;++i) {
        ShardShape *a=&shapes[sweep[i]];
        for(int j=i+1;j<n;++j) {
            ShardShape *b=&shapes[sweep[j]];
            if(b->lo.x>=a->hi.x)break;
            if(b->lo.y>=a->hi.y||b->hi.y<=a->lo.y||b->lo.z>=a->hi.z||b->hi.z<=a->lo.z)continue;
            if(fast_shards && !a->n3a && !b->n3a)continue;
            V3 dp=v3_sub(b->f->p,a->f->p);
            float rsum=a->rad+b->rad;
            if(v3_dot(dp,dp)>=rsum*rsum)continue;
            if(body.join[sweep[i]] && parent_patch[sweep[i]]==parent_patch[sweep[j]])continue;
            shard_pair(a,b);
        }
    }
    for(int i=0;i<n;++i) {
        Piece *f=&body.part[i];
        float y=ss_fmin(f->a.y,ss_fmin(f->b.y,f->c.y));
        f->p.y=ss_fmax(f->p.y,f->half*ss_abs(shapes[i].edge[3].y)-y);
    }
}
