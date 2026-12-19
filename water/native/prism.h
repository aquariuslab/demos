/* Principal axes of a uniform triangular prism. For centred corners
 * a,b,c and unit face normal n, its covariance is
 *   C = (aa' + bb' + cc')/12 + nn' half²/3.
 * Inertia per unit mass is trace(C) Id - C. The optical vertices are the
 * complete orientation state, including after restoring an earlier tick. */
typedef struct { V3 x,y,z,j,recip; } Principal;
static Principal principal(const Piece *f){
    V3 ab=v3_sub(f->b,f->a),ac=v3_sub(f->c,f->a);
    V3 u=v3_norm(ab),n=v3_norm(v3_cross(ab,ac)),v=v3_cross(n,u);
    float xx=0,yy=0,xy=0;
    V3 corner[3]={f->a,f->b,f->c};
    for(int i=0;i<3;i++){
        float x=v3_dot(corner[i],u),y=v3_dot(corner[i],v);
        xx+=x*x;yy+=y*y;xy+=x*y;
    }
    // One Jacobi rotation diagonalises the in-plane block. Pick the
    // smaller angle to avoid subtracting nearly equal eigenvalues.
    float d=xx-yy,delta=ss_sqrt(d*d+4*xy*xy);
    float t=delta>0 ? (2*xy)/(d>=0 ? d+delta : d-delta) : 0;
    V3 x=v3_norm(v3_add(u,v3_mul(v,t))),y=v3_cross(n,x);
    float a=ss_fmax(0,xx+xy*t)/12,b=ss_fmax(0,yy-xy*t)/12;
    float h=f->half*f->half/3;
    V3 j=v3(b+h,a+h,a+b);
    return (Principal){x,y,n,j,v3(1/j.x,1/j.y,1/j.z)};
}
static V3 to_axes(const Principal *p,V3 v){
    return v3(v3_dot(p->x,v),v3_dot(p->y,v),v3_dot(p->z,v));
}
static V3 from_axes(const Principal *p,V3 v){
    return v3_add(v3_mul(p->x,v.x),v3_add(v3_mul(p->y,v.y),v3_mul(p->z,v.z)));
}
static V3 diag3(V3 d,V3 v){return v3(d.x*v.x,d.y*v.y,d.z*v.z);}
static V3 inertia(const Principal *p,V3 w){
    return from_axes(p,diag3(p->j,to_axes(p,w)));
}
static V3 inverse_inertia(const Principal *p,V3 l){
    return from_axes(p,diag3(p->recip,to_axes(p,l)));
}
typedef struct { V3 v; float s; } Turn;
static V3 rotated(V3 a,Turn q,float scale){
    V3 d=v3_add(v3_mul(a,q.s),v3_cross(q.v,a));
    return v3_add(a,v3_mul(v3_cross(q.v,d),scale));
}
/* Torque-free Euler equations in principal coordinates. Solve the
 * implicit midpoint equation, then rotate the shape with that same
 * midpoint (Cayley map). Thus the change of body momentum cancels
 * the rotation of the frame, even when spin and momentum are oblique. */
static V3 mid_turn(V3 w,V3 rate,float dt,Turn *q){
    V3 mid=w;
    float tol=1.e-14f*v3_dot(w,w);
    for(int k=0;k<9;k++){
        V3 euler=v3(mid.y*mid.z,mid.z*mid.x,mid.x*mid.y);
        V3 next=v3_add(w,v3_mul(diag3(rate,euler),dt*.5f));
        V3 change=v3_sub(next,mid);
        mid=next;
        if(v3_dot(change,change)<=tol)break;
    }
    // Append the rotation (mid * dt/2, 1) in moving body coordinates.
    V3 a=v3_mul(mid,dt*.5f);
    float s=q->s-v3_dot(q->v,a);
    q->v=v3_add(q->v,v3_add(v3_mul(a,q->s),v3_cross(q->v,a)));
    q->s=s;
    return v3_sub(v3_mul(mid,2),w);
}
static void tumble(Piece *f,float dt){
    float speed2=v3_dot(f->w,f->w);
    if(speed2<1.e-12f)return;
    Principal frame=principal(f);
    V3 j=frame.j;
    V3 rate=diag3(frame.recip,v3(j.y-j.z,j.z-j.x,j.x-j.y));
    V3 start=to_axes(&frame,f->w),w=start;
    // Compose three symmetric free turns to fourth order (Yoshida,
    // doi:10.1016/0375-9601(90)90092-3). Only orientation is composed.
    // Impacts, friction and gravity act once at the physical timestep.
    const float outer=1.35120719196f,inner=1-2*outer;
    Turn q={v3(0,0,0),1};
    int n=1+(int)(dt*ss_sqrt(speed2)/.08f);
    float h=dt/n;
    for(int i=0;i<n;i++){
        w=mid_turn(w,rate,h*outer,&q);
        w=mid_turn(w,rate,h*inner,&q);
        w=mid_turn(w,rate,h*outer,&q);
        if(q.s*q.s+v3_dot(q.v,q.v)>4){
            q.v=v3_mul(q.v,.5f);q.s*=.5f;
        }
    }
    q.v=from_axes(&frame,q.v);
    float scale=2/(q.s*q.s+v3_dot(q.v,q.v));
    f->a=rotated(f->a,q,scale);
    f->b=rotated(f->b,q,scale);
    f->c=rotated(f->c,q,scale);
    V3 spin=v3_add(f->w,from_axes(&frame,v3_sub(w,start)));
    f->w=rotated(spin,q,scale);
}
