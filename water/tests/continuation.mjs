// Move one material event across two halves or within one half. Keep
// the sector impulse, parcel impulse, clock, pour and entropy fixed.
// Compare equal moments at different sheet addresses and equal sheet
// forcings at distinct packet addresses.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
function world(tier,vessel){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(1.54,tier)
  f.initContainedWater(vessel)
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}
import {createHash} from 'node:crypto'
const N=10n**24n, block=N/8192n
const keys=['px','py','pz','vx','vy','vz','viscousHeat','wasInside']
const digest=f=>keys.reduce((h,k)=>h.update(f[k]),createHash('sha256')).digest('hex')
const read=w=>[...new BigInt64Array(w.m.memory.buffer,w.m.ss_rod_receipts_ptr(),12),w.m.ss_rod_channel_exact(2047)]
function trial(separate,vessel){
const early=world(3,vessel),late=world(3,vessel)
const histories=[early,late]
const n=early.m.ss_rod_sites()
const ids=[N-2n-249999n*n,N-2n-(separate?0n:125000n)*n]
const first=histories.map(({f},i)=>{
 const before=ids.map(id=>f.materialContact(id))
 A.ok(f.setContact(ids[i],37))
 const after=ids.map(id=>f.materialContact(id))
 const hits=after.map((r,j)=>r.impactNumerator-before[j].impactNumerator)
 A.deepEqual(hits,i?[0,-37]:[-37,0])
 const packet=after[i].packet
 f.triggerPourImpulse(1.29)
 return {sheet:after[i].sheet,parcel:String(ids[i]/block),packet:String(packet),hits}
})
const sample=({f,m})=>({physical:digest(f),lever:Number(m.ss_rod_lever_exact(8191)),halves:[0,1].map(side=>Number(m.ss_rod_half_exact(8191,side))),step:f.rodStep,state:f.stateDigest(),local:Number(m.ss_rod_parcel_exact(8191)),sector:read({m}).map(Number),...f.getParcelCounts()})
const follow=steps=>Array.from({length:steps},()=>histories.map(w=>{w.f.stepExact(1);return sample(w)}))
const prefix=follow(32)
const cut=histories.map(w=>w.f.pinFuture())
const unaltered=follow(418)
const full=[...prefix,...unaltered]
const diff=(pairs,k)=>pairs.find(([a,b])=>a[k]!==b[k])?.map(q=>[q.step,q[k]])
for(const [a,b] of full){
 A.notEqual(a.state,b.state)
 A.deepEqual(a.sector,b.sector);A.equal(a.local,b.local)
 for(const s of [a,b])A.equal(s.halves[0]+s.halves[1],s.local)
 const change=a.halves.map((h,i)=>h-b.halves[i])
 const moving=a.step===1?74:-74
 A.deepEqual(change,separate?[moving,-moving]:[0,0])
 A.equal(a.lever-b.lever,moving*(-249998))
}
{
 A.notEqual(full[0][0].physical,full[0][1].physical)
 A.ok(diff(full,'spilledParcels'))
 for(const [i,w] of histories.entries()){
   w.f.stepExact(-450)
   w.f.stepExact(450)
   A.deepEqual(sample(w),full.at(-1)[i])
 }
}
// An even packet crosses the periodic seam after its first two sites.
const address=ids[0]-(n-2n)+62n
for(const [i,w] of histories.entries()){
 const f=w.f
 A.ok(f.openFuture(cut[i]))
 A.equal(f.stateDigest(),prefix.at(-1)[i].state)
 A.equal(String(f.materialContact(address).packet),first[0].packet)
 A.ok(f.setContact(address,19))
 A.equal(f.contactBytes,i===0?16:32)
}
const after=follow(418)
A.notEqual(after[0][0].physical,after[0][1].physical)
// Two half contacts each carry the difference of 37.
A.equal(after[0][0].local-after[0][1].local,74)
A.equal(after[0][0].sector[0]-after[0][1].sector[0],74)
for(const [i,w] of histories.entries()){
 const f=w.f
 f.stepExact(-419)
 A.equal(f.stateDigest(),prefix.at(-1)[i].state)
 f.stepExact(419)
 A.equal(f.stateDigest(),after.at(-1)[i].state)
 A.equal(digest(f),after.at(-1)[i].physical)
}
const different=k=>after.find(([a,b])=>a[k]!==b[k])?.map(q=>[q.step,q[k]])
A.ok(different('spilledParcels'))
A.notEqual(after.at(-1)[0].physical,after.at(-1)[1].physical)
A.notEqual(after.at(-1)[0].spilledParcels,after.at(-1)[1].spilledParcels)
console.log(JSON.stringify({vessel,separate,first,address:String(address),firstPair:prefix[0],
 unchangedSpill:diff(full,'spilledParcels'),unchangedFinal:full.at(-1).map(s=>s.spilledParcels),
 firstEdited:after[0],firstSpill:different('spilledParcels'),last:after.at(-1)}))
}
// One intervention at the midpoint and equal halves on its two sides
// present the same mean and first moment. A later intervention can
// still find the original moving packet on only one of the two paths.
{
 const w=[world(3,'tumbler'),world(3,'tumbler')]
 const n=w[0].m.ss_rod_sites(),lo=N-2n-249999n*n,hi=lo+124998n*n
 const arm=({m})=>m.ss_rod_lever_exact(8191)
 const changes=[[[lo,18],[hi,18]], [[(lo+hi)/2n,36]]]
 for(const [i,{f}] of w.entries()){
    for(const [id,d] of changes[i])A.ok(f.setContact(id,d))
    f.triggerPourImpulse(1.29)
 }
 let firstMotion=0,firstSpill=0
 const same=t=>{
   for(let k=0;k<t;k++){
     for(const {f} of w)f.stepExact(1)
     A.equal(arm(w[0]),arm(w[1]))
     A.deepEqual(read(w[0]),read(w[1]))
     for(const u of [0,1])A.equal(w[0].m.ss_rod_half_exact(8191,u),w[1].m.ss_rod_half_exact(8191,u))
     const [a,b]=w.map(x=>x.f)
     if(!firstMotion&&digest(a)!==digest(b))firstMotion=a.rodStep
     if(!firstSpill&&a.getParcelCounts().spilledParcels!==b.getParcelCounts().spilledParcels)firstSpill=a.rodStep
   }
 }
 same(32)
 const cut=w.map(({f})=>f.pinFuture())
 same(418)
 console.log(JSON.stringify({sameMoments:450,firstMotion,firstSpill}))
 A.equal(firstMotion,1)
 A.ok(firstSpill>firstMotion)
 for(const [i,{f}] of w.entries()){
    A.ok(f.openFuture(cut[i]))
    A.ok(f.setContact(lo-(n-2n)+62n,19))
    f.stepExact(1)
 }
 A.notEqual(digest(w[0].f),digest(w[1].f))
 let k=33
 while(k<450 && w[0].f.getParcelCounts().spilledParcels===w[1].f.getParcelCounts().spilledParcels){
    for(const {f} of w)f.stepExact(1)
    ++k
 }
 A.notEqual(w[0].f.getParcelCounts().spilledParcels,w[1].f.getParcelCounts().spilledParcels)
 console.log(JSON.stringify({sameMoments:450,change:33,spill:k}))
}
// Distinct packets on the same sheet keep the same contact projection
// until one reaches a seam. A read of the material still distinguishes
// them. A replacement on just one of them breaks the equivalence.
{
 const w=[world(3,'tumbler'),world(3,'tumbler')]
 const p=N-4000n
 for(const [i,{f}] of w.entries()){
   A.ok(f.setContact(p-98n*BigInt(i),37))
   f.triggerPourImpulse(1.29)
 }
 for(let t=1;t<=450;t++){
   for(const {f} of w)f.stepExact(1)
   A.equal(digest(w[0].f),digest(w[1].f))
 }
 const moved=p+900n
 A.notEqual(w[0].f.materialContact(moved).center2,w[1].f.materialContact(moved).center2)
 for(const {f} of w){A.ok(f.setContact(moved,19));f.stepExact(1)}
 A.notEqual(digest(w[0].f),digest(w[1].f))
 console.log('Same sheet, distinct packets, identical motion through 450, different at 451')
}
for(const vessel of ['tumbler','goblet','bowl','flask'])for(const split of [false,true])trial(split,vessel)
