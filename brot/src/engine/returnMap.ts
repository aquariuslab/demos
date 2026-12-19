// The opening point is the isolated root z9=z7, identified by the
// original q32.736 address. A chart stores the integer displacement in
// the same 25 words per axis, with a binary exponent from the zoom.
import {CURATED_LANDMARKS,decimalStringToQ736,q736ToDecimalString,wordsToQ736} from "./landmarks";
import {recover,recoverSeed} from "./branch";
const spec=CURATED_LANDMARKS.mandelbrot[3];
export const rootR=decimalStringToQ736(spec.centerRe);
export const rootI=decimalStringToQ736(spec.centerIm);
export const onset=208;
export const shift=(z:number)=>z>onset?Math.floor(z*Math.LOG2E*Math.LN10)-640:0;
const original={re:rootR,im:rootI,prefix:7} as const;
// The two other named spirals have different critical itineraries.
// Keep their exact Q32.736 addresses, prefix derivative and first return.
// The seahorse satisfies z25=z24, the scepter satisfies z7=z5.
function named(index:number,prefix:number,fixed:boolean){
  const spec=CURATED_LANDMARKS.mandelbrot[index];
  const re=decimalStringToQ736(spec.centerRe),im=decimalStringToQ736(spec.centerIm);
  const a=re<<128n,b=im<<128n;
  let x=0n,y=0n,d=0n,e=0n;
  for(let j=0;j<prefix;j++){
    const u=a+((x*x-y*y)>>864n),v=b+((x*y)>>863n);
    const f=(1n<<864n)+((x*d-y*e)>>863n);
    e=(x*e+y*d)>>863n;d=f;x=u;y=v;
  }
  return {re,im,prefix,x,y,d,e,fixed};
}
const seahorse=named(2,24,true),scepter=named(4,5,false);
function near(x:bigint,y:bigint,p:{re:bigint,im:bigint},span=1n<<150n){
  const a=x-p.re,b=y-p.im;
  return a>-span && a<span && b>-span && b<span;
}
type Point=typeof original | typeof seahorse | NonNullable<ReturnType<typeof recover>> | Stem | Child;
export function origin(x:bigint,y:bigint,cold=false):Point|undefined {
  if(marked(x,y))return readChild(x,y,cold);
  if(near(x,y,original))return original;
  if(near(x,y,seahorse))return seahorse;
  if(near(x,y,scepter))return scepter;
  return recover(x,y,cold);
}
// The seahorse gains only 1.0387 per turn. Its ordinary reference
// fills before the address needs a new exponent. Fold the optical
// path first, preserving absolute coordinates for the signed visit.
export function opticalOrigin(x:bigint,y:bigint,z:number):Point|undefined {
  if(z>onset)return origin(x,y,true);
  if(z>=96 && near(x,y,seahorse,1n<<BigInt(746-Math.floor(z*Math.LOG2E*Math.LN10))))return seahorse;
}
export function atRoot(x:bigint,y:bigint){
  const point=origin(x,y);
  return point?.re===x&&point.im===y;
}
export function chart(x:bigint,y:bigint,z:number) {
  return z>onset && !!origin(x,y,true);
}
export function rechart(v:bigint,root:bigint,source:number,target:number,scale=shift) {
  const d=v-root;
  if(!d)return root;
  const diff=scale(target)-scale(source);
  if(diff>150)throw Error("point outside return chart");
  if(diff>=0)return root+(d<<BigInt(diff));
  if(diff< -153)return root;
  const m=BigInt(-diff),n=((d<0n?-d:d)+(1n<<(m-1n)))>>m;
  return root+(d<0n?-n:n);
}
export function readCoordinate(real:boolean,text:string,z:number) {
  if(text.startsWith("m.")){
    const m=/^m\.(re|im)(-?\d{1,232})([+-]\d{1,46})\*2\^-(\d{1,16})$/.exec(text);
    if(!m||m[1]!== (real?"re":"im")||z<=onset||+m[4]!==736+shift(z))
      throw RangeError("incompatible orbit address");
    return BigInt(m[2])+BigInt(m[3]);
  }
  if(!text.startsWith("s7."))return decimalStringToQ736(text);
  const match=/^s7\.(re|im)([+-]\d{1,46})\*2\^-(\d{1,16})$/.exec(text);
  if(!match || match[1]!== (real?"re":"im") || z<=onset || +match[3]!==736+shift(z))
    throw RangeError("incompatible s7 address");
  return (real?rootR:rootI)+BigInt(match[2]);
}
export function coordinate(real:boolean,q:bigint,z:number,digits:number,nested:boolean,base?:bigint) {
  if(!nested)return q736ToDecimalString(q,digits);
  if(base!==undefined&&base!==(real?rootR:rootI)){
    const d=q-base;
    return "m."+(real?"re":"im")+base+(d<0n?"":"+")+d+"*2^-"+(736+shift(z));
  }
  const delta=q-(real?rootR:rootI);
  return "s7."+(real?"re":"im")+(delta<0n?"":"+")+delta+"*2^-"+(736+shift(z));
}

