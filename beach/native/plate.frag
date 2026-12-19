#version 300 es
precision highp float;
precision highp int;
uniform vec4 u[32];
uniform vec4 extra[146];
// Zero for presentation. Otherwise this is the centre of a device pixel
// in the last presented frame, independent of the query target's size.
uniform vec2 touchRay;
uniform highp vec2 pixelOrigin;
uniform highp sampler2D plane0;
uniform highp sampler3D plane1;
uniform highp sampler2D plane2;
uniform highp sampler2D plane3;
uniform highp usampler2D sandRay;
uniform bool reuseSand;
uniform bool ebb;
bool dryRay,sampled;
float chordEnd;
bool sandHit;
layout(location=0) out vec4 pixel;
layout(location=1) out highp uvec2 sandWord;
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
float layerNoise(ivec2 a,ivec2 b,int z,vec2 f){
  return mix(mix(texelFetch(plane1,ivec3(a,z),0).x,texelFetch(plane1,ivec3(b.x,a.y,z),0).x,f.x),
             mix(texelFetch(plane1,ivec3(a.x,b.y,z),0).x,texelFetch(plane1,ivec3(b,z),0).x,f.x),f.y);
}
float volumeNoise(vec3 uv){
  ivec3 n=textureSize(plane1,0);
  vec3 p=clamp(uv*vec3(n)-.5,vec3(0.),vec3(n-1));
  ivec3 a=ivec3(p),b=min(a+1,n-1);
  vec3 f=fract(p);
  return mix(layerNoise(a.xy,b.xy,a.z,f.xy),layerNoise(a.xy,b.xy,b.z,f.xy),f.z);
}
#else
#define field2 texture
#define volumeNoise(uv) texture(plane1,uv).x
#endif
#define time u[2].w
#define tide u[3].w
#define sun u[4].xyz
#define wind u[4].w
#define deck u[5].w
const vec2 grid=vec2(512,256);
float sat(float x){return clamp(x,0.,1.);}
float sq(float x){return x*x;}
float f5(float x){float t=x*x;return x*t*t;}
uint hash32(ivec2 ij){
  uvec2 i=uvec2(ij);
  uint h=(i.x*0x9E3779B1u)^(i.y*0x85EBCA77u+0xC2B2AE3Du);
  h^=h>>15;h*=0x2C1B3C6Du;h^=h>>12;h*=0x297A2D39u;h^=h>>15;
  return h;
}
float hash(ivec2 ij){return float(hash32(ij)>>8)/16777216.;}
// The cellular field uses the native br_worley sites. The gap between
// the nearest two sites vanishes on the walls of a raft of bubbles.
float cellWall(vec2 p){
  ivec2 cell=ivec2(floor(p));
  vec2 f=fract(p);
  vec2 d=vec2(8.);
  for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){
    ivec2 offset=ivec2(i,j);
    uint h=hash32(cell+offset);
    vec2 r=vec2(offset)+vec2(h&65535u,h>>16)/65536.-f;
    float r2=dot(r,r);
    d=vec2(min(d.x,r2),min(d.y,max(d.x,r2)));
  }
  return sqrt(d.y)-sqrt(d.x);
}
float noise(vec2 p){
  ivec2 i=ivec2(floor(p));vec2 f=fract(p);f*=f*(3.-2.*f);
  if(all(lessThan(abs(p),vec2(128.))))
    return field2(plane3,(vec2(i)+128.5+f)/257.).x;
  return mix(mix(hash(i),hash(i+ivec2(1,0)),f.x),mix(hash(i+ivec2(0,1)),hash(i+1),f.x),f.y);
}
float cloud(vec3 p){
  return volumeNoise((fract(p/63.)*63.+.5)/64.);
}
float fbm(vec3 p){
  float n=.51*cloud(p);p=p.zxy*2.03+vec3(13,7,1);
  n+=.26*cloud(p);p=p.zxy*2.05+vec3(17,1,11);
  n+=.132*cloud(p);p=p.zxy*2.09+vec3(4,7,19);
  return n+.066*cloud(p)+.032*cloud(p*2.15);
}
// The same signed direction lights sky, wet grains and reflected rays.
// The disk disappears at the horizon before the upper air goes dark.
float daylight(){return smoothstep(-.00465,.00465,sun.y);}
float twilight(){return smoothstep(-.205,.014,sun.y);}
float dusk(){return 1.-smoothstep(.025,.55,sun.y);}
vec3 skyBase(vec3 d){
  float h=max(0.,d.y),s=max(0.,dot(d,sun)),low=dusk();
  vec3 zen=mix(vec3(.003,.063,.243),vec3(.008,.031,.149),low);
  vec3 hor=mix(vec3(.36,.62,.829),vec3(1.32,.337,.069),low);
  vec3 base=mix(zen,hor,exp(-h*(5.6+2.7*low)));
  float aureole=1./(1.+(1.-s)*240.);
  vec3 gold=mix(vec3(1.,.87,.68),vec3(1.,.43,.109),low);
  float day=daylight(),air=twilight();
  float rim=max(.0004,1.44/u[1].w);
  float edge=length(d-sun);
  float disk=1.-smoothstep(.00465-rim,.00465+rim,edge);
  base+=gold*(pow(s,10.)*.21+.95*aureole+day*3.4*pow(aureole,8.));
  base+=vec3(14.,10.,6.)*day*disk;
  vec3 blue=mix(vec3(.0016,.0036,.013),vec3(.024,.049,.099),exp(-h*5.));
  // Scattered dusk follows the azimuth even beyond the last direct ray.
  float band=exp(-sq((sun.y+.08)*14.))*(.20+.80*pow(s,6.));
  blue+=vec3(.35,.064,.021)*band*exp(-h*8.);
  return mix(blue,mix(base,vec3(.455,.527,.607),deck*.82),air*air);
}
// Project the moving cloud field along the ray at the cloud base.
// A light-space density difference resolves the down-sun shadow without
// quantising cloud height into fixed horizontal slices.
float cover(vec2 p,float height){
  vec3 q=vec3(p.x,height,p.y)+vec3(17.,1.35,3.6);
  float a=fbm(q);
  vec3 w=vec3(a,cloud(q.zxy*2.26),cloud(q.yzx*2.73));
  float billow=cloud(q*5.2+3.5*w);
  a+=.10*(billow-.5)+.046*(cloud(q*12.+w*3.)-.5)+.018*(cloud(q*27.+billow*2.)-.5);
  return a;
}
vec3 sky(vec3 d){
  vec3 air=skyBase(d);
  if(d.y<.028)return air;
  float haze=smoothstep(.036,.252,d.y),low=dusk();
  vec2 p=d.xz*(2.33/d.y)+u[6].xy*.023+time*vec2(.009,.003);
  vec2 shear=vec2(.01,.013)+u[6].zw*.09;
  float base=1.65+.21*cloud(vec3(p*.65,2.));
  // Sample the bank along the view ray and the sun ray separately. The
  // optical depth at each height shields the layers behind it.
  float threshold=.535-.17*deck;
  float mu=sat(dot(d,sun)),phase=.255+.8*pow(mu,7.)+2.7*pow(mu,68.);
  float T=1.;
  vec3 col=vec3(0);
  vec3 shade=mix(vec3(.083,.17,.305),vec3(.056,.041,.128),low);
  vec3 key=mix(vec3(1.38,1.43,1.55),vec3(1.81,.461,.115),low);
  shade=mix(vec3(.009,.017,.039),shade,twilight());
  key*=mix(.008,1.,smoothstep(-.11,.04,sun.y));
  vec3 ray=vec3(d.x*.285/d.y,.36,d.z*.285/d.y);
  vec3 q=vec3(p.x,base,p.y)+vec3(17.,1.35,3.6);
  float first=cover(p,base);
  for(int i=0;i<4;i++){
    vec3 x=q+ray*(float(i)/3.);
    float a=i==0?first:fbm(x)+.09*(cloud(6.*x)-.5);
    float mass=max(a-threshold+.025-.022*float(i),0.);
    if(mass<.0001)continue;
    float shadow=fbm(x+sun*.24+vec3(shear.x,0,shear.y));
    float light=exp(-9.5*max(0.,shadow-threshold));
    float alpha=1.-exp(-mass*5.1);
    vec3 glow=shade*(.85+float(i)*.21)+key*(.13+light*phase)*(.63+alpha*.84);
    col+=glow*T*alpha;
    T*=1.-alpha;
  }
  return mix(air,air*T+col,haze);
}
float lobe(vec2 p,vec2 size){
  p/=size;float s=dot(p,p);if(s>=9.)return 0.;
  float w=1.-s/9.,n=1./(1.+s*s);
  return w*w*(w*(1.-s*s)*n-s/3.)*n;
}
float ss_drop(float dx,float dz,float radius,float fx,float fz);
vec4 stamp(int i){if(i<16)return u[8+i];return extra[i-16];}
bool marked(int i,bool visible){
  if(u[24].x<=16.)return (int(visible?u[25].w:u[25].z)&(1<<i))!=0;
  int k=i>>5;
  uint raw=floatBitsToUint(extra[visible?113:112][k]);
  uint hi2=(uint(u[24].y)>>uint(2*k+(visible?8:0)))&3u;
  uint mask=(raw&0x9fffffffu)|(hi2<<29u);
  return (mask&(1u<<uint(i&31)))!=0u;
}
bool away(vec2 p,int i,float margin){
  if(u[24].x<=16.||(i%8)!=0)return false;
  vec4 box=extra[114+i/8];
  return any(lessThan(p,box.xy-margin))||any(greaterThan(p,box.zw+margin));
}
vec4 rippleAt(int i){if(i<6)return u[26+i];return extra[124+i];}
float prints(vec2 p){
  float h=0.;
  int count=int(u[24].x);
  for(int i=0;i<count;i++){
    if(away(p,i,0.)){i+=7;continue;}
    vec4 f=stamp(i);vec2 d=p-f.xy;
    if(dot(d,d)>3.61*f.z*f.z || f.w==0.)continue;
    if(f.w<0.){h-=f.w*ss_drop(d.x,d.y,f.z,f.x,f.y);continue;}
    vec2 v=vec2(.2588,.9659);
    int prev=i-1,next=i+1,walk=i;
    int mask=int(u[25].z);
    if(mask!=0){
      prev=-1;
      for(int j=0;j<i;j++)if(!marked(j,false))prev=j;else walk--;
      while(next<count&&marked(next,false))next++;
    }
    vec2 d0=prev>=0?f.xy-stamp(prev).xy:vec2(0.);
    vec2 d1=next<count?stamp(next).xy-f.xy:vec2(0.);
    if(dot(d0,d0)>.09&&dot(d0,d0)<2.9)v=normalize(d0);
    else if(dot(d1,d1)>.09&&dot(d1,d1)<2.9)v=normalize(d1);
    vec2 q=vec2(dot(d,v),dot(d,vec2(v.y,-v.x))*(walk%2==1?1.:-1.))/(2.*f.z+.000001);
    h-=f.w*(lobe(q+vec2(.34,0),vec2(.17,.15))+.5*lobe(q+vec2(.03,-.04),vec2(.21,.105))+
      .95*lobe(q-vec2(.24,-.01),vec2(.15,.19))+.7*lobe(q-vec2(.44,-.1),vec2(.07,.065))+
      .55*lobe(q-vec2(.4,.07),vec2(.055,.11)));
  }
  return h;
}
float bed(vec2 p){
  float a=.002*p.y*p.y;
  float h=-.075*p.y+.085*sin(.205*p.x+.9*sin(.047*p.x+1.1))/(1.+a+.5*a*a);
  h+=.17*(noise(p*vec2(.085,.12)+vec2(3.3,1.7))-.5);
  float r=max(0.,-4.-p.y);
  if(r>0.)h+=.045*r*(.5+.5*sin(dot(p,vec2(.17,.09))))+.35*noise(.12*p)*smoothstep(0.,14.,r);
  return h;
}
// Four neighbouring columns share their face crests. Each site in the
// support is read once. contact() excludes the two outer cells before
// this lookup. The lower left corner is outside both stencils.
int floorQ(vec2 state){return int(roundEven((state.x-state.y)*4194304.));}
int floorAt(ivec2 i){return floorQ(texelFetch(plane0,i,0).xy);}
ivec4 halfSlope(ivec4 L,ivec4 C,ivec4 R){
  ivec4 d=(R-L)/4;
  ivec4 a=min(d,min(C-L,R-C)),b=max(d,max(C-L,R-C));
  return max(ivec4(0),a)+min(ivec4(0),b);
}
// Invert V=(d+r)^2/(4r) for each partly wet column before interpolation.
vec4 signedDepths(ivec2 i){
  ivec2 x=ivec2(1,0),z=ivec2(0,1);
  vec2 v00=texelFetch(plane0,i,0).xy, v10=texelFetch(plane0,i+x,0).xy;
  vec2 v01=texelFetch(plane0,i+z,0).xy,v11=texelFetch(plane0,i+x+z,0).xy;
  int a=floorQ(v00),b=floorQ(v10),c=floorQ(v01),d=floorQ(v11);
  int r0=floorAt(i+2*x),r1=floorAt(i+2*x+z);
  int t0=floorAt(i+2*z),t1=floorAt(i+2*z+x);
  int l0=floorAt(i-x),l1=floorAt(i-x+z),l2=floorAt(i-x+2*z);
  int b0=floorAt(i-z),b1=floorAt(i+x-z),b2=floorAt(i+2*x-z);
  int tip=floorAt(i+2*x+2*z);
  ivec2 down=ivec2(max(b0,b1),max(b1,b2)),up=ivec2(max(t0,t1),max(t1,tip));
  ivec4 ew=max(ivec4(a,b,c,d),ivec4(b,r0,d,r1));
  ivec4 ns=max(ivec4(a,b,c,d),ivec4(c,d,t0,t1));
  ivec4 du=halfSlope(ivec4(down,ew.xy),ew,ivec4(ew.zw,up));
  ivec4 dv=halfSlope(ivec4(max(l0,l1),ns.x,max(l1,l2),ns.z),ns,
    ivec4(ns.y,max(r0,r1),ns.w,max(r1,tip)));
  vec4 r=vec4(max(abs(du),abs(dv)))/4194304.;
  vec4 depth=vec4(v00.y,v10.y,v01.y,v11.y);
  return mix(depth,2.*sqrt(max(vec4(0.),r*depth))-r,lessThan(depth,r));
}
vec4 contact(vec2 p,inout float bedY){
  vec2 q=(p-u[5].xy)*10.;
  float w=smoothstep(3.,67.,min(q.x,512.-q.x))*smoothstep(3.,19.,256.-q.y)*step(2.,q.y);
  vec4 outside=vec4(tide,max(0.,tide-bedY),0,0);
  if(w<=0.)return outside;
  vec4 v=field2(plane0,q/grid);
  if(v.y>0.&&v.y<.065){
    ivec2 i=ivec2(floor(q-.5));
    vec2 f=fract(q-.5);
    vec4 h=signedDepths(i);
    float d=mix(mix(h.x,h.y,f.x),mix(h.z,h.w,f.x),f.y);
    float y=v.x-v.y;
    float k=1.-smoothstep(.024,.065,v.y);
    v.xy=mix(v.xy,vec2(y+max(d,0.),max(d,0.)),k);
    bedY=mix(bedY,y,k*w);
  }
  return mix(outside,v,w);
}
float swell(vec2 p){
  float outer=smoothstep(11.,25.,p.y);
  float chop=sin(dot(p,vec2(.246,1.16))+time*3.41+4.016)*.03+sin(dot(p,vec2(-1.16,1.66))+time*4.46+.133)*.019;
  return (.55+.45*wind)*(chop+outer*(.26*sin(dot(p,vec2(.019,.135))+time*1.16+.7)
    +.17*sin(dot(p,vec2(-.052,.21))+time*1.458+3.10)+.10*sin(dot(p,vec2(.12,.35))+time*1.9+5.5)
    +.055*sin(dot(p,vec2(-.3,.59))+time*2.55+1.62)));
}
float water(vec2 p,vec4 v,float bedY){
  if(v.y<=0.)return bedY;
  return v.x+swell(p)*smoothstep(.03,.26,v.y);
}
float adjacentHeight(vec2 p){
  float h=bed(p)+prints(p);vec4 v=contact(p,h);return water(p,v,h);
}
vec3 sand(vec2 p,float dist,float dh,float wet,bool submerged){
  float low=dusk();
  float footprint=prints(p);
  float px=clamp(dist*1.44/u[1].w,.0025,.035);
  vec2 e=vec2(px,0);
  float dx=0.,dz=0.;
  // The lobe support is compact. Most rays cannot touch any print.
  for(int i=0;i<int(u[24].x);i++){
    if(away(p,i,px)){i+=7;continue;}
    vec4 f=stamp(i);vec2 d=p-f.xy;
    if(dot(d,d)>sq(1.9*f.z+px) || f.w==0.)continue;
    dx=prints(p+e.xy)-prints(p-e.xy);dz=prints(p+e.yx)-prints(p-e.yx);break;
  }
  vec3 n=normalize(vec3(-dx,2.*px,.15*px-dz));
  // Resolve larger flecks separately from the grains between them.
  // Their phase belongs to the bed in world space, even under water.
  float span=dist*1.44/u[1].w;
  float resolved=1.-smoothstep(.0012,.0048,span);
  float grain=mix(.5,hash(ivec2(floor(p*424.))),resolved);
  float mineral=hash(ivec2(floor(p*vec2(157.,181.))));
  float grit=noise(p*75.);
  float stain=noise(p*4.)*.35+noise(p*19.)*.19+noise(p*.38)*.46;
  if(u[25].z>0.)for(int i=0;i<int(u[24].x);i++){
    if(away(p,i,0.)){i+=7;continue;}
    vec4 f=stamp(i);if(f.w>=0.)continue;
    vec2 d=(p-f.xy)/f.z;
    wet=max(wet,(1.-smoothstep(.33,3.61,dot(d,d)))*smoothstep(.0,.026,-f.w));
  }
  float dry=smoothstep(.003,.22,dh)*(1.-sat(wet)*.7);
  vec3 base=vec3(.563,.374,.20);
  vec3 albedo=base*(.67+.60*stain+(.46*grain+.21*grit-.335)*exp(-.038*dist));
  float pebble=smoothstep(.825,.96,noise(p*vec2(29.,38.)))*smoothstep(.59,.81,grit);
  float shell=smoothstep(.88,1.,mineral)*(1.-smoothstep(.004,.014,span));
  albedo=mix(albedo,vec3(.84,.698,.53),.23*shell*grit);
  albedo*=1.-.62*pebble;
  // Pore reflection belongs to the grain, after its mineral colour.
  float q=submerged?.64:.74*(1.-dry);
  albedo=(1.-q)*albedo/(1.-q*albedo);
  vec3 light=mix(vec3(1.),vec3(1.1,.62,.32),low);
  float lit=daylight()*max(0.,dot(n,sun));
  vec3 col=albedo*(mix(vec3(.055,.088,.183),vec3(.308,.327,.388),twilight())+light*(.99-.43*deck)*lit);
  col*=1.+clamp(footprint*9.,-.59,.095);
  col+=daylight()*smoothstep(.992,1.,grain)*vec3(1.,.81,.59)*.84*(1.-deck)*exp(-.076*dist);
  return col;
}
vec2 microSlope(vec2 p,float dist){
  vec2 x=p*vec2(1.,1.45);
  float a=sin(dot(x,vec2(1.34,2.52))+5.29*time+noise(.54*x)*4.);
  float b=sin(dot(x,vec2(-.60,4.29))+6.52*time+1.6);
  float c=sin(dot(x,vec2(4.74,4.42))+7.97*time+4.*noise(x*.48));
  float h=sin(dot(x,vec2(-7.86,6.14))+9.89*time);
  vec2 ripple=vec2(.61*a-.36*b+.7*c-.64*h,.64*a+.74*b+.48*c+.54*h);
  vec2 fleck=vec2(noise(13.*x+time),noise(17.*x-time))-.5;
  return (ripple*.034+fleck*.083*exp(-.025*dist))*(.74+.27*wind);
}
vec3 coast(vec3 ro,vec3 d,float t,vec2 p,vec4 v,float bh,float wh){
  float low=dusk();

  float depth=max(0.,wh-bh);
  float wet=1.-smoothstep(.0,.18,bh-tide);
  float reach=1.-smoothstep(16.,42.,t);
  vec2 flow=field2(plane2,(p-u[5].xy)*10./grid).xy*reach;
  vec2 foamUV=p-.085*clamp(flow,vec2(-2),vec2(2));
  float churn=fbm(vec3(foamUV*vec2(3.4,4.6),time*.47));
  vec3 atmo=skyBase(vec3(d.x,.008,d.z));
  float strength=exp(-max(.0,t-14.)*.00162);
  if(depth<=0. || v.y<=0.){
    vec3 floorCol=sand(p,t,bh-tide,v.w,false);
    float sheen=sat(wet*.55+v.w*.82);
    vec3 nf=normalize(vec3(.007*(churn-.5),1.,.075));
    float fres=.02+.98*f5(1.-sat(-dot(d,nf)));
    vec3 mirror=reflect(d,nf);
    mirror.y=max(.02,mirror.y);
    vec3 color=mix(floorCol,skyBase(normalize(mirror)),fres*sheen);
    return mix(atmo,color,strength);
  }
  vec2 e=vec2(.071,0);
  vec2 slope=vec2(adjacentHeight(p+e.xy)-adjacentHeight(p-e.xy),
      adjacentHeight(p+e.yx)-adjacentHeight(p-e.yx))/(.142);
  vec2 ripple=microSlope(foamUV,t);
  float splash=0.;
  // The world classifies a touch once. The lattice already carries the
  // slope of a local impact, so only its short foam disc belongs here.
  for(int i=0;i<int(u[25].x);i++){
    vec4 source=rippleAt(i);float age=time-source.z;
    vec2 dir=p-source.xy;
    if((int(u[25].y)&(1<<i))!=0){
      float disc=sat(1.-length(dir)/(.30+.75*age));
      splash+=disc*exp(-2.6*age)*sat(1.-.4*age)*sat(source.w*8.);
      continue;
    }
    float r2=dot(dir,dir)+.0001;
    if(depth<=.02||r2>7.*age*age+.6)continue;
    float r=sqrt(r2),k=2.4525*age*age/r2,kn=k*.2;
    float win=kn*kn*exp(2.-2.*kn)*smoothstep(.35,.9,k);
    float amp=source.w*smoothstep(.02,.45,depth)/(1.+.55*age+.12*age*age);
    float dr=amp*win*(k*sin(k*r)-4.*(1.-kn)*cos(k*r)/r);
    slope+=dir*(dr/r);
    splash+=sat(1.-r/(.30+.75*age))*exp(-1.3*age)*sat(source.w*8.);
  }
  vec3 n=normalize(vec3(-slope.x,1.,-slope.y)+vec3(ripple.x,0,ripple.y)*(.32+.68*smoothstep(.015,.4,depth)));
  vec3 ref=reflect(d,n);
  float eyeCos=sat(-dot(n,d));
  float fr=.0204+.9796*f5(1.-eyeCos);
  vec3 reflected=vec3(ref.x,abs(ref.y),ref.z);
  vec3 reflection=skyBase(reflected);
  if(reflected.y>.065){
    vec2 x=reflected.xz*(2.33/reflected.y)+u[6].xy*.023+time*vec2(.009,.003);
    float m=fbm(vec3(x.x,1.82,x.y)+vec3(17.,1.35,3.6));
    reflection=mix(reflection,mix(vec3(.016,.026,.058),mix(vec3(.75,.85,.95),vec3(.86,.32,.109),low),twilight()),
      .48*smoothstep(.48-.17*deck,.71-.17*deck,m)*smoothstep(.065,.24,reflected.y));
  }
  vec3 deep=mix(vec3(.001,.164,.153),vec3(.001,.024,.068),smoothstep(.54,3.2,depth));
  deep*=.72+.39*noise(p*.38)+.32*noise(.095*p+time*.038);
  deep+=vec3(.0,.084,.068)*sat((wh-tide)*2.);
  deep*=mix(vec3(.07,.115,.30),vec3(1.),twilight());
  vec3 floorRay=refract(d,n,.7502);
  // The bottom sample and its attenuation follow the refracted ray.
  float path=depth/max(.34,-floorRay.y);
  vec2 bottom=p+floorRay.xz*min(3.,path);
  vec3 floorCol=sand(bottom,t,bh-tide,v.w,true);
  vec2 warp=bottom*vec2(6.,9.)+ripple*4.+time*.73;
  float caustic=pow(1.-abs(.5-noise(warp)) * 2.,8.)+.53*pow(1.-abs(.5-noise(warp*.7+2.)) * 2.,12.);
  vec3 trans=exp(-vec3(3.63,1.07,.74)*(path+.47*depth));
  vec3 under=mix(deep,floorCol*vec3(.81,1.02,.87)*(.80+.79*daylight()*caustic),trans);
  vec3 col=mix(under,reflection,min(.87,fr)*(.24+.61*reach));
  vec3 halfV=(sun-d)*inversesqrt(max(1.e-10,dot(sun-d,sun-d)));
  float spec=exp((sat(dot(n,halfV))-1.)/(.0009+u[7].w*.185));
  col+=daylight()*vec3(1.5,1.26,.91)*spec*(1.-deck)*(1.2+3.5*low);
  float edge=(1.-smoothstep(.001,.055,depth))*(.25+.75*churn);
  float crest=smoothstep(.17,.43,length(slope))*smoothstep(.03,.27,depth);
  float foam=sat(v.z*.84+edge*.71+splash+.21*crest);
  // Capillary wavelets narrow with distance to the breaking front.
  vec2 filament=foamUV*vec2(8.,13.)+ripple*4.+churn*2.;
  float cavities=smoothstep(.25,.7,noise(filament+time*.57));
  foam*=.58+.53*cavities;
  float span=t*1.44/(u[1].w*max(.06,-d.y));
  float bubbles=mix(noise(foamUV*79.),.5,smoothstep(.005,.025,span))*.22+
    mix(noise(foamUV*19.+time*.77),.5,smoothstep(.026,.106,span))*.30+churn*.48;
  float lace=smoothstep(.505,.91,foam*.66+bubbles*.73)*sat(foam*3.);
  // Advect both orders of br_foam_lace with the measured current.
  if(foam>.0 && span<.095){
    vec2 wetBed=foamUV+.24*ripple+.087*(vec2(churn,cavities)-.5);
    float net=cellWall(wetBed*vec2(2.1,2.9));
    float w=.018+.31*foam*foam;
    float wall=1.-smoothstep(.52*w,w+.014+2.2*span,net);
    if(span<.027){
      float fine=cellWall(wetBed*vec2(7.1,8.7)+vec2(17.,.9));
      float small=1.-smoothstep(.016,.037+.12*foam+6.*span,fine);
      wall+=(1.-wall)*small*(1.-smoothstep(.007,.027,span));
    }
    lace=mix(lace,sat(lace*(.62+.56*wall)+wall*foam*(.44+.21*cavities)),(1.-smoothstep(.042,.095,span))*smoothstep(0.,.045,foam));
  }
  // A distant pixel covers a patch of foam. Keep its mean coverage.
  lace=mix(lace,sat(foam)*(.52+.5*churn),smoothstep(.026,.12,span));
  vec3 froth=mix(vec3(.21,.35,.46),vec3(1.08,1.105,1.16),bubbles+.23*dot(n,sun));
  // Foam in shadow transmits a little of the underlying water.
  froth*=mix(vec3(1.),vec3(1.,.792,.625),low*(1.-deck));
  froth*=mix(vec3(.08,.18,.34),vec3(1.),twilight());
  col=mix(col,froth,lace*(.76+.22*sat(bubbles+.21)));
  // A rough glint path follows the sun, from the distant sea to wet sand.
  float glint=pow(sat(dot(normalize(reflected.xz),normalize(sun.xz))),115.);
  float scint=pow(sat(1.-abs(reflected.y-sun.y)*2.6),5.);
  col+=daylight()*vec3(1.,.423,.08)*glint*(.09+scint*1.7)*low*(1.-deck)*(1.-lace);
  col+=vec3(.18,.69,.71)*max(0.,splash)*(.35+churn);
  col*=mix(vec3(1.),vec3(.99,.653,.54),low*.6*twilight());
  col=mix(col,vec3(dot(col,vec3(.28,.57,.15)))*vec3(.82,.985,1.14),deck*.61);
  return mix(atmo,col,strength);
}

