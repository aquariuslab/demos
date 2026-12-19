// An independent build supplies the original per-particle pressure law.
// Compare the full live field, aperture and controls in both directions.
// No digest of either path is supplied to the other.
import { readFileSync } from 'node:fs'
import { strict as A } from 'node:assert'
const n=+(process.argv[4]||420)
function boot(file){
  const mod=new WebAssembly.Module(readFileSync(file))
  const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
  const bytes=Buffer.from(memory.buffer)
  for(let i=0;i<28*65536;i++)bytes[i]=(i*29+19)&255
  const e=new WebAssembly.Instance(mod,{env:{memory}}).exports
  A.equal(e.fluid_init(),1)
  const view=(addr,size)=>bytes.subarray(addr,addr+size)
  return {e,file,view,work:[[],[]],live:view(e.fluid_state(),e.fluid_state_bytes()),peak:e.fluid_bytes()}
}
const a=boot(process.argv[2]),b=boot(process.argv[3]||'native/fluid.wasm')
A.ok(b.peak<=a.peak)
let verified=0
function compare(k){
  A.ok(a.live.equals(b.live),'physical field at '+k)
  for(const name of ['clock','count','applied','legs','input_bytes','energy','emit_count','obstacle_count'])
    A.equal(a.e['fluid_'+name](),b.e['fluid_'+name](),name+' at '+k)
  for(const [name,bytes] of [['xyz',a.e.fluid_count()*12],['obstacle',96],['inlet',12],['ids',a.e.fluid_count()*4]]){
    const get=q=>q.view(q.e['fluid_'+name](),bytes)
    A.ok(get(a).equals(get(b)),name+' at '+k)
  }
  verified++
}
function step(q,k,back){
  const e=q.e
  if(!back){
    if(k===7||k===335||k===360)for(const [x,y] of [[.3,.055],[.7,.055],[.7,.25],[.3,.25],[.3,.055]])
      A.equal(e.fluid_pose(0,x,y,.04,0,0),1)
    if(k===50||k===340)A.equal(e.fluid_pose(1,.64,.3,.05,.94,.2),1)
    if(k===54||k===344)A.equal(e.fluid_move(0,1,.59,.29,.05,.89,.19),1)
    if(k===80||k===365)A.equal(e.fluid_pose(-1,0,0,0,0,0),1)
  }
  const t=performance.now()
  const result=back?e.fluid_seek(k):e.fluid_step()
  const elapsed=performance.now()-t
  A.equal(result,1); A.equal(e.fluid_clock(),k); A.equal(e.fluid_bytes(),q.peak)
  if(k>=335)q.work[+back].push(elapsed)
}
compare(0)
for(const back of [false,true]){
 for(let i=1;i<=n;i++){
   const k=back?n-i:i
   for(const q of (k&1)?[a,b]:[b,a])step(q,k,back)
   compare(k)
 }
}
const timing=q=>q.work.map(times=>{
 times.sort((x,y)=>x-y)
 return {samples:times.length,median:times[times.length>>1],p95:times[Math.floor(times.length*.95)]}
})
console.log(JSON.stringify({n,verified,bytes:b.live.length,high:[a.peak,b.peak],before:timing(a),after:timing(b)}))
