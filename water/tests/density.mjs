// Read the same texture descriptors as the browser. Exercise a spreading
// splash, a paged field, then a smaller contiguous field on both time paths.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
function run(seed,paged){
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+seed,0x9e3779b9)))
f.setVolumeScale(1.54,3)
f.initContainedWater('tumbler')
const hash=a=>createHash('sha256').update(a).digest('hex')
let mapped=0,cornerError=0
function validateTree(nodes,pieces){
 let wall=0,base=0
 const seen=new Set()
 function walk(i){
   A.ok(i>=0 && i<nodes.length/32)
   const row=nodes.subarray(32*i,32*i+32)
   const bound=(point,extra=0)=>{
     for(let j=0;j<3;j++){
       A.ok(point[j]-extra>=row[j] && point[j]+extra<=row[4+j])
     }
   }
   if(row[7]===0){
     const first=i+1,second=walk(first),end=walk(second)
     for(const child of [first,second]){
       const data=nodes.subarray(32*child)
       bound(data);bound(data.subarray(4))
     }
     A.equal(end,row[3]);return end
   }
   A.equal(row[3],i+1)
   A.ok(row[11]>=0 && row[11]<pieces && !seen.has(row[11]))
   seen.add(row[11])
   const pts=[8,12,16].map(j=>Array.from(row.slice(j,j+3)))
   // The shader uses these three affine rows to recover the same
   // section of the original wall on both sides of a tumbling chip.
   const start=8+384*19+row[11]*9
   const rest=f.body.subarray(start,start+9)
   if(rest[1]===0){
     base++
     A.ok(row.subarray(20).every(x=>x===0))
   }else{
     wall++
     for(const [j,[x,y,z]] of pts.entries()){
       for(let k=0;k<3;k++){
         const [u,v,w,b]=row.slice(20+4*k,24+4*k)
         const d=Math.abs(x*u+y*v+z*w+b-rest[j*3+k])
         A.ok(d<3e-5,'material map drift '+d)
         cornerError=Math.max(cornerError,d)
       }
       mapped++
     }
   }
   const [a,b,c]=pts
   const ab=b.map((x,i)=>x-a[i]),ac=c.map((x,i)=>x-a[i])
   const n=[0,1,2].map(j=>ab[(j+1)%3]*ac[(j+2)%3]-ab[(j+2)%3]*ac[(j+1)%3])
   const h=row[7]/Math.hypot(...n)
   for(const v of pts)for(const sign of [-1,1])bound(v.map((x,j)=>x+sign*h*n[j]))
   return i+1
 }
 A.equal(walk(0),2*pieces-1)
 A.equal(seen.size,pieces)
 A.ok(base>0 && wall>0)
}
let limit=256
function observe(){
 const p=f.profile,pitch=f.parcelSpacing
 const uniform=new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64)
 uniform.set([1,1170,2532,f.simTime,.33,.3,1.035,f.count,1,1.333,0,0,.17,.049,.024,.92,1.32*pitch,0,+p.visible,p.kindCode,p.rBase,p.rRim,p.height,p.base,p.wall,f.angle,f.liftY])
 uniform[48]=f.x;uniform[49]=f.z
 const ptr=m.ss_plate_prepare()
 const u=new Float32Array(m.memory.buffer,ptr,128)
 const c=new Uint32Array(m.memory.buffer,ptr+512,37)
 A.equal(c[0],6)
 const [ptr3,w,h,d,channels,filter]=c.slice(13,19)
 A.equal(channels,0);A.equal(filter,1)
 A.ok(w%4===0 && d>=2 && d<=u[80] && u[80]<=limit && w*h*u[80]<=144**3)
 A.equal(c[20],8);A.equal(c[21],2*f.fragmentCount-1)
 const tree=new Float32Array(m.memory.buffer,c[19],32*c[21])
 validateTree(tree,f.fragmentCount)
 const tex=new Uint8Array(m.memory.buffer,ptr3,w*h*d)
 const pages=new Float32Array(m.memory.buffer,c[25],c[26]**3)
 A.ok(tex.some(x=>x>u[43]*255))
 if(u[39]===2){
   A.equal(c[26],2)
   A.equal(u[79],d-1)
   A.ok([...u.slice(76,79)].every(Number.isInteger))
   // A previous, deeper upload can leave arbitrary data above the dry cap.
   const dry=row=>A.ok(!row.some(Boolean))
   dry(tex.subarray(0,w*h));dry(tex.subarray(-w*h))
   for(let z=0;z<d;z++){
     const slab=tex.subarray(w*h*z,w*h*(z+1))
     dry(slab.subarray(0,w));dry(slab.subarray(-w))
     for(let y=0;y<h;y++){
       A.equal(slab[y*w],0);A.equal(slab[y*w+w-1],0)
     }
   }
 }else{
   A.equal(u[39],1)
   A.equal(c[26],64)
   A.equal(w,144);A.equal(h,144)
   const id=n=>9*((n&15)+w*(((n>>4)&15)+h*(n>>8)))
   const strides=[1,w,w*h]
   let occupied=0,faces=0
   for(let slot=0;slot<pages.length;slot++){
     const page=pages[slot]
     if(!page)continue
     A.ok(Number.isInteger(page) && page>0 && page<=u[63])
     occupied++
     for(let axis=0;axis<3;axis++){
       if(((slot>>(axis*6))&63)===63)continue
       const next=pages[slot+(1<<(axis*6))]
       if(!next)continue
       const a=id(page-1)+8*strides[axis],b=id(next-1)
       // Trilinear filters see the same samples on both sides of a page.
       for(let j=0;j<=8;j++)for(let k=0;k<=8;k++){
         const q=j*strides[(axis+1)%3]+k*strides[(axis+2)%3]
         A.equal(tex[a+q],tex[b+q])
       }
       faces++
     }
   }
   A.equal(occupied,u[63]);A.ok(faces>0)
 }
 return {tick:f.simStep,mode:u[39],level:u[43],size:[w,h,d],origin:[...u.slice(76,79)],
   tree:hash(tree),cells:hash(tex),pages:hash(pages),flux:hash(new Uint8Array(m.memory.buffer,c[7],c[8]*c[9]*16)),state:f.stateDigest()}
}
f.stepExact(54)
for(let j=1;j<=38;j++){
 f.direct=true;f.liftTarget=.5*.751*(1-Math.cos(Math.PI*j/38));f.stepExact(1)
}
f.stepExact(18);f.releaseSpeed.fill(0);f.release()
const released=f.stateDigest()
const origin=f.rewindCapacity
f.stepExact(24)
A.equal(f.fragmentCount,0)
const before=f.stateDigest()
f.stepExact(2)
A.ok(f.fragmentCount>0)
const broken=f.stateDigest()
f.stepExact(25)
const near=observe()
A.equal(near.mode,2);A.ok(near.size[0]>144)
const first=[]
for(let k=52;k<=76;k++){
 f.stepExact(1)
 if(k>=71&&k<=73){
   const p=observe()
   A.equal(p.mode,paged&&k>=72?1:2)
   first.push(p)
 }
}
const far=observe()
if(paged){
A.equal(far.mode,1)
// The same 3D field fits a long window on a device with wider textures.
// Read and compare every sample in the window, including empty regions.
const plate=m.ss_plate_prepare()
const command=new Uint32Array(m.memory.buffer,plate+512,37)
const bricks=new Uint8Array(m.memory.buffer,command[13],144*144*command[16]).slice()
const ids=new Float32Array(m.memory.buffer,command[25],64**3).slice()
limit=512
m.ss_plate_max_axis(limit)
const wide=observe()
A.equal(wide.mode,2);A.ok(Math.max(...wide.size)>256)
A.equal(wide.level,far.level);A.equal(wide.flux,far.flux);A.equal(wide.state,far.state);A.equal(wide.tree,far.tree)
const [w,h,d]=wide.size
const voxels=new Uint8Array(m.memory.buffer,command[13],w*h*d)
let occupied=0
for(let k=0;k<d;k++)for(let j=0;j<h;j++)for(let i=0;i<w;i++){
 const x=i+wide.origin[0],y=j+wide.origin[1],z=k+wide.origin[2]
 const page=ids[(x>>3)+64*((y>>3)+64*(z>>3))]-1
 const base=9*((page&15)+144*(((page>>4)&15)+144*(page>>8)))
 const density=page<0?0:bricks[base+(x&7)+144*((y&7)+144*(z&7))]
 A.equal(voxels[i+w*(j+h*k)],density)
 if(density)occupied++
}
A.ok(occupied>0)
limit=256
m.ss_plate_max_axis(limit)
A.deepEqual(observe(),far)
 }else{
 A.equal(far.mode,2)
 A.ok(Math.max(...far.size)<=256)
}
// Keep the historical probes and bracket every new window transition.
// The second impact crosses six times between steps 71 and 87.
const transitions=[77,78,79,81,82,83,84,85,86,87,88,89,90,91,95,96,97,100,103,104,105,106,107,108,109,116,132,144,159,160,161,163,164,165,188]
  .map(k=>[k,paged&&((k>=78&&k<=81)||(k>=84&&k<=86))?1:2])
