import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel}=await load('fluidKernel')
function world(tier){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(1.54,tier)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}

// Inspect actual child execution as well as the visible digest. Endpoints
// shared with the longer trajectory must not displace a non-stride date.
const reconstruct=FluidKernel.prototype.reconstruct
const forward=FluidKernel.prototype.stepForward
let rebuilds=0,positive=0
FluidKernel.prototype.reconstruct=function(...args){rebuilds++;return reconstruct.apply(this,args)}
FluidKernel.prototype.stepForward=function(...args){if(this.rebuilding)positive++;return forward.apply(this,args)}
for(const n of [25,27]){
 const {m,f}=world(3)
 const known=[f.stateDigest()],bytes=m.ss_visit_bytes()
 for(let i=1;i<=n;i++){f.stepExact(1);known.push(f.stateDigest())}
 const missing=Array.from({length:n+1},(_,i)=>i).filter(t=>!m.ss_visit_at(t))
 for(let i=n-1;i>=0;i--){f.stepExact(-1);A.equal(f.stateDigest(),known[i])}
 for(let i=1;i<=n;i++){f.stepExact(1);A.equal(f.stateDigest(),known[i])}
 console.log({n,missing,positive,rebuilds,bytes,after:m.ss_visit_bytes()})
 A.equal(bytes,m.ss_visit_bytes())
 A.deepEqual(missing,[]);A.equal(rebuilds,0);A.equal(positive,0)
}

// Drop through a coarse interval wider than one stride. Every cold
// subinterval must be disjoint from those already recovered on the way
// back. The trajectory stays in the existing visit allocation.
{
 const {m,f}=world(3)
 f.stepExact(55)
 f.liftY=f.liftTarget=.875
 for(let i=0;i<f.count;i++){
   f.py[i]+=f.liftY
   f.vx[i]=.35
   f.vy[i]=f.vz[i]=0
 }
 f.body[4]=1
 f.resetXorRingAtCurrentState()
 const n=180, known=[f.stateDigest()],bytes=m.ss_visit_bytes(),memory=m.memory.buffer.byteLength
 for(let t=1;t<=n;t++){f.stepExact(1);known.push(f.stateDigest())}
 A.ok(f.shardCount>1)
 const shards=f.shardCount
 rebuilds=positive=0
 f.stepExact(-n);A.equal(f.stateDigest(),known[0])
 f.stepExact(n);A.equal(f.stateDigest(),known[n])
 A.equal(rebuilds,0);A.equal(positive,0)
 const missing=[]
 for(let i=0;i<n;i++)if(!m.ss_visit_at(i))missing.push(i)
 const crossed=new Set()
 FluidKernel.prototype.reconstruct=function(a,b){
   for(let t=a+1;t<=b;t++){
     A.ok(!crossed.has(t),'duplicate cold evaluation at '+t)
     crossed.add(t)
   }
   rebuilds++
   return reconstruct.call(this,a,b)
 }
 for(let i=n-1;i>=0;i--){f.stepExact(-1);A.equal(f.stateDigest(),known[i])}
 A.deepEqual([...crossed].sort((a,b)=>a-b),missing)
 A.equal(positive,missing.length)
 A.equal(m.ss_visit_bytes(),bytes);A.equal(m.memory.buffer.byteLength,memory)
 console.log({n,shards,missing:missing.length,positive,rebuilds,bytes,memory})
}
