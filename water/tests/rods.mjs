import fs from 'node:fs'
import {createHash,randomBytes} from 'node:crypto'
import {strict as A} from 'node:assert'
const bytes=fs.readFileSync('public/space/softspace_vessel12.wasm')
const m=new WebAssembly.Module(bytes)
const e=new WebAssembly.Instance(m).exports
let count=0,states=0,seams=0,driveChecks=0
const seed=process.env.ROD_SEED||randomBytes(16).toString('hex')
let counter=0
const rnd=n=>createHash('sha256').update(seed+'-'+counter++).digest().readUInt32LE()%n
for(const size of [4,6,10,24,42,98,256,1000,2048]){
 const n=BigInt(size)
 for(let trial=0;trial<4;trial++){
 const lane=rnd(2048),packet=rnd(size),delta=rnd(127)-63
 A.equal(e.ss_rod_edit(lane,BigInt(packet),delta),1)
 // Independent, expanded hard rods. At t=0 extract only the initial positions;
 // discover colliding faces from the live gap and the relative velocity.
 let x=Array.from({length:size},(_,i)=>Number(e.ss_rod_position(lane,n,0n,BigInt(i))))
 const start=x.slice(),v=x.map((_,i)=>i%2?-1024:1024),identity=x.map((_,i)=>i)
 const loops=size<100?3*size+5:127
 const walk=(dir,k)=>{
   const contacts=[],claimed=new Set(),sums=Array(12).fill(0)
   for(let a=0;a<size;a++){
    const b=(a+1)%size,close=(v[a]-v[b])*dir
    const gap=x[b]+(b?0:size*1280)-x[a]-256
    if(close<=0||gap>=close)continue
    A.ok(gap>0&&!claimed.has(a)&&!claimed.has(b))
    claimed.add(a);claimed.add(b)
    contacts.push([a,b,gap])
    A.equal(e.ss_rod_hit(lane,n,BigInt(k),BigInt(a)),dir===1?gap:2048-gap)
    if(b===0)seams++
    count++
    let arc=0
    while(Math.floor((arc+1)*size/24)<=Math.floor(a/2))arc++
    sums[arc]+=dir===1?gap:2048-gap
   }
   A.equal(claimed.size,size)
   for(let c=0;c<12;c++){
    const sum=e.ss_rod_sum(lane,n,BigInt(k),BigInt(Math.floor(c*size/24)),BigInt(Math.floor((c+1)*size/24)))
    A.equal(Number(sum),sums[c])
   }
   for(const [a,b,gap] of contacts){
     const t=gap/2048
     x[a]+=dir*(t*v[a]+(1-t)*v[b]);x[b]+=dir*(t*v[b]+(1-t)*v[a]);
     ;[v[a],v[b]]=[v[b],v[a]]
     ;[identity[a],identity[b]]=[identity[b],identity[a]]
   }
   const end=BigInt(dir===1?k+1:k)
   for(let i=0;i<size;i++){
     A.equal(Number(e.ss_rod_position(lane,n,end,BigInt(i))),x[i])
     A.equal(Number(e.ss_rod_origin(n,end,BigInt(i))),identity[i])
     A.equal(v[i],identity[i]%2?-1024:1024);states++
   }
 }
 for(let k=0;k<loops;k++)walk(1,k)
 for(let k=loops-1;k>=0;k--)walk(-1,k)
 A.deepEqual(x,start)
 }
}
const n=e.ss_rod_sites()
A.equal(n*2048n,1000000000000000000n)
for(const step of [0n,1n,n/2n-1n,123456789012345n,123456789012345678n]){
 for(let j=0;j<4;j++){
 const lane=rnd(2048)
 e.ss_rod_edit(lane,0n,0)
 e.ss_wsim_begin(step)
 const channel=e.ss_rod_channel(lane)
 const k=step*2n,site=(n*BigInt(rnd(12))/24n)*2n
 const origin=e.ss_rod_origin(n,k,site)
 const pos=e.ss_rod_position(lane,n,k,site)
 const impact=e.ss_rod_hit(lane,n,k,site)
 e.ss_rod_edit(lane,origin,37)
 A.equal(e.ss_rod_position(lane,n,k,site),pos+37n)
 A.equal(e.ss_rod_hit(lane,n,k,site),impact-37)
 A.equal(e.ss_rod_origin(n,k+2n,(site+2n)%n),origin)
 e.ss_wsim_begin(step)
 A.equal(Math.abs(e.ss_rod_channel(lane)-channel),74)
 e.ss_rod_edit(lane,origin,0)
 e.ss_wsim_begin(step);A.equal(e.ss_rod_channel(lane),channel);driveChecks++
 }
}
const once=(change,quarter=0)=>{
 const ex=new WebAssembly.Instance(m).exports
 ex.ss_v12_init();ex.ss_rod_edit(3,BigInt(quarter)*ex.ss_rod_sites()/4n,change);ex.ss_wsim_begin(0n)
 ex.ss_wsim_step_sub(.002,0,1,0,.4,.4,1,.08,.028,0,0,0,0,0,0,0,0,1,0)
 return new Float32Array(ex.memory.buffer,ex.ss_wsim_vx_ptr(),ex.ss_wsim_count()).slice()
}
const a=once(0),b=once(45)
// A point on the first bond of each quarter must act on its owner
// alone. Broadcast to any of the other three parcels is a failure.
for(let q=0;q<4;q++){
 const v=q?once(45,q):b
 for(let i=0;i<a.length;i++) {
  if(i===q*2048+3)A.notEqual(a[i],v[i])
  else A.equal(a[i],v[i])
 }
}
const t0=performance.now()
for(let k=0n;k<100n;k++)e.ss_wsim_begin(k)
console.log(JSON.stringify({seed,sha256:createHash('sha256').update(bytes).digest('hex'),count,states,seams,driveChecks,channel3:[a[3],b[3]],contactsPerTwoLayers:String(n*2048n),msPerTwoLayersAndMoments:(performance.now()-t0)/100}))
