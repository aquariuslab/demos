// Whole-step and split calls must see precisely the same pressure,
// thermal words, inlet and applied poses at every common boundary.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'native/fluid.wasm'))
function open(){
 const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
 const buf=Buffer.from(memory.buffer)
 for(let i=0;i<8192;i++)buf.writeUInt32LE(Math.imul(i+3,2246822519)>>>0,17*65536+i*4)
 const e=new WebAssembly.Instance(mod,{env:{memory}}).exports
 A.equal(e.fluid_init(),1)
 const n=e.fluid_parts()
 const bytes=e.fluid_bytes()
 const live=buf.subarray(e.fluid_state(),e.fluid_state()+e.fluid_state_bytes())
 const hash=()=>{
   const h=createHash('sha256').update(live)
   for(const [addr,len] of [[e.fluid_xyz(),12*e.fluid_count()],[e.fluid_obstacle(),96],[e.fluid_inlet(),12]])
     h.update(buf.subarray(addr,addr+len))
   return h.update(JSON.stringify([e.fluid_clock(),e.fluid_phase(),e.fluid_time(),e.fluid_energy(),e.fluid_emit_start(),e.fluid_emit_count(),e.fluid_applied(),e.fluid_legs()])).digest('hex')
 }
 const seek=t=>{
   A.equal(e.fluid_seek_phase(Math.floor(t/n),t%n),1)
   A.equal(e.fluid_clock()*n+e.fluid_phase(),t)
   A.equal(e.fluid_bytes(),bytes)
   A.equal(e.fluid_open_count(),1)
 }
 return {e,n,hash,seek,live}
}
const {e,n,hash,seek,live}=open(),p=open()
A.equal(n,5)
A.equal(e.fluid_seek_phase(0,n),0); A.equal(e.fluid_seek_phase(-1,1),0)
A.equal(e.fluid_seek_phase(2147483647,1),0)
const known=[hash()]
const route=[1,2,4,5,6,8,11,14,15,21,23,35,39,40,54,70,73,76,79,87]
function touch(id,engine,changed=false){
 if(id===2||id===15)return A.ok(engine.fluid_pose(-1,0,0,0,0,0))
 for(const [j,[x,y]] of [[.30,.055],[.70,.055],[.70,.25],[.30,.25],[.30,.055]].entries()){
   if(changed&&j===2)continue
   A.ok(engine.fluid_pose(0,x,y,.04,0,0))
 }
}
const end=124
for(let i=0;i<end;i++){
 if(route.includes(i)){
   touch(i,e)
   A.equal(e.fluid_seek_phase(Math.floor(i/n),i%n),0)
 }
 seek(i+1)
 known.push(hash());A.notEqual(known[i],known[i+1])
}
const inputs=e.fluid_input_bytes()
for(let i=end-1;i>=0;i--){
 seek(i);A.equal(hash(),known[i],'inverse '+i)
 A.equal(e.fluid_input_bytes(),inputs);A.equal(e.fluid_forward_parts(),end)
}
A.equal(e.fluid_inverse_parts(),end)
for(const i of [0,...route,end]){
 p.seek(i);A.equal(p.hash(),known[i],'grouped '+i)
 if(route.includes(i))touch(i,p.e)
}
for(const i of [120,119,82,29,2,0,80,81,1,7,123,87,1,end]){
 seek(i);A.equal(hash(),known[i],'split '+i)
}
live[3933*120+40]^=1
const altered=hash()
seek(0);A.notEqual(hash(),known[0]);seek(end);A.equal(hash(),altered)
live[3933*120+40]^=1
seek(1);touch(1,e,true);seek(2);A.notEqual(hash(),known[2])
seek(1);A.equal(hash(),known[1])
touch(1,e);seek(2);A.equal(hash(),known[2]);seek(0);A.equal(hash(),known[0])
console.log({end,changes:route.length,inputs,bytes:e.fluid_bytes(),opens:e.fluid_open_count(),rebuilds:e.fluid_rebuild_count()})
