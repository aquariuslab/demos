import {webkit,chromium} from 'playwright-core'
import {escapeIterFixed,parseFixed} from './verify_brot.mjs'
import {strict as A} from 'node:assert'
// Optional browser test. Capture straight from the framebuffer, before
// compositing. The first run exposes iteration counts. BEAUTY=1 exercises
// the unmodified production shader and compares the full RGBA digests.
const b=process.env.CHROMIUM ? await chromium.launch({executablePath:process.env.CHROMIUM}) : await webkit.launch()
const url=process.env.AQ_URL ?? 'http://127.0.0.1:4183/'
const instrument=!process.env.BEAUTY
try{
 const p=await b.newPage({viewport:{width:390,height:661},screen:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 p.on('pageerror',e=>console.log(e.message.slice(0,160)))
 await p.addInitScript(debug=>{
  Object.defineProperties(screen,{width:{value:390},height:{value:844}})
  window.counts=[]
  const g=WebGL2RenderingContext.prototype
  const shader=g.shaderSource,draw=g.drawArrays,uniform=g.uniform4fv
  g.shaderSource=function(a,s){
   if(debug&&s.includes('int shadeIt=i;')){
    s=s.replace('int shadeIt=i;', 'pixel=vec4(float(i&255)/255.,float((i>>8)&255)/255.,1.,1.);return; int shadeIt=i;')
   }
   return shader.call(this,a,s)
  }
  g.uniform4fv=function(loc,v,...r){
   if(this.canvas.id==='brot-viewport'&&v.length===128)this.sample=[v[6],v[89],v[22],v[19]]
   return uniform.call(this,loc,v,...r)
  }
  g.drawArrays=function(...args){
    const ret=draw.apply(this,args)
    if(this.canvas.id==='brot-viewport'&&this.sample){
      const W=this.drawingBufferWidth,H=this.drawingBufferHeight
      const app=window.__aquariusBrot
      const moving=!!app && (app.pointerDown || performance.now()<app.interactionActiveUntilMs)
      const data=[]
      {
       const buf=new Uint8Array(W*H*4)
       this.readPixels(0,0,W,H,this.RGBA,this.UNSIGNED_BYTE,buf)
       if(!debug){
        const record={t:performance.now(),u:this.sample,W,H,moving,data}
        counts.push(record)
        record.pending=crypto.subtle.digest("SHA-256",buf).then(d=>{
         record.hash=Array.from(new Uint8Array(d),b=>b.toString(16).padStart(2,"0")).join("")
         delete record.pending
        })
        return ret
       }
       for(let y=0;y<5;y++)for(let x=0;x<6;x++){
        const at=4*((H-1-Math.floor((y+.5)/5*H))*W+Math.floor((x+.5)/6*W))
        data.push(buf[at+2]?buf[at]+256*buf[at+1]:-1)
       }
      }
      counts.push({t:performance.now(),u:this.sample,W,H,moving,data})
    }
    return ret
  }
 },instrument)
 await p.goto(url,{waitUntil:'domcontentloaded',timeout:120000})
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().framesRendered>0,undefined,{timeout:100000})
 const start=await p.evaluate(()=>{const a=window.a=window.__aquariusBrot;a.setPaused(true);a.setLandmark('mandelbrot_deep_1e35');return [a.stateDigest(),String(a.centerReQ),String(a.centerImQ)]})
 const list=[35.5,40,50,60,62,70,80,90,100,110,120,154.9,155.1,164,180,199,206]
 let bad=0
 for(const depth of list){
  const x=await p.evaluate(d=>{const v=a.getSnapshot().log10Zoom;if(v!==d)a.zoomAt(.5,.5,10**(d-v));return [a.getSnapshot().log10Zoom,String(a.centerReQ),String(a.centerImQ)]},depth)
  A.ok(Math.abs(x[0]-depth)<1e-8);A.deepEqual(x.slice(1),start.slice(1))
  await p.waitForFunction(d=>counts.some(f=>Math.abs(f.u[0]-d)<.0001 && f.u[1]===1),depth)
  const result=await p.evaluate(async d=>{
    const s=a.getSnapshot();const plates=counts.filter(f=>Math.abs(f.u[0]-d)<.0001)
    await Promise.all(plates.map(f=>f.pending))
    const probes=[]
    for(let j=0;j<5;j++)for(let i=0;i<6;i++){
     const o=a.probePixel((i+.5)/6,(j+.5)/5);probes.push({re:String(o.re),im:String(o.im),it:o.escaped?o.iter:-1})
    }
    return {plates, count:counts.length,probes,iter:s.maxIter,rendered:s.framesRendered,stage:s.brotStage,last:counts.at(-1)?.u}
  },depth)
  const ref=result.probes.map(q=>{const v=escapeIterFixed(parseFixed(q.re,882),parseFixed(q.im,882),882,result.iter);return v.escaped?v.iter:-1})
  const diff=it=>it.flatMap((v,i)=>v!==ref[i]?[[i,v,ref[i]]]:[])
  const c=diff(result.probes.map(q=>q.it))
  const reports=result.plates.map(f=>[f.u[1],f.u[2],diff(f.data)])
  console.log(depth,'frames',result.rendered,'draws',result.count,'native misses',JSON.stringify(c.slice(0,4)),'optical',JSON.stringify(reports).slice(0,170),result.last)
  // A live grip and the held coordinate both require the refined lens.
  A.ok(result.plates.length && result.plates.every(f=>f.u[1]===1),'full optics at '+depth)
  if(depth!==list[0])A.ok(result.plates.some(f=>f.moving),'observed while moving at '+depth)
  if(instrument&&(!reports.length||reports.some(f=>f[2].length)||c.length))bad++
  for(const f of result.plates)A.deepEqual([f.W,f.H],[1170,2532])
  if(!instrument){
   A.ok(result.plates.at(-1)?.hash,'full frame')
   console.log('image',depth,result.plates.at(-1).hash)
  }
 }
 const restore=async (depth,n)=>{
  const before=await p.evaluate(()=>counts.length)
  const digest=await p.evaluate(n=>{a.stepExact(n);return a.stateDigest()},n)
  await p.waitForFunction(({depth,before})=>counts.length>before&&Math.abs(counts.at(-1).u[0]-depth)<.0001,{depth,before},{timeout:5000})
  await p.waitForFunction(()=>counts.at(-1)?.u[1]===1)
  if(!instrument){
    const x=await p.evaluate(async({before,depth})=>{
      const f=counts.at(-1); await f.pending
      const match=counts.slice(0,before).filter(o=>Math.abs(o.u[0]-depth)<.0001).at(-1)
      return [match.hash,f.hash]
    },{before,depth})
    console.log('pixel replay',depth,...x); A.equal(x[0],x[1])
  }
  return digest
 }
 const state=[await p.evaluate(()=>a.stateDigest()),await restore(list[0],1-list.length),await restore(list.at(-1),list.length-1)]
 A.equal(state[0],state[2]);A.equal(state[1],start[0])
 console.log('replay',state,'bad depths',bad)
 if(bad)process.exitCode=1
}finally{await b.close()}
