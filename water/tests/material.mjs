// Cross the exact contacts in their signed order even after every
// corresponding observation has left the resident evaluation arrays.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'public/space/softspace_vessel12.wasm'))
const source=readFileSync(process.argv[3]||'src/engine/fluidKernel.ts','utf8')
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(transpile(source,{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})).toString('base64'))
const f=new FluidKernel(),m=new WebAssembly.Instance(mod).exports
let restores=0,rebuilds=0,positive=0,inverses=0
const ex={...m}
for(const k of ['ss_visit_restore','ss_visit_enter','ss_path_invert'])if(m[k])ex[k]=(...a)=>{
 const n=m[k](...a)
 if(k==='ss_visit_restore')restores++
 if(k==='ss_visit_enter')rebuilds++
 if(k==='ss_path_invert'&&n)inverses++
 return n
}
const forward=FluidKernel.prototype.stepForward
FluidKernel.prototype.stepForward=function(...a){if(this.rebuilding)positive++;return forward.apply(this,a)}
m.ss_v12_init()
f.setVolumeScale(1.54,3)
f.initContainedWater('tumbler')
f.bindMachine(ex,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
const hash=(...views)=>{const h=createHash('sha256');for(const a of views)h.update(a);return h.digest('hex')}
function read(){
 return {
   step:f.simStep,epoch:f.latEpoch,head:m.ss_rod_head(),last:f.lastMark(),shape:{...f.profile},
   body:hash(f.current,f.previous),sheet:hash(f.latField,f.latMom),
   drive:hash(new Uint8Array(m.memory.buffer,m.ss_rod_receipts_ptr(),96)),
   marks:hash(new Uint8Array(m.memory.buffer,m.ss_mark_ptr(),16*m.ss_mark_count()))
 }
}
const n=96,N=10n**24n,known=[read()]
for(let i=0;i<n;i++){
 const id=N-2n-2n*BigInt(i)
 A.ok(f.setContact(id,1+i%53))
 f.markTouch(.3,.5,id,0,1+i%53)
 known.push(read())
}
const bytes=m.ss_visit_bytes()
const missing=Array.from({length:n+1},(_,i)=>i).filter(t=>!m.ss_visit_at(t)).length
const seek=t=>{f.stepExact(t-f.simStep);A.deepEqual(read(),known[t])}
const start=performance.now()
for(let i=n-1;i>=0;i--)seek(i)
for(let i=1;i<=n;i++)seek(i)
const walk=performance.now()-start
m.ss_visit_cut(-1)
for(const t of [1,89,63,11,48,0,7,93,96])seek(t)
if(!process.argv[2])A.equal(m.ss_visit_bytes(),bytes)
console.log({missing,walk,restores,rebuilds,positive,inverses,bytes,after:m.ss_visit_bytes(),head:known[n].body})
if(!process.argv[2]){
 A.equal(restores+rebuilds+positive,0)
 A.equal(inverses,n*2+9)
}
