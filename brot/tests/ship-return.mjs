// test a sustained ship grip in the real controller, wasm visit and optical command.
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {Worker} from 'node:worker_threads'
import {buildSync} from 'esbuild'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_brot.wasm'))
const bytes=48*1024*1024, width=430,height=931,dpr=3
const rect={left:0,top:0,width,height,bottom:height}
const canvas=()=>({getContext:key=>key==='2d'?{}:null,
  getBoundingClientRect:()=>rect,addEventListener(){},removeEventListener(){},setPointerCapture(){}})
globalThis.Worker=Worker
globalThis.innerHeight=height
globalThis.window=new EventTarget();window.devicePixelRatio=dpr
globalThis.document=Object.assign(new EventTarget(),{baseURI:'file:///'})
globalThis.history={state:null,replaceState(s){this.state=structuredClone(s)}}
globalThis.performance={now:()=>1000,timeOrigin:1000}
let caps
async function open(){
  const instance=new WebAssembly.Instance(mod),m=instance.exports
  m.memory.grow((bytes-m.memory.buffer.byteLength)/65536)
  window.__aquariusStage={acquire:()=>({mod,instance,bytes:{attached:true}})}
  // a fresh module forces the destination to recover its branch from the saved words.
  const bundle=buildSync({stdin:{resolveDir:process.cwd()+'/src/engine',contents:"export * from './BrotComputerApp';export * from './powerMap';export * from './landmarks'",loader:'ts'},bundle:true,
    write:false,format:'cjs',define:{'import.meta.env':'{"VITE_PROGRAM_SRI":"test"}'}})
  const module={exports:{}}
  Function('module','exports',bundle.outputFiles[0].text)(module,module.exports)
  const a=new module.exports.BrotComputerApp({brotCanvas:canvas(),computerCanvas:canvas()})
  await Promise.resolve()
  assert(a.pool.isWasmReady)
  caps=module.exports
  return a
}

