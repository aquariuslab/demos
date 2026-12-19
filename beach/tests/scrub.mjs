import {webkit,chromium} from 'playwright-core'
import A from 'node:assert/strict'
// The same touchscreen route must work on the two publication paths.
const base=process.env.AQ_URL ?? 'http://127.0.0.1:4185/'
const agent=process.env.CHROMIUM?'chromium':'webkit'
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM}):await webkit.launch()
try{
for(const shared of [true,false]){
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,deviceScaleFactor:3,hasTouch:true})
 if(!shared)await p.addInitScript(()=>{Object.defineProperty(window,'SharedArrayBuffer',{value:undefined});Object.defineProperty(window,'crossOriginIsolated',{value:false})})
 const errors=[]
 p.on('pageerror',e=>errors.push(e.message))
 await p.goto(base,{waitUntil:'domcontentloaded',timeout:120000})
 await p.waitForFunction(()=>window.__aquariusBeach?.getSnapshot().framesRendered>0,undefined,{timeout:120000})
 await p.evaluate(async()=>{
  const a=window.a=window.__aquariusBeach
  a.setPaused(true)
  window.seek=t=>a.seekTime(t/120)
  window.read=()=>{const s=a.getSnapshot();return {t:s.simStep,h:s.latticeDigest,f:s.footprintsCount,pause:s.paused,scrub:s.scrub,depth:a.pool.depthAt(2.05,-2.65),line:document.querySelector('#reading').innerText}}
  await seek(630);await seek(637)
 })
 const start=await p.evaluate(()=>read())
 await p.touchscreen.tap(73,386)
 const wet=await p.evaluate(async()=>{await seek(860);return read()})
 A.equal(wet.f,start.f+1)
 // The last touched column supplies the local water reading while
 // the clock has the gesture and the sand stays available for building.
 const button=await p.locator('[data-action="time"]').boundingBox()
 A.ok(button)
 const x=button.x+button.width/2,y=button.y+button.height/2
 await p.mouse.move(x,y);await p.mouse.down()
 await p.waitForFunction(()=>!!read().scrub)
 const here=await p.evaluate(()=>read())
 console.log(agent,shared,'start',JSON.stringify(here))
 A.equal(here.t,860);A.ok(here.scrub.depth>0)
 await p.mouse.move(x-115,y,{steps:4})
 await p.waitForFunction(()=>read().t===630)
 const before=await p.evaluate(()=>read())
 console.log('before',JSON.stringify(before))
 A.equal(before.f,start.f);A.notEqual(before.scrub.depth,here.scrub.depth)
 await p.mouse.move(x,y,{steps:7})
 await p.waitForFunction(()=>read().t===860)
 const after=await p.evaluate(()=>read())
 A.equal(after.h,here.h);A.equal(after.scrub.depth,here.scrub.depth);A.equal(after.depth,here.depth)
 await p.mouse.up()
 await p.waitForFunction(()=>!read().scrub&&!a.pool.simBusy)
 A.equal((await p.evaluate(()=>read())).h,wet.h)
 await p.evaluate(()=>a.setPaused(false));await p.waitForTimeout(220)
 await p.mouse.down();await p.waitForFunction(()=>!!read().scrub)
 const from=await p.evaluate(()=>read().t)
 await p.mouse.move(x-70,y)
 await p.mouse.up()
 await p.waitForFunction(()=>!read().pause)
 const released=await p.evaluate(()=>read())
 console.log('release',from,released.t,JSON.stringify(released))
 A.ok(released.t<from)
 await p.waitForTimeout(300);A.ok(await p.evaluate(t=>read().t>t,released.t))
 A.deepEqual(errors,[])
 await p.close()
}
}finally{await b.close()}
