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
// Two disjoint edits at the largest depth share one lane. Measure the
// completed drive independently as 24 signed interval observations.
const {m,f}=world(3),lane=1982,block=10n**24n/8192n
const n=m.ss_rod_sites(),cap=m.ss_rod_sheets()
const measure=()=>{
  let total=0n
  const layer=2n*BigInt(f.rodStep-1)
  for(let c=0n;c<12n;c++){
    const l=n/2n*c/12n,h=n/2n*(c+1n)/12n
    for(const half of [layer,layer+1n]){
      const delta=m.ss_sheet_excess(lane,n,half,l,h,cap)
      total+=((c+BigInt(lane))&1n)?delta:-delta
    }
  }
  return total
}
const channel=()=>m.ss_rod_channel_exact(lane)
const receipts=()=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
const matches=q=>{
  A.equal(channel(),q)
  A.equal(m.ss_rod_channel(lane),Number(q))
}
const read=()=>[channel(),...receipts()]
f.stepExact(1);A.equal(f.rodStep,1)
const start=read()
matches(measure())
const q=BigInt(lane)*block+block-101n
for(const source of [q,q+2048n*block]){
  const p=f.contactTree(source,61)
  A.equal(p.width,131072)
  A.ok(f.setStrip(p.id,61,63,61))
  A.equal(f.rodStep,1)
  A.deepEqual(read(),start)
}
A.equal(f.contactBytes,32)
const edit=f.pinFuture()
A.ok(edit)
const dates=[start]
let rounded=0
for(let i=1;i<=68;i++){
  f.stepExact(1)
  const sum=measure()
  matches(sum)
  if(Number(sum)!==Math.fround(Number(sum)))rounded++
  dates.push(read())
}
A.equal(rounded,18)
A.equal(dates[1][0],-66060214n)
A.equal(dates[33][0],66060890n)
const end=f.stateDigest(),saved=f.pinFuture()
A.ok(saved)
// A historical evaluation must restore the exact live reading when
// the nested machine returns its working storage.
m.ss_visit_enter(2)
try{m.ss_wsim_begin(100n)}finally{m.ss_visit_leave()}
A.deepEqual(read(),dates[68])
for(let i=67;i>=0;i--){f.stepExact(-1);A.deepEqual(read(),dates[i])}
f.stepExact(-2);A.equal(f.contactBytes,0);A.deepEqual(read(),start)
f.stepExact(70);A.equal(f.stateDigest(),end);A.deepEqual(read(),dates[68])
A.ok(f.openFuture(edit));A.equal(f.contactBytes,32);A.deepEqual(read(),start)
A.ok(f.openFuture(saved));A.equal(f.stateDigest(),end);A.deepEqual(read(),dates[68])
// A scale change is itself an input, not another physical interval.
f.stepExact(-67);A.deepEqual(read(),dates[1])
f.setVolumeScale(1.34,2);A.deepEqual(read(),dates[1])
f.stepExact(1);f.stepExact(-1);A.deepEqual(read(),dates[1])
A.ok(f.openFuture(saved));A.equal(f.stateDigest(),end);A.deepEqual(read(),dates[68])
console.log(JSON.stringify({dates:68,rounded,first:Number(dates[1][0]),at33:Number(dates[33][0]),end}))
