// Compare contacts and interleaved poured and free motion across the same trajectory.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'public/space/softspace_vessel12.wasm'))
const source=readFileSync(process.argv[3]||'src/engine/fluidKernel.ts','utf8')
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(transpile(source,{module:ModuleKind.ESNext,target:ScriptTarget.ES2022})).toString('base64'))
const f=new FluidKernel(),m=new WebAssembly.Instance(mod).exports
let restores=0,rebuilds=0,positive=0,childJS=0,inverses=0,assisted=0,saves=0,recording=true
const ex={...m}
for(const k of ['ss_visit_restore','ss_visit_enter','ss_path_invert','ss_visit_advance','ss_visit_rebuild','ss_v12_water'])if(m[k])ex[k]=(...a)=>{
 const n=m[k](...a)
 if(k==='ss_visit_restore')restores++
 if(k==='ss_visit_enter')rebuilds++
 if(k==='ss_path_invert'&&n===1)inverses++
 if(k==='ss_path_invert'&&n===2)assisted++
 if(k==='ss_visit_advance')saves++
 if(!recording&&(k==='ss_visit_rebuild'||k==='ss_v12_water'))positive++
 return n
}
const forward=FluidKernel.prototype.stepForward
FluidKernel.prototype.stepForward=function(...a){if(this.rebuilding)childJS++;return forward.apply(this,a)}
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

const N=10n**24n,known=[read()]
const put=()=>known.push(read())
for(let i=0;i<48;i++){
 const id=N-2n-2n*BigInt(i)
 if(i===9||i===33){
   f.triggerPourImpulse(1.27);f.stepExact(1);put()
   f.stepExact(1);put()
 }
 A.ok(f.setContact(id,1+i%53))
 f.markTouch(.3,.5,id,0,1+i%53)
 put()
}
recording=false
const n=known.length-1,bytes=m.ss_visit_bytes(),parent=m.memory.buffer
const resident=known.map((_,i)=>i).filter(i=>m.ss_visit_at(i))
const seek=t=>{f.stepExact(t-f.simStep);A.deepEqual(read(),known[t])}
for(let i=n-1;i>=0;i--)seek(i)
for(let i=1;i<=n;i++)seek(i)
for(const t of [1,46,38,31,11,48,0,7,52])seek(t)
console.log({n,restores,rebuilds,positive,inverses,assisted,saves,resident,bytes,head:known[n].body})
if(!process.argv[2]){
 A.deepEqual(resident,[0,10,11,36,37])
 A.equal(saves,4); A.equal(inverses+assisted,2*n+9)
 // Perturb distinct live and comparison words. An endpoint copy or
 // a live-to-base sync would erase one of these two independent changes.
 const flip=()=>{for(let i=0;i<f.count;i+=41){
   f.current[i]^=1; f.previous[4*f.count+i]^=2
 }}
 flip()
 const touched=read()
 A.notEqual(touched.body,known[n].body)
 for(const t of [36,5,10,44,9,11,35,37,n]){
   f.stepExact(t-f.simStep)
   flip();A.deepEqual(read(),known[t]);flip()
 }
 A.deepEqual(read(),touched);flip()
 A.equal(restores+rebuilds+positive+childJS,0)
 A.equal(m.ss_visit_bytes(),bytes)
 A.equal(m.memory.buffer,parent)
 // A missing physical operand must leave both banks untouched.
 // Check the ordinary cold path independently, after the live test.
 m.ss_visit_cut(-1)
 A.equal(m.ss_path_invert(n,8),0); A.deepEqual(read(),known[n])
 seek(8);seek(n)
 console.log({eviction:{restores,rebuilds,positive},mutated:2*Math.ceil(f.count/41)})
}
