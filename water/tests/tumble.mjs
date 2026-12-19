// Integrate a homogeneous triangular prism independently of the solver.
// Three in-plane and two through-thickness Gauss points integrate all
// quadratic moments exactly, including the products of inertia.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const machine=new WebAssembly.Instance(new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))).exports
const slab=new Float32Array(machine.memory.buffer,machine.ss_glass_ptr(),machine.ss_glass_words())
const piece=slab.subarray(8,27)
const sum=(x,y)=>x.map((a,i)=>a+y[i])
const mul=(x,c)=>x.map(a=>a*c)
const dot=(x,y)=>x.reduce((s,v,i)=>s+v*y[i],0)
const diff=(x,y)=>sum(x,mul(y,-1))
const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a]
const length=x=>Math.hypot(...x)
function sample(){
  const f=Array.from(piece)
  const corners=[9,12,15].map(k=>f.slice(k,k+3))
  const w=f.slice(6,9)
  const normal=cross(diff(corners[1],corners[0]),diff(corners[2],corners[0]))
  const offset=mul(normal,f[18]/(Math.sqrt(3)*length(normal)))
  const centre=mul(corners.reduce(sum),1/3)
  const nodes=corners.flatMap(c=>{
    const mid=mul(sum(c,centre),.5)
    return [sum(mid,offset),diff(mid,offset)]
  })
  const L=mul(nodes.map(r=>cross(r,cross(w,r))).reduce(sum),1/6)
  return {L,E:.5*dot(L,w),lengths:corners.map((v,i)=>length(diff(v,corners[(i+1)%3]))),w}
}
const step=()=>machine.ss_glass_step(0,0,0,0,.34,.4,1.02,.08,.028)
let peakL=0,peakE=0,peakEdge=0,tests=0
for(const [width,depth,half] of [[.14,.175,.014],[.013,.24,.011],[.047,.061,.032],[.042,.15,.008]]){
  for(const w of [[9,8,5],[-5,21,38],[45,2,-6],[11,-18,-9],[0,0,32]]){
    slab.fill(0)
    slab[4]=slab[7]=1
    piece.set([0,100,0,0,0,0,...w,-width,-depth,0,width,-depth*.65,0,0,depth*1.65,0,half])
    const initial=sample()
    for(let i=1;i<=120;i++){
      step()
      const {L,E,lengths}=sample()
      peakL=Math.max(peakL,length(diff(L,initial.L))/length(initial.L))
      peakE=Math.max(peakE,Math.abs(E/initial.E-1))
      peakEdge=Math.max(peakEdge,...lengths.map((l,k)=>Math.abs(l/initial.lengths[k]-1)))
      tests++
    }
  }
}
console.log({tests,peakL,peakE,peakEdge})
A.ok(peakL<.00005 && peakE<.00005 && peakEdge<.00005)

// A wafer spun about the face normal is an exact solution. Compare a
// material corner after two seconds. Conservation alone misses phase drift.
let phase=0
for(const speed of [2,7,-15,23,-32,50,77,110]){
  slab.fill(0);slab[4]=slab[7]=1
  piece.set([0,100,0,0,0,0,0,0,speed,.2,0,0,-.1,.15,0,-.1,-.15,0,.012])
  for(let k=1;k<=120;k++){
    step()
    const a=speed*k/60,x=piece[9],y=piece[10]
    phase=Math.max(phase,Math.abs(Math.atan2(y*Math.cos(a)-x*Math.sin(a),x*Math.cos(a)+y*Math.sin(a))))
  }
}
console.log({phase,deg:phase*180/Math.PI})
A.ok(phase<.002)