// A normalized product is (x+i y) * 2^(e-192).
// All powering uses bounded integers. Never raise a floating scale to
// the absolute zoom, nor reduce orientation to a repeat counter.
type C={x:bigint,y:bigint,e:number};
const B=192n,one=1n<<B;
const fix=(x:bigint,y:bigint):C=>({x,y,e:0});
const add=(a:C,b:C)=>fix(a.x+b.x,a.y+b.y);
const mul=(a:C,b:C)=>fix((a.x*b.x-a.y*b.y)>>B,(a.x*b.y+a.y*b.x)>>B);
function ratio(a:C,b:C) {
  const r=b.x*b.x+b.y*b.y;
  return fix(((a.x*b.x+a.y*b.y)<<B)/r,((a.y*b.x-a.x*b.y)<<B)/r);
}
function product(a:C,b:C):C{
  const v=mul(a,b);
  const k=Math.floor(Math.log2(Math.max(Math.abs(Number(v.x)),Math.abs(Number(v.y)))))-192;
  return {x:v.x>>BigInt(k),y:v.y>>BigInt(k),e:a.e+b.e+k};
}

function start(point:Point) {
  const actual=isChild(point)?point.core:point;
  const c=fix(actual.re>>544n,actual.im>>544n),unit=fix(one,0n);
  let z=fix(0n,0n),d=z;
  if("x" in point){
    z=fix(point.x>>672n,point.y>>672n);
    d=fix(point.d>>672n,point.e>>672n);
  }else for(let i=0;i<7;i++){
    d=add(mul(add(z,z),d),unit);
    z=add(mul(z,z),c);
  }
  const next=add(mul(z,z),c);
  // D7+2m = lambda^m*(D7+H)-H, H=(2*z8+1)/(lambda-1).
  // A fixed point uses the same two slots, with derivative (2z)^2.
  const lambda="fixed" in point && point.fixed ? mul(add(z,z),add(z,z)) : fix(4n*(c.x+one),4n*c.y);
  const h=ratio(add(add(next,next),unit),fix(lambda.x-one,lambda.y));
  const rate=Math.log2(Math.hypot(Number(lambda.x),Number(lambda.y)))-192;
  let first=add(d,h);
  if(isChild(point)){
    // Store the long gain as a normalized product. The additive
    // correction h is first expressed at the same binary scale.
    const k=BigInt(point.depth);
    first={x:d.x+(h.x>>k),y:d.y+(h.y>>k),e:point.depth};
  }
  const bits=point===original?0:Math.ceil(Math.log2(Math.hypot(Number(first.x),Number(first.y)))-192)+first.e;
  return {lambda,first,rate,bits};
}
const base=start(original);
let prior:Point,local:typeof base;
function dynamics(point:Point){
  if(point===original)return base;
  if(point!==prior){prior=point;local=start(point);}
  return local;
}
const tau=6283185307179586476925286766559005768394338798750211641949889n;
function angular(delta:bigint,freq:bigint) {
  return Number((delta*freq*(10n**57n))%tau)*1e-60;
}
export function returnEntry(mant:number,exp:number,z:number,w:number,h:number,re:bigint,im:bigint){
  const point=opticalOrigin(re,im,z)??origin(re,im,true);
  if(!point)throw RangeError("unresolved return point");
  const {lambda,first,rate,bits}=dynamics(point);
  const unit=2**(-736-shift(z)-exp)/mant;
  const dx=Number(re-point.re)*unit,dy=Number(im-point.im)*unit;
  const disk=Math.max(1,w+h+Math.abs(dx)+Math.abs(dy));
  const turns=Math.floor((-exp-Math.log2(disk)-108-bits)/rate);
  if(isChild(point)&&turns<1){
    const head=point.head;
    return {dx,dy,count:0,first:head.first,lambda,point,remaining:2048,skip:head.prefix-7,orbit:head.orbit};
  }
  const count=Math.max(1,turns);
  if(!Number.isSafeInteger(2*count+100000))throw RangeError("return order exceeds the exact integer range");
  return {dx,dy,count,first,lambda,point,remaining:point===seahorse?4096:2048,skip:2*count+point.prefix-7};
}
function power(first:C,lambda:C,count:number){
  let a=first,b=lambda;
  for(let k=count;k>=1;k=Math.floor(k/2)){
    if(k%2)a=product(a,b);
    if(k>1)b=product(b,b);
  }
  return a;
}
export function carryOrder(u:Float64Array,skip:number){
  // Fringes have period six. The sky factor 0.52 = 13/25 makes
  // the full integer period 150. Carry the remaining absolute order
  // into the material hash and the two independent angular phases.
  const order=skip<16384?0:skip-skip%150;
  const n=BigInt(order);
  u[51]=order%65536;u[52]=Math.floor(order/65536)%65536;
  if(u[63]===-1){
    u[29]=angular(n,1345n);u[30]=angular(n,460n);
  }
  u[53]=angular(n,1274n);u[54]=angular(n,2511n);u[55]=order;
}
export function returnMap(u:Float64Array,re:bigint,im:bigint){
  const mant=u[15],exp=u[16],z=u[6];
  const {dx,dy,count,first,lambda,point,remaining,skip,orbit}=returnEntry(mant,exp,z,u[2],u[3],re,im);
  const a=power(first,lambda,count);
  const scale=BigInt(mant*2**52),factor=2**(exp+a.e-244);
  const put=(idx:number,q:bigint)=>{
    const m=q*scale,hi=Number(m);
    u[idx]=hi*factor;
    u[idx+2]=Number(m-BigInt(hi))*factor;
  };
  put(56,a.x);put(57,a.y);
  carryOrder(u,skip);
  u[60]=skip;u[61]=dx;u[62]=dy;u[63]=1;
  // The local budget counts only the continuation after the return.
  u[8]=Math.min(100000,Math.max(remaining,u[8]-skip));
  if("x" in point){
    // Preserve the two cycle points as non-overlapping binary64 pairs.
    const split=(slot:number,x:bigint)=>{
      const hi=Number(x);
      u[slot]=hi*2**-864;u[slot+2]=Number(x-BigInt(hi))*2**-864;
    };
    split(43,point.x);split(44,point.y);
    if("fixed" in point && point.fixed){
      split(47,point.x);split(48,point.y);
    }else{
      split(47,-(1n<<864n)-point.x);split(48,-point.y);
    }
    u[63]=2;
  }
  if(orbit)u[63]=orbit.length/4;
  const actual=isChild(point)?point.core:point;
  u[4]=Number(actual.re)*2**-736;u[5]=Number(actual.im)*2**-736;
  u[16]=-1024; // the remaining additive dc is below the optical precision.
  return skip;
}

