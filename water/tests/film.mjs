// Exercise the actual mobile program, including reconstruction from cold history.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
f.setVolumeScale(1.54,3)
f.initContainedWater('tumbler')
const hash=a=>createHash('sha256').update(a).digest('hex')
function observe(){
 const p=f.profile,d=f.parcelSpacing
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*d,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 const u=new Float32Array(m.memory.buffer,ptr,128)
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 A.equal(c[0],6)
 const N=c[32]
 A.equal(c[33],N);A.equal(c[35],1);A.equal(c[36],1)
 const h=new Float32Array(m.memory.buffer,c[31],N*N)
 const flux=new Float32Array(m.memory.buffer,c[7],4*c[8]*c[9])
 A.ok(h.every(x=>x>=0&&Number.isFinite(x)))
 A.ok(flux.every(x=>x>=0&&Number.isFinite(x)))
 const sum=h.reduce((a,b)=>a+b,0),peak=h.reduce((a,b)=>Math.max(a,b),0)
 const represented=u[72],integral=sum*u[70]**2/d**3
 A.equal(peak,u[71])
 A.ok(Math.abs(integral-represented)<.000002*Math.max(1,represented))
 A.ok(u[75]>=0 && u[75]<=u[74] && u[74]<=64*64)
 if(represented>0){
   A.equal(N,256);A.equal(u[54],f.count)
   A.ok(represented<=f.count && u[73]+represented>=f.count-.001)
   A.ok(peak>0 && u[75]>0)
 }else A.equal(N,1)
 return {tick:f.simStep,digest:f.stateDigest(),height:hash(h),flux:hash(flux),heat:hash(f.viscousHeat),
   represented,integral,peak,rays:u[74],power:u[75],kernels:u[73],mode:u[39]}
}
f.stepExact(54)
const start=observe()
A.equal(start.represented,0)
f.setContainer('open')
const first=observe()
A.equal(first.represented,0)
f.stepExact(19)
const wave=observe()
A.ok(wave.represented>0&&wave.represented<f.count&&wave.kernels>0)
f.stepExact(122)
const pool=observe()
A.equal(pool.represented,f.count)
A.equal(pool.kernels,0)
A.equal(pool.mode,0)
A.ok(pool.peak<wave.peak)
A.notEqual(pool.flux,wave.flux)
f.stepExact(104)
const late=observe()
A.ok(!m.ss_visit_at(20) && !f.inputs.has(19),'recompute an evicted wave without a stored frame or recipe')
f.stepExact(-226)
A.deepEqual(observe(),wave)
f.stepExact(-19)
A.deepEqual(observe(),first)
f.stepExact(-1)
A.deepEqual(observe(),start)
f.stepExact(142)
A.deepEqual(observe(),pool)
f.stepExact(104)
A.deepEqual(observe(),late)
f.initContainedWater('bowl')
const clear=observe()
A.equal(clear.represented,0)
A.equal(clear.peak,0)
A.equal(clear.rays,0)
A.equal(clear.kernels,0)
console.log(JSON.stringify({reversed:246,start,first,wave,pool,late,clear}))
