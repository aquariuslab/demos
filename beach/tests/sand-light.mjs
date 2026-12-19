// Run on a preview. Compare each reused intersection with a direct solve
// on exactly the same field and address. Only this test reads back color.
import {chromium,webkit} from 'playwright-core'
import {strict as assert} from 'node:assert'
const browser=process.env.CHROMIUM
  ?await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=metal']})
  :await webkit.launch()
try{
  const page=await browser.newPage({viewport:{width:390,height:844},deviceScaleFactor:2,isMobile:true,hasTouch:true})
  const errors=[]
  page.on('pageerror',e=>errors.push(e.message))
  await page.addInitScript(()=>{
    const g=WebGL2RenderingContext.prototype
    const locate=g.getUniformLocation,set=g.uniform1i,draw=g.drawArrays
    const flags=new WeakSet(),enabled=new WeakMap()
    const log=window.sandTest={direct:0,compared:0,different:0}
    g.getUniformLocation=function(p,n){
      const u=locate.call(this,p,n)
      if(u&&n==='reuseSand')flags.add(u)
      return u
    }
    g.uniform1i=function(u,n){
      if(flags.has(u))enabled.set(this,n?u:null)
      return set.call(this,u,n)
    }
    g.drawArrays=function(...args){
      const value=draw.apply(this,args)
      const flag=enabled.get(this)
      if(!enabled.has(this))return value
      if(!flag){log.direct++;return value}
      if(this.getParameter(this.FRAMEBUFFER_BINDING))return value
      const read=()=>{
        const w=this.drawingBufferWidth,h=this.drawingBufferHeight
        const bytes=new Uint8Array(4*w*h)
        this.readPixels(0,0,w,h,this.RGBA,this.UNSIGNED_BYTE,bytes)
        return bytes
      }
      const a=read()
      set.call(this,flag,0)
      draw.apply(this,args)
      set.call(this,flag,1)
      const b=read()
      for(let i=0;i<a.length;i++)if(a[i]!==b[i])log.different++
      log.compared++
      return value
    }
  })
  await page.goto(process.env.AQ_URL||'http://127.0.0.1:4511/')
  await page.waitForFunction(()=>window.__aquariusBeach?.getSnapshot().framesRendered>1)
  const result=await page.evaluate(async()=>{
    const a=window.__aquariusBeach
    a.setPaused(true)
    a.setSunTime(720)
    a.setCameraView({yaw:.36,pitch:-.145,camY:1.68})
    const at=async tick=>{
      await a.seekTime(tick/120)
      await a.waitForSettledStage2(6000)
      return a.getSnapshot().plateDigest
    }
    await at(630)
    // A receding print crosses the mound. Distant prints also fade.
    a.pressFootprint(-3.98,-5.89,.32,.14)
    a.pressFootprint(-4.25578,-5.989806,.354,-.137)
    await a.waitForSettledStage2(6000)
    const first=await at(645)
    await at(657)
    a.setCameraView({yaw:.24})
    await at(665)
    await at(670)
    a.setCameraView({yaw:.36})
    await at(629)
    return {first,again:await at(645),...window.sandTest}
  })
  assert.deepEqual(errors,[])
  assert.equal(result.first,result.again)
  assert.ok(result.direct>0 && result.compared>=2,JSON.stringify(result))
  assert.equal(result.different,0)
  console.log(result)
}finally{await browser.close()}