// A return within a return. The two high tags distinguish the coordinates
// from an ordinary parameter. The low 116 bits of each axis still carry
// the signed camera motion. The middle stores an exact recoverable root
// and small Newton seeds in its local coordinates, with no new visit data.
const tag=1n<<767n,field=1n<<116n,room=651n,mask=(1n<<room)-1n;
const size=(x:bigint)=>(x<0n?-x:x).toString(2).length;
const abs=(x:bigint)=>x<0n?-x:x;
const signed=(x:bigint,n:bigint)=>BigInt.asIntN(Number(n),x);
type Stem={re:bigint,im:bigint,prefix:number,x:bigint,y:bigint,d:bigint,e:bigint,parameter?:{re:bigint,im:bigint}};
type Child=Stem & {
  core:Stem, code:bigint, depth:number,
  head:{prefix:number,first:C,orbit:Float64Array,values:bigint[]},
  rx:bigint,ry:bigint
  // Derived from the signed words when reopening a chart.
  exits:{re:bigint,im:bigint,depth:number,rx:bigint,ry:bigint}[]
}
let child:Child|undefined,held:Child|undefined;
const marked=(a:bigint,b:bigint)=>a>=tag&&b>=tag&&a<2n*tag&&b<2n*tag;
function stem(p:Point):Stem|undefined{
  if('fixed' in p && p.fixed)return;
  if('x' in p)return p;
  const c=p.re<<128n,f=p.im<<128n;
  let x=0n,y=0n,d=0n,e=0n;
  for(let i=0;i<7;i++){
    const a=c+((x*x-y*y)>>864n),b=f+((x*y)>>863n);
    const u=(1n<<864n)+((x*d-y*e)>>863n);
    e=(x*e+y*d)>>863n;d=u;x=a;y=b;
  }
  return {re:p.re,im:p.im,prefix:7,x,y,d,e};
}
function plain(x:bigint,y:bigint){
  const p=origin(x,y,true);
  return p&&stem(p);
}
function packParent(p:Stem){
  const a=(p.re-rootR)>>127n,b=(p.im-rootI)>>127n;
  const n=BigInt(Math.max(size(a),size(b))+1),m=(1n<<n)-1n;
  const q=plain(rootR+(a<<127n),rootI+(b<<127n));
  if(!q||q.re!==p.re||q.im!==p.im||q.prefix!==p.prefix)return;
  return ((((a&m)<<n)|(b&m))<<10n)|n;
}
// Prefer the established self-contained encoding. When its fixed
// parent fills the slot, retain the prefix and remove only bits that
// the nonlinear equation regenerates exactly from the remaining seed.
// The local returns continue to occupy the same signed coordinates.
function header(n:bigint){
  const width=n&1023n;
  if(width===1n)return 142n;
  return width?10n+2n*width:44n+2n*((n>>10n)&1023n);
}
function narrow(p:Stem,code:bigint){
  const gain=Math.max(size(p.d),size(p.e))-864;
  const trim=BigInt(736-gain-24);
  if(trim<=127n||trim>736n)return;
  const a=(p.re-rootR)>>trim,b=(p.im-rootI)>>trim;
  const n=BigInt(Math.max(size(a),size(b))+1),m=(1n<<n)-1n;
  const q=recoverSeed(rootR+(a<<trim),rootI+(b<<trim),p.prefix,trim);
  if(!q||q.re!==p.re||q.im!==p.im||q.prefix!==p.prefix)return;
  const head=(n<<10n)|(trim<<20n)|(BigInt(p.prefix)<<30n)|((((a&m)<<n)|(b&m))<<44n);
  return head|((code>>header(code))<<header(head));
}
function decodeRoot(code:bigint){
  const width=code&1023n,n=width||((code>>10n)&1023n);
  if(n<2n||n>620n)return;
  const cut=width?10n:44n;
  const a=signed(code>>(cut+n),n),b=signed(code>>cut,n);
  if(!width){
    const trim=(code>>20n)&1023n,prefix=Number((code>>30n)&16383n);
    return recoverSeed(rootR+(a<<trim),rootI+(b<<trim),prefix,trim);
  }
  const first=plain(rootR+(a<<127n),rootI+(b<<127n));
  if(first&&packParent(first)===(code&((1n<<header(code))-1n)))return first;
}
// Extended addresses borrow one exact, already immutable parent glide.
// Its location is local to this signed visit. Each link backs up by
// at least one record. Never walk an unchecked or forward reference.
type Visit=()=>Uint32Array|undefined;
type Index={has(i:number):boolean};
const packed=(re:bigint,im:bigint)=>((re>>116n)&mask)|(((im>>116n)&mask)<<room);
const linked=(v:bigint)=>(v&1023n)===1n;
const tokenMask=(1n<<100n)-1n;
function glide(v:Uint32Array,i:number){
  // brot_visit.h, BR_GLIDE, B_GLIDE_SIZE, B_ANCHOR.
  if(i<12||i+79>v.length||(v[i+5]>>>29)!==3)return;
  const re=wordsToQ736(v,i+27),im=wordsToQ736(v,i+52);
  if(marked(re,im))return {re,im};
}
function findGlide(parent:Child,v?:Uint32Array){
  if(!v)return;
  for(let i=v[1];i>=12&&i<v.length&&v[i]<i;i=v[i]){
    const p=glide(v,i);
    if(p?.re===parent.re&&p.im===parent.im)return i;
  }
}
// Restore a visit-local address before issuing a frame or testing the
// chart. Ordinary coordinates need no visit access.
export function loadAddress(x:bigint,y:bigint,visit:Visit,checked?:Index){
  return !marked(x,y)||!linked(x>>116n)||!!readChild(x,y,true,visit,checked);
}
function readChild(x:bigint,y:bigint,cold:boolean,visit?:Visit,checked?:Index):Child|undefined{
  const re=(x&-field)+(field>>1n),im=(y&-field)+(field>>1n);
  if(!checked){
    if(child&&child.re===re&&child.im===im)return child;
    if(held&&held.re===re&&held.im===im)return held;
  }
  if(!cold)return;
  let code=packed(x,y),fence=Infinity;
  const parts=[code];
  if(linked(code)){
    const v=visit?.();
    if(!v)return;
    while(linked(code)){
      const slot=Number((code>>10n)&0xffffffffn);
      if(slot>=fence||(checked&&!checked.has(slot)))return;
      const p=glide(v,slot);
      if(!p)return;
      const parent=packed(p.re,p.im);
      if(((code>>42n)&tokenMask)!==((parent>>header(parent))&tokenMask))return;
      parts.push(parent);code=parent;fence=slot;
    }
  }
  const first=decodeRoot(code);
  if(!first)return;
  let p:Stem|Child=first;
  while(parts.length){
    const block=parts.pop()!;
    let slot=linked(block)?Number((block>>10n)&0xffffffffn):0;
    const path=[];
    for(let rest=block>>header(block);rest;rest>>=100n)path.push(rest&tokenMask);
    while(path.length){
      let z=path.pop()!,depth=Number(z>>84n);
      if(depth===2&&path.length){
        depth=Number(z&((1n<<84n)-1n));
        z=path.pop()!;
        if(depth<=65535||!Number.isSafeInteger(depth)||z>>84n!==3n)return;
      }
      if(depth<736-150)return;
      let sx=signed(z>>42n,42n),sy=signed(z,42n),extra=0;
      while(path.length&&(path[path.length-1]>>84n)===1n){
        if(extra>=84)return;
        const bits=path.pop()!;
        sx=(sx<<42n)|BigInt.asUintN(42,bits>>42n);
        sy=(sy<<42n)|BigInt.asUintN(42,bits);extra+=42;
      }
      const hit=continueTo(p,depth,sx,sy,true,extra,undefined,slot);
      if(!hit)return;
      p=hit;slot=0;
    }
    if(!isChild(p)||p.code!==block)return;
  }
  if(isChild(p)&&p.re===re&&p.im===im)return child=p;
}
// Choose a starting return with a 156-bit margin where possible.
// Near q736 the first complete turn can have a smaller margin.
// Thereafter keep the full square and derivative in 384 fractional bits.
const T=384n,U=1n<<T;
// A steep stem can still be on its first approach at the requested
// magnification. Replay its full refined parameter, keeping only the
// last approach, in the same units as an existing nested return.
function approach(p:Stem,depth:number){
  if(!p.parameter)return;
  const {re,im}=p.parameter;
  let x=0n,y=0n,d=0n,e=0n,prefix=0,first:C|undefined;
  const values:bigint[]=[];
  const bound=1n<<BigInt(864+depth-158);
  for(let i=1;i<p.prefix;i++){
    const a=re+((x*x-y*y)>>864n),b=im+((x*y)>>863n);
    const f=(1n<<864n)+((x*d-y*e)>>863n);
    e=(x*e+y*d)>>863n;d=f;x=a;y=b;
    if(!first&&abs(d)+abs(e)>=bound){
      const gain=Math.max(size(d),size(e))-865;
      if(gain>depth-156)return;
      const s=672n+BigInt(gain);
      first={x:d>>s,y:e>>s,e:gain};prefix=i;
    }
    if(first)values.push(x>>480n,y>>480n);
  }
  if(first)return {prefix,first,values};
}
function continueTo(parent:Stem|Child,depth:number,sx:bigint,sy:bigint,short=true,precision=0,visit?:Visit,slot=0):Child|undefined{
  const base='core' in parent?parent.core:parent;
  const p='core' in parent?parent.code:packParent(parent);
  if(p===undefined)return;
  const head=header(p),q=(1n<<42n)-1n;
  // Large binary orders borrow one more token without changing the
  // ordinary address. Bound them by the signed iteration counter.
  let tokens=p>>head;
  const wide=depth>65535;
  if(wide)tokens=(tokens<<100n)|(2n<<84n)|BigInt(depth);
  for(let i=precision;i>=0;i-=42){
    const x=sx>>BigInt(i),y=sy>>BigInt(i);
    tokens=(tokens<<100n)|(BigInt(i===precision?(wide?3:depth):1)<<84n)|((x&q)<<42n)|(y&q);
  }
  let code=(p&((1n<<head)-1n))|(tokens<<head);
  if(code>>(2n*room)){
    const small=(p&1023n)>1n?narrow(base,code):undefined;
    if(small&&!(small>>(2n*room)))code=small;
    else {
      if(!isChild(parent))return;
      slot=slot||findGlide(parent,visit?.())||0;
      if(!slot)return;
      const span=BigInt(100*(1+Number(wide)+precision/42));
      const fresh=tokens&((1n<<span)-1n);
      code=1n|(BigInt(slot)<<10n)|(((p>>head)&tokenMask)<<42n)|(fresh<<142n);
    }
  }
  const re=tag|((code&mask)<<116n)|(field>>1n);
  const im=tag|((code>>room)<<116n)|(field>>1n);
  const {lambda,first,rate,bits}=start(parent);
  // Just beyond q736, use the first complete turn of the existing
  // parent if its actual gain still leaves a 106-bit linear disk.
  // A fine seed spans a second local scale. Leave its full extension
  // below the gain bound even on a nonperiodic approach.
  const startDepth=depth-precision;
  const ordinary=Math.floor((startDepth-156-bits)/rate);
  const count=short&&!isChild(parent)&&ordinary<1&&startDepth-bits-rate>=106?1:ordinary;
  if(!Number.isSafeInteger(count)||!Number.isSafeInteger(parent.prefix+2*Math.max(1,count)+102000))return;
  let a:C,skip:number,pre:bigint[]|undefined,offset=0;
  if(count>=1){
    a=power(first,lambda,count);skip=parent.prefix+2*count;
  }else{
    const head=isChild(parent)?parent.head:short?approach(parent,startDepth):undefined;
    if(!head)return;
    // A new touch may arrive before the preceding approach has
    // reached its cycle. Advance along that reference, retaining
    // its nonperiodic segment up to the second touch's own return.
    a=head.first;skip=head.prefix;pre=head.values;
    if(a.e>startDepth-(short?106:142))return;
    while(skip<parent.prefix){
      const d=product(a,fix(pre[offset]>>191n,pre[offset+1]>>191n));
      if(d.e>startDepth-156)break;
      a=d;skip++;offset+=2;
    }
  }
  // Keep three extra bits of precision per extra seed bit,
  // covering the earlier derivative, nonlinear orbit, and residual.
  const pad=BigInt(precision*3),T=384n+pad,U=1n<<T,E=864n-T;
  const sh=BigInt(a.e-depth)+T-B,pr=a.x<<sh,pi=a.y<<sh;
  const xr=parent.x>>E,yi=parent.y>>E;
  const frac=T-40n-BigInt(precision),ar=sx<<frac,ai=sy<<frac;
  const orbit=(u:bigint,v:bigint,k:number,save?:bigint[])=>{
    let x=(pr*u-pi*v)>>T,y=(pi*u+pr*v)>>T,d=pr,e=pi;
    for(let i=0;i<=k;i++){
      const flip=(skip+i-parent.prefix)&1;
      const R=flip?-U-xr:xr,S=flip?-yi:yi;
      const r=pre&&skip+i<parent.prefix?pre[offset+2*i]<<pad:R;
      const s=pre&&skip+i<parent.prefix?pre[offset+2*i+1]<<pad:S;
      const a=r+x,b=s+y;
      if(save)save.push(a>>pad,b>>pad);
      if(a*a+b*b>4n*U*U)return {stop:i};
      if(i===k)return {x:a-R,y:b-S,d,e,r:R,s:S};
      const m=(a*d-b*e)>>(T-1n);
      e=(a*e+b*d)>>(T-1n);d=m;
      const z=((a+r)*x-(b+s)*y)>>T;
      y=((a+r)*y+(b+s)*x)>>T;x=z;
    }
  };
  const end=orbit(ar,ai,1536)?.stop;
  if(!end)return;
  // After the last available focus the trial can be much closer
  // to escape. Only the shorter transport needs earlier returns.
  const extra=short&&(ordinary<1||precision>0);
  for(let trial=1;trial<=(extra?16:8);trial++){
    const j=trial<3?3-trial:trial;
    const k=end-j;
    if(k<1)break;
    let u=ar,v=ai;
    for(let step=0;step<16;step++){
      const z=orbit(u,v,k);
      if(!z||z.stop!==undefined)break;
      const {x,y,d,e,r,s}=z;
      // z² + z + c + 1 vanishes at either cycle value. Express it
      // in the displacement x+iy from the exact return at this parity.
      const t=2n*r+U+x,l=2n*s+y;
      const fr=(x*t-y*l)>>T,fi=(x*l+y*t)>>T;
      const mr=((t+x)*d-(l+y)*e)>>T,mi=((t+x)*e+(l+y)*d)>>T;
      const m=mr*mr+mi*mi;
      if(!m)break;
      const du=((fr*mr+fi*mi)<<T)/m,dv=((fi*mr-fr*mi)<<T)/m;
      if((abs(du)+abs(dv)+abs(fr)+abs(fi))<(U>>160n)){
        if(abs(u-ar)+abs(v-ai)>=(U>>15n))break;
        const chain:bigint[]=[];
        orbit(u,v,k,chain);
        const X=r+x,Y=s+y;
        chain.push((-U-X)>>pad,(-Y)>>pad);
        const len=k+9,orbitWords=new Float64Array(4*len);
        for(let i=0;i<chain.length;i++){
          const x=chain[i],hi=Number(x);
          orbitWords[14+i]=hi*2**-384;
          orbitWords[14+i+2*len]=Number(x-BigInt(hi))*2**-384;
        }
        u>>=pad;v>>=pad;
        return {re,im,prefix:skip+k,x:X<<E,y:Y<<E,d:d<<E,e:e<<E,
          code,core:base,depth,
          exits:[{re:parent.re,im:parent.im,depth,rx:u,ry:v},...(!slot&&isChild(parent)?parent.exits:[])],
          head:{prefix:skip,first:a,orbit:orbitWords,values:chain},rx:u,ry:v};
      }
      u-=du;v-=dv;
      if(abs(u-ar)+abs(v-ai)>(U>>9n))break;
    }
  }
}
export function descend(re:bigint,im:bigint,log:number,short=false,visit?:Visit){
  if(log<=onset&&!short)return;
  const p=origin(re,im,true);
  if(!p)return;
  const base='core' in p?p:stem(p);
  if(!base)return;
  const z=640+shift(log),dx=re-p.re,dy=im-p.im;
  // Preserve the raw aim. The stored Newton seed is only accepted
  // when its solved source is within the usual subpixel window.
  // A pre-chart aim is still on q736. Its available fractional bits
  // and the actual field of view have different exponents.
  const aim=Math.floor(log*Math.LOG2E*Math.LN10);
  const k=Math.max(z-aim,Math.max(size(dx),size(dy))-96);
  const depth=z-k;
  if(depth<(short?736-150:680)||!Number.isSafeInteger(depth))return;
  const s=BigInt(56+k);
  const window=1n<<(T-15n-BigInt(aim-depth));
  const fit=(r:Child|undefined)=>r&&abs(r.rx-(dx<<(T-96n-BigInt(k))))+abs(r.ry-(dy<<(T-96n-BigInt(k))))<window;
  let r=continueTo(base,depth,dx>>s,dy>>s,short,0,visit);
  if(!fit(r)&&short&&log<=onset&&aim-depth>=12){
    const f=aim-depth>60?84:42;
    const v=s-BigInt(f);
    r=continueTo(base,depth,dx>>v,dy>>v,true,f,visit);
  }
  if(!r||!fit(r))return;
  child=r;
  return {re:r.re,im:r.im,log};
}

