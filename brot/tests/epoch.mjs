// An input in negative time may replace later choices. Every word at
// or before the branch must agree with the original walk in both directions.
import {webkit,chromium} from 'playwright-core'
import assert from 'node:assert/strict'
const b=process.env.CHROMIUM ? await chromium.launch({executablePath:process.env.CHROMIUM}) : await webkit.launch()
try {
 const p=await b.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,isMobile:true,hasTouch:true})
 await p.goto(process.env.AQ_URL || 'http://127.0.0.1:4183/',{waitUntil:'domcontentloaded'})
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().framesRendered>0)
 const rows=await p.evaluate(()=>{
  const a=window.__aquariusBrot
  a.setPaused(true)
  const seek=t=>a.stepExact(t-a.simStep)
  const snap=()=>({words:a.curState.slice(),hash:a.stateDigest()})
  const equals=s=>s.hash===a.stateDigest()&&s.words.every((v,i)=>v===a.curState[i])
  const original=[]
  seek(0)
  for(let i=0;i<=1024;i++){seek(-i);original.push(snap())}
  const tap=(x,y)=>{
   for(let j=0;j<2;j++)for(const type of ['pointerdown','pointerup'])
    a.brotCanvas.dispatchEvent(new PointerEvent(type,{bubbles:true,button:0,pointerId:1,
      pointerType:'touch',clientX:x,clientY:y,buttons:type==='pointerdown'?1:0}))
  }
  const walk=(at,edit,x,y)=>{
   seek(-at)
   if(edit)tap(x,y)
   if(a.simStep!==-at+Number(edit))throw Error('gesture')
   const future=snap()
   seek(-at)
   let backward=0,forward=0
   const different=new Set()
   const differs=i=>{
    const s=original[i]
    if(equals(s))return 0
    s.words.forEach((v,j)=>{if(v!==a.curState[j])different.add(j)})
    return 1
   }
   for(let i=at;i<=1024;i++){seek(-i);backward+=differs(i)}
   for(let i=1024;i>=at;i--){seek(-i);forward+=differs(i)}
   if(edit)a.stepExact(1)
   const replay=equals(future)
   seek(-4096)
   seek(-at+Number(edit))
   return {at,edit,backward,forward,words:[...different],replay,cold:equals(future)}
  }
  return [walk(19,false),walk(19,true,170,381),walk(83,true,242,416)]
 })
 console.log(JSON.stringify(rows))
 assert.ok(rows.every(r=>!r.backward&&!r.forward&&r.replay&&r.cold))
 console.log('PASS unchanged past at both forks, forward and reverse')
} finally {await b.close()}
