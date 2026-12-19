// Two flights, including a missed reacquisition after moving the eye.
// The invariant is the Q32.736 complex point, including between ticks.
import {webkit, chromium} from 'playwright-core'
import A from 'node:assert/strict'
const b=process.env.CHROMIUM ? await chromium.launch({executablePath:process.env.CHROMIUM}) : await webkit.launch()
try {
  const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
  await p.goto(process.env.AQ_URL ?? 'http://127.0.0.1:4183/',{waitUntil:'domcontentloaded'})
  await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().framesRendered>0)
  const start=await p.evaluate(()=>{
    const a=window.a=window.__aquariusBrot
    a.setPaused(true)
    window.eye=a.pointAt(.5,.5)
    return [a.getSnapshot().simStep,a.stateDigest()]
  })
  for(const log of [35.5,119.5,154.5,199.5,207.95,255.95,1249]){
    await p.evaluate(d=>d>300?a.setView({log10Zoom:d,maxIter:100000}):a.zoomAt(.5,.5,10**(d-a.getSnapshot().log10Zoom)),log)
    await p.mouse.move(195,422); await p.mouse.down()
    await p.waitForFunction(d=>a.getSnapshot().log10Zoom>d+.25,log)
    await p.mouse.move(198,275)
    await p.waitForFunction(d=>a.getSnapshot().log10Zoom>d+1&&Math.abs(a.dive.targetX*390-198)<.00001,log)
    await p.mouse.up()
    const at=await p.evaluate(()=>{
      const box=a.brotCanvas.getBoundingClientRect()
      const near=a.flightTarget(202/390,426/844,box)
      const far=a.flightTarget(224/390,426/844,box)
      const aim=a.pool.aim(224/390,426/844,a.buildFrameInput(true))
      const direct=a.pointAt(aim?.u??224/390,aim?.v??426/844)
      return [near.anchor.re===eye.re && near.anchor.im===eye.im,
        far.follow && far.anchor.re===direct.re && far.anchor.im===direct.im && direct.re!==eye.re,
        near.u*box.width,near.v*box.height]
    })
    A.ok(at[0] && at[1] && Math.abs(at[2]-198)<.00001 && Math.abs(at[3]-422)<.00001)
    await p.mouse.move(202,426);await p.mouse.down()
    await p.waitForFunction(d=>a.dive && a.getSnapshot().log10Zoom>d+5,log)
    const aligned=await p.evaluate(()=>{
      const d=a.dive, q=a.pointAt(d.targetX,d.y), f=a.displayInput(true,false)
      const [dx,dy]=a.offsetAt(d.targetX,d.y,f.log10Zoom)
      return [d.anchor.re===eye.re && d.anchor.im===eye.im,
        q.re===eye.re && q.im===eye.im, f.centerReQ+dx===eye.re && f.centerImQ+dy===eye.im,
        d.targetX*390, d.y*844]
    })
    await p.mouse.up()
    console.log(log,at,aligned)
    A.ok(aligned.slice(0,3).every(Boolean) && Math.abs(aligned[3]-198)<.00001 && Math.abs(aligned[4]-422)<.00001)
    const restored=await p.evaluate(k=>{a.stepExact(k-a.getSnapshot().simStep);return a.stateDigest()},start[0])
    A.equal(restored,start[1])
  }
  console.log('PASS re-entry, off-target precision, steering position, display and rewind')
} finally {await b.close()}
