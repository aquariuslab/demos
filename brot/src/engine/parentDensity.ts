// Each accepted trajectory depends on the pose, seed and preceding RNG
// state. No trajectory reads the density. An address can therefore be
// observed in its original addition order without keeping the rest of a
// field. Two halo rows on each side contain the entire tone stencil.
const bytes=65536, fields=124*bytes, stride=Math.floor(640*bytes/24)
type Band={band:number,minIter:number,maxIter:number,proposals:number}
type Slice={from:number,rows:number,y0:number,y1:number}
type Answer={workerId:number,accepted:number,orbits:number,ptr:number,sparse:boolean}
type Observer={
  progress:(wave:number,accepted:number,proposals:number,actual:number)=>void
  writing?:()=>void
  plate:(wave:number,norm:readonly number[],actual:number)=>void
  failure:(e:unknown)=>void
}
export class ParentDensity {
  private sequence=0
  private revision=0
  private painted=-1
  private stopped=false
  private running=false
  private windows:Slice[]=[]
  private paired=false
  private sparse=false
  private committed=0
  private overflow=false
  private current=0
  private wave=0
  private visible=0
  private accepted=0
  private critical=0
  private requested=0
  private executions=0
  private norms:number[]=[]
  private step:number
  private sample:number
  private resident:number
  private count:number
  private end:number
  private ledger:Uint32Array
  private sort:Float32Array
  private table:Float32Array[]
  private strip?:ImageData
  private x=0
  private y=0
  private width=0
  private height=0
  private generation:number
  constructor(
    private workers:Worker[],private memory:WebAssembly.Memory,
    work:number,receipt:number,session:number,private w:number,h:number,
    private seed:number,private specs:readonly Band[],private u:Float64Array,
    private ctx:CanvasRenderingContext2D,private observe:Observer,private heads=0,
    private filamentSheets?:Float64Array
  ){
    this.generation=session
    this.end=144/workers.length
    this.count=w*h
    // The pair map has a bounded support and a separate exact overflow
    // pool. Off-axis, larger and odd images retain the original windows.
    this.paired=this.count>stride && w<=4096 && !(w&1) && !u[5] && (1+w/2)*h<=65000*64
    this.step=Math.max(1,Math.floor(this.count/140000))
    this.sample=this.count<=stride?0:Math.ceil(this.count/this.step)
    // A moving local field borrows 86144 words before each sample.
    // Saturation keeps the ordinary dense windows and the same halo.
    this.resident=this.sample && heads && !this.paired && u[5] && (u[6]>=2 || (u[6]<=0 && w<=4096)) && h<=8192 ? 86144 : 0
    const rows=this.sample?Math.floor((stride-this.sample-this.resident)/w)-4:h
    if(rows<1||w>65536||this.count>0xffffffff||![3,6].includes(workers.length))
      throw Error("Invalid density window")
    this.width=w;this.height=h
    for(let y=0;y<h;y+=rows){
      const from=Math.max(0,y-2), y1=Math.min(h,y+rows)
      this.windows.push({from,rows:Math.min(h,y1+2)-from,y0:y,y1})
    }
    this.table=Array.from({length:6},(_,i)=>new Float32Array(memory.buffer,fields+4*stride*i,stride))
    this.ledger=new Uint32Array(memory.buffer,receipt,288)
    this.sort=new Float32Array(memory.buffer,work,Math.ceil(this.count/this.step))
  }
  project(x:number,y:number,w:number,h:number){
    if(x===this.x && y===this.y && w===this.width && h===this.height)return
    this.x=x;this.y=y;this.width=w;this.height=h
    this.revision++
    if(this.wave)this.start()
  }
  stop(){this.stopped=true}
  recolour(u:Float64Array){
    u[38]=this.heads
    this.u=u
    this.revision++
    this.start()
  }
  start(){
    if(this.stopped||this.running)return
    this.running=true
    this.run().catch(e=>{if(!this.stopped)this.observe.failure(e)})
      .finally(()=>{this.running=false})
  }
  // Every store finishes before acknowledgement. Cancellation stops
  // issuance. The next owner waits for this barrier even on early return.
  private all(make:(lane:number)=>object|null){
    return Promise.all(this.workers.map((_,lane)=>{
      const payload=make(lane)
      return payload?this.issue(lane,payload):null
    }))
  }
  private issue(lane:number,payload:object){
    const worker=this.workers[lane],id=++this.sequence,session=this.generation
    return new Promise<Answer>((resolve,reject)=>{
      function clear(){
        worker.removeEventListener('message',message)
        worker.removeEventListener('error',failure)
      }
      function failure(){clear();reject(Error("Brot lane failed"))}
      function message(e:MessageEvent){
        const q=e.data
        if(q.type!=='folded'||q.session!==session||q.id!==id||q.workerId!==lane)return
        clear()
        if(q.error)reject(Error(q.error))
        else resolve(q)
      }
      worker.addEventListener('message',message)
      worker.addEventListener('error',failure)
      worker.postMessage({...payload,type:'fold',session,id})
    })
  }
  private async run(){
    // A reset is queued behind the entire previous command stream,
    // including stale writers from the last gesture, on every worker.
    if(!this.wave){
      await this.all(()=>({op:'open',uniforms:this.u,filamentSheets:this.filamentSheets}))
      if(this.stopped)return
      this.ledger.fill(0)
      if(this.paired)await this.plan(1)
      else this.clearFields()
    }
    while(!this.stopped){
      if(this.visible && this.visible===this.wave && this.painted!==this.revision){
        await this.draw()
        continue
      }
      if(this.wave===this.end || (this.heads && this.wave))break
      if(this.paired && this.wave && this.committed===this.wave)await this.plan(2)
      if(this.stopped)return
      await this.advance(this.wave,true,this.paired?1:0)
      if(this.stopped)return
      const t=++this.wave
      this.observe.progress(t,this.accepted,this.requested,this.executions)
      if(t===1 || t%(this.end/4)===0){
        if(this.paired)await this.deposit()
        if(this.stopped)return
        this.norms=this.paired?await this.pairNorms():[this.norm(2),this.norm(1),this.norm(0)]
        if(this.stopped)return
        this.visible=t
        this.painted=-1
      }
    }
  }
  private clearFields(){
      for(const plane of this.table){
        plane.fill(0,0,this.w*this.windows[0].rows)
        if(this.sample)plane.fill(0,stride-this.sample-this.resident)
      }
  }
  private async plan(open:number){
    const a=await this.all(i=>i?null:{op:"plan",open})
    return a[0]!.orbits
  }
  // Seal the support before the first weighted store. Every worker
  // deposits its new requests once, in original slot and RNG order.
  private async deposit(){
    this.overflow=!(await this.plan(0))
    if(this.stopped)return
    for(let j=this.committed;!this.overflow && j<this.wave;j++){
      await this.advance(j,false,2)
      if(this.stopped)return
    }
    if(this.overflow){
      // The failed content is never published. Reconstruct only through
      // the current observation and restore the original strided sample.
      this.paired=false
      this.current=0
      this.clearFields()
      for(let j=0;j<this.wave;j++){
        await this.advance(j,false,0,true)
        if(this.stopped)return
      }
    }
    this.committed=this.wave
  }
  private async pairNorms(){
    const norm:number[]=[]
    for(const band of [2,1,0]){
      const a=await this.all(i=>i?null:{op:"sample",band,step:this.step,ptr:this.sort.byteOffset})
      if(this.stopped)return []
      const n=a[0]!.orbits
      if(n>this.sort.length)throw Error('Invalid exposure count')
      this.sort.subarray(0,n).sort()
      norm.push(n?Math.max(1e-7,this.sort[Math.min(n-1,Math.floor(n*.996))]):1)
    }
    return norm
  }
  private async advance(j:number,novel:boolean,phase=0,restore=false){
    const m=this.workers.length,part=this.windows[this.current]
    // In an overview, retain the rows around the real-axis support in
    // the existing dense window. Every outer address still participates.
    const middle=novel && !!this.resident && !!this.sample && this.u[6]<=0
    const origin=middle ? Math.max(0,Math.min(this.count/this.w-part.rows,
      Math.round((this.count/this.w-part.rows)/2-(.5+this.u[4])/(this.u[15]*2**this.u[16])))) : part.from
    const result=await this.all(i=>{
      const slot=m===6?i:i*2+Math.floor(j/24), k=j%24, spec=this.specs[slot]
      const lo=(this.seed^Math.imul(k+1,0x9e3779b1)^Math.imul(slot+1,0x85ebca6b))>>>0
      const hi=(Math.imul(spec.band+7,0xc2b2ae35)^Math.imul(k+13,0x27d4eb2f)^Math.imul(slot+3,0x165667b1))>>>0
      return {op:'advance',wave:j,slot,lo,hi,phase,...spec,start:origin*this.w,count:part.rows*this.w,
        step:(novel||restore)&&this.sample?this.step:0}
    })
    if(this.stopped)return
    if(novel && this.resident && this.w<=4096)
      this.sparse=result.every(r=>r?.sparse)
    // A saturated field must repopulate the true first window.
    if(middle && !this.sparse && origin!==part.from)this.current=-1
    for(let i=0;i<m;i++){
      const a=result[i]!,index=2*(j*m+i)
      if(novel)this.critical+=a.accepted>>>16
      const accepted=a.accepted&65535
      if(phase===2 && a.orbits===0xffffffff)this.overflow=true
      else if(novel){
        this.ledger[index]=a.orbits
        this.ledger[index+1]=accepted
        this.accepted+=accepted
        const budget=this.specs[m===6?i:i*2].proposals
        this.requested+=this.heads?this.heads*Math.floor(budget/64):budget
      }else if(this.ledger[index]!==a.orbits||this.ledger[index+1]!==accepted)
        throw Error('Different Metropolis prefix')
      this.executions++
    }
  }
  private norm(band:number){
    const a=this.table[band*2],b=this.table[band*2+1]
    const from=this.sample?stride-this.sample:0,end=this.sample?stride:this.count
    let n=0
    for(let j=from;j<end;j+=this.sample?1:this.step){
      const v=Math.fround(a[j]+b[j])
      if(v>1e-9)this.sort[n++]=v
    }
    if(!n)return 1
    this.sort.subarray(0,n).sort()
    return Math.max(1e-7,this.sort[Math.min(n-1,Math.floor(n*.996))])
  }
  private async draw(){
    const rev=this.revision,uniforms=this.u.slice()
    let writing=false
    uniforms.set(this.norms,29)
    const w=this.w,rows=Math.floor(65536/w)
    if(this.critical){
      const h=this.count/w,x=w*.5+uniforms[11],y=h*.5+uniforms[10]
      const part=(a:number,b:number)=>a*Math.asinh(b/a)+b*Math.asinh(a/b)
      const integral=part(x,y)+part(w-1-x,y)+part(x,h-1-y)+part(w-1-x,h-1-y)
      // The mean counts every real orbit once. The peak integrates
      // the two inverse sheets over a unit pixel at the stationary
      // value. Their geometric mean gives one exposure for all bands.
      let mass=0
      for(let j=0;j<this.wave*this.workers.length;j++)mass+=this.ledger[2*j]
      const mean=mass/((w-1)*(h-1))
      const peak=this.critical*4*Math.asinh(1)/integral
      const reference=Math.sqrt(mean*peak)
      uniforms[27]=-mean
      for(let k=29;k<=31;k++)uniforms[k]=Math.max(uniforms[k],reference)
    }
    const left=this.x,top=this.y,span=this.width,bottom=top+this.height
    uniforms[35]=left;uniforms[37]=span
    if(!this.strip || this.strip.width!==span || this.strip.height!==Math.min(this.height,rows))
      this.strip=new ImageData(span,Math.min(this.height,rows))
    // The full exposure sample remains resident. Reconstruct only the
    // windows containing visible rows, preserving each window's halo.
    const views=this.paired || this.sparse?[{from:0,rows:this.count/w,y0:0,y1:this.count/w}]:this.windows
    const first=Math.floor(top/views[0].y1),last=Math.floor((bottom-1)/views[0].y1)
    const dir=this.current===last?-1:1
    for(let t=0;t<=last-first;t++){
      const index=dir>0?first+t:last-t
      const v=views[index],from=v.from,height=v.rows
      const y0=Math.max(top,v.y0),y1=Math.min(bottom,v.y1)
      if(index!==this.current){
        this.current=index
        for(const plane of this.table)plane.fill(0,0,height*w)
        for(let j=0;j<this.wave;j++){
          await this.advance(j,false)
          if(this.stopped)return
        }
      }
      // Do not interrupt reconstruction inside a prefix. Once it is
      // complete a newer window can safely take over the same field.
      if(rev!==this.revision)return
      // No light reads a neighbouring output. As soon as one lane has
      // handed its strip to the aperture, it can resolve the next rows.
      // Join once before the field is reused. A revision cancels further
      // issuance and every outstanding reply must still retire.
      let next=y0
      const strip=this.strip
      await Promise.all(this.workers.map(async(_,i)=>{
        let firstStrip=true
        while(next<y1 && !this.stopped && rev===this.revision){
          const y=next,end=Math.min(y1,y+rows)
          next=end
          const q=await this.issue(i,{op:'light',from,height,paired:this.paired,sparse:this.sparse,y,end,uniforms:firstStrip?uniforms:null})
          if(this.stopped || rev!==this.revision)return
          firstStrip=false
          strip.data.set(new Uint8Array(this.memory.buffer,q.ptr,span*(end-y)*4))
          if(!writing){this.observe.writing?.();writing=true}
          this.ctx.putImageData(strip,0,y-top,0,0,span,end-y)
        }
      }))
      if(this.stopped || rev!==this.revision)return
    }
    if(this.stopped)return
    this.painted=rev
    if(rev===this.revision)this.observe.plate(this.wave,this.norms,this.executions)
  }
}
