// Compare the ray at a touch with the actual pixel before surface shading.
// AQ_URL supplies a preview. CHROMIUM optionally selects another browser.
import {webkit,chromium} from 'playwright-core'
import {strict as A} from 'node:assert'
const browser=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM}):await webkit.launch()
const url=process.env.AQ_URL||'http://127.0.0.1:4511/'
try{
 for(const fixture of [true,false]){
 const p=await browser.newPage({viewport:{width:390,height:844},deviceScaleFactor:3,isMobile:true,hasTouch:true})
 const errors=[]
 p.on('pageerror',e=>errors.push(e.message))
 await p.addInitScript(instrument=>{
   const g=WebGL2RenderingContext.prototype,source=g.shaderSource,draw=g.drawArrays
   window.raw=null
   g.shaderSource=function(s,v){
    if(instrument && v.includes('outC=coast(')){
      v=v.replace('outC=coast(ro,rd,t,p,lat,bh,wh);',
        'float mm=floor(t*1000.+.5);pixel=vec4(mod(mm,256.),floor(mm/256.),wh>bh&&lat.y>=.0015?2.:1.,255.)/255.;return;')
    }
    return source.call(this,s,v)
   }
   g.drawArrays=function(...args){
    const result=draw.apply(this,args)
    if(instrument&&this.canvas.id==='beach-viewport'&&!this.getParameter(this.FRAMEBUFFER_BINDING)){
     const w=this.drawingBufferWidth,h=this.drawingBufferHeight
     window.raw=new Uint8Array(w*h*4)
     this.readPixels(0,0,w,h,this.RGBA,this.UNSIGNED_BYTE,raw)
    }
    return result
   }
 },fixture)
 await p.goto(url,{waitUntil:'domcontentloaded',timeout:90000})
 await p.waitForFunction(()=>window.__aquariusBeach?.getSnapshot().framesRendered)
 await p.evaluate(async()=>{
   const a=window.a=window.__aquariusBeach
   a.setPaused(true)
   window.seek=async t=>{await a.seekTime(t/120);await new Promise(r=>setTimeout(r,175))}
   window.info=()=>{const s=a.getSnapshot();return [s.latticeDigest,s.footprintsCount,s.ripplesCount,s.simStep]}
   await seek(630);await seek(637)
 })
 if(fixture){
   // Reproduce the old placement solely to match the reference lattice.
   const source=await p.evaluate(()=>{
     const opt=a.pool.optics,orig=opt.pick
     opt.pick=()=>null
     try{return a.interactAt(73/390,386/844)}finally{opt.pick=orig}
   })
   console.log('reference print',source)
 }else await p.touchscreen.tap(73,386)
 await p.evaluate(()=>seek(637))
 for(const t of [637,860]){
   if(t===860)await p.evaluate(()=>seek(860))
   const r=await p.evaluate(fixture=>{
    const opt=a.pool.optics,before=opt.submitted
    const one=(x,y)=>a.pickSurface(x/390,y/844)
    const hit=one(55,380)
    const out={hit,info:info(),n:0,kinds:0,far:0,max:0,miss:0,first:null}
    if(fixture){
     const gl=opt.gl,U=gl.getUniform(opt.program,opt.params)
     const start=performance.now()
     for(let y=330;y<=570;y+=10)for(let x=15;x<=375;x+=10){
      const i=4*((2531-3*y)*1170+3*x)
      const expected=raw[i+2],mm=raw[i]+256*raw[i+1]
      const r=one(x+1/6,y+1/6)
      if(!r.hitKind)out.miss++
      if(r.hitKind!==expected){out.kinds++;out.first??={x,y,expected,r}}
      const err=Math.abs(mm-1000*Math.hypot(r.x-U[0],r.y-U[1],r.z-U[2]))
      if(err>1)out.far++
      out.max=Math.max(out.max,err)
      out.n++
     }
     out.ms=performance.now()-start
     out.gl=gl.getError()
    }
    out.frames=opt.submitted-before
    return out
   },fixture)
   console.log(fixture,t,JSON.stringify(r))
   if(fixture){
     A.equal(r.n,925);A.equal(r.kinds,0);A.equal(r.far,0);A.equal(r.gl,0)
     if(t===860)A.equal(r.info[0],'49577aeb63035214')
   }
   A.equal(r.frames,0);A.equal(r.hit.hitKind,t===860?2:1)
 }
 const before=await p.evaluate(()=>info())
 await p.touchscreen.tap(55,380)
 await p.waitForTimeout(190)
 const after=await p.evaluate(()=>info())
 console.log('tap',before,after)
 A.equal(after[1],before[1]);A.equal(after[2],before[2]+1)
 await p.evaluate(async()=>{await seek(859);await seek(860)})
 A.deepEqual(await p.evaluate(()=>info()),after)
 A.deepEqual(errors,[])
 await p.close()
 }
}finally{await browser.close()}
