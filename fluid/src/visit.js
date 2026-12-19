// a grant carries one observation request regardless of pose count.
// while the writer is parked, use the parent port or the child's own
// input slots. a new gesture forks after the currently applied prefix.
const WORLD = 28 * 65536
export function writer(stage, program, script, present) {
  const memory = stage.memory, port = program.bytes.contacts
  if (port?.buffer !== memory.buffer || port.length !== 224) throw Error('Missing contact port')
  const worker = new Worker(script)
  let inputs, capacity, frontier, start, loan, count=0
  let seq = 0, live, failed, retiring, retired = false
  const view = (type,at,length) => {
    if (at < WORLD || at % type.BYTES_PER_ELEMENT) throw Error('View outside the fluid world')
    return new type(memory.buffer, at, length)
  }
  function fault(error) {
    failed = error
    worker.terminate()
    live?.reject(error)
    live = null
  }
  worker.onerror = event => fault(new Error(event.message || 'Fluid writer stopped'))
  worker.onmessageerror = () => fault(Error('Fluid message failed'))
  worker.onmessage = ({data:f}) => {
    if (f.error || !live || f.seq !== seq) return fault(Error(f.error || 'Invalid commit'))
    const {resolve, reject} = live
    live = null
    try {
      if (f.closed) { retired = true; worker.terminate() }
      else if (!f.idle && !retiring) {
        if(!inputs){
          if(f.input<f.work.state+f.work.stateBytes || f.input+32*f.capacity!==f.bytes)
            throw Error('Invalid input region')
          capacity=f.capacity
          inputs=view(Float32Array,f.input,24*capacity)
        }
        frontier=f.events
        f.xyz = view(Float32Array, f.xyz, 3*f.count)
        f.ids = view(Uint32Array, f.ids, f.count)
        f.inlet = view(Float32Array,f.inlet,3)
        f.box = view(Float32Array, f.box, 3)
        f.obstacle = view(Float32Array, f.obstacle, 6*f.obstacles)
        present(f)
      }
      resolve(f)
    } catch (err) { reject(err) }
  }
  function grant(op, args = {}) {
    if (live || retired || failed) return Promise.reject(failed || Error('Writer occupied'))
    const done = new Promise((resolve,reject) => { live = {resolve, reject} })
    try { worker.postMessage({op, seq:++seq, ...args}) } catch (err) { fault(err) }
    return done
  }
  let tail = grant('open', {memory, mod:program.mod, at:port.byteOffset})
  // One reader and one writer can overlap. Bind the incoming contact
  // once, before the first word. The worker owns its extent until reply.
  function offer(which,shape){
    if(retiring||!inputs||shape.length!==6||count>=capacity)return false
    if(!count){
      // A second arrival during a long grant cannot touch either the
      // writer's source or its destination, even on an immediate fork.
      start=loan==null?frontier:loan===2*capacity?capacity:2*capacity
    }
    const small=start!==2*capacity && count<32
    const dest=small?port:inputs
    const i=small?7*count:8*(start+count)
    dest[i]=which
    dest.set(shape,i+1)
    count++
    return true
  }
  function request(op, date, phase=0, now=0, flags=0, begin=false){
    const n=count, base=start
    if(n)loan=base
    count=0
    const run=tail.then(()=>{
      if(retiring)return
      return grant(op,{n,start:base,begin,date,phase,now,flags})
    }).finally(()=>{if(n)loan=undefined})
    tail=run
    return run
  }
  return {
    memory, get busy(){return !!live}, get done(){return tail},
    get offered(){return count}, offer, request,
    close() {
      if (!retiring) retiring = tail.catch(()=>{}).then(() => failed ? undefined : grant('close'))
      return retiring
    }
  }
}
