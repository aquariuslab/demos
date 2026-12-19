import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'native/fluid.wasm'))
const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true}),buf=memory.buffer
const hash=x=>createHash('sha256').update(x).digest('hex')
const parent=new Uint8Array(buf,0,28*65536)
for(let i=0;i<parent.length;i++)parent[i]=(13*i+119)&255
const e=new WebAssembly.Instance(mod,{env:{memory}}).exports
A.equal(e.fluid_init(),1)
const live=e.fluid_state&&new Uint8Array(buf,e.fluid_state(),e.fluid_state_bytes())
const initial=live&&hash(live)
let t=performance.now()
for(const tick of [7,12,25,60,120,240,335,365,480,600,1200]){
 if(tick>Number(process.argv[3]||365))break
 A.equal(e.fluid_seek(tick),1)
 let max=0,mean=0,high=0,sum=0,k=0,wet=0,xsum=0
 const n=e.fluid_count(),p=new Float32Array(buf,e.fluid_xyz(),3*n)
 for(let i=0;i<n;i++){let y=p[i*3+1];max=Math.max(y,max);mean+=y;high+=y>.5;wet+=y<.12;xsum+=p[i*3]}
 console.log(tick,n,(mean/n).toFixed(4),Math.round(e.fluid_energy()*10)/10,high,wet,(performance.now()-t).toFixed(1),(xsum/n).toFixed(3))
 t=performance.now()
}
if(live&&process.argv[4]){
 A.equal(e.fluid_seek(0),1)
 A.equal(hash(live),initial)
 console.log('inverted',e.fluid_bytes(),live.length)
}
