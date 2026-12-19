// Cross actual ordered bends, including redundant poses, removals,
// translated capsules, clamped walls and a loop ending where it began.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
function boot(file){
 const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
 const e=new WebAssembly.Instance(new WebAssembly.Module(readFileSync(file)),{env:{memory}}).exports
 const all=Buffer.from(memory.buffer)
 A.ok(e.fluid_init())
 const view=(p,n)=>all.subarray(p,p+n)
 const live=view(e.fluid_state(),e.fluid_state_bytes())
 const xyz=()=>view(e.fluid_xyz(),e.fluid_count()*12)
 const original=Buffer.from(live)
 A.ok(e.fluid_seek(335))
 return {e,live,xyz,original,bytes:e.fluid_bytes(),time:[]}
}
const a=boot(process.argv[2]),b=boot(process.argv[3]||'native/fluid.wasm')
const grip=(j,t,k)=>[0,.79+.38*Math.sin(j/k*6.28),.46+.27*Math.cos(j/k*12.56),.037,0,0]
const m=+(process.argv[4]||96)
const path=(t,j,k)=>{
 if(t===0||t===4)return grip(j%k,t,k)
 if(t===2&&j%9===0)return [-1,0,0,0,0,0]
 if(t===2||t===3){
   const x=.8+.43*Math.sin(11*j/k),y=.45+.35*Math.cos(19*j/k)
   return [1,x,y,.018,x+(t===2?.31:-.31),y+.071]
 }
 return [0,j%2?0:1.6,j%3?.9:0,.063,0,0]
}
for(let t=0;t<5;t++){
 const count=t===1?15:m
 for(const q of (t%2?[b,a]:[a,b])){
   const e=q.e
   for(let j=0;j<=count;j++)A.ok(e.fluid_pose(...path(t,j,count)))
   const start=performance.now()
   A.ok(e.fluid_step())
   q.time.push(performance.now()-start)
   A.equal(e.fluid_bytes(),q.bytes)
 }
 A.ok(a.live.equals(b.live),'turn '+t);A.ok(a.xyz().equals(b.xyz()))
 A.equal(a.e.fluid_energy(),b.e.fluid_energy())
}
const inputs=b.e.fluid_input_bytes()
for(let k=339;k>=334;k--){
 for(const {e} of [a,b])A.ok(e.fluid_seek(k))
 A.ok(a.live.equals(b.live),'inverse '+k);A.ok(a.xyz().equals(b.xyz()))
}
for(const {e,live,original} of [a,b]){
 A.ok(e.fluid_seek(0));A.ok(live.equals(original))
 A.equal(e.fluid_forward_count(),340);A.equal(e.fluid_inverse_count(),340)
 A.equal(e.fluid_input_bytes(),inputs);A.equal(e.fluid_open_count(),1)
}
console.log(JSON.stringify({bends:m,inputs,bytes:b.bytes,before:a.time,after:b.time}))
