import {createOptics} from './optics.mjs'
import {writer} from './visit.js'
import {gestures} from './gestures.js'
import {lens} from './lens.js'
import {readout,SEP} from './reading.js'
import {acquireAquariusRuntimeBus,N3A} from '../../shared/runtime-bus.mjs'

function boot() {
  const stage=window.__aquariusStage
  const display=stage.display
  const canvas=document.getElementById('fluid-viewport')
  const script=new URL(document.getElementById('fluid-program').dataset.worker,document.baseURI)
  const reading=document.getElementById('reading'), ring=document.getElementById('fluid-return')
  // One quiet line in the shared corner; a followed particle or the open
  // cutaway speaks beneath it only meanwhile.
  const guide=document.createElement('div')
  guide.id='guide'
  reading.after(guide)
  const events=new AbortController(),{signal}=events
  const pausedAtBirth=matchMedia('(prefers-reduced-motion: reduce)').matches
  let paused=pausedAtBirth, reverse=false, held=false, closed=false, failed=false, busy=false
  let room,frame,visit,optic,loupe,visible=false,shapes=[],selected=1,focus=-1
  let last=0,raf=0,restart=true,submissions=0,pendingSeek=null,pendingPick=null
  let redraw=false,needsResize=true,detail=false,beginGrip=true,wait=null
  let rate=0,work=0,since=0,counted=0,spent=0,drawn=0
  let runtimeBus=null,fluidFeed=null,shellBinding=null,lastFeedSeq=-1,activeBranch=0
  const sampledXyz=new Float32Array(2048*3)
  acquireAquariusRuntimeBus(stage,'.').then(bus=>{
    if(!bus||closed)return
    runtimeBus=bus
    if(canvas.width&&canvas.height)bus.liquidlight.ensureLattice(canvas.width,canvas.height)
    let lastDepth=0.45
    fluidFeed=bus.liquidlight.createFluidFeed({
      capacity:2048,
      footprint:2,
      project(x,y,z){
        const p=optic?.project(x,y,z)
        if(!p)return null
        const d=p.depth??p.z??2.5
        lastDepth=Math.max(0,Math.min(0.999,(d-1.0)*0.25))
        return p
      },
      depthOf(){return lastDepth}
    })
    shellBinding=bus.shell.bindWorld({
      program:'fluid',
      onRewind(){if(frame&&!closed)api.goBack()}
    })
  }).catch(()=>{})
  function fault(err){
    if(closed)return
    failed=true;paused=true
    // A browser that cannot run the waterfall live still sees it, as a
    // still in the darkroom, and the reading says plainly that it is one.
    const card=document.querySelector('meta[property="og:image"]')
    if(card&&!document.getElementById('fluid-still')){
      const still=new Image()
      still.id='fluid-still';still.alt='';still.decoding='async'
      still.onerror=()=>still.remove()
      still.src='./og/'+card.content.split('/').pop()
      canvas.after(still)
    }
    reading.textContent='still'+SEP+"fluid can't run live here"
    guide.textContent=''
    console.error(err)
  }
  function update(){
    if(!frame||!ui||closed)return
    const kind=shapes[6*selected]||0
    ui.update({paused,reverse,visible,kind})
    const t=performance.now()
    if(t-last<140 && !paused && !detail)return
    last=t;detail=false
    const label=readout(canvas.width,canvas.height,rate,work,reverse||paused?frame.time.toFixed(2)+' s':'',paused)
    if(reading.textContent!==label)reading.textContent=label
    const said=[focus!==-1?'following '+focus:'',
      visible?frame.count.toLocaleString('en-US')+' particles'+SEP+frame.events+(frame.events===1?' pose':' poses'):''].filter(Boolean).join('\n')
    if(guide.textContent!==said)guide.textContent=said
    if(shellBinding){
      const dockKey=`${paused?1:0}:${reverse?1:0}:${visible?1:0}:${kind}`
      const stateKey=`${dockKey}|${label}|${said}`
      shellBinding.sync(stateKey,{readout:label,guide:said,dock:dockKey,drawer:visible},paused?N3A.SLEEP:N3A.DELTA_COMMIT)
    }
  }
  // Delivered cadence and main-thread work over half-second windows.
  function measure(now){
    if(paused||!since){since=now;counted=submissions;spent=drawn=0;if(paused)rate=work=0;return}
    if(now-since<500)return
    rate=1000*(submissions-counted)/(now-since)
    work=drawn?spent/drawn:0
    since=now;counted=submissions;spent=drawn=0
  }
  function resize(){
    needsResize=true;redraw=true;wake()
  }
  let cameraW=0,cameraH=0,left=0,top=0
  function draw(now,view,area){
    if(!frame||held||closed||visit?.busy||document.hidden)return
    if(needsResize){
      if(view){
        cameraW=view.width;cameraH=view.height
        left=area?.x??0;top=area?.y??0
        optic.resize(cameraW,cameraH,area)
      }
      else {
        const r=canvas.getBoundingClientRect()
        optic.resize(Math.max(1,Math.round(r.width*devicePixelRatio)),Math.max(1,Math.round(r.height*devicePixelRatio)))
      }
      needsResize=false
      if(runtimeBus&&canvas.width&&canvas.height){
        runtimeBus.liquidlight.ensureLattice(canvas.width,canvas.height)
        fluidFeed?.clear()
        lastFeedSeq=-1
      }
    }
    // A section of this same commit can be read beside the tank.
    optic.draw(frame)
    if(optic.present(now))submissions++
    if(runtimeBus&&fluidFeed){
      const seq=frame.seq??frame.step??0
      if(seq!==lastFeedSeq){
        lastFeedSeq=seq
        const total=frame.count|0
        const sampleCount=Math.min(2048,total)
        const stride=sampleCount>0?Math.max(1,Math.floor(total/sampleCount)):1
        const src=frame.xyz
        for(let i=0;i<sampleCount;i++){
          const k=i*stride*3
          sampledXyz[i*3]=src[k];sampledXyz[i*3+1]=src[k+1];sampledXyz[i*3+2]=src[k+2]
        }
        fluidFeed.update({count:sampleCount,xyz:sampledXyz})
        runtimeBus.liquidlight.stepFrame(paused?0:1)
      }else if(paused){
        runtimeBus.liquidlight.stepFrame(0)
      }
    }
    if(optic.error)throw optic.error
    if(pendingPick){
      const hit=optic.pick(...pendingPick)
      focus=hit?.id??-1;pendingPick=null;detail=true
    }
    let marker=false
    if(focus>=0 && focus<frame.count && frame.ids[focus]===focus){
      const i=focus*3, p=optic.project(frame.xyz[i],frame.xyz[i+1],frame.xyz[i+2])
      if(p){
        const u=p.u??p.x??p[0],v=p.v??p.y??p[1]
        if(u>=0&&u<=1&&v>=0&&v<=1){
          ring.style.left=u*100+'%';ring.style.top=v*100+'%';marker=true
        }
      }
    }
    ring.hidden=!marker
    loupe.frame(frame,room)
    redraw=optic.pending;update()
  }
  function present(f){
    if(closed)return
    frame=f
    if(!visit?.offered)shapes=Array.from(f.obstacle)
    selected=Math.max(0,Math.min(shapes.length/6-1,selected))
    // Publication only hands the address back. The next display reads
    // the committed columns before granting another step to this writer.
    redraw=true
    wake()
  }
  function submit(op,date,phase=0,now=0,seek=null){
    const offered=visit.offered
    // once a scrub has been sent it is no longer a pending control.
    // a gesture still needs its own grant before a queued scrub.
    if(seek && !offered)pendingSeek=null
    const first=!!offered&&beginGrip
    if(offered){
      // this input forks at the displayed address. a simultaneous
      // scrub must not select a discarded successor while we wait.
      frame.frontier=frame.step
      beginGrip=false
      if(shellBinding&&!activeBranch)activeBranch=shellBinding.beginBranch()
    }
    busy=true
    const flags=(paused?1:0)|(reverse?2:0)|(restart?4:0)
    restart=false
    wait=visit.request(op,date,phase,now,flags,first).then(result=>{
      if(!result || closed)return
      if(result.rejected){
        if(activeBranch&&shellBinding){shellBinding.rollbackBranch(activeBranch);activeBranch=0}
        beginGrip=true;restart=true;return
      }
      if(activeBranch&&shellBinding){shellBinding.commitBranch(activeBranch);activeBranch=0}
      // a newer gesture, turn or scrub supersedes this acknowledgement.
      if(seek && pendingSeek===seek && !result.deferred)pendingSeek=null
      if(result.atInlet && reverse && !restart){
        paused=true;reverse=false;detail=true;update()
      }
    }).catch(fault).finally(()=>{
      busy=false;wake()
    })
    return wait
  }
  function wake(){
    if(!held&&!closed&&!failed&&!document.hidden&&!raf&&frame&&!busy)raf=display?display.request(canvas,tick):requestAnimationFrame(tick)
  }
  function cancel(){
    if(raf){
      if(display)display.cancel(raf)
      else cancelAnimationFrame(raf)
    }
    raf=0
  }
  function tick(now,view){
    raf=0
    if(held||closed||failed||busy||document.hidden)return
    loupe?.land()
    const area=view&&display.project?.(canvas,view)
    if(view&&(cameraW!==view.width||cameraH!==view.height||
      (area&&(left!==area.x||top!==area.y||canvas.width!==area.width||canvas.height!==area.height))))
      needsResize=redraw=true
    if(redraw){
      const began=performance.now()
      draw(now,view,area)
      spent+=performance.now()-began;drawn++
    }
    measure(now)
    if(paused&&!pendingSeek&&!visit.offered){if(redraw)wake();return}
    // the screen supplies its timestamp and the visitor's command.
    // only the resident writer selects a physical substep.
    submit('sample',pendingSeek?.date??-1,pendingSeek?.phase??0,now,pendingSeek)
  }
  function setPaused(value){paused=!!value;detail=true;restart=true;update();wake()}
  function scrub(date,phase=0){
    if(!Number.isInteger(date)||date<0)return
    if(frame&&date<(frame.step??0))shellBinding?.rewind(1)
    reverse=false;pendingSeek={date,phase};beginGrip=true;setPaused(true)
  }
  function change(which,shape){
    if(!frame||closed||held)return false
    if(!Number.isInteger(which)||which< -1||which*6>=shapes.length||!visit.offer(which,shape))return false
    if(which===-1)shapes=shape[0]<0?[]:shape.slice()
    else shapes.splice(which*6,6,...shape)
    reverse=false;detail=true;wake()
    return true
  }
  async function idle(){
    do {
      if(failed||closed)throw Error('Inactive visit')
      if(busy)await wait
      else if(!frame||visit.offered||pendingSeek!==null||redraw)await new Promise(requestAnimationFrame)
    }while(busy||!frame||visit.offered||pendingSeek!==null||redraw)
  }
  const api={
    get light(){return optic}, get memory(){return stage.memory}, get optics(){return {framesRendered:submissions}},
    getSnapshot:()=>({framesRendered:submissions,simStep:frame?.step,phase:frame?.phase,parts:frame?.parts,active:frame?.count,dt:frame?.dt,
      work:frame?.work,events:frame?.events,legs:frame?.legs,bytes:frame?.bytes,
      ms:frame?.ms,paused,reverse,visible,focus,
      liquidlight:runtimeBus?.liquidlight.stats()??null,
      softshell:shellBinding?.stats()??null}),
    get ready(){return !!frame&&!failed},frame:()=>frame,whenIdle:idle,frontier:()=>frame?.frontier??0,
    enabled:()=>!!frame&&!held&&!closed&&!failed,
    shapes:()=>shapes,selected:()=>selected,select:i=>{selected=i;detail=true;update()},
    z:()=>frame.box[2]*.5,
    pause:()=>setPaused(!paused), setPaused, scrub,
    reverse(){
      if(!frame||held||closed||failed)return
      // A paused positive date is still a valid departure for reverse.
      // A tap at the inlet starts the same motion forward.
      reverse=(pendingSeek?pendingSeek.date||pendingSeek.phase:frame.step||frame.phase)>0 && (paused||!reverse)
      setPaused(false)
    },
    begin(){beginGrip=true;reverse=false;pendingSeek=null},
    move(i,x,y){
      const [kind,a,b,r,u,v]=shapes.slice(i*6,i*6+6)
      const dx=kind?u-a:0,dy=kind?v-b:0
      x=Math.min(frame.box[0]-r-Math.max(dx,0),Math.max(r-Math.min(dx,0),x))
      y=Math.min(frame.box[1]-r-Math.max(dy,0),Math.max(r-Math.min(dy,0),y))
      if(!Number.isFinite(x+y)||x===a&&y===b)return
      change(i,[kind,x,y,r,kind?x+dx:0,kind?y+dy:0])
    },
    setObstacle:(...p)=>change(-1,p),
    moveObstacle:(i,...p)=>change(i,p),
    goBack:()=>scrub(frame.grip,frame.gripPart),
    changeShape(){
      if(!frame)return
      const j=selected*6
      if(!shapes.length){change(-1,[0,.8,.3,.085,0,0]);return}
      const [k,x,y,,u,v]=shapes.slice(j,j+6)
      api.begin()
      const cx=Math.min(1.38,Math.max(.22,k?(x+u)*.5:x)),cy=Math.min(.76,Math.max(.14,k?(y+v)*.5:y))
      change(selected,k?[0,cx,cy,.105,0,0]:[1,cx-.15,cy+.04,.048,cx+.15,cy-.04])
    },
    pick(uv){pendingPick=uv;redraw=true;wake()},
    turn(dx,dy,dz){if(dx||dy)optic.orbit(dx,dy);if(dz)optic.zoom(dz);redraw=true;wake()},
    async toggleComputer(){
      if(!frame||closed||held)return
      visible=!visible
      if(visible&&stage.machine&&!room){
        room=await stage.machine(canvas.parentElement,()=>{
          room.show(false);loupe.show(true);redraw=true;wake()
        })
        if(closed){room.close();return}
      }
      room?.show(visible)
      loupe.show(visible&&!room)
      ring.hidden=true;detail=true;redraw=true;wake()
    },
    async stepExact(n=1){
      if(!Number.isInteger(n))throw Error('Use whole physics steps')
      setPaused(true);await idle()
      if(n)await submit('relative',n)
    },
    async seekStep(date){
      if(!Number.isInteger(date)||date<0)throw Error('Use a valid date')
      setPaused(true);await idle()
      await submit('seek',date)
    },
    async seekTime(seconds){await api.seekStep(Math.round(seconds/frame.dt))}
  }
  const ui=gestures(canvas,api,signal)
  resize()
  addEventListener('resize',resize,{signal})
  visualViewport?.addEventListener('resize',resize,{signal})
  visualViewport?.addEventListener('scroll',resize,{signal})
  document.addEventListener('visibilitychange',()=>{restart=true;redraw=true;wake()},{signal})
  window.__aquariusFluid=api
  const machine=stage.acquire()
  try{optic=createOptics(canvas)}catch(err){fault(err)}
  const open=machine.then(program=>{
    if(closed||failed)return
    loupe=lens(document.getElementById('computer-viewport'),program.bytes.observe,signal,program.bytes.section,display&&wake)
    visit=writer(stage,program,stage.worker?.(script.href)??script,present)
    return visit.done.then(wake)
  }).catch(fault)
  return {
    hold(value){
      held=value;restart=true;cancel();ui.cancel()
      if(held)delete window.__aquariusFluid
      else {window.__aquariusFluid=api;restart=true;resize()}
    },
    async close(){
      closed=true;cancel();events.abort();ui.cancel()
      if(window.__aquariusFluid===api)delete window.__aquariusFluid
      if(activeBranch&&shellBinding){shellBinding.rollbackBranch(activeBranch);activeBranch=0}
      shellBinding?.dispose()
      fluidFeed?.clear()
      room?.close();loupe?.close();optic?.dispose()
      if(visit)await visit.close()
      else await open
    }
  }
}
if(window.__aquariusStage)window.__aquariusStage.register('fluid',boot)
else document.getElementById('reading').textContent='open fluid in the aquarius site'
