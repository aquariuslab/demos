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
// Dirty the entire space between each synchronous evaluation. Compare
// the pressure solve, contact response and optical fields to a separate
// clean run, optionally using the pre-overlay module as its oracle.
const other=process.argv[3]?new WebAssembly.Module(readFileSync(process.argv[3])):mod
const live=world(3,'tumbler')
function separate(){
 const f=new FluidKernel(),m=new WebAssembly.Instance(other).exports
 m.ss_v12_init()
 f.setVolumeScale(1.54,3)
 f.initContainedWater('tumbler')
 f.bindMachine(m,other,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
 return {m,f}
}
const ref=separate()
const arena=new Uint8Array(live.m.memory.buffer,live.m.ss_v12_rgba_ptr(),4194304)
const worldState=({f,m})=>[digest(f),f.stateDigest(),...read({m}),m.ss_rod_lever_exact(8191)]
const expose=({f,m})=>{
 const p=f.profile,pitch=f.parcelSpacing
 const u=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 u.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*pitch,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 u[48]=f.x;u[49]=f.z
 const ptr=m.ss_plate_prepare()
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 const h=createHash('sha256').update(new Uint8Array(m.memory.buffer,ptr,512))
 for(let i=0;i<c[0];i++){
   const [a,w,b,d,k,filter]=c.slice(1+i*6,7+i*6)
   h.update([w,b,d,k,filter].join(','))
   if(w*b*d)h.update(new Uint8Array(m.memory.buffer,a,w*b*d*(4*k||1)))
 }
 return h.digest('hex')
}
for(const {f,m} of [live,ref]){
 A.ok(f.setContact(N-2n-200001n*m.ss_rod_sites(),37))
 f.triggerPourImpulse(1.29)
}
let checks=0,fields=0
for(const steps of [180,-151,151,-180,180]){
 for(let j=0;j<Math.abs(steps);j++){
    arena.fill(j%3===0?255:(j*17+7)&255)
    for(const {f} of [live,ref])f.stepExact(Math.sign(steps))
    A.deepEqual(worldState(live),worldState(ref))
    checks++
    if(j%10)continue
    arena.fill(255)
    A.equal(expose(live),expose(ref))
    fields++
 }
}
console.log(JSON.stringify({checks,fields,bytes:live.m.memory.buffer.byteLength,control:ref.m.memory.buffer.byteLength,space:arena.byteLength}))
