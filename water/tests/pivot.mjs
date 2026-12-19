import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
function step(a,b,w,h,r,dt){
 const p=m.ss_v12_pivot(a,b,w,h,r,dt)
 return new Float64Array(m.memory.buffer,p,3).slice()
}
let cases=0,error=0
for(const a of [-2.84,-1.58,-1,-.76,0,.73,1,1.29,1.58,2.84])
 for(const target of [-1.5,-.015,0,.8,1.5,a])
  for(const speed of [-.00001,0,.2,1])for(const dt of [0,1/60]){
   const [da,dx,y]=step(a,target,speed,1.07,.32,dt)
   const expected=dt===0 ? target-a : dt*(speed+5.2*5.2*dt*(target-a))/((1+5.2*dt)**2)
   A.equal(da,expected)
   const x=.48*1.07*(Math.sin(a)-Math.sin(a+da))
   error=Math.max(error,Math.abs(x-dx),Math.abs(y-.32*Math.abs(Math.sin(a+da))))
   cases++
  }
A.ok(error<5e-14)
const [da,dx]=step(1.29,1.29,2**-60,1.07,.32,1/60)
A.equal(1.29+da,1.29);A.ok(da>0&&dx<0)
A.ok(Math.abs(dx/da+.48*1.07*Math.cos(1.29))<1e-14)
console.log(JSON.stringify({pivot:cases,error,da,dx}))
