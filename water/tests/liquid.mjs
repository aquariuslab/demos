// Run the same TypeScript controller and the import-free vessel as the page.
import { readFileSync } from 'node:fs'
import { strict as assert } from 'node:assert'
import { transpile, ModuleKind, ScriptTarget } from 'typescript'
import { createHash } from 'node:crypto'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
f.setVolumeScale(1.54,3)
f.bindMachine(m,mod)
const mean=v=>v.reduce((s,x)=>s+x,0)/v.length
const kinetic=()=>[f.vx,f.vy,f.vz].reduce((e,a)=>e+a.reduce((s,v)=>s+v*v,0)/a.length,0)
const motion=()=>[f.px,f.py,f.pz,f.vx,f.vy,f.vz].map(a=>createHash('sha256').update(a).digest('hex'))
const state=()=>createHash('sha256').update(f.current).digest('hex')
const near=(a,b,eps)=>assert.ok(Math.abs(a-b)<eps,JSON.stringify({a,b,eps}))
const g=9.80665
for(const form of ['tumbler','goblet','bowl','flask']){
  f.initContainedWater(form)
  const p=f.profile,h=p.base+(p.height-p.base)*(form==='bowl'?.72:form==='flask'?.64:.78)
  const d=f.parcelSpacing
  f.stepExact(180)
  const top=f.py.slice().sort()[Math.floor(.99*f.count)]+.5*d
  assert.equal(f.getParcelCounts().spilledParcels,0)
  near(top,h,d)
  const speed=Math.sqrt(kinetic())
  assert(speed<.05)
  const before=motion(),y=mean(f.py),v=mean(f.vy),saved=state()
  f.setContainer('open')
  assert.deepEqual(motion(),before)
  assert.equal(f.parcelSpacing,d)
  assert.equal(f.getParcelCounts().spilledParcels,f.count)
  const dt=4/60
  f.stepExact(4)
  const sag=y-mean(f.py)+v*dt
  const velocity=mean(f.vy)
  near(sag,.5*g*dt*dt,.0005)
  near(velocity,v-g*dt,.012)
  const after=state()
  f.stepExact(-5)
  assert.equal(state(),saved)
  f.stepExact(5)
  assert.equal(state(),after)
  console.log({form,markers:f.count,h,top,speed,sag,velocity,spacing:d})
}
f.initContainedWater('tumbler')
f.stepExact(50)
f.triggerPourImpulse(1.34)
f.stepExact(15)
assert.equal(f.getParcelCounts().spilledParcels,0)
assert(Math.sqrt(kinetic())<2)
const upright=state()
f.stepExact(130)
assert(f.getParcelCounts().spilledParcels>f.count/2)
const spill=state()
f.stepExact(-130)
assert.equal(state(),upright)
f.stepExact(130)
assert.equal(state(),spill)
console.log('passed controlled pour, delayed outflow and exact checkpoint replay')
