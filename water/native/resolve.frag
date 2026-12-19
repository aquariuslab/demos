#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D frame;
uniform vec2 rim;
out vec4 pixel;

float luma(vec3 c){return dot(c,vec3(.2126,.7152,.0722));}
// The filter uses physical addresses. Normalising a ray by the width
// of a temporary image moves its sampling point as the window moves.
vec4 tap(ivec2 p){
  return texelFetch(frame,clamp(p,ivec2(0),textureSize(frame,0)-1),0);
}
vec3 sampleAt(ivec2 p){return tap(p).rgb;}
float edge(ivec2 p){return tap(p).a;}
vec3 alongRay(ivec2 p,vec2 offset){
  ivec2 a=p+ivec2(floor(offset));
  vec2 f=fract(offset);
  vec3 lo=mix(sampleAt(a),sampleAt(a+ivec2(1,0)),f.x);
  vec3 hi=mix(sampleAt(a+ivec2(0,1)),sampleAt(a+ivec2(1)),f.x);
  return mix(lo,hi,f.y);
}

void main(){
  ivec2 p=ivec2(gl_FragCoord.xy+rim);
  ivec2 x=ivec2(1,0),y=ivec2(0,1);
  vec4 c=tap(p);

  // Alpha holds the distance to the nearer glass or liquid edge.
  // Integrate the two sides across this physical pixel. Measuring this
  // *before* the ray branches resolves even a nearly horizontal tangent.
  if(c.a>.195 && c.a<.805){
    vec2 g=vec2(edge(p+x)-edge(p-x),edge(p+y)-edge(p-y));
    if(dot(g,g)<1.e-3){
      float m=luma(c.rgb);
      float nw=luma(sampleAt(p+y-x)),n=luma(sampleAt(p+y)),ne=luma(sampleAt(p+y+x));
      float w=luma(sampleAt(p-x)),e=luma(sampleAt(p+x));
      float sw=luma(sampleAt(p-y-x)),s=luma(sampleAt(p-y)),se=luma(sampleAt(p-y+x));
      g=vec2(2.*(e-w)+ne+se-nw-sw,2.*(n-s)+ne+nw-se-sw);
      if(dot(g,g)<1.e-5)g=vec2(abs(e+w-2.*m),abs(n+s-2.*m));
      float g2=dot(g,g);
      if(g2<1.e-8){pixel=vec4(c.rgb,1.);return;}
      vec2 normal=g*inversesqrt(g2);
      vec2 tangent=vec2(-normal.y,normal.x);
      vec2 v=normal*1.28;
      vec3 ridge=mix(c.rgb,.5*(alongRay(p,.7*tangent)+alongRay(p,-.7*tangent)),.45);
      vec3 bg=.5*(alongRay(p,-v)+alongRay(p,v));
      float coverage=smoothstep(-.72,.72,(c.a-.5)*4.);
      vec3 colour=mix(ridge*ridge,bg*bg,coverage);
      pixel=vec4(sqrt(colour),1.);
      return;
    }
    vec2 normal=g*inversesqrt(max(dot(g,g),1.e-7));
    vec2 v=normal*1.28;
    vec3 below=alongRay(p,-v),above=alongRay(p,v);
    float coverage=smoothstep(-.72,.72,(c.a-.5)*4.);
    vec3 colour=mix(below*below,above*above,coverage);
    pixel=vec4(sqrt(colour),1.);
    return;
  }

  // Other boundaries are reconstructed along their local tangent.
  // The centre remains unchanged in smooth areas and at intensity ramps.
  float m=luma(c.rgb);
  float n=luma(sampleAt(p+y)),s=luma(sampleAt(p-y));
  float w=luma(sampleAt(p-x)),e=luma(sampleAt(p+x));
  float low=min(m,min(min(w,e),min(n,s)));
  float high=max(m,max(max(w,e),max(n,s)));
  float range=high-low;
  if(range<max(.030,.079*high)){pixel=vec4(c.rgb,1.);return;}
  float nw=luma(sampleAt(p+y-x)),ne=luma(sampleAt(p+y+x));
  float sw=luma(sampleAt(p-y-x)),se=luma(sampleAt(p-y+x));
  vec2 g=vec2(2.*(e-w)+ne+se-nw-sw,2.*(n-s)+ne+nw-se-sw);
  vec2 dir=vec2(-g.y,g.x)*inversesqrt(max(1.e-6,dot(g,g)));
  float contrast=abs(4.*m-w-e-n-s)/range;
  vec2 along=dir,across=vec2(dir.y,-dir.x);
  vec3 a=.5*(alongRay(p,.61*along)+alongRay(p,-.61*along));
  vec3 b=.5*(alongRay(p,1.49*along)+alongRay(p,-1.49*along));
  if(abs(luma(b)-m)>.47*range)b=a;
  vec3 v=mix(a,b,.31);
  // A small high-curvature contribution covers points and both sides
  // of a one-pixel glint without lowering the underlying plate resolution.
  vec3 crossEdge=.5*(alongRay(p,.60*across)+alongRay(p,-.60*across));
  v=mix(v,crossEdge,.30*smoothstep(.30,1.54,contrast));
  pixel=vec4(mix(c.rgb,v,.86),1.);
}
