/* A chip resting on a face has several simultaneous supports. Solve
 * normal and tangential contact together, allowing a later corner to
 * reduce an earlier one's impulse. No impulse persists across ticks. */
typedef struct {
    V3 r,rx,ry,rz;
    float target,normal,tangent,y,x,z;
} Foot;
static void table_contact(Piece *f,float dt){
    V3 v[3]={f->a,f->b,f->c};
    float bottom=ss_fmin(v[0].y,ss_fmin(v[1].y,v[2].y));
    if(f->p.y+bottom>f->half+1.e-6f)return;
    Principal axes=principal(f);
    V3 extent=v3_mul(axes.z,f->half);
    bottom-=ss_abs(extent.y);
    if(f->p.y+bottom>1.e-6f)return;
    f->p.y=-bottom;
    // A slight tilt can leave only one vertex touching the table. Include
    // neighbouring vertices which could cross it before the next substep.
    // Positive clearance still permits motion towards the support plane.
    float margin=dt*(ss_abs(f->v.y)+.17f);
    Foot feet[6];
    int count=0;
    for(int k=0;k<6;k++){
        V3 r=k<3?v3_add(v[k],extent):v3_sub(v[k-3],extent);
        float gap=r.y-bottom;
        if(gap>margin)continue;
        Foot *p=feet+count++;
        p->r=r;
        p->x=p->y=p->z=0;
        float vn=at_contact(f,r).y;
        p->target=gap>.00024f?-(gap-.00012f)/dt:(vn<-.17f?-.32f*vn:0);
        V3 x=v3(0,r.z,-r.y),y=v3(-r.z,0,r.x),z=v3(r.y,-r.x,0);
        p->rx=inverse_inertia(&axes,x);
        p->ry=inverse_inertia(&axes,y);
        p->rz=inverse_inertia(&axes,z);
        p->normal=1/(1+v3_dot(y,p->ry));
        // Reciprocal largest eigenvalue of the 2D tangential response.
        float a=v3_dot(x,p->rx),b=v3_dot(z,p->rz),c=v3_dot(x,p->rz);
        p->tangent=2/(2+a+b+ss_sqrt((a-b)*(a-b)+4*c*c));
    }
    for(int iteration=0;iteration<(count>1?14:5);iteration++){
        float largest=0;
        for(int k=0;k<count;k++){
            Foot *p=feet+k;
            float vn=at_contact(f,p->r).y;
            float y=ss_fmax(0,p->y+(p->target-vn)*p->normal);
            float dy=y-p->y;
            if(y==0 && dy==0)continue;
            p->y=y;
            f->v.y+=dy;
            f->w=v3_add(f->w,v3_mul(p->ry,dy));
            V3 slide=at_contact(f,p->r);
            float x=p->x-slide.x*p->tangent,z=p->z-slide.z*p->tangent;
            float mag=x*x+z*z,limit=.29f*y;
            if(mag>limit*limit){
                float ratio=limit/ss_sqrt(mag);
                x*=ratio;z*=ratio;
            }
            float dx=x-p->x,dz=z-p->z;
            p->x=x;p->z=z;
            f->v.x+=dx;f->v.z+=dz;
            f->w=v3_add(f->w,v3_add(v3_mul(p->rx,dx),v3_mul(p->rz,dz)));
            largest=ss_fmax(largest,dx*dx+dy*dy+dz*dz);
        }
        if(largest<1.e-15f)break;
    }
}
