import fs from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const hash=buf=>createHash('sha256').update(buf).digest('hex')
const file=process.argv[2]||'native/fluid.wasm'
const m=new WebAssembly.Module(fs.readFileSync(file))
const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
const b=Buffer.from(memory.buffer)
for(let i=0;i<28*65536;i++)b[i]=(i*13+119)&255
const seal=hash(b.subarray(0,28*65536))
const e=new WebAssembly.Instance(m,{env:{memory}}).exports
A.equal(e.fluid_init(),1)
const state=b.subarray(e.fluid_state(),e.fluid_state()+e.fluid_state_bytes())
const initial=hash(state)
const period=1000*e.fluid_dt()/e.fluid_parts()
let deadline=0,at=0,checks=0,wait=0,stops=0,positive=0,negative=0,high=0,reverse=false
const parts=e.fluid_parts()
function check(t,back,reset){
 const before=at
 if(reset)deadline=0
 let expected=1
 if(back&&!at)expected=3
 else{
   if(!deadline)deadline=t-period
   const due=Math.max(0,Math.floor((t-deadline+.001)/period))
   if(!due)expected=2
   else{
     deadline+=due*period
     at=Math.max(0,at+(back?-due:due))
   }
 }
 const result=e.fluid_request(0,(back?2:0)|(reset?4:0),t,-1,0)
 A.equal(result,expected,'status '+checks)
 A.equal(e.fluid_clock()*parts+e.fluid_phase(),at,'position '+checks)
 positive+=Math.max(0,at-before)
 negative+=Math.max(0,before-at)
 A.equal(e.fluid_forward_parts(),positive)
 A.equal(e.fluid_inverse_parts(),negative)
 A.equal(e.fluid_bytes(),15273408)
 A.equal(e.fluid_events(),0)
 A.equal(e.fluid_open_count(),1)
 A.equal(e.fluid_rebuild_count(),0)
 if(result===2)wait++
 if(result===3){stops++;A.equal(hash(state),initial)}
 high=Math.max(high,at);checks++
}
for(const hz of [24,30,60,90,120,144,165,240,360,1000]){
 for(const start of [0,2**32+.17,2**40+.24]){
  let t=start
  for(let j=0;j<144;j++){
   const offset=[0,.000001,-.000001,.00099,.00101,.002,0,-.004][j%8]
   if(at>41)reverse=true
   if(!at)reverse=false
   t+=1000/hz+offset
   if(j%41===37)t+=720000
   check(t,reverse,j===0||j%41===37)
   if(j%13===5)check(t,reverse,false)
   if(j%17===4)check(deadline+period-.001+(j%2?.0000001:-.0000001),reverse,false)
  }
  check(t+2000,true,false)
  check(t+2001,true,false)
  A.equal(at,0);A.equal(hash(state),initial)
 }
}
A.equal(positive,negative)
A.equal(hash(b.subarray(0,28*65536)),seal)
console.log({file,period,checks,wait,stops,high,positive,negative,initial,parent:'unchanged'})
