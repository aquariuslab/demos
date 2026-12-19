import {wordsToQ736} from "./landmarks"
import {shift} from "./returnMap"
// The ship follows (x²-y², |2xy|)+c. Keep both real columns of
// dFⁿ/dc. The second row changes sign in the two folded quadrants.
import type {FractalFamilyId} from "./landmarks"
const Q=864n,U=1n<<Q,G=128n,span=1n<<136n
const abs=(x:bigint)=>x<0n?-x:x
const rounded=(x:bigint)=>(x+(1n<<(G-1n)))>>G
export function powerKind(f:FractalFamilyId){
 switch(f){
   case "burning_ship": return -2;
   case "mandelbrot": return 1;
   case "tricorn": return 2;
   case "multibrot": return 3;
   case "julia": return 4;
   case "newton": return 7;
   case "nebulabrot": return 8;
   case "buddhabrot": return 9;
 }
}
export function isShipPowerKind(f:FractalFamilyId){
 return powerKind(f)===-2;
}
type J=[bigint,bigint,bigint,bigint]
type Root={re:bigint,im:bigint,kind:number,prefix:number,x:bigint,y:bigint,j:J,m:J,path?:Trail}
let held:Root|undefined
function trace(a:bigint,b:bigint,last:number,detect=false){
 let x=0n,y=0n,r=0n,s=0n,t=0n,u=0n
 for(let n=0;n<=last;n++){
   const z=(x*x-y*y)>>Q;let w=(x*y)>>(Q-1n)
   let A=2n*x,B=-2n*y,C=-B,D=A
   if(w<0n){w=-w;C=-C;D=-D}
   const nx=z+a,ny=w+b
   const nr=U+((A*r+B*t)>>Q),ns=(A*s+B*u)>>Q
   const nt=(C*r+D*t)>>Q,nu=U+((C*s+D*u)>>Q)
   const gain=abs(nr)+abs(ns)+abs(nt)+abs(nu)
   if(x*x+y*y>4n*U*U||gain>(U<<512n))return {stop:n}
   if(detect&&n>=3&&((abs(nx-x)+abs(ny-y))<<575n)<gain+U)return {near:n}
   if(n===last)return {x,y,j:[r,s,t,u] as J,m:[A,B,C,D] as J,
     f:nx-x,g:ny-y,p:nr-r,q:ns-s,h:nt-t,k:nu-u}
   x=nx;y=ny;r=nr;s=ns;t=nt;u=nu
 }
}
function solve(kind:number,re:bigint,im:bigint,prefix:number,window:bigint):Root|undefined{
 let a=re<<G,b=im<<G
 for(let pass=0;pass<16;pass++){
   const v=trace(a,b,prefix)
   if(v?.x===undefined)return
   const {x,y,j,m,f,g,p,q,h,k}=v
   const den=p*k-q*h
   if(!den)return
   const dx=((k*f-q*g)<<Q)/den,dy=((p*g-h*f)<<Q)/den
   if(abs(dx)+abs(dy)<=16n){
     if(abs(f)+abs(g)>U>>224n||m[0]*m[0]+m[2]*m[2]<=BigInt(kind*kind)*U*U)return
     const cr=rounded(a),ci=rounded(b)
     if(abs(cr-re)+abs(ci-im)>=window)return
     return {re:cr,im:ci,kind,prefix,x,y,j,m}
   }
   a-=dx;b-=dy
   if(abs(a-(re<<G))+abs(b-(im<<G))>window<<(G+4n))return
 }
}
function locate(kind:number,re:bigint,im:bigint){
 const n=trace(re<<G,im<<G,768,true)?.near
 if(!n)return
 const first=solve(kind,re,im,n,span*2n)
 if(first)return solve(kind,first.re,first.im,n,span)
}
// A Q736 return owns a 136-bit neighbourhood. Once the field fits
// there, use its tangent for the optics, even while the camera still
// uses absolute Q736 coordinates. A cold visit recovers the same root.
export function powerLens(f:FractalFamilyId,log:number,re:bigint,im:bigint) {
 const kind=powerKind(f)
 if(kind!==-2 || log*Math.LOG2E*Math.LN10<=736-136)return
 return powerOrigin(kind,re,im,true)
}
export function powerOrigin(kind:number,re:bigint,im:bigint,cold=false):Root|undefined{
 if(kind!==-2)return
 if(marked(re,im))return child(re,im,cold)
 if(held&&held.kind===kind&&abs(re-held.re)<span&&abs(im-held.im)<span)return held
 if(!cold)return
 const p=locate(kind,re,im)
 if(p&&abs(re-p.re)<span&&abs(im-p.im)<span)return held=p
}
export function powerAcquire(kind:number,re:bigint,im:bigint,log:number){
 if(kind!==-2||log<5||log>145)return
 const window=1n<<BigInt(736-Math.floor(log*Math.LOG2E*Math.LN10)-15)
 const end=trace(re<<G,im<<G,768)?.stop
 if(!end)return
 for(const n of [2,1,3,4]){
   const t=solve(kind,re,im,end-n,window)
   if(!t)continue
   const q=locate(kind,t.re,t.im)
   if(q&&t.re===q.re&&t.im===q.im){
     held=q
     return {re:q.re,im:q.im,log}
   }
 }
}

