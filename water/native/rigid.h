/* Sum mass and parallel-axis inertia before integrating a surviving
 * patch. Shape, momenta and contacts all use the same finite prisms.
 * Zero dt projects independent impulses onto the rigid velocity field. */
static V3 rigid_spin(Tensor I,V3 l,float mass){
    float x=1.f/mass;
    Tensor j={v3_mul(I.x,x),v3_mul(I.y,x),v3_mul(I.z,x)};
    return inverse_times(j,v3_mul(l,x));
}
static void rigid_step(int root,float dt,int contact){
    float mass=0;
    V3 centre={0},v={0},moment={0},delta={0};
    for(int i=root;i>=0;i=next_patch[i]){
        Piece *f=body.part+i;
        float m=piece_mass(f);
        if(contact){
            delta=v3_add(delta,v3_mul(v3_sub(f->p,free_centre[i]),m));
            f->p=free_centre[i];
        }
        mass+=m;
        centre=v3_add(centre,v3_mul(f->p,m));
        v=v3_add(v,v3_mul(f->v,m));
    }
    centre=v3_mul(centre,1/mass);
    v=v3_mul(v,1/mass);
    delta=v3_mul(delta,1/mass);
    Tensor I={0};
    for(int i=root;i>=0;i=next_patch[i]){
        Piece *f=body.part+i;
        float m=piece_mass(f);
        Principal axes=principal(f);
        V3 r=v3_sub(f->p,centre),dv=v3_sub(f->v,v);
        float tr=v3_dot(r,r);
        I.x=v3_add(I.x,v3_mul(v3_add(inertia(&axes,v3(1,0,0)),v3_sub(v3(tr,0,0),v3_mul(r,r.x))),m));
        I.y=v3_add(I.y,v3_mul(v3_add(inertia(&axes,v3(0,1,0)),v3_sub(v3(0,tr,0),v3_mul(r,r.y))),m));
        I.z=v3_add(I.z,v3_mul(v3_add(inertia(&axes,v3(0,0,1)),v3_sub(v3(0,0,tr),v3_mul(r,r.z))),m));
        moment=v3_add(moment,v3_mul(v3_add(inertia(&axes,f->w),v3_cross(r,dv)),m));
        if(contact){
            float low=ss_fmin(f->a.y,ss_fmin(f->b.y,f->c.y))-f->half*ss_abs(axes.z.y);
            delta.y=ss_fmax(delta.y,-f->p.y-low);
        }
    }
    V3 w=rigid_spin(I,moment,mass);
    Turn q={{0},1};
    float scale=0;
    if(dt>0){
        // Solve Euler's midpoint update directly in the current axes.
        // The Cayley rotation maps the new body momentum to the old
        // world momentum, even for an eccentric non-planar shard.
        V3 mid=w;
        for(int it=0;it<9;it++){
            V3 Im=v3_add(v3_mul(I.x,mid.x),v3_add(v3_mul(I.y,mid.y),v3_mul(I.z,mid.z)));
            V3 t=v3_add(w,v3_mul(rigid_spin(I,v3_cross(Im,mid),mass),.5f*dt));
            V3 gap=v3_sub(t,mid);mid=t;
            if(v3_dot(gap,gap)<1.e-13f*(1+v3_dot(w,w)))break;
        }
        q.v=v3_mul(mid,dt*.5f);scale=2.f/(1+v3_dot(q.v,q.v));
        w=rotated(v3_sub(v3_mul(mid,2),w),q,scale);
        delta=v3_mul(v,dt);
        delta.y-=4.903325f*dt*dt;
        v.y-=9.80665f*dt;
    }
    for(int i=root;i>=0;i=next_patch[i]){
        Piece *f=body.part+i;
        V3 r=v3_sub(f->p,centre);
        if(dt>0){
            r=rotated(r,q,scale);
            f->a=rotated(f->a,q,scale);
            f->b=rotated(f->b,q,scale);
            f->c=rotated(f->c,q,scale);
            f->p=v3_add(centre,r);
        }
        f->p=v3_add(f->p,delta);
        f->v=v3_add(v,v3_cross(w,r));f->w=w;
    }
}
static void share_impact(int contact){
    for(int i=0;i<(int)body.count;i++)
        if(parent_patch[i]==i&&next_patch[i]>=0)rigid_step(i,0,contact);
}
