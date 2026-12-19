import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
const {SCALE_TIERS,glintAddress}=await load('hilbertProbe')
function world(tier){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(SCALE_TIERS[tier].volumeScale,tier)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}
{
  const e=instance(), n=e.ss_n2_words()
  const view=(ptr,len=n)=>new Uint32Array(e.memory.buffer,ptr,len)
  const a=view(e.ss_n2_base()),b=view(e.ss_n2_state())
  const tiles=Math.ceil(n/64),hdr=Math.ceil(tiles/128)*4
  const d=view(e.ss_n2_patch(),hdr+tiles*64)
  A.equal(e.ss_n2_commit(),hdr)
  for(const stride of [n-1,1013,64,3,1]){
    const prev=a.slice(), changed=new Set()
    for(let j=0;j<n;j+=stride){b[j]^=Math.imul(0x9e3779b9,j+1);changed.add(j>>>6)}
    const len=e.ss_n2_commit()
    A.equal(len,hdr+changed.size*64)
    A.deepEqual(a,b)
    for(const size of [len-1,len+1,hdr-1,d.length+1])A.equal(e.ss_n2_apply(size),0)
    const tail=d[hdr-1];d[hdr-1]|=0x80000000
    A.equal(e.ss_n2_apply(len),0);A.deepEqual(a,b);d[hdr-1]=tail
    A.equal(e.ss_n2_apply(len),1);A.deepEqual(a,prev)
    A.equal(e.ss_n2_apply(len),1);A.deepEqual(a,b)
  }
}
{
  const m=instance()
  m.ss_v12_init();m.ss_v12_sample(0);m.ss_site_input()
  A.equal(m.ss_site_display(0),1)
  A.equal(m.ss_site_interior(0,8),0) // first contact
  A.equal(m.ss_site_plan(0),1)
  m.ss_v12_advance();m.ss_site_commit(0)
  A.equal(m.ss_site_plan(0),0)
  A.equal(m.ss_site_display(34),1)
  for(const hz of [60,72,90,120,144,240]){
    const interval=1000/hz
    A.equal(m.ss_site_interior(34,interval),Number(34+interval<50))
    A.equal(m.ss_site_interior(49,interval),0)
  }
  A.equal(m.ss_site_interior(34,0),0)
  A.equal(m.ss_site_display(1000),1)
  A.equal(m.ss_site_interior(1000,4),0)
  m.ss_site_play(-1,0)
  m.ss_v12_hold(1,1)
  A.equal(m.ss_site_delay(750),-1)
  m.ss_v12_hold(1001,0)
  A.equal(m.ss_site_plan(1001),0)
  A.equal(m.ss_site_display(2000),-1)
  A.equal(m.ss_site_interior(2000,4),0)
  A.equal(m.ss_site_plan(2000),-4)
  let steps=0
  while(m.ss_site_plan(2000)){
    m.ss_v12_advance();m.ss_site_commit(1);steps++
  }
  A.equal(steps,59)
  m.ss_site_play(1,0)
  for(let i=0;i<12;i++){m.ss_v12_advance();m.ss_site_commit(1)}
  A.equal(m.ss_site_delay(3000),-1)
}
const receipts=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
let probes=0
for(const spec of SCALE_TIERS){
  const {m,f}=world(spec.index)
  const block=spec.population/8192n, n=m.ss_rod_sites(), sheets=m.ss_rod_sheets()
  for(let i=0;i<8192;i++){
    for(const k of [0n,block-1n,block/2n]){
      const id=BigInt(i)*block+k,r=f.materialContact(id)
      A.equal(r.lane,i%2048)
      const offset=BigInt(r.sheet)*n+r.site
      A.equal(offset/block,BigInt(i>>11));A.equal(offset%block,k)
      probes++
    }
  }
  const bad=f.stateDigest()
  for(const [id,dx] of [[spec.population,1],[-1n,0],[0n,-64],[0n,64],[1n,.5]])A.equal(f.setContact(id,dx),false)
  A.equal(f.stateDigest(),bad)
  // The final even origin lies on the outer sheet. The next two impacts
  // each lose exactly dx numerator units. Check an independent reference
  // sum and a real response in the parent parcel, then undo the input.
  const id=spec.population-2n, before=f.materialContact(id), dx=37
  A.equal(before.sheet,sheets-1);A.equal(before.lane,2047)
  const ref=world(spec.index)
  A.ok(f.setContact(id,dx))
  A.deepEqual(f.vx,ref.f.vx);A.deepEqual(f.px,ref.f.px)
  const after=f.materialContact(id)
  A.equal(after.center-before.center,37n)
  A.equal(after.impactNumerator-before.impactNumerator,-dx)
  f.stepExact(1);ref.f.stepExact(1)
  A.notEqual(f.vx[8191],ref.f.vx[8191])
  const r=receipts(m),q=receipts(ref.m)
  A.equal(r[11]-q[11],-74n);A.deepEqual(r.slice(0,11),q.slice(0,11))
  const end=f.stateDigest()
  f.stepExact(-2);A.equal(f.stateDigest(),bad)
  f.stepExact(2);A.equal(f.stateDigest(),end)
  f.applySplashImpulse(.52,.46,.8)
  const i=m.ss_a4_parcel()
  A.ok(i>=0)
  const glint=glintAddress(i,f.materialWords[i],spec.index)
  const hit=f.materialContact(glint)
  A.equal(hit.lane,i%2048)
  const tapped=hit.center
  f.stepExact(1);f.stepExact(-1);A.equal(f.stateDigest(),end)
  A.notEqual(f.materialContact(glint).center,tapped)
  // All lanes edited together. Compare the direct two-arc corrections
  // with the longer independent span sum including odd seam crossings.
  for(const k of [0n,1n,n/2n-1n]){
    for(let lane=0;lane<2048;lane++){
      const origin=(BigInt(lane)*n/2048n+BigInt(lane%2))%n
      m.ss_sheet_edit(sheets-1,lane,origin,lane%127-63)
    }
    m.ss_wsim_begin(k)
    const expected=Array(12).fill(0n)
    for(let lane=0;lane<2048;lane++){
      let drive=0n
      for(let c=0;c<12;c++){
        const sum=j=>m.ss_sheet_excess(lane,n,2n*k+j,n*BigInt(c)/24n,n*BigInt(c+1)/24n,sheets)
        const delta=sum(0n)+sum(1n)
        expected[c]+=delta;drive+=((c+lane)&1)?delta:-delta
      }
      A.equal(BigInt(m.ss_rod_channel(lane)),drive)
    }
    A.deepEqual(receipts(m),expected)
  }
  console.log(spec.label,'working bytes',f.workingSlabBytes,'last sector delta',String(r[11]-q[11]))
}
console.log('checked',probes,'addresses and all 2048 actuators at every scale')

