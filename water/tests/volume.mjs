// Exercise the actual mobile program, including reconstruction from cold history.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const samples=[]
function run(seed,forms){
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+seed,0x9e3779b9)))
f.setVolumeScale(1.54,3)
f.initContainedWater('tumbler')
function observe(){
 const p=f.profile,d=f.parcelSpacing
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*d,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 const u=new Float32Array(m.memory.buffer,ptr,128)
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 A.equal(c[0],6)
 // Read the textures actually sent to the GPU. Reintegrate on 16
 // Gauss lines per cell with double precision and no histogram.
 const [buffer,w,h,nz]=c.slice(13,17)
 const field=new Uint8Array(m.memory.buffer,buffer,w*h*nz)
 const bed=new Float32Array(m.memory.buffer,c[31],c[32]**2)
 const ids=new Float32Array(m.memory.buffer,c[25],c[26]**3)
 const iso=u[43]*255,dx=u[59],pitch=u[70]
 const pool=bed.reduce((s,v)=>s+v,0)*pitch**2
 const volume=f.count*d**3
 A.equal(u[54],f.count)
 const pos=[.0694318442029737,.3300094782075719,.6699905217924281,.9305681557970263]
 const weight=[.1739274225687269,.3260725774312731,.3260725774312731,.1739274225687269]
 function table(x,z){
   if(!u[71])return 0
   const a=(u[36]+dx*x-u[68])/pitch,b=(u[38]+dx*z-u[69])/pitch
   const i=Math.floor(a),j=Math.floor(b),l=c[32]
   if(i<0||j<0||i>=l-1||j>=l-1)return 0
   const r=a-i,s=b-j,k=i+j*l
   return ((1-s)*((1-r)*bed[k]+r*bed[k+1])+s*((1-r)*bed[k+l]+r*bed[k+l+1]))/dx
 }
 let liquid=0
 function integrate(start,nx,ny,nz,x0,y0,z0){
   for(let z=0;z<nz;z++)for(let y=0;y<ny;y++)for(let x=0;x<nx;x++){
     const k=start+x+w*(y+h*z),l=k+w*h
     const a=field[k],b=field[k+1],c=field[k+w],d=field[k+w+1]
     const e=field[l],f=field[l+1],g=field[l+w],h1=field[l+w+1]
     if(Math.max(a,b,c,d,e,f,g,h1)<=iso)continue
     const bottom=u[37]/dx+y0+y
     if(bottom>=u[71]/dx && Math.min(a,b,c,d,e,f,g,h1)>iso){liquid++;continue}
     for(let i=0;i<4;i++)for(let j=0;j<4;j++){
       const r=pos[i],s=pos[j]
       const lower=(a+(b-a)*r)*(1-s)+(e+(f-e)*r)*s
       const upper=(c+(d-c)*r)*(1-s)+(g+(h1-g)*r)*s
       if(lower<=iso && upper<=iso)continue
       const near=lower>iso?0:(iso-lower)/(upper-lower)
       const far=upper>iso?1:(iso-lower)/(upper-lower)
       const hidden=bottom>=u[71]/dx?0:table(x0+x+r,z0+z+s)-bottom
       liquid+=weight[i]*weight[j]*Math.max(0,far-Math.max(near,hidden))
     }
   }
 }
 if(u[39]===2)integrate(0,w-1,h-1,nz-1,...u.slice(76,79))
 else if(u[39]===1)for(let j=0;j<ids.length;j++)if(ids[j]){
   const s=ids[j]-1,start=9*((s&15)+w*(((s>>4)&15)+h*(s>>8)))
   integrate(start,8,8,8,(j&63)*8,((j>>6)&63)*8,(j>>12)*8)
 }
 const measured=liquid*dx**3+pool
 const error=Math.abs(measured/volume-1)
 A.ok(error<.002,JSON.stringify({step:f.simStep,error,measured,volume}))
 return {error,iso,mode:u[39],share:pool/volume}
}
for(const form of forms){
 f.initContainedWater(form)
 f.stepExact(54)
 if(form==='tumbler'&&seed===7){
   f.setContainer('open')
   f.stepExact(29);samples.push(observe())
   f.stepExact(10);samples.push(observe())
   f.stepExact(-10);A.deepEqual(observe(),samples[0])
 }else if(form==='goblet'){
   f.triggerPourImpulse(1.34)
   for(const count of [61,32,43]){
     f.stepExact(count);samples.push(observe())
   }
 }else{
   for(let j=1;j<=38;j++){
     f.direct=true;f.liftTarget=.5*.751*(1-Math.cos(Math.PI*j/38));f.stepExact(1)
   }
   f.stepExact(18);f.releaseSpeed.fill(0);f.release()
   for(const count of [28,10,13,25]){
     f.stepExact(count);A.ok(f.fragmentCount>0);samples.push(observe())
   }
 }
}
}
// A second material opens a wider fan. At date 76 this approaches
// the same volume through the paged field used on narrower devices.
run(7,['tumbler','bowl','flask','goblet'])
run(15,['tumbler'])
A.ok(samples.some(s=>s.mode===1)&&samples.some(s=>s.mode===2))
A.ok(samples.some(s=>s.share>.8)&&samples.some(s=>s.share<.1))
console.log('integrated moving stream and pool',samples.length,'max relative error',Math.max(...samples.map(x=>x.error)))
