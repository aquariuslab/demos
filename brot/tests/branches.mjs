import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
import {decimalStringToQ736,q736ToWords} from '../src/engine/landmarks.ts'
import {rationalOrbit} from '../src/engine/rational.ts'

const wasm = new WebAssembly.Module(readFileSync('./public/space/softspace_brot.wasm'))
assert.equal(WebAssembly.Module.imports(wasm).length,0)
const m = new WebAssembly.Instance(wasm).exports
m.ss_v12_init()
m.ss_brot_visit_ptr(4096)
const mem=m.memory.buffer, budget=m.ss_brot_working_slab_bytes()
const u=new Float64Array(mem,m.ss_brot_uniforms_ptr(),64)
const c=[decimalStringToQ736('-0.105'),decimalStringToQ736('0.047')]
q736ToWords(c[0],new Uint32Array(mem,m.ss_brot_center_re_ptr(),25))
q736ToWords(c[1],new Uint32Array(mem,m.ss_brot_center_im_ptr(),25))
const mul=([a,b],[x,y])=>[a*x-b*y,b*x+a*y]
const z0=c.map(x=>Number(x)*2**-736)
for(const [family,degree] of [[3,2],[5,2],[6,3],[6,4],[5,2]]){
  const n=10240
  u.fill(0)
  u.set([family,1,720,1560,...z0,120,2,n,1,0,0,degree,1,0,1.125,-405])
  assert.equal(m.ss_v12_reference(family,n),n)
  const words=new Float64Array(mem,m.ss_brot_ref_orbit_ptr(),2*n)
  const ptr=m.ss_plate_prepare(),data=new Uint32Array(mem,ptr+512,27)
  assert.equal(data[26],n)
  assert.equal(data[5],2)
  const coords=new Float32Array(mem,data[1],2*n)
  let z=[0,0]
  for(let k=0;k<n;k++){
    for(let i=0;i<2;i++){
      assert.ok(Math.abs(words[k*2+i]-z[i])<3e-15)
      assert.equal(coords[k*2+i],Math.fround(words[k*2+i]))
    }
    if(family===3)z=z.map(Math.abs)
    if(family===5)z[1]*=-1
    let power=z
    for(let j=1;j<degree;j++)power=mul(power,z)
    z=power.map((x,i)=>x+z0[i])
  }
  assert.equal(m.ss_brot_working_slab_bytes(),budget)
}
for(const [degree,nova] of [[3,false],[5,false],[3,true]]){
  const buf=new Float64Array(mem,m.ss_brot_ref_orbit_ptr(),1024)
  const count=rationalOrbit(buf,c[0],c[1],degree,nova)
  assert.ok(count>2)
  assert.equal(m.br_rational(count),count)
  for(let j=0;j<count-1;j++){
    const x=buf[2*j],y=buf[2*j+1]
    let [rx,ry]=[x,y]
    for(let k=1;k<degree-1;k++) [rx,ry]=mul([rx,ry],[x,y])
    const den=rx*rx+ry*ry
    const a=x-(x-rx/den)/degree+(nova?z0[0]:0)
    const b=y-(y+ry/den)/degree+(nova?z0[1]:0)
    assert.ok(Math.hypot(buf[2*j+2]-a,buf[2*j+3]-b)<1e-11)
  }
}
assert.equal(m.memory.buffer,mem)
console.log('five reference turns, 51200 step pairs, three rational maps, same memory')