// Two disturbances on one channel must survive as two physical inputs.
// Replay through the cold window and fork at the second touch.
for (const form of ['tumbler','goblet','bowl','flask','open']) {
  const {m,f}=world(3), N=10n**24n
  f.setContainer(form)
  const a=N-2n,b=N-4n,c=a-N/8192n
  const origin=f.stateDigest(), x=f.materialContact(a).center,y=f.materialContact(b).center
  const run=(events,delta)=>{
    A.equal(f.stateDigest(),origin)
    for(const [id,dx] of events)A.ok(f.setContact(id,dx))
    const before=[f.materialContact(a).center-x,f.materialContact(b).center-y]
    f.stepExact(1)
    const end=f.stateDigest(), sector=receipts(m)[11], vx=f.vx.slice(), px=f.px.slice()
    if(delta!==undefined)A.equal(sector,delta)
    f.stepExact(-events.length-1); A.equal(f.stateDigest(),origin)
    f.stepExact(events.length+1); A.equal(f.stateDigest(),end)
    f.stepExact(-events.length-1)
    return {sector,before,vx,px}
  }
  const q=run([]).sector
  const aa=run([[a,37]],q-74n),bb=run([[b,19]],q-38n)
  const ab=run([[a,37],[b,19]],q-112n)
  A.deepEqual(ab.before,[37n,19n])
  A.ok(ab.vx.some((v,j)=>v!==bb.vx[j]||ab.px[j]!==bb.px[j]))
  A.ok(ab.vx.some((v,j)=>v!==aa.vx[j]||ab.px[j]!==aa.px[j]))
  run([[a,37],[c,19]],q-112n)
  run([[a,37],[b,19],[a,0]],q-38n)
  f.setContact(a,37);f.setContact(b,19)
  f.stepExact(101); const end=f.stateDigest()
  f.stepExact(-103); A.equal(f.stateDigest(),origin)
  f.stepExact(103); A.equal(f.stateDigest(),end)
  f.stepExact(-102); f.setContact(b,-19); f.stepExact(1)
  A.equal(receipts(m)[11],q-36n)
  f.stepExact(-3); A.equal(f.stateDigest(),origin)
  console.log(form,'base A B AB',q,aa.sector,bb.sector,ab.sector,'cold replay and branch verified')
}
{
  const {m,f}=world(3)
  const n=Math.floor((m.memory.buffer.byteLength-m.ss_mark_ptr())/16)+1
  const original=f.stateDigest()
  for(let i=0;i<n;i++)f.moveContact(BigInt(i),-1)
  A.equal(f.contactBytes,16*n); A.equal(f.materialWords.length,8192)
  f.recordBoundary(); const end=f.stateDigest()
  f.stepExact(-1); A.equal(f.stateDigest(),original)
  f.stepExact(1); A.equal(f.stateDigest(),end)
  console.log(n,'marks across memory growth')
}

