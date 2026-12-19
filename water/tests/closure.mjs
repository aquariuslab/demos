// Independent pressure derivatives, material addressing and instrument
// checks against the actual freestanding program supplied to the browser.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const load=path=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+path+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
const {glintAddress,probeMoleculeO1,SCALE_TIERS}=await load('hilbertProbe')
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
A.ok(!WebAssembly.Module.exports(mod).some(x=>x.name==='ss_trial'))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const near=(a,b,tol)=>A.ok(Math.abs(a-b)<tol,JSON.stringify({a,b,tol}))
let residual=0,cases=0
for(const [R,H] of [[.015,.03],[.45,.13],[.147,.159],[.09,.09]])
for(const mu of [0,.001,.018,1,120])
for(const U of [-.28,.57]){
  const rho=998.2,x=.3*R,y=-.24*H,z=.21*R,u=(x*x+z*z)/(R*R)
  const p=(a,b,c)=>m.ss_a4_pressure(a,b,c,R,H,U,rho,mu)
  const h=.00001*Math.min(R,H)
  const grad=[(p(x+h,y,z)-p(x-h,y,z))/(2*h),(p(x,y+h,z)-p(x,y-h,z))/(2*h),(p(x,y,z+h)-p(x,y,z-h))/(2*h)]
  const v=[U*x*y/H**2,U*(1-2*u-y*y/H**2),U*z*y/H**2]
  const acc=[U*(v[0]*y+v[1]*x)/H**2,-4*U*(v[0]*x+v[2]*z)/R**2-2*U*v[1]*y/H**2,U*(v[2]*y+v[1]*z)/H**2]
  const lap=[0,-2*U*(4/R**2+1/H**2),0]
  const scale=Math.max(1,...grad.map(Math.abs))
  for(let k=0;k<3;k++)residual=Math.max(residual,Math.abs(rho*acc[k]+grad[k]-mu*lap[k])/scale)
  near(p(R/Math.sqrt(2),0,0),-rho*(U*R/H)**2/8,1.e-8)
  cases++
}
A.ok(residual<1e-7)
const f=new FluidKernel()
const words=Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9))
f.bindMachine(m,mod,words)
A.deepEqual(f.materialWords,words)
A.equal(m.pbit_vault_count(),0)
A.equal(m.pbit_undo_depth(),0)
A.equal(m.ss_material_install(),0)
for(let i=0;i<4;i++)A.equal(m.pbit_seal_word(i),0n)
for(const v of [f.vx,f.vy,f.vz]){
 const mean=v.reduce((a,b)=>a+b,0)/v.length
 const temp=v.reduce((a,b)=>a+b*b,0)/v.length*(998.2*f.parcelSpacing**3)/1.380649e-23
 near(mean,0,1e-15);near(temp,293.15,4)
}
function at(id,tier){return probeMoleculeO1(id,tier,f.px,f.py,f.pz,f.parcelSpacing,f.volumeScale)}
for(const tier of [0,1,2,3]){
 const pop=SCALE_TIERS[tier].population, per=pop/8192n
 A.equal(at(-1n,tier),null);A.equal(at(pop,tier),null)
 for(let i=0;i<8192;i++){
    const first=per*BigInt(i),last=first+per-1n
    const g=glintAddress(i,words[i],tier)
    A.ok(g>=first&&g<=last)
    if(i%263 && i!==8191)continue
    A.equal(at(first,tier).cell,i);A.equal(at(last,tier).cell,i)
    A.notEqual(at(last,tier).x,at(last-1n,tier).x)
    A.ok(at(g,tier).y>f.py[i])
 }
}
f.setVolumeScale(1.54,3);f.initContainedWater('tumbler')
function inspect(){
 const u=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 const p=f.profile
 u.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*f.parcelSpacing,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 u[48]=f.x;u[49]=f.z
 const ptr=m.ss_plate_prepare()
 const lens=new Float32Array(m.memory.buffer,ptr,128),cmd=new Uint32Array(m.memory.buffer,ptr+512,37)
 A.equal(lens[3],1170);A.equal(lens[7],2532);A.equal(cmd[0],6)
 A.ok([...lens].every(Number.isFinite))
 if(lens[39]){
   A.equal(lens[54],f.count);A.ok(lens[59]>0)
   A.ok(cmd[16]>1 && cmd[16]<=lens[80] && lens[80]<=256)
   A.ok(cmd[14]*cmd[15]*lens[80]<=144**3)
   if(lens[39]===1)A.ok(lens[63]>0 && lens[63]<=4096)
 }
 A.equal(cmd[5],1)
 return {mode:lens[39],extent:cmd[16],sites:cmd[2]}
}
const plate=inspect()
let match=0
for(let i=0;i<f.count;i++){
 const id=glintAddress(i,words[i],3)
 A.equal(f.surfaceAddress(i),id)
 const point=probeMoleculeO1(id,3,f.px,f.py,f.pz,f.parcelSpacing,f.volumeScale,f.materialContact(id).offset2)
 const a=new Float64Array(m.memory.buffer,m.ss_surface_packet(i,f.parcelSpacing)+16,4)
 A.equal(a[0],point.x);A.ok(Math.abs(a[1]-point.y)<1e-14);A.equal(a[2],point.z)
 match++
}
A.equal(match,f.count)
const beforeHeat=f.viscousHeat.slice()
const before=f.stateDigest(),sample=glintAddress(2180,words[2180],3),start=at(sample,3)
f.applySplashImpulse(.5,.42,.55)
A.ok(Math.min(...f.vy)<-.3 && Math.max(...f.vy)>.13)
f.stepExact(18)
const tap=f.stateDigest()
const tapHeat=f.viscousHeat.slice()
A.ok(f.viscousHeatJ>0 && Number.isFinite(f.viscousHeatJ))
A.ok(tapHeat.every((x,i)=>x>=beforeHeat[i]))
f.stepExact(-18);A.equal(f.stateDigest(),before);A.deepEqual(f.viscousHeat,beforeHeat)
f.stepExact(18);A.equal(f.stateDigest(),tap);A.deepEqual(f.viscousHeat,tapHeat)
f.triggerPourImpulse(1.34)
f.stepExact(57);const mid=inspect()
f.stepExact(78);const late=inspect()
A.ok(mid.mode>0 && late.mode>0)
const end=at(sample,3),final=f.stateDigest()
const endHeat=f.viscousHeat.slice(),heatJ=f.viscousHeatJ
A.ok(heatJ>0 && Number.isFinite(heatJ))
A.ok(endHeat.every((x,i)=>x>=tapHeat[i]))
A.equal(end.cell,start.cell);A.notEqual(end.x,start.x)
f.stepExact(-153);A.equal(f.stateDigest(),before);A.deepEqual(at(sample,3),start)
f.stepExact(153);A.equal(f.stateDigest(),final);A.deepEqual(at(sample,3),end)
A.deepEqual(f.viscousHeat,endHeat)
f.initContainedWater('bowl')
A.equal(f.viscousHeatJ,0)
f.stepExact(-1);A.deepEqual(f.viscousHeat,endHeat)
console.log({cases,residual,heatJ,markers:f.count,match,layouts:[plate.mode,mid.mode,late.mode],tap,final})
