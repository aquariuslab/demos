import {COMPUTER,SHAPE,TIME} from './icons.ts'
const clamp=(x,min,max)=>Math.max(min,Math.min(max,x))
export function gestures(canvas, api, signal) {
  const dock=document.getElementById('instrument-dock')
  const listen=(target,name,fn)=>target.addEventListener(name,fn,{signal,passive:false})
  function button(id,label,key,svg,click){
    const b=document.createElement('button')
    b.type='button';b.className='dock-btn';b.dataset.action=id
    b.setAttribute('aria-label',label);b.setAttribute('aria-keyshortcuts',key)
    b.innerHTML=svg;listen(b,'click',click);dock.append(b);return b
  }
  const computer=window.__aquariusStage?.machine && button('computer','12-vessel aquarius computer','V',COMPUTER,api.toggleComputer)
  const form=button('shape','change obstacle','C',SHAPE[0],api.changeShape)
  let timer,used=false,start
  const clock=button('time','reverse. hold to return to touch. slide to scrub.','R Space',TIME,()=>{
    if(!used)api.reverse()
    used=false
  })
  listen(clock,'pointerdown',e=>{
    if(!api.enabled()||!e.isPrimary||e.button!==0)return
    clearTimeout(timer);used=false
    if(e.isTrusted)clock.setPointerCapture(e.pointerId)
    start=[e.clientX,api.frame().step,e.pointerId]
    timer=setTimeout(()=>{used=true;api.goBack()},460)
  })
  listen(clock,'pointermove',e=>{
    if(!start || e.pointerId!==start[2] || Math.abs(e.clientX-start[0])<5)return
    clearTimeout(timer);used=true
    api.scrub(Math.max(0,Math.min(api.frontier(),start[1]+Math.round((e.clientX-start[0])*.5))))
  })
  const clear=e=>{if(e&&e.pointerId!==start?.[2])return;clearTimeout(timer);start=null}
  for(const key of ['pointerup','pointercancel'])listen(clock,key,clear)
  const fingers=new Map()
  let grab=null
  const span=()=>{
    const [a,b]=fingers.values()
    return Math.max(1,Math.hypot(a.clientX-b.clientX,a.clientY-b.clientY))
  }
  function uv(e){
    const r=window.__aquariusStage?.display?.rect?.(canvas)??canvas.getBoundingClientRect()
    return [(e.clientX-r.left)/r.width,(e.clientY-r.top)/r.height]
  }
  function world(e){
    const p=api.light.unproject(...uv(e),api.z())
    return p && [p.x??p[0],p.y??p[1]]
  }
  function nearest(x,y,margin=.026) {
    const obs=api.shapes()
    let best=-1,distance=Infinity
    for(let i=0;i<obs.length;i+=6){
      const [kind,a,b,r,u,v]=obs.slice(i,i+6)
      const dx=kind?u-a:0,dy=kind?v-b:0
      const t=clamp(((x-a)*dx+(y-b)*dy)/(dx*dx+dy*dy||1),0,1)
      const d=Math.hypot(x-a-t*dx,y-b-t*dy)-r
      if(d<=margin&&d<distance){best=i/6;distance=d}
    }
    return best
  }
  listen(canvas,'pointerdown',e=>{
    if(e.button!==0||!api.enabled()||fingers.size>=2)return
    if(e.isTrusted)canvas.setPointerCapture(e.pointerId)
    fingers.set(e.pointerId,e)
    if(fingers.size===2){grab=null;return}
    const pt=world(e)
    if(!pt)return
    const which=nearest(...pt)
    const shape=which<0 ? null : api.shapes().slice(6*which,6*which+6)
    grab={which,shape,pt,from:e,moved:false,solid:nearest(...pt,0)>=0}
    if(shape)api.select(which)
  })
  function move(e) {
    const old=fingers.get(e.pointerId)
    if(!old||!api.enabled())return
    const before=fingers.size===2?span():0
    fingers.set(e.pointerId,e)
    const dx=e.clientX-old.clientX,dy=e.clientY-old.clientY
    if(!dx&&!dy)return
    if(before) {
      api.turn(dx*.5,dy*.5,Math.log(before/span())*700)
      return
    }
    if(!grab)return
    const pt=world(e)
    if(!pt)return
    const {which,shape,from}=grab
    if(!grab.moved){
      if(!shape && Math.hypot(e.clientX-from.clientX,e.clientY-from.clientY)<3)return
      api.begin()
      grab.moved=true
    }
    if(!shape){
      api.move(api.selected(),pt[0],pt[1])
      return
    }
    api.move(which,shape[1]+pt[0]-grab.pt[0],shape[2]+pt[1]-grab.pt[1])
  }
  listen(canvas,'pointermove',e=>{
    if(!fingers.has(e.pointerId))return
    for(const sample of e.getCoalescedEvents?.()||[])move(sample)
    move(e)
  })
  listen(canvas,'pointerup',e=>{
    if(!fingers.has(e.pointerId))return
    move(e)
    if(grab&&!grab.moved&&!grab.solid)api.pick(uv(e))
    fingers.delete(e.pointerId);grab=null
  })
  listen(canvas,'pointercancel',e=>{fingers.delete(e.pointerId);grab=null})
  listen(canvas,'wheel',e=>{e.preventDefault();api.turn(0,0,e.deltaY)})
  listen(window,'keydown',e=>{
    if(!api.enabled()||e.altKey||e.metaKey||e.ctrlKey||e.repeat)return
    const action={' ':api.pause,r:api.reverse,c:api.changeShape,v:computer&&api.toggleComputer,
      home:()=>api.scrub(0),arrowleft:()=>api.scrub(Math.max(0,api.frame().step-1)),
      arrowright:()=>api.scrub(api.frame().step+1)}[e.key.toLowerCase()]
    if(action){e.preventDefault();action()}
  })
  return {
    update({paused,reverse,visible,kind}){
      clock.dataset.paused=String(paused)
      clock.setAttribute('aria-pressed',String(reverse))
      computer?.setAttribute('aria-pressed',String(visible))
      if(form.dataset.kind!==String(kind)){form.dataset.kind=String(kind);form.innerHTML=SHAPE[kind]}
    },
    cancel(){clear();fingers.clear();grab=null;used=false}
  }
}
