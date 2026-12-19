// Return to a displayed time on a different branch before the next
// callback. Compare an ordinary observation with independent regeneration.
import {chromium,webkit} from 'playwright-core'
import A from 'node:assert/strict'
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=metal']}):await webkit.launch()
try {
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 await p.addInitScript(()=>{
   const get=crypto.getRandomValues.bind(crypto)
   crypto.getRandomValues=x=>{if(x instanceof Uint32Array && x.length===8192){for(let i=0;i<x.length;i++)x[i]=Math.imul(i+7,0x9e3779b9);return x}return get(x)}
 })
 await p.goto(process.env.AQ_URL||'http://127.0.0.1:4181/')
 await p.waitForFunction(()=>window.__aquariusWater?.optics.plate.submitted>0)
 await p.evaluate(()=>{
   const a=window.__aquariusWater
   a.setPaused(true);a.triggerPourImpulse(1.25);a.setPaused(true);a.stepExact(7)
 })
 await p.mouse.move(195,407);await p.mouse.down()
 await p.waitForFunction(()=>window.__aquariusWater?.getSnapshot().heldContact)
 await p.mouse.move(180,407)
 const pin=await p.evaluate(()=>window.__aquariusWater.getSnapshot().heldContact)
 await p.mouse.up()
 await p.evaluate(()=>{const a=window.__aquariusWater;a.setPaused(true);a.stepExact(77)})
 await p.waitForTimeout(500)
 const result=await p.evaluate(({id,shift})=>{
   const a=window.__aquariusWater,o=a.optics,g=o.plate,f=a.fluid
   const equal=(u,v)=>u.length===v.length && u.every((x,i)=>v[i]===x)
   const check=(q,text)=>{if(!q)throw Error(text)}
   function render(clear=false){
     if(clear)o.lastContentKey=''
     const n=g.submitted
     check(a.presentWater(),'observation')
     return g.submitted>n ? g.read().slice() : null
   }
   const before=f.simStep,first=render(true)
   check(first&&first.length===1170*2532*4,'first')
   const phase=a.stateDigest(),key=o.lastContentKey
   const x=f.px.slice(),y=f.py.slice(),z=f.pz.slice()
   function change(delta){
     a.stepExact(-78)
     check(a.setContact(id,delta),'edit')
     a.stepExact(77)
     check(f.simStep===before,'time')
   }
   change(shift+1)
   const second=render(),different=key!==o.lastContentKey,secondDigest=a.stateDigest()
   const fresh=render(true)
   let changed=0,parcels=0
   for(let i=0;i<x.length;i++)if(f.px[i]!==x[i]||f.py[i]!==y[i]||f.pz[i]!==z[i])parcels++
   for(let i=0;i<first.length;i+=4)if(first[i]!==fresh[i]||first[i+1]!==fresh[i+1]||first[i+2]!==fresh[i+2])changed++
   const standby=!render()
   change(shift)
   const again=render()
   return {before,shift,parcels,changed,different,standby,physical:phase!==secondDigest,submitted:!!second,
    exact:!!second&&equal(second,fresh),restored:a.stateDigest()===phase&&!!again&&equal(first,again)}
 },pin)
 console.log(JSON.stringify(result))
 A.ok(result.changed>0&&result.parcels>0&&result.physical&&result.standby)
 A.ok(result.submitted&&result.exact&&result.restored&&result.different)
}finally{await b.close()}
