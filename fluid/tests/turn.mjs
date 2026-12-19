import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync('native/fluid.wasm'))
const heat=new WebAssembly.Module(readFileSync('native/check.wasm'))
const probe=new WebAssembly.Instance(heat,{env:{memory:new WebAssembly.Memory({initial:768,maximum:768,shared:true})}}).exports
A.equal(probe.check_singular(),1024)
console.log('Unpaired momentum heat cases',1024)
A.equal(probe.check_heat(),256*683)
console.log('signed thermal endpoints',256*683)
const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true}),buf=memory.buffer
const hash=x=>createHash('sha256').update(x).digest('hex')
const parent=new Uint8Array(buf,0,28*65536)
for(let i=0;i<parent.length;i++)parent[i]=(13*i+119)&255
const seal=hash(parent)
const e=new WebAssembly.Instance(mod,{env:{memory}}).exports
A.equal(e.fluid_init(),1);A.equal(e.fluid_init(),0)
const live=new Uint8Array(buf,e.fluid_state(),e.fluid_state_bytes())
const mass=new Uint32Array(buf,e.fluid_mass(),e.fluid_mass_cells()),bytes=e.fluid_bytes()
const now=()=>e.fluid_clock(),control=()=>e.fluid_pose
const path=[[.30,.055],[.70,.055],[.70,.25],[.30,.25],[.30,.055]]
function touch(short=false){for(const [j,[x,y]] of path.entries())if(!short||j!==2)A.equal(control()(0,x,y,.04,0,0),1)}
const n=+process.argv[2]||360
const truth=[],marks=[0,1,6,7,8,12,30,45,60,120,240,335,338,n]
let forward=0,inverse=0
function evidence(k){
 A.equal(now(),k)
 A.equal(e.fluid_bytes(),bytes);A.equal(e.fluid_count(),Math.min(65536,3932+184*k))
 A.equal(mass.reduce((sum,v)=>sum+v,0),e.fluid_count()*32768)
 const obstacles=new Float32Array(buf,e.fluid_obstacle(),24)
 const points=new Float32Array(buf,e.fluid_xyz(),3*e.fluid_count())
 for(let i=0;i<points.length;i+=3)A.ok(points[i]>=0&&points[i]<=1.601&&points[i+1]>=0&&points[i+1]<=.901&&points[i+2]>=0&&points[i+2]<=.141)
 for(let j=0;j<6*e.fluid_obstacle_count();j+=6){
   const [type,x,y,r,b,c]=obstacles.subarray(j,j+6)
   const dx=b-x,dy=c-y
   for(let i=0;i<points.length;i+=3){
     const u=points[i]-x,v=points[i+1]-y
     const a=type?Math.max(0,Math.min(1,(u*dx+v*dy)/(dx*dx+dy*dy))):0
     A.ok((u-dx*a)**2+(v-dy*a)**2>=r*r,'solid contact at '+k)
   }
 }
 return [hash(live),hash(points),hash(new Float32Array(buf,e.fluid_obstacle(),24)),e.fluid_energy(),e.fluid_applied()]
}
console.log({bytes,state:live.byteLength,imports:WebAssembly.Module.imports(mod),body:readFileSync('native/fluid.wasm').length})
truth[0]=evidence(0)
for(let k=1;k<=n;k++){
 if(k===7)touch()
 if(k===30)A.equal(e.fluid_pose(1,.64,.3,.05,.94,.2),1)
 if(k===45)A.equal(e.fluid_move(0,1,.59,.29,.05,.89,.19),1)
 if(k===60)A.equal(e.fluid_pose(-1,0,0,0,0,0),1)
 const t=performance.now()
 A.equal(e.fluid_step(),1)
 if(k===7)A.equal(e.fluid_legs(),4)
 const elapsed=performance.now()-t
 forward+=elapsed
 truth[k]=evidence(k)
 if(marks.includes(k))console.log('forward',k,e.fluid_count(),truth[k][0].slice(0,12),truth[k][3].toFixed(3),elapsed.toFixed(3))
}
const controls=e.fluid_input_bytes(),pos=e.fluid_forward_count()
for(let k=n-1;k>=0;k--){
 const t=performance.now()
 A.equal(e.fluid_seek(k),1)
 inverse+=performance.now()-t
 A.deepEqual(evidence(k),truth[k],String(k))
 A.equal(e.fluid_forward_count(),pos)
 A.equal(e.fluid_input_bytes(),controls)
 if(marks.includes(k))console.log('inverse',k,truth[k][0].slice(0,12))
}
A.equal(e.fluid_open_count(),1);A.equal(e.fluid_inverse_count(),n)
A.equal(e.fluid_rebuild_count(),0)
A.equal(e.fluid_seek(n),1);A.deepEqual(evidence(n),truth[n])
// Prove the inverse uses the live phase, including a retiring inlet
// slot. Replaying the same controls from a reset loses this perturbation.
const stride=(e.fluid_mass()-e.fluid_state())/65536
A.equal(stride,120)
const alter=()=>{for(const [i,byte] of [[0,12],[3933,40],[e.fluid_count()-1,20]])live[i*stride+byte]^=1}
alter();const changed=hash(live)
A.notEqual(changed,truth[n][0])
A.equal(e.fluid_seek(0),1);A.notEqual(hash(live),truth[0][0])
A.equal(e.fluid_seek(n),1);A.equal(hash(live),changed)
alter();A.equal(hash(live),truth[n][0])
A.equal(e.fluid_seek(6),1);A.deepEqual(evidence(6),truth[6])
touch(true);A.equal(e.fluid_step(),1);A.equal(e.fluid_legs(),3)
A.notEqual(evidence(7)[1],truth[7][1])
A.equal(e.fluid_seek(6),1);A.deepEqual(evidence(6),truth[6])
touch();A.equal(e.fluid_step(),1);A.deepEqual(evidence(7),truth[7])
A.equal(e.fluid_seek(0),1);A.deepEqual(evidence(0),truth[0])
A.equal(hash(parent),seal)
console.log('verified',{n,forward,inverse,controls,open:e.fluid_open_count(),rebuilds:e.fluid_rebuild_count(),parent:'unchanged',bytes})
