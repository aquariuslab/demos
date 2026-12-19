// Independent equal-mass two-body flight in integer half units. Cover
// packet exchange, the periodic bond and the inverse parcel partition.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const load=name=>import('data:text/javascript;base64,'+Buffer.from(transpile(
 readFileSync('src/engine/'+name+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
const {SCALE_TIERS,probeMoleculeO1,glintAddress}=await load('hilbertProbe')
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const words=Uint32Array.from({length:8192},(_,i)=>Math.imul(i+7,0x9e3779b9))
let cases=0,seams=0,parents=0,observations=0
for(const spec of SCALE_TIERS){
 const f=new FluidKernel(),m=new WebAssembly.Instance(mod).exports,tier=spec.index
 m.ss_v12_init()
 f.setVolumeScale(spec.volumeScale,tier);f.initContainedWater('tumbler');f.bindMachine(m,mod,words)
 const n=m.ss_rod_sites(),N=spec.population,w=6250n*10n**BigInt(tier)
 const per=N/8192n
 A.equal(n%w,0n);A.equal((w**3n)/2n,per)
 for(const bad of [-1,.01,4097,NaN,Infinity])A.equal(f.materialContact(0n,bad),null)
 const at=(id,t=0)=>{
   const c=f.materialContact(id,t)
   const point=probeMoleculeO1(id,tier,f.px,f.py,f.pz,f.parcelSpacing,f.volumeScale,c.offset2)
   return {...point,c}
 }
 const start=f.stateDigest()
 const id=N-2n,before=at(id),other=at(id-2n)
 A.equal(f.contactHeight(id,0),id)
 A.equal(f.contactHeight(id,1),id)
 A.equal(f.contactHeight(id,NaN),null);A.equal(f.contactHeight(N,.5),null)
 const floor=f.contactHeight(id,-1)
 A.equal(f.contactHeight(floor,1),id)
 A.equal(floor,tier<2?id:id-(BigInt(m.ss_rod_sheets()/8)-1n)*n)
 A.equal(f.materialContact(floor).site,before.c.site)
 A.equal(f.materialContact(floor).lane,before.c.lane)
 A.equal(floor/per,id/per)
 A.ok(f.setContact(id,37))
 A.equal(at(id).c.center2-before.c.center2,74n)
 A.deepEqual(at(id-2n),other)
 const observed=(at(id).x-before.x)*1280*Number(w)/(.84*f.parcelSpacing)
 A.ok(Math.abs(observed-37)<.0001,observed)
 A.equal(at(id,2048).c.offset2,at(id+1n).c.offset2)
 const after=at(id)
 f.stepExact(-1);A.equal(f.stateDigest(),start);A.deepEqual(before,at(id))
 f.stepExact(1);A.deepEqual(after,at(id))
 A.ok(f.setContact(id-2n,19))
 const touched=f.stateDigest()
 function check(id,base){
   const a=at(id,base).c,other=a.partnerMaterial,b=at(other,base).c
   A.equal(b.partnerMaterial,id);A.equal(a.partner,b.id)
   A.equal(a.sheet,b.sheet);A.equal(a.lane,b.lane)
   A.equal(a.impactNumerator,b.impactNumerator);A.equal(a.speed,-b.speed)
   const dir=a.speed>0?1n:-1n,period=n*2560n
   const gap=(dir*(b.center2-a.center2)+period)%period
   const hit=Number((gap-512n)/2n)
   A.equal(hit,a.impactNumerator);A.ok(hit>1&&hit<2047)
   if(a.site-b.site===n-1n||b.site-a.site===n-1n)seams++
   if(other/per!==id/per)parents++
   for(const dt of [0,1,hit-1,hit,hit+1,2047,2048]){
     const l=at(id,base+dt).c,r=at(other,base+dt).c
     const flight=BigInt(dt<=hit?dt:2*hit-dt)*dir
     A.equal(l.center2,a.center2+flight);A.equal(r.center2,b.center2-flight)
     A.equal(l.center2+r.center2,a.center2+b.center2)
     A.equal((dir*(r.center2-l.center2)+period)%period,512n+2n*BigInt(Math.abs(hit-dt)))
     A.equal(l.speedAt,dt<hit?a.speed:b.speed)
     A.equal(r.speedAt,-l.speedAt)
     if(dt===2048){A.equal(l.packet,b.packet);A.equal(r.packet,a.packet)}
     cases++
   }
 }
 for(const t of [0,2048]){
   for(const i of [0,1,2047,2048,4095,4096,6143,6144,8191]){
    const a=BigInt(i)*per
    for(const x of [a,a+1n,a+w-1n,a+w,a+per-1n,a+per-2n,a+per-4n,glintAddress(i,words[i],tier)])check(x,t)
   }
   for(let i=0;i<128;i++)check(BigInt(words[i])*BigInt(words[4096+i])*1000003n%N,t)
 }
 A.equal(f.stateDigest(),touched)
 const next=at(id,4096).c.center2
 f.stepExact(1);A.equal(at(id).c.center2,next)
 const late=at(id,1793);f.stepExact(115);f.stepExact(-115)
 A.deepEqual(at(id,1793),late)
 f.stepExact(-3);A.equal(f.stateDigest(),start)
 f.stepExact(-5);check(0n,2048);check(N-1n,0)
 f.stepExact(5);A.equal(f.stateDigest(),start)
 // Read every top-face address in binary64. No selection by speed or
 // competition between two addresses mapped to the same optical texel.
 A.equal(m.ss_surface_packet(f.count,f.parcelSpacing),0)
 A.equal(m.ss_surface_packet(0,NaN),0)
 A.equal(f.surfaceAddress(.6),null)
 function surface(){
   const before=f.stateDigest(),tape=m.ss_visit_bytes()
   const plane=new Float64Array(4*f.count)
   let chosen
   for(let i=0;i<f.count;i++){
     const id=glintAddress(i,words[i],tier),r=at(id)
     A.equal(f.surfaceAddress(i),id)
     const a=new Float64Array(m.memory.buffer,m.ss_surface_packet(i,f.parcelSpacing)+16,4)
     A.equal(a[0],r.x);A.ok(Math.abs(a[1]-r.y)<1e-14);A.equal(a[2],r.z);A.equal(a[3],r.c.offset2)
     if(!chosen||Math.abs(r.x)<chosen.min)chosen={id,min:Math.abs(r.x),x:r.x}
     plane.set(a,4*i)
     observations++
   }
   A.equal(f.stateDigest(),before);A.equal(m.ss_visit_bytes(),tape)
   return {chosen,plane}
 }
 const first=surface()
 A.ok(f.setContact(first.chosen.id,63))
 const second=surface()
 const idx=Number(first.chosen.id/per)
 A.notEqual(first.plane[4*idx],second.plane[4*idx])
 A.equal(second.plane[4*idx+3]-first.plane[4*idx+3],126)
 for(let i=0;i<f.count;i++)if(i!==idx){
   for(let k=0;k<4;k++)A.equal(first.plane[i*4+k],second.plane[i*4+k])
 }
 f.stepExact(-1);A.deepEqual(surface().plane,first.plane)
 f.stepExact(1);A.deepEqual(surface().plane,second.plane)
 const prior=f.stateDigest(),scale=f.volumeScale
 const alternative=tier===3?2:3
 f.setVolumeScale(scale,alternative)
 const changed=f.stateDigest()
 A.equal(f.scaleIndex,alternative)
 A.notEqual(changed,prior)
 A.ok(f.materialContact(SCALE_TIERS[alternative].population-1n))
 f.stepExact(-1);A.equal(f.scaleIndex,tier);A.equal(f.stateDigest(),prior)
 f.stepExact(1);A.equal(f.scaleIndex,alternative);A.equal(f.stateDigest(),changed)
 f.stepExact(95);f.stepExact(-96)
 A.equal(f.scaleIndex,tier);A.equal(f.stateDigest(),prior)
 console.log(spec.label,{observed,cases,seams,parents,observations})
}
A.ok(seams>0&&parents>0)
