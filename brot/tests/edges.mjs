import {webkit,chromium} from 'playwright-core'
import {parseFixed,escapeIterFixed} from './verify_brot.mjs'
import {strict as A} from 'node:assert'
// WebKit, or set CHROMIUM to an executable. Fixed regression locations
// are both endpoints of the 25 steepest horizontal neighbours at each
// depth in the central 690-square of the previous 1170-square crop.
// Remove duplicate endpoints and compute every answer independently.
const locations=[
  [35.5,[1056198,1056199,559927,559928,559926,599471,599472,578411,578412,599470,
    875813,875814,682694,682695,687374,687375,1056200,1023409,1023410,424955,
    424956,578413,682693,761078,761079,875815,927316,927317,990567,990568,
    544689,544690,417286,417287,417288,548214,548215,761080,384514,384515,
    576403,576404]],
  [62,[705265,705266,708280,708281,958513,958514,705267,958515,708282,707207,
    707208,837461,837462,662813,662814,707206,722803,722804,948025,948026,
    575070,575071,715790,715791,729825,729826,332771,332772,605479,605480,
    605481,784202,784203,837460,885307,885308,948027,575069,722805,790564,
    790565]],
  [120,[412558,412559,412557,929248,929249,929250,713107,713108,543512,543513,
    772572,772573,963672,963673,494496,494497,543514,652207,652208,772571,
    652209,697701,697702,713109,922222,922223,492182,492183,697703,781819,
    781820,832484,832485,1017559,1017560,832483,847748,847749,316501,316502,
    596167,596168]],
  [164,[435488,435489,435487,799676,799677,759905,759906,607977,607978,662756,
    662757,662758,618149,618150,618148,659092,659093,682407,682408,408008,
    408009,559663,559664,576031,576032,607976,617115,617116,659094,965887,
    965888,563462,563463,592683,592684,625637,625638,650824,650825,407430,
    407431,576033,322619,322620]],
  [206,[323678,323679,323677,1060895,1060896,1060897,1081808,1081809,765788,765789,
    1069950,1069951,661425,661426,1065578,1065579,1065580,1081807,1033951,1033952,
    1042130,1042131,686212,686213,765790,611154,611155,480455,480456,485128,
    485129,490980,490981,490982,582178,582179,587607,587608,1065489,1065490,
    1073456,1073457,480457]]
]
const edges=locations.map(([d,indices])=>[d,indices.map(i=>[i%1170,Math.floor(i/1170)])])
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM}):await webkit.launch()
const url=process.env.AQ_URL ?? 'http://127.0.0.1:4183/'
try{
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 p.on('pageerror',console.error)
 await p.addInitScript(edges=>{
  const g=WebGL2RenderingContext.prototype,S=g.shaderSource,D=g.drawArrays,U=g.uniform4fv
  window.frames19=[]
  g.shaderSource=function(f,s){
    if(s.includes('int shadeIt=i;'))s=s.replace('int shadeIt=i;', 'pixel=vec4(float(i&255)/255.,float((i>>8)&255)/255.,1.,1.);return; int shadeIt=i;')
    return S.call(this,f,s)
  }
  g.uniform4fv=function(loc,v,...r){
   if(this.canvas.id==='brot-viewport'&&v.length===128)this.meta=[v[6],v[89],v[22]]
   return U.call(this,loc,v,...r)
  }
  g.drawArrays=function(...args){
   const ret=D.apply(this,args)
   if(this.canvas.id==='brot-viewport'&&this.meta){
    const edge=edges.find(([d])=>Math.abs(d-this.meta[0])<.0001)
    if(edge){
     if(this.drawingBufferWidth!==1170||this.drawingBufferHeight!==2532)throw Error('Unexpected backing dimensions')
     const buf=new Uint8Array(1170*1170*4)
     this.readPixels(0,681,1170,1170,this.RGBA,this.UNSIGNED_BYTE,buf)
     frames19.push({u:this.meta,data:edge[1].map(([x,y])=>{const i=((1169-y)*1170+x)*4;return buf[i+2]?buf[i]+256*buf[i+1]:0})})
    }
   }
   return ret
  }
 },edges)
 await p.goto(url,{waitUntil:'domcontentloaded',timeout:70000})
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().framesRendered>0)
 await p.evaluate(()=>{const a=window.a=window.__aquariusBrot;a.setPaused(true);a.setLandmark('mandelbrot_deep_1e35')})
 for(const [d,points] of edges){
   await p.evaluate(d=>{const v=a.getSnapshot().log10Zoom;if(v!==d)a.zoomAt(.5,.5,10**(d-v))},d)
   await p.waitForFunction(d=>frames19.some(f=>Math.abs(f.u[0]-d)<.00001&&f.u[1]===1),d,{timeout:25000})
   const [r,frames]=await p.evaluate(([d,points])=>[points.map(([x,y])=>a.probePixel((x+.5)/1170,(y+681.5)/2532)),frames19.filter(f=>Math.abs(f.u[0]-d)<.0001)],[d,points])
   const refs=r.map(v=>{
     const e=escapeIterFixed(parseFixed(v.re,882),parseFixed(v.im,882),882,20000)
     A.ok(e.escaped)
     return e.iter
   })
   const verify=(values,label)=>{
     for(let i=0;i<refs.length;i++)A.equal(values[i],refs[i],d+' '+label+' '+points[i])
   }
   verify(r.map(v=>v.escaped?v.iter:0),'native')
   A.ok(frames.some(f=>f.u[1]===1))
   if(d!==edges[0][0])A.ok(frames.some(f=>f.u[1]===0))
   for(const f of frames)verify(f.data,f.u[1]?'settled':'moving')
   console.log('matched',d,'points',points.length,'frames',frames.map(f=>f.u))
 }
}finally{await b.close()}
