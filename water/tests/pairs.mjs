import fs from 'node:fs'
import {strict as assert} from 'node:assert'
const mod = new WebAssembly.Module(fs.readFileSync('public/space/softspace_vessel12.wasm'))
const e = new WebAssembly.Instance(mod).exports
assert.equal(e.ss_wsim_vessel_q_ptr(),e.ss_v12_q_ptr())
e.ss_v12_init()
const n=e.ss_wsim_count()
assert.equal(n,8192)
const [x,y,z]=['px','py','pz'].map(k=>new Float32Array(e.memory.buffer,e['ss_wsim_'+k+'_ptr'](),n))
let seed = 90179
function rand(){seed=(Math.imul(1664525,seed)+1013904223)>>>0;return seed/4294967296}
for(const width of [2.3,.84,.32,.052]){
 for(let i=0;i<n;i++){x[i]=(rand()-.5)*width;y[i]=rand()*width+.4;z[i]=(rand()-.5)*width}
 const f=Math.fround,sq=a=>f(f(a)*f(a))
 let pairs=0
 for(let i=0;i<n;i++)for(let j=i+1;j<n;j++){
   const d=f(f(sq(x[i]-x[j])+sq(y[i]-y[j]))+sq(z[i]-z[j]))
   if(d<sq(.105)&&d>f(1e-8))pairs++
 }
 e.ss_wsim_begin(0n)
 const t=performance.now()
 e.ss_wsim_step_sub(.001,1,1,0,.4,.4,1,.08,.028,0,0,0,0,0,0,0,0,1,0)
 const ms=performance.now()-t
 assert.equal(e.ss_wsim_interactions(),pairs)
 console.log({width,pairs,ms})
}
