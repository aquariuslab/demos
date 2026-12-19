// Hold a future in the original slots, reject an invalid fork, then
// admit the corrected offer while another one arrives during the grant.
import {strict as assert} from 'node:assert'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]||'native/fluid.wasm'))
const memory=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
const e=new WebAssembly.Instance(mod,{env:{memory}}).exports
assert.equal(e.fluid_init(),1)
const data=Buffer.from(memory.buffer)
const port=1024, cap=e.fluid_capacity()
const digest=(at,n)=>createHash('sha256').update(data.subarray(at,at+n)).digest('hex')
const state=()=>digest(e.fluid_state(),e.fluid_state_bytes())
const journal=()=>digest(e.fluid_inputs(),e.fluid_input_bytes())
const initial=state()
function put(start,j,x){
  const offset=start!==2*cap&&j<32?port+28*j:e.fluid_inputs()+32*(start+j)
  new Float32Array(memory.buffer,offset,7).set([-1,0,x,.11,.052,0,0])
}
for(const n of [1,31,32,33,65,511,8193]){
  assert.equal(e.fluid_seek_phase(3,2),1)
  const here=state(), old=journal(), before=e.fluid_events()
  for(let j=0;j<n;j++)put(before,j,.4+.09*Math.cos(j*.035))
  put(before,n-1,NaN)
  assert.equal(e.fluid_receive(port,n,before,1),0)
  assert.equal(e.fluid_events(),before)
  assert.equal(journal(),old)
  assert.equal(state(),here)
  put(before,n-1,.44)
  for(let j=0;j<65;j++)put(2*cap,j,.5+.02*Math.cos(j*.056))
  assert.equal(e.fluid_receive(port,n,before,1),1)
  assert.equal(e.fluid_request(0,3,100,-1,0),4)
  assert.equal(e.fluid_phase(),3)
  assert.equal(e.fluid_receive(port,65,2*cap,0),1)
  assert.equal(e.fluid_request(0,1,110,-1,0),1)
  assert.equal(e.fluid_grip_date(),3)
  assert.equal(e.fluid_grip_part(),2)
  assert.equal(e.fluid_applied(),n+65)
  const end=state(),inputs=e.fluid_input_bytes(),forward=e.fluid_forward_parts()
  assert.equal(inputs,(n+65)*32)
  assert.equal(e.fluid_seek_phase(e.fluid_grip_date(),e.fluid_grip_part()),1)
  assert.equal(state(),here)
  assert.equal(e.fluid_seek(0),1)
  assert.equal(state(),initial)
  assert.equal(e.fluid_forward_parts(),forward)
  assert.equal(e.fluid_input_bytes(),inputs)
  assert.equal(e.fluid_seek(4),1)
  assert.equal(state(),end)
  assert.equal(e.fluid_seek(0),1)
  assert.equal(state(),initial)
}
assert.equal(e.fluid_open_count(),1)
assert.equal(e.fluid_rebuild_count(),0)
console.log('seven forks with overlapping input, exact return, no new controls on inverse')
