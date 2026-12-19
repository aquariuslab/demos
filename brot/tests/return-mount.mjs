// Exercise Back and Forward on the mounted route, including a tip that
// exceeds 32 bits and a branch sealed while visiting the interior.
import {webkit,chromium} from 'playwright-core'
import assert from 'node:assert/strict'
const url=new URL(process.env.AQ_URL||'http://127.0.0.1:4528/')
if(!['127.0.0.1','localhost'].includes(url.hostname))throw Error('local preview required')
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=metal']}):await webkit.launch()
try{
 const p=await b.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,isMobile:true,hasTouch:true})
 const errors=[]
 p.on('pageerror',e=>errors.push(e.message.slice(0,150)))
 p.on('console',m=>{if(m.type()==='warning'||m.type()==='error')console.log(m.type(),m.text().slice(0,180))})
 await p.addInitScript(()=>addEventListener('pageshow',e=>window.cacheHit=e.persisted))
 await p.goto(url.href,{waitUntil:'domcontentloaded'})
 const ready=async()=>{
  await p.waitForURL(new URL('/brot/',url).href)
  await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().computerTicks>0 && window.__aquariusBrot?.getSnapshot().framesRendered>0,null,{timeout:9000})
 }
 await p.locator('.aq-launch a[href="/brot/"]').tap()
 await ready()
 // No camera gesture is needed to own the live clock. Back may give
 // WebKit the destination history before the leaving document closes.
 await p.waitForFunction(()=>window.__aquariusBrot.getSnapshot().computerTicks>14)
 const untouched=await p.evaluate(()=>{
   const a=window.__aquariusBrot
   return [a.getSnapshot().simStep,a.computer.clockOrigin]
 })
 await p.goBack({waitUntil:'domcontentloaded'})
 await p.waitForURL(url.href)
 await p.waitForTimeout(325)
 await p.goForward({waitUntil:'domcontentloaded'});await ready()
 const continued=await p.evaluate(()=>{
   const a=window.__aquariusBrot
   return [a.getSnapshot().simStep,a.computer.clockOrigin]
 })
 console.log('untouched',untouched,continued)
 assert.equal(continued[1],untouched[1])
 assert.ok(continued[0]>untouched[0]+10)
 await p.mouse.move(195,422);await p.mouse.down();await p.mouse.move(249,328,{steps:3});await p.mouse.up()
 const seed=await p.evaluate(()=>{
  const a=window.__aquariusBrot
  a.setPaused(true);a.setPalette('aquarius_amber');a.setFamily('julia')
  const pin=()=>({ticket:a.pinFuture(),tick:a.getSnapshot().simStep,digest:a.stateDigest()})
  a.stepExact(8000000000000037)
  const tip=pin()
  a.stepExact(-4000000000000037)
  const mid=pin()
  a.setPalette('obsidian_silver');a.stepExact(77)
  const alt=pin()
  if(!a.openFuture(tip.ticket))throw Error('tip')
  a.stepExact(-4000000000000037)
  return {tip,mid,alt,reading:{family:a.getSnapshot().family,tick:a.getSnapshot().simStep,digest:a.stateDigest(),
   bytes:a.getSnapshot().retainedHistoryBytes,words:[...a.curState]}}
 })
 console.log('at',seed.reading.tick,seed.reading.family,seed.reading.bytes,seed.mid.ticket,seed.alt.ticket,seed.tip.ticket)
 assert.ok(seed.tip.tick>8e15&&seed.reading.tick>4e15)
 await p.goBack({waitUntil:'domcontentloaded'})
 await p.waitForURL(url.href)
 await p.goForward({waitUntil:'domcontentloaded'});await ready()
 const restored=await p.evaluate(()=>{
  const a=window.__aquariusBrot,s=a.getSnapshot(),v=history.state?.aqBrot1
  return {family:s.family,tick:s.simStep,digest:a.stateDigest(),bytes:s.retainedHistoryBytes,words:[...a.curState],
   protocol:!!v,cache:window.cacheHit,typed:v?v.pose.byteLength+v.visit.byteLength+v.clock.lens.byteLength:0}
 })
 const {protocol,cache,typed,...reading}=restored
 console.log('return',reading.tick,reading.family,reading.bytes,{protocol,cache,typed})
 assert.deepEqual(reading,seed.reading)
 for(const target of [seed.alt,seed.mid,seed.tip]){
  const v=await p.evaluate(ticket=>{
   const a=window.__aquariusBrot,ok=a.openFuture(ticket)
   return {ok,tick:a.getSnapshot().simStep,digest:a.stateDigest()}
  },target.ticket)
  assert.deepEqual(v,{ok:true,tick:target.tick,digest:target.digest})
 }
 console.log('all futures matched')
 // Simulate invalid history supplied by an old entry on a new document.
 for(const kind of ['version','length','chain','lens','pose']){
  await p.addInitScript(k=>{
   if(window.location.search!=='?bad='+k)return
   const d=history.state?.aqBrot1
   if(!d)return
   if(k==='version')d.program='obsolete'
   if(k==='length')d.visit[0]++
   if(k==='chain')d.visit[7]=d.visit.length+1
   if(k==='lens')d.clock.lens[0]=NaN
   if(k==='pose')d.pose[53]=123
   history.replaceState({aqBrot1:d},'')
  },kind)
  await p.evaluate(k=>{
   const a=window.__aquariusBrot
   a.setPaused(true);a.setFamily('julia');a.stepExact(1000000);a.pinFuture()
   a.saveEntry()
   history.replaceState(history.state,'','?bad='+k)
  },kind)
  await p.reload({waitUntil:'domcontentloaded'})
  await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().computerTicks>0)
  const v=await p.evaluate(()=>{const a=window.__aquariusBrot
    return [a.getSnapshot().family,a.savedFuture(),!!history.state?.aqBrot1]})
  assert.deepEqual(v,['mandelbrot',0,true])
 }
 assert.deepEqual(errors,[])
 console.log('malformed and obsolete entries rejected')
}finally{await b.close()}
