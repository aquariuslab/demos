import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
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
// Verify the actual program embedded in the page against the native
// program. A draw or a synchronizing status query here fails the test.
const {runInNewContext}=await import('node:vm')
const {contained}=await import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/plateGL.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const html=readFileSync('dist/index.html','utf8')
const source=html.match(/<\/canvas><script>([\s\S]*?)<\/script>/)?.[1]
A.ok(source)
const fragments=[]
const gl={
  VERTEX_SHADER:1,FRAGMENT_SHADER:2,
  getExtension(key){return key==="OES_texture_float_linear"?{}:null},createProgram(){return {}},createShader(type){return type},
  shaderSource(type,text){if(type===2)fragments.push(text)},
  compileShader(){},attachShader(){},deleteShader(){},linkProgram(){},flush(){}
}
const canvas={getContext(type){A.equal(type,'webgl2');return gl}}
runInNewContext(source,{document:{getElementById(id){A.equal(id,'water-viewport');return canvas}}})
const bytes=new Uint8Array(m.memory.buffer,m.ss_plate_source())
const shader=new TextDecoder().decode(bytes.subarray(0,bytes.indexOf(0)))
A.equal(shader,readFileSync('native/plate.frag','utf8'))
A.deepEqual(fragments,[readFileSync('native/resolve.frag','utf8'),contained(shader)])
A.equal(canvas.pendingOptics.source,fragments[1])
A.ok(fragments[1].includes('float levelHit(') && !fragments[1].includes('float stream('))
gl.getExtension=()=>null
fragments.length=0
runInNewContext(source,{document:{getElementById(id){A.equal(id,'water-viewport');return canvas}}})
A.equal(fragments.at(-1),contained(shader).replace("#version 300 es","#version 300 es\n#define FIELD_FETCH 1"))
A.equal(canvas.pendingOptics.source,contained(shader))
A.equal(fragments[0],readFileSync("native/resolve.frag","utf8"))
let samples=0
function observe(){
 const p=f.profile,d=f.parcelSpacing
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*d,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 const u=new Float32Array(m.memory.buffer,ptr,128)
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 A.equal(u[31],1)
 A.equal(u[39],0)
 A.equal(c[5],1)
 const field=new Float32Array(m.memory.buffer,c[1],c[2]*c[3])
 let low=Infinity,high=-Infinity
 for(let i=0;i<field.length;i++){
   low=Math.min(low,field[i])
   high=Math.max(high,field[i])
   samples++
 }
 // Bound all texels, even the dry continuation under the inner wall.
 // The shader's extra capillary rise is between zero and .020.
 A.ok(u[81]<low && u[82]>high+.020)
 A.ok(low-u[81]<.00021 && u[82]-high<.02021)
 return [f.stateDigest(),u[81],u[82],low,high]
}
for(const form of ['tumbler','flask','goblet','bowl']){
 for(const sign of [-1,1]){
   f.initContainedWater(form)
   f.stepExact(54)
   const rest=observe()
   for(let j=1;j<=12;j++){
     f.direct=true;f.angleTarget=sign*.09*j/12;f.liftTarget=.18*j/12;f.stepExact(1)
   }
   const held=observe()
   A.notDeepEqual(held.slice(1),rest.slice(1))
   f.stepExact(-12); A.deepEqual(observe(),rest)
 }
}
console.log('matched both early shaders to the build and bounded',samples,'height samples including rewind')
// One pressure surface supplies the photons and the camera. Holding every
// position fixed while boosting the whole velocity field cannot change
// its normals, and an observation alone cannot change the light with time.
function fields(){
 const ptr=m.ss_plate_prepare()
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 const plane=i=>{
   const n=1+6*i
   return new Uint32Array(m.memory.buffer,c[n],c[n+1]*c[n+2]*c[n+3]*c[n+4]).slice()
 }
 A.equal(c[5],1)
 return [plane(0),plane(1)]
}
for(const form of ['tumbler','bowl','flask','goblet']){
 f.initContainedWater(form)
 f.stepExact(48)
 observe()
 const orig=f.stateDigest(),ref=fields()
 const vs=[f.vx,f.vy,f.vz],copy=vs.map(v=>v.slice())
 const u=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 try{
   for(const [i,v] of vs.entries())for(let j=0;j<v.length;j++)v[j]+=[1,-.5,.25][i]
   A.deepEqual(fields(),ref,form+' velocity boost')
   u[3]+=83.3125
   A.deepEqual(fields(),ref,form+' optical clock')
 }finally{
   vs.forEach((v,i)=>v.set(copy[i]))
   u[3]=f.simTime
 }
 A.deepEqual(fields(),ref)
 A.equal(f.stateDigest(),orig)
}
console.log('Both height and incident light unchanged under a uniform boost at a fixed pose, four vessels')
// For a stationary field, changing just the camera must reproduce the
// exact command of a fresh evaluation. Include tilted vessels, different
// magnifications and both narrow and wide displays.
let mounts=0
for(const form of ['tumbler','bowl','flask','goblet']){
 f.initContainedWater(form)
 f.stepExact(8)
 observe()
 for(const [w,h] of [[1170,2532],[1206,2622],[2880,1800]]){
  const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
  uniform[1]=w;uniform[2]=h;uniform[25]=.71
  const ptr=m.ss_plate_prepare()
  const cmd=new Uint32Array(m.memory.buffer,ptr,128+37)
  const saved=cmd.slice()
  A.equal(m.ss_plate_camera(0,0,0),0)
  A.equal(m.ss_plate_camera(Infinity,.1,1),0)
  A.equal(m.ss_plate_camera(.1,NaN,1),0)
  A.deepEqual(cmd,saved)
  for(const [yaw,pitch,zoom] of [[-.25,.35,1.25],[.13,1.22,.65],[-1.25,-.35,2],[0,0,1]]){
    const before=f.stateDigest()
    A.equal(m.ss_plate_camera(yaw,pitch,zoom),ptr)
    const camera=cmd.slice()
    A.deepEqual(camera.subarray(16),saved.subarray(16))
    uniform.set([yaw,pitch,zoom],4)
    A.equal(m.ss_plate_prepare(),ptr)
    A.deepEqual(cmd,camera)
    A.equal(f.stateDigest(),before)
    mounts++
  }
 }
}
console.log('Matched complete native commands for',mounts,'changes of camera')
