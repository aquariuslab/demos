// Read the same texture descriptors as the browser. Exercise a spreading
// splash, a paged field, then a smaller contiguous field on both time paths.
// Run from the aquarius-water root, as the original: node tests/exposure.mjs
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
// Independent receiving storage. Check every represented word, including
// zeros outside the requested boxes and layers exposed by a depth change.
// Plane 0 is the contained surface. It was outside the original check.
const PLANES=[0,1,2,5]
// BASELINE=1 measures an unmodified module with the same counters. It
// skips the two controls below, which that module is expected to fail.
const baseline=!!process.env.BASELINE
const receiver=new Map()
let accepted=0,submitted=0,reference=0,clears=0,shrinks=0,observations=0
const sent=[0,0,0,0,0,0],whole=[0,0,0,0,0,0],calls=[0,0,0,0,0,0]
// One ordinary admission per observed date. Compare these across modules.
const ordinary={bytes:[0,0,0,0,0,0],whole:[0,0,0,0,0,0],calls:[0,0,0,0,0,0]}
let held=0,altered=0
// The surface, light map and full film are admitted word for word.
const exact=(i,w)=>i===0||i===1||(i===5&&w===256)
function fieldCheck(buf,ptr,reset=false,only=PLANES){
 if(reset)receiver.clear()
 const cmd=new Uint32Array(buf,ptr+512,37)
 const lens=new Float32Array(buf,ptr,128)
 for(const i of only){
  const [loc,w,h,d,c]=cmd.slice(i*6+1,i*6+6),capacity=i===2?lens[80]:1,b=c*4||1
  const size=w*h*d*b,layout=[w,h,b,capacity].join('/'),data=new Uint8Array(buf,loc,size)
  const empty=receiver.get(i)?.layout!==layout
  if(empty)receiver.set(i,{layout,depth:0,texture:Buffer.alloc(w*h*capacity*b)})
  const device=receiver.get(i)
  if(device.depth>d)shrinks++
  const written=device.texture,old=Buffer.from(data)
  const count=m.ss_plate_boxes(i,+empty)
  reference+=size;whole[i]+=size
  if(!count){
   written.set(data);submitted+=size;sent[i]+=size;calls[i]++
  }else for(let part=0;part<count;part++){
   const start=m.ss_plate_box(i,part)
   if(!start)continue
   const [offset,x,y,z,nx,ny,nz]=new Uint32Array(buf,start,7)
   A.ok(x+nx<=w&&y+ny<=h&&z+nz<=capacity&&nx*b%4===0&&nz>0&&ny>0&&nx>0)
   let row=offset
   for(let k=z;k<z+nz;k++)for(let j=y;j<y+ny;j++,row+=nx*b){
    const to=((k*h+j)*w+x)*b
    const run=new Uint8Array(buf,row,nx*b)
    written.set(run,to)
    if(k>=d)clears+=nx*b
   }
   submitted+=nx*ny*nz*b;sent[i]+=nx*ny*nz*b;calls[i]++
  }
  const bad=old.compare(written.subarray(0,size))
  if(bad)throw Error('incorrect exposure '+[i,w,h,d,device.depth,accepted,old.findIndex((v,j)=>v!==written[j])])
  A.ok(old.equals(data),'damaged native field '+i)
  if(size<written.length&&device.depth>d){
    const high=written.subarray(size,device.depth*w*h*b)
    A.equal(high.findIndex(x=>x!==0),-1)
  }
  device.depth=d;accepted++
 }
}
// The same prepared plate offered again holds the same words. A field
// admitted word for word then sends nothing and stays exact.
function offerAgain(buf,ptr){
 const cmd=new Uint32Array(buf,ptr+512,37)
 for(const i of PLANES){
  const w=cmd[i*6+2]
  if(!exact(i,w))continue
  const before=sent[i]
  fieldCheck(buf,ptr,false,[i])
  A.equal(sent[i]-before,0,'unchanged field crossed again '+i)
  held++
 }
}
// Alter one word of a native field after admission. That texel alone
// crosses. Put the word back: it alone crosses again. A stale receiver
// would fail the comparison in fieldCheck with 'incorrect exposure'.
function alterOne(buf,ptr,i,texel){
 const cmd=new Uint32Array(buf,ptr+512,37)
 const [loc,w,h,,c]=cmd.slice(i*6+1,i*6+6),b=c*4
 if(!exact(i,w)||texel>=w*h)return
 const word=new Uint32Array(buf,loc+texel*b,1)
 for(let pass=0;pass<2;pass++){
  const before=sent[i]
  word[0]^=0x80000000
  fieldCheck(buf,ptr,false,[i])
  A.equal(sent[i]-before,b,'one altered texel '+i)
  altered++
 }
}
// Reference from the original per-beam descent at 78f8da3. Include
// every binary32 sample of the transmitted RGB and incident flux.
const light=createHash('sha256')
function observe(){
 const p=f.profile,pitch=f.parcelSpacing
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*pitch,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 const cmd=new Uint32Array(m.memory.buffer,ptr+512,37)
 const [at,w,h,depth,channels]=cmd.subarray(7,12)
 A.equal(channels,4)
 light.update(new Uint8Array(m.memory.buffer,ptr+74*4,8))
 light.update(new Uint8Array(m.memory.buffer,at,4*w*h*depth*channels))

 const before=f.stateDigest()
 const s0=sent.slice(),w0=whole.slice(),c0=calls.slice()
 fieldCheck(m.memory.buffer,ptr)
 for(const i of PLANES){
  ordinary.bytes[i]+=sent[i]-s0[i];ordinary.whole[i]+=whole[i]-w0[i];ordinary.calls[i]+=calls[i]-c0[i]
 }
 observations++
 if(!(observations%17))fieldCheck(m.memory.buffer,ptr,true)
 if(!baseline){
  offerAgain(m.memory.buffer,ptr)
  if(observations%9===0){
    // A full standalone cutaway is entitled to overwrite the band.
    // The site must renew the actual receiver, even when it is dirty.
    const at=m.ss_v12_rgba_ptr()
    new Uint8Array(m.memory.buffer,at,4194304).fill(0xb7)
    fieldCheck(m.memory.buffer,ptr,false,[0,1,5])
    offerAgain(m.memory.buffer,ptr)
  }
  if(!(observations%5)){
   alterOne(m.memory.buffer,ptr,0,37*64+11)
   alterOne(m.memory.buffer,ptr,1,70*128+40)
   alterOne(m.memory.buffer,ptr,5,131*256+97)
  }
 }
 A.equal(before,f.stateDigest())
}
for(const form of ['tumbler','bowl','flask','goblet']){
 f.initContainedWater(form)
 f.stepExact(3)
 observe()
 f.triggerPourImpulse(1.29)
 let t=0
 for(const n of [1,4,10,12,24,35,48,55,64,71,75,81,84,88,97,100,106,111,113,120,130,134,144,174,207,260,300,358,359,390,450,425,390,359,358,230,163,119,113,82,60,5,0]){
  f.stepExact(n-t);t=n
  observe()
 }
}
A.ok(accepted>=528&&submitted<reference&&shrinks>0)
if(!baseline)A.ok(held>=352&&altered>=140)
// Arrays are per plane 0..5. ordinary.bytes against ordinary.whole is the
// boundary traffic of the 176 observed dates. Run once with BASELINE=1 on
// the unmodified module and once on the new one to read the difference.
// sent, whole and calls also include resets and both controls.
console.log(JSON.stringify({baseline,accepted,submitted,reference,clears,shrinks,observations,held,altered,ordinary,sent,whole,calls}))
A.equal(light.digest('hex'),'c18c58e2505261eb87196720bbdabb41dc1d76a1ff5d93b47d8b4163fec59d21')
