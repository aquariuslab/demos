// All supported block encodings restore exactly the same seven fields.
// Use the unshared instance first. The region test covers the three-band owner.
import {strict as A} from 'node:assert'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {gunzipSync,gzipSync,constants} from 'node:zlib'
const file=readFileSync('public/space/arrival.tide')
const raw=gunzipSync(file)
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_beach.wasm'))
const e=new WebAssembly.Instance(mod).exports
const wire=e.ss_beach_lat_w_ptr(),cap=e.ss_arrival_capacity()
const target=e.ss_arrival_ptr(),count=e.ss_arrival_size()
const digest=()=>createHash('sha256').update(new Uint8Array(e.memory.buffer,target,count)).digest('hex')
const feed=x=>{
 A.ok(x.length<=cap)
 new Uint8Array(e.memory.buffer,wire,x.length).set(x)
 return e.ss_arrival_from_bank(wire,x.length)
}
const start=e.memory.buffer
for(const f of [file,gzipSync(raw,{strategy:constants.Z_FIXED}),gzipSync(raw,{level:1}),gzipSync(raw,{level:6})]){
 A.equal(feed(f),1)
 A.equal(digest(),'8f1180ea49a05729100267a98c72d6bed1ade7a21010ae4296d3e1eb1680d848')
}
for(const n of [0,1,8,9,10,11,16,19,100,50000,file.length-1])A.equal(feed(file.subarray(0,n)),0)
for(const n of [0,2,3,10,78,712991,file.length-8,file.length-2]){
 const x=Buffer.from(file);x[n]^=1
 A.equal(feed(x),0)
}
A.equal(e.ss_arrival_from_bank(wire,cap+1),0)
A.equal(e.memory.buffer,start)
A.equal(feed(file),1)
console.log('Four encoded arrivals, 20 invalid inputs, one exact 3408728-byte state without memory growth')
