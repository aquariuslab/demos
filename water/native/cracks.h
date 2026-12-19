/* Impact-local refinement of a tapered shell. The coarse radial cuts use
 * the onset energy. Further cuts compete for the remaining normal work.
 * Both faces sharing a split edge get the very same new endpoint. No
 * topology or crack decisions survive outside the resulting rigid bodies. */
typedef struct { V3 p; float phase; int on_wall; } CrackPoint;
typedef struct { int a,b,c,base; float score; } CrackFace;
static CrackPoint point[SHARDS+3];
static CrackFace face[SHARDS];
static float separation2(V3 a,V3 b){
    V3 v=v3_sub(a,b);
    return v3_dot(v,v);
}
static CrackPoint on_shell(float angle,float y,float rb,float slope,float wall){
    float r=rb+slope*y-wall*.5f;
    float c=ss_cos(angle),s=ss_sin(angle);
    r/=ss_sqrt(c*c+s*s);
    return (CrackPoint){v3(r*c,y,r*s),angle,1};
}
static float face_area2(V3 a,V3 b,V3 c){
    V3 n=v3_cross(v3_sub(b,a),v3_sub(c,a));
    return ss_sqrt(v3_dot(n,n));
}
#include "flaws.h"
static void crack_face(int slot,int a,int b,int c,int bottom,V3 load,float radius){
    V3 p=point[a].p,q=point[b].p,r=point[c].p;
    float ab=separation2(p,q),bc=separation2(q,r),ca=separation2(r,p);
    // Split the longest edge first. Cyclic permutations retain the winding.
    if(bc>ab && bc>=ca){int i=a;a=b;b=c;c=i;ab=bc;}
    else if(ca>ab){int i=a;a=c;c=b;b=i;ab=ca;}
    V3 centre=v3_mul(v3_add(p,v3_add(q,r)),1.f/3);
    float d2=separation2(centre,load)/(radius*radius);
    float stress=.19f+1.f/(.15f+d2);
    float score=stress*ss_sqrt(ab)*face_area2(p,q,r)/resistance_at(centre,radius);
    face[slot]=(CrackFace){a,b,c,bottom,score};
}
static int other_corner(CrackFace f,int a,int b){
    if((f.a==a && f.b==b)||(f.a==b && f.b==a))return f.c;
    if((f.b==a && f.c==b)||(f.b==b && f.c==a))return f.a;
    if((f.c==a && f.a==b)||(f.c==b && f.a==a))return f.b;
    return -1;
}
// Branch tips are known before release. Two neighbouring wall patches
// may still connect along either diagonal. Allow the alternative only in
// a convex patch, if it needs less work and avoids a narrower splinter.
// The original refinement budget remains an upper bound on cut work.
static float patch_quality(CrackPoint a,CrackPoint b,CrackPoint c){
    V3 x=a.p,y=b.p,z=c.p;
    return face_area2(x,y,z)/(separation2(x,y)+separation2(y,z)+separation2(z,x));
}
static void connect_tips(int count,V3 load,float radius,float wall){
    for(int pass=0;pass<8;pass++){
        int changed=0;
        for(int i=0;i<count;i++){
            CrackFace f=face[i];
            if(f.base)continue;
            int j=0,d=-1;
            for(;j<count;j++)if(j!=i && !face[j].base){
                d=other_corner(face[j],f.a,f.b);
                if(d>=0)break;
            }
            if(d<0)continue;
            CrackPoint A=point[f.a],B=point[f.b],C=point[f.c],D=point[d];
            if(ss_abs(arc(C.phase-D.phase))>1.15f)continue;
            float winding=wedge(A,B,C,0);
            if(winding*wedge(C,A,D,0)<=0 || winding*wedge(C,D,B,0)<=0)continue;
            float now=ss_fmin(patch_quality(A,B,C),patch_quality(B,A,D));
            float alt=ss_fmin(patch_quality(C,A,D),patch_quality(C,D,B));
            if(alt<now*1.02f)continue;
            if(crack_work(C.p,D.p,wall,radius)>=crack_work(A.p,B.p,wall,radius))continue;
            crack_face(i,f.c,f.a,d,0,load,radius);
            crack_face(j,f.c,d,f.b,0,load,radius);
            changed=1;
        }
        if(!changed)break;
    }
}
/* Resolve tensile opening across a common cut. Its endpoints see
 * different loads. Integrating a linear traction gives the centre of
 * pressure. Both halves receive the same impulse with opposite sign,
 * applied at that one world point. */