const finger=(x,y)=>({button:0,pointerId:1,pointerType:'touch',clientX:x*width,clientY:y*height})
// independent root solve. the derivative here comes from four displacements.
// each sampled parameter then runs all steps from z0=0.
const Q=4096n,U=1n<<Q
const abs=x=>x<0n?-x:x
function run(n,a,b,solve=false){
 let x=0n,y=0n
 for(let i=0;i<=n;i++){
  if(x*x+y*y>4n*U*U)return i
  const r=x,s=y
  x=((r*r-s*s)>>Q)+a;y=((abs(r*s)*2n)>>Q)+b
  if(solve&&i===n)return [x-r,y-s]
 }
 return n
}
function root(p,a=p.re<<(Q-736n),b=p.im<<(Q-736n)){
 const gain=p.path?.last.e||64
 const n=p.prefix,delta=1n<<((Q-BigInt(gain))/2n)
 const x0=a,y0=b
 const f=(x,y)=>run(n,x,y,true)
 for(let j=0;j<6;j++){
   const [u,v]=f(a,b)
   if(abs(u)+abs(v)<1n<<BigInt(gain+20))break
   const [xx,xy]=f(a+delta,b),[yx,yy]=f(a,b+delta)
   const [rx,ry]=f(a-delta,b),[sx,sy]=f(a,b-delta)
   const A=xx-rx,C=xy-ry,B=yx-sx,D=yy-sy
   const det=A*D-B*C
   a-=2n*delta*(D*u-B*v)/det;b-=2n*delta*(A*v-C*u)/det
 }
 const [u,v]=f(a,b),err=Number(Q)-(abs(u)+abs(v)).toString(2).length
 assert(err>Number(Q)-gain-100)
 if(p.path){
  const precision=Number(Q)-(abs(a-x0)+abs(b-y0)).toString(2).length-p.path.depth
  assert(precision>=146)
  return {a,b,err}
 }
 const round=x=>(x+(1n<<(Q-737n)))>>(Q-736n)
 assert.equal(round(a),p.re);assert.equal(round(b),p.im)
 return {a,b,err}
}
function sample(a,p,camera,px,py,u){
 const n=u[60]+u[8],zoom=a.log10Zoom,H=a.backingH,W=a.backingW
 const {mant,exp}=caps.computePixelScaleExp(a.family,width,height,H,zoom,zoom>208?a.visit.ex.br_visit_fraction:undefined)
 const unit=BigInt(mant*2**52)<<(Q+BigInt(exp)-53n)
 const dx=BigInt(2*px+1-W)*unit,dy=BigInt(2*py+1-H)*unit
 const shift=Q-736n-BigInt(zoom>208?Math.floor(zoom*Math.LOG2E*Math.LN10)-640:0)
 const cr=(zoom<=208?a.centerReQ<<shift:camera.a+((a.centerReQ-p.re)<<shift))+dx
 const ci=(zoom<=208?a.centerImQ<<shift:camera.b+((a.centerImQ-p.im)<<shift))+dy
 return run(n,cr,ci)
}
function read(a,pts){
 const f=a.buildFrameInput(false),m=a.visit.ex
 a.pool.packUniformsAndRef(a.backingW,a.backingH,f)
 const u=a.pool.uniforms
 new Float64Array(m.memory.buffer,m.ss_brot_uniforms_ptr(),64).set(u);m.ss_brot_prepare_scene();m.ss_plate_refine(1)
 const ptr=m.ss_plate_prepare()
 assert(ptr)
 const lens=new Float32Array(m.memory.buffer,ptr,128),cmd=new Uint32Array(m.memory.buffer,ptr+512,27)
 if(a.log10Zoom>208){
   assert.equal(cmd[0],u[49]?1:0)
   assert.equal(lens[116],1)
   assert.equal(lens[20]+u[55],u[60]+u[28])
   assert.equal(lens[8]+u[55],a.getSnapshot().maxIter)
   assert(lens[21]<0&&lens[21]>-126)
 }
 const got=pts.map(([x,y])=>m.ss_brot_probe_pixel(x,y))
 return {u,got}
}
function rgba(a,p){
 const m=a.visit.ex,mem=m.memory.buffer,stage=new Float64Array(mem,m.ss_brot_uniforms_ptr(),64)
 const side=31
 stage.set([p[0]-15,p[1]-15,side],35)
 const addr=m.ss_v12_rgba_ptr(),lit=m.ss_brot_render_rows(0,side,addr)
 const data=new Uint32Array(mem,addr,side*side)
 const hash=createHash('sha256').update(data).digest('hex').slice(0,16),unique=new Set(data).size
 stage.set([0,0,0],35)
 assert(lit>0&&unique>10)
 return {hash,unique,lit}
}

const a=await open(),c=a.computer
a.setPaused(true);c.due();if(!c.ticks)c.advance()
a.setFamily('burning_ship');c.due=()=>1;c.advance=()=>true;c.untilNextTick=()=>0
const before=a.curState.slice(),begin=a.simStep
const f=v=>finger(279/width,v/height)
const aim=a.pool.aim.bind(a.pool)
let pick,p,ref,held,pts,q,picture
a.pool.aim=(x,y,f)=>{
 const hit=aim(x,y,f)
 if(hit)pick=a.pointAt(hit.u,hit.v)
 return hit
}
a.onPointerDown(f(420));a.tap.t-=500;a.advanceDue();a.onPointerMove(f(275))
const d=a.dive,dates=[207.85,208,209,251,356,513,702,715]
for(let i=0;i<5000&&dates.length;i++){
 a.advanceDue()
 if(d.follow)continue
 const {anchor,targetX:u,y:v}=d
 if(!p){
   p=caps.powerOrigin(caps.powerKind(a.family),anchor.re,anchor.im)
   assert(p)
   const {mant,exp}=caps.computePixelScaleExp(a.family,width,height,a.backingH,pick.log)
   const separation=Number(abs(p.re-pick.re)+abs(p.im-pick.im))*2**(-736-exp)/mant
   assert(separation<.01)
   ref=root(p)
 }
 const at=a.pointAt(u,v)
 assert.equal(at.re,p.re);assert.equal(at.im,p.im)
 if(a.log10Zoom<dates[0])continue
 const W=a.backingW,H=a.backingH
 pts=[[0,0],[1,0],[-2,0],[13,-7],[0,5],[-21,33],[45,200],[-550,444],[200,-1100],[410,90]]
    .map(([x,y])=>[x+Math.floor(u*W),y+Math.floor(v*H)])
 q=read(a,pts)
 assert.deepEqual(q.got,pts.map(([x,y])=>sample(a,p,ref,x,y,q.u)))
 assert(new Set(q.got).size>1)
 picture=rgba(a,pts[0])
 assert.equal(a.visit.ex.memory.buffer.byteLength,bytes)
 held??=a.retainedHistoryBytes
 assert.equal(a.retainedHistoryBytes,held)
 dates.shift()
}
assert.equal(dates.length,0)
a.onPointerUp(f(275))
const final=a.curState.slice(),steps=a.simStep-begin
function replay(b){
 assert.deepEqual(b.curState,final)
 b.stepExact(-steps);assert.deepEqual(b.curState,before)
 b.stepExact(steps);assert.deepEqual(b.curState,final)
 assert.deepEqual(read(b,pts).got,q.got)
 assert.deepEqual(rgba(b,pts[0]),picture)
}
replay(a)
a.saveEntry();assert(history.state?.aqBrot1)
a.dispose();performance.timeOrigin++
let b=await open()
replay(b)
console.log('ship',steps,'signed dates, 80 direct orbits, cold replay',picture)

