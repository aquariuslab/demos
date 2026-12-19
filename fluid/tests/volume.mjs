// the same parcel grant must give the same field after dense, dry and
// sparse neighbours. a band has to cover every contributing texel.
import { strict as assert } from 'node:assert'
import { SprayVolume } from '../src/renderer/optics.js'
const tank = [1.6, .9, .14], w = SprayVolume.width
const depth = SprayVolume.depth, h = SprayVolume.height / depth
const pool = new Uint8Array(w * h * 4)
const path = new Float32Array(65536 * 3)
for (let j=0; j<path.length; j+=3) {
  path[j] = .32 + .065 * Math.sin(j*.41)
  path[j+1] = .9 * ((j/3)%177) / 177
  path[j+2] = .14 * ((j/3)%43) / 43
}
const used = new SprayVolume()
for (const count of [65536,256,0,8000,200,65536,0,0,24,65536]) {
  const capacity = count===8000 ? 16384 : 65536
  const args = [path,count,tank,pool,count > 32 ? .6 : 0,.36,capacity]
  const clean = new SprayVolume()
  clean.update(...args)
  used.update(...args)
  for (const k of ['bounds','pixels','bands','hasAirborne']) assert.deepEqual(used[k],clean[k],k)
  assert(used.work.filtered < w*h*depth*6)
  for(let i=0;i<used.pixels.length;i++)if(used.pixels[i]>255*SprayVolume.bodyThreshold){
    const x=i%w, y=Math.floor(i/w)%h
    const k=Math.floor(y/SprayVolume.bandRows)*4
    assert(used.bands[k]<x/(w-1) && x/(w-1)<used.bands[k+2])
    assert(used.bands[k+1]<y/(h-1) && y/(h-1)<used.bands[k+3])
  }
}
console.log('ten transitions match the clean light field')
