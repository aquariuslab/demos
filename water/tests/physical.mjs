import {readFileSync} from 'node:fs'
import {strict as assert} from 'node:assert'
const inst=name=>new WebAssembly.Instance(new WebAssembly.Module(readFileSync(name)),{}).exports
const dir=process.argv[2]+'/'
const a=inst(dir+'compare.wasm'),b=inst(dir+'softspace_rods.wasm'),live=inst('public/space/softspace_vessel12.wasm')
const port=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12),...Array.from({length:2048},(_,i)=>BigInt(m.ss_rod_channel(i)))]
const now=()=>performance.now()
for(const [n,sheets,tick] of [[96n,1,0n],[96n,4,1n],[96n,8,47n],[96n,2,0n],[98n,3,48n],[98304n,1,2026n],[96n,1000,47n]]){
 assert.equal(a.configure(n,sheets),1)
 a.span_cost(tick,128)
 const times=[]
 for(let r=0;r<4;r++){
  const u=now();a.span_cost(tick,256);times.push((now()-u)/256)
 }
 const t=now(),contacts=a.expanded(tick),elapsed=now()-t
 assert.equal(contacts,n*BigInt(sheets)*2048n)
 a.contract(tick);assert.equal(a.equal(),0)
 const q=port(a);a.contract(tick+13n);a.contract(tick);assert.deepEqual(port(a),q)
 const worst=Math.max(...times)
 console.log(JSON.stringify({n:String(n),sheets,tick:String(tick),contacts:String(contacts),referenceMs:elapsed,fastMs:times,ratioToSlowest:elapsed/worst,words:q.length}))
}
for(const m of [live,b]){
 m.ss_rod_scale(3)
 const n=m.ss_rod_sites()
 assert.equal(m.ss_mark_flip(2047,999999,n-2n,37),1)
 assert.equal(m.ss_mark_flip(2047,999999,n-4n,19),1)
}
for(const tick of [1n,2n,18n,19n,488281249999999n,1n]){
 b.ss_rod_restore(tick);live.ss_rod_restore(tick);assert.deepEqual(port(b),port(live))
 for(let i=0;i<8192;i++){
   assert.equal(b.ss_rod_parcel_exact(i),live.ss_rod_parcel_exact(i))
   assert.equal(b.ss_rod_lever_exact(i),live.ss_rod_lever_exact(i))
 }
 console.log('full',String(tick),'sector 12',Number(port(b)[11]),'memory',b.memory.buffer.byteLength)
}
