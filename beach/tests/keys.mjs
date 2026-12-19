import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {gunzipSync} from 'node:zlib'
const arrival=gunzipSync(readFileSync("public/space/arrival.tide"))
const wasm=readFileSync("public/space/softspace_beach.wasm")
const {instance:{exports:m}}=await WebAssembly.instantiate(wasm)
m.ss_beach_planes()
m.ss_beach_default_world()
m.ss_beach_set_world_scalars(5.25,1.05,.42,.12,4.8,0,0,2.35,3,2,630)
new Uint8Array(m.memory.buffer,m.ss_arrival_ptr(),arrival.length).set(arrival)
assert.equal(m.ss_arrival_open(),1)
const n=512*256
const names=['w','fx','fz','s','foam','wet','vor']
const fields=()=>names.map(name=>new (name==='s'?Uint16Array:Uint32Array)(m.memory.buffer,m['ss_beach_lat_'+name+'_ptr'](),n))
let seed=1
function next(){seed=(Math.imul(1664525,seed)+1013904223)>>>0;return seed}
for(const mode of ['original','extremes','one','two','three','full','wrap']){
 const before=fields()
 if(mode!=='original')for(const field of before){
   const mask={extremes:0,one:127,two:32767,three:8388607,full:0xffffffff,wrap:3}[mode]
   let word=0x80000000
   for(let i=0;i<n;i++){
     if(mode==='extremes')word=i%2?0x80008000:0
     else if(mode==='wrap')word=(i&1)?0:0xffffffff
     else word=(word+(next()&mask))>>>0
     field[i]=word
   }
 }
 const expected=before.map(x=>x.slice())
 m.ss_beach_lat_save_keyframe_now()
 const size=m.ss_coast_key_bytes(1)
 if(mode==='original')assert.ok(size>0 && size<26*n)
 if(mode==='full')assert.equal(size,26*n)
 for(const field of fields())field.fill(0)
 assert.equal(m.ss_beach_lat_restore_keyframe(630),1)
 for(const [j,f] of fields().entries())assert.deepEqual(f,expected[j],mode+' '+names[j])
 console.log('exact',mode,'all seven fields',size)
}
