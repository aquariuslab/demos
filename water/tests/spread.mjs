// J. C. Martin & W. J. Moyce (1952), Table 5, p. 319.
// https://www.math.ntu.edu.tw/~shyue/orch08/benchmarks/lowmach/broken-dam/91519.pdf#page=9
// They released a sector into a fan-shaped channel. Here the full cylinder
// spreads without radial walls. The table is test data only.
import {readFileSync} from 'node:fs'
import {strict as assert} from 'node:assert'
import {transpile,ModuleKind,ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const module=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const a=.05715,g=9.80665,cut=.00018
const means=[
  [.59,.80,1.01,1.17,1.34,1.53,1.70,1.88,2.04,2.23,2.40,2.59,2.77,2.97,3.17],
  [1.19,1.50,1.73,1.92,2.18,2.36,2.59,2.79,2.97,3.20,3.38,3.58,3.76,3.97]
]
// Read actual depth at the threshold used by the optical plate. The
// median over 128 directions avoids timing one detached splash.
function wetRadius(m,f){
  const p=f.profile,d=f.parcelSpacing
  const lens=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
  lens.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,
    1.32*d,0,0,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,0,0])
  const ptr=m.ss_plate_prepare()
  const view=new Float32Array(m.memory.buffer,ptr,128)
  const cmd=new Uint32Array(m.memory.buffer,ptr+512,37)
  const n=cmd[32],h=new Float32Array(m.memory.buffer,cmd[31],n*n)
  assert.equal(n,256)
  const [x0,z0,cell]=view.slice(68,71)
  function height(x,z){
    x=(x-x0)/cell;z=(z-z0)/cell
    if(x<0||x>=n-1||z<0||z>=n-1)return 0
    const i=Math.floor(x),j=Math.floor(z),k=i+j*n,u=x-i,v=z-j
    return (1-v)*((1-u)*h[k]+u*h[k+1])+v*((1-u)*h[k+n]+u*h[k+n+1])
  }
  const rays=[]
  for(let j=0;j<128;j++){
    const x=Math.cos(j*Math.PI/64),z=Math.sin(j*Math.PI/64)
    let lo=0,hi=0
    for(let r=cell*n;r>0;r-=cell/2){
      if(height(x*r,z*r)>=cut){lo=r;hi=r+cell/2;break}
    }
    assert.ok(lo>0)
    for(let k=0;k<10;k++){
      const r=(lo+hi)/2
      if(height(x*r,z*r)>=cut)lo=r
      else hi=r
    }
    rays.push(lo/a)
  }
  rays.sort((x,y)=>x-y)
  return (rays[63]+rays[64])/2
}
function release(ratio){
  const m=new WebAssembly.Instance(module).exports
  m.ss_v12_init()
  const f=new FluidKernel()
  f.bindMachine(m,module,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  const wall=.06*a,depth=ratio*a
  const cylinder={rBase:a+wall,rRim:a+wall,height:depth/.78,base:0,wall}
  Object.assign(f.profile,cylinder)
  f.initContainedWater('tumbler')
  f.setContainer('open')
  Object.assign(f.profile,cylinder)
  assert.ok(Math.abs(f.count*f.parcelSpacing**3/(Math.PI*a*a*depth)-1)<1e-6)
  const start=f.stateDigest()
  const T=means[ratio-1],times=[]
  let step=0,r=wetRadius(m,f)
  const initial=r
  let last=r
  // Half-inch radial marks. T = sqrt(ratio) t sqrt(g/a).
  for(let k=0;k<T.length;k++){
    const target=1+(k+1)*2/9
    while(r<target && step<45){
      last=r;f.stepExact(1);++step;r=wetRadius(m,f)
    }
    assert.ok(last<target && r>=target)
    times.push((step-1+(target-last)/(r-last))/60)
  }
  // The authors synchronized each film at the second mark (Z = 1.44).
  // Keep every other mark, including the one before synchronization.
  const scale=Math.sqrt(a/(ratio*g))
  const error=times.map((t,i)=>1000*((t-times[1])-(T[i]-T[1])*scale))
  const rms=Math.sqrt(error.reduce((s,x)=>s+x*x,0)/(T.length-1))
  const ms=1000*(times.at(-1)-times[1])
  const measured=1000*(T.at(-1)-T[1])*scale
  console.log({ratio,initial,ms,measured,rms,maximum:Math.max(...error.map(Math.abs))})
  assert.ok(initial>=.95 && initial<=1.13)
  assert.ok(rms<(ratio===1?12:24))
  assert.ok(Math.max(...error.map(Math.abs))<(ratio===1?16:30))
  const end=f.stateDigest(),heat=f.viscousHeat.slice()
  f.stepExact(-step)
  assert.equal(f.stateDigest(),start)
  f.stepExact(step)
  assert.equal(f.stateDigest(),end)
  assert.deepEqual(f.viscousHeat,heat)
  assert.equal(wetRadius(m,f),r)
}
release(1)
release(2)
console.log('two column releases, 27 timed marks and replay verified')
