// Pass a directory with the previous fluidKernel.ts and softspace_vessel12.wasm.
import {readFileSync as read} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
import {createHash} from 'node:crypto'
const digest=(...a)=>{const h=createHash('sha256');for(const x of a)h.update(x);return h.digest('hex')}
async function loaded(root){
 const mod=new WebAssembly.Module(read(root+'softspace_vessel12.wasm'))
 const ts=root==='public/space/'?'src/engine/fluidKernel.ts':root+'fluidKernel.ts'
 const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(transpile(read(ts,'utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})).toString('base64'))
 return (tier,form,scale)=>{
   const f=new FluidKernel(),m=new WebAssembly.Instance(mod).exports
   m.ss_v12_init()
   f.setVolumeScale(scale,tier)
   f.initContainedWater(form)
   f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
   const state=()=>({t:f.simStep,current:digest(f.current),prev:digest(f.previous),lattice:digest(f.latField,f.latMom),
     rod:digest(new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)),head:m.ss_rod_head(),count:m.ss_mark_count(),epoch:f.latEpoch,form:f.containerForm})
   const jump=t=>f.stepExact(t-f.simStep)
   return {f,m,state,jump}
 }
}
const a=await loaded(process.argv[2]+'/'),b=await loaded('public/space/')
let checks=0
for(const [scale,tier,form] of [[1,1,'tumbler'],[1.54,2,'goblet'],[.85,3,'flask'],[1.42,3,'bowl']]){
 const x=a(tier,form,scale),y=b(tier,form,scale)
 for(const t of [0,-1,-2,-3,-8,-9,-20,-120,-777,-1024,-2048000000,-2048000007,-2048000000,-777,-34,-2,-1,0,-12,-65,0]){
   x.jump(t);y.jump(t)
   A.deepEqual(y.state(),x.state(),form+' '+t)
   checks++
 }
 console.log(form,checks,x.m.ss_visit_bytes(),y.m.ss_visit_bytes(),x.m.memory.buffer.byteLength,y.m.memory.buffer.byteLength)
}
for(const [tag,make] of [['old',a],['new',b]]){
 const x=make(3,'tumbler',1.54)
 x.jump(-21)
 for(const v of [x.f.px,x.f.py,x.f.vy,x.f.vz]){
   const bits=new Uint32Array(v.buffer,v.byteOffset,v.length)
   for(let i=0;i<bits.length;i+=41)bits[i]^=1
 }
 const p=x.state()
 x.jump(-137);x.jump(-21)
 const same=p.current===x.state().current
 A.equal(same,tag==='new')
 console.log({tag,perturbedRoundTrip:same,current:x.state().current})
}
