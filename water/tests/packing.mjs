// Put 16 parcels in each of 512 separated pressure cells. A centre-only
// displacement would cancel all six fluxes at this symmetric compression.
// There is no wall or floor near the parcels. Shorten the step enough to
// distinguish a drift correction from the ordinary velocity impulse.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
function test(s){
  const m=new WebAssembly.Instance(mod).exports
  m.ss_v12_init()
  const n=m.ss_wsim_count(),d=Math.fround(.105)/Math.fround(1.34),cell=2*d
  const xyz=['px','py','pz'].map(key=>new Float32Array(m.memory.buffer,m['ss_wsim_'+key+'_ptr'](),n))
  const v=['vx','vy','vz'].map(key=>new Float32Array(m.memory.buffer,m['ss_wsim_'+key+'_ptr'](),n))
  const centre=(id,k)=>(3*((id>>(3*k))&7)+(k===1?3.5:-10))*cell
  for(let i=0;i<n;i++){
    const offset=[((i&3)-1.5)*s,(i&4?s:-s),(i&8?s:-s)]
    for(let k=0;k<3;k++)xyz[k][i]=centre(i>>4,k)+offset[k]*cell
  }
  const before=xyz.map(a=>a.slice()),dt=.000001
  m.ss_wsim_begin(0n)
  m.ss_wsim_step_sub(dt,0,0,0,.4,.4,1,.08,.028,0,0,0,0,0,0,0,0,1,0)
  let min=Infinity,max=0,error=0,speed=0
  for(let j=0;j<n/16;j++)for(let k=0;k<3;k++){
    const c=centre(j,k)
    let sum=0,r=0,q=0
    for(let i=j*16;i<(j+1)*16;i++){
      sum+=xyz[k][i]-before[k][i]
      r+=(before[k][i]-c)**2
      q+=(xyz[k][i]-c)**2
      speed=Math.max(speed,Math.abs(v[k][i]))
    }
    min=Math.min(min,Math.sqrt(q/r));max=Math.max(max,Math.sqrt(q/r))
    error=Math.max(error,Math.abs(sum/16))
  }
  A.ok(error<2e-6 && speed<.001,JSON.stringify({error,speed}))
  return {min,max,error,speed}
}
const compressed=test(.13),sparse=test(.28)
A.ok(compressed.min>1.04 && compressed.max<1.2)
A.ok(sparse.min>.99998 && sparse.max<1.00002)
console.log('isolated pressure cells',compressed,sparse)