// Map the neutral axis and colour together. Limit chroma along its own
// direction, so a bright source does not clip one primary before the rest.
vec3 encodePlate(vec3 L){
  L=max(vec3(0.),L);
  float Y=dot(L,vec3(.2126,.7152,.0722));
  vec4 x=vec4(L,Y);
  vec4 y=(x*(1.72*x+.065))/(x*(1.75*x+.56)+.176);
  vec3 delta=L-Y;
  float top=max(delta.r,max(delta.g,delta.b));
  float scale=min(y.w/max(Y,1.e-7),(1.-y.w)/max(top,1.e-7));
  vec3 c=mix(y.rgb,y.w+scale*delta,.60);
  vec3 code=mix(12.92*c,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c));
  // Stable rounding in display space. No time or scene state enters here.
  float q=fract(52.982*fract(dot((gl_FragCoord.xy+pixelOrigin),vec2(.06711056,.00583715))));
  return code+(q-.5)/255.;
}
float ss_sculpt(vec3 ro,vec3 rd,float hit);
void main(){
  sandWord=uvec2(0);
  bool probe=touchRay.x>0.;
  vec2 at=probe?touchRay:(gl_FragCoord.xy+pixelOrigin);
  vec2 ndc=(at*2.-vec2(u[0].w,u[1].w))/u[1].w;
  vec3 ro=u[0].xyz,rd=normalize(u[1].xyz+.72*(ndc.x*u[2].xyz+ndc.y*u[3].xyz));
  vec3 outC;
  if(rd.y>=0.){
    if(probe){pixel=vec4(0.);return;}
    outC=sky(rd);
  }
  else{
    float t=clamp((ro.y-tide)/max(.001,-rd.y),.05,2100.);
    float tb=(ro.y+ro.z*.075)/max(.001,-rd.y-.075*rd.z);
    t=min(t,tb);
    vec2 p;vec4 lat;float bh,wh;
    // A steep front can throw a fixed-point update all the way through
    // the crest and back. Keep the two sides of the ray crossing.
    vec2 clear=vec2(.0,0.),below=vec2(0.),prev=vec2(t,0.);
    for(int i=0;i<8;i++){
      p=ro.xz+rd.xz*t;
      float raw=bed(p);bh=raw;
      if(t<22.)bh+=prints(p);
      lat=contact(p,bh);wh=water(p,lat,bh);
      float rem=ro.y+rd.y*t-max(wh,bh);
      if(i==7||abs(rem)<max(2.e-6,.018*t/u[1].w))break;
      if(rem>0.)clear=vec2(t,rem);
      else below=vec2(t,rem);
      if(clear.y>0. && below.y<0.){
        float f=clear.y/(clear.y-below.y);
        t=mix(clear.x,below.x,clamp(f,.035,.965));
      }else{
        // With only one side known, estimate the local rate of
        // approach along the ray. Limit extrapolation near a tangent.
        float closing=max(.055,-rd.y-(bh>=wh?.075*rd.z:0.));
        float span=t-prev.x;
        if(abs(span)>1.e-6){
          float local=(prev.y-rem)/span;
          if(local>0.)closing=clamp(local,.43*closing,3.4*closing);
        }
        prev=vec2(t,rem);
        t=clamp(t+rem/closing,.02,2100.);
      }
    }
    if(u[25].w>0.){
      uvec2 ray=(reuseSand&&!probe)?texelFetch(sandRay,ivec2(gl_FragCoord.xy),0).xy:uvec2(0);
      uint incoming=floatBitsToUint(t);
      bool complete=(ray.x & 0x80000000u)!=0u;
      bool reuse=complete ? incoming>=(ray.x & 0x7fffffffu) : ray.x==incoming;
      float front;
      if(reuseSand&&!probe&&t>0.&&reuse&&(!ebb||ray.y==0x80000000u)){
        front=(ray.y&0x7fffffffu)==0u?t:uintBitsToFloat(ray.y);
      }else{
        dryRay=true;
        front=ss_sculpt(ro,rd,t);
        // A fully traversed chord has the same ordered samples for
        // every incoming wave beyond its far end. Preserve the exact
        // incoming word instead if the wave shortened a chord.
        uint bound=t>0. && chordEnd<=t?floatBitsToUint(chordEnd)|0x80000000u:incoming;
        // A negative zero denotes a miss decided entirely by upper
        // bounds. With unchanged support those bounds can only fall
        // as the tide wears down the mound. A sampled miss needs a
        // new query because each signed disk also carries a trough.
        uint absent=sampled?0u:0x80000000u;
        sandWord=uvec2(dryRay&&t>0.?bound:0xffffffffu,sandHit?floatBitsToUint(front):absent);
      }
      if(front<t){
        vec2 atFront=ro.xz+rd.xz*front;
        float h=bed(atFront)+prints(atFront);
        vec4 local=contact(atFront,h);
        float sea=water(atFront,local,h);
        if(sea<=h){p=atFront;lat=local;bh=h;wh=sea;t=front;}
      }
    }
    if(probe){
      // Four RGBA8 texels carry x, y, z and kind losslessly, even on
      // devices without renderable floating-point colour buffers.
      vec4 hit=vec4(p.x,ro.y+rd.y*t,p.y,wh>bh && lat.y>0.?2.:1.);
      uint bits=floatBitsToUint(hit[int(gl_FragCoord.x)]);
      pixel=vec4((uvec4(bits)>>uvec4(0,8,16,24))&255u)/255.;
      return;
    }
    outC=coast(ro,rd,t,p,lat,bh,wh);
    if(rd.y>-.009)outC=mix(outC,skyBase(rd),smoothstep(-.009,.0,rd.y));
  }
  pixel=vec4(encodePlate(outC*1.03),1.);
}
