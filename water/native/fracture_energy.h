/* Contact impulse and strain release on the actual partition of the
 * moving shell. All sums below use the same mass and rotational inertia
 * as the shard contact solver. */
typedef struct {V3 x,y,z;} Tensor;

static V3 inverse_times(Tensor I,V3 v){
    V3 a=v3_cross(I.y,I.z),b=v3_cross(I.z,I.x),c=v3_cross(I.x,I.y);
    float det=v3_dot(I.x,a);
    return v3_mul(v3(v3_dot(a,v),v3_dot(b,v),v3_dot(c,v)),1/ss_fmax(1.e-12f,det));
}
static float piece_mass(Piece *f){
    V3 n=v3_cross(v3_sub(f->b,f->a),v3_sub(f->c,f->a));
    return glass_mass(ss_sqrt(v3_dot(n,n)),f->half);
}
#include "rigid.h"
static void release_strain(V3 origin,V3 contact,float height,float critical){
    float M=0,mass[SHARDS];
    V3 centre=v3(0,0,0);
    for(int i=0;i<(int)body.count;++i){
        Piece *f=body.part+i;
        shapes[i].axes=principal(f);
        float m=mass[i]=piece_mass(f);
        M+=m;
        centre=v3_add(centre,v3_mul(f->p,m));
    }
    centre=v3_mul(centre,1.f/M);
    Tensor I={0};
    V3 drift=v3(0,0,0),moment=v3(0,0,0);
    for(int i=0;i<(int)body.count;++i){
        Piece *f=body.part+i;
        float m=mass[i];
        Principal *axes=&shapes[i].axes;
        V3 r=v3_sub(f->p,centre);
        float tr=v3_dot(r,r);
        I.x=v3_add(I.x,v3_mul(v3_add(inertia(axes,v3(1,0,0)),v3_sub(v3(tr,0,0),v3_mul(r,r.x))),m));
        I.y=v3_add(I.y,v3_mul(v3_add(inertia(axes,v3(0,1,0)),v3_sub(v3(0,tr,0),v3_mul(r,r.y))),m));
        I.z=v3_add(I.z,v3_mul(v3_add(inertia(axes,v3(0,0,1)),v3_sub(v3(0,0,tr),v3_mul(r,r.z))),m));

        /* Vary the released normal stress with distance from impact.
         * The nearest corner is loaded first and gives the spin arm. */
        V3 q=v3_sub(f->p,contact);
        V3 n=v3_norm(v3_cross(v3_sub(f->b,f->a),v3_sub(f->c,f->a)));
        if(v3_dot(n,r)<0)n=v3_mul(n,-1);
        V3 arm=f->a;
        if(v3_dot(q,f->b)<v3_dot(q,arm))arm=f->b;
        if(v3_dot(q,f->c)<v3_dot(q,arm))arm=f->c;
        float load=1.f/(1.f+v3_dot(q,q)/(height*height));
        f->v=v3_mul(n,.46f*load);
        f->w=v3_mul(inverse_inertia(axes,v3_cross(arm,f->v)),.38f);
    }
    open_cuts(contact,height,mass);
    share_impact(0);
    for(int i=0;i<(int)body.count;++i){
        Piece *f=body.part+i;
        float m=mass[i];
        Principal *axes=&shapes[i].axes;
        V3 r=v3_sub(f->p,centre);
        drift=v3_add(drift,v3_mul(f->v,m));
        moment=v3_add(moment,v3_mul(v3_add(v3_cross(r,f->v),inertia(axes,f->w)),m));
    }
    /* Remove net translation and rotation. Internal crack forces cannot
     * change either momentum of the shell. */
    drift=v3_mul(drift,1.f/M);
    V3 rotation=inverse_times(I,moment);
    float norm2=0;
    for(int i=0;i<(int)body.count;++i){
        Piece *f=body.part+i;
        V3 r=v3_sub(f->p,centre);
        f->v=v3_sub(f->v,v3_add(drift,v3_cross(rotation,r)));
        f->w=v3_sub(f->w,rotation);
        norm2+=mass[i]*(v3_dot(f->v,f->v)+v3_dot(f->w,inertia(&shapes[i].axes,f->w)));
    }
    V3 omega=v3(0,0,-body.w);
    V3 velocity=v3_add(body.v,v3_cross(omega,v3_sub(centre,origin)));
    V3 point=v3_sub(contact,centre),normal=v3(0,1,0);
    V3 torque=v3_cross(point,normal), response=inverse_times(I,torque);
    float inv=1.f/M+v3_dot(torque,response);
    float approach=ss_fmax(0,-velocity.y-v3_cross(omega,point).y);
    const float restitution=.19f, conversion=.35f;
    float impulse=(1+restitution)*approach/inv;
    velocity.y+=impulse/M;
    omega=v3_add(omega,v3_mul(response,impulse));
    /* Only a fraction of lost normal energy above the fracture threshold
     * can become relative motion. The remainder pays for new surfaces,
     * permanent damage, heat and sound. */
    float excess=ss_fmax(0,approach*approach-critical*critical);
    float scale=ss_sqrt(conversion*(1-restitution*restitution)*excess/
                        (inv*ss_fmax(norm2,1.e-10f)));
    for(int i=0;i<(int)body.count;++i){
        Piece *f=body.part+i;
        V3 r=v3_sub(f->p,centre);
        f->v=v3_add(v3_add(velocity,v3_cross(omega,r)),v3_mul(f->v,scale));
        f->w=v3_add(omega,v3_mul(f->w,scale));
    }
}
