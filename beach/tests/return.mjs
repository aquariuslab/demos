// Compare the live three-band path against an independent, forward-only
// machine. Capture the seven transition inputs and all eight output words.
// Force the inverse to run without hot keys. Retire one returned future.
import {strict as A} from 'node:assert'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {gunzipSync} from 'node:zlib'
import {openCoast} from '../src/engine/shoreLink.js'
const mod=name=>new WebAssembly.Module(readFileSync('public/space/softspace_beach'+name+'.wasm'))
const arena=new WebAssembly.Memory({initial:768,maximum:4096,shared:true})
new Uint8Array(arena.buffer).fill(0xdb)
const shared=mod('_shared')
const [q,m,b,c]=await Promise.all([-1,0,1,2].map(async i=>(await openCoast(shared,arena,i)).exports))
const ref=new WebAssembly.Instance(mod('')).exports
const bank=q.ss_beach_lat_w_ptr(),out=q.ss_beach_rec_ptr(),other=q.ss_beach_alternate()
const n=512*256
const source=new Uint8Array(arena.buffer,0,28*65536)
A.equal(m.ss_coast_bind_keys(bank,out-4,q.ss_v12_rgba_ptr()),0)
A.equal(m.ss_coast_bind_keys(bank,out,q.ss_v12_rgba_ptr()),1)
A.equal(m.ss_beach_write_view(other),1)
const arrival=gunzipSync(readFileSync('public/space/arrival.tide'))
let branch=false
function set(v,t,until=t){
 const fp=[[-2.6,-3.2,.32,.14],[-1.9,-2.5,.32,.14],[-1.2,-1.9,.34,.13]]
 if(t>=637)fp.push([2,-3.55,.32,.14])
 if(branch&&t>=658)fp.push([2.15,-3.51,.36,.09])
 const rp=[[1.5,3.8,1.8,.14],[4.2,7.5,2.4,.11]]
 if(t>=658)rp.push([.31,3.2,658/120,.23],[-.04,3.4,658/120,.17])
 if(t>=659)rp.push([-.1,3.1,659/120,.08])
 v.ss_beach_set_world_scalars(until/120,1.05,.42,.12,4.8,0,0,2.35,fp.length,rp.length,t)
 fp.forEach((f,i)=>v.ss_beach_set_footprint(i,...f));rp.forEach((f,i)=>v.ss_beach_set_ripple(i,...f))
}
for(const v of [m,ref]){
 v.ss_beach_planes();v.ss_beach_default_world();v.ss_beach_set_seed(7,0)
 set(v,630)
 new Uint8Array(v.memory.buffer,v.ss_arrival_ptr(),arrival.length).set(arrival)
 A.equal(v.ss_arrival_open(),1)
}
const inert=new Uint8Array(arena.buffer,out,n*32)
inert.fill(0x71)
const fields=['w','fx','fz','s','foam','wet','vor','b']
const hash=data=>createHash('sha256').update(data).digest('hex')
function snapshot(v){
 const bytes=(p,len)=>new Uint8Array(v.memory.buffer,p,len)
 return Object.fromEntries([...fields.map(k=>[k,hash(bytes(v['ss_beach_lat_'+k+'_ptr'](),n*(k==='s'?2:4)))]),
   ['wash',hash(bytes(v.ss_beach_fp_keep_ptr(),512))],['injections',v.ss_beach_lat_n_inj()],
   ['record',hash(bytes(v===m?other:v.ss_beach_rec_ptr(),n*32))]])
}
const flags=[0,100,176,256]
function rows(count){
 m.ss_shore_start(0)
 m.ss_beach_rows_begin()
 A.equal(m.ss_coast_shift(m.ss_beach_lat_clock()-1),0)
 for(let i=0;i<count;i++){
  m.ss_shore_tick()
  for(let pass=0;pass<3;pass++)for(const j of [2,0,1])
   A.equal([m,b,c][j].ss_v12_coast(pass,flags[j],flags[j+1]),1)
 }
 A.equal(m.ss_beach_rows_end(count),1)
}
function emit(){
 m.ss_beach_lat_inject_due_now(0)
 rows(0)
 m.ss_beach_lat_phase_rec_rows(0,256)
 m.ss_beach_lat_finish_dissip_sync(0,0)
}
let base=new Map(),checks=0,inversions=0
function compare(t){
 A.equal(m.ss_beach_lat_clock(),t)
 for(const [k,x] of Object.entries(snapshot(m))){
   A.equal(x,base.get(t)[k],k+' at '+t)
   checks++
 }
}
function forward(t,original){
 set(m,t-1)
 rows(1)
 set(m,t);emit()
 if(original){
   set(ref,t-1,t);ref.ss_beach_lat_update()
   set(ref,t);ref.ss_beach_lat_update()
   base.set(t,snapshot(ref))
 }
 compare(t)
}
function undo(t){
 const n=m.ss_beach_lat_clock()-t
 set(m,t)
 A.equal(m.ss_coast_shift(t),-n)
 inversions+=n
 emit();compare(t)
}
base.set(630,snapshot(ref));compare(630)
for(let t=631;t<=660;t++){
 forward(t,true)
 if(t%3===2){
  m.ss_beach_invalidate_after(629)
  const min=Math.max(630,t-24)
  A.equal(m.ss_coast_shift(min-1),0)
  undo(t-1);undo(t-2)
  if(t>632)undo(min)
  for(let k=m.ss_beach_lat_clock()+1;k<=t;k++)forward(k,false)
 }
}
const original=base.get(660)
function redo(t){
 const count=t-m.ss_beach_lat_clock()
 A.ok(count>0)
 set(m,t)
 A.equal(m.ss_coast_shift(t),count)
 emit();compare(t)
}
undo(658);redo(660);undo(659);redo(660)
A.equal(m.ss_coast_shift(635),0)
undo(648);undo(636);redo(648);redo(660);undo(658)
m.ss_beach_invalidate_after(658)
A.equal(m.ss_coast_shift(660),0)
branch=true
set(ref,630);A.equal(ref.ss_visit_open(630),1)
for(let t=631;t<=658;t++){set(ref,t-1,t);ref.ss_beach_lat_update();set(ref,t);ref.ss_beach_lat_update()}
set(m,658);emit()
base.set(658,snapshot(ref));compare(658)
for(let t=659;t<=663;t++)forward(t,true)
A.notEqual(base.get(660).w,original.w)
undo(661);forward(662,false);forward(663,false)
// A single barrier can enclose more than three drifts.
set(m,663);rows(7);set(m,670);emit()
for(let t=664;t<=670;t++){
 set(ref,t);ref.ss_beach_lat_update();base.set(t,snapshot(ref))
}
compare(670);undo(668);redo(669);redo(670);undo(668)
A.equal(m.ss_coast_shift(667),0)
A.equal(arena.buffer.byteLength,50331648)
A.ok(inert.every(x=>x===0x71) && source.every(x=>x===0xdb))
m.ss_beach_lat_reset();A.equal(m.ss_coast_shift(667),0)
console.log({checks,inversions,clock:668,bytes:arena.buffer.byteLength,original:original.w,changed:base.get(660).w})
