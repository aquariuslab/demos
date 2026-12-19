// Exercise the actual Wasm slab without the camera, fluid forces or pointer timing.
import { readFileSync } from 'node:fs'
import { strict as assert } from 'node:assert'
const mod = new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
assert.deepEqual(WebAssembly.Module.imports(mod), [])
const e = new WebAssembly.Instance(mod).exports
const body = new Float32Array(e.memory.buffer, e.ss_glass_ptr(), e.ss_glass_words())
const profile = [.34,.4,1.02,.08,.028]
const step = (pose=[0,0,0,0]) => new Float32Array(e.memory.buffer,e.ss_glass_step(...pose,...profile),4)
const near = (x,y,err=.00005) => assert.ok(Math.abs(x-y)<err, String(x)+' vs '+y)
const piece = i => body.subarray(8+19*i,8+19*i+19)
function collision(x,y,half=.02,slide=0){
  body.fill(0)
  body[4]=1
  body[7]=2
  const a=piece(0),b=piece(1)
  const triangle=[-.2,-.1,0,.2,-.1,0,0,.2,0]
  a.set([0,1,-.023,slide,0,2,0,0,0,...triangle,.02])
  b.set([x,1+y,half+.003,0,0,-2,0,0,0,...triangle,half])
  step()
  assert(body.every(Number.isFinite))
  // Mass scales with thickness. There is no external impulse along x or z.
  near(a[5]+b[5]*half/.02,2-2*half/.02)
  near(a[3]+b[3]*half/.02,slide)
  return [a.slice(),b.slice()]
}
const [a,b]=collision(0,0)
near(a[5],-.58);near(b[5],.58)
near(Math.hypot(...a.slice(6,9)),0)
const [c,d]=collision(.15,0,.03,.5)
assert(c[3]<.5 && d[3]>0)
assert(Math.abs(c[7])>.1 && Math.abs(d[7])>.1)
const [u,v]=collision(.26,.22) // bounding boxes overlap, triangles do not
near(u[5],2);near(v[5],-2)
function drop(height,tilt,omega) {
  body.fill(0)
  body[4]=1
  body[3]=omega
  let pose=[tilt,0,height,0]
  for(let i=0;i<200;i++){
    pose=step(pose)
    assert(body.every(Number.isFinite))
    for(let k=0;k<body[7];++k){
      const f=piece(k)
      assert(f[1]+Math.min(f[10],f[13],f[16])>=-.00001)
      assert(Math.hypot(...f.subarray(3,6))<20)
    }
  }
  return body.slice()
}
assert.equal(drop(.12,0,0)[7],0)
const one=drop(.84,.07,.2)
assert(one[7]>0 && one[7]<=384)
const two=drop(.9,-.16,.5)
assert(two[7]>0 && two[7]<=384)
assert.notDeepEqual(one,two)
assert.deepEqual(one,drop(.84,.07,.2))
console.log('passed face, corner, friction, momentum, near miss, soft landing, two fractures, 200-frame deterministic replay')

// Place first contact in the last 1/240 s substep. No subsequent shard,
// water or friction impulses can obscure the actual partition.
function impactBudget(speed) {
  const u=.27,w=-.32,t=1/60,g=9.80665
  body.fill(0)
  body.set([u,-speed,w,0,1])
  const pose=step([0,0,(speed*t+.5*g*t*t)*.94,0])
  assert(body[7]>0 && body[7]<=384)
  const minus=(a,b)=>a.map((v,i)=>v-b[i])
  const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a]
  const dot=a=>a.reduce((s,x)=>s+x*x,0)
  const incoming=[u,-speed-g*t,w],floor=[pose[1],0,pose[3]]
  const momentum=[0,0,0],angular=[0,0,0]
  let M=0,energy=0
  for(let k=0;k<body[7];k++){
    const f=Array.from(piece(k)),r=minus(f.slice(0,3),floor)
    const v=f.slice(3,6),omega=f.slice(6,9)
    const a=f.slice(9,12),b=f.slice(12,15),c=f.slice(15,18)
    const m=Math.max(1e-7,6650*f[18]*Math.sqrt(dot(cross(minus(b,a),minus(c,a)))))
    // Six independent quadrature points on the prism.
    const n=cross(minus(b,a),minus(c,a))
    const L=[0,0,0]
    for(const corner of [a,b,c])for(const side of [-1,1]){
      const x=corner.map((t,i)=>.5*t+side*f[18]*n[i]/Math.sqrt(3*dot(n)))
      const d=cross(x,cross(omega,x))
      for(let j=0;j<3;j++)L[j]+=d[j]/6
    }
    M+=m;energy+=.5*m*(dot(v)+L.reduce((s,l,i)=>s+l*omega[i],0))
    const dv=minus(v,incoming)
    for(let j=0;j<3;j++){
      momentum[j]+=m*dv[j]
      angular[j]+=m*(cross(r,dv)[j]+L[j])
    }
  }
  const fraction=energy/(.5*M*dot(incoming))
  assert.ok(fraction<1 && fraction>0)
  near(momentum[0]/M,0)
  near(momentum[2]/M,0)
  for(const l of angular)near(l/M,0)
  return {speed,count:body[7],fraction,horizontalError:Math.hypot(momentum[0],momentum[2])/M,angularError:Math.hypot(...angular)/M}
}
const budgets=[2.6,3.4,4,7].map(impactBudget)
for(let i=1;i<budgets.length;i++)assert(budgets[i].count>budgets[i-1].count)
console.log(budgets)
