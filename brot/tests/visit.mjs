import {readFileSync} from 'node:fs'
import assert from 'node:assert/strict'
// The sequential oracle is deliberately independent of the first-return law.
// Recreate the full fixture with node tests/phase_reference.mjs.
const shots=JSON.parse(readFileSync('tests/phase_reference.json','utf8'))
const wasm=readFileSync('public/space/softspace_brot.wasm')
const mod=new WebAssembly.Module(wasm)
assert.equal(WebAssembly.Module.imports(mod).length,0)
const ex=new WebAssembly.Instance(mod).exports
const capacity=1024, v=ex.ss_brot_visit_ptr(capacity*4), r=ex.ss_v12_registers()
assert.ok(v&&r)
const fields=()=>new Uint32Array(ex.memory.buffer,r,68)
const state=()=>fields().slice()
const size=()=>4*(new Uint32Array(ex.memory.buffer,v,1)[0]-12)
const pin=()=>ex.br_visit_pin(v,r,capacity)
const open=(id,expect)=>{
  assert.equal(ex.br_visit_open(v,r,id,capacity),1)
  assert.deepEqual(fields(),expect)
}
const walk=(dir,n)=>assert.ok(ex.br_visit_walk(v,r,dir,n)>=0)
for(let j=0;j<64;j++)fields()[j]=Math.imul(j+1,0x9e3779b9)
ex.br_visit_init(v,r)
const first=state()
let at=0
for(const {n,phase} of shots){
  assert.equal(ex.br_visit_phase(v,r,n-at,capacity),1)
  const value=new DataView(ex.memory.buffer,r+256,8).getFloat64(0,true)
  assert.equal(value,phase)
  assert.deepEqual([...fields().slice(66)],[n,n])
  assert.equal(size(),44)
  at=n
}
const last=state(),tip=pin()
walk(-1,at);assert.deepEqual(fields(),first)
walk(1,4096)
const middle=state(),mid=pin(),bytes=size()
assert.ok(tip&&mid&&tip!==mid)
for(let i=0;i<10000;i++)assert.equal(pin(),mid)
assert.equal(size(),bytes)
const next=new Uint32Array(ex.memory.buffer,r+272,68)
next.set(middle);next[7]^=0x80000001;next[67]++
const fork=next.slice()
assert.equal(ex.br_visit_commit(v,r,capacity),1)
const other=pin()
assert.ok(other&&other!==mid&&other!==tip)
ex.memory.grow(1)
open(tip,last);open(mid,middle);open(other,fork)
walk(-1,1);assert.deepEqual(fields(),middle)
walk(-1,4096);assert.deepEqual(fields(),first)
open(tip,last)
assert.equal(ex.br_visit_open(v,r,0,capacity),0)
assert.deepEqual(fields(),last)
console.log('All 68 words restored through',at,'phase updates, a split, 10000 repeat pins and memory growth')

// Compare the limb implementation to unbounded integer arithmetic and a
// binary search over the exact returns established in phase_partition.py.
const period=6721320675958761
const D=28147497671066n,R=9215836590949n,inv=1404212428951n
assert.equal(R*inv%D,1n)
function reference(seed,steps){
  let phase=seed
  while(steps){
    phase+=.025;steps--
    if(phase>=2*Math.PI){phase-=2*Math.PI;break}
  }
  if(!steps)return phase
  const x=BigInt(phase*2**50),firstZero=x*inv%D
  function elapsed(k){
    const zeros=k>firstZero?1n+(k-firstZero-1n)/(D-inv):0n
    const drop=R*k+zeros-x
    const wraps=(drop+D-1n)/D
    return [251n*k+wraps,wraps*D-drop]
  }
  let lo=0n,hi=BigInt(steps)/251n+1n
  while(hi-lo>1n){
    const mid=(lo+hi)/2n
    if(elapsed(mid)[0]<=steps)lo=mid
    else hi=mid
  }
  const [time,y]=elapsed(lo)
  let remaining=steps-Number(time)
  assert.ok(remaining>=0&&remaining<252)
  phase=Number(y)/2**50
  while(remaining--)phase=(phase+.025)%(2*Math.PI)
  return phase
}
assert.equal(reference(0,period),0)
const high=()=>new Int32Array(ex.memory.buffer,v,12)[11]
const absolute=()=>high()*2**32+fields()[67]
const phase=new DataView(ex.memory.buffer,r+256,8)
const limit=Number.MAX_SAFE_INTEGER
let cases=0
for(const seed of [0,.025,Math.PI,6.28]){
  fields().set(first)
  phase.setFloat64(0,seed,true)
  ex.br_visit_init(v,r)
  const marks=[0,1,250,251,252,2**31-1,2**31,2**32-1,2**32,2**32+1,
    4e15,period-1,period,period+1,8e15,limit-2,limit-1,limit]
  const check=t=>{
    assert.equal(absolute(),t)
    assert.equal(phase.getFloat64(0,true),reference(seed,t))
    cases++
  }
  let pos=0
  for(const t of marks.slice(1)){
    assert.equal(ex.br_visit_phase(v,r,t-pos,capacity),1)
    pos=t;check(pos)
  }
  assert.equal(size(),44)
  const far=state(),future=pin()
  assert.equal(size(),68)
  for(const n of [1,Infinity,NaN,0.5,-1]){
    assert.equal(ex.br_visit_phase(v,r,n,capacity),0)
    assert.equal(ex.br_visit_span(v,r,n),0)
  }
  check(pos)
  for(const t of [...marks].reverse().slice(1)){
    walk(-1,pos-t);pos=t;check(t)
  }
  walk(1,2**32);check(2**32)
  const before=state(),here=pin()
  const dst=new Uint32Array(ex.memory.buffer,r+272,68)
  dst.set(before);dst[2]^=0xf0f0;dst[67]++
  assert.equal(ex.br_visit_commit(v,r,capacity),1)
  const altered=state(),branch=pin()
  open(future,far);check(limit)
  open(here,before);check(2**32)
  open(branch,altered);assert.equal(absolute(),2**32+1)
  walk(-1,1);assert.deepEqual(fields(),before);check(2**32)
}
console.log(cases,'signed clock and phase checks, rollover, branch and reopen through',limit)
