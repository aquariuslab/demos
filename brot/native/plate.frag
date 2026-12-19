#version 300 es
precision highp float;
precision highp int;
uniform vec4 u[32];
uniform highp vec2 pixelOrigin;
uniform highp uvec3 materialKey;
uniform highp sampler2D plane0;
out vec4 pixel;
vec2 cmul(vec2 a,vec2 b){return vec2(a.x*b.x-a.y*b.y,a.x*b.y+a.y*b.x);}
vec2 sgn1(vec2 z){return vec2(z.x>=0.?1.:-1.,z.y>=0.?1.:-1.);}
vec2 shipFoldDeriv(vec2 z){
  float eps=max(1.e-30,.0144*dot(z,z));
  return z/sqrt(z*z+vec2(eps));
}
int addressOf(int i){
  int cut=int(u[23].z);
  if(cut>9 && i>=9)return i<cut?7+((i-7)&1):i-cut+9;
  return i;
}
vec2 orbit(int i){i=addressOf(i);return texelFetch(plane0,ivec2(i&255,i>>8),0).rg;}
// Two-float complex arithmetic. The native reference and every polynomial
// coefficient arrive as a high word and its residual. Never reconstruct
// an absolute deep centre in fragment precision.
// Force a binary32 rounding boundary for the error-free transforms.
// u[30].x is zero. Without the bitcast barrier, fast-math drivers may
// reassociate (x+y)-x into y, losing the entire carried residual.
vec2 fp(vec2 x){return uintBitsToFloat(floatBitsToUint(x)^uvec2(uint(u[30].x)));}
vec4 fp4(vec4 x){return uintBitsToFloat(floatBitsToUint(x)^uvec4(uint(u[30].x)));}
vec4 add2(vec4 x,vec4 y){
  vec2 s=fp(x.xy+y.xy),v=fp(s-x.xy);
  vec2 e=fp(x.xy-fp(s-v))+fp(y.xy-v)+x.zw+y.zw;
  vec2 z=fp(s+e);return vec4(z,fp(s-z)+e);
}
vec4 mul2(vec4 x,vec4 y){
  vec4 a=x.xyxy,b=vec4(y.x,-y.y,y.y,y.x),p=fp4(a*b);
  vec4 h=uintBitsToFloat((floatBitsToUint(a)+uvec4(2048u))&uvec4(0xfffff000u));
  vec4 k=uintBitsToFloat((floatBitsToUint(b)+uvec4(2048u))&uvec4(0xfffff000u));
  vec4 l=fp4(a-h),m=fp4(b-k);
  vec4 e=fp4(fp4(fp4(h*k-p)+l*k)+h*m)+l*m+x.zwzw*b+a*vec4(y.z,-y.w,y.w,y.z);
  return add2(vec4(p.xz,e.xz),vec4(p.yw,e.yw));
}
vec4 referenceAt(int j){j=addressOf(j);return texelFetch(plane0,ivec2(j&255,j>>8),0);}
// Address the inverse images of points in the log-potential plane. A cell
// has one persistent, stratified sample. The sample lives in orbit space,
// so a camera move reveals the same light at a new scale.
vec3 star(vec2 chart,vec2 span,float order,float width){
  vec2 cell=floor(chart);
  uvec3 seed=uvec3(ivec3(cell,order));
  if(u[29].x>0.)seed.z+=uint(u[28].x)+(uint(u[28].y)<<16u);
  uvec3 h=seed^materialKey;
  h=((h>>16u)^h)*uvec3(2246822519u,3266489917u,668265263u);
  h=(h^h.yzx^h.zxy)*uvec3(3266489917u,2246822519u,668265263u);
  h=((h>>15u)^h)*uvec3(668265263u,2246822519u,3266489917u);
  vec3 samplePoint=vec3(h>>8u)*(1./16777216.);
  float power=samplePoint.z*samplePoint.z;
  power*=power;power*=power;
  // Project a finite stellar footprint. The old 1-cell evaluator cut
  // through the centre of a glow at the edge of the chart. Leave a
  // complete kernel around each source and taper light outside its halo.
  vec2 pos=fract(chart);
  vec2 inset=clamp(.88*width/span,vec2(.055),vec2(.29));
  vec2 delta=(pos-mix(inset,1.-inset,samplePoint.xy))*span;
  float d2=dot(delta,delta)/(width*width*(.35+1.3*power));
  vec2 edge=min(pos,1.-pos)*span;
  float coverage=smoothstep(0.,.84*width,min(edge.x,edge.y));
  float glow=(exp2(-1.60*d2)+.045*exp2(-.16*d2))*coverage;
  float value=(.08+1.7*power)*glow;
  return mix(vec3(.075,.28,1.04),mix(vec3(.36,.66,1.),vec3(1.35,.89,.56),samplePoint.x),power)*value;
}
// log of the escape radius grows by the degree each step.
float order(float l){
  return u[0].x==6.?log(l)/log(u[3].x):log2(l);
}
vec3 lightCloud(vec2 z,float n,float lm,float d,float w,vec2 normal){
  float a=atan(z.y,z.x)/6.28318530718+.5;
  float r=order(lm);
  float s=max(.01,d/.94);
  vec2 spacing=s*vec2(u[0].x==6.?log(u[3].x):.69314718,6.2831853/lm);
  vec2 c=vec2(r,a);
  float slope=dot(normal,vec2(.588,.809));
  float shine=.5+.5*cos(1.274*(n-r)+.7*normal.y+(u[29].x>0.?u[28].z:0.));
  float heat=.5+.5*cos(2.511*(n-r)+.46*slope+(u[29].x>0.?u[28].w:0.));
  float gas=1./(1.+.065*d+.0035*d*d);
  vec3 cloud=mix(vec3(.003,.015,.074),vec3(.046,.18,.67),shine);
  vec3 haze=mix(vec3(.025,.115,.55),vec3(.34,.61,1.08),heat*heat);
  vec3 core=mix(vec3(.36,.68,1.36),vec3(1.68,1.24,1.02),shine*shine);
  vec3 light=cloud*gas*(.36+.27*slope+.16*heat);
  light+=haze*(.52+.39*slope)/(1.+.087*d*d);
  light+=core*(.45+.33*w)/(1.+4.*d*d);
  // Orbit order advances when |z| reaches 1e6. The same quadratic
  // potential continues across this seam. Fade only the finite sources
  // on its two sides. Keep the analytic surface continuous.
  float ring=fract(order(lm/(u[0].x==6.?9.21034037:13.81551056)));
  float seam=smoothstep(0.,.067,min(ring,1.-ring));
  vec2 chart=vec2(c.x,c.y+.138*r+.097*sin(6.2831853*c.y));
  float k=smoothstep(7.,28.,d);
  if(k>0.)light+=star(chart*vec2(4.,3.),spacing/vec2(4.,3.),n,1.26)*k*.95*seam;
  float f=smoothstep(20.,85.,d);
  if(f>0.)light+=star(vec2(c.x,c.y-.09*r)*vec2(13.,11.),spacing/vec2(13.,11.),n+241.,.90)*f*.48*seam;
  float l=smoothstep(3.,14.,d)*(1.-smoothstep(55.,215.,d));
  if(l>0.)light+=star(c*vec2(2.,1.),spacing/vec2(2.,1.),n+113.,1.04)*l*seam;
  return light;
}
vec3 silver(vec2 z,vec2 deriv,float n,float log2Gain){
  float lm=log(max(1.00001,length(z)));
  float dm=max(abs(deriv.x),abs(deriv.y));
  vec2 dnorm=dm>0.?deriv/dm:vec2(0.);
  float dlen=dm>0.?length(dnorm)*exp2(clamp(log2(dm)+log2Gain,-106.,106.)):0.;
  float d=.94*lm*length(z)/max(1.e-32,dlen);
  float nu=n+1.-order(lm);
  float w=exp(-max(0.,nu-u[4].x)/u[4].y);
  float edge=1./(1.+pow(d*(u[0].x==3.?3.:2.),2.4));
  float energy=u[3].y;
  float glow=1./(1.+d*.31+.004*d*d);
  vec2 normal=dm>0.?normalize(cmul(z,vec2(dnorm.x,-dnorm.y))):vec2(1.,0.);
  // A derivative gives the outward normal to an equipotential even
  // when the centre itself is below the fragment precision.
  float phase=u[3].z;
  vec2 key=vec2(cos(2.16+phase),sin(2.16+phase));
  float facing=dot(normal,key);
  float ridge=max(0.,facing+.18);
  float contour=.5+.5*cos(6.2831853*nu);
  float ink=(.30+.70*w)*edge;
  vec3 rgb=vec3(.85,.925,1.)*ink;
  float scatter=(.035+.13*ridge)*glow*(.46+.54*w);
  rgb+=vec3(.34,.55,.90)*scatter;
  if(u[0].y==1.){
    rgb=vec3(1.2,.57,.155)*ink+vec3(.032,.19,.66)*(.24+.16*ridge)*glow;
    rgb+=vec3(1.,.38,.06)*scatter*contour;
  }
  if(u[0].y==2.){
    vec3 hot=mix(vec3(1.,.14,.025),vec3(.99,.96,.88),vec3(w,pow(w,.84),w*w));
    rgb=hot*ink+mix(vec3(.075,.095,.36),vec3(.76,.135,.04),w)*glow*(.23+.20*ridge);
  }
  if(u[0].y==3.)rgb=vec3(.7,.86,1.)*(ink*.75+ridge*exp(-.22*d)*.92+glow*.05);
  // A polished, ridged surface over the continuous escape potential.
  // The distance estimate is in device pixels. Fade the orders as they
  // approach the sampling frequency, including during the fast pass.
  float light2=pow(clamp(.5+.5*facing,0.,1.),3.);
  if(u[0].y==1. || u[0].y==0.){
    float t=1.04719755*nu+.37*phase;
    float fringe=.5+.5*cos(t);
    float fine=smoothstep(2.,16.,d);
    float ridgePhase=3.*t+.28*sin(2.*t);
    float flute=cos(ridgePhase)*fine;
    float side=dot(normal,vec2(-key.y,key.x));
    float light=.5+.5*facing;
    float shear=.5+.5*side;
    float rise=(.57+.43*flute)*(.35+.65*light);
    float sky=.5+.5*cos(.52*t+1.2*side);
    vec3 enamel=mix(vec3(.0011,.0048,.016),vec3(.003,.063,.121),sky*sky);
    vec3 steel=mix(vec3(.008,.035,.132),vec3(.088,.562,.565),shear);
    vec3 brass=mix(vec3(.32,.049,.005),vec3(1.71,.642,.12),light);
    vec3 metal=u[0].y==1.?brass:mix(steel,vec3(1.1,1.3,1.5),light);
    float rim=pow(.5+.5*cos(ridgePhase-.6),12.)*fine;
    float spec=pow(max(0.,.84*facing+.54*side),14.);
    float second=pow(max(0.,-.93*facing+.36*side),8.);
    float relief=rise*rise;
    float shallow=1./(1.+.033*d);
    vec3 field=enamel*(.24+.76*rise);
    field+=steel*(.012+.14*relief+.075*second)*(.28+.72*fringe);
    field+=metal*(.065*relief+.63*spec)*rim*(.32+.68*shallow);
    field+=vec3(.28,.52,.72)*second*(.028+.08*rim);
    float wire=exp(-.16*d);
    float hot=(.55+.45*w)*(.73+.27*light);
    vec3 core=metal*(.47*glow+wire*hot)+vec3(1.,.925,.76)*edge*1.1;
    core+=metal*shallow*shallow*(.025+.33*spec)*hot;
    // Resolve the next orders of the continuous potential only while
    // their projected wavelengths span several display pixels.
    float etch=smoothstep(8.,34.,d);
    float facet=cos(2.*ridgePhase+.58*side);
    float cut=pow(max(0.,facet),12.)*etch;
    field+=steel*cut*(.018+.14*spec)*(.32+.68*shear);
    field+=metal*(.045+.055*side)*rim*rim*shallow;
    rgb=field+core;
    if(u[0].y==1.){
      // The same orbit gives both the resolved particle population and
      // the continuous highlight. Express its width in physical pixels.
      float nearField=1./(1.+.00093*d*d);
      float roll=.33+.67*nearField;
      vec3 starlight=lightCloud(z,n,lm,d,w,normal);
      vec3 crystal=field*vec3(.64,.80,1.12)*roll;
      vec3 lamp=mix(vec3(.20,.53,1.24),vec3(1.26,.66,.24),
                     smoothstep(.21,.97,light)*(.43+.57*fringe));
      float thread=1./(1.+3.24*d*d);
      crystal+=lamp*(.54*glow+.56*wire)*hot+vec3(1.19,1.21,1.32)*thread;
      crystal+=lamp*shallow*shallow*(.03+.48*spec)*hot;
      rgb=crystal+starlight*vec3(1.03,.92,.76);
      if(u[0].x!=0.){
        // Narrow clusters carry the angular information of an entire
        // neighbourhood. Retain the escape phase between the fine lines.
        float ridgeLight=.5+.5*cos(1.345*nu+.63*side+(u[29].x>0.?u[25].x:0.));
        float prism=.5+.5*cos(.46*nu+1.3*facing+(u[29].x>0.?u[25].y:0.));
        float depth=1./(1.+d*2.);
        vec3 tint=mix(vec3(.17,.41,1.),vec3(1.,.48,.21),prism*prism);
        vec3 veil=vec3(.06,.13,.32)+tint*(.15+.73*pow(ridgeLight,3.));
        rgb*=mix(vec3(.78),veil,depth);
      }
    }
  }else rgb*=.63+.84*light2+.25*pow(max(0.,1.-abs(facing-.61)*1.35),6.);
  vec3 radiance=max(vec3(0.),rgb)*energy*1.64;
  vec3 c=radiance*(1.+.55*radiance)/(1.+radiance*(1.+.55*radiance));
  vec3 code=mix(12.92*c,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c));
  float q=fract(52.982*fract(dot(fp(gl_FragCoord.xy+pixelOrigin),vec2(.06711056,.00583715))));
  return code+(q-.5)/255.;
}
// abs(a+d)-abs(a) with no subtraction of two rounded absolute positions.
// The perturbation is a mantissa in the current local power-of-two chart.
float foldChange(float a,float d,float scale){
  if(a==0.)return abs(d);
  float h=a<0.?-d:d;
  if(scale<=0. || abs(a)+h*scale>=0.)return h;
  return -h-2.*abs(a)/scale;
}
vec2 reciprocal(vec2 a){
  float m=max(abs(a.x),abs(a.y));
  vec2 v=a/max(1.e-19,m);
  return vec2(v.x,-v.y)/max(1.e-30,m*dot(v,v));
}
// Newton's degree d map is ((d-1)z + z^(1-d))/d on the sphere. The shared
// steps keep the divided difference in its local exponent. Each
// address also carries its own derivative and its sector history, and
// stops on the first sample inside a root's lobe |z^d-1| < 1/16, where
// the potential is a series. Nova translates on every iteration and is
// read from the multiplier of the cycle its critical orbit settles on.
int nwSector(vec2 z,bool five){
  if(!five)return (z.x>0. && abs(z.y)<1.7320508*z.x)?0:(z.y>0.?1:2);
  float y=abs(z.y);
  int s=(z.x>0. && y<.7265425*z.x)?0:((.309017*y+.9510565*z.x>0.)?1:2);
  return (z.y<0. && s>0)?5-s:s;
}
// z^(d-1)
vec2 nwPow(vec2 z,bool five){
  vec2 p=cmul(z,z);
  return five?cmul(p,p):p;
}
vec2 nwStep(vec2 z,float degree,vec2 c){
  vec2 r=reciprocal(cmul(z,z));
  if(degree>4.)r=cmul(r,r);
  return z+((r-z)/degree+c);
}
// N'(z) = (d-1)/d (1 - z^-d), as a mantissa and a binary exponent.
vec2 nwSlope(vec2 z,float degree,out float e){
  vec2 q=reciprocal(z);
  float m=max(abs(q.x),abs(q.y)),k=(degree-1.)/degree;
  e=0.;
  if(m<8.)return k*(vec2(1.,0.)-cmul(nwPow(q,degree>4.),q));
  float e1=floor(log2(m));
  vec2 s=q*exp2(-e1);
  vec2 p=cmul(nwPow(s,degree>4.),s);
  float g=degree*e1;
  if(g>24.){e=g;return -k*p;}
  return k*(vec2(1.,0.)-p*exp2(g));
}
// One light for every component. d is the distance to the set in device
// pixels, turn the base-two logarithm of the component potential, wave
// the length of one ring in device pixels.
vec3 nwLight(float d,float turn,float wave,vec2 normal,float angle,float reach){
  float side=max(1.,min(u[0].z,u[0].w));
  float line=1./(1.+pow(2.*d,2.4));
  float halo=pow(1./(1.+d/(.012*side)),1.3);
  float ring=cos(6.2831853*turn)*smoothstep(2.5,9.,wave);
  float relief=.5+.5*dot(normal,vec2(.52,.854166));
  float hot=.5+.5*cos(angle-.6);
  vec3 cold=vec3(.038,.24,.76),warm=vec3(.93,.47,.14);
  if(u[0].y==0.)warm=vec3(.22,.68,.75);
  if(u[0].y==2.){cold=vec3(.19,.035,.2);warm=vec3(.97,.24,.038);}
  vec3 lamp=mix(cold,warm,hot*hot);
  if(u[0].y==3.)lamp=vec3(.54,.69,.86);
  float body=.008+.52*halo*(.62+.38*relief)*(1.+.3*ring);
  // Resolve the change of one pixel along the critical trajectory
  // before display transfer. Keep the root colours at the quiet limit.
  float scale=log2(1.+reach),scatter=scale/(scale+5.);
  float silver=reach>0.?.08+.43*scatter:.48;
  float luminous=reach>0.?.22+2.35*scatter*scatter:1.9;
  vec3 flux=lamp*body+mix(lamp,vec3(.94,.97,1.),silver)*luminous*line;
  vec3 light=1.-exp(-u[3].y*flux);
  vec3 code=mix(light*12.92,1.055*pow(light,vec3(1./2.4))-.055,step(vec3(.0031308),light));
  float q=fract(52.982*fract(dot(fp(gl_FragCoord.xy+pixelOrigin),vec2(.06711056,.00583715))));
  return code+(q-.5)/255.;
}
vec3 basins(vec2 pos,vec2 point,int limit){
  float degree=u[3].x;
  bool five=degree>4.;
  bool nova=u[29].y>0.;
  int last=int(u[4].w)-1;
  float base=u[23].x,expnt=base;
  vec2 delta=nova?vec2(0.):pos*u[3].w;
  vec2 z=nova?vec2(1.,0.):point;
  vec2 c=nova?point:vec2(0.);
  // The pixel step is a mantissa and a binary exponent when a reference
  // is bound, and the plain step otherwise. w 2^wexp is the derivative
  // of this address per device pixel.
  bool bound=u[4].w>.5;
  float stepM=bound?u[3].w:u[4].z,stepE=bound?base:0.;
  vec2 w=vec2(nova?0.:stepM,0.);
  float reach=0.;
  float wexp=stepE;
  float kap=five?.4:.33333333;
  vec3 ser=five?vec3(-.6,.41,-.2964):vec3(-.55555556,.36419753,-.25857339);
  float lam=five?.22314355:.40546511;
  float farR=five?32.:256.;
  float kickR=five?.25:.03125;
  float skip=0.,start=0.;
  int sector=-1;
  float d=0.,turn=0.,wave=0.,angle=2.1707963;
  vec2 normal=vec2(0.);
  bool arrived=false;
  // Brent's checkpoint on the critical orbit of nova.
  vec2 mark=vec2(1.,0.);
  int markAt=0,markNext=1,period=0;
  for(int i=0;i<limit;i++){
    bool onRef=i<=last,riding=false;
    vec2 a=vec2(0.);
    if(onRef){
      a=orbit(i);
      z=a+delta*exp2(expnt);
      riding=i<last && dot(a,a)>1.e-14 && dot(z,z)>1.e-14;
      if(!riding)last=-1;
    }
    // A reference sample at the pole leaves the address in its chart.
    vec2 zm=z;
    float ze=0.;
    if(!nova && onRef && dot(a,a)==0.){zm=delta;ze=expnt;}
    float mm=max(abs(zm.x),abs(zm.y));
    if(mm==0.)break;
    int sec=nwSector(zm,five);
    if(sec!=sector){sector=sec;start=float(i)+skip;}
    // An address keeps its identity in z only while its difference is
    // not far below the reference. Otherwise it stays on the shared step.
    bool loose=!riding || max(abs(delta.x),abs(delta.y))*exp2(expnt)*1024.>=max(abs(a.x),abs(a.y));
    if(!nova && loose && mm*exp2(ze)<kickR){
      // N(z) = z^(1-d)(1+(d-1)z^d)/d and the return from infinity
      // z((d-1)/d)^jump, in logarithms. No power of z is formed.
      vec2 un=zm/mm;
      float ul=length(un);
      un/=ul;
      float lm=log(mm*ul);
      float L=lm+ze*.69314718;
      vec2 pw=nwPow(un,five);
      vec2 pd=cmul(pw,un);
      float zd=exp(degree*L);
      vec2 f1=vec2(1.,0.)+(degree-1.)*zd*pd;
      float fl=length(f1);
      float small=-(degree-1.)*lm-log(degree)+log(fl);
      float ne=-(degree-1.)*ze;
      float jump=max(0.,floor((small+ne*.69314718-log(farR))/lam));
      // ne log 2 - jump log(d/(d-1)), both leading products exact in binary32.
      float lamHi=five?.22314453125:.4052734375;
      float lamLo=five?-9.7993579e-7:1.9167061e-4;
      float big=(ne*.693115234375-jump*lamHi)+(ne*3.1946185e-5-jump*lamLo);
      float mag=exp(small+big);
      vec2 dir=cmul(vec2(pw.x,-pw.y),f1)/fl;
      // N'(z) = -(d-1)/d conj(u^d)(1-z^d)|z|^-d, times ((d-1)/d)^jump.
      vec2 sl=-(degree-1.)/degree*cmul(vec2(pd.x,-pd.y),vec2(1.,0.)-zd*pd);
      float nw=-degree*ze;
      float lw=-degree*lm+((nw*.693115234375-jump*lamHi)+(nw*3.1946185e-5-jump*lamLo));
      float ew=floor(lw*1.442695);
      w=cmul(w,sl)*exp(lw-ew*.69314718);
      wexp+=ew;
      z=dir*mag;
      sec=nwSector(dir,five);
      if(sec!=sector){sector=sec;start=float(i)+skip+1.;}
      skip+=jump;
      last=-1;
      continue;
    }
    // Far from the origin the map is a scaling to working precision.
    if(!nova && !riding && mm>farR){
      float len=mm*length(z/mm);
      float jump=floor(log(len/farR)/lam);
      if(jump>=1.){
        float f=exp(-jump*lam);
        z*=f;w*=f;skip+=jump;
      }
    }
    float m2=dot(z,z);
    if(!nova && m2>.25 && m2<4.){
      vec2 pw=nwPow(z,five);
      vec2 F=cmul(pw,z)-vec2(1.,0.);
      float F2=dot(F,F);
      if(F2<.00390625){
        // b = kap F (1 + a1 F + a2 F^2 + a3 F^3), G = -log|b|.
        vec2 B=vec2(1.,0.)+cmul(F,vec2(ser.x,0.)+cmul(F,vec2(ser.y,0.)+ser.z*F));
        vec2 Bp=vec2(ser.x,0.)+cmul(F,vec2(2.*ser.y,0.)+3.*ser.z*F);
        float G=-log(kap)-.5*log(max(F2,1.e-30))-.5*log(dot(B,B));
        vec2 g=degree*cmul(reciprocal(F)+cmul(Bp,reciprocal(B)),cmul(pw,w));
        float gl=length(g);
        float gm=gl*exp2(wexp);
        float gam=G*exp2(-(float(i)+skip-start));
        float sc=gam<.001?1.+gam*gam/6.:(exp(gam)-exp(-gam))/(2.*gam);
        d=min(1.e9,sc*G/max(gm,1.e-30));
        wave=min(1.e9,.69314718*G/max(gm,1.e-30));
        turn=log2(G);
        if(gl>0.)normal=vec2(-g.x,g.y)/gl;
        angle=6.2831853*float(sector)/degree+u[3].z;
        arrived=true;
        break;
      }
    }
    if(nova){
      // A change in the critical trajectory can precede a change in
      // the attracting cycle. Measure its angular footprint per pixel.
      if(m2<1.e-15){reach=1.e9;break;}
      reach=max(reach,length(w)/(1.+m2)*exp2(min(80.,wexp)));
      vec2 gap=z-mark;
      if(i>0 && dot(gap,gap)<1.e-6*max(1.,m2)){period=i-markAt;break;}
      if(i==markNext){mark=z;markAt=i;markNext*=2;}
    }
    if(!nova || reach<1.e9){
      float e;
      w=cmul(w,nwSlope(z,degree,e));
      wexp+=e;
      if(nova)w.x+=stepM*exp2(stepE-wexp);
      float mw=max(abs(w.x),abs(w.y));
      if(mw>1048576. || (mw>0. && mw<9.5367432e-7)){
        float f=floor(log2(mw));
        w*=exp2(-f);wexp+=f;
      }
    }
    if(riding){
      vec2 r=reciprocal(cmul(a,a)),s=reciprocal(cmul(z,z));
      vec2 u2=cmul(r,s);
      if(degree>4.)u2=cmul(u2,r+s);
      vec2 f=(vec2(degree-1.,0.)-cmul(a+z,u2))/degree;
      delta=cmul(f,delta)+(nova?pos*u[3].w*exp2(base-expnt):vec2(0.));
      float mag=max(abs(delta.x),abs(delta.y));
      if(mag>0. && (mag>64. || mag<.015625) && expnt<0.){
        float inc=min(-expnt,floor(log2(mag)));
        delta*=exp2(-inc);expnt+=inc;
      }
      if(max(abs(delta.x),abs(delta.y))*exp2(expnt)<.01)continue;
      z=orbit(i+1)+delta*exp2(expnt);
      last=-1;continue;
    }
    z=nwStep(z,degree,c);
  }
  if(nova && period>0){
    // Newton's method on the return map lands on the cycle at any
    // multiplier, so a slow orbit near the edge of a component costs
    // four passes over the cycle.
    vec2 M=vec2(1.,0.);
    float Me=0.;
    for(int r=0;r<4;r++){
      vec2 y=z;
      M=vec2(1.,0.);Me=0.;
      for(int j=0;j<period;j++){
        float e;
        M=cmul(M,nwSlope(y,degree,e));
        Me+=e;
        y=nwStep(y,degree,c);
      }
      z-=cmul(y-z,reciprocal(M*exp2(Me)-vec2(1.,0.)));
    }
    // The multiplier M, the sum B with zeta_p = M zeta_0 + step B, the mean.
    vec2 y=z,B=vec2(0.),S=vec2(0.);
    M=vec2(1.,0.);Me=0.;
    for(int j=0;j<period;j++){
      float e;
      vec2 n1=nwSlope(y,degree,e);
      B=cmul(n1,B)*exp2(e)+vec2(1.,0.);
      M=cmul(M,n1);
      Me+=e;
      S+=y;
      y=nwStep(y,degree,c);
      vec2 closeOrbit=y-z;
      if(j+1<period && period%(j+1)==0 && dot(closeOrbit,closeOrbit)<1.e-11*max(1.,dot(z,z)))period=j+1;
    }
    M*=exp2(Me);
    float mu2=dot(M,M);
    vec2 miss=y-z;
    if(mu2<1. && dot(miss,miss)<1.e-8*max(1.,dot(z,z))){
      // The cycle moves with c: zeta_0 = step B/(1-M). The multiplier
      // moves by the product rule, D = sum N''(z_j) zeta_j prod N'.
      float stepPx=stepM*exp2(stepE);
      vec2 zeta=stepPx*cmul(B,reciprocal(vec2(1.,0.)-M));
      vec2 D=vec2(0.),P=vec2(1.,0.);
      y=z;
      for(int j=0;j<period;j++){
        float e;
        vec2 n1=nwSlope(y,degree,e);
        n1*=exp2(e);
        vec2 q=reciprocal(y);
        vec2 q2=cmul(q,q);
        vec2 n2=(degree-1.)*cmul(cmul(q2,q2),five?q2:vec2(1.,0.));
        D=cmul(D,n1)+cmul(P,cmul(n2,zeta));
        P=cmul(P,n1);
        zeta=cmul(n1,zeta)+vec2(stepPx,0.);
        y=nwStep(y,degree,c);
      }
      float gam=-.5*log(max(mu2,1.e-30));
      float dm=length(D);
      d=min(1.e9,(1.-mu2)/max(2.*dm,1.e-30));
      wave=min(1.e9,sqrt(mu2)*gam*.69314718/max(dm,1.e-30));
      turn=log2(max(gam,1.e-30));
      vec2 up=cmul(vec2(D.x,-D.y),M);
      float ul=length(up);
      if(ul>0.)normal=-up/ul;
      angle=atan(S.y,S.x)+u[3].z+.9*log2(float(period));
      arrived=true;
    }
  }
  if(!arrived){d=0.;turn=0.;wave=0.;normal=vec2(0.);angle=2.1707963;}
  if(nova && reach>0.)d=min(arrived?d:1.e9,.45/reach);
  return nwLight(d,turn,wave,normal,angle,reach);
}

