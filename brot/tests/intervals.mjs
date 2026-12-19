// The same phase below and above a tick. Every observation, including
// at the oscillator seam, must leave the machine and visit unchanged.
import {readFileSync} from 'node:fs'
import A from 'node:assert/strict'
const module=new WebAssembly.Module(readFileSync('public/space/softspace_brot.wasm'))
const full=2**24,capacity=2048
function run(split,seed=0){
 const m=new WebAssembly.Instance(module).exports
 m.ss_v12_init()
 const v=m.ss_brot_visit_ptr(capacity*4),r=m.ss_v12_registers()
 const words=new Uint32Array(m.memory.buffer,r,68)
 const root=new Uint32Array(m.memory.buffer,v,capacity)
 words[53]=4;words[66]=seed
 m.br_visit_init(v,r)
 const lens=()=>new Float64Array(m.memory.buffer,m.ss_v12_read(),41).slice()
 const snap=()=>[lens(),words.slice(),root.slice(0,root[0])]
 const live=()=>{
  A.equal(m.ss_v12_advance(),1)
  const q=lens(),s=((words[66]+1)>>>0)*.006
  A.equal(m.br_visit_julia(v,r,1,capacity,-.74543+.048*Math.cos(s)+q[5]*.015,.11301+.048*Math.sin(s*1.27)+q[8]*.015,1),1)
  return [words[66],q[5],q[8]]
 }
 function view(dir,u){
  const before=snap()
  const p=m.br_visit_view(v,r,dir,u)
  A.deepEqual(snap(),before)
  return p?[...new Float64Array(m.memory.buffer,p,3)]:null
 }
 A.equal(m.ss_v12_due(0),1)
 A.equal(m.ss_brot_advance_due(327268.5/.06,327269),327269)
 A.equal(view(1,full/2),null)
 let q=live()
 A.equal(view(-1,full/2),null)
 A.equal(view(1,full+1),null)
 A.equal(view(0,0),null)
 if(seed===0xfffffffe){
  A.equal(view(1,full/2),null)
  live()
  A.equal(view(-1,full/2),null)
  A.ok(view(1,full/2))
  return
 }
 const frames=[]
 for(let i=0;i<10;i++){
  if(i===5 && split)A.ok(m.br_visit_pin(v,r,capacity))
  A.deepEqual(view(1,0),q)
  const last=view(1,full)
  const samples=[]
  for(let k=0;k<12;k++)samples.push(view(1,Math.round(full*k/12)))
  frames.push(samples)
  q=live()
  A.deepEqual(last,q)
  A.deepEqual(view(-1,full),q)
 }
 const before=lens()
 for(let i=9;i>=0;i--){
  for(let k=0;k<12;k++)A.deepEqual(view(-1,Math.round(full*k/12)),frames[i][k])
  A.ok(m.br_visit_walk(v,r,-1,1)>=0)
 }
 for(let i=0;i<10;i++){
  for(let k=0;k<12;k++)A.deepEqual(view(1,Math.round(full*k/12)),frames[i][k])
  A.ok(m.br_visit_walk(v,r,1,1)>=0)
 }
 A.deepEqual(lens(),before)
 m.ss_v12_advance()
 A.equal(view(1,full/2),null)
 live()
 A.equal(view(-1,full/2),null)
 A.equal(m.br_visit_julia(v,r,1,capacity,-.7,.1,0),1)
 A.equal(view(-1,full/2),null)
 return frames
}
const frames=run(true)
A.deepEqual(frames,run(false))
run(false,0xfffffffe)
for(const k of [5,6]){
 const group=frames.flat().filter((_,i)=>i%k===0)
 A.equal(new Set(group.map(x=>JSON.stringify(x.slice(1)))).size,120/k)
}
console.log('120 native fractional positions read both ways through the period seam, split and continuous. Cuts and theta wrap held.')
