// Native signed phase versus the original direct mathematical evaluation.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile,ModuleKind,ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'public/space/softspace_vessel12.wasm'))
const code=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(code).toString('base64'))
const words=a=>new Uint32Array(a.buffer,a.byteOffset,a.length)
let comparisons=0,edits=0
for(const [volume,tier,form] of [[1,1,'tumbler'],[1.54,2,'goblet'],[.85,3,'flask'],[1.42,3,'bowl']]){
  const f=new FluidKernel(),m=new WebAssembly.Instance(mod).exports
  m.ss_v12_init()
  f.setVolumeScale(volume,tier)
  f.initContainedWater(form)
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  const x=f.px.slice(),y=f.py.slice(),vy=f.vy.slice()
  const p=f.profile,omega=Math.sqrt(9.80665*1.841/p.rRim),dt=1/60
  const bytes=m.ss_visit_bytes(),start=f.stateDigest()
  const go=t=>f.stepExact(t-f.simStep)
  for(const t of [0,-1,-2,-3,-8,-9,-20,-120,-777,-1024,-2048000000,-2048000007,-2048000000,-777,-34,-2,-1,0,-12,-65,0]){
    go(t)
    const refY=y.slice(),refVy=vy.slice()
    const s=Math.sin(omega*(t*dt)),c=Math.cos(omega*(t*dt))
    if(t)for(let i=0;i<x.length;i++){
      const h=(y[i]-p.base)/p.height
      const amp=.088*x[i]*h
      refY[i]+=amp*(1-c)
      refVy[i]=amp*omega*s
    }
    A.equal(f.simStep,t)
    A.deepEqual(words(f.py),words(refY))
    A.deepEqual(words(f.vy),words(refVy))
    A.deepEqual(f.previous,f.current)
    A.equal(m.ss_visit_bytes(),bytes)
    ++comparisons
  }
  A.equal(f.stateDigest(),start)
  // The live perturbation and the independent previous basis must
  // both return, even when they differ on entry.
  go(-21)
  const prior=f.previous.slice()
  for(const a of [f.px,f.py,f.vy,f.vz]){
    const bits=words(a)
    for(let i=0;i<bits.length;i+=41){bits[i]^=1;++edits}
  }
  const changed=f.current.slice()
  go(-137);go(-21)
  A.deepEqual(f.current,changed)
  A.deepEqual(f.previous,prior)
  console.log({form,comparisons,edits,bytes})
}
