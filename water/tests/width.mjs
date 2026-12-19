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
// Compare the transverse word to independently addressed longitudinal
// rows. Include both beams, a transverse cut through the interior and
// a whole-value point replacement on an otherwise inherited leaf.
const n=488281250000000n, mid=2n*(n/2n*11n/12n)+(1n<<44n)-64n
const field=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
const encode=(s,k,extra)=>s+k*2**20+extra*2**26
const add=(m,s,k,d,head,x)=>m.ss_mark_flip(467,encode(s,k,d),head,x&255)
let hits=0,apertures=0,drives=0
{
 const a=instance(),b=instance()
 for(const m of [a,b]){m.ss_rod_scale(3);m.ss_sheet_edit(975,467,mid,7)}
 for(const [head,x] of [[mid,37],[mid+1n,-58]]){
  A.ok(add(a,960,44,52,head,x))
  for(let j=0;j<64;j++)A.ok(add(b,960+j,44,43,head,x))
  A.equal(add(a,959,44,47,head,5),0)
  A.equal(add(a,1023,2,1,head,9),0)
  A.equal(add(a,999955,44,52,head,9),0)
  for(const m of [a,b]){
   A.ok(add(m,971,0,0,head,128))
   A.ok(add(m,1018,0,0,head-2n,19))
  }
 }
 A.equal(a.ss_mark_count(),6)
 A.equal(b.ss_mark_count(),132)
 for(const s of [959,960,970,971,999,1000,1018,1023,1024]){
  for(const k of [0n,1n,2n,31n,32n,(1n<<43n)-1n,1n<<43n,(1n<<44n)-1n]){
   const p=mid-2n*k
   for(const h of [p,p+1n]){
    for(const read of ['ss_mark_parent','ss_mark_dx','ss_mark_raw'])A.equal(a[read](467,s,h),b[read](467,s,h))
   }
   for(const step of [0n,1n,17n,64n,n-1n]){
    const i=(p+step)%n
    A.equal(a.ss_sheet_hit(s,467,n,step,i),b.ss_sheet_hit(s,467,n,step,i))
    hits++
   }
  }
 }
 for(const layer of [0n,1n,45n,63n,64n,65n,n-2n,n-1n])
  for(const stop of [960,961,971,972,999,1000,1019,1024,1025,1000000])
   for(const [left,right] of [[0n,mid/2n],[0n,n/2n*11n/12n],[mid/2n-3n,n/2n]]){
    const read=m=>m.ss_sheet_excess(467,n,layer,left,right,stop)
    A.equal(read(a),read(b));apertures++
   }
 for(const tier of [0,1,2,3])for(const t of [0n,1n,2n,31n,32n,33n,n/2n-1n]){
   for(const m of [a,b]){m.ss_rod_scale(tier);m.ss_wsim_begin(t)}
   for(let i=467;i<8192;i+=2048)A.equal(a.ss_rod_lever_exact(i),b.ss_rod_lever_exact(i))
   A.deepEqual(field(a),field(b));A.equal(a.ss_rod_channel(467),b.ss_rod_channel(467));drives++
 }
}
const keys=['px','py','pz','vx','vy','vz']
const same=(a,b)=>keys.every(key=>Buffer.compare(...[a,b].map(f=>{
 const v=f[key];return Buffer.from(v.buffer,v.byteOffset,v.byteLength)
}))===0)
const stats={hits,apertures,drives}
{
 const a=world(3),b=world(3),w=world(3),heads=[]
 for(const v of [a,b,w]){
  const {f,m}=v
  f.triggerPourImpulse(1.25);f.stepExact(7)
  const k=v===w?49:50
  const p=f.contactTree(N-4098n,k)
  heads.push(p.id)
  A.equal(p.width,64);A.equal(p.power,v===w?43:44)
  A.equal(f.materialContact(p.id).sheet,999936)
  if(v===b){
    // Encode the independent row words through the native ABI. All
    // rows share the same origin but query different face gradients.
    const r=f.materialContact(p.id)
    const packet=r.packet%m.ss_rod_sites()
    for(let i=0;i<64;i++)A.ok(m.ss_mark_flip(r.lane,encode(r.sheet+i,44,43),packet,37))
  }else A.ok(f.setStrip(p.id,k,37,k))
 }
 A.equal(new Set(heads).size,1)
 stats.head=String(heads[0])
 stats.bytes=[a.f.contactBytes,b.f.contactBytes,w.f.contactBytes]
 A.deepEqual(stats.bytes,[16,1024,16])
 for(let t=1;t<=96;t++){
  for(const v of [a,b,w])v.f.stepExact(1)
  A.deepEqual(field(a.m),field(b.m))
  A.ok(same(a.f,b.f),'separate rows diverged '+t)
  if(t<=32)A.ok(same(a.f,w.f),'changed before seam '+t)
  if(t===33){
    stats.at33=field(a.m).map((v,i)=>Number(v-field(w.m)[i]))
    A.deepEqual(stats.at33,[0,0,0,0,0,0,0,0,0,0,-4736,4736])
    A.ok(!same(a.f,w.f))
  }
 }
 for(const {f} of [a,w]){
  const start=f.stateDigest(),end=f.pinFuture()
  f.stepExact(-97);A.equal(f.contactBytes,0)
  f.stepExact(97);A.equal(f.stateDigest(),start)
  f.stepExact(-70)
  A.ok(f.openFuture(end));A.equal(f.stateDigest(),start)
 }
}
{
 const {f,m}=world(3)
 const p=f.contactTree(N-4098n,61)
 A.equal(p.width,131072);A.equal(p.power,44)
 A.equal(f.materialContact(p.id).sheet,868928)
 A.ok(f.setStrip(p.id,61,1,61))
 A.equal(f.contactBytes,16)
 f.stepExact(72)
 for(const key of keys)A.ok(f[key].every(Number.isFinite))
 const end=f.stateDigest()
 f.stepExact(-73);A.equal(f.contactBytes,0)
 f.stepExact(73);A.equal(f.stateDigest(),end)
 stats.largest=String(1n<<61n)
}
console.log(JSON.stringify(stats))
