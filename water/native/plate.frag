#version 300 es
precision highp float;
precision highp int;
uniform vec4 u[32];
uniform vec2 rayOrigin;
// The edge integral reaches adjacent pixels even at the window boundary.
// Extend the physical camera's final ray exactly as a clamped texture does.
vec2 sensor(){
  return clamp(gl_FragCoord.xy+rayOrigin,vec2(.5),vec2(u[0].w,u[1].w)-.5);
}
uniform highp sampler2D plane0;
uniform highp sampler2D plane1;
uniform highp sampler3D plane2;
uniform highp sampler2D plane3;
#ifdef ADDRESS_TABLE
uniform highp usampler2D plane4;
#else
uniform highp sampler3D plane4;
#endif
uniform highp sampler2D plane5;
out vec4 pixel;
// WebGL 2 always accepts float fields, even without float linear filtering.
// The edge texel extends half a sample past its centre on each side.
#ifdef FIELD_FETCH
vec4 field2(highp sampler2D field,vec2 uv){
  ivec2 n=textureSize(field,0);
  vec2 p=clamp(uv*vec2(n)-.5,vec2(0.),vec2(n-1));
  ivec2 a=ivec2(p),b=min(a+1,n-1);
  vec2 f=fract(p);
  return mix(mix(texelFetch(field,a,0),texelFetch(field,ivec2(b.x,a.y),0),f.x),
             mix(texelFetch(field,ivec2(a.x,b.y),0),texelFetch(field,b,0),f.x),f.y);
}
#define fieldLevel(field,uv) field2(field,uv)
#else
#define field2 texture
#define fieldLevel(field,uv) textureLod(field,uv,0.)
#endif
#define rb u[5].x
#define slope u[5].y
#define wall u[5].z
#define tall u[5].w
#define base u[6].z
#define lip u[6].w
#define glassPos u[4].xyz
float sq(float x){return x*x;}
float pow5(float x){return x*x*x*x*x;}
float fCull(float x){return clamp(x,0.,1.);}
vec3 localDir(vec3 p){return vec3(u[6].x*p.x-u[6].y*p.y,u[6].y*p.x+u[6].x*p.y,p.z);}
vec3 globalDir(vec3 p){return vec3(u[6].x*p.x+u[6].y*p.y,-u[6].y*p.x+u[6].x*p.y,p.z);}
float heightAt(vec2 p){
  float y=fieldLevel(plane0,((p-u[7].xy)*u[7].z+.5)/vec2(textureSize(plane0,0))).r;
  vec3 l=localDir(vec3(p.x,y,p.y)-glassPos);
  float dist=max(0.,rb+slope*l.y-wall-length(l.xz));
  float w=max(0.,1.-dist/.096);
  if(w<=0.)return y;
  return y+.020*w*w*exp(-dist/.016);
}
vec3 normalAt(vec2 p){
  vec2 e=vec2(.006,0);
  return normalize(vec3(heightAt(p-e.xy)-heightAt(p+e.xy),.012,heightAt(p-e.yx)-heightAt(p+e.yx)));
}
float strip(float x,float w,float blur){return 1.-smoothstep(w-blur,w+blur,abs(x));}
// Finite windowpanes and strip lights. A common light field supplies
// the base, facets, liquid and droplets. Grazing reflections stay bright.
vec3 env(vec3 d,float rough){
  float r=clamp(rough,0.,1.),blur=r*.14;
  float y=smoothstep(-.52,.86,d.y);
  vec3 sky=mix(vec3(.012,.023,.031),vec3(.36,.51,.61),y*y);
  vec2 uv=vec2(-d.z,d.y)/max(.001,-d.x);
  float aperture=strip(uv.x-.25,.72,.022+blur)*strip(uv.y-.64,.95,.039+blur);
  float rail=strip(uv.x-.12,.022,.014+blur*.5)+strip(uv.x+.26,.013,.009+blur*.5)+strip(uv.y-.42,.023,.013+blur*.5);
  vec3 daylight=mix(vec3(13.8,9.2,5.3),vec3(4.3,6.6,9.0),smoothstep(-.2,.72,uv.y));
  sky+=daylight*aperture*(1.-fCull(rail));
  vec2 side=vec2(d.z,d.y)/max(.001,d.x);
  sky+=vec3(3.1,6.7,8.4)*strip(side.x+.11,.16,.045+blur)*strip(side.y-.54,.87,.1+blur);
  sky+=vec3(13.,8.2,3.)*strip(side.x-.36,.025,.014+blur)*strip(side.y-.17,.82,.12+blur);
  sky+=vec3(.54,.70,.84)*strip(d.y-.65,.042,.036+blur)*smoothstep(-.2,.8,d.z);
  float sun=max(0.,dot(d,normalize(vec3(-.46,.71,-.64))));
  float expSun=230./(1.+22.*r+180.*r*r);
  sky+=vec3(47.,31.,16.)*((expSun+2.)/232.)*pow(sun,expSun);
  sky+=vec3(4.3,5.3,6.1)*smoothstep(.81-.16*r,.99,d.y)/(1.+1.2*r);
  sky+=vec3(1.8,1.23,.67)*exp(-20.*sq(d.x+.32)-7.*sq(d.y-.11))*max(0.,-d.z);
  return sky;
}
vec3 env(vec3 d){return env(d,0.);}
float specRough(vec3 p,float t,int bounce,bool fluid){
  float px=2.*u[3].w*max(t,.04)/u[1].w;
  float r=.06*float(bounce);
  if(u[4].w>.5){
    vec3 lp=localDir(p-glassPos);
    if(abs(lp.y-tall)<lip+.006)r=max(r,clamp(1.8*px/max(lip,.005),0.,.85));
    else if(!fluid)r=max(r,clamp(1.5*px/max(rb,.08),0.,.45));
    else{
      float dist=max(0.,rb+slope*lp.y-wall-length(lp.xz));
      if(dist<.096)r=max(r,clamp(170.*px*exp(-dist/.016),0.,.80));
    }
  }
  return clamp(r,0.,1.);
}
float grainAt(vec2 x){return fract(52.982*fract(dot(x,vec2(.06711,.005837))));}
#ifndef CONTAINED
float filmDepth(vec2 xz);
#endif
// Project the same three mullions into the reflected ray and the
// footprint of the light on the stone. The direct beam has a penumbra.
float panes(vec2 p,float blur){
  float pane=strip(p.x+.74,2.61,.063+blur)*strip(p.y-2.18,1.57,.072+blur);
  float frame=strip(p.x+1.76,.061,.033+blur)+strip(p.x-.68,.055,.036+blur)
    +strip(p.y-2.52,.041,.026+blur);
  return pane*(1.-fCull(frame));
}
vec3 floorLight(vec3 o,vec3 d){
  // Soft highlights in the out-of-focus part of the room.
  float a=d.x+.18,b=d.y-.12;
  float day=exp(-4.1*sq(a+.08)-11.*b*b);
  vec3 sweep=mix(vec3(.009,.018,.031),vec3(.062,.214,.284),day);
  float sun=exp(-31.*sq(a+.19)-13.*sq(b+.02));
  float frame=1.-.65*exp(-510.*sq(a+.078))-.51*exp(-820.*sq(a+.32));
  sweep+=vec3(1.62,.903,.39)*sun*frame;
  sweep+=vec3(.033,.096,.125)*exp(-92.*sq(b+.04))*smoothstep(-.2,.64,d.x);
  sweep+=vec3(.031,.123,.183)*exp(-96.*sq(a-.045)-1.9*b*b);
  if(d.y>=-.00001)return sweep;
  vec2 p=o.xz-o.y*d.xz/d.y;
  float r2=dot(p,p);
  // The in-focus stretch of stone grows with the distance to the
  // subject. Near the glass, the far end merges into the room.
  float focusDistance=dot(vec3(0.,.48,0.)-u[0].xyz,u[1].xyz);
  float span=max(1.,focusDistance/3.8);
  if(r2>=48.*span*span)return sweep;
  vec2 coords=((p-u[8].xy)*u[8].z+.5)/vec2(textureSize(plane1,0));
  vec2 border=min(coords,1.-coords)*vec2(textureSize(plane1,0));
  vec4 photon=vec4(0.);
  if(border.x>.5 && border.y>.5){
    vec2 support=smoothstep(vec2(.5),vec2(12.5),border);
    photon=field2(plane1,coords)*(support.x*support.y);
  }
  vec2 t=p*mat2(.836,.549,-.549,.836);
  float light=strip(t.y+.29,1.02,.44)*(1.-.80*strip(t.y+.7,.105,.097));
  float key=exp(-.41*r2)*(.16+light*.84);
  float window=exp(-sq((t.x+.68)*1.13)-sq((t.y+.2)*.46));
  float slat=strip(t.y-.16,.095,.09)+strip(t.y-.46,.085,.079);
  key*=1.-.63*slat;
  // Filter the mineral grain once its spacing falls below a pixel.
  float footprint=2.*u[3].w*length(u[0].xyz-vec3(p.x,0.,p.y))/u[1].w;
  float grain=(grainAt(p*960.)-.5)*(1.-smoothstep(.4,1.2,960.*footprint));
  float pores=(grainAt(floor(t*vec2(210.,590.)))-.5)*(1.-smoothstep(.4,1.2,390.*footprint));
  vec3 slate=vec3(.009,.020,.032)+vec3(.021,.073,.101)*window;
  vec3 direct=vec3(.18,.22,.23)*key+vec3(.22,.12,.057)*window;
  float farField=smoothstep(.72,3.8,r2)*smoothstep(1.,2.7,span);
  // The finite pane is behind the farthest ordinary spill. As a ray
  // travels farther across the table the edges of its shadow soften.
  float run=max(0.,p.y+10.8);
  vec2 foot=.5*vec2(p.x-.29*run,.39*run);
  float sunlit=panes(foot,.035+.0055*run);
  float fill=exp(-.026*sq(p.x+3.)-.04*sq(p.y+.9));
  direct+=farField*(vec3(.102,.066,.032)*sunlit+vec3(.014,.037,.058)*fill);
  slate+=farField*vec3(.011,.012,.013);
  // The same strata are visible through a film and in the caustic.
  // Span several mineral scales without camera-locked speckle.
  float seam=t.y+.013*sin(11.*t.x+9.*t.y)+.009*sin(26.*t.y-4.*t.x);
  float layers=sin(106.*seam+3.*t.x)+.47*sin(192.*seam-8.*t.x);
  float fleck=grainAt(floor(vec2(t.x*76.,seam*243.)))-.5;
  float textureGain=1.+.13*grain+.088*pores+
    (.018*layers+.067*fleck)*(1.-smoothstep(.0017,.006,footprint));
  vec3 stone=slate+direct*(1.-.93*fCull(photon.a));
  if(u[4].w>.5){
    vec2 offset=p-glassPos.xz;
    float contact=exp(-21.*max(0.,length(offset)-rb+.035)-15.*max(0.,glassPos.y));
    stone*=1.-.86*contact;
  }
  // One direct beam per patch of stone. In an overlapping pool and
  // fragment shadow, the two walks describe the same incident light.
  // Normalise by the covered area before applying the receiver albedo.
  vec3 caustic=photon.rgb*(.14+.44*key)*vec3(1.04,.989,.91);
#ifndef CONTAINED
  float overlap=max(1.,photon.a);
  vec3 incident=photon.rgb/overlap;
  vec3 flux=direct*.93*incident;
  vec3 focus=max(vec3(0),incident-1.)*(.10+.32*key);
  if(u[17].w>0.){
    float contact=smoothstep(.00018,.003,filmDepth(p));
    caustic=mix(caustic,flux+focus,smoothstep(0.,.39,photon.a)*contact);
  }
#endif
  // Keep a distant wet edge on the same stone as the centre of the pool.
  float fade=smoothstep(3.2,48.,r2/(span*span));
  return mix((stone+caustic)*textureGain,sweep,fade);
}
vec3 backdrop(vec3 o,vec3 d){
  return floorLight(o,d)+smoothstep(0.,.47,d.y)*.19*env(d);
}
const int boundaryIterations=13;
const float EPS=.00027;
const float FAR=1000.;
// A fire-polished foot and shallow, rounded vertical reeds. The inner
// face is smooth. Displace the outer hit along its actual ray and use
// the gradient of the same profile for transmission and reflection.
vec3 relief(vec3 p){
  float phi=atan(p.z,p.x),h=clamp(p.y/tall,0.,1.);
  float t=clamp((h-.028)/.07,0.,1.),fade=clamp((h-.37)/.29,0.,1.);
  float l=t*t*(3.-2.*t),r=1.-fade*fade*(3.-2.*fade);
  float f=l*r,df=(6.*t*(1.-t)*r/.07-6.*fade*(1.-fade)*l/.29)/tall;
  float theta=27.*phi+.38*sin(3.*phi)+.19*sin(5.*phi)+.25*h;
  float dl=27.+1.14*cos(3.*phi)+.95*cos(5.*phi);
  float corr=.155*wall;
  float q=cos(theta),m=sin(theta);
  float curve=q+.13*(2.*q*q-1.);
  float deriv=-m*(1.+.52*q);
  float heel=clamp(1.-p.y/(.44*base),0.,1.);
  float dz=-.42*wall*heel*heel;
  float dy= .84*wall*heel/(.44*base);
  float tool=5.*phi+2.*h;
  float fine=.023*wall*sin(tool)*sin(3.14159265*h);
  return vec3(corr*f*curve+dz+fine,
    corr*(df*curve+f*deriv*.25/tall)+dy,
    corr*f*deriv*dl+.115*wall*cos(tool)*sin(3.14159265*h));
}
vec3 wallNormal(vec3 p,float radius,vec3 g){
  vec2 v=normalize(p.xz),t=vec2(-v.y,v.x);
  v-=t*g.z/radius;
  return vec3(v.x,-slope-g.y,v.y);
}
void cone(vec3 p,vec3 d,float r,float lo,float hi,float signN,inout float t,inout vec3 n){
  float R=r+slope*p.y,V=slope*d.y;
  float a=dot(d.xz,d.xz)-V*V,b=dot(p.xz,d.xz)-R*V,c=dot(p.xz,p.xz)-R*R;
  float disc=b*b-a*c;
  if(disc<0.)return;
  float h=sqrt(disc);
  float q=-b-(b<0.?-h:h);
  vec2 roots=vec2(q/a,c/q);
  for(int i=0;i<2;i++){
    float x=roots[i],y=p.y+x*d.y;
    if(x>EPS&&x<t&&y>=lo&&y<=hi){
      vec3 h=p+d*x;
      vec3 grad=vec3(normalize(h.xz).x,-slope,normalize(h.xz).y);
      if(signN>0. && y<tall-.002){
        float guess=x;
        for(int j=0;j<3;j++){
          vec3 g=relief(h);
          float rad=length(h.xz);
          grad=wallNormal(h,rad,g);
          float rate=dot(grad,d);
          if(abs(rate)<.065)break;
          float update=(rad-r-slope*h.y-g.x)/rate;
          guess=clamp(guess-update,x-.042,x+.042);
          h=p+d*guess;
        }
        if(guess<=EPS||guess>=t||h.y<lo||h.y>hi)continue;
        x=guess;
      }
      n=normalize(grad)*signN;t=x;
    }
  }
}
// Footprint of the silhouette on the optical ray across both contained and
// spilled states: outer/inner wall cones plus full 360-degree 3D rolled-lip
// torus closest-approach covering front, rear and curved side rim cheeks.
float silhouette(vec3 ro,vec3 rd){
  if(u[4].w<.5)return 9.;
  vec3 p=localDir(ro-glassPos),d=localDir(rd);
  float pxScale=2.*u[3].w*max(.25,dot(rd,u[1].xyz))/u[1].w;
  float a=dot(d.xz,d.xz),b=dot(p.xz,d.xz);
  float A=a-sq(slope*d.y);
  float cosCone=inversesqrt(1.+slope*slope);
  float edge=9.;
  if(A>1.e-7){
    float sideT=((rb+slope*p.y)*slope*d.y-b)/A;
    vec3 h=p+d*sideT;
    float shell=(length(h.xz)-rb-slope*h.y)*cosCone;
    float wOut=max(pxScale*max(sideT,.05),1.e-7);
    if(sideT>EPS&&h.y>0.&&h.y<u[12].y&&abs(shell)<2.2*wOut)edge=shell/wOut;
    float ri=rb-wall;
    float inT=((ri+slope*p.y)*slope*d.y-b)/A;
    vec3 hi=p+d*inT;
    float inShell=(length(hi.xz)-ri-slope*hi.y)*cosCone;
    float wIn=max(pxScale*max(inT,.05),1.e-7);
    if(inT>EPS&&hi.y>base&&hi.y<u[12].z&&abs(inShell)<2.0*wIn&&abs(inShell/wIn)<abs(edge))
      edge=inShell/wIn;
  }
  float R=u[12].x;
  float delta=b*b-a*(dot(p.xz,p.xz)-R*R);
  float sDelta=sqrt(max(0.,delta));
  float tPlane=abs(d.y)>1.e-5?(tall-p.y)/d.y:-b/max(a,1.e-7);
  vec2 roots=a>1.e-7?(vec2(-b-sDelta,-b+sDelta)/a):vec2(tPlane);
  for(int m=0;m<2;m++){
    float tm=roots[m];
    for(int k=0;k<2;k++){
      vec3 q=p+d*tm;
      float r=max(length(q.xz),1.e-6);
      float dr=dot(q.xz,d.xz)/r,vr=r-R,vy=q.y-tall;
      float denom=dr*dr+d.y*d.y+max(0.,vr/r)*max(0.,a-dr*dr);
      tm-=(vr*dr+vy*d.y)/max(denom,1.e-5);
    }
    if(tm>EPS){
      vec3 q=p+d*tm;
      vec2 v=vec2(length(q.xz)-R,q.y-tall);
      if(v.y+slope*v.x>=-.25*lip){
        float wLip=max(pxScale*max(tm,.05),1.e-7);
        float lipPx=(length(v)-lip)/wLip;
        if(abs(lipPx)<2.2 && abs(lipPx)<abs(edge))edge=lipPx;
      }
    }
  }
  return edge;
}
float vessel(vec3 ro,vec3 rd,out vec3 normal){
  if(u[4].w<.5)return FAR;
  vec3 p=localDir(ro-glassPos),d=localDir(rd),n=vec3(0);
  float t=FAR;
  cone(p,d,rb,0.,u[12].y,1.,t,n);
  cone(p,d,rb-wall,base,u[12].z,-1.,t,n);
  float a=-p.y/d.y,b=(base-p.y)/d.y;
  if(a>EPS&&a<t&&length(p.xz+a*d.xz)<=rb-.42*wall){t=a;n=vec3(0,-1,0);}
  if(b>EPS&&b<t&&length(p.xz+b*d.xz)<rb+base*slope-wall){t=b;n=vec3(0,1,0);}
  // Rounded lip is tangent to both walls. Confine the distance walk to its slab.
  float t0=(tall-lip-p.y)/d.y,t1=(tall+lip-p.y)/d.y;
  float k=max(EPS,min(t0,t1)),end=min(t,max(t0,t1));
  for(int i=0;i<14;i++){
    if(k>end)break;
    vec3 h=p+k*d;
    vec2 v=vec2(length(h.xz)-u[12].x,h.y-tall);
    float normV=length(v),stepSize=abs(normV-lip);
    if(stepSize<.000025){
      if(v.y+slope*v.x>=-.0001){
        vec2 m=normalize(h.xz)*v.x;
        t=k;n=normalize(vec3(m.x,v.y,m.y));
      }
      break;
    }
    // Near grazing incidence the distance walk stalls. Over this
    // convex section a tangent gives a lower bound to the next root.
    float speed=(v.x*dot(h.xz,d.xz)/max(length(h.xz),1.e-8)+v.y*d.y)/max(normV,1.e-8);
    if(v.x>=0.&&normV>lip&&speed<-.01)stepSize/=max(.10,-speed);
    k+=stepSize;
  }
  normal=globalDir(n);return t;
}
float signedLevel=9.,rearLevel=9.;
float levelHit(vec3 p,vec3 d,float stop,int bounce,out vec3 normal){
  if(u[7].w<.5 || abs(d.y)<.0001)return FAR;
  float a=EPS,b=min(stop,5.);
  float ya=p.y+d.y*a-heightAt(p.xz+d.xz*a);
  float yb=p.y+d.y*b-heightAt(p.xz+d.xz*b);
  if(bounce==0 && stop<5.){
    vec3 q=localDir(p+b*d-glassPos);
    if(length(q.xz)<rb+slope*q.y-.5*wall)signedLevel=yb;
  }
  // Through the front wall the next ray can meet either the surface
  // or the back wall. Measure their separation before that decision.
  if(bounce==2 && stop<5. && d.y<0. && ya>0.){
    vec3 q=localDir(p+b*d-glassPos);
    if(q.y>base && q.y<tall && length(q.xz)<rb+slope*q.y-.45*wall)rearLevel=yb;
  }
  if(ya*yb>0.)return FAR;
  // The liquid interface is confined to the open inner frustum.
  // Reject brackets which cannot reach it, after the two edge samples.
  vec2 times=(u[20].yz-p.y)/d.y;
  float low=max(a,min(times.x,times.y)),high=min(b,max(times.x,times.y));
  if(low>high)return FAR;
  vec3 l=localDir(p-glassPos),r=localDir(d);
  float closest=clamp(-dot(l.xz,r.xz)/max(1.e-16,dot(r.xz,r.xz)),low,high);
  vec2 lateral=l.xz+r.xz*closest;
  if(dot(lateral,lateral)>sq(max(rb,rb+slope*tall)-wall+.002))return FAR;
  // Outside the sampled height range the sign is known analytically.
  // Preserve the original bisection grid (including its endpoint ties).
  vec2 limits=u[20].yz;
  for(int i=0;i<19;i++){
    float k=(a+b)*.5;
    float y=p.y+d.y*k;
    float dy=y>limits.y?1.:y<limits.x?-1.:y-heightAt(p.xz+d.xz*k);
    if(dy*ya>0.)a=k;else b=k;
  }
  vec3 pt=p+d*(.5*(a+b));vec3 q=localDir(pt-glassPos);
  if(q.y<base || q.y>tall || length(q.xz)>rb+slope*q.y-wall+.001)return FAR;
  normal=normalAt(pt.xz);return (a+b)*.5;
}
#ifndef CONTAINED
// Page numbers refer to small overlapping volumes, with hardware
// trilinear interpolation of density on the physical lattice.
int pageAt(vec3 x){
  if(any(lessThan(x,vec3(0)))||any(greaterThanEqual(x,vec3(1))))return 0;
#ifdef ADDRESS_TABLE
  ivec3 cell=ivec3(x*64.);
  int slot=cell.x+64*(cell.y+64*cell.z);
  return int(texelFetch(plane4,ivec2(slot&511,slot>>9),0).x);
#else
  return int(texelFetch(plane4,ivec3(x*64.),0).x);
#endif
}
float cellDensity(vec3 x,int page){
  int i=page-1;
  vec3 block=vec3(i&15,(i>>4)&15,i>>8);
  return texture(plane2,(block*9.+fract(x*64.)*8.+.5)/144.).r;
}
float windowDensity(vec3 x){
  vec3 index=x*512.-u[19].xyz;
  // Only the first layers of a reused texture belong to this frame.
  // Clamp to its dry guard, including probes from refracted rays.
  index.z=min(index.z,u[19].w);
  return texture(plane2,(index+.5)/vec3(textureSize(plane2,0))).r;
}
#ifdef DIRECT_DENSITY
const bool dense=true;
#else
#define dense (u[9].w>1.5)
#endif
float fog(vec3 x){
  if(dense)return windowDensity(x);
  int page=pageAt(x);return page==0?0.:cellDensity(x,page);
}
vec3 densityNormal(vec3 q);
// The nearest and farthest times with possible density across four
// exact support enclosures. The intervening gaps remain part of the
// march. Do not restart the sampling clock at a computed intersection.
vec2 throughBands(vec4 nearT,vec4 farT){
  bvec4 hit=lessThanEqual(nearT,farT);
  vec4 a=mix(vec4(FAR),nearT,hit);
  vec4 b=mix(vec4(-FAR),farT,hit);
  return vec2(min(min(a.x,a.y),min(a.z,a.w)),max(max(b.x,b.y),max(b.z,b.w)));
}
// On one exponent interval the next rounded addition is an integer
// translation. The first add settles parity at a tie. The second gives
// the stride. Cross an interval endpoint in the original arithmetic.
void advanceDry(inout float k,inout int i,float dt,float stop){
  for(int hop=0;hop<32;hop++){
    if(i>=1992||k>=stop)return;
    int e=floatBitsToInt(k)>>23;
    k+=dt;i++;
    if(i>=1992||k>=stop)return;
    int a=floatBitsToInt(k);
    k+=dt;i++;
    if(i>=1992||k>=stop)return;
    int b=floatBitsToInt(k);
    if(e!=(b>>23))continue;
    int s=b-a;
    if(s<1){if(s==0)i=1992;break;}
    int n=min(min((floatBitsToInt(stop)-b+s-1)/s,((b|0x7fffff)-b)/s),1992-i);
    k=intBitsToFloat(b+n*s);i+=n;
  }
  for(;i<1992&&k<stop;i++)k+=dt;
}
float stream(vec3 o,vec3 d,float end,out vec3 n){
  if(u[9].w<.5)return FAR;
  vec3 p=(o-u[9].xyz)*u[10].xyz,v=d*u[10].xyz;
  vec3 lo=max(u[14].xyz,vec3(0)),hi=min(u[15].xyz,vec3(1));
  vec3 inv=1./(v+mix(vec3(-1.e-12),vec3(1.e-12),greaterThanEqual(v,vec3(0))));
  vec3 a=(lo-p)*inv,b=(hi-p)*inv,nearT=min(a,b),farT=max(a,b);
  float k=max(.0001,max(max(nearT.x,nearT.y),nearT.z)),last=min(end,min(min(farT.x,farT.y),farT.z));
  if(k>=last)return FAR;
  // Without a supporting column, most sightlines meet fine spray or
  // the edge of the spreading sheet. Probe it twice as often. Leave
  // the cell spacing, pixel count and page boundaries unchanged.
  float dt=(u[13].y<.5?.42:.84)*u[14].w;
  bool compact=dense;
  int i=0;
  if(compact){
    vec4 x0=(u[21]-p.x)*inv.x,x1=(u[22]-p.x)*inv.x;
    vec4 y0=(u[23]-p.y)*inv.y,y1=(u[24]-p.y)*inv.y;
    vec4 z0=(u[25]-p.z)*inv.z,z1=(u[26]-p.z)*inv.z;
    vec4 nearBand=max(max(min(x0,x1),min(y0,y1)),min(z0,z1));
    vec4 farBand=min(min(max(x0,x1),max(y0,y1)),max(z0,z1));
    vec2 reach=throughBands(max(nearBand,vec4(k)),min(farBand,vec4(last)));
    if(reach.y<k)return FAR;
    last=min(last,reach.y);
    // The exact same floating point additions are required even in air.
    // Multiplying a stride by a step count changes the next refraction.
    if(k<reach.x)advanceDry(k,i,dt,reach.x);
  }
#ifdef DIRECT_DENSITY
  // both lookups use the original rounded times. a hit, a short
  // segment or the iteration limit leaves the scalar search intact.
  for(;i+1<1992;i+=2){
    float k1=k+dt;
    if(k1>=last)break;
    vec2 rho=vec2(windowDensity(p+k*v),windowDensity(p+k1*v));
    if(any(greaterThan(rho,vec2(u[10].w))))break;
    k=k1+dt;
  }
#endif
  for(;i<1992;i++){
    if(k>=last)break;
    vec3 q=p+k*v;
    int page=compact?1:pageAt(q);
    if(page==0){
      vec3 edge=(floor(q*64.)+step(vec3(0),v))/64.;
      vec3 gap=(edge-q)*inv;
      k+=max(dt*.02,min(gap.x,min(gap.y,gap.z))+dt*.01);
      continue;
    }
    float rho=compact?windowDensity(q):cellDensity(q,page);
    if(rho>u[10].w){
      // Stay within this ray segment even when it starts against the
      // next surface. A small entrance error grows at each refraction.
      float loT=max(.0001,k-dt),hiT=k;
      for(int j=0;j<boundaryIterations;j++){
        float m=.5*(loT+hiT);
        if(fog(p+m*v)>u[10].w)hiT=m;else loT=m;
      }
      k=.5*(loT+hiT);
      n=densityNormal(p+k*v);
      return max(k,.0001);
    }
    k+=dt;
  }
  return FAR;
}
#endif
float fresnel(float a,float b,float cosTheta){
  float i=clamp(cosTheta,0.,1.);
  float t=sqrt(max(0.,1.-sq(a/b)*(1.-i*i)));
  if(t==0.)return 1.;
  return .5*(sq((a*i-b*t)/(a*i+b*t))+sq((a*t-b*i)/(a*t+b*i)));
}
// Enclose the entire vessel, including both tangencies of the rolled
// lip and the displaced wall. Liquid hits must lie inside this volume.
bool reachesVessel(vec3 o,vec3 d){
  float radius=max(rb,rb+slope*(tall+lip))+wall+lip+.002;
  vec3 p=localDir(o-glassPos),q=localDir(d);
  if(abs(q.y)<1.e-6)return true;
  vec2 interval=(vec2(-.002,tall+lip+.002)-p.y)/q.y;
  float lo=max(0.,min(interval.x,interval.y)),hi=max(interval.x,interval.y);
  if(lo>hi)return false;
  float t=clamp(-dot(p.xz,q.xz)/max(1.e-16,dot(q.xz,q.xz)),lo,hi);
  vec2 r=p.xz+q.xz*t;
  return dot(r,r)<=radius*radius;
}
vec3 trace(vec3 o,vec3 d){
  vec3 light=vec3(0),thru=vec3(1);
  float medium=1.;
  bool mirror=false;
  // One intersection site for primary, reflected and transmitted rays.
  // WebKit otherwise specializes several copies of the rounded lip,
  // inner wall and surface march before it can present the first pixel.
  for(int bounce=0;bounce<8;bounce++){
    vec3 n,ln;
    bool reach=(!mirror && bounce>0) || reachesVessel(o,d);
    float t=reach?vessel(o,d,n):FAR;
    if(mirror){
      if(t<FAR)light+=exp(-6.4*t*d.y-1.7*t)*(.033*env(reflect(d,n))+vec3(.009,.026,.031));
      return light;
    }
    float level=!reach||medium>1.4?FAR:levelHit(o,d,t,bounce,ln);
    bool fluid=level<t;
    if(fluid){t=level;n=ln;}
    if(t==FAR){
      vec3 source=floorLight(o,d);
      if(bounce>0)return light+thru*(source+smoothstep(0.,.47,d.y)*.19*env(d));
      if(d.y>=-.001||u[4].w<.5)return source;
      light=source;o-=o.y*d/d.y;d.y=-d.y;mirror=true;continue;
    }
    vec3 p=o+t*d;
    if(medium>1.1&&medium<1.4){
      vec3 trans=exp(-t*u[11].xyz);
      light+=thru*(1.-trans)*vec3(.015,.033,.040);
      thru*=trans;
    }
    if(medium>1.4)thru*=exp(-vec3(.71,.116,.17)*t);
    float next=1.;
    if(fluid)next=medium<1.1?u[11].w:1.;
    else if(medium<1.4)next=1.5168;
    else if(u[7].w>.5){
      vec3 probe=p+.001*d;
      vec3 q=localDir(probe-glassPos);
      if(q.y>=base-.0005 && length(q.xz)<=rb+slope*q.y-wall+.001){
        float dy=probe.y-heightAt(probe.xz);
        if(bounce==1 && abs(dy)<abs(signedLevel))signedLevel=dy;
        if(dy<0.)next=u[11].w;
      }
    }
    if(dot(n,d)>0.)n=-n;
    float f=fresnel(medium,next,-dot(n,d));
    vec3 reflectD=reflect(d,n),outD=refract(d,n,medium/next);
    if(dot(outD,outD)<.01){d=reflectD;}
    else{
      light+=thru*f*env(reflectD,specRough(p,t,bounce,fluid))*(fluid||medium<1.1?1.:.71);
      thru*=1.-f;d=outD;medium=next;
    }
    o=p+d*.00012;
  }
  return light+thru*.04*env(d);
}
#ifndef CONTAINED
float shardEdge=9.;
// Half-space clipping for the two faces and three fresh fracture edges.
void cut(vec3 p,vec3 d,vec3 n,inout float nearT,inout float farT,inout vec3 h){
  float k=dot(d,n),v=-dot(p,n);
  if(abs(k)<1.e-7){if(v<0.)farT=-1.;return;}
  float t=v/k;
  if(k>0.)farT=min(farT,t);
  else if(t>nearT){nearT=t;h=n;}
}
float fragments(vec3 ro,vec3 rd,float stop,bool primary,out vec3 norm,out int leaf){
  vec3 inv=1./rd;
  float pxScale=2.*u[3].w*max(.25,dot(rd,u[1].xyz))/u[1].w;
  vec3 padV=primary?sign(rd)*.0045:vec3(0.);
  int i=0,end=int(u[13].x);
  float hit=stop;leaf=-1;
  float hitEdge=9.,missEdge=9.;
  for(int visit=0;visit<end;visit++){
    if(i>=end)break;
    vec4 a=texelFetch(plane3,ivec2(0,i),0), b=texelFetch(plane3,ivec2(1,i),0);
    vec3 l=(a.xyz-padV-ro)*inv,r=(b.xyz+padV-ro)*inv,low=min(l,r),high=max(l,r);
    if(max(0.,max(low.x,max(low.y,low.z)))>min(hit,min(high.x,min(high.y,high.z)))){i=int(a.w);continue;}
    if(b.w==0.){i++;continue;}
    vec3 A=texelFetch(plane3,ivec2(2,i),0).xyz;
    vec3 B=texelFetch(plane3,ivec2(3,i),0).xyz;
    vec3 C=texelFetch(plane3,ivec2(4,i),0).xyz;
    i++;
    vec3 n=normalize(cross(B-A,C-A)),hn=vec3(0);
    vec3 n0=normalize(cross(B-A,n)),n1=normalize(cross(C-B,n)),n2=normalize(cross(A-C,n));
    float lo=0.,hi=FAR;
    cut(ro-A-n*b.w,rd,n,lo,hi,hn);cut(ro-A+n*b.w,rd,-n,lo,hi,hn);
    // A surviving bond is neither a new cut nor an air interface.
    // Cull by all three sides, but do not refract on an internal one.
    int joined=int(texelFetch(plane3,ivec2(3,i-1),0).w);
    bool b0=(joined&1023)!=0,b1=(joined>>10)!=0,b2=texelFetch(plane3,ivec2(4,i-1),0).w!=0.;
    bool seam=false;
    float prev=lo;
    cut(ro-A,rd,n0,lo,hi,hn);
    if(lo>prev)seam=b0;
    prev=lo;
    cut(ro-B,rd,n1,lo,hi,hn);
    if(lo>prev)seam=b1;
    prev=lo;
    cut(ro-C,rd,n2,lo,hi,hn);
    if(lo>prev)seam=b2;
    if(!seam && lo>EPS&&lo<hi&&lo<hit){
      norm=hn;leaf=i-1;hit=lo;
      if(primary){
        vec3 qm=ro+.5*(lo+hi)*rd;
        float mIn=b.w-abs(dot(qm-A,n));
        if(!b0)mIn=min(mIn,-dot(qm-A,n0));
        if(!b1)mIn=min(mIn,-dot(qm-B,n1));
        if(!b2)mIn=min(mIn,-dot(qm-C,n2));
        float inPx=-max(0.,mIn)/max(pxScale*lo,1.e-7);
        hitEdge=abs(inPx)<2.2?inPx:9.;
      }
    }else if(primary){
      float tm=clamp(.5*(lo+hi),EPS,hit);
      if(tm>EPS && tm<hit){
        vec3 qm=ro+tm*rd;
        float df=abs(dot(qm-A,n))-b.w;
        float d0=dot(qm-A,n0),d1=dot(qm-B,n1),d2=dot(qm-C,n2);
        float dMax=max(max(df,d0),max(d1,d2));
        bool onSeam=(b0&&d0>=dMax-1.e-5)||(b1&&d1>=dMax-1.e-5)||(b2&&d2>=dMax-1.e-5);
        if(!onSeam && dMax>0.){
          float outD=length(max(vec4(df,b0?0.:d0,b1?0.:d1,b2?0.:d2),0.));
          float outPx=outD/max(pxScale*tm,1.e-7);
          if(outPx<2.2 && outPx<missEdge)missEdge=outPx;
        }
      }
    }
  }
  if(primary)shardEdge=leaf>=0?hitEdge:missEdge;
  return hit;
}
vec3 densityNormal(vec3 q){
  const float e=1.65/512.;
  const vec2 k=vec2(1.,-1.);
  vec3 g=-(k.xyy*fog(q+e*k.xyy)+k.yyx*fog(q+e*k.yyx)+k.yxy*fog(q+e*k.yxy)+k.xxx*fog(q+e*k.xxx));
  if(u[4].w>.5){
    vec3 wp=u[9].xyz+q/u[10].xyz;
    vec3 lp=localDir(wp-glassPos);
    float rad=length(lp.xz);
    float lipDist=length(vec2(rad-u[12].x,lp.y-tall))-lip;
    if(lipDist<2.5*wall && rad>1.e-4){
      float collar=1.-smoothstep(.8*wall,2.5*wall,max(0.,lipDist));
      vec3 worldTan=globalDir(vec3(-lp.z,0.,lp.x)/rad);
      const float s=2.4*e;
      vec3 dq=worldTan*s;
      float gAz=(fog(q-dq)-fog(q+dq))*(2.*e/s)*.65;
      g+=worldTan*(gAz-dot(g,worldTan))*(.82*collar);
    }
  }
  g*=u[10].xyz;
  return g*inversesqrt(max(1.e-16,dot(g,g)));
}
// The supported layer has a single-valued top. Intersect it in world
// space, on the same lattice that supplied the pressure gradient.
float filmDepth(vec2 xz){
  vec2 index=(xz-u[17].xy)/u[17].z;
  return fieldLevel(plane5,(index+.5)/vec2(textureSize(plane5,0))).x;
}
const float rimDepth=.00018;
bool inFilm(vec3 p){
  return u[17].w>0. && p.y<=u[17].w && filmDepth(p.xz)>max(rimDepth,p.y);
}
vec3 filmNormal(vec2 p){
  vec2 e=vec2(u[17].z,0.);
  float x=filmDepth(p-e)-filmDepth(p+e);
  float z=filmDepth(p-e.yx)-filmDepth(p+e.yx);
  vec2 g=vec2(x,z)*(.5/e.x);
  // Blend into the contact angle only near the wetting front. A flat
  // interior retains its measured normal, including very shallow pools.
  float m=length(g);
  float angle=(1.-smoothstep(.00025,.0045,filmDepth(p)))*smoothstep(.001,.025,m);
  g*=mix(1.,.31/max(m,.0001),angle);
  return normalize(vec3(g.x,1.,g.y));
}
float filmHit(vec3 o,vec3 d,float stop,out vec3 normal){
  float peak=u[17].w;
  if(peak<=0. || (d.y>=0. && o.y>=peak))return FAR;
  vec2 lo=u[17].xy,hi=lo+u[17].z*(vec2(textureSize(plane5,0))-1.);
  vec3 inv=1./(d+mix(vec3(-1.e-12),vec3(1.e-12),greaterThanEqual(d,vec3(0))));
  vec3 a=(vec3(lo.x,0.,lo.y)-o)*inv;
  vec3 b=(vec3(hi.x,peak,hi.y)-o)*inv;
  vec3 nearT=min(a,b),farT=max(a,b);
  float t=max(.00001,max(nearT.x,max(nearT.y,nearT.z)));
  float end=min(stop,min(farT.x,min(farT.y,farT.z)));
  if(t>=end)return FAR;
  vec4 x0=(u[27]-o.x)*inv.x,x1=(u[28]-o.x)*inv.x;
  vec4 z0=(u[29]-o.z)*inv.z,z1=(u[30]-o.z)*inv.z;
  vec4 enter=max(max(min(x0,x1),min(z0,z1)),vec4(t));
  vec4 leave=min(min(max(x0,x1),max(z0,z1)),vec4(end));
  if(!any(lessThanEqual(enter,leave)))return FAR;
  float stride=.84*u[17].z/max(.0001,length(d.xz)),last=t;
  for(int i=0;i<438;i++){
    vec3 p=o+t*d;
    if(filmDepth(p.xz)>max(p.y,rimDepth)){
      for(int j=0;j<boundaryIterations;j++){
        float mid=.5*(last+t);
        vec3 q=o+mid*d;
        if(filmDepth(q.xz)>max(q.y,rimDepth))t=mid;else last=mid;
      }
      normal=filmNormal(o.xz+t*d.xz);
      return min(t,end-1.e-6);
    }
    if(t>=end)break;
    last=t;t=min(t+stride,end);
  }
  return FAR;
}
bool bulkAt(vec3 q){
  return u[9].w>.5 && all(greaterThan(q,vec3(0))) &&
    all(lessThan(q,vec3(1))) && fog(q)>u[10].w;
}
// Walk the union. A submerged jet meeting the wet layer does not
// introduce another water/air interface or another Fresnel reflection.
float wetPath(vec3 p,vec3 d,float stop,out vec3 normal,out bool air){
  vec3 q=(p-u[9].xyz)*u[10].xyz,v=d*u[10].xyz;
  float baseStep=u[9].w>.5?u[14].w:u[17].z;
  if(u[17].w>0.)baseStep=min(baseStep,u[17].z);
  float dt=.78*baseStep,t=dt,prev=0.;
  air=false;
  int i=0;
#ifdef DIRECT_DENSITY
  // four occupied samples imply water with or without a covering film.
  // retain the original last wet position and the next rounded time.
  // convex bounds on the endpoints cover the two interior probes.
  if(u[9].w>.5){
    for(;i+3<496;i+=4){
      float t1=t+dt,t2=t1+dt,t3=t2+dt;
      if(t3>=stop)break;
      vec3 a=q+t*v,b=q+t3*v;
      if(any(lessThanEqual(min(a,b),vec3(0)))||any(greaterThanEqual(max(a,b),vec3(1))))break;
      vec4 rho=vec4(windowDensity(q+t*v),windowDensity(q+t1*v),
                    windowDensity(q+t2*v),windowDensity(q+t3*v));
      if(!all(greaterThan(rho,vec4(u[10].w))))break;
      prev=t3;
      t=t3+dt;
    }
  }
#endif
  for(;i<496;i++){
    t=min(t,stop);
    vec3 a=q+t*v;
    bool film=inFilm(p+t*d);
    bool bulk=!film && bulkAt(a);
    if(!film && !bulk){
      for(int j=0;j<boundaryIterations;j++){
        float mid=.5*(prev+t);
        if(inFilm(p+mid*d)||bulkAt(q+mid*v))prev=mid;else t=mid;
      }
      vec3 pos=p+prev*d;
      normal=inFilm(pos)?filmNormal(pos.xz):densityNormal(q+prev*v);
      air=true;
      return t;
    }
    if(t>=stop)return stop;
    prev=t;
    t+=dt;
  }
  return stop;
}
// From a point inside a glass prism, intersect all five planes again
// along the new refracted direction. A ray can leave through a cut edge.
void exitPlane(vec3 p,vec3 dir,vec3 normal,inout float t,inout vec3 against){
  float k=dot(dir,normal);
  if(k>1.e-6){
    float s=-dot(p,normal)/k;
    if(s>0. && s<t){t=s;against=-normal;}
  }
}
float exitPrism(inout int leaf,vec3 p,vec3 dir,out vec3 normal){
  // Follow the transmitted ray through connected pieces in material
  // order. No new bounce, absorption or second traversal of the BVH.
  float start=0.;
  int previous=-1;
  for(int hop=0;hop<int(u[13].x);hop++){
    float h=texelFetch(plane3,ivec2(1,leaf),0).w;
    vec3 A=texelFetch(plane3,ivec2(2,leaf),0).xyz;
    vec4 vb=texelFetch(plane3,ivec2(3,leaf),0);
    vec4 vc=texelFetch(plane3,ivec2(4,leaf),0);
    vec3 B=vb.xyz,C=vc.xyz;
    vec3 n=normalize(cross(B-A,C-A));
    int adj=int(vb.w);
    float t=FAR;
    vec3 o=p+start*dir;
    exitPlane(o-A-n*h,dir,n,t,normal);
    exitPlane(o-A+n*h,dir,-n,t,normal);
    int next=-1;
    float old=t;
    exitPlane(o-A,dir,normalize(cross(B-A,n)),t,normal);
    if(t<old)next=(adj&1023)-1;
    old=t;
    exitPlane(o-B,dir,normalize(cross(C-B,n)),t,normal);
    if(t<old)next=(adj>>10)-1;
    old=t;
    exitPlane(o-C,dir,normalize(cross(A-C,n)),t,normal);
    if(t<old)next=int(vc.w)-1;
    if(next<0||next==previous||t>=FAR)return start+t;
    previous=leaf;leaf=next;start+=t+1.e-6;
  }
  return FAR;
}
// The intersected prism supplies the physical boundary. Use the glass's
// original curvature and relief on its two surviving faces. The five
// planes still decide which surface a ray actually reaches next.
vec3 patchNormal(int leaf,vec3 p,vec3 d,vec3 flatN,bool leaving,float ratio){
  vec4 x=texelFetch(plane3,ivec2(5,leaf),0);
  if(dot(x.xyz,x.xyz)<.5)return flatN;
  vec3 a=texelFetch(plane3,ivec2(2,leaf),0).xyz;
  vec3 b=texelFetch(plane3,ivec2(3,leaf),0).xyz;
  vec3 c=texelFetch(plane3,ivec2(4,leaf),0).xyz;
  vec3 n=normalize(cross(b-a,c-a));
  if(abs(dot(n,flatN))<.99)return flatN; // new cut
  vec4 y=texelFetch(plane3,ivec2(6,leaf),0);
  vec4 z=texelFetch(plane3,ivec2(7,leaf),0);
  mat3 toWorld=mat3(x.xyz,y.xyz,z.xyz);
  vec3 m=transpose(toWorld)*p+vec3(x.w,y.w,z.w);
  float radius=length(m.xz);
  vec3 radial=toWorld*vec3(m.x/radius,-slope,m.z/radius);
  float side=dot(radial,flatN)>0.?1.:-1.;
  vec3 g=radial;
  if((side>0.)!=leaving)
    g=toWorld*wallNormal(m,radius,relief(m));
  vec3 bend=side*normalize(g);
  // A perturbed normal must keep both outgoing rays on the correct
  // side of the geometric surface, particularly at grazing incidence.
  if(dot(bend,d)>=0. || dot(reflect(d,bend),flatN)<=0.)return flatN;
  vec3 pass=refract(d,bend,ratio);
  if(dot(pass,flatN)>0.)return flatN;
  return bend;
}
bool immersed(vec3 p){
  return inFilm(p)||bulkAt((p-u[9].xyz)*u[10].xyz);
}
// A finite window on the rear wall. Parallax is strongest at the
// foreground lip of a pool, where reflected rays graze the table.
vec3 reflectedRoom(vec3 p,vec3 r){
  vec3 sky=env(r);
  if(r.z>=-.001 || p.z<=-10.8)return sky;
  vec2 spot=.5*(p.xy+r.xy*((-10.8-p.z)/r.z));
  float glass=panes(spot,0.);
  vec3 day=mix(vec3(3.1,1.94,.96),vec3(.95,1.81,2.22),smoothstep(.7,3.2,spot.y));
  return sky+day*glass;
}
vec3 loose(vec3 eye,vec3 d){
  vec3 light=vec3(0),through=vec3(1);
  vec3 p=eye;
  int inGlass=-1;
  bool wet=immersed(p);
  for(int bounce=0;bounce<8;bounce++){
    float ground=d.y<0.?min(FAR,-p.y/d.y):FAR;
    float dist=ground;
    bool shallow=false;
    int leaf=-1;
    vec3 norm=vec3(0);
    bool intoWater=wet;
    float before=wet?u[11].w:1.,after=1.;
    // A nonnegative index is a shard. -2 is the unbroken wall.
    if(inGlass!=-1){
      if(inGlass==-2)dist=vessel(p,d,norm);
      else dist=exitPrism(inGlass,p,d,norm);
      if(dist>=FAR)break;
      before=1.5168;
      intoWater=immersed(p+d*(dist+EPS));
      after=intoWater?u[11].w:1.;
    }else{
      vec3 sn=vec3(0);
      if(u[13].x>0.)dist=fragments(p,d,ground,bounce==0,norm,leaf);
      if(u[4].w>.5){
        vec3 gn;
        float g=vessel(p,d,gn);
        if(g<dist){dist=g;norm=gn;leaf=-2;}
      }
      float k=FAR;
      if(wet){
        bool air;
        k=wetPath(p,d,dist,sn,air);
        if(!air)k=FAR;
      }else{
        k=filmHit(p,d,dist,sn);
        vec3 splash;
        float t=stream(p,d,min(dist,k),splash);
        if(t<k){sn=splash;k=t;}
        else if(k<dist)shallow=true;
        if(bounce==0 && u[17].w>0. && ground<FAR && dist==ground && (shallow||k==FAR)){
          signedLevel=filmDepth(p.xz+ground*d.xz)-rimDepth;
        }
      }
      if(k<dist){
        dist=k;norm=wet?-sn:sn;intoWater=!wet;
        after=intoWater?u[11].w:1.;leaf=-1;
      }else if(leaf!=-1){after=1.5168;intoWater=false;}
      else{
        vec3 source=bounce==0?floorLight(p,d):backdrop(p,d);
        if(wet){
          source*=exp(-u[11].xyz*ground);
          // Reflected skylight is accounted for at the water interface.
          // The wetted substrate returns less diffuse light.
          source*=vec3(.47,.56,.61);
        }
        return light+through*source;
      }
    }
    if(dot(norm,d)>0.)norm=-norm;
    if(inGlass!=-1)through*=exp(-vec3(.71,.116,.17)*dist);
    else if(wet)through*=exp(-u[11].xyz*dist);
    p+=dist*d;
    int piece=inGlass>=0?inGlass:leaf;
    if(piece>=0)norm=patchNormal(piece,p,d,norm,inGlass>=0,before/after);
    vec3 r=reflect(d,norm),q=refract(d,norm,before/after);
    if(dot(q,q)<.01)d=r;
    else {
      float F=fresnel(before,after,-dot(norm,d));
      float px=2.*u[3].w*max(dist,.04)/u[1].w;
      float rough=clamp(.06*float(bounce)+(piece>=0?1.6*px/max(wall,.01):piece==-2?specRough(p,dist,bounce,false):(!shallow?.16*px/max(u[14].w,.004):0.)),0.,.88);
      vec3 reflected=env(r,rough);
      if(shallow && bounce==0){
        reflected=reflectedRoom(p,r);
        if(u[4].w>.5){
          vec3 h;
          float hit=vessel(p+r*EPS,r,h);
          if(hit<FAR){
            if(dot(r,h)>0.)h=-h;
            float strength=fresnel(1.,1.5168,-dot(h,r));
            vec3 trans=refract(r,h,1./1.5168);
            reflected=mix(backdrop(p+r*hit,trans),env(reflect(r,h)),strength);
          }
        }
      }
      light+=through*F*reflected;
      through*=1.-F;
      d=q;inGlass=leaf;wet=intoWater;
    }
    p+=d*(d.y<0.?min(.00025,.48*p.y/(-d.y)):.00025);
  }
  return light+through*.18*env(d);
}
#endif