// A two-column product has one shared binary exponent. At a fixed
// point the exact parameter derivative after k turns is
// L^k (D + (L-I)^-1) - (L-I)^-1. Transport only the first term
// once the remaining pixel translation lies below optical precision.
type Matrix={v:J,e:number}
function normal(m:J,e:number):Matrix {
 const k=Math.max(...m.map(x=>abs(x).toString(2).length))-1
 return {v:m.map(x=>x>>BigInt(k-192)) as J,e:e+k}
}
function product(x:Matrix,y:Matrix){
 const [a,b,c,d]=x.v,[r,s,t,u]=y.v
 return normal([a*r+b*t,a*s+b*u,c*r+d*t,c*s+d*u],x.e+y.e-384)
}
function tangent(p:Root){
 const [a,b,c,d]=p.m,[r,s,t,u]=p.j
 const det=(a-U)*(d-U)-b*c
 const h=(v:bigint)=>(v<<(Q+Q))/det
 const D=normal([r+h(d-U),s-h(b),t-h(c),u+h(a-U)],-864)
 const L=normal(p.m,-864)
 const rate=Math.log2(Math.hypot(Number(a),Number(c)))-864
 return {L,D:p.path?.last??D,rate}
}
let prior:Root,transfer:ReturnType<typeof tangent>
export function powerSkip(p:Root,re:bigint,im:bigint,shift:number,mant:number,exp:number,w:number,h:number){
 if(prior!==p){transfer=tangent(p);prior=p}
 const {D,rate}=transfer
 const unit=2**(-736-shift-exp)/mant
 const x=Number(re-p.re)*unit,y=Number(im-p.im)*unit
 const radius=w+h+Math.abs(x)+Math.abs(y)
 const k=entry(p,-exp-Math.log2(radius)-113,D.e,rate)
 if((!p.path&&k<1)||!Number.isSafeInteger(p.prefix+k+100000))throw RangeError("outside power return")
 return {k,radius}
}
function entry(p:Root,limit:number,gain:number,rate:number){
 if(!p.path||gain<=limit)return Math.floor((limit-gain)/rate)
 const d=p.path.columns
 let j=0
 while(j+1<d.length&&d[j+1].e<=limit)j++
 if(d[j].e>limit+7)throw RangeError("outside ship approach")
 return j+1-d.length
}
export function powerMap(out:Float64Array,p:Root,re:bigint,im:bigint,shift:number){
 const mant=out[15],exp=out[16]
 const {k,radius}=powerSkip(p,re,im,shift,mant,exp,out[2],out[3])
 const {D,L,rate}=transfer
 const at=(j:number)=>j<0?p.path!.columns[p.path!.columns.length-1+j]:advance(D,j,L)
 const a=at(k),scale=BigInt(mant*2**52)
 if(k<0)out[49]=p.path!.columns.length+k
 const split=(i:number,j:number,q:bigint,e:number)=>{
   const hi=Number(q),s=2**e
   out[i]=hi*s;out[j]=Number(q-BigInt(hi))*s
 }
 for(let i=0;i<4;i++)split(56+i,39+i,a.v[[0,2,1,3][i]]*scale,-244)
 split(43,45,p.x,-864);split(44,46,p.y,-864)
 const px=(d:bigint)=>(d<<BigInt(244-736-shift-exp))/scale
 split(61,47,px(re-p.re),-192);split(62,48,px(im-p.im),-192)
 out[50]=exp+a.e
 // The two-float lens can start later than the two-double probe.
 // Start the nonlinear expression on a disk of order 2^-62.
 const later=k<0?entry(p,-exp-Math.log2(radius)-62,D.e,rate)-k:Math.floor((-exp-Math.log2(radius)-62-a.e)/rate)
 const glass=k<0?at(k+later):advance(a,later,L)
 for(let i=0;i<4;i++)out[23+i]=Number(glass.v[[0,2,1,3][i]])*mant*2**-192
 out[27]=exp+glass.e;out[28]=later
 const skip=p.prefix+k
 out[60]=skip;out[63]=-1
 const core=p.path?.core??p
 out[4]=Number(core.re)*2**-736;out[5]=Number(core.im)*2**-736
 out[8]=Math.max(2048,out[8]-skip);out[16]=-1024
 return skip
}
function advance(a:Matrix,n:number,b:Matrix){
 for(let i=n;i>0;i=Math.floor(i/2)){
  if(i%2)a=product(b,a)
  if(i>1)b=product(b,b)
 }
 return a
}
const T=640n,V=1n<<T
function attempt(p:Root,depth:number,ax:bigint,ay:bigint){
 const {L,D,rate}=tangent(p)
 const count=Math.floor((depth-D.e-172)/rate)
 let head:Matrix,skip:number
 let x0=p.x>>(Q-T),y0=p.y>>(Q-T)
 if(count<1){
   if(!p.path)return
   const q=p.path
   let j=0
   while(j+1<q.columns.length&&q.columns[j+1].e<=depth-172)j++
   head=q.columns[j];skip=q.head+j
   if(head.e>depth-158)return
   x0=q.states[j*2];y0=q.states[j*2+1]
 }else{head=advance(D,count,L);skip=p.prefix+count}
 if(!Number.isSafeInteger(skip+105000))return
 const r=p.x>>(Q-T),s=p.y>>(Q-T)
 const cr=r-((r*r-s*s)>>T),ci=s-(abs(r*s)>>(T-1n))
 const [a,b,c,d]=head.v.map(q=>q<<BigInt(head.e-depth+Number(T)-192))
 const columns:Matrix[]=[],states:bigint[]=[]
 const orbit=(u:bigint,v:bigint,k:number,record=false)=>{
   let x=x0+((a*u+b*v)>>T),y=y0+((c*u+d*v)>>T)
   let xx=a,xy=b,yx=c,yy=d
   for(let n=0;n<=k;n++){
    if(x*x+y*y>4n*V*V)return {stop:n}
    if(record){states.push(x,y);columns.push(normal([xx,xy,yx,yy],depth-Number(T)))}
    if(n===k)return {x:x-r,y:y-s,xx,xy,yx,yy}
    const h=x*y
    const nx=cr+((x*x-y*y)>>T),ny=ci+(abs(h)>>(T-1n))
    const e=(x*xx-y*yx)>>(T-1n),f=(x*xy-y*yy)>>(T-1n)
    yx=(x*yx+y*xx)>>(T-1n); yy=(x*yy+y*xy)>>(T-1n)
    if(h<0n){yx=-yx;yy=-yy}
    xx=e;xy=f;x=nx;y=ny
   }
 }
 const end=orbit(ax,ay,1024)?.stop
 if(!end)return
 for(const j of [1,2,3,4,5,6,7,8,9,10,11,12]){
   const n=end-j
   if(n<=0)break
   let u=ax,v=ay
   for(let i=0;i<18;i++){
    const z=orbit(u,v,n)
    if(z?.x===undefined)break
    const {x,y,xx,xy,yx,yy}=z
    const det=xx*yy-xy*yx
    if(!det)break
    const dx=((yy*x-xy*y)<<T)/det,dy=((xx*y-yx*x)<<T)/det
    if(abs(dx)+abs(dy)+abs(x)+abs(y)<V>>360n){
       if(abs(u-ax)+abs(v-ay)>V>>15n)break
       orbit(u,v,n,true)
       return {states,columns,n,u,v,skip,gain:normal([xx,xy,yx,yy],depth-Number(T))}
    }
    u-=dx;v-=dy
    if(abs(u-ax)+abs(v-ay)>V>>8n)break
   }
 }
 return {end}
}

