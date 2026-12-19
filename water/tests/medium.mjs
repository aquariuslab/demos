import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
f.setVolumeScale(1.54,3)
// The outer camera and refracted light read the same committed columns,
// on both sides of a spill and on the way back to the start.
let reductions=0,free=0,contained=0,changes=0
function light(strength){
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 const p=f.profile
 uniform.fill(0)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*f.parcelSpacing,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[44]=strength;uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 A.equal(uniform[44],Math.fround(strength<0?.018:strength))
 const [at,w,h,d,c]=new Uint32Array(m.memory.buffer,ptr+512+7*4,5)
 A.equal(c,4)
 return createHash('sha256').update(new Uint8Array(m.memory.buffer,at,w*h*d*c*4)).digest('hex')
}
function check(){
 const before=f.stateDigest()
 let sum=0
 for(let i=0;i<f.count;i++)sum+=f.px[i]*f.px[i]+f.pz[i]*f.pz[i]
 A.equal(f.radialSpread,Math.max(0,Math.sqrt(2*sum/f.count)-Math.max(f.profile.rBase,f.profile.rRim)))
 reductions++
 const a=light(-1)
 A.equal(a,light(.018))
 if(f.getParcelCounts().spilledParcels){
  free++
  if(a!==light(.0018))changes++
 }else contained++
 A.equal(f.stateDigest(),before)
 return [before,a,f.radialSpread]
}
for(const form of ['tumbler','bowl','flask','goblet']){
 f.initContainedWater(form);f.stepExact(3)
 check()
 f.triggerPourImpulse(1.29)
 const dates=new Map()
 let t=0
 for(const n of [1,35,80,113,144,207,260,207,144,113,80,35,1]){
  f.stepExact(n-t);t=n
  const sample=check()
  if(dates.has(t))A.deepEqual(sample,dates.get(t))
  else dates.set(t,sample)
 }
}
A.ok(free>0&&contained>0&&changes>0)
console.log({reductions,free,contained,changes})