let step=76
const saved=transitions.map(([k,mode])=>{
  f.stepExact(k-step);step=k
  const r=observe()
  A.equal(r.mode,mode)
  return r
})
f.stepExact(84)
// Specifically evict the transition in which the cracks formed.
A.ok([origin+24,origin+25].every(t=>!f.inputs.has(t)&&!m.ss_visit_at(t+1)))
f.stepExact(-221);A.deepEqual(observe(),near)
f.stepExact(-25);A.equal(f.stateDigest(),broken)
f.stepExact(-2);A.equal(f.stateDigest(),before)
f.stepExact(-24);A.equal(f.stateDigest(),released)
A.deepEqual(f.decoder.materialWords,f.materialWords)
f.stepExact(51);A.deepEqual(observe(),near)
f.stepExact(20);A.deepEqual(observe(),first[0])
f.stepExact(1);A.deepEqual(observe(),first[1])
f.stepExact(1);A.deepEqual(observe(),first[2])
f.stepExact(3);A.deepEqual(observe(),far)
step=76
transitions.forEach(([k],i)=>{
  f.stepExact(k-step);step=k
  A.deepEqual(observe(),saved[i])
})
const settled=saved.at(-1)
console.log('density windows and all shared brick faces replayed',near.size,far.size,settled.size)
console.log('replayed impact, material corners',mapped,'max coordinate error',cornerError)
}
run(7,false)
run(15,true)