// A chart is encoded in the existing two Q words. The bottom 116 bits
// still move with the camera. Recover each new root from the sampled
// offset, its binary order and the signed address of the previous one.
type Exit={re:bigint,im:bigint,depth:number,u:bigint,v:bigint}
type Trail={core:Root,code:bigint,depth:number,head:number,orbit:Float64Array,columns:Matrix[],states:bigint[],exits:Exit[],last:Matrix}
type Visit=()=>Uint32Array|undefined
type Index={has(i:number):boolean}
const tag=1n<<767n,field=1n<<116n,mask=(tag-1n)>>116n
const marked=(x:bigint,y:bigint)=>x>=tag&&x<2n*tag&&y>=tag&&y<2n*tag
const width=(x:bigint)=>abs(x).toString(2).length
const signed=(v:bigint,n:number)=>BigInt.asIntN(n,v)
const bits=182n,low=(1n<<bits)-1n
function header(code:bigint){return (code&1023n)===1n?224n:20n+2n*(code&1023n)}
function baseCode(p:Root){
 const n=BigInt(44+tangent(p).D.e)
 for(let size=n;size<=620n;size+=32n){
   const trim=740n-size
   const code=size|(BigInt(p.prefix)<<10n)|
     (BigInt.asUintN(Number(size),p.re>>trim)<<20n)|
     (BigInt.asUintN(Number(size),p.im>>trim)<<(20n+size))
   const q=baseOrigin(code)
   if(q&&q.re===p.re&&q.im===p.im)return code
 }
}
function baseOrigin(code:bigint){
 const n=code&1023n,trim=740n-n,prefix=Number(code>>10n&1023n)
 if(n<2n||n>620n||prefix>768)return
 const re=signed(code>>20n,Number(n))<<trim,im=signed(code>>(20n+n),Number(n))<<trim
 const q=solve(-2,re,im,prefix,4n<<trim)
 if(q)return solve(-2,q.re,q.im,prefix,span)
}
function raw(re:bigint,im:bigint){return ((re>>116n)&mask)|(((im>>116n)&mask)<<651n)}
function glide(v:Uint32Array,i:number){
 if(i<12||i+79>v.length||v[i+5]>>>29!==3)return
 const re=wordsToQ736(v,i+27),im=wordsToQ736(v,i+52)
 if(marked(re,im))return {re,im}
}
function address(p:Root,token:bigint,visit?:Visit,slot=0){
 const parent=p.path?.code??baseCode(p)
 if(!parent)return
 const n=header(parent),code=(parent&((1n<<n)-1n))|(((parent>>n)<<bits|token)<<n)
 if(!(code>>1302n))return code
 if(!p.path)return
 const v=visit?.()
 if(v&&!slot)for(let i=v[1];i>=12&&i<v.length&&v[i]<i;i=v[i]){
   const q=glide(v,i)
   if(q?.re===p.re&&q.im===p.im){slot=i;break}
 }
 if(slot)return 1n|(BigInt(slot)<<10n)|(((parent>>n)&low)<<42n)|(token<<224n)
}
let current:Root|undefined,previous:Root|undefined
function latch(q:Root){
 previous=current;current=q;return q
}
function child(re:bigint,im:bigint,cold:boolean,visit?:Visit,checked?:Index){
 const x=(re&-field)+(field>>1n),y=(im&-field)+(field>>1n)
 if(!checked){
   if(current&&current.re===x&&current.im===y)return current
   if(previous&&previous.re===x&&previous.im===y)return previous
 }
 if(!cold)return
 let code=raw(x,y),fence=Infinity
 const list=[code]
 if((code&1023n)===1n){
   const v=visit?.()
   if(!v)return
   while((code&1023n)===1n){
    const slot=Number((code>>10n)&0xffffffffn)
    if(slot>=fence||(checked&&!checked.has(slot)))return
    const a=glide(v,slot)
    if(!a)return
    const parent=raw(a.re,a.im)
    if(((parent>>header(parent))&low)!==((code>>42n)&low))return
    list.push(parent);code=parent;fence=slot
   }
 }
 let p=baseOrigin(code)
 if(!p)return
 while(list.length){
   const block=list.pop()!,tokens=[]
   let slot=(block&1023n)===1n?Number((block>>10n)&0xffffffffn):0
   for(let w=block>>header(block);w;w>>=bits)tokens.push(w&low)
   while(tokens.length){
    const t=tokens.pop()!
    const point:Root|undefined=makeChild(p,t,undefined,slot)
    if(!point)return
    p=point;slot=0
   }
   if(p.path?.code!==block)return
 }
 if(p.re===x&&p.im===y)return latch(p)
}
export function powerLoad(x:bigint,y:bigint,visit:Visit,checked?:Index){
 return !marked(x,y)||!!child(x,y,true,visit,checked)
}
function makeChild(p:Root,token:bigint,visit?:Visit,slot=0){
 const depth=Number(token>>130n)
 if(depth<640||!Number.isSafeInteger(depth+104000))return
 const a=signed(token>>65n,65)<<(T-64n),b=signed(token,65)<<(T-64n)
 const hit=attempt(p,depth,a,b)
 if(hit?.u===undefined)return
 const code=address(p,token,visit,slot)
 if(!code)return
 const re=tag|((code&mask)<<116n)|(field>>1n),im=tag|((code>>651n)<<116n)|(field>>1n)
 const {states,columns,u,v,gain,n,skip}=hit
 const count=n+1,orbit=new Float64Array(4*count)
 for(let j=0;j<2*count;j++){
   const q=states[j],hi=Number(q)
   orbit[j]=hi*2**-Number(T);orbit[j+2*count]=Number(q-BigInt(hi))*2**-Number(T)
 }
 const core=p.path?.core??p
 const exits=[{re:p.re,im:p.im,depth,u,v},...((code&1023n)!==1n&&p.path?p.path.exits:[])]
 return {...core,re,im,prefix:skip+n,path:{code,core,depth,head:skip,orbit,states,columns,exits,last:gain}}
}
export function powerDescend(re:bigint,im:bigint,log:number,visit:Visit){
 const p=powerOrigin(-2,re,im,true)
 if(!p||log<=208)return
 const x=re-p.re,y=im-p.im
 const k=Math.max(0,width(x)-96,width(y)-96)
 const depth=Math.floor(log*Math.LOG2E*Math.LN10)-k
 if(k>19||depth<640)return
 const s=BigInt(k+32)
 const t=BigInt(depth)<<130n|BigInt.asUintN(65,x>>s)<<65n|BigInt.asUintN(65,y>>s)
 const q=makeChild(p,t,visit)
 if(!q)return
 const {u,v}=q.path.exits[0]
 const r=T-96n-BigInt(k)
 if(abs(u-(x<<r))+abs(v-(y<<r))>=V>>BigInt(15+k))return
 latch(q)
 return {re:q.re,im:q.im,log}
}
type Cursor={re:bigint,im:bigint,log:number}
export function powerWiden(a:Cursor,z:number,visit:Visit){
 if(!marked(a.re,a.im))return a
 const p=child(a.re,a.im,true,visit)
 const order=z>208?640+shift(z):0
 if(!p?.path||order>p.path.depth-24)return a
 let x=a.re,y=a.im
 const q=736+shift(z),s=T+BigInt(shift(z)-shift(a.log))
 let dx=(x-p.re)<<s,dy=(y-p.im)<<s,block:Root|undefined=p
 outer:while(block?.path){
   for(const e of block.path.exits){
     if(order>e.depth-24)break outer
     x=e.re;y=e.im
     dx+=e.u<<BigInt(q-e.depth);dy+=e.v<<BigInt(q-e.depth)
   }
   if(!marked(x,y))break
   block=child(x,y,true,visit)
   if(!block)throw RangeError("missing ship return")
 }
 if(marked(x,y)&&!child(x,y,true,visit))throw RangeError("missing ship return")
 const round=(v:bigint)=>((abs(v)+(V>>1n))>>T)*(v<0n?-1n:1n)
 return {re:x+round(dx),im:y+round(dy),log:z}
}
