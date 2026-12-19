// Synthetic display times. Real native clock, visit, renderer and full
// RGBA results. Sample the union of two schedules on both walks.
import {webkit,chromium} from 'playwright-core'
import A from 'node:assert/strict'
const b=process.env.CHROMIUM?await chromium.launch({executablePath:process.env.CHROMIUM,args:['--use-angle=metal']}):await webkit.launch()
try{
 const p=await b.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true,deviceScaleFactor:3})
 const errors=[]
 p.on('pageerror',e=>errors.push(e.message))
 await p.goto(process.env.AQ_URL||'http://127.0.0.1:4183/')
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().brotStage===2)
 await p.evaluate(()=>{
   const a=window.__aquariusBrot
   a.setPaused(true)
   a.stepExact(-a.ringLen)
   a.setFamily('julia')
 })
 await p.waitForFunction(()=>window.__aquariusBrot?.getSnapshot().brotStage===2)
 const result=await p.evaluate(()=>{
   const a=window.__aquariusBrot,c=a.computer,m=c.machine,w=a.backingW,h=a.backingH
   const ok=(q,s)=>{if(!q)throw Error(s)}
   const jump=327269-c.ticks
   ok(m.ss_brot_advance_due(6000000,jump)===jump,'clock jump')
   c.tickCount+=jump
   a.setPaused(false)
   function step(){ok(c.advance(),'step');a.advanceJulia(1,true)}
   step()
   const start=a.simStep,bytes=a.retainedHistoryBytes
   const lens=()=>Array.from(new Float64Array(m.memory.buffer,m.ss_v12_read(),41)).join(',')
   const frames=new Map(),indices=Array.from({length:120},(_,i)=>i).filter(i=>!(i%5)||!(i%6))
   const times=c.untilNextTick
   let ticket=0
   const gl=a.brotCtx.gl,raw=new Uint8Array(4*w*h),words=new Uint32Array(raw.buffer)
   const snap=()=>[lens(),a.stateDigest(),a.retainedHistoryBytes,c.ticks].join('/')
   function sample(k,dir){
     a.timeDirection=dir
     const orig=snap()
     const t=(k%12)/12
     c.untilNextTick=()=>(dir<0?t:1-t)/.06
     const i=a.displayInput(dir<0,dir>0)
     const n=a.brotCtx.submitted
     ok(a.pool.renderOrBlit(a.brotCtx,w,h,i),'render '+k)
     ok(a.brotCtx.submitted===n+1,'repeat '+k)
     gl.readPixels(0,0,w,h,gl.RGBA,gl.UNSIGNED_BYTE,raw)
     ok(!gl.getError(),'read')
     let hash=2166136261
     for(const value of words)hash=Math.imul(hash^value,16777619)
     ok(orig===snap(),'observer wrote state '+k)
     return [i.juliaRe,i.juliaIm,hash>>>0]
   }
   try{
     for(let t=0;t<10;t++){
       if(t===5){ticket=a.pinFuture();ok(ticket,'split')}
       for(const k of indices)if(Math.floor(k/12)===t)frames.set(k,sample(k,1))
       step()
     }
     const end=a.simStep,storage=a.retainedHistoryBytes-bytes
     a.pool.invalidateScene()
     let replay=0
     for(let t=9;t>=0;t--){
       for(const k of indices.slice().reverse())if(Math.floor(k/12)===t){
         const v=sample(k,-1)
         ok(v.every((x,i)=>x===frames.get(k)[i]),'different reverse frame at '+k)
         replay++
       }
       a.stepExact(-1)
     }
     ok(a.simStep===start,'return')
     const count=rate=>new Set(indices.filter(k=>!(k%rate)).map(k=>frames.get(k)[2])).size
     return {w,h,start,end,storage,replay,at120:count(6),at144:count(5),all:count(1)}
   }finally{c.untilNextTick=times;a.setPaused(true)}
 })
 console.log(JSON.stringify(result))
 A.deepEqual(errors,[])
 A.deepEqual([result.w,result.h,result.at120,result.at144,result.all,result.replay],[1170,2532,20,24,40,40])
}finally{await b.close()}