// A folded tangent near a filament can amplify both float limbs past
// the last reliable escape. Re-evaluate only that address with seven
// fractional digits of radix 8192, normalized in blocks of thirteen bits.
struct Ship {ivec4 a;ivec4 b;};
Ship shipRead(int j){return Ship(ivec4(u[j]),ivec4(u[j+1]));}
Ship shipCarry(ivec4 a,ivec4 b){
  for(int t=0;t<2;t++){
    ivec4 u0=(a+4096)>>13,v=(b+4096)>>13;
    a+=ivec4(u0.yzw,v.x)-ivec4(0,u0.yzw)*8192;
    b+=ivec4(v.yzw,0)-v*8192;
  }
  return Ship(a,b);
}
Ship shipAdd(Ship x,Ship y){return shipCarry(x.a+y.a,x.b+y.b);}
Ship shipSum(Ship x,Ship y){return Ship(x.a+y.a,x.b+y.b);}
Ship shipSub(Ship x,Ship y){return Ship(x.a-y.a,x.b-y.b);}
Ship shipSign(Ship x,int h){return Ship(h*x.a,h*x.b);}
Ship shipMul(Ship x,Ship y){
  ivec4 r=x.a,s=x.b,p=y.a,q=y.b;
  ivec4 a=r.x*p+r.y*ivec4(0,p.xyz)+r.z*ivec4(0,0,p.xy)+r.w*ivec4(0,0,0,p.x);
  ivec4 b=r.x*q+r.y*ivec4(p.w,q.xyz)+r.z*ivec4(p.zw,q.xy)+r.w*ivec4(p.yzw,q.x)
         +s.x*p+s.y*ivec4(0,p.xyz)+s.z*ivec4(0,0,p.xy)+s.w*ivec4(0,0,0,p.x);
  int tail=r.y*q.w+r.z*q.z+r.w*q.y+s.x*q.x+s.y*p.w+s.z*p.z+s.w*p.y;
  b.w+=tail>>13;
  return Ship(a,b);
}
Ship shipDown(Ship x,int n){
  ivec4 p=x.a,q=x.b;
  if(n>=8)return Ship(ivec4(0),ivec4(0));
  if((n&4)!=0){q=p;p=ivec4(0);}
  if((n&2)!=0){q=ivec4(p.zw,q.xy);p=ivec4(0,0,p.xy);}
  if((n&1)!=0){q=ivec4(p.w,q.xyz);p=ivec4(0,p.xyz);}
  return Ship(p,q);
}
float shipValue(Ship x){
  return dot(vec4(x.a),vec4(1.,1./8192.,1./67108864.,1./549755813888.));
}
Ship shipPosition(Ship x,float p){
  float a=floor(p),b=(p-a)*8192.,c=floor(b);
  return shipCarry(x.a+ivec4(a,c,(b-c)*8192.,0.),x.b);
}
vec4 shipSample(int i){return texelFetch(plane0,ivec2(i&255,i>>8),0);}
Ship shipSampleWord(int i){return Ship(ivec4(shipSample(i)),ivec4(shipSample(i+1)));}
int shipGuard(vec2 pos,int limit,out vec2 z,out vec2 dz,out vec2 dy){
  Ship r=shipRead(8),s=shipRead(10);
  Ship x=shipPosition(shipRead(12),pos.x*u[25].w);
  Ship y=shipPosition(shipRead(14),pos.y*u[25].w);
  Ship dx=shipAdd(shipMul(shipRead(16),x),shipMul(shipRead(20),y));
  Ship di=shipAdd(shipMul(shipRead(18),x),shipMul(shipRead(22),y));
  int e=int(u[25].z);
  ivec2 side=ivec2(sgn1(u[24].xy));
  dz=u[6].xy*exp2(u[5].y);dy=u[6].zw*exp2(u[5].y);
  if(u[27].y>0.){
    Ship a=Ship(ivec4(0,u[5].zw,0),ivec4(0));
    Ship b=Ship(ivec4(0,u[31].zw,0),ivec4(0));
    // w + (A + B*w)*w², with three radix blocks in the initial scale.
    for(int j=0;j<3;j++){
      Ship p=shipMul(a,dx),q=shipMul(b,di);
      Ship t=shipMul(shipSum(a,b),shipSum(dx,di));
      a=shipCarry(p.a-q.a,p.b-q.b);
      b=shipCarry(t.a-p.a-q.a,t.b-p.b-q.b);
      if(j==0){
        a=shipAdd(shipDown(a,3),Ship(ivec4(0,u[26].yzw),ivec4(u[27].x,0,0,0)));
        b=shipAdd(shipDown(b,3),Ship(ivec4(0,u[30].yzw),ivec4(u[31].x,0,0,0)));
      }
    }
    dx=shipAdd(dx,shipDown(a,3));di=shipAdd(di,shipDown(b,3));
    float gain=u[25].w/549755813888.;
    dz=gain*vec2(shipValue(shipRead(16)),shipValue(shipRead(18)));
    dy=gain*vec2(shipValue(shipRead(20)),shipValue(shipRead(22)));
  }
  int i=int(u[26].x);
  // Carry only the two outputs. Balanced radix digits keep even the
  // three-product complex multiply inside a signed 32-bit accumulator.
  int orient=side.x*side.y;
  Ship cr=shipAdd(r,shipSign(shipMul(shipSum(r,s),shipSub(r,s)),-1));
  Ship ci=shipAdd(s,shipSign(shipMul(r,s),-2*orient));
  vec2 fixedPoint=u[24].xy;
  for(;e>0 && i<limit;i++){
    if(u[4].w>1.5){
      int at=5*min(i-int(u[29].y),int(u[4].w)-1);
      r=shipSampleWord(at+1);s=shipSampleWord(at+3);
      fixedPoint=shipSample(at).xy;
      side=ivec2(sgn1(fixedPoint));orient=side.x*side.y;
    }
    if(max(abs(dx.a.x),abs(di.a.x))>=512){
      dx=shipDown(dx,1);di=shipDown(di,1);e--;
      if(e==0)break;
    }
    Ship q=shipDown(dx,e),w=shipDown(di,e);
    z=fixedPoint+vec2(shipValue(q),shipValue(w));
    if(dot(z,z)>4.)return i;
    if(any(notEqual(ivec2(sgn1(z)),side)))break;
    if(i>=int(u[5].x)){
      vec2 fd=shipFoldDeriv(z);
      dz=cmul(2.*abs(z),fd*dz);dy=cmul(2.*abs(z),fd*dy);
    }
    Ship p=shipSum(shipSign(r,2),q),v=shipSum(shipSign(s,2),w);
    Ship a=shipMul(p,dx),b=shipMul(v,di);
    Ship c=shipMul(shipSum(p,v),shipSum(dx,di));
    dx=shipCarry(a.a-b.a,a.b-b.b);
    di=shipCarry(orient*(c.a-a.a-b.a),orient*(c.b-a.b-b.b));
  }
  // Continue with the original parameter after leaving the reference.
  x=shipAdd(r,shipDown(dx,e));y=shipAdd(s,shipDown(di,e));
  for(;i<limit;i++){
    z=vec2(shipValue(x),shipValue(y));
    if(dot(z,z)>4.)break;
    vec2 h=sgn1(z);
    if(i>=int(u[5].x)){
      vec2 fd=shipFoldDeriv(z);
      dz=cmul(2.*abs(z),fd*dz);dy=cmul(2.*abs(z),fd*dy);
    }
    Ship a=shipMul(shipSum(x,y),shipSub(x,y));
    Ship b=shipMul(x,y);
    x=shipAdd(a,cr);y=shipAdd(shipSign(b,2*int(h.x*h.y)),ci);
  }
  return i;
}