// Map the neutral axis and colour together. Limit chroma along its own
// direction, so a bright source does not clip one primary before the rest.
vec3 encodePlate(vec3 L){
  L=max(vec3(0.),L);
  float Y=dot(L,vec3(.2126,.7152,.0722));
  vec4 x=vec4(L,Y);
  vec4 y=(x*(2.27*x+.021))/(x*(2.28*x+.64)+.164);
  vec3 delta=L-Y;
  float top=max(delta.r,max(delta.g,delta.b));
  float scale=min(y.w/max(Y,1.e-7),(1.-y.w)/max(top,1.e-7));
  vec3 c=mix(y.rgb,y.w+scale*delta,.41);
  vec3 code=mix(12.92*c,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c));
  // Stable rounding in display space. No time or scene state enters here.
  float q=fract(52.982*fract(dot(sensor(),vec2(.06711056,.00583715))));
  return code+(q-.5)/255.;
}
void main(){
  vec2 uv=2.*sensor()/vec2(u[0].w,u[1].w)-1.;
  vec3 d=normalize(u[1].xyz+u[2].xyz*u[2].w*uv.x+u[3].xyz*u[3].w*uv.y);
  float glassEdge=silhouette(u[0].xyz,d);
#ifdef CONTAINED
  vec3 color=trace(u[0].xyz,d);
  float width=max(.000001,fwidth(signedLevel));
  float rearWidth=max(.000001,fwidth(rearLevel));
  float distancePx=abs(signedLevel)<.045 && width<.065?signedLevel/width:9.;
  if(abs(rearLevel)<.045 && rearWidth<.065 && abs(rearLevel)<abs(distancePx)*rearWidth)
    distancePx=rearLevel/rearWidth;
  if(abs(glassEdge)<abs(distancePx))distancePx=glassEdge;
  float coverage=clamp(.5+.25*distancePx,0.,1.);
#else
  vec3 color=loose(u[0].xyz,d);
  float width=fwidth(signedLevel);
  float distancePx=width>1.e-8 && width<.035 && abs(signedLevel)<2.4*width?signedLevel/width:9.;
  if(abs(glassEdge)<abs(distancePx))distancePx=glassEdge;
  if(abs(shardEdge)<abs(distancePx))distancePx=shardEdge;
  float coverage=clamp(.5+.25*distancePx,0.,1.);
#endif
  pixel=vec4(encodePlate(color*1.03),coverage);
}
