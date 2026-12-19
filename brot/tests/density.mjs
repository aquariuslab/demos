// run the real press, signed visit and six moving prefixes without a browser.
import assert from 'node:assert/strict'
import {getEventListeners} from 'node:events'
import {readFileSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {Worker} from 'node:worker_threads'
import {buildSync} from 'esbuild'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_brot.wasm'))
const bytes=48*1024*1024, width=360,height=780
const rect={left:0,top:0,width,height,bottom:height}
const canvas=()=>({getContext:key=>key==='2d'?{}:null,
  getBoundingClientRect:()=>rect,addEventListener(){},removeEventListener(){},setPointerCapture(){}})
globalThis.Worker=Worker
globalThis.innerHeight=height
globalThis.window=new EventTarget()
globalThis.document=Object.assign(new EventTarget(),{baseURI:'file:///'})
globalThis.history={state:null,replaceState(s){this.state=structuredClone(s)}}
globalThis.performance={now:()=>1000,timeOrigin:1000}
async function open(){
  const instance=new WebAssembly.Instance(mod),m=instance.exports
  m.memory.grow((bytes-m.memory.buffer.byteLength)/65536)
  window.__aquariusStage={acquire:()=>({mod,instance,bytes:{attached:true}})}
  // a fresh module forces the destination to recover its branch from the saved words.
  const bundle=buildSync({entryPoints:['src/engine/BrotComputerApp.ts'],bundle:true,
    write:false,format:'cjs',define:{'import.meta.env':'{"VITE_PROGRAM_SRI":"test"}'}})
  const module={exports:{}}
  Function('module','exports',bundle.outputFiles[0].text)(module,module.exports)
  const a=new module.exports.BrotComputerApp({brotCanvas:canvas(),computerCanvas:canvas()})
  await Promise.resolve()
  assert(a.pool.isWasmReady)
  return a
}
function image(a,x,y){
  const m=a.visit.ex,p=a.pool,n=width*height
  p.packUniformsAndRef(width,height,a.buildFrameInput(true))
  const u=p.uniforms
  assert(u[6]>702&&u[16]<-2300)
  assert(Math.abs(width/2+u[11]-x*width)<1e-6&&Math.abs(height/2+u[10]-y*height)<1e-6)
  assert(m.br_lane_bind(0))
  const digest=createHash('sha256')
  let center=0,ring=0
  for(let k=0;k<6;k++){
    const band=k>>1
    u.set([band,[45,420,2200][band],[420,2200,14000][band]],23)
    u[38]=6
    new Float64Array(m.memory.buffer,m.ss_brot_uniforms_ptr(),64).set(u)
    const ptr=m.br_lane_field(k,0,n,0)
    assert(ptr)
    const field=new Float32Array(m.memory.buffer,ptr,n)
    field.fill(0)
    const lo=a.metroSeedBase^0x9e3779b1^Math.imul(k+1,0x85ebca6b)
    const hi=Math.imul(band+7,0xc2b2ae35)^Math.imul(13,0x27d4eb2f)^Math.imul(k+3,0x165667b1)
    assert(m.ss_brot_metro_accumulate(band,[52000,32000,12000][band],lo,hi)>0)
    digest.update(field)
    if(band===1)for(let j=0;j<n;j++)if(field[j]){
      const r=Math.hypot(j%width-x*width,Math.floor(j/width)-y*height)
      if(r<20)center+=field[j]
      if(r>=80&&r<120)ring+=field[j]
    }
  }
  assert(ring>0&&center*20>2*ring,'stationary image lost')
  assert.equal(m.memory.buffer.byteLength,bytes)
  return digest.digest('hex')
}
for(const [family,x] of [['nebulabrot',.58],['buddhabrot',.42]]){
  history.state=null
  const a=await open(),c=a.computer
  a.setPaused(true);c.due();if(!c.ticks)c.advance()
  a.setFamily(family)
  const origin=a.simStep,before=a.curState.slice(),finger=clientY=>({button:0,pointerId:1,pointerType:'touch',clientX:x*width,clientY})
  a.onPointerDown(finger(.46*height));a.tap.t-=500
  c.due=()=>1;c.advance=()=>true
  a.advanceDue();a.onPointerMove(finger(.24*height))
  let held
  for(let i=0;i<5000&&a.log10Zoom<702.25;i++){
    a.advanceDue()
    if(a.log10Zoom>212)assert.equal(a.retainedHistoryBytes,held??=a.retainedHistoryBytes)
  }
  const {anchor,targetX:u,y:v}=a.dive
  a.onPointerUp(finger(.24*height))
  assert(a.log10Zoom>702)
  const pose=a.curState.slice(),steps=a.simStep-origin
  a.stepExact(-steps);assert.deepEqual(a.curState,before)
  a.stepExact(steps);assert.deepEqual(a.curState,pose)
  a.saveEntry()
  const first=image(a,u,v)
  a.dispose();performance.timeOrigin++
  const restored=await open()
  assert.deepEqual(restored.curState,pose)
  const hit=restored.flightTarget(u+3/width,v,rect).anchor
  assert.deepEqual([hit.re,hit.im],[anchor.re,anchor.im])
  assert.equal(image(restored,u,v),first)
  restored.dispose()
  console.log(family,steps,held,first)
}

// a free ray in the other plane must stay in absolute coordinates.
history.state=null
const a=await open()
a.setPaused(true)
a.setView({centerRe:'0',centerIm:'0',log10Zoom:207.98})
const finger=clientY=>({button:0,pointerId:1,pointerType:'touch',clientX:.58*width,clientY})
a.onPointerDown(finger(.46*height));a.tap.t-=500
a.computer.due=()=>1;a.computer.advance=()=>true
a.advanceDue();a.onPointerMove(finger(.24*height))
for(let i=0;i<20;i++){
  a.advanceDue()
  const {targetX,y,anchor}=a.dive,p=a.pointAt(targetX,y)
  assert.deepEqual([p.re,p.im],[anchor.re,anchor.im])
}
assert(a.log10Zoom>208)
a.dispose()

// leave an acquired filament and press again beyond the old 450-bit gate.
// include all seven second grips that stopped near 210 in the late search.
for(const [depth,x] of [[140,.66],[169,.66],[170,.56],[170,.66],[170,.74],[171,.56],[171,.66],[171,.74]]){
  history.state=null
  const a=await open(),c=a.computer
  a.setPaused(true);c.due();if(!c.ticks)c.advance()
  c.due=()=>1;c.advance=()=>true
  const start=a.simStep,before=a.curState.slice()
  function hold(x,y,until){
    const finger=t=>({button:0,pointerId:1,pointerType:'touch',clientX:x*width,clientY:t*height})
    a.onPointerDown(finger(y));a.tap.t-=500;a.advanceDue()
    a.onPointerMove(finger(y-.22))
    for(let i=0;i<5000&&a.log10Zoom<until;i++){
      const prior=a.log10Zoom
      a.advanceDue()
      assert(a.log10Zoom>prior,'stalled at '+prior)
    }
    const {anchor,targetX:u,y:v,follow}=a.dive
    a.onPointerUp(finger(y-.22))
    assert(a.log10Zoom>until-.2&&!follow)
    const p=a.pointAt(u,v)
    assert.deepEqual([p.re,p.im],[anchor.re,anchor.im])
    return {u,v,anchor}
  }
  const first=hold(.65,.45,depth),{u,v,anchor}=hold(x,.47,702.25)
  assert(anchor.log>depth&&anchor.log<depth+5)
  assert.notEqual(anchor.re,first.anchor.re)
  const pose=a.curState.slice(),steps=a.simStep-start
  function sample(b){
    const values=[]
    for(let i=-3;i<=3;i++){
      const p=b.probePixel(u+i/width,v)
      assert(p.escaped&&p.iter>5000)
      values.push(p.iter)
    }
    assert(new Set(values).size>2)
    assert.equal(b.visit.ex.memory.buffer.byteLength,bytes)
    return values
  }
  const orders=sample(a)
  a.stepExact(-steps);assert.deepEqual(a.curState,before)
  a.stepExact(steps);assert.deepEqual(a.curState,pose)
  a.saveEntry();a.dispose();performance.timeOrigin++
  const b=await open(),hit=b.flightTarget(u+3/width,v,rect).anchor
  assert.deepEqual(b.curState,pose)
  assert.deepEqual([hit.re,hit.im],[anchor.re,anchor.im])
  assert.deepEqual(sample(b),orders)
  b.setPaused(true)
  b.computer.due=()=>1;b.computer.advance=()=>true
  const finger=(dx,dy)=>({button:0,pointerId:1,pointerType:'touch',clientX:u*width+3+dx,clientY:(v+dy)*height})
  b.onPointerDown(finger(0,0));b.tap.t-=500;b.advanceDue()
  const from=b.simStep-1
  for(const dx of [14,-21,29]){
    b.onPointerMove(finger(dx,-.22))
    for(let j=0;j<100;j++){
      b.advanceDue()
      const d=b.dive,p=b.pointAt(d.targetX,d.y)
      assert.deepEqual([p.re,p.im],[anchor.re,anchor.im])
    }
  }
  const {targetX:tx,y:ty}=b.dive
  b.onPointerUp(finger(29,-.22))
  const p=b.pointAt(tx,ty)
  assert.deepEqual([p.re,p.im],[anchor.re,anchor.im])
  assert(b.log10Zoom>740)
  const end=b.curState.slice(),extra=b.simStep-from
  b.stepExact(-extra);assert.deepEqual(b.curState,pose)
  b.stepExact(extra);assert.deepEqual(b.curState,end)
  b.dispose()
  for(const type of ['pointermove','pointerup','pointercancel','pagehide','resize'])
    assert.equal(getEventListeners(window,type).length,0,type)
  console.log('second filament',depth,x,steps,extra,orders.join('/'))
}

// Lift while the previous turn still has a non-repeating approach.
// Probe the same rays after signed travel and a completely cold reopen.
for(const [lift,steep] of [[276.88,false],[209.5,false],[208.02,true],[209.5,true],[191.22,true]]){
  history.state=null
  Object.assign(rect,{width:430,height:931,bottom:931})
  window.devicePixelRatio=3
  globalThis.innerHeight=rect.height
  const a=await open(),c=a.computer
  a.setPaused(true);c.due();if(!c.ticks)c.advance()
  c.due=()=>1;c.advance=()=>true;c.untilNextTick=()=>0
  const addresses=[],visits=[]
  const point=(x,y)=>({button:0,pointerId:1,pointerType:'touch',clientX:x,clientY:y})
  function sample(b){
    return [[.23,.29],[.5,.5],[.57,.47],[.66,.65]].map(([x,y])=>{
      const p=b.probePixel(x,y)
      assert(p.escaped)
      return p.iter
    })
  }
  const earlier=lift===191.22
  const approach=earlier?[[279,420,lift,145],[284,438,352,135]]:steep?[[279,420,170.11,145],[284,438,lift,135]]:[
    [249,428,40,2,250],[245,431,54,4],[245,431,60.08,1,246],
    [279,420,166.61,100],[284,438,170.11,5,285],[284,438,lift,104],
  ]
  for(const [x,y,zoom,rise,end=x] of [...approach,
    ...(earlier?[]:[[255,451,steep?352:283.19,180,254]]),[307,535,501,180,310],[252,437,715,150,246],
  ]){
    a.onPointerDown(point(x,y));a.tap.t-=500;a.advanceDue()
    a.onPointerMove(point(end,y-rise))
    for(let i=0;i<3000&&a.log10Zoom<zoom;i++){
      const prev=a.log10Zoom
      a.advanceDue()
      assert(a.log10Zoom>prev,'stalled after lift at '+prev)
    }
    const {anchor,targetX:u,y:v}=a.dive
    a.onPointerUp(point(end,y-rise))
    assert(a.log10Zoom>=zoom-.2)
    if(zoom<lift)continue
    const hit=a.pointAt(u,v)
    assert.deepEqual([hit.re,hit.im],[anchor.re,anchor.im])
    addresses.push([hit.re,hit.im].join(','))
    visits.push([a.simStep,a.curState.slice(),sample(a)])
  }
  assert.equal(new Set(addresses).size,4)
  for(const [at,words,orders] of [...visits.slice(0,-1).reverse(),...visits.slice(1)]){
    a.stepExact(at-a.simStep)
    assert.deepEqual(a.curState,words)
    assert.deepEqual(sample(a),orders)
  }
  a.saveEntry();a.dispose();performance.timeOrigin++
  const b=await open()
  assert.deepEqual(b.curState,visits.at(-1)[1])
  assert.deepEqual(sample(b),visits.at(-1)[2])
  assert.equal(b.visit.ex.memory.buffer.byteLength,bytes)
  // Fresh outward pinches take the signed point back to its parent.
  // Check both sides of the boundary where the scaled camera ends.
  const deep=b.simStep
  for(const z of [714,580,509,501,500,475,420,362,338,298,289,282,281,278,276,259,217,209,208.01,208,200,184,120,96,60,35.5]){
    b.zoomAt(.51,.47,10**(z-b.log10Zoom))
    assert(Math.abs(b.log10Zoom-z)<1e-7)
    const order=[[.5,.5],[.31,.3],[.68,.6],[.1,.7],[.88,.19]].map(([x,y])=>b.probePixel(x,y).iter)
    assert(new Set(order).size>=3,'lost detail at '+z)
  }
  const wide=b.curState.slice(),travel=b.simStep-deep
  b.stepExact(-travel);assert.deepEqual(b.curState,visits.at(-1)[1])
  b.stepExact(travel);assert.deepEqual(b.curState,wide)
  b.dispose()
  console.log('four distinct returns after lift',lift,steep?'steep':'long',visits.map(x=>x[2]))
}

// interrupt the pre-chart flight. a new grip can be far from the old
// eye. reopen after every selection and walk the same anchors both ways.
for(const z of [201,207.5,208]){
  history.state=null
  Object.assign(rect,{width:430,height:931,bottom:931})
  window.devicePixelRatio=3;globalThis.innerHeight=rect.height
  let a=await open()
  const saved=[]
  const point=(x,y)=>({button:0,pointerId:1,pointerType:'touch',clientX:x,clientY:y})
  const sample=b=>[.31,.50,.67,.79].map(x=>b.probePixel(x,.47).iter)
  function hold(x,y,to,rise){
    const c=a.computer
    a.setPaused(true);c.due();if(!c.ticks)c.advance()
    c.due=()=>1;c.advance=()=>true;c.untilNextTick=()=>0
    a.onPointerDown(point(x,y));a.tap.t-=500;a.advanceDue()
    a.onPointerMove(point(x,y-rise))
    for(let i=0;i<2000&&a.log10Zoom<to;i++)a.advanceDue()
    const {anchor,targetX:u,y:v,follow}=a.dive
    a.onPointerUp(point(x,y-rise))
    assert(a.log10Zoom>=to&&!follow,'stalled at '+a.log10Zoom)
    if(to>208){
      const p=a.pointAt(u,v)
      assert.deepEqual([p.re,p.im],[anchor.re,anchor.im])
    }
    return [u,v]
  }
  hold(279,420,191.22,145)
  const [u,v]=hold(284,438,z-.12,135)
  a.zoomAt(u,v,10**(z-a.log10Zoom))
  assert.equal(a.log10Zoom,z)
  assert(!a.getSnapshot().centerRe.startsWith('m.'))
  const grips=z===208?13:2
  for(let i=0;i<=grips;i++){
    if(i)hold(...[[284,438],[215,480],[307,535],[252,437]][(z===208?i-1:i)%4],204+i*18,135)
    const pose=a.curState.slice(),orders=sample(a)
    saved.push([a.simStep,pose,orders])
    a.saveEntry();a.dispose();performance.timeOrigin++
    a=await open()
    assert.deepEqual(a.curState,pose)
    assert.deepEqual(sample(a),orders)
    assert.equal(a.visit.ex.memory.buffer.byteLength,bytes)
  }
  for(const [step,pose,orders] of [...saved.slice().reverse(),...saved.slice(1)]){
    a.stepExact(step-a.simStep)
    assert.deepEqual(a.curState,pose)
    assert.deepEqual(sample(a),orders)
  }
  a.dispose()
  console.log('cold handoffs',z,grips)
}
