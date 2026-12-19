// An ordinary standalone solver retains 20 packed keys. A three-band site
// shares its arena with the reader. Compare all live fields after seeking
// unsaved coordinates and editing the bed across an old shoreline.
import fs from 'node:fs'
import {createHash} from 'node:crypto'
import {gunzipSync} from 'node:zlib'
import {strict as A} from 'node:assert'
import {openCoast} from '../src/engine/shoreLink.js'
const program=suffix=>new WebAssembly.Module(fs.readFileSync('public/space/softspace_beach'+suffix+'.wasm'))
const ordinary=new WebAssembly.Instance(program('')).exports
const mod=program('_shared'),arena=new WebAssembly.Memory({initial:768,maximum:4096,shared:true})
const site=new Uint8Array(arena.buffer,0,28*65536)
const parent=process.argv.includes("--parent")
// Simulate a visit after both stacks and archives held unrelated data.
new Uint8Array(arena.buffer).fill(0xbd)
const {exports:q}=await openCoast(mod,arena,-1),{exports:m}=await openCoast(mod,arena,0)
q.ss_beach_planes()
const pixels=q.ss_v12_rgba_ptr(),empty=q.ss_beach_lat_w_ptr(),rec=q.ss_beach_rec_ptr()
const keep=new Uint8Array(arena.buffer,rec,q.ss_beach_rec_bytes()),next=new Uint8Array(arena.buffer,q.ss_beach_alternate(),keep.length)
keep.fill(0x19);next.fill(0xca)
A.equal(m.ss_coast_bind_keys(rec,rec,pixels),0)
A.equal(m.ss_coast_bind_keys(empty,rec,empty),0)
A.equal(m.ss_coast_bind_keys(empty,rec,pixels),1)
const packed=fs.readFileSync('public/space/arrival.tide'),arrival=gunzipSync(packed)
function apply(v,t,x){
 v.ss_beach_set_world_scalars(t/120,1.05,.42,.12,4.8,0,0,2.35,x?4:3,2,t)
 for(const [j,f] of [[-2.6,-3.2,.32,.14],[-1.9,-2.5,.32,.14],[-1.2,-1.9,.34,.13]].entries())
   v.ss_beach_set_footprint(j,...f)
 if(x)v.ss_beach_set_footprint(3,x,-3.55,.32,.14)
 v.ss_beach_set_ripple(0,1.5,3.8,1.8,.14);v.ss_beach_set_ripple(1,4.2,7.5,2.4,.11)
}
function reset(v){
 v.ss_beach_planes();v.ss_beach_default_world();v.ss_beach_set_seed(7,0)
 apply(v,630,0)
 const dest=v.ss_arrival_ptr()
 if(v===m){
  const bank=parent ? 65536 : empty
  const dest=new Uint8Array(arena.buffer,bank,packed.length)
  dest.set(packed)
  A.equal(v.ss_arrival_from_bank(bank+4,packed.length),0)
  A.equal(v.ss_arrival_from_bank(bank,packed.length-1),0)
  dest[packed.length-8]^=1
  A.equal(v.ss_arrival_from_bank(bank,packed.length),0)
  dest.set(packed)
  A.equal(v.ss_arrival_from_bank(bank,packed.length),1)
 }else new Uint8Array(v.memory.buffer,dest,arrival.length).set(arrival)
 A.equal(v.ss_arrival_open(),1)
 if(v===m)A.equal(v.ss_arrival_from_bank(parent?65536:empty,packed.length),0)
 const decoded=new Uint8Array(v.memory.buffer,dest,v.ss_arrival_size())
 A.equal(createHash('sha256').update(decoded).digest('hex'),'8f1180ea49a05729100267a98c72d6bed1ade7a21010ae4296d3e1eb1680d848')
}
for(const v of [ordinary,m])reset(v)
const fields=['w','fx','fz','s','foam','wet','vor','b','tx','tz']
const bytes=(v,key)=>new Uint8Array(v.memory.buffer,v['ss_beach_lat_'+key+'_ptr'](),512*256*(key==='s'?2:4))
const start=arena.buffer
const sources=new Uint8Array(site.length).fill(0xbd)
if(parent)sources.set(packed,65536)
let count=0
function check(t){
 A.equal(m.ss_beach_lat_clock(),t)
 A.equal(arena.buffer,start)
 A.equal(Buffer.compare(site,sources),0,'all source bytes intact')
 for(const key of fields){
    A.equal(Buffer.compare(bytes(m,key),bytes(ordinary,key)),0,key+' at '+t)
    count++
 }
 const keep=v=>new Uint8Array(v.memory.buffer,v.ss_beach_fp_keep_ptr(),64)
 A.equal(Buffer.compare(keep(m),keep(ordinary)),0)
}
function run(t,x){
 for(const v of [ordinary,m]){apply(v,t,x);v.ss_beach_lat_update()}
 check(t)
}
check(630)
run(637,0)
for(const t of [659,709,862,989,1071,1221,1199,1169,999,861,901,965])run(t,2)
for(const v of [ordinary,m]){
 apply(v,630,0)
 A.equal(v.ss_visit_open(630),1)
}
run(637,0);run(817,-1.6);run(782,-1.6);run(860,-1.6)
A.ok(keep.every(x=>x===0x19)&&next.every(x=>x===0xca))
console.log('identical field comparisons',count,'unchanged published bytes',keep.length*2,'one memory',arena.buffer.byteLength)
