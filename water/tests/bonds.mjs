// Follow every bonded edge through the actual native table and air contacts.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {createHash} from 'node:crypto'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const profiles=[[.34,.4,1.02,.08,.028],[.22,.45,1.08,.16,.022],[.38,.62,.56,.06,.026],[.46,.21,1.08,.07,.025]]
const sha=x=>createHash('sha256').update(x).digest('hex')
const stats={bonds:0,seams:0,patches:0,groups:0,position:0,velocity:0}
function sample(thermal){
 const m=new WebAssembly.Instance(mod).exports
 const raw=new Uint32Array(m.memory.buffer,m.ss_material_inlet(),8192)
 for(let i=0;i<raw.length;i++)raw[i]=Math.imul(i+7,0x9e3779b9)
 const initial=sha(raw),fold=()=>A.equal(m.ss_material_fold(9321,8112,120,thermal),raw.length)
 A.equal(m.ss_material_fold(1,2,3,5),0)
 fold();const salt=sha(raw);A.notEqual(salt,initial)
 fold();A.equal(sha(raw),initial);fold();A.equal(sha(raw),salt)
 A.equal(m.ss_material_install(),8192)
 A.equal(sha(new Uint32Array(m.memory.buffer,m.ss_material_words(),8192)),salt)
 A.equal(m.ss_material_fold(1,2,3,0),0)
 return {m,salt}
}
function trial(m,p,speed){
 const b=new Float32Array(m.memory.buffer,m.ss_glass_ptr(),m.ss_glass_words())
 const countAt=8+384*28+5, join=new Uint32Array(b.buffer,b.byteOffset+(countAt+1)*4,384)
 const tilt=.31, floor=Math.sin(tilt)*p[0],g=9.80665
 b.fill(0);b[1]=-speed+g/60;b[4]=1
 m.ss_glass_step(tilt,0,floor+.95*(speed-g/120)/60,0,...p)
 const n=b[7],groups=b[countAt],parent=Array.from({length:n},(_,i)=>i),edges=[]
 const root=a=>parent[a]===a?a:root(parent[a])
 const link=(i,k)=>((join[i]>>>(9*k))&511)-1
 for(let i=0;i<n;i++)for(let k=0;k<3;k++){
   const j=link(i,k);if(j<0)continue
   A.ok(j!==i&&j<n)
   const l=[0,1,2].find(l=>link(j,l)===i)
   A.ok(l!==undefined)
   if(i<j){parent[root(j)]=root(i);edges.push([i,k,j,l])}
 }
 A.equal(new Set(parent.map(root)).size,groups)
 A.ok(groups>1&&groups<n)
 stats.patches+=n;stats.groups+=groups;stats.bonds+=edges.length
 function corner(i,k){
   const f=8+19*i,pt=f+9+3*(k%3)
   const [x,y,z]=b.subarray(pt,pt+3),[a,c,d]=b.subarray(f+6,f+9)
   return [x+b[f],y+b[f+1],z+b[f+2],b[f+3]+c*z-d*y,b[f+4]+d*x-a*z,b[f+5]+a*y-c*x]
 }
 const gap=(a,b,i)=>Math.hypot(a[i]-b[i],a[i+1]-b[i+1],a[i+2]-b[i+2])
 const shape=sha(join)
 for(let t=0;t<=90;t++){
   if(t)m.ss_glass_step(0,0,0,0,...p)
   if(![0,1,5,19,48,90].includes(t))continue
   for(const [i,k,j,l] of edges)for(let side=0;side<2;side++){
     const a=corner(i,k+side),b0=corner(j,l),b1=corner(j,l+1)
     const b=gap(a,b0,0)<gap(a,b1,0)?b0:b1
     stats.position=Math.max(stats.position,gap(a,b,0))
     stats.velocity=Math.max(stats.velocity,gap(a,b,3))
     stats.seams++
   }
 }
 A.equal(sha(join),shape)
 return [shape,sha(b)]
}
const shapes=new Set()
for(let heat=0;heat<=4;heat++){
 const a=sample(heat),b=sample(heat)
 A.equal(a.salt,b.salt)
 for(const p of profiles)for(const speed of [3.92,5.7]){
   const hit=trial(a.m,p,speed)
   A.deepEqual(trial(b.m,p,speed),hit)
   shapes.add(hit[0])
 }
}
console.log({shapes:shapes.size,...stats})
A.equal(shapes.size,40)
A.ok(stats.position<.00003 && stats.velocity<.0003)
