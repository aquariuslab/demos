// Use the rendered text bounds. The canvas may extend below Safari's toolbar.
import {webkit,chromium} from 'playwright-core'
import assert from 'node:assert/strict'
const browser=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM}):await webkit.launch()
try{
 for(const [width,height,part] of [[402,874,.5],[390,844,.06],[844,390,.94],[390,844,-.2]]){
  const p=await browser.newPage({viewport:{width,height},deviceScaleFactor:3,isMobile:true,hasTouch:true})
  await p.goto(process.env.AQ_URL||'http://127.0.0.1:4183/',{waitUntil:'domcontentloaded'})
  await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().framesRendered>0)
  const start=await p.evaluate(async part=>{
    const a=window.a=window.__aquariusBrot
    a.setPaused(true)
    await document.fonts.ready
    const eye=document.getElementById('spiral-eye')
    const text=document.createRange()
    text.selectNodeContents(eye)
    const r=text.getBoundingClientRect(),b=a.brotCanvas.getBoundingClientRect()
    const x=Math.round(r.left+part*r.width),y=Math.round((r.top+r.bottom)/2)
    window.root=a.pointAt(.5,.5)
    window.free=a.pointAt((x-b.left)/b.width,(y-b.top)/b.height)
    return {x,y,t:a.simStep,h:a.stateDigest()}
  },part)
  await p.mouse.move(start.x,start.y);await p.mouse.down()
  await p.waitForFunction(()=>a.dive&&a.log10Zoom>36)
  const r=await p.evaluate(()=>{
    const d=a.dive,v=a.displayInput(true,false)
    const [dx,dy]=a.offsetAt(d.targetX,d.y,v.log10Zoom)
    return {root:d.anchor.re===root.re && d.anchor.im===root.im,
      free:d.anchor.re===free.re && d.anchor.im===free.im,
      pinned:v.centerReQ+dx===d.anchor.re && v.centerImQ+dy===d.anchor.im,
      dismissed:!document.getElementById('spiral-eye')}
  })
  await p.mouse.up()
  const history=await p.evaluate(({t,h})=>{
   const end=a.stateDigest(),dt=a.simStep-t
   a.stepExact(-dt);const undo=a.stateDigest()===h
   a.stepExact(dt);const replay=a.stateDigest()===end
   return {undo,replay}
  },start)
  console.log(JSON.stringify({width,height,part,...r,...history}))
  assert.ok(r.pinned&&r.dismissed&&history.undo&&history.replay)
  assert.equal(r.root,part>=0);assert.equal(r.free,part<0)
  await p.close()
 }
 console.log('PASS opening prompt, adjacent free selection, exact anchor and return')
}finally{await browser.close()}
