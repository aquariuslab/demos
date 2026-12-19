import {webkit,chromium} from 'playwright-core'
import A from 'node:assert/strict'
// Run with AQ_URL pointing to the local preview root or /brot/.
const url=new URL(process.env.AQ_URL||'http://127.0.0.1:4183/')
if(!['localhost','127.0.0.1'].includes(url.hostname))throw Error('Local preview only')
const which=process.env.CHROMIUM?'brave':'wk'
// Independent signed fixed-point reference using only the address exposed at the touch.
function iterate(point,cr,ci,bits) {
 const unit=1n<<bits
 function fixed(s){
  const [integer,d='']=s.replace(/^-/,'').split('.')
  return (s.startsWith('-')?-1n:1n)*BigInt(integer+d)*unit/10n**BigInt(d.length)
 }
 let x=fixed(point.re),y=fixed(point.im),u=fixed(String(cr)),v=fixed(String(ci))
 for(let step=0; step<768; step++){
  const a=x*x,b=y*y
  if(a+b>4n*unit*unit)return step
  const ny=2n*x*y/unit+v
  x=(a-b)/unit+u
  y=ny
 }
 return 768
}
const b=which==='wk'?await webkit.launch():await chromium.launch({executablePath:process.env.CHROMIUM})
try {
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 p.setDefaultTimeout(25000)
 p.on('pageerror',e=>console.error(e.message))
 await p.goto(url.href)
 if(await p.locator('.aq-launch').count())await p.locator('.aq-launch a[href="/brot/"]').tap()
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().brotStage===2)
 await p.evaluate(()=>{const a=window.__aquariusBrot;a.setPaused(true);a.setFamily('julia')})
 let total=0,wrong=0
 for(const [center,cr] of [['1',0],['1.5',-.75]]){
  for(const depth of [2.24,2.26,12,14,16,35,100,180,209]){
   const sample=await p.evaluate(([center,cr,depth])=>{
    const a=window.__aquariusBrot,w=a.backingW,h=a.backingH
    if(w!==1170||h!==2532||(window.__aquariusStage&&a.pool.mainEx.memory!==window.__aquariusStage.memory))throw Error('stage')
    a.setView({centerRe:center,centerIm:'0',juliaRe:cr,juliaIm:0,log10Zoom:depth,maxIter:768})
    const actual=a.buildFrameInput(false)
    if(actual.log10Zoom!==depth)throw Error('wrong scale '+actual.log10Zoom)
    const state=a.stateDigest()
    const points=[4,583,584,585,586,1165].map(x=>a.probePixel((x+.5)/w,1265.5/h))
    if(state!==a.stateDigest())throw Error('observation changed state')
    return points
   },[center,cr,depth])
   const got=sample.map(q=>q.iter)
   const expected=sample.map(q=>iterate(q,cr,0,896n))
   A.deepEqual(expected,sample.map(q=>iterate(q,cr,0,1344n)))
   const diff=sample.filter((q,i)=>q.iter!==expected[i]||q.escaped!==(expected[i]<768)).length
   total+=sample.length;wrong+=diff
   console.log(JSON.stringify({which,center,cr,depth,got,expected,diff}))
  }
 }
 console.log(JSON.stringify({total,wrong}))
 A.equal(wrong,0)
} finally {await b.close()}
