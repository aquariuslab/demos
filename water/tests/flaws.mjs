// Change the initial material independently of the impact and vice versa.
// A translation leaves the cuts fixed in glass coordinates. Fresh glass can
// change the partition. Replaying a drop in a fresh machine cannot.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const profiles=[[.34,.4,1.02,.08,.028],[.22,.45,1.08,.16,.022],[.38,.62,.56,.06,.026],[.46,.21,1.08,.07,.025]]
function make(seed){
  const m=new WebAssembly.Instance(mod).exports
  const words=new Uint32Array(m.memory.buffer,m.ss_material_inlet(),8192)
  let x=seed
  for(let i=0;i<words.length;i++){
    x^=x<<13;x^=x>>>17;x^=x<<5
    words[i]=x
  }
  A.equal(m.ss_material_install(),8192)
  const body=new Float32Array(m.memory.buffer,m.ss_glass_ptr(),m.ss_glass_words())
  const rest=body.subarray(8+384*19,8+384*(19+9))
  return {body,rest,step:m.ss_glass_step}
}
const hash=s=>createHash('sha256').update(s).digest('hex')
let hits=0,pieces=0,smallest=384,largest=0,peakVolume=0
const g=9.80665
function strike(m,p,speed,a,offset){
  const {body,rest,step}=m
  const [rb,rr,h,b,w]=p
  const floor=Math.max(Math.abs(Math.sin(a))*rb,Math.abs(Math.sin(a))*(rr-w*.5)-h*Math.cos(a)+w*.5)
  body.fill(0);body[1]=-speed+g/60;body[4]=1
  step(a,offset,floor+.95*(speed-g/120)/60,0,...p)
  const n=body[7]
  A.ok(n>0&&n<=384&&body.every(Number.isFinite))
  const diff=(x,y)=>x.map((v,i)=>v-y[i])
  const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a]
  let volume=0
  for(let i=0;i<n;i++){
    const f=body.subarray(8+i*19,27+i*19)
    const q=[9,12,15].map(j=>Array.from(f.slice(j,j+3)))
    const area2=Math.hypot(...cross(diff(q[1],q[0]),diff(q[2],q[0])))
    A.ok(area2>1e-8)
    volume+=area2*f[18]
    for(let j=0;j<3;j++){
      let [x,y,z]=rest.slice(9*i+3*j,9*i+3*j+3)
      if(y===0)continue
      A.ok(Math.abs(Math.hypot(x,z)-rb+w/2-(rr-rb)*y/h)<2e-6)
      const local=[x*Math.cos(a)+y*Math.sin(a)+offset,y*Math.cos(a)-x*Math.sin(a)+floor,z]
      A.ok(Math.hypot(...local.map((v,k)=>v-f[k]-q[j][k]))<3e-6)
    }
  }
  const cone=(r,s,h)=>Math.PI*h*(r*r+r*s+s*s)/3
  const total=cone(rb,rr,h)-cone(rb+(rr-rb)*b/h-w,rr-w,h-b)
  peakVolume=Math.max(peakVolume,Math.abs(volume/total-1))
  A.ok(peakVolume<1e-5)
  hits++;pieces+=n
  largest=Math.max(largest,n);smallest=Math.min(smallest,n)
  return {cuts:hash(rest),state:hash(body),n}
}
const patterns=Array.from(profiles,()=>new Set())
for(let seed=1;seed<=16;seed++){
  const a=make(seed),b=make(seed)
  for(const [j,p] of profiles.entries()){
    const r=strike(a,p,3.92,0,0)
    A.deepEqual(strike(b,p,3.92,0,0),r)
    patterns[j].add(r.cuts)
    A.equal(strike(a,p,3.92,0,.625).cuts,r.cuts)
    A.notEqual(strike(a,p,3.92,.56,0).cuts,r.cuts)
    const counts=[3,3.35,4.3,5.7].map(v=>strike(a,p,v,-.37,0).n)
    for(let i=1;i<counts.length;i++)A.ok(counts[i]>=counts[i-1])
  }
}
for(const set of patterns)A.equal(set.size,16)
console.log({hits,pieces,smallest,largest,peakVolume,patterns:patterns.map(x=>x.size)})
