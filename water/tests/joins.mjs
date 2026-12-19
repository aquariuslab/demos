import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
function world(tier){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(1.54,tier)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}
// Equal clocks, different interventions. Test the complete state, visible
// material and drive, and then take an independent next step on each path.
const N=10n**24n
// The two trees share one head and the smaller child's first 2^43
// actual leaves. Compare all six phase-space arrays at every step.
const a=world(3),b=world(3)
const head=[]
const fields=['px','py','pz','vx','vy','vz']
function stage(w,k){
 const {f,m}=w
 f.triggerPourImpulse(1.25)
 f.stepExact(7)
 const touch=f.contactTree(N-4098n,k)
 A.equal(touch.folds,k)
 head.push(touch.id)
 A.ok(f.setStrip(touch.id,k,37,k))
 A.equal(f.contactBytes,16)
 const address=f.materialContact(touch.id)
 const h=address.packet%m.ss_rod_sites()
 const rank=2n**43n
 const turn=h-2n*rank
 A.equal(m.ss_mark_dx(address.lane,address.sheet,h),37)
 A.equal(m.ss_mark_dx(address.lane,address.sheet,turn+2n),-37)
 A.equal(m.ss_mark_dx(address.lane,address.sheet,turn),k===43?0:-37)
}
stage(a,43);stage(b,44)
A.equal(head[0],head[1])
const sectors=w=>[...new BigInt64Array(w.m.memory.buffer,w.m.ss_rod_receipts_ptr(),12)]
const count=(key)=>a.f[key].reduce((v,x,i)=>v+Number(x!==b.f[key][i]),0)
const equal=k=>Buffer.compare(Buffer.from(a.f[k].buffer,a.f[k].byteOffset,a.f[k].byteLength),Buffer.from(b.f[k].buffer,b.f[k].byteOffset,b.f[k].byteLength))===0
const summary={head:String(head[0]),common:0}
for(let i=1;i<=96;i++){
 for(const w of [a,b])w.f.stepExact(1)
 const l=sectors(a),r=sectors(b)
 if(i<=32){
   A.deepEqual(l,r)
   A.ok(fields.every(equal),'physical split early '+i)
   summary.common++
 }
 if(i===33){
   A.notDeepEqual(l,r)
   summary.firstForce=l.map((x,j)=>Number(r[j]-x))
   summary.firstMotion=fields.map(count)
   A.ok(summary.firstMotion.some(Boolean))
 }
}
summary.later=fields.map(count)
A.ok(summary.later.some(Boolean))
for(const w of [a,b]){
 const before=w.f.stateDigest()
 w.f.stepExact(-97);A.equal(w.f.contactBytes,0)
 w.f.stepExact(97);A.equal(w.f.stateDigest(),before)
}
console.log(JSON.stringify(summary))
