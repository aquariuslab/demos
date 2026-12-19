// a high, narrow pile may be in front of the ray's first ground estimate.
// search the chord of each crossed disk for the first sand surface.
// the same query serves drawing and the four-texel touch target.
#ifdef SS_CAST_NATIVE
static float ss_clear(float t,BrVec3 ro,BrVec3 rd,const BrWorldState *ws){
    return ro.y+t*rd.y-br_sand_h0(ro.x+t*rd.x,ro.z+t*rd.z,ws);
}
#define SS_CLEAR(t) ss_clear(t,ro,rd,ws)
static float ss_sculpt(BrVec3 ro,BrVec3 rd,float hit,const BrWorldState *ws){
    int count=(int)ws->n_footprints;
#else
// One local mask per ray segment. Enumerate the least significant set
// bit first. Converting an isolated power of two to float is exact.
// A stride needs its original neighbours, so defer to the full rule.
uvec4 touches;
// Until a bed crossing is found the incoming wave clips each chord.
// Once it is found only closer sand can change the answer.

int firstBit(uint bits){
    return int(floatBitsToUint(float(bits&(0u-bits)))>>23u)-127;
}
float castPrints(vec2 p){
    float h=0.;
    uvec4 bits=touches;
    while(any(notEqual(bits,uvec4(0)))){
        int i=0;
        if(bits.x!=0u){
            i=firstBit(bits.x);bits.x&=bits.x-1u;
        }else if(bits.y!=0u){
            i=32+firstBit(bits.y);bits.y&=bits.y-1u;
        }else if(bits.z!=0u){
            i=64+firstBit(bits.z);bits.z&=bits.z-1u;
        }else{
            i=96+firstBit(bits.w);bits.w&=bits.w-1u;
        }
        vec4 f=stamp(i);vec2 d=p-f.xy;
        if(dot(d,d)>3.61*f.z*f.z || f.w==0.)continue;
        if(f.w>0.)return prints(p);
        h-=f.w*ss_drop(d.x,d.y,f.z,f.x,f.y);
    }
    return h;
}
float ssClear(float t,vec3 ro,vec3 rd){
    vec2 p=ro.xz+t*rd.xz;
    return ro.y+t*rd.y-(bed(p)+castPrints(p));
}
#define SS_CLEAR(t) ssClear(t,ro,rd)
float ss_sculpt(vec3 ro,vec3 rd,float hit){
    int count=int(u[24].x);
    chordEnd=0.;
    sandHit=false;sampled=false;
    // Only indexed disks crossing the projected line can affect a probe.
    // Pad its unnormalised distance for highp roundoff over the full ray.
    uvec4 crossed=uvec4(0);
    vec2 normal=vec2(rd.z,-rd.x);
    float norm=length(normal);
    for(int k=0;k<count;k++){
        vec4 f=stamp(k);
        float gap=abs(dot(f.xy-ro.xz,normal))-.002;
        if(gap<=1.9*f.z*norm)crossed[k>>5]|=1u<<uint(k&31);
    }

#endif
    float speed=rd.x*rd.x+rd.z*rd.z;
    if(speed<1.e-8f)return hit;
    float m_first=1.0f,m_last=0.0f;
    for(int i=0;i<count;i++){
#ifdef SS_CAST_NATIVE
        const BrFootprint *f=ws->footprints+i;
        if(f->depth>=0.0f||br_fp_keep(i)<=0.0f)continue;
        float x=f->x-ro.x,z=f->z-ro.z,r=1.9f*f->radius;
#else
        if(!marked(i,true))continue;
        vec4 f=stamp(i);
        float x=f.x-ro.x,z=f.y-ro.z,r=1.9f*f.z;
#endif
        float mid=(x*rd.x+z*rd.z)/speed;
        float dx=x-mid*rd.x,dz=z-mid*rd.z;
        float half2=r*r-dx*dx-dz*dz;
        if(half2<=0.0f)continue;
#ifdef SS_CAST_NATIVE
        float span=sqrtf(half2/speed);
#else
        float span=sqrt(half2/speed);
#endif
        float first=mid-span,last=mid+span;
#ifndef SS_CAST_NATIVE
        if(!sandHit)chordEnd=max(chordEnd,last);
#endif
        if(first>=hit||last<=0.02f)continue;
        if(first<0.02f)first=0.02f;
        if(last>hit)last=hit;
        if(m_last>m_first && first>=m_first && last<=m_last && (m_last-m_first)<=1.35f*(last-first))continue;
#ifndef SS_CAST_NATIVE
        // Intersect the line support with this finite chord. The nearest
        // point bounds every descendant of a drop, including glancing hits.
        uvec4 left=crossed;
        touches=uvec4(0);
        // Fold the support of each signed source into four ordered
        // quarters of the chord. Each lane bounds five sample intervals.
        // Nothing about the wave or the eroded height is cached here.
        vec4 cap=vec4(0.);
        vec4 beginT=mix(vec4(first),vec4(last),vec4(0.,.25,.5,.75));
        vec4 endT=vec4(beginT.yzw,last);
        while(any(notEqual(left,uvec4(0)))){
            int j;
            if(left.x!=0u){j=firstBit(left.x);left.x&=left.x-1u;}
            else if(left.y!=0u){j=32+firstBit(left.y);left.y&=left.y-1u;}
            else if(left.z!=0u){j=64+firstBit(left.z);left.z&=left.z-1u;}
            else{j=96+firstBit(left.w);left.w&=left.w-1u;}
            vec4 g=stamp(j);
            float t=clamp(dot(g.xy-ro.xz,rd.xz)/speed,first,last);
            float dist=length(g.xy-(ro.xz+t*rd.xz))-.002;
            if(dist>1.9*g.z)continue;
            touches[j>>5]|=1u<<uint(j&31);
            // A foot raises at most (1/8+1/6) times the five weights
            // summing to 3.7. Its heading never enlarges the disk.
            if(g.w>=0.){
                cap+=1.1*g.w;continue;
            }
            float rr=max(0.,dist)/(1.9*g.z);
            // All daughters end before sqrt(2)*.393 + .285 < .85.
            // Each drop is <=1.06 by induction. Outside radius .25 its
            // parent term is <=.567 and a daughter adds <=.404*1.06.
            // Inside .139 there is no child. From .139 to .25 the child
            // term itself is nonpositive, leaving only its descendants.
            // The child's centre is at most .556 away. Beyond .800
            // the child radius exceeds .85 in its own coordinates,
            // leaving only nonpositive parent terms. For earlier
            // points bound one further generation by .404 * 1.06.
            if(rr>.800)continue;
            vec4 closest=clamp(vec4(t),beginT,endT);
            vec4 x=g.x-(ro.x+closest*rd.x);
            vec4 z=g.y-(ro.z+closest*rd.z);
            float radius=1.9*g.z;
            vec4 nearR=max(vec4(0.),sqrt(x*x+z*z)-.002)/radius;
            // Absolute coordinates along a line reach their maximum
            // at an endpoint. Back off one full span for a lower bound.
            vec4 farX=max(abs(g.x-(ro.x+beginT*rd.x)),abs(g.x-(ro.x+endT*rd.x)));
            vec4 farZ=max(abs(g.y-(ro.z+beginT*rd.z)),abs(g.y-(ro.z+endT*rd.z)));
            vec4 farR=(sqrt(farX*farX+farZ*farZ)+.002)/radius;
            vec4 nearX=farX-abs((endT-beginT)*rd.x)-.002;
            vec4 nearZ=farZ-abs((endT-beginT)*rd.z)-.002;
            // Every child centre lies in [.300,.393] on each folded
            // axis. Intersect that bound with the enclosing radial disk.
            vec4 u=max(vec4(0.),max(nearX/radius-.393,.300-(farX+.002)/radius))/.285;
            vec4 v=max(vec4(0.),max(nearZ/radius-.393,.300-(farZ+.002)/radius))/.285;
            vec4 child=max(vec4(0.),nearR-.556)/.285;
            vec4 a=max(child*child,u*u+v*v),w=max(1.-a,0.);
            vec4 high=min(vec4(.43),.404*(w*w*w*max(1.-5.*a,0.)+.43));
            high=mix(vec4(0.),high,lessThan(a,vec4(1.)));
            // The signed parent (1-s)^3 (1-5s) has just one interior
            // extremum, a minimum at s=.4. Keep the larger endpoint.
            vec4 lo=nearR*nearR,hi=min(vec4(1.),farR*farR);
            vec4 p=max(1.-lo,0.),q=1.-hi;
            vec4 peak=max(p*p*p*(1.-5.*lo),q*q*q*(1.-5.*hi));
            vec4 above=clamp(peak+high,0.,1.06);
            cap+=mix(vec4(0.),above*(-g.w),lessThanEqual(nearR,vec4(.8)));
        }
        float ceiling=max(max(cap.x,cap.y),max(cap.z,cap.w));
        // bed() adds at most .085 from swell, .085 from noise and
        // the full inland envelope. Downward rays attain their lowest
        // point at the clipped end. Keep another 3 mm of clearance.
        float zMin=ro.z+rd.z*(rd.z>0.?first:last);
        float inland=max(0.,-4.-zMin);
        float height=.173-.075*zMin+inland*.045+.35*smoothstep(0.,14.,inland)+ceiling;
        if(ro.y+rd.y*last>height)continue;
        int begin=0;
        // Remove the linear beach slope. Inland the derivative of
        // .045*r*(1+sin(.17*x+.09*z))/2 adds .003825*r along x,
        // .002025*r+.045 along z. Noise adds .35*.12*1.5 per axis
        // and the smooth coast ramp adds .35*1.5/14 along z.
        // Keep another 4 mm for filtering and roundoff.
        {
            vec2 p=ro.xz+rd.xz*((first+last)*.5);
            vec2 spread=abs(rd.xz)*((last-first)*.5);
            vec2 slope=vec2(.044,.041);
            if(inland>0.)slope+=vec2(.003825,.002025)*inland+
                .063*smoothstep(0.,14.,inland)+vec2(0.,.0825);
            float bound=bed(p)+.075*p.y+ceiling+.004+dot(spread,slope);
            float top=ro.y+.075*ro.z-bound;
            float rate=rd.y+.075*rd.z;
            if(top+min(first*rate,last*rate)>0.)continue;
            // Skip complete quarters only when every point clears
            // the upper surface. A glancing double root can be inside.
            vec4 top4=top+ceiling-cap;
            vec4 gap=top4+min(beginT*rate,endT*rate);
            if(all(greaterThan(gap,vec4(0.))))continue;
            int segment=gap.x<=0.?0:gap.y<=0.?1:gap.z<=0.?2:3;
            begin=max(0,segment*5-2);
            top=top4[segment];
            // Omit only the prefix entirely above this bound. Keep
            // two prior samples for the glancing quadratic below.
            float start=top+first*rate;
            if(start>0. && (first-last)*rate>1.e-7)
                begin=max(begin,int(min(float(segment*5+5),20.*start/((first-last)*rate)))-2);
        }
#else
        int begin=0;
#endif
#ifndef SS_CAST_NATIVE
        sampled=true;
#endif
        float a=first,b=last,prior=0.0f,before=0.0f,stepT=(last-first)*0.05f;
        bool crossFound=false,cleared=true;
        for(int j=begin;j<=20;j++){
            float t=first+stepT*float(j);
            float gap=SS_CLEAR(t);
            if(gap<=0.0f){
                b=t;
                crossFound=(j>0);
                cleared=false;
                break;
            }
            // On a glancing ray two clear samples can enclose a peak.
            // Test the minimum of the local quadratic against the real bed.
            if(j>begin+1 && prior<before && prior<gap){
                float m=a+0.5f*stepT*(before-gap)/(before+gap-2.0f*prior);
                if(SS_CLEAR(m)<=0.0f){
                    if(m<a)a-=stepT;
                    b=m;crossFound=true;cleared=false;
                    break;
                }
            }
            before=prior;prior=gap;a=t;
        }
        if(!crossFound){
            if(cleared){m_first=first;m_last=last;}
            continue;
        }
        for(int j=0;j<9;j++){
            float t=(a+b)*0.5f;
            if(SS_CLEAR(t)<=0.0f)b=t;else a=t;
        }
#ifndef SS_CAST_NATIVE
        sandHit=true;
#endif
        hit=b;
    }
    return hit;
}
#undef SS_CLEAR
