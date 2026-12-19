import {strict as assert} from 'node:assert'
import {WaterLightMap} from '../src/renderer/optics.js'
import {createHash} from 'node:crypto'
const map=new WaterLightMap(),box=[2,1,.5],light=[0,1,0]
const xyz=new Float32Array(3*65536)
for(let j=0;j<xyz.length;j+=3)xyz.set([.1,.07,.025],j)
const sample=()=>createHash('sha256').update(map.update(xyz,xyz.length/3,box,light,null)).digest('hex')
const before=sample()
let changed=0
// At full fill the former stride read only residue 2 mod 4. Move
// one address at a time, including both ends and the admitted residue.
for(const anchor of [0,16380,32768,49152,65532]){
 for(let k=0;k<4;k++){
  const j=(anchor+k)*3
  xyz.set([1.72,.29,.25],j)
  const moved=sample()
  assert.notEqual(moved,before)
  xyz.set([.1,.07,.025],j)
  assert.equal(sample(),before)
  changed++
 }
}
console.log({changed,restored:changed,count:xyz.length/3})
