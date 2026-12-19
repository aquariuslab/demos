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
const go=(f,t)=>f.stepExact(t-f.simStep)
function observation({m,f}){
  return {time:f.simStep,digest:f.stateDigest(),geometry:{...f.profile},finger:f.lastMark(),
    drive:[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)],
    contacts:f.contactBytes,head:m.ss_rod_head(),sites:m.ss_rod_sites(),
    channel:m.ss_rod_channel(2047),epoch:f.latEpoch}
}
function sample(w){
 const id=w.f.pinFuture()
 A.ok(id>0)
 A.equal(w.f.pinFuture(),id)
 return {id,value:observation(w)}
}
function open(w,s){
 A.ok(w.f.openFuture(s.id),'open '+s.id)
 A.deepEqual(observation(w),s.value,'wrong state on ticket '+s.id+' '+w.f.simStep)
}
{
 const w=world(3),{m,f}=w
 const origin=sample(w)
 f.triggerPourImpulse(1.25);f.stepExact(8)
 const base=sample(w)
 function fork(dx){
    A.ok(f.setContact(N-2n,dx))
    const token=f.markTouch(.47,.48,N-2n,0,dx)
    A.equal(f.lastMark().source,N-2n)
    A.ok(f.hasTouch(8,token))
    go(f,86)
    return sample(w)
 }
 const a=fork(17)
 go(f,8)
 const b=fork(18)
 A.notEqual(a.value.digest,b.value.digest)
 A.ok(!f.hasTouch(8,a.value.finger.token))
 const allocated=m.memory.buffer.byteLength,bytes=m.ss_visit_bytes()
 const oldWarm=f.warm
 f.warm=()=>{throw Error('hot branch requested a replay')}
 const times=[]
 for(let i=0;i<128;i++){
   const s=i%2?b:a,start=performance.now()
   A.ok(f.openFuture(s.id))
   times.push(performance.now()-start)
   if(i<4||i>=126)A.deepEqual(observation(w),s.value)
 }
 f.warm=oldWarm
 A.equal(m.memory.buffer.byteLength,allocated)
 A.equal(m.ss_visit_bytes(),bytes)
 for(const id of [0,-1,1.1,Infinity,b.id+1,2**32+a.id])A.equal(f.openFuture(id),false)
 A.deepEqual(observation(w),b.value)
 open(w,a);f.stepExact(1);const a1=sample(w)
 open(w,b);f.stepExact(1);const b1=sample(w)
 // Displace both hints with distinct positions, force cold re-entry.
 go(f,53);const mid=sample(w)
 go(f,-23);const past=sample(w)
 A.ok(f.setContact(N-4n,-19));go(f,-10)
 const early=sample(w)
 f.setVolumeScale(1.20,1);f.stepExact(12)
 const small=sample(w)
 for(const s of [mid,base,a,early,b,past,small,origin,a1,b1])open(w,s)
 for(const [s,x] of [[a,a1],[b,b1]]){
    open(w,s);f.stepExact(1);A.deepEqual(observation(w),x.value)
 }
 times.sort((a,b)=>a-b)
 console.log(JSON.stringify({allocated,bytes,hot:times.length,median:times[64],p95:times[121],cold:'signed / geometry / finger / next step'}))
}
{
 const w=world(3),{m,f}=w
 const root=sample(w)
 A.ok(f.setStrip(N-2n,44,12))
 const sheet=sample(w)
 for(let i=0;i<95;i++)A.ok(f.setContact(N-2n-2n*BigInt(i+1),1+i%53))
 const points=sample(w)
 f.stepExact(6)
 const plus=sample(w)
 go(f,0)
 A.ok(f.setContact(N-2n,-17))
 const other=sample(w)
 open(w,plus);open(w,other);open(w,sheet);open(w,points);open(w,root)
 // The path outlives any derived sample and rebinds after growth.
 A.equal(f.savedFuture(0),other.id)
 A.equal(f.savedFuture(100000),0)
 A.equal(f.savedFuture(-1),0)
 m.ss_visit_cut(-1)
 open(w,plus);open(w,points);open(w,sheet);open(w,other)
 A.equal(m.ss_mark_count(),1)
 console.log('strip, 95 point edits, inverse, eviction and regrowth')
}
// A later splash can prolong the first run. The replacement reaches
// exactly that step even if its own quiet point comes much earlier.
{
 const {m,f}=world(3)
 const root=f.pinFuture()
 f.setContact(N-2n,17);f.stepExact(22)
 const later=f.pinFuture()
 A.ok(f.openFuture(root));m.ss_compare_start(later)
 f.setContact(N-2n,18)
 m.ss_site_input();m.ss_site_play(1,0)
 for(let n=1;n<23;n++){
   A.equal(m.ss_compare_due(n),0)
   A.ok(m.ss_site_commit(1))
   f.stepExact(1)
 }
 A.ok(m.ss_compare_due(23));const alt=f.pinFuture()
 A.ok(m.ss_compare_end(alt));A.equal(m.ss_compare_side(-1,23),later)
 for(let i=0;i<12;i++)m.ss_site_commit(1)
 A.equal(m.ss_site_active(),0)
 A.ok(f.openFuture(later));A.equal(m.ss_compare_side(1,23),alt)
 m.ss_compare_start(later)
 m.ss_compare_start(0)
 A.equal(m.ss_compare_due(23),0)
 f.resetXorRingAtCurrentState()
 A.equal(f.savedFuture(),0);A.equal(f.openFuture(later),false)
 A.ok(f.pinFuture()>later)
 console.log('comparison due, early rest, resume, interrupt, stale id')
}
