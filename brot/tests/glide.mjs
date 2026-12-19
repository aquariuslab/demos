// One off-axis held gesture. Every accepted date is observed in both
// directions. The witness array here belongs only to this test.
import {readFileSync} from 'node:fs'
import A from 'node:assert/strict'
const module=new WebAssembly.Module(readFileSync('public/space/softspace_brot.wasm'))
const e=new WebAssembly.Instance(module).exports
const capacity=1024,visit=e.ss_brot_visit_ptr(capacity*4),r=e.ss_v12_registers()
const words=new Uint32Array(e.memory.buffer,r,68*2)
const meta=new Uint32Array(e.memory.buffer,visit,12)
const snapshot=()=>words.slice(0,68)
const Q=1n<<736n
const x=.25,y=-.125,drive=6
function write(i,n){
 words[i]=Number(n<0n);if(n<0n)n=-n
 for(let j=24;j>=1;j--){words[i+j]=Number(n&0xffffffffn);n>>=32n}
 A.equal(n,0n)
}
function read(i){
 let n=0n
 for(let j=1;j<=24;j++)n=n<<32n|BigInt(words[i+j])
 return words[i]?-n:n
}
words.fill(0)
words[52]=512
e.br_visit_init(visit,r)
write(68,Q/4n);write(93,-Q/8n)
const anchor=words.slice(68,118)
A.equal(e.br_hold_anchor(visit),0)
const rows=[snapshot()]
let t=0,z=0,speed=0,extent=0,ulps=0
for(let k=1;k<=1800;k++){
 t+=1/60
 speed+=(drive*(t<.75?t/.75:1)-speed)*.18
 z+=speed/60
 const log=-z*Math.LOG2E*Math.LN10,exp=Math.floor(log),frac=log-exp
 const mant=e.br_visit_fraction(frac)
 ulps+=+(mant!==Math.pow(2,frac))
 A.ok(Math.abs(mant-Math.pow(2,frac))<=Number.EPSILON)
 A.equal(e.br_visit_steer(visit,r,capacity,t,speed,drive,x,y,0,z,mant,exp,0),1,'refused '+k)
 if(k===1)extent=meta[0]
 A.equal(meta[0],extent,'extra word at '+k)
 A.equal(meta[6],1)
 A.deepEqual(new Uint32Array(e.memory.buffer,e.br_hold_anchor(visit),50),anchor)
 const tick=BigInt(mant*2**52)<<BigInt(736-52+exp)
 A.equal(read(0),Q/4n-tick/4n)
 A.equal(read(25),-Q/8n+tick/8n)
 rows.push(snapshot())
}
A.ok(z>155)
for(let j=rows.length-2;j>=0;j--){
 e.br_visit_cross(visit,r,-1)
 A.deepEqual(snapshot(),rows[j],'inverse '+j)
}
for(let j=1;j<rows.length;j++){
 e.br_visit_cross(visit,r,1)
 A.deepEqual(snapshot(),rows[j],'forward '+j)
}
A.equal(meta[0],extent)
// A lift at fractional time writes a single camera edge. Its predecessor
// still owns the exact eye and reading it must not grow the visit.
words.set(snapshot(),68)
words[92]^=1; words[68+67]++
A.ok(e.br_visit_commit(visit,r,capacity)>0)
const used=meta[0]
A.deepEqual(new Uint32Array(e.memory.buffer,e.br_hold_anchor(visit),50),anchor)
A.equal(meta[0],used)
A.ok(e.br_visit_cross(visit,r,-1))
A.deepEqual(snapshot(),rows.at(-1))
console.log({dates:rows.length-1,depth:z,gestureBytes:4*(extent-12),extraWords:0,differentBrowserRounding:ulps})
