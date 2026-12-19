/* A flaw is fixed in glass coordinates, even while the visitor moves
 * the glass. Sample a continuous resistance field from the immutable
 * material bank. Hashing only assigns bank addresses to the lattice. */
static float flaw_cell(int x,int y,int z){
    uint32_t q=(uint32_t)x*0x8da6b343u^(uint32_t)y*0xd8163841u^(uint32_t)z*0xcb1ab31fu;
    q^=q>>16;
    uint32_t bits=material[q%SS_OPT_MAX_ENTITIES];
    return (float)(bits>>8)*(1.f/16777216.f)-.5f;
}
static float resistance_at(V3 p,float radius){
    V3 u=v3_mul(p,7/radius);
    int x=ss_ifloor(u.x),y=ss_ifloor(u.y),z=ss_ifloor(u.z);
    float dx=u.x-x,dy=u.y-y,dz=u.z-z,r=0;
    if(!installed)return 1;
    for(int i=0;i<8;i++)
        r+=((i&1)?dx:1-dx)*((i&2)?dy:1-dy)*((i&4)?dz:1-dz)
          *flaw_cell(x+(i&1),y+((i>>1)&1),z+((i>>2)&1));
    return 1+.80f*r;
}
static float arc(float angle){
    if(angle>3.14159265f)angle-=6.28318531f;
    if(angle< -3.14159265f)angle+=6.28318531f;
    return angle;
}
// Measure relative signed area in the planar base or the unwrapped
// wall. A bend must leave both neighbouring faces consistently wound.
static float wedge(CrackPoint a,CrackPoint b,CrackPoint c,int base){
    V3 ab=v3_sub(b.p,a.p),ac=v3_sub(c.p,a.p);
    if(base)return ab.x*ac.z-ab.z*ac.x;
    return arc(b.phase-a.phase)*ac.y-arc(c.phase-a.phase)*ab.y;
}
static int admissible(CrackPoint a,CrackPoint b,CrackPoint c,CrackPoint m,int base){
    float s=wedge(a,b,c,base),limit=.19f*s*s;
    return s*wedge(a,m,c,base)>limit && s*wedge(m,b,c,base)>limit;
}
static float crack_work(V3 a,V3 b,float thickness,float radius){
    // Two-point integration of resistance along the fresh surface.
    float r=resistance_at(v3_mix(a,b,.2113248654f),radius)
           +resistance_at(v3_mix(a,b,.7886751346f),radius);
    return .5f*r*thickness*ss_sqrt(separation2(a,b));
}
static CrackPoint branch_tip(CrackFace f,int mate,int other,V3 load,float rb,float slope,
                             float base,float wall,float radius,float *work){
    CrackPoint a=point[f.a],b=point[f.b],c=point[f.c],best;
    int paired=mate>=0;
    CrackPoint d=paired?point[other]:c;
    int hinge=paired && f.base!=face[mate].base;
    // The lip and the wall/base seam stay on their shared contours.
    int curved=a.on_wall && b.on_wall && (!f.base || hinge);
    float width=f.base?base:wall;
    float old=ss_sqrt(separation2(a.p,b.p));
    uint64_t site=flaw_address(v3_mix(a.p,b.p,.5f));
    uint64_t key=flaw_key(site,128+f.base);
    float first=.5f+.26f*opening_sample(key,0),quality=-1;
    for(int i=0;i<9;i++){
        float t=i==0?first:.5f+.42f*opening_sample(key,2*i);
        float bend=(i && paired && !hinge)?.25f*opening_sample(key,2*i+1):0;
        CrackPoint m={v3_mix(a.p,b.p,t),0,0};
        CrackPoint side=bend<0?d:c;
        float weight=ss_abs(bend);
        m.p=v3_mix(m.p,side.p,weight);
        if(curved){
            float angle=a.phase+t*arc(b.phase-a.phase);
            angle+=weight*arc(side.phase-angle);
            m=on_shell(angle,m.p.y,rb,slope,wall);
        }
        if(i && (!admissible(a,b,c,m,f.base) ||
           (paired && !admissible(b,a,d,m,face[mate].base))))continue;
        float area=crack_work(m.p,c.p,width,radius);
        if(paired)area+=crack_work(m.p,d.p,face[mate].base?base:wall,radius);
        // A kink lengthens the parent cut as well.
        area+=width*ss_fmax(0,ss_sqrt(separation2(a.p,m.p))+ss_sqrt(separation2(b.p,m.p))-old);
        float local=1/(.25f+separation2(load,m.p)/(radius*radius));
        float strength=resistance_at(m.p,radius);
        float score=(.7f+local)*t*(1-t)/(strength*area);
        if(score>quality){quality=score;*work=area;best=m;}
    }
    return best;
}
