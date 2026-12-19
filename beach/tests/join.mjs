import {Worker,parentPort,workerData} from 'node:worker_threads'
import {openCoast} from '../src/engine/shoreLink.js'
import fs from 'node:fs'
import assert from 'node:assert/strict'
import {createHash} from 'node:crypto'
const hash=(...a)=>{const h=createHash('sha256');for(const p of a)h.update(p);return h.digest('hex')}
const N=512*256,bytes=32*N
if(parentPort){
 const self={postMessage:x=>parentPort.postMessage(x)}
 Function('self','openCoast',workerData)(self,openCoast)
 parentPort.once('message',data=>self.onmessage({data}))
}else{
async function loaded(base){
 const script=fs.readFileSync(base+'/softspace-beach-sim-worker.js','utf8')
 const module=new WebAssembly.Module(fs.readFileSync(base+'/softspace_beach_shared.wasm'))
 const region=new WebAssembly.Memory({initial:768,maximum:768,shared:true})
 const pre=Buffer.from(region.buffer,0,28*65536).fill(0x59)
 const init=fs.readFileSync('public/space/arrival.tide');pre.set(init,65536);let pre0=hash(pre)
 const q=(await openCoast(module,region,-1)).exports
 q.ss_beach_planes()
 const recOffsets=[q.ss_beach_rec_ptr(),q.ss_beach_alternate()]
 const params={region,module,sharedRec:region.buffer,haloSab:new SharedArrayBuffer(2048),recOffsets}
 const ctrl=new Int32Array(params.haloSab)
 let response,ex,visits=0,keys=0,settles=0,direct=0,pristine=null,joins=0,positive=0
 const self={postMessage:x=>{response=x;if(x.type==='error')throw Error(x.error)}}
 const opened=async(...args)=>{
   ex=(await openCoast(...args)).exports
   const x={...ex}
   for(const k of ['ss_visit_open','ss_beach_lat_restore_keyframe','ss_beach_lat_begin_dissip_init','ss_coast_shift','ss_coast_depart','ss_coast_rejoin','ss_v12_coast','ss_beach_rows_end'])if(ex[k]){
     x[k]=(...a)=>{
       const t=ex.ss_beach_lat_clock()
       const v=ex[k](...a)
       if(k==='ss_visit_open')visits++
       if(k.endsWith('restore_keyframe'))keys++
       if(k.endsWith('dissip_init'))settles++
       if(k==='ss_coast_shift')direct=v
       if(k==='ss_coast_rejoin'&&v)joins++
       if(k==='ss_coast_depart')pristine=v
       if(k==='ss_v12_coast'&&a[0]===3||k==='ss_beach_rows_end')
         positive+=Math.max(0,ex.ss_beach_lat_clock()-t)
       return v
     }
   }
   return {exports:x}
 }
 Function('self','openCoast',script)(self,opened)
 const send=async data=>{response=null;await self.onmessage({data});return response}
 await send({...params,type:'init',helpersOnline:2,banks:[q.ss_beach_lat_w_ptr(),q.ss_beach_rec_ptr(),q.ss_v12_rgba_ptr()],arrival:{bank:65536,byteLength:init.length}})
 assert.equal(response.type,'ready')
 const helpers=[1,2].map(bandId=>{
   const w=new Worker(new URL(import.meta.url),{workerData:script});w.postMessage({...params,type:'init_helper',bandId});return w
 })
 await Promise.all(helpers.map(w=>new Promise(r=>w.once('message',x=>{assert.equal(x.type,'helper_ready');r()}))))
 let reqId=0
 const footprints=[[-2.6,-3.2,.32,.14],[-1.9,-2.5,.32,.14],[-1.2,-1.9,.34,.13]].map(([x,z,radius,depth])=>({x,z,radius,depth}))
 const ripples=[[1.5,3.8,1.8,.14],[4.2,7.5,2.4,.11]].map(([x,z,t0,amp])=>({x,z,t0,amp}))
 const run=async ([t,act])=>{
   direct=0;pristine=null;positive=0
   const world={timeS:t/120,frameId:t,sunElev:1.05,sunAzim:.42,tideM:.12,windMps:4.8,camYaw:0,camPitch:0,camY:2.35,footprints:[...footprints],ripples:[...ripples]}
   let births
   if(Array.isArray(act))births={footprints:act,ripples:[]}
   else if(act){
     const x=act==='foot'?-3+.311*(t-600):act.includes('w')?.31:2
     const z=act==='foot'||act.includes('w')?3.2:-3.55
     const mark={x,z,radius:.32,depth:.14,bornStep:t}
     const drop=act==='ring'?{x:1.5+(t%8)*.04,z:7.5,t0:t/120,amp:.027}:
        {x:act.includes('2')?.4:.31,z:3.2,t0:t/120,amp:.23}
     births={footprints:act.includes('f')?[mark]:[],ripples:act.includes('s')||act==='ring'?[drop]:[]}
   }
   const ts=performance.now()
   const r=await send({type:'sync',world,seedLo:7,seedHi:0,births,residentInputs:true,reqId:++reqId})
   const dt=performance.now()-ts
   assert.equal(r.simStep,t)
   const data=['w','b','fx','fz','s','foam','wet','vor'].map(n=>Buffer.from(region.buffer,ex['ss_beach_lat_'+n+'_ptr'](),N*(n==='s'?2:4)))
   const image=Buffer.from(region.buffer,recOffsets[r.recSlot],bytes)
   const d={water:hash(data[0],data[2],data[3]),bed:hash(data[1]),state:hash(...data,r.fpKeep),img:hash(image),machine:hash(r.machine),inj:r.nInj,core:r.inReversibleCore,clock:r.simStep,lattice:r.latticeDigest}
   return {d,visits,keys,settles,direct,pristine,dt,positive,joins}
 }
 async function done(){assert.equal(hash(pre),pre0);Atomics.store(ctrl,0,99);Atomics.add(ctrl,1,1);Atomics.notify(ctrl,1);await Promise.all(helpers.map(w=>w.terminate()))}
 return {run,done}
}


let tested=0,checks=0,reverse=0
for(const [op,birth] of [['s',621],['f',621],['fs',621],['fws',621],['fws',500],['fws',245]]){
 const a=await loaded('public/space')
 const dates=[630,629,birth,[birth,op],birth+1,628,629,630,632,629,628,birth+1,birth,birth-1,birth,birth+1,628,629,630,632]
 const rec=new Map()
 let prev=0,joins=0,active=false
 try{
  for(const time of dates){
   const [t,action]=typeof time==="number"?[time]:time
   const q=await a.run([t,action])
   ++tested
   if(t<prev){assert.equal(q.positive,0,'positive motion on inverse');++reverse}
   prev=t
   assert.equal(q.visits+q.keys+q.settles,0,'unexpected recovery')
   if(action)active=true
   if(!active)continue
   const old=rec.get(t)
   if(!old)rec.set(t,q.d)
   else {assert.deepEqual(q.d,old);++checks}
   joins=q.joins
  }
  assert.equal(joins,1)
  console.log({op,birth,joins,water:rec.get(629).water,plate:rec.get(629).img})
 }finally{await a.done()}
}
console.log({tested,checks,reverse,visits:0,keys:0,settles:0,positiveOnReverse:0})

// Roll both initial impulse identifiers through the last two admitted slots.
for(const n of [30,31,32]){
 const a=await loaded('public/space')
 const first=622-2*n
 const dated=new Map()
 try{
   await a.run([630])
   await a.run([first-1])
   for(let j=0;j<n;j++){
     const t=first+2*j
     await a.run([t])
     const q=await a.run([t,'ring'])
     assert.equal(q.d.inj,3+j)
     dated.set(t,q.d)
   }
   const top=await a.run([629])
   assert.equal(top.d.inj,n+2)
   const after=await a.run([632])
   assert.equal(after.d.inj,n+2)
   for(const t of [629,620,first,first-1]){
     const q=await a.run([t])
     assert.equal(q.d.inj,n+2)
     assert.equal(q.positive+q.keys+q.visits+q.settles,0)
     assert.equal(q.joins,1)
     if(t<first)continue
     const old=t===629?top.d:dated.get(t)
     assert.deepEqual(q.d,{...old,inj:n+2})
   }
   assert.deepEqual((await a.run([629])).d,top.d)
   assert.deepEqual((await a.run([632])).d,after.d)
   console.log({n,total:n+2,plate:top.d.img,water:top.d.water})
 }finally{await a.done()}
}

// Moving the visible set of prints must not change the earlier bed.
for(const n of [12,16,20,30]){
 const a=await loaded('public/space')
 const dates=new Map()
 try{
   await a.run([630])
   await a.run([599])
   for(let j=0;j<n;j++){
     const t=600+j
     await a.run([t])
     const q=await a.run([t,'foot'])
     dates.set(t,q.d)
   }
   const top=await a.run([629])
   const after=await a.run([632])
   const mismatch=[]
   let previous=632
   for(const t of [629,614,610,605,600,599,600,605,610,614,629,632]){
     const q=await a.run([t])
     if(t<previous)assert.equal(q.positive,0)
     previous=t
     assert.equal(q.visits+q.keys+q.settles,0)
     const ref=t===629?top.d:t===632?after.d:dates.get(t)
     if(!ref)continue
     const bad=Object.keys(q.d).filter(k=>ref[k]!==q.d[k])
     if(bad.length)mismatch.push([t,bad])
   }
   console.log(JSON.stringify({n,mismatch,water:top.d.water}))
   assert.deepEqual(mismatch,[])
 }finally{await a.done()}
}

// A carry can be dated before a wave the worker has already completed.
// Restoring the earlier key must preserve the erosion at the old address.
{
 const a=await loaded('public/space')
 try{
   await a.run([630])
   const pile={x:.31,z:3.2,radius:.32,depth:-.137,bornStep:645}
   await a.run([645,[pile]])
   const at=await a.run([665])
   await a.run([679])
   const moved={...pile,source:3,x:1.18,z:-1.2,bornStep:665}
   const late=await a.run([679,[moved]])
   assert.ok(late.keys>at.keys)
   await a.run([644])
   const edge=await a.run([665])
   assert.equal(edge.d.water,at.d.water)
   assert.notEqual(edge.d.bed,at.d.bed)
   const replay=await a.run([679])
   assert.deepEqual(replay.d,late.d)
   console.log({delayedCarry:late.d.img,water:late.d.water})
 }finally{await a.done()}
}

// A pre-entry contact must survive both physical reuse at 690 and
// a complete turn through the logical slots at 1230. Compare all
// fields, the displayed record and the observation of the machine.
{
 const a=await loaded('public/space')
 try{
   const pristine=await a.run([630])
   const run=async(t,z)=>{
     await a.run([t])
     await a.run([t,[{x:-3.4,z,radius:.58,depth:-.19,bornStep:t}]])
     const opening=await a.run([630])
     const wave=await a.run([645])
     for(const far of [725,1265]){
       await a.run([far])
       const back=await a.run([645])
       assert.deepEqual(back.d,wave.d,'wave after '+far)
       const entry=await a.run([630])
       assert.deepEqual(entry.d,opening.d,'edited entry after '+far)
       assert.equal(entry.visits,opening.visits,'no pristine restart')
       assert.equal(entry.settles,opening.settles,'no new settle')
     }
     return opening.d
   }
   const first=await run(600,-3.7)
   assert.notEqual(first.water,pristine.d.water)
   const second=await run(615,-2.8)
   assert.notEqual(second.water,first.water)
   console.log({editedEntry:[first.img,second.img],turns:4})
 }finally{await a.done()}
}
}
