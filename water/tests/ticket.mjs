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
for(const n of [8,16,24,32,40]){
 const {m,f}=world(3)
 const known=[f.stateDigest()]
 for(let i=1;i<=n;i++){f.stepExact(1);known.push(f.stateDigest())}
 const bytes=m.ss_visit_bytes()
 const id=f.pinFuture()
 A.ok(id>0)
 A.ok(m.ss_visit_at(n-1))
 A.ok(f.openFuture(id))
 const hot=!!m.ss_visit_at(n-1)
 const b=m.ss_visit_bytes()
 f.stepExact(-1)
 A.equal(f.stateDigest(),known[n-1])
 f.stepExact(1)
 A.equal(f.stateDigest(),known[n])
 A.equal(m.ss_visit_bytes(),b)
 // Now enter from the preceding date. The old ticket remains
 // available but the later suffix is discarded at the branch cut.
 f.stepExact(-1)
 A.ok(f.openFuture(id))
 A.equal(f.stateDigest(),known[n])
 A.ok(m.ss_visit_at(n))
 A.ok(m.ss_visit_at(n-1))
 f.stepExact(-1)
 A.equal(f.stateDigest(),known[n-1])
 console.log({n,hot,positive,rebuilds,bytes,b})
 A.ok(hot)
 A.equal(positive,0)
 A.equal(rebuilds,0)
}
