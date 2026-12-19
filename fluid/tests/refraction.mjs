// Inspect the actual published tank and its single packed light map in both directions.
import { strict as assert } from 'node:assert'
import { readFileSync } from 'node:fs'
import { createHash } from 'node:crypto'
import { WaterLightMap } from '../src/renderer/optics.js'
import { ObstacleSet } from '../src/renderer/geometry.js'
import { LOOK } from '../src/renderer/look.js'
import { pathToFileURL } from 'node:url'
const reference = process.argv[2] ? new (await import(pathToFileURL(process.argv[2]))).KeyConvergence() : null
const memory = new WebAssembly.Memory({initial:768,maximum:768,shared:true})
const wasm = new WebAssembly.Module(readFileSync('public/fluid.wasm'))
const e = new WebAssembly.Instance(wasm,{env:{memory}}).exports
assert.equal(e.fluid_init(),1)
const light = new WaterLightMap(), key = LOOK.studio.keyLight
const obstacles = new ObstacleSet(4)
const W = WaterLightMap.width, H = WaterLightMap.height
const addresses = new Map()
const seen = new Set()
let area, comparisons = 0
for (const date of [0,1,25,30,60,120,240,335,420,335,240,120,60,30,25,1,0]) {
  assert.equal(e.fluid_seek(date),1)
  const count=e.fluid_count()
  const xyz=new Float32Array(memory.buffer,e.fluid_xyz(),count*3)
  const tank=new Float32Array(memory.buffer,e.fluid_box(),3)
  const poses=new Float32Array(memory.buffer,e.fluid_obstacle(),24),shown=[]
  for(let k=0;k<24;k+=6) {
    const [kind,cx,cy,r,x1,y1]=poses.subarray(k,k+6)
    if(kind>=0)shown.push({kind,cx,cy,r,x1:kind?x1:0,y1:kind?y1:0})
  }
  obstacles.replace(shown)
  const before=light.update(xyz,count,tank,key,obstacles).slice()
  const control=reference?.update(xyz,count,tank,key,obstacles,65536)
  const pixels=light.resolve(tank,key,obstacles,65536)
  area??=pixels.buffer
  assert.equal(pixels.buffer,area)
  assert.equal(pixels.byteLength,4*W*H)
  const gain=new Uint8Array(W*H)
  for(let i=0;i<gain.length;i++) {
    const j=i*4,x=(i%W)*4
    assert.equal(pixels[j],before[j])
    assert.equal(pixels[j+1],before[j+1])
    assert.equal(pixels[x+2],before[j+2])
    assert.equal(pixels[4*(H-1)*W+x+2],before[j+3])
    gain[i]=pixels[j+3]
    if(control)assert.equal(gain[i],control[i],date+' at '+i)
    comparisons++
  }
  const hash=createHash('sha256').update(gain).digest('hex')
  if(date===0)assert.ok(gain.every(v=>v===64))
  if(date>=60)assert.ok(gain.some(v=>v>64) && gain.some(v=>v<64))
  if(addresses.has(date))assert.equal(addresses.get(date),hash)
  addresses.set(date,hash)
  seen.add(hash)
  console.log(date,count,hash)
}
assert.ok(seen.size>=6)
console.log({comparisons,independent:!!reference,bytes:area.byteLength,distinct:seen.size})
