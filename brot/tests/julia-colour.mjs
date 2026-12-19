import {webkit,chromium} from 'playwright-core'
import A from 'node:assert/strict'
// Run with AQ_URL pointing to the local preview root or /brot/.
const url=new URL(process.env.AQ_URL||'http://127.0.0.1:4183/')
if(!['localhost','127.0.0.1'].includes(url.hostname))throw Error('Local preview only')
const which=process.env.CHROMIUM?'brave':'wk'
const b=which==='wk'?await webkit.launch():await chromium.launch({executablePath:process.env.CHROMIUM})
try {
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 p.setDefaultTimeout(25000)
 p.on('pageerror',e=>console.error(e.message))
 await p.goto(url.href)
 if(await p.locator('.aq-launch').count())await p.locator('.aq-launch a[href="/brot/"]').tap()
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().brotStage===2)
 await p.evaluate(()=>{const a=window.__aquariusBrot;a.setPaused(true);a.setFamily('julia')})
 const poses=[1.751,2.249,2.251,12,14,16,35,35.5,100,120,155,180,209].map(x=>['1',0,0,x,768])
 poses.push(['1',0,0,209,64],['1',0,0,209,768],['1.5',-.75,0,180,768],['1.5',-.75,.125,180,768],['1.5',-.625,.125,180,768],['1.5',-.75,0,180,768])
 const rows=[]
 for(const [idx,pose] of poses.entries()){
  const row=await p.evaluate(async([centerRe,juliaRe,juliaIm,log10Zoom,maxIter])=>{
   const a=window.__aquariusBrot,w=a.backingW,h=a.backingH,pool=a.pool
   const plate=a.brotCtx,gl=plate.gl,data=new Uint8Array(w*h*4),rgba=new Uint32Array(data.buffer)
   const start=performance.now()
   a.setView({centerRe,centerIm:'0',juliaRe,juliaIm,log10Zoom,maxIter})
   const state=a.stateDigest(),n=plate.submitted
   const i=a.buildFrameInput(false)
   if(!pool.renderOrBlit(plate,w,h,i)||plate.submitted<=n)throw Error('not submitted')
   gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,data)
   if(gl.getError()||state!==a.stateDigest())throw Error('observation')
   const ms=performance.now()-start
   let on=0,expected=0,wrong=0,alpha=0,first=[]
   const step=3.36/w*10**(-log10Zoom)
   for(let j=0;j<h;j++)for(let k=0;k<w;k++){
    const colour=rgba[j*w+k],lit=!!(colour&0xffffff)
    on+=lit;alpha+=colour>>>24!==255
    if(!juliaRe&&!juliaIm){
     const x=k+.5-w/2,y=j+.5-h/2
     // For c=0 the norm squares each step. At 768 all exterior
     // points in this test escape. At 64 and 1e209 none can.
     const out=maxIter===768&&2*x+step*(x*x+y*y)>0
     expected+=out
     if(out!==lit){wrong++;if(first.length<3)first.push([k,j,lit])}
    }
   }
   const samples=[4,583,584,585,586,1165].map(x=>rgba[(h-1-1265)*w+x]&0xffffff)
   const sha=[...new Uint8Array(await crypto.subtle.digest('SHA-256',data))].map(x=>x.toString(16).padStart(2,'0')).join('')
   return {w,h,on,expected,wrong,first,alpha,samples,sha,ms,workers:pool.workers.length,epoch:pool.refEpoch,state}
  },pose)
  console.log(JSON.stringify({which,idx,pose,...row}))
  rows.push(row)
 }
 A.ok(rows.every(r=>r.w===1170&&r.h===2532&&!r.alpha&&!r.workers))
 A.equal(rows[12].sha,rows[14].sha)
 A.equal(rows[15].sha,rows[18].sha)
 A.equal(new Set(rows.slice(0,13).map(r=>r.epoch)).size,1)
 A.equal(new Set(rows.slice(15).map(r=>r.epoch)).size,4)
 A.equal(rows.reduce((n,r)=>n+r.wrong,0),0)
} finally {await b.close()}