// grip the selected fold again away from its old centre. some presses end
// inside the approach and the last two pass the inline address capacity.
let u=d.targetX,v=d.y,total=0
for(const [goal,px] of [[721,0],[749,55],[790,-37],[817,48],[828,-60],[841,44],[857,-62],[875,52],[906,-32]]){
 const c=b.computer
 c.due=()=>1;c.advance=()=>true;c.untilNextTick=()=>0
 const press=dy=>finger(u+px/width,v-dy/height)
 const down=press(0),move=press(145)
 b.onPointerDown(down);b.tap.t-=500;b.advanceDue();b.onPointerMove(move)
 const dive=b.dive
 const stepInto=()=>{
   const r=caps.powerOrigin(-2,dive.anchor.re,dive.anchor.im,true)
   if(!r||r.re===p.re&&r.im===p.im)return
   const e=r.path.exits[0],s=Q-640n-BigInt(e.depth)
   assert.equal(e.re,p.re);assert.equal(e.im,p.im)
   ref=root(r,ref.a+(e.u<<s),ref.b+(e.v<<s))
   p=r
 }
 stepInto()
 u=dive.targetX;v=dive.y
 const pts=[[0,0],[1,0],[0,-2],[13,-7],[0,5]].map(([x,y])=>[x+Math.floor(u*b.backingW),y+Math.floor(v*b.backingH)])
 const check=()=>{
   const {u,got}=read(b,pts)
   assert.deepEqual(got,pts.map(([x,y])=>sample(b,p,ref,x,y,u)))
   assert.equal(b.visit.ex.memory.buffer.byteLength,bytes)
   total+=pts.length
   return got
 }
 let held
 for(let i=0;i<540&&b.log10Zoom<goal;i++){
   const gliding=!dive.follow
   b.advanceDue();stepInto()
   const here=b.pointAt(u,v)
   if(!dive.follow){assert.equal(here.re,p.re);assert.equal(here.im,p.im)}
   if(gliding){
     held??=b.retainedHistoryBytes
     assert.equal(b.retainedHistoryBytes,held)
   }
   if(i===0||i===70||i===215)check()
 }
 assert(b.log10Zoom>=goal&&!dive.follow)
 b.onPointerUp(move)
 const state=b.curState.slice(),n=b.simStep-begin
 const got=check(),picture=rgba(b,pts[0])
 b.saveEntry();b.dispose();performance.timeOrigin++
 b=await open();assert.deepEqual(b.curState,state)
 b.stepExact(-n);assert.deepEqual(b.curState,before)
 b.stepExact(n);assert.deepEqual(b.curState,state)
 assert.deepEqual(read(b,pts).got,got)
 assert.deepEqual(rgba(b,pts[0]),picture)
}
console.log('regrips',total,'direct orbits, cold replay at',b.log10Zoom)
b.dispose()
