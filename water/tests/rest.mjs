import { readFileSync } from 'node:fs'
import { strict as assert } from 'node:assert'

const program=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const machine=()=>{
  const x=new WebAssembly.Instance(program).exports
  x.ss_v12_init()
  return x
}
const observed=machine(), expanded=machine()
const lens=e=>new Float64Array(e.memory.buffer,e.ss_v12_read(),41).slice()
assert.equal(observed.ss_v12_sample(32),1)
assert.equal(expanded.ss_v12_due(32),1)
assert.equal(expanded.ss_v12_advance(),1)
for(const now of [33,48,49,835,1995,9028,62850]){
  let count=0
  while(expanded.ss_v12_due(now)){expanded.ss_v12_advance();count++}
  assert.equal(observed.ss_v12_sample(now),count)
  assert.deepEqual(lens(observed),lens(expanded))
  assert.equal(observed.ss_v12_due(now),0)
}
observed.ss_v12_hold(62850,1)
assert.equal(observed.ss_v12_sample(7200000),0)
observed.ss_v12_hold(7200000,0)
assert.equal(observed.ss_v12_due(7200000),0)
assert.equal(observed.ss_v12_due(7200017),1)

// Compare every channel against the separate span formula. Exercise the
// wrap, localized edits and both half-layer parities at all four scales.
let checked=0
for(const tier of [0,1,2,3]){
  observed.ss_rod_scale(tier)
  const n=observed.ss_rod_sites(), end=observed.ss_rod_sheets()
  for(const tick of [0n,1n,n/2n-1n,n/2n,157157157157n]){
    for(let i=0;i<2048;i+=71)observed.ss_rod_edit(i,(2n*tick+BigInt(i))%n,i%85-40)
    observed.ss_wsim_begin(tick)
    const moments=Array(12).fill(0n)
    for(let i=0;i<2048;i++){
      let drive=0n
      for(let c=0;c<12;c++){
        const lo=n*BigInt(c)/24n,hi=n*BigInt(c+1)/24n
        const part=k=>observed.ss_sheet_excess(i,n,k,lo,hi,end)
        const m=part(2n*tick)+part(2n*tick+1n)
        moments[c]+=m
        drive+=((c+i)&1)?m:-m
      }
      assert.equal(observed.ss_rod_channel(i),Number(drive))
      checked++
    }
    assert.deepEqual([...new BigInt64Array(observed.memory.buffer,observed.ss_rod_receipts_ptr(),12)],moments)
  }
}
console.log('Clock endpoints, suspension and',checked,'lane drives match explicit evaluation')