static void open_cuts(V3 contact,float height,const float *mass){
    float inv=1.f/(height*height);
    for(int i=0;i<(int)body.count;i++){
        CrackFace f=face[i];
        int corner[3]={f.a,f.b,f.c};
        Piece *a=body.part+i;
        for(int k=0;k<3;k++){
            int x=corner[k],y=corner[(k+1)%3];
            int j=i+1;
            while(j<(int)body.count && other_corner(face[j],x,y)<0)j++;
            if(j>=(int)body.count || parent_patch[i]==parent_patch[j])continue;
            Piece *b=body.part+j;
            V3 p=point[x].p,q=point[y].p;
            float lp=1.f/(.34f+inv*separation2(contact,p));
            float lq=1.f/(.34f+inv*separation2(contact,q));
            V3 centre=v3_mix(p,q,(lp+2*lq)/(3*(lp+lq)));
            V3 u=v3_sub(centre,a->p),v=v3_sub(centre,b->p);
            V3 along=v3_norm(v3_sub(q,p));
            V3 delta=v3_sub(b->p,a->p);
            V3 n=v3_norm(v3_sub(delta,v3_mul(along,v3_dot(along,delta))));
            V3 ua=v3_cross(u,n),vb=v3_cross(v,n);
            V3 ia=inverse_inertia(&shapes[i].axes,ua),ib=inverse_inertia(&shapes[j].axes,vb);
            float resistance=(1+v3_dot(ia,ua))/mass[i]+(1+v3_dot(ib,vb))/mass[j];
            float impulse=.5f*(lp+lq)/resistance;
            a->v=v3_sub(a->v,v3_mul(n,impulse/mass[i]));
            b->v=v3_add(b->v,v3_mul(n,impulse/mass[j]));
            a->w=v3_sub(a->w,v3_mul(ia,impulse/mass[i]));
            b->w=v3_add(b->w,v3_mul(ib,impulse/mass[j]));
        }
    }
}
#include "cleavage.h"
#include "fracture_energy.h"
static void fracture(V3 p,float s,float c,float rb,float rr,float h,float base,float wall,
                     V3 contact,float critical,GlassSection shell,float lever){
    V3 load=turn_z(v3_sub(contact,p),-s,c);
    float slope=(rr-rb)/h,radius=.5f*(rr+rb);
    /* A material flaw field belongs to the glass. Moving a drop sideways
     * on an otherwise uniform table must not change the fracture. */
    uint64_t origin=flaw_address(v3(rb,h,rr));
    uint64_t grain=flaw_key(origin,0);
    const float tau=6.28318530718f;
    float pitch=1.17f*ss_sqrt(h*wall);
    int roots=(int)ss_fmax(10,ss_fmin(22,.5f+tau*radius/pitch*(1+.20f*opening_sample(grain,0))));
    int nv=2*roots+1,nf=0;
    float phase=tau*opening_sample(grain,1);
    V3 source=v3(load.x,0,load.z);
    source=v3_mul(source,.42f*rb/ss_fmax(rb,ss_sqrt(v3_dot(source,source))));
    point[0]=(CrackPoint){v3_add(source,v3(opening_sample(grain,2)*.29f*rb,base*.5f,opening_sample(grain,3)*.29f*rb)),0,0};
    for(int j=0;j<roots;j++){
        float a=phase+tau*j/roots;
        point[1+j]=on_shell(a+.72f*opening_sample(flaw_key(origin,2*j+1),0)*tau/roots,.5f*base,rb,slope,wall);
        point[1+j+roots]=on_shell(a+.72f*opening_sample(flaw_key(origin,2*j+2),0)*tau/roots,h,rb,slope,wall);
    }
    for(int j=0;j<roots;j++){
        int a=j+1,b=1+(j+1)%roots,d=a+roots,e=b+roots;
        crack_face(nf++,0,b,a,1,load,radius);
        float u=crack_work(point[b].p,point[d].p,wall,radius);
        float v=crack_work(point[a].p,point[e].p,wall,radius);
        if(u<v){
            crack_face(nf++,a,b,d,0,load,radius);
            crack_face(nf++,d,b,e,0,load,radius);
        }else{
            crack_face(nf++,a,b,e,0,load,radius);
            crack_face(nf++,e,d,a,0,load,radius);
        }
    }
    /* Work and cut resistance are both divided by density. The load at an
     * eccentric impact acts on the effective mass at that contact. These
     * material parameters are in scene units. A share of the work remains
     * for shard velocity (fracture_energy.h), heat, sound and deformation. */
    float effective=(shell.base_volume+shell.wall_volume)/(1+lever*lever/shell.inertia);
    const float fracture_share=.55f, work_per_area=.25f;
    float work=.5f*fracture_share*effective*(body.impact*body.impact-critical*critical);
    while(nf<SHARDS && work>0){
        int best=-1;
        float score=0;
        for(int i=0;i<nf;i++)if(face[i].score>score){best=i;score=face[i].score;}
        if(best<0)break;
        CrackFace f=face[best];
        int mate=-1,other=-1;
        for(int i=0;i<nf;i++)if(i!=best){
            other=other_corner(face[i],f.a,f.b);
            if(other>=0){mate=i;break;}
        }
        if(nf+1+(mate>=0)>SHARDS)break;
        float area=0;
        CrackPoint mid=branch_tip(f,mate,other,load,rb,slope,base,wall,radius,&area);
        float cost=area*work_per_area;
        if(cost>work)break;
        work-=cost;
        int m=nv++;
        point[m]=mid;
        crack_face(best,f.a,m,f.c,f.base,load,radius);
        crack_face(nf++,m,f.b,f.c,f.base,load,radius);
        if(mate>=0){
            int bottom=face[mate].base;
            crack_face(mate,f.b,m,other,bottom,load,radius);
            crack_face(nf++,m,f.a,other,bottom,load,radius);
        }
    }
    connect_tips(nf,load,radius,wall);
    arrest(nf,load,radius,critical);
    // Preserve both glass volumes when curved patches become flat prisms.
    float twice[2]={0};
    for(int i=0;i<nf;i++){
        CrackFace f=face[i];
        twice[f.base]+=face_area2(point[f.a].p,point[f.b].p,point[f.c].p);
    }
    float half[2]={shell.wall_volume/twice[0],shell.base_volume/twice[1]};
    body.rb=rb;body.slope=slope;body.wall=wall;body.height=h;body.base=base;
    for(int i=0;i<nf;i++){
        CrackFace f=face[i];
        body.rest[i]=f.base?(WallPatch){0}:(WallPatch){point[f.a].p,point[f.b].p,point[f.c].p};
    }
    for(int i=0;i<nv;i++)point[i].p=v3_add(p,turn_z(point[i].p,s,c));
    for(int i=0;i<nf;i++){
        CrackFace f=face[i];
        fragment(point[f.a].p,point[f.b].p,point[f.c].p,half[f.base]);
    }
    V3 com=v3_add(p,turn_z(v3(0,shell.centre,0),s,c));
    bonded_index();
    release_strain(com,contact,h,critical);
}
