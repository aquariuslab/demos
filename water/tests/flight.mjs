// A released glass and its contents form one airborne system. Give the
// water a lateral impulse. The shell should respond while total momentum
// follows the free-flight solution, including during a cold replay.
import { readFileSync } from 'node:fs'
import { strict as A } from 'node:assert'
import { transpile, ModuleKind, ScriptTarget } from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const g=9.80665
const near=(a,b,eps)=>A.ok(Math.abs(a-b)<eps,JSON.stringify({a,b,eps}))
function flight(velocity) {
  const m=new WebAssembly.Instance(mod).exports
  m.ss_v12_init()
  const f=new FluidKernel()
  f.setVolumeScale(1.54,3)
  f.bindMachine(m,mod)
  f.initContainedWater('tumbler')
  f.stepExact(55)
  const p=f.profile
  const arm=m.ss_glass_centre(p.rBase,p.rRim,p.height,p.base,p.wall)
  const frustum=(a,b,h)=>Math.PI*h*(a*a+a*b+b*b)/3
  const outside=frustum(p.rBase,p.rRim,p.height)
  const inside=frustum(p.rBase-p.wall+(p.rRim-p.rBase)*p.base/p.height,p.rRim-p.wall,p.height-p.base)
  const glass=2.5*(outside-inside)/f.parcelSpacing**3
  const total=glass+f.count
  const sum=a=>a.reduce((x,y)=>x+y,0)
  const read=()=>({
    x:(glass*(f.x+arm*Math.sin(f.angle))+sum(f.px))/total,
    y:(glass*(f.liftY+arm*Math.cos(f.angle))+sum(f.py))/total,
    z:(glass*f.z+sum(f.pz))/total,
    u:(glass*f.body[0]+sum(f.vx))/total,
    v:(glass*f.body[1]+sum(f.vy))/total,
    w:(glass*f.body[2]+sum(f.vz))/total,
  })
  f.liftY=f.liftTarget=.875
  for(let i=0;i<f.count;i++){
    f.py[i]+=f.liftY;f.vx[i]=velocity;f.vy[i]=f.vz[i]=0
  }
  f.body[4]=1
  f.resetXorRingAtCurrentState()
  const before=read()
  const frames=16,t=frames/60
  f.stepExact(frames)
  const after=read()
  A.equal(f.getParcelCounts().spilledParcels,0)
  A.equal(f.impactSpeed,0)
  const drift=Math.hypot(after.x-before.x-t*before.u,after.y-before.y-t*before.v+.5*g*t*t,after.z-before.z-t*before.w)
  console.log({velocity,shellSpeed:f.body[0],angle:f.angle,drift,before,after})
  if(velocity)A.ok(f.body[0]*Math.sign(velocity)>.04)
  near(after.u,before.u,1e-5);near(after.w,before.w,1e-5)
  near(after.v,before.v-g*t,1e-5)
  A.ok(drift<.00001)
  return {f,after,digest:f.stateDigest()}
}
flight(0)
flight(-.35)
const {f,digest}=flight(.35)
f.stepExact(156)
const n=f.fragmentCount
A.ok(n>0)
const target=f.stateDigest()
f.stepExact(-156)
A.equal(f.stateDigest(),digest)
f.stepExact(156)
A.equal(f.stateDigest(),target)
console.log('passed opposed sloshes, free fall and replay across impact',n)
