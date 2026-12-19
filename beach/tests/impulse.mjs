// Round trip across a visitor splash in the signed sea.
// A splash admitted inside the signed core must leave by the same door.
// One step before its date the sea equals the sea that never met it. At
// its date, and after any excursion, the sea equals the first splashed sea.
// No table of dents exists to make that true.
import {strict as A} from 'node:assert'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {gunzipSync} from 'node:zlib'
const v=new WebAssembly.Instance(new WebAssembly.Module(
  readFileSync('public/space/softspace_beach.wasm'))).exports
const n=512*256
const hash=data=>createHash('sha256').update(data).digest('hex')
const fp=[[-2.6,-3.2,.32,.14],[-1.9,-2.5,.32,.14],[-1.2,-1.9,.34,.13]]
const rp=[[1.5,3.8,1.8,.14],[4.2,7.5,2.4,.11]]
function set(t){
 v.ss_beach_set_world_scalars(t/120,1.05,.42,.12,4.8,0,0,2.35,fp.length,rp.length,t)
 fp.forEach((f,i)=>v.ss_beach_set_footprint(i,...f));rp.forEach((f,i)=>v.ss_beach_set_ripple(i,...f))
}
function go(t){
 set(t);v.ss_beach_lat_update()
 A.equal(v.ss_beach_lat_clock(),t)
 A.equal(v.ss_beach_lat_in_reversible_core(),1)
}
const words=(p,len=n)=>new Int32Array(v.memory.buffer,p,len)
function sea(){
 const w=words(v.ss_beach_lat_w_ptr())
 let volume=0n
 for(let i=0;i<n;i++)volume+=BigInt(w[i])
 const bytes=p=>new Uint8Array(v.memory.buffer,p,n*4)
 return {w:hash(bytes(v.ss_beach_lat_w_ptr())),fx:hash(bytes(v.ss_beach_lat_fx_ptr())),
   fz:hash(bytes(v.ss_beach_lat_fz_ptr())),b:hash(bytes(v.ss_beach_lat_b_ptr())),volume}
}
function same(a,b,label){
 for(const k of ['w','fx','fz','b'])A.equal(a[k],b[k],'state_mismatch '+k+' '+label)
 A.equal(a.volume,b.volume,'volume '+label)
}
v.ss_beach_planes();v.ss_beach_default_world();v.ss_beach_set_seed(7,0)
set(630)
const arrival=gunzipSync(readFileSync('public/space/arrival.tide'))
new Uint8Array(v.memory.buffer,v.ss_arrival_ptr(),arrival.length).set(arrival)
A.equal(v.ss_arrival_open(),1)

// The sea that never meets the splash.
go(599);const quiet599=sea()
go(600);const quiet600=sea()
go(599);same(sea(),quiet599,'quiet 599 again')
go(600);same(sea(),quiet600,'quiet 600 again')

// Admit one splash at 600, seaward, at the place of an existing default ripple.
const before=v.ss_beach_lat_n_inj()
rp.push([1.5,7.5,600/120,.23])
go(600)
A.equal(v.ss_beach_lat_n_inj(),before+1,'the splash was not admitted, move it into 5 cm of still water')
const wet600=sea()
A.notEqual(wet600.w,quiet600.w)
A.equal(wet600.volume,quiet600.volume,'a splash moves water, it makes none')
A.equal(wet600.fx,quiet600.fx);A.equal(wet600.fz,quiet600.fz)

// One step before its date the splash is gone without a trace.
go(599);same(sea(),quiet599,'599 after the splash')
go(600);same(sea(),wet600,'600 after one crossing')

// Any distance, either sign, any number of crossings.
let crossings=2
for(const t of [560,-64,-1,598,0]){
 go(t);go(600);same(sea(),wet600,'600 after '+t);crossings+=2
}
go(599);same(sea(),quiet599,'599 at the end');crossings++
A.equal(v.ss_beach_lat_n_inj(),before+1)
console.log({crossings,quiet:quiet600.w.slice(0,12),splashed:wet600.w.slice(0,12),
  volume:String(wet600.volume),slab:v.ss_beach_working_slab_bytes()>>>0})

// Overlapping hits are ordered. A clamped second crater samples water
// moved by the first one. Reversing the order on return is essential.
go(600)
same(sea(),wet600,'first impact before overlap')
rp.push([1.58,7.48,600/120,.61],[1.62,7.54,600/120,.43])
go(600)
const overlap=sea()
A.equal(v.ss_beach_lat_n_inj(),before+3)
A.notEqual(overlap.w,wet600.w)
A.equal(overlap.volume,quiet600.volume)
for(const t of [599,593,525,0]){
 go(t)
 go(599);same(sea(),quiet599,'overlap before '+t)
 go(600);same(sea(),overlap,'overlap restored '+t)
}
console.log('Three overlapping splashes, four exact returns',overlap.w,overlap.volume)