// Selecting the address must leave both the fluid state and its inverse
// alone. A held touch has exactly one momentum source, via rod contact.
for(const form of ['tumbler','bowl','goblet','flask','open']){
 const {f,m}=world(3)
 f.setContainer(form)
 f.stepExact(1)
 const state=f.stateDigest()
 const velocities=()=>[f.vx.slice(),f.vy.slice(),f.vz.slice()]
 const before=velocities()
 const i=f.pickContact(.5,.48,false)
 A.ok(i>=0 && i<f.count,form)
 A.equal(f.pickContact(NaN,.48,false),-1)
 A.deepEqual(velocities(),before)
 A.equal(f.stateDigest(),state)
 const id=glintAddress(i,f.materialWords[i],3)
 A.ok(f.setContact(id,32))
 A.equal(f.contactBytes,16)
 A.deepEqual(velocities(),before)
 const held=f.stateDigest()
 f.stepExact(-1)
 A.equal(f.stateDigest(),state)
 A.equal(f.contactBytes,0)
 f.stepExact(1)
 A.equal(f.stateDigest(),held)
}
console.log('One contact without splash, five forms and exact replay')

// The stored visit may start before time zero. Crossing the original
// arrival, or travelling even earlier, must not move its first edge.
for(const start of [-12,-29,0]){
 const {f}=world(3)
 const go=t=>f.stepExact(t-f.simStep)
 f.stepExact(1)
 go(start)
 const pristine=f.stateDigest(), id=682495117153759001604175n
 A.ok(f.setContact(id,32))
 const touched=f.stateDigest()
 go(start);A.equal(f.stateDigest(),pristine)
 go(start+1);A.equal(f.stateDigest(),touched); A.equal(f.contactBytes,16)
 go(15);const future=f.stateDigest()
 for(const t of [0,start+1,start,start-4,start,start+1,0,15,start]){
   go(t);A.equal(f.simStep,t)
   A.equal(f.contactBytes,t>start?16:0)
   if(t===start)A.equal(f.stateDigest(),pristine)
   if(t===start+1)A.equal(f.stateDigest(),touched)
   if(t===15)A.equal(f.stateDigest(),future)
 }
 go(start-5);const earlier=f.stateDigest()
 A.ok(f.setContact(id,-19));const other=f.stateDigest()
 go(91);const cold=f.stateDigest()
 go(start-9);go(start-5);A.equal(f.stateDigest(),earlier)
 go(start-4);A.equal(f.stateDigest(),other)
 go(91);A.equal(f.stateDigest(),cold)
 console.log('signed contact fork, earlier branch and cold replay',start)
}

// The chosen addresses differ by two sites. Exactly one lane reading
// must differ on the selected step, with no change to the previous
// interval even after undo, a cold reconstruction or a stack of edits.
for (const tier of [0,1,2,3]){
  const {f,m}=world(tier), steps=[4,11,27,17][tier]
  const block=m.ss_rod_sites()*BigInt(m.ss_rod_sheets())/4n
  for (const cell of [0n,2050n,4097n,6721n,8191n]){
    const id=cell*block+block-1n, first=f.contactCrossing(id,steps)
    A.equal(first.id/block,cell)
    A.equal(first.sector,tier<=1 ? 3+3*Number(cell/2048n) : 12)
    A.equal(f.materialContact(first.id).sheet,f.materialContact(id).sheet)
    A.equal(f.materialContact(first.id).lane,Number(cell%2048n))
  }
  const drive=()=>[receipts(m),Int32Array.from({length:2048},(_,i)=>m.ss_rod_channel(i))]
  f.stepExact(6)
  const before=f.stateDigest(), last=drive(), source=6722n*block-1n
  const a=f.contactCrossing(source,steps), b=f.contactCrossing(source,steps+1)
  A.equal(a.id-b.id,2n)
  const run=id=>{
    A.ok(f.setContact(id,32))
    const edited=f.stateDigest()
    A.deepEqual(drive(),last)
    const samples=[]
    for(let i=0;i<steps+3;i++){f.stepExact(1);samples.push(drive())}
    f.stepExact(61)
    f.stepExact(-61-steps-3)
    A.equal(f.stateDigest(),edited);A.deepEqual(drive(),last)
    f.stepExact(-1);A.equal(f.stateDigest(),before)
    f.stepExact(1);A.deepEqual(drive(),last)
    f.stepExact(-1)
    return samples
  }
  const left=run(a.id),right=run(b.id)
  for(let t=0;t<left.length;t++){
    if(t===steps-1){
      left[t][0][10]-=64n;left[t][0][11]+=64n;left[t][1][577]-=128
    }
    A.deepEqual(left[t],right[t])
  }
  A.ok(f.setContact(a.id,32));A.ok(f.setContact(b.id,19));A.ok(f.setContact(a.id,-24))
  const alt=SCALE_TIERS[3-tier]
  f.setVolumeScale(alt.volumeScale,alt.index)
  f.stepExact(1);const future=drive()
  f.stepExact(-1);A.deepEqual(drive(),last)
  f.stepExact(-4);A.equal(f.stateDigest(),before)
  f.stepExact(4);A.deepEqual(drive(),last)
  f.stepExact(1);A.deepEqual(drive(),future)
  console.log('crossing',tier,steps,'one sample of',2048*left.length,'and previous drive restored')
}
