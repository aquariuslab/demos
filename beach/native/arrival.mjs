import fs from 'node:fs'
import { strict as assert } from 'node:assert'
import {gunzipSync} from 'node:zlib'
import zopfli from '@gfx/zopfli'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(fs.readFileSync('../public/space/softspace_beach.wasm'))
function init(program=mod){
 const e=new WebAssembly.Instance(program).exports
 e.ss_beach_default_world()
 e.ss_beach_set_world_scalars(5.25,1.05,.42,.12,4.8,0,0,2.35,3,2,1)
 e.ss_beach_set_seed(7,0)
 e.ss_beach_set_footprint(0,-2.6,-3.2,.32,.14)
 e.ss_beach_set_footprint(1,-1.9,-2.5,.32,.14)
 e.ss_beach_set_footprint(2,-1.2,-1.9,.34,.13)
 e.ss_beach_set_ripple(0,1.5,3.8,1.8,.14)
 e.ss_beach_set_ripple(1,4.2,7.5,2.4,.11)
 return e
}
const m=init(), n=init()
function hash(e){
 e.ss_arrival_store()
 return createHash('sha256').update(new Uint8Array(e.memory.buffer,e.ss_arrival_ptr(),e.ss_arrival_size())).digest('hex')
}
// The published arrival predates the current face law. Repack its exact
// state. For a fresh authoring run, pass the original wasm from beach
// 76ab10c2f06ea94d8587f19b6d4ef0ae0ecb4689 as the first argument.
const key='8f1180ea49a05729100267a98c72d6bed1ade7a21010ae4296d3e1eb1680d848'
let steps=0
if(process.argv[2]){
 const bin=fs.readFileSync(process.argv[2])
 assert.equal(createHash('sha256').update(bin).digest('hex'),
  'f0958a012e855c839dcd40737947caf99581187bb3bdc9bfd83c3980628d95aa')
 const source=init(new WebAssembly.Module(bin))
 steps=source.ss_beach_lat_update()
 assert.equal(hash(source),key)
 const original=new Uint8Array(source.memory.buffer,source.ss_arrival_ptr(),source.ss_arrival_size())
 new Uint8Array(m.memory.buffer,m.ss_arrival_ptr(),m.ss_arrival_size()).set(original)
}else{
 const file=fs.readFileSync('../public/space/arrival.tide')
 const ptr=m.ss_beach_lat_w_ptr()
 assert.ok(file.length<=m.ss_arrival_capacity())
 new Uint8Array(m.memory.buffer,ptr,file.length).set(file)
 assert.equal(m.ss_arrival_from_bank(ptr,file.length),1)
}
assert.equal(m.ss_arrival_open(),1)
const digest=hash(m)
assert.equal(digest,key)
const state=Buffer.from(new Uint8Array(m.memory.buffer,m.ss_arrival_ptr(),m.ss_arrival_size()))
// Spend the search at authoring time. The resident reader still sees
// a single gzip member with the identical seven fields.
const packed=Buffer.from(await zopfli.gzipAsync(pack(state),{numiterations:15}))
// The seven native F32/Q fields are unchanged. Independent 16-cell
// runs pick the shortest exact spatial stencil with Rice residuals.
// Code 255 is the zero run. The upper three bits of every other code
// select a predictor, and the lower five its remainder bit count.
function lift(raw){
  const nx=512,n=nx*256,header=raw.length-26*n
  const ints=offset=>new Int32Array(raw.buffer,raw.byteOffset+header+n*offset,n)
  const depth=ints(0),wet=ints(18)
  const limits=new Uint16Array(raw.buffer,raw.byteOffset+header+12*n,n)
  const spin=new Float32Array(raw.buffer,raw.byteOffset+header+22*n,n)
  const high=new Int32Array(n),low=new Int8Array(n),edits=[]
  // 630 has a full outflow budget and exactly dyadic swirl. Verify
  // both properties over the entire input before using this packing.
  for(let i=0;i<n;i++){
    if(limits[i]!==32768)return null
    const x=spin[i]*2**38
    high[i]=Math.floor((x+128)/256)
    low[i]=x
    if(!Object.is(x,high[i]*256+low[i]))return null
    if(wet[i]!== (depth[i]>=12583?0x3f800000:0))edits.push(i,wet[i])
  }
  const wire=Buffer.alloc(raw.length)
  raw.copy(wire,0,0,header)
  wire.writeUInt32LE(4,0)
  wire.writeUInt32LE(edits.length/2,header+4)
  let p=header+8
  for(const word of edits){wire.writeInt32LE(word,p);p+=4}
  wire.set(low,p);p+=n
  let bit=p*8
  function write(v,k){
    while(k>0){
      const count=Math.min(8-(bit&7),k)
      wire[bit>>>3]|=(v&((1<<count)-1))<<(bit&7)
      v>>>=count
      k-=count;bit+=count
    }
  }
  const runs=16,words=new Uint32Array(runs),best=new Uint32Array(runs)
  for(const a of [depth,ints(4),ints(8),ints(14),high]){
    for(let b=0;b<n;b+=runs){
      let any=0
      for(let j=0;j<runs;j++)any|=a[b+j]
      if(!any){write(255,8);continue}
      let bits=32*runs,code=31
      for(let m=0;m<(b<3*nx?1:8);m++){
        for(let j=0;j<runs;j++){
          const i=b+j, w=a[i-1], up=a[i-nx], nw=a[i-nx-1]
          const ww=a[i-2], uu=a[i-2*nx]
          let pred=0
          switch(m){
            case 1:pred=w+up-nw;break
            case 2:pred=2*up-uu;break
            case 3:pred=2*w-ww;break
            case 4:pred=3*up-3*uu+a[i-3*nx];break
            case 5:pred=3*w-3*ww+a[i-3];break
            case 6:pred=2*up-uu+w-2*nw+a[i-2*nx-1];break
            case 7:pred=2*w-ww+2*up-uu-4*nw+2*a[i-nx-2]+2*a[i-2*nx-1]-a[i-2*nx-2];break
          }
          const d=(a[i]-pred)|0
          words[j]=(d<<1)^(d>>31)
        }
        for(let k=0;k<31 && (k+1)*runs<bits;k++){
          let size=0
          for(let j=0;j<runs && size<bits;j++){
            const q=words[j]>>>k
            size+=q<8?k+1+q:40
          }
          if(size<bits){bits=size;code=(m<<5)|k;best.set(words)}
        }
      }
      write(code,8)
      if(code===31){
        for(let j=0;j<runs;j++)write(a[b+j],32)
      }else for(const d of best){
        const k=code&31,q=d>>>k
        if(q>=8){write(0,8);write(d,32)}
        else {write(1<<q,q+1);write(d,k)}
      }
      if(bit>wire.length*8)return null
    }
  }
  const size=(bit+7)>>>3
  if(size>wire.length)return null
  wire.writeUInt32LE(size,header)
  return wire.subarray(0,size)
}
function pack(raw) {
 const run=lift(raw)
 if(run)return run
 const wire=Buffer.from(raw),n=512*256
 assert.equal(raw.readUInt32LE(0),1)
 wire.writeUInt32LE(2,0)
 let off=raw.length-26*n
 for(const [field,width] of [4,4,4,2,4,4,4].entries()){
  if(field!==3 && field!==5){
   const step=field===6?1:512
   for(let j=0;j<n;j++){
    const address=off+4*j
    const d=(raw.readUInt32LE(address)-(j<step?0:raw.readUInt32LE(address-4*step)))|0
    const z=(d<<1)^(d>>31)
    for(let b=0;b<4;b++)wire[off+b*n+j]=z>>>(8*b)
   }
  }
  off+=n*width
 }
 assert.equal(off,raw.length)
 return wire
}
const dst=n.ss_arrival_ptr()
new Uint8Array(n.memory.buffer,dst,n.ss_arrival_size()).set(gunzipSync(packed))
assert.equal(n.ss_arrival_open(),1)
assert.deepEqual(Buffer.from(new Uint8Array(n.memory.buffer,dst,n.ss_arrival_size())),state)
assert.equal(hash(n),digest)
for(const tick of [631,635,659,660,673]){
 for(const e of [m,n]){
  e.ss_beach_set_world_scalars(tick/120,1.05,.42,.12,4.8,0,0,2.35,3,3,tick)
  e.ss_beach_set_ripple(2,1.33,1.57,632/120,.12)
  e.ss_beach_lat_update()
 }
 assert.equal(hash(n),hash(m),'future '+tick)
}
console.log({steps,digest,bytes:packed.length,through:673})
fs.writeFileSync('../public/space/arrival.tide',packed)
