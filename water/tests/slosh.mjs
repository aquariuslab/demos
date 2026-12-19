// Observe free oscillation from both the bulk and the two surface probes.
// The published natural periods for 150 and 78 mm come from
// Royon-Lebeaud et al., JFM 577 (2007), doi:10.1017/S0022112007004764.
// The intermediate radius and the transverse kick are independent checks.
import { readFileSync } from 'node:fs'
import { strict as assert } from 'node:assert'
import { transpile, ModuleKind, ScriptTarget } from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
assert.ok(!WebAssembly.Module.exports(mod).some(x=>x.name==='ss_tune'))
const g=9.80665, samples=180
const mean=a=>a.reduce((s,v)=>s+v,0)/a.length
const maximum=a=>Math.max(...a.map(Math.abs))
function period(signal) {
  const cross=[]
  for(let i=1;i<signal.length;i++) {
    const a=signal[i-1],b=signal[i]
    if(a*b<0)cross.push((i-1+a/(a-b))/60)
  }
  assert.ok(cross.length>=6,'fewer than three oscillations')
  return mean(cross.slice(2).map((v,i)=>v-cross[i]))
}
function collect(R,direction,transverse) {
  const ex=new WebAssembly.Instance(mod).exports
  ex.ss_v12_init()
  const f=new FluidKernel()
  f.bindMachine(ex,mod)
  const base=.1*R,wall=.06*R,depth=1.5*R
  Object.assign(f.profile,{rBase:R+wall,rRim:R+wall,height:depth/.78+base,base,wall})
  f.initContainedWater('tumbler')
  assert.ok(Math.abs(f.parcelSpacing**3*f.count-Math.PI*R*R*depth)<1e-9)
  f.stepExact(60)
  const initial=f.stateDigest()
  const speed=.055*Math.sqrt(g*R)
  const impulse=transverse?f.vz:f.vx
  impulse.fill(direction*speed)
  f.recordBoundary()
  const along=transverse?f.pz:f.px,across=transverse?f.px:f.pz
  const bulk=[],surface=[],energy=[],height=[]
  for(let k=0;k<samples;k++){
    const sides=[[],[]]
    let v2=0
    for(let i=0;i<f.count;i++){
      const x=along[i]/R
      if(Math.abs(x)>.72&&Math.abs(across[i])<.28*R)sides[+(x>0)].push(f.py[i])
      v2+=f.vx[i]**2+f.vy[i]**2+f.vz[i]**2
    }
    const h=sides.map(a=>mean(a.sort((a,b)=>b-a).slice(0,10))/R)
    surface.push(h[1]-h[0])
    bulk.push(mean(along)/R)
    energy.push(v2/f.count)
    height.push(mean(f.py)/R-.85)
    f.stepExact(1)
  }
  assert.equal(f.getParcelCounts().spilledParcels,0)
  const end=f.stateDigest()
  f.stepExact(-samples-1)
  assert.equal(f.stateDigest(),initial)
  f.stepExact(samples+1)
  assert.equal(f.stateDigest(),end)
  return {bulk,surface,peak:Math.max(...energy)/energy[0],height:maximum(height)}
}
for(const [R,ref] of [[.15,.572],[.078,.413],[.115,2*Math.PI/Math.sqrt(g*1.841183781/.115*Math.tanh(1.5*1.841183781))]]){
  const transverse=R===.115
  const left=collect(R,-1,transverse),right=collect(R,1,transverse)
  // Odd response cancels the static offset of the marker packing.
  const odd=key=>right[key].map((v,i)=>(v-left[key][i])*.5)
  const bulk=period(odd('bulk')),surface=period(odd('surface'))
  const peak=Math.max(left.peak,right.peak),height=Math.max(left.height,right.height)
  const crest=maximum(odd('surface')),tail=maximum(odd('surface').slice(-36))
  console.log({R,ref,transverse,bulk,surface,crest,tail,peak,height})
  assert.ok(Math.abs(bulk/ref-1)<.025)
  assert.ok(Math.abs(surface/ref-1)<.05)
  assert.ok(peak<1.1 && height<.05)
  assert.ok(crest>.03 && tail>.008 && tail<crest)
}
console.log('passed cylinder periods, wall probes, impulse energy, containment and cold replay')
