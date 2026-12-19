// Compare the lane's five-row footprint with the full planar observer.
// Use independent instances so a misplaced worker store cannot alter the reference.
import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'
const program=new WebAssembly.Module(readFileSync(new URL('../public/space/softspace_brot.wasm',import.meta.url)))
const lane=new WebAssembly.Instance(program).exports
const ref=new WebAssembly.Instance(program).exports
lane.memory.grow(768-lane.memory.buffer.byteLength/65536)
assert(lane.br_lane_bind(0))
const cells=65536
const out=lane.ss_brot_rgba_ptr(4*cells)
const back=ref.ss_brot_rgba_ptr(4*cells)
const source=ref.ss_brot_tonemap_slab_ptr(3*cells)
assert(out && back && source)
const field=new Float32Array(ref.memory.buffer,source,3*cells)
const words=(ex,p)=>new Uint32Array(ex.memory.buffer,p,cells)
const rgba=words(lane,out),planar=words(ref,back)
let seed=77003,total=0,cases=0
function random(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296}
for(const w of [1,2,3,4,5,15,31,32,33,63,64,65,391,1170,1289,1290,2048,3840,4095,4096,4097]){
  const h=Math.min(27,Math.floor(cells/w)), n=w*h
  for(const rate of [0,.0003,.007,.11,1]){
    const u=new Float64Array(64)
    u[1]=cases%4; u[2]=w; u[3]=h; u[13]=1.18
    u.set([.4,1.7,.75,cases%2],29)
    const channels=Array.from({length:6},(_,i)=>{
      new Float64Array(lane.memory.buffer,lane.ss_brot_uniforms_ptr(),64).set(u)
      const addr=lane.br_lane_field(i,0,n,0)
      assert(addr)
      return new Float32Array(lane.memory.buffer,addr,n)
    })
    for(let k=0;k<6;k++) {
      const p=channels[k]
      for(let i=0;i<n;i++)p[i]=random()<rate?random()*2:0
      if(rate)for(const x of [0,1,30,31,32,33,63,64,w-1])if(x<w)p[(k%2?h-1:0)*w+x]=random()
    }
    for(let c=0;c<3;c++)for(let i=0;i<n;i++)field[c*n+i]=channels[2*c][i]+channels[2*c+1][i]
    for(const [x,width,y,end] of [[0,w,0,h],[1,w-1,0,1],[3,w-6,2,h-1],[31,1,1,h],[33,w-34,h-1,h],[w-2,2,3,h-2]]){
      if(width<1 || x<0 || x+width>w)continue
      u[35]=x;u[37]=width
      for(const ex of [lane,ref])new Float64Array(ex.memory.buffer,ex.ss_brot_uniforms_ptr(),64).set(u)
      rgba.fill(0x98765432);planar.fill(0x98765432)
      const lit=lane.br_lane_tone(0,h,y,end)
      const match=ref.ss_brot_metro_tonemap_strip(y,end,0,h,back)
      const label=JSON.stringify({w,h,x,width,y,end,rate})
      assert.equal(lit,match,label)
      assert.equal(rgba.findIndex((v,i)=>v!==planar[i]),-1,label)
      cases++;total+=width*(end-y)
    }
  }
}
assert.equal(lane.memory.buffer.byteLength,50331648)
console.log('incident field matches full planar light',cases,'windows',total,'pixels')
