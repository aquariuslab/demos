// A single wet parcel at the origin. No neighbours, no normal pair
// work, no lateral depth gradient. The remaining parcels fall clear.
import {readFileSync} from 'node:fs'
import {strict as assert} from 'node:assert'
const module=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const d=Math.fround(Math.fround(.105)/Math.fround(1.34))
const mass=998.2*d**3,nu=1.004e-6,dt=Math.fround(1/120)
// Independently integrate the two spline transfers and the two filters
// at a node. Axis weights multiply, and one grid cell spans d/2.
const spline=[1/6,2/3,1/6],filter=[1,4,6,4,1].map(x=>x/16)
function convolve(a,b){
  const out=new Array(a.length+b.length-1).fill(0)
  a.forEach((x,i)=>b.forEach((y,j)=>out[i+j]+=x*y))
  return out
}
const weights=[spline,filter,[1,0,4,0,6,0,4,0,1].map(x=>x/16),spline].reduce(convolve)
const h=4*d*weights[weights.length>>1]**2
function test(u,w,airborne){
  const m=new WebAssembly.Instance(module).exports
  m.ss_v12_init()
  const n=m.ss_wsim_count()
  const [x,y,z,vx,vy,vz]=['px','py','pz','vx','vy','vz'].map(k=>
    new Float32Array(m.memory.buffer,m['ss_wsim_'+k+'_ptr'](),n))
  const heat=new Float64Array(m.memory.buffer,m.ss_wsim_heat_ptr(),n)
  for(let i=1;i<n;i++){
    x[i]=(i&31)*.4;y[i]=2+((i>>5)&7)*.4;z[i]=(i>>8)*.4
  }
  y[0]=(airborne?5:.46)*d
  vx[0]=u;vz[0]=w
  const initial=vx[0]**2+vz[0]**2
  const re4=4*Math.sqrt(initial)*h/nu
  const laminar=3*nu/(h*h)
  const turbulent=re4 ? .316/8*Math.sqrt(initial)/h/re4**.25 : 0
  const gain=airborne?1:1/(1+dt*Math.max(laminar,turbulent))
  m.ss_wsim_step_sub(dt,0,0,0,.4,.4,1,.08,.028,0,0,0,0,0,0,0,0,1,0)
  assert.equal(m.ss_wsim_interactions(),0)
  assert.ok(Math.hypot(vx[0]-gain*u,vz[0]-gain*w)<2e-6)
  assert.ok(vy[0]<=0 && (airborne || vy[0]===0))
  const lost=.5*mass*(initial-vx[0]**2-vz[0]**2)
  assert.ok(heat.every((q,i)=>i?q===0:q>=0))
  assert.ok(Math.abs(lost-heat[0])<1e-8*Math.max(1,initial),JSON.stringify({lost,heat:heat[0]}))
  if(!airborne && initial>0)assert.ok(heat[0]>0)
  else if(airborne)assert.equal(heat[0],0)
  else assert.ok(heat[0]<1e-18) // roundoff in the symmetric gradient
}
for(const [u,w] of [[0,0],[.004,-.003],[.2,.15],[3,-4],[-4,3]]){
  test(u,w,false)
  test(u,w,true)
}
console.log('table shear, two flow regimes and wall heat verified')