export function isChild(point:{re:bigint,im:bigint}):point is Child {return "core" in point;}

// A reverse gesture widens the viewport. Step back onto the previous
// return before the old transported disk can grow too large. Convert
// the actual offset, including the camera, and round only at the end.
type Cursor={re:bigint,im:bigint,log:number};
export function widen(a:Cursor,z:number,visit?:Visit):Cursor{
  if(!marked(a.re,a.im))return a;
  const point=readChild(a.re,a.im,true,visit);
  const bits=z>onset?640+shift(z):0;
  if(!point||bits>point.depth-24)return a;
  held=point;
  const q=736+shift(z),s=T+BigInt(shift(z)-shift(a.log));
  let dx=(a.re-point.re)<<s,dy=(a.im-point.im)<<s;
  let re=point.re,im=point.im;
  let block:Child|undefined=point;
  outer:while(block){
    for(const p of block.exits){
      if(bits>p.depth-24)break outer;
      re=p.re;im=p.im;
      dx+=p.rx<<BigInt(q-p.depth);
      dy+=p.ry<<BigInt(q-p.depth);
    }
    if(!marked(re,im))break;
    block=readChild(re,im,true,visit);
    if(!block)throw RangeError("missing signed parent glide");
  }
  if(visit&&!loadAddress(re,im,visit))throw RangeError("missing signed parent glide");
  const round=(x:bigint)=>((abs(x)+(U>>1n))>>T)*(x<0n?-1n:1n);
  return {re:re+round(dx),im:im+round(dy),log:z};
}