void main(){
  int family=int(u[0].x),limit=int(u[2].x);
  vec2 pos=fp(gl_FragCoord.xy+pixelOrigin)-.5*u[0].zw;
  if(family==3)pos.y=-pos.y;
  float stepPx=u[4].z;
  vec2 c=u[1].xy+pos*stepPx;
  vec2 z=vec2(0),dz=vec2(0),dy=vec2(0);
  if(family==7){pixel=vec4(basins(pos,c,limit),1.);return;}
  int i=0;
  float exponent=u[23].x,derivExp=0.;
  if(family==4){z=c;c=u[2].zw;dz=vec2(stepPx,0);}
  if(family==0 && u[1].z<3.){
    float q=dot(c-vec2(.25,0),c-vec2(.25,0));
    if(q*(q+c.x-.25)<.25*c.y*c.y || dot(c+vec2(1,0),c+vec2(1,0))<.0625){pixel=vec4(0,0,0,1);return;}
  }
  if(u[4].w<0.){pixel=vec4(0,0,0,1);return;}
  if(family==3 && u[29].x>0.){
    // The stationary ship returns to its own image. Preserve both
    // tangent columns, fold both axes and carry the low pixel limb.
    vec4 p=add2(vec4(pos,0.,0.),vec4(u[29].zw,u[27].zw));
    float k=exp2(u[5].y);
    vec4 a=vec4(u[6].xy,u[7].xy),b=vec4(u[6].zw,u[7].zw);
    vec4 delta=k*add2(mul2(a,vec4(p.x,0.,p.z,0.)),mul2(b,vec4(p.y,0.,p.w,0.)));
    vec4 r=u[24];
    vec2 s=sgn1(r.xy);
    dz=k*a.xy;dy=k*b.xy;exponent=0.;
    bool refineShip=false;
    for(i=int(u[5].x);i<limit;i++){
      if(u[4].w>1.5){
        r=shipSample(5*min(i-int(u[29].y),int(u[4].w)-1));
        s=sgn1(r.xy);
      }
      z=add2(r,delta).xy;
      if(dot(z,z)>4.)break;
      vec2 h=sgn1(z),fd=shipFoldDeriv(z);
      dz=cmul(2.*abs(z),fd*dz);dy=cmul(2.*abs(z),fd*dy);
      vec4 change=add2(h.xyxy*delta,(h-s).xyxy*r);
      delta=mul2(add2(2.*s.xyxy*r,change),change);
      if(max(max(abs(dz.x),abs(dz.y)),max(abs(dy.x),abs(dy.y)))>1048576.){
        refineShip=true;
        break;
      }
    }
    // Let adjacent addresses finish their fast pass before the single
    // selective return. Its inputs are independent of the fast orbit.
    if(refineShip)i=shipGuard(pos,limit,z,dz,dy);
  }else if(u[4].w>.5 && (family==3 || family==5 || family==6)){
    // The critical orbit is shared. Each address carries only its local
    // parameter difference and the two columns of the tangent map.
    int j=0,last=int(u[4].w)-1;
    vec2 delta=vec2(0.);
    float base=exponent;
    if(u[5].x>0.){
      j=int(u[5].x);exponent=u[5].y;
      dz=u[6].xy;dy=u[6].zw;
      delta=dz*pos.x+dy*pos.y;
    }
    for(i=j;i<limit;i++){
      float scale=exp2(exponent);
      vec2 ref=orbit(j),offset=delta*scale;
      z=ref+offset;
      float r2=dot(z,z);
      if(r2>4.)break;
      if(j>=last || r2<dot(offset,offset)){
        // Continue at reference zero without dropping the pixel residual.
        if(scale>0.)delta=z/scale;
        j=0;ref=vec2(0.);
      }
      if(family==3){
        vec2 fd=shipFoldDeriv(z);
        dz*=fd;dy*=fd;
        delta=vec2(foldChange(ref.x,delta.x,scale),foldChange(ref.y,delta.y,scale));
        ref=abs(ref);z=abs(z);
      }else if(family==5){
        ref.y=-ref.y;delta.y=-delta.y;z.y=-z.y;dz.y=-dz.y;dy.y=-dy.y;
      }
      // (z^p - ref^p)/(z-ref), including its value at z == ref.
      vec2 f=z+ref,d=2.*z;
      if(family==6){
        vec2 r=cmul(ref,ref),t=cmul(z,z);
        f=cmul(f,z)+r;d=3.*t;
        if(u[3].x>3.5){f=cmul(f,z)+cmul(r,ref);d=4.*cmul(t,z);}
      }
      float stepLocal=u[3].w*exp2(base-exponent);
      delta=cmul(f,delta)+pos*stepLocal;
      dz=cmul(d,dz)+vec2(stepLocal,0.);
      if(family!=6)dy=cmul(d,dy)+vec2(0.,stepLocal);
      if(last>0)j++;else delta+=c/scale;
      if(max(max(abs(dz.x),abs(dz.y)),max(abs(dy.x),abs(dy.y)))>1.e14){
        dz*=1.5258789e-5;dy*=1.5258789e-5;derivExp+=16.;
      }
      if(exponent<0. && max(abs(delta.x),abs(delta.y))>=4096.){
        float r=min(12.,-exponent);
        float k=exp2(-r);delta*=k;dz*=k;dy*=k;exponent+=r;
      }
    }
  }else if(u[4].w>.5){
    bool julia=family==4;
    dz=vec2(0);
    int start=int(u[5].z),last=int(u[4].w)-1;
    vec2 dc=stepPx*pos;
    bool nested=family==0 && u[29].x>0.;
    vec2 q=(nested?pos+u[29].zw:pos)*u[5].x;
    vec2 delta=vec2(0.);
    for(int m=13;m>=6;--m){
      vec4 pair=u[m];
      dz=cmul(dz,q)+delta;
      delta=cmul(delta,q)+pair.zw;
      dz=cmul(dz,q)+delta;
      delta=cmul(delta,q)+pair.xy;
    }
    dz=(cmul(dz,q)+delta)*u[5].x;
    delta=cmul(delta,q);
    int j=start;
    // A long tail or a large derivative amplifies the rounding of a
    // moving pixel. Replay that pixel from the shared polynomial,
    // including the low words, before its colour can be displayed.
    bool refine=julia || u[22].y>.5 || (u[1].z<12. && last-start>128);
    if(!refine){
      vec2 slope=dz;
      z=orbit(j)+delta;
      for(i=start;i<limit;i++){
        if(dot(z,z)>4.)break;
        vec2 ref=orbit(j);
        if(dot(z,z)<dot(delta,delta)||j>=last){delta=z;j=0;ref=vec2(0);}
        dz=2.*cmul(z,dz)+vec2(stepPx,0);
        delta=cmul(2.*ref+delta,delta)+dc;
        j++;
        z=orbit(j)+delta;
      }
      refine=(i-start>48 || dot(dz,dz)>65536.);
      if(refine){j=start;dz=slope;}
    }
    if(refine){
      vec4 pos2=vec4(pos,0,0);
      if(nested)pos2=add2(pos2,vec4(u[29].zw,u[27].zw));
      vec4 dc2=julia?vec4(0):mul2(pos2,vec4(stepPx,0,u[5].w,0));
      vec4 q2=mul2(pos2,vec4(u[5].x,0,u[22].x,0));
      vec4 d2=vec4(0);
      for(int k=13;k>=6;k--){
        d2=add2(mul2(d2,q2),vec4(u[k].zw,u[k+8].zw));
        d2=add2(mul2(d2,q2),vec4(u[k].xy,u[k+8].xy));
      }
      d2=mul2(d2,q2);
      for(i=start;i<limit;i++){
        vec4 ref=vec4(0);
        if(j>=0){
          int period=int(u[23].y);
          if(period==1)ref=u[24];
          else if(period>1)ref=u[24+(j-start)%period];
          else if(period<0){
            int t=j-int(u[29].y);
            ref=referenceAt(t < -period?t:-period+((t+period)&1));
          }else ref=referenceAt(j);
        }
        // Shared binary exponent for a tiny dynamical displacement and
        // its derivative. Carry until the two-float continuation can take it.
        if(exponent<0. && j>=0){
          float gain=exp2(exponent);
          vec2 base=ref.xy+ref.zw;
          z=base+gain*d2.xy;
          float gap=dot(base,base)-4.;
          float deltaR=2.*dot(base,d2.xy)+gain*dot(d2.xy,d2.xy);
          if(gap==0.?deltaR>0.:gap+gain*deltaR>0.)break;
          if(j>=last){
            d2=add2(mul2(add2(ref,gain*d2),add2(ref,gain*d2)),vec4(c,u[22].zw));
            dz=2.*cmul(z,dz)*gain;exponent=0.;j=-1;continue;
          }
          if(all(equal(ref,vec4(0)))){
            dz=2.*cmul(d2.xy,dz);
            d2=mul2(d2,d2);exponent*=2.;
          }else{
            dz=2.*cmul(z,dz);
            d2=mul2(add2(2.*ref,gain*d2),d2);
          }
          float m=max(abs(d2.x),abs(d2.y));
          if(m>16. || (m>0. && m<.0625)){
            float e=min(-exponent,floor(log2(m)));
            float inv=exp2(-e);d2*=inv;dz*=inv;exponent+=e;
          }
          if(exponent>=-16.){
            float unit=exp2(exponent);
            d2*=unit;dz*=unit;exponent=0.;
          }
          j++;continue;
        }
        vec4 z2=add2(ref,d2);z=z2.xy+z2.zw;
        float zsq=dot(z,z);
        if(zsq>4.)break;
        if(julia && zsq==4.){
          vec4 radius=mul2(z2,z2*vec4(1.,-1.,1.,-1.));
          if((radius.x-4.)+radius.z>0.)break;
        }
        dz=2.*cmul(z,dz)+vec2(julia?0.:stepPx,0);
        if(julia){
          // The open unit disk is invariant at c=0.
          if(zsq<.99999 && all(equal(c,vec2(0))) && all(equal(u[22].zw,vec2(0)))){
            pixel=vec4(0,0,0,1);return;
          }
          if(j<0 || j>=last || zsq<dot(d2.xy,d2.xy)){
            d2=add2(mul2(z2,z2),vec4(c,u[22].zw));
            j=-1;continue;
          }
        }else if(!nested && (zsq<dot(d2.xy,d2.xy)||j>=last)){
          // An ordinary reference can restart at zero. A folded return
          // carries only its two cycle values, so keep its phase intact.
          d2=z2;j=0;ref=vec4(0);
        }
        d2=add2(mul2(add2(2.*ref,d2),d2),dc2);
        j++;
      }
    }
  }else if(u[31].z>0.){
    // Keep the same family branches and expression order as the plain
    // loop below. Removing the inactive branches changes rounding on
    // some drivers. Two consecutive tests cover both cycle parities.
    for(i=0;i<limit;i++){
      if(dot(z,z)>4.)break;
      if((i&6)==0){
        vec2 e=z-u[31].xy;
        if(dot(e,e)<u[31].z){pixel=vec4(0,0,0,1);return;}
      }
      if(family==3){
        vec2 fd=shipFoldDeriv(z);
        dy*=fd;dz*=fd;
        z=abs(z);
      }else if(family==5){z.y=-z.y;dz.y=-dz.y;dy.y=-dy.y;}
      vec2 d=2.*z, f=cmul(z,z);
      if(family==6){
        d=3.*f;
        f=cmul(f,z);
        if(u[3].x>3.5){d=4.*f;f=cmul(f,z);}
      }
      if(family==3 || family==5)dy=cmul(d,dy)+vec2(0.,stepPx);
      dz=cmul(d,dz)+vec2(family==4?0.:stepPx,0);
      z=f+c;
    }
  }else{
    for(i=0;i<limit;i++){
      if(dot(z,z)>4.)break;
      if(family==3){
        vec2 fd=shipFoldDeriv(z);
        dy*=fd;dz*=fd;
        z=abs(z);
      }else if(family==5){z.y=-z.y;dz.y=-dz.y;dy.y=-dy.y;}
      vec2 d=2.*z, f=cmul(z,z);
      if(family==6){
        d=3.*f;
        f=cmul(f,z);
        if(u[3].x>3.5){d=4.*f;f=cmul(f,z);}
      }
      if(family==3 || family==5)dy=cmul(d,dy)+vec2(0.,stepPx);
      dz=cmul(d,dz)+vec2(family==4?0.:stepPx,0);
      z=f+c;
    }
  }
  if(i==limit){pixel=vec4(0,0,0,1);return;}
  // Count the first crossing of radius two. Continue the escaping
  // orbit only to obtain its distance, normal and smoothed colour.
  int shadeIt=i;
  if(family==0){
    for(int k=0;k<8;k++){
      if(dot(z,z)>=1.e12) break;
      dz=2.*cmul(z,dz)+vec2(stepPx,0);
      z=cmul(z,z)+c;
      shadeIt++;
    }
  }
  else{
    // Bring the tangent columns into physical-pixel units.
    if(family!=4 && exponent!=0.){
      derivExp+=exponent;exponent=0.;
    }
    // Continue to a common potential for the active map. A radius-two
    // cutoff in the colour path used to draw its own circular bands.
    for(int k=0;k<8;k++){
      if(dot(z,z)>=(family==6?1.e8:1.e12))break;
      if(max(max(abs(dz.x),abs(dz.y)),max(abs(dy.x),abs(dy.y)))>1.e13){
        dz*=1.5258789e-5;dy*=1.5258789e-5;derivExp+=16.;
      }
      if(family==3){
        vec2 fd=shipFoldDeriv(z);
        dz*=fd;dy*=fd;z=abs(z);
      }else if(family==5){z.y=-z.y;dz.y=-dz.y;dy.y=-dy.y;}
      vec2 d=2.*z,f=cmul(z,z);
      if(family==6){
        d=3.*f;f=cmul(f,z);
        if(u[3].x>3.5){d=4.*f;f=cmul(f,z);}
      }
      if(family==3 || family==5)dy=cmul(d,dy)+vec2(0.,stepPx);
      dz=cmul(d,dz)+vec2(family==4?0.:stepPx,0);
      z=f+c;
      shadeIt++;
    }
    if(family==3 || family==5){
      // The ship and tricorn are not holomorphic. Pull the radius
      // gradient back through both columns of the real Jacobian.
      vec2 axis=normalize(z);
      vec2 g=vec2(dot(axis,dz),dot(axis,dy));
      float jn=sqrt(.5*(dot(dz,dz)+dot(dy,dy)));
      float gl=length(g);
      float denom=max(gl,jn*.45);
      vec2 gdir=gl>0.?g/gl:vec2(1.,0.);
      dz=cmul(axis,vec2(gdir.x,-gdir.y))*denom;
    }
  }
  pixel=vec4(silver(z,dz,float(shadeIt),derivExp+exponent),1.);
}
