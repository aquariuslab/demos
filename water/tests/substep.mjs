// An optical observation between solves must leave the same endpoint,
// visit, pressure and heat as the original uninterrupted operation.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
function world(){
 const m=new WebAssembly.Instance(mod).exports
 m.ss_v12_init()
 const f=new FluidKernel()
 f.setVolumeScale(1.54,3);f.initContainedWater('tumbler')
 f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
 return {m,f}
}
function plate({m,f},pose,t){
 const p=f.profile,u=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 u.set([1,1170,2532,f.simTime+t/60,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*f.parcelSpacing,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,pose[0],pose[2]])
 u[48]=pose[1];u[49]=pose[3]
 const ptr=m.ss_plate_prepare(),lens=new Float32Array(m.memory.buffer,ptr,128)
 A.equal(lens[3],1170);A.equal(lens[7],2532)
 A.ok(lens.every(Number.isFinite))
}
const a=world(),b=world()
let samples=0,oneThird=0
function same(){
 const {m,f}=a
 A.equal(m.ss_v12_exposed(),0)
 A.equal(m.ss_v12_resume(),-1)
 A.equal(f.stateDigest(),b.f.stateDigest())
 A.equal(f.workingSlabBytes,b.f.workingSlabBytes)
 A.equal(m.ss_visit_bytes(),b.m.ss_visit_bytes())
 A.equal(m.ss_rod_head(),b.m.ss_rod_head())
 A.deepEqual(f.viscousHeat,b.f.viscousHeat)
}
const original=a.f.stateDigest()
for(const {f} of [a,b]){
 f.setContact(10n**24n-2n,37);f.setContact(10n**24n-4n,19)
 f.triggerPourImpulse(1.29)
}
for(let i=0;i<150;i++){
 if(i===19)for(const {f} of [a,b]){f.direct=true;f.liftTarget=f.liftY+.111}
 const start=a.f.px.slice()
 let centre
 const sample=(fraction,pose)=>{
  A.ok(a.m.ss_v12_exposed()>=1);A.ok(fraction>0&&fraction<1)
  if(fraction<.5)oneThird++
  centre=a.f.px.slice()
  A.notDeepEqual(start,centre)
  plate(a,pose,fraction)
  samples++
  if(i===45)throw Error('interrupted exposure')
 }
 if(i===45)A.throws(()=>a.f.stepForward(true,sample),/interrupted exposure/)
 else A.ok(a.f.stepForward(true,sample))
 b.f.stepForward(true)
 if(centre)A.notDeepEqual(centre,b.f.px)
 same()
}
A.equal(samples,150);A.ok(oneThird)
const last=a.f.stateDigest()
for(const n of [-152,152]){
 for(const {f} of [a,b])f.stepExact(n)
 same()
 A.equal(a.f.stateDigest(),n<0?original:last)
}
console.log({original,last,samples,oneThird,bytes:a.m.memory.buffer.byteLength})

// In flight a fragment can change the velocity bound between the two
// observations. Both halves use the subdivision of the initial state.
{
 const live=world(),control=world()
 for(const {f} of [live,control]){
  f.liftY=f.liftTarget=1.1
  for(let j=0;j<f.count;j++){
   f.py[j]+=f.liftY
   f.vx[j]=4.75;f.vy[j]=-4.85;f.vz[j]=.87
  }
  f.body.set([4.75,-4.85,.87,4.5,1])
  f.resetXorRingAtCurrentState()
 }
 const {f,m}=live
 const dates=[f.stateDigest()],cuts=new Set()
 const words=x=>new Uint32Array(x.memory.buffer,x.ss_n2_state(),x.ss_n2_words())
 let before=0,after=0
 const compare=()=>{
  A.equal(m.ss_v12_exposed(),0)
  A.equal(m.ss_v12_resume(),-1)
  A.deepEqual(words(m),words(control.m))
  A.equal(m.ss_visit_bytes(),control.m.ss_visit_bytes())
  A.equal(f.interactions,control.f.interactions)
  A.equal(f.stateDigest(),control.f.stateDigest())
 }
 for(let i=0;i<64;i++){
  const emit=(fraction,pose)=>{
   A.equal(fraction,.5)
   const cut=m.ss_v12_exposed()
   A.ok(cut>0)
   cuts.add(cut)
   if(f.fragmentCount)after++;else before++
   plate(live,pose,fraction)
   if(i===25)throw Error('flight interrupted')
  }
  if(i===25)A.throws(()=>f.stepForward(true,emit),/flight interrupted/)
  else A.ok(f.stepForward(true,emit))
  A.ok(control.f.stepForward(true))
  compare()
  dates.push(f.stateDigest())
 }
 A.ok(before&&after)
 A.equal(before+after,64)
 A.ok(cuts.size>1)
 for(const dir of [-1,1])for(let i=1;i<=64;i++){
  f.stepExact(dir);control.f.stepExact(dir)
  compare()
  A.equal(f.stateDigest(),dates[dir<0?64-i:i])
 }
 console.log({before,after,cuts:[...cuts],returns:128})
}
