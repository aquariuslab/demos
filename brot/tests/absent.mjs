// Compare the actual issued parent and live Julia edge to all individual
// advances. Compare every child coordinate on the return, including q0/q3.
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_brot.wasm'))
const arrival=350.5,capacity=1024
function visit(){
 const m=new WebAssembly.Instance(mod).exports
 m.ss_v12_init()
 const v=m.ss_brot_visit_ptr(capacity*4),r=m.ss_v12_registers()
 const words=new Uint32Array(m.memory.buffer,r,68)
 const data=new DataView(m.memory.buffer,r,272)
 const edge=new Uint32Array(m.memory.buffer,v,capacity)
 const lens=()=>new Float64Array(m.memory.buffer,m.ss_v12_read(),41)
 words[53]=4;words[66]=0xffffffd7
 m.br_visit_init(v,r)
 assert.equal(m.ss_v12_due(arrival),1)
 function pair(steps,a,b){
  const angle=steps*.006
  return [-.74543+.048*Math.cos(angle)+a*.015,.11301+.048*Math.sin(angle*1.27)+b*.015]
 }
 function live(n){
  const q=lens(),[x,y]=pair((words[66]+n)>>>0,q[5],q[8])
  assert.equal(m.br_visit_julia(v,r,n,capacity,x,y,1),1)
 }
 function walk(dir,n){
  const status=m.br_visit_walk(v,r,dir,n)
  assert.ok(status>=0)
  if(status===3){
   const [x,y]=pair(words[66],data.getFloat64(224,true),data.getFloat64(232,true))
   data.setFloat64(224,x,true);data.setFloat64(232,y,true)
  }
 }
 return {m,words,edge,lens,live,walk,used:()=>edge.subarray(0,edge[0])}
}
const one=visit(),many=visit()
const N=65536,now=arrival+(N-.25)*1000/60
const expected=new Uint32Array((N+1)*68)
expected.set(one.words)
const t0=performance.now()
for(let i=1;i<=N;i++){
 one.m.ss_v12_advance();one.live(1)
 expected.set(one.words,68*i)
}
const t1=performance.now()
assert.equal(many.m.ss_brot_advance_due(now,N),N)
many.live(N)
const t2=performance.now()
assert.deepEqual(many.lens(),one.lens())
assert.deepEqual(many.used(),one.used())
assert.equal(many.m.ss_brot_advance_due(now,N),0)
assert.equal(many.used().length,12+21)
for(let i=N;i>=0;i--){
 const here=expected.subarray(68*i,68*(i+1))
 for(let k=0;k<68;k++)if(many.words[k]!==here[k])assert.fail('word '+k+' at '+i)
 if(i)many.walk(-1,1)
}
many.walk(1,N)
assert.deepEqual(many.words,one.words)
const delay=now+1000
assert.equal(many.m.ss_brot_advance_due(delay,50),50)
assert.equal(many.m.ss_brot_advance_due(delay,40),10)
many.live(10)
assert.equal(many.used().length,12+2*21)
console.log({N,serialMS:t1-t0,intervalMS:t2-t1,checkedWords:expected.length,recordBytes:21*4})
