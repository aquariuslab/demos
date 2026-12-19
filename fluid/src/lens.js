// Map horizontal cross-sections of the committed simulation into the
// same twelve charges and neighbouring fluxes used by the site lens.
function sample(f,q) {
  q.fill(0)
  const k=12/f.box[0]
  for(let i=0;i<f.count;i++) {
    const j=Math.max(0,Math.min(11,Math.floor(f.xyz[i*3]*k)))
    q[5+j]++
    q[29+j]+=f.xyz[i*3+1]
  }
  q[0]=f.time*22500; q[1]=f.time
  q[3]=1; q[4]=Math.min(1,f.energy/4)
  for(let j=0;j<12;j++) {
    if(q[5+j])q[2]|=1<<j
    q[29+j]/=Math.max(1,q[5+j])*f.box[1]
    q[5+j]/=f.count||1
  }
  for(let j=0;j<12;j++)q[17+j]=2.488033871712585*(q[5+j]-q[5+(j+1)%12])
}
export function lens(canvas,observe,signal,q,offer) {
  let yaw=.24,pitch=.81,dist=25.5,frameId=0,ready=0,left=0,waiting=false,closed=false
  let lanes,output,ctx,drag,size,held
  if(q?.length!==41)throw Error('Missing section state')
  function draw(){
    if(closed||!waiting||left||ready!==3||canvas.hidden)return
    const w=Math.max(1,Math.round(canvas.clientWidth*devicePixelRatio))
    if(w!==size){
      size=w
      output=new SharedArrayBuffer(4*w*w)
    }
    frameId++;left=3;waiting=false
    for(let i=0;i<3;i++)lanes[i].postMessage({type:'render',width:w,height:w,
      sharedRgba:output,frameId,yaw,pitch,dist,focusRing:0,lens:q,
      y0:Math.floor(w*i/3),y1:Math.floor(w*(i+1)/3)})
  }
  // a completed lane image waits for the display. the canvas takes its
  // extent and its pixels in the same opportunity.
  function land(){
    if(!held||closed||canvas.hidden)return
    if(canvas.width!==held.width||canvas.height!==held.height)canvas.width=canvas.height=held.width
    ctx??=canvas.getContext('2d',{alpha:false})
    ctx.putImageData(held,0,0)
    canvas.dataset.ready='true'
    held=null
  }
  function receive(msg){
    if(closed)return
    if(msg.type==='ready')ready++
    if(msg.type==='band' && msg.frameId===frameId && !--left && !canvas.hidden){
      held=new ImageData(new Uint8ClampedArray(output).slice(),size,size)
      if(offer)offer()
      else land()
    }
    draw()
  }
  const refresh=()=>{waiting=true;draw()}
  canvas.addEventListener('pointerdown',e=>{
    if(e.isTrusted)canvas.setPointerCapture(e.pointerId)
    drag=e
  },{signal})
  canvas.addEventListener('pointermove',e=>{
    if(drag?.pointerId!==e.pointerId)return
    yaw+=(e.clientX-drag.clientX)*.012
    pitch=Math.max(.08,Math.min(1.52,pitch+(e.clientY-drag.clientY)*.008))
    drag=e;refresh()
  },{signal})
  for(const type of ['pointerup','pointercancel'])canvas.addEventListener(type,()=>drag=null,{signal})
  canvas.addEventListener('wheel',e=>{
    e.preventDefault();dist=Math.min(36,Math.max(6,dist*(1+e.deltaY*.001)));refresh()
  },{passive:false,signal})
  return {
    show(value){
      if(value&&!lanes)lanes=[0,1,2].map(i=>observe(i,receive))
      canvas.hidden=!value
      if(!value){delete canvas.dataset.ready;held=null}
    },
    land,
    frame(f,room){if(room?.open){sample(f,q);room.read(q)}else if(!canvas.hidden){sample(f,q);refresh()}},
    close(){closed=true;lanes?.forEach(w=>w.terminate())}
  }
}
