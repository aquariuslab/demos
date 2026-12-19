// Cross-check the shipping WebAssembly against independent quadrature,
// actual world-space triangles and a constant-friction support test.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const e=new WebAssembly.Instance(new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))).exports
const b=new Float32Array(e.memory.buffer,e.ss_glass_ptr(),e.ss_glass_words())
const part=i=>b.subarray(8+i*19,27+i*19)
const profiles=[[.34,.4,1.02,.08,.028],[.22,.45,1.08,.16,.022],[.38,.62,.56,.06,.026],[.46,.21,1.08,.07,.025]]
const diff=(a,b)=>a.map((v,i)=>v-b[i])
const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a]
const near=(a,b,eps)=>A.ok(Math.abs(a-b)<=eps,JSON.stringify({a,b,eps}))
const g=9.80665
function measure([rb,rr,h,base,wall]){
  let volume=0,first=0
  for(const [from,to] of [[0,base],[base,h]]){
    const dy=(to-from)/16384
    for(let i=0;i<16384;i++){
      const y=from+(i+.5)*dy,r=rb+(rr-rb)*y/h
      const dv=Math.PI*(r*r-(y<base?0:(r-wall)**2))*dy
      volume+=dv;first+=y*dv
    }
  }
  return [volume,first/volume]
}
let worstVolume=0,worstCentre=0,partitions=0,largest=0,smallest=Infinity
function impact(p,speed,angle=0,offset=0){
  const [rb,rr,h,,wall]=p
  const floor=Math.max(Math.abs(Math.sin(angle))*rb,Math.abs(Math.sin(angle))*(rr-wall*.5)-h*Math.cos(angle)+wall*.5)
  b.fill(0)
  b.set([0,-speed+g/60,0,0,1])
  e.ss_glass_step(angle,offset,floor+.95*(speed-g/120)/60,0,...p)
  A.ok(b[7]>0 && b[7]<=384 && b.every(Number.isFinite))
  const [expected,centre]=measure(p)
  const delta=Math.abs(e.ss_glass_centre(...p)-centre)
  A.ok(delta<2e-6)
  worstCentre=Math.max(worstCentre,delta)
  let volume=0
  // Reconstruct endpoints to within float32 rounding. Every internal edge
  // must appear in opposite directions. Only the drinking rim is open.
  const verts=[],edges=new Map()
  const vertex=pos=>{
    let i=verts.findIndex(v=>Math.abs(pos[0]-v[0])<.000002 && Math.abs(pos[1]-v[1])<.000002 && Math.abs(pos[2]-v[2])<.000002)
    if(i<0)i=verts.push(pos)-1
    return i
  }
  for(let i=0;i<b[7];i++){
    const f=Array.from(part(i)),q=[9,12,15].map(k=>f.slice(k,k+3))
    const [x,y,z]=q
    const area2=Math.hypot(...cross(diff(y,x),diff(z,x)))
    A.ok(area2>1e-8 && f[18]>0)
    volume+=area2*f[18]
    const ids=q.map(u=>vertex(u.map((v,j)=>f[j]+v)))
    for(let k=0;k<3;k++){
      const a=ids[k],c=ids[(k+1)%3],key=Math.min(a,c)+','+Math.max(a,c)
      if(!edges.has(key))edges.set(key,[])
      edges.get(key).push(a<c?1:-1)
    }
  }
  let rim=0
  for(const [edge,orientation] of edges){
    if(orientation.length===2)A.equal(orientation[0]+orientation[1],0)
    else {
      A.equal(orientation.length,1)
      rim++
      for(const id of edge.split(',')){
        const [x,y]=verts[+id]
        near((x-offset)*Math.sin(angle)+(y-floor)*Math.cos(angle),h,2e-5)
      }
    }
  }
  A.ok(rim>=3)
  A.equal(verts.length-edges.size+b[7],1)
  const err=Math.abs(volume/expected-1)
  A.ok(err<.00001,'volume drift '+err)
  worstVolume=Math.max(worstVolume,err)
  largest=Math.max(largest,b[7]);smallest=Math.min(smallest,b[7])
  partitions++
  return b[7]
}
for(const shape of profiles)for(const scale of [1,1.54]){
  const p=shape.map((x,i)=>x*(1+(scale-1)*[1,1,.52,.3,.22][i]))
  const counts=[2.9,3.4,3.84,4.4,5.5,7].map(speed=>impact(p,speed))
  for(let i=1;i<counts.length;i++)A.ok(counts[i]>=counts[i-1])
  for(const a of [.27,-.73,1.59,-2.74])impact(p,4.5,a)
  const same=impact(p,3.8,.54)
  A.equal(impact(p,3.8,.54,1),same)
  console.log('base',p[0],'cuts',counts.join(','))
}
console.log({partitions,smallest,largest,worstCentre,worstVolume})
// A flat piece at speed 1 slides over the stationary plane. Compare the
// stopping distance and speed with dry Coulomb friction, independent of dt.
b.fill(0);b[4]=b[7]=1
const chip=part(0)
chip.set([0,.02,0,1,0,0,0,0,0,-.16,0,-.1,.16,0,-.1,0,0,.2,.02])
const step=()=>e.ss_glass_step(0,0,0,0,...profiles[0])
for(let k=0;k<60;k++){
  step()
  if(k===11)near(chip[3],1-.29*g*.2,.025)
}
near(chip[0],.5/(.29*g),.012)
near(Math.hypot(...chip.slice(3,6)),0,.005)
console.log('sliding distance',chip[0],'analytical',.5/(.29*g))
