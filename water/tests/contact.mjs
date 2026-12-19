// Exercise the vessel and the same compact history used by the browser.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile,ModuleKind,ScriptTarget} from 'typescript'
const ts=readFileSync('src/engine/fluidKernel.ts','utf8')
const js=transpile(ts,{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
function make(){
  const m=new WebAssembly.Instance(mod).exports
  m.ss_v12_init()
  const f=new FluidKernel()
  f.setVolumeScale(1.54,3)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {f,m}
}
// An isolated bead approaching either side of the lip must leave with
// no inward velocity. A separating bead keeps its outward momentum.
for (const outer of [-1,1])for(const direction of [-1,1]){
  const {m,f}=make(),r=.6,wall=.04,H=1.7,dt=1e-5
  const nx=.6*outer,ny=.8,R=r-.5*wall
  // Put the other markers outside the vessel and out of contact.
  for(let i=1;i<f.count;i++){
    f.px[i]=3+(i%32)*.4;f.py[i]=2+Math.floor(i/1024)*.4;f.pz[i]=(i>>5&31)*.4
    f.wasInside[i]=0
  }
  f.px[0]=R+nx*.04;f.py[0]=H+ny*.04;f.pz[0]=0
  f.vx[0]=nx*direction;f.vy[0]=ny*direction;f.vz[0]=.25
  f.wasInside[0]=0
  m.ss_wsim_begin(0n)
  m.ss_wsim_step_sub(dt,0,0,1,r,r,H,.08,wall,0,0,0,0,0,0,0,0,1,0)
  const x=Math.hypot(f.px[0],f.pz[0])-R,y=f.py[0]-H
  const v=(x*f.vx[0]+y*f.vy[0])/Math.hypot(x,y)
  A.ok(Math.abs(Math.hypot(x,y)-(.46*.105/1.34+wall/2))<2e-6)
  A.ok(Math.abs(v-Math.max(direction,0))<.001,JSON.stringify({outer,direction,v}))
  A.ok(Math.abs(f.vz[0]-.25)<.001)
  A.equal(f.wasInside[0],0)
  A.equal(f.supported[0],1)
  m.ss_wsim_begin(1n)
  A.equal(f.supported[0],0)
}
{
  const {f}=make()
  for(let i=0;i<180&&!f.canSleep();i++)f.stepExact(1)
  A.ok(f.canSleep())
  f.wasInside[0]=0;f.py[0]=.6;f.supported[0]=0
  A.ok(!f.canSleep(),'a free bead holds the clock awake')
  f.supported[0]=1
  A.ok(f.canSleep(),'a stationary bead in contact can rest')
  f.vy[0]=-.55
  A.ok(!f.canSleep(),'contact cannot suppress a moving bead')
}
{
  const {f}=make(),digests=[f.stateDigest()]
  let synchronous=0
  const warm=f.warm
  f.warm=function(index,now){if(now)synchronous++;return warm.call(this,index,now)}
  for(let i=0;i<241;i++){
    if(i===50)f.applySplashImpulse(.51,.48,.85)
    if(i===132)f.triggerPourImpulse(1.12)
    f.stepExact(1)
    if(!(f.simStep%7)||[48,97,143,144,145,192,193,241].includes(f.simStep))digests[f.simStep]=f.stateDigest()
  }
  const history=f.historyBytes
  A.ok(history<22e6,history)
  let reads=0
  for(const end of [193,191,194,144,146,143,97,153,50,142,48,0,241,0,241]){
    while(f.simStep!==end){
      f.stepExact(Math.sign(end-f.simStep))
      if(digests[f.simStep]){
        A.equal(f.stateDigest(),digests[f.simStep],'step '+f.simStep)
        reads++
      }
    }
  }
  A.equal(synchronous,0,'no cold block rebuilt synchronously')
  console.log({reads,synchronous,history})
}
