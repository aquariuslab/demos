import {webkit,chromium} from 'playwright-core'
import assert from 'node:assert/strict'
// Revisit a changed past from beyond the five second native ring, then
// cross more births than fit in either optical input window.
const engine=process.env.CHROMIUM?'chromium':'webkit'
{
const b=engine==='webkit'?await webkit.launch():await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=metal']})
try{
for(const shared of process.env.AQ_SITE ? [true]:[true,false]){
 const page=await b.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,isMobile:true,hasTouch:true})
 const errors=[]
 page.on('pageerror',e=>errors.push(e.message.slice(0,120)))
 if(!shared)await page.addInitScript(()=>{Object.defineProperty(window,'SharedArrayBuffer',{value:undefined});Object.defineProperty(window,'crossOriginIsolated',{value:false})})
 await page.goto(process.env.AQ_URL??'http://127.0.0.1:4185/',{waitUntil:'domcontentloaded'})
 if(process.env.AQ_SITE)await page.locator('.aq-launch a[href="/beach/"]').tap()
 await page.waitForFunction(()=>window.__aquariusBeach?.getSnapshot().framesRendered>0)
 if(process.env.AQ_SITE)assert.ok(await page.evaluate(()=>window.__aquariusStage?.memory===window.__aquariusBeach.pool.queryEx.memory))
 const receipts=await page.evaluate(async()=>{
   const a=window.__aquariusBeach,p=a.pool,checks=[]
   a.setPaused(true)
   const digest=async bytes=>Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',bytes)),b=>b.toString(16).padStart(2,'0')).join('')
   async function seek(t){
     await a.seekTime(t/120)
     let s=a.getSnapshot()
     if(s.simStep!==t)throw Error('step '+s.simStep+' vs '+t)
     const v=p.sharedRec?new Uint8Array(p.sharedRec,p.recOffsets[p.latRecSlot&1],4194304):p.latestRecCopy
     checks.push({t,h:s.latticeDigest,img:await digest(v.slice()),depth:p.depthAt(2,-3.55),fp:s.footprintsCount,mem:p.queryEx.memory.buffer.byteLength})
   }
   await seek(630);await seek(637);await seek(1111);await seek(1200)
   await seek(637)
   if(!a.pressFootprint(2,-3.55))throw Error('press')
   await seek(637);await seek(1111);await seek(1200)
   await seek(1900);await seek(1200)
   await seek(630);await seek(637);await seek(1200)
   await seek(643)
   for(let j=0;j<18;j++){
     const tick=644+4*j
     await a.seekTime(tick/120)
     a.pressFootprint(-2+.14*j,-2.8+.07*(j%7))
     if(j<13)a.dropSplash(-.2+.16*j,2.4+.08*(j%3))
     await a.seekTime(tick/120)
   }
   await seek(741)
   await seek(1500)
   await seek(741)
   await seek(630)
   await seek(741)
   return checks
 })
 console.log(engine,shared,JSON.stringify(receipts),JSON.stringify(errors))
 assert.deepEqual(errors,[])
 assert.equal(receipts[14].fp,22)
 const state=i=>[receipts[i].h,receipts[i].img]
 assert.notDeepEqual(state(3),state(7))
 for(const [x,y] of [[0,10],[5,11],[7,9],[7,12],[14,16],[14,18]])assert.deepEqual(state(x),state(y),engine+' '+shared+' tick '+receipts[x].t+' at '+x+' and '+y)
 if(process.env.AQ_SITE)assert.equal(await page.evaluate(()=>window.__aquariusStage.memory.buffer.byteLength),50331648)
 await page.close()
}
}finally{await b.close()}
}
