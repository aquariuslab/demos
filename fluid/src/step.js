// The website lends the world to this writer for one command. Each pose
// is consumed at its original place in the sweep, even across a full port.
let e, port, seq = 0
const WORLD = 28 * 65536
const requireSuccess = result => {
  if (!result) throw Error('Fluid refused input at step ' + e.fluid_clock())
}
function publish(ms,status=1) {
  const count = e.fluid_count(), obstacles = e.fluid_obstacle_count()
  if (count > 65536 || count < 0 || obstacles < 0 || obstacles > 4) throw Error('Invalid observation')
  self.postMessage({
    seq, deferred:status===4, rejected:status===5, count, obstacles, step:e.fluid_clock(), phase:e.fluid_phase(), parts:e.fluid_parts(), dt:e.fluid_dt(), ms,
    inlet:e.fluid_inlet(), time:e.fluid_time(), emitStart:e.fluid_emit_start(), emitted:e.fluid_emit_count(),
    xyz:e.fluid_xyz(), ids:e.fluid_ids(), box:e.fluid_box(), obstacle:e.fluid_obstacle(),
    grip:e.fluid_grip_date(),gripPart:e.fluid_grip_part(),
    input:e.fluid_inputs(),capacity:e.fluid_capacity(),frontier:e.fluid_frontier(),
    bytes:e.fluid_bytes(), events:e.fluid_events(), legs:e.fluid_legs(),
    energy:e.fluid_energy(),
    work:{floor:e.fluid_floor(),forward:e.fluid_forward_count(),inverse:e.fluid_inverse_count(),
      forwardParts:e.fluid_forward_parts()>>>0,inverseParts:e.fluid_inverse_parts()>>>0,
      redo:e.fluid_redo_count(),stateBytes:e.fluid_state_bytes(),state:e.fluid_state(),
      inputs:e.fluid_input_bytes(),applied:e.fluid_applied(),opens:e.fluid_open_count(),rebuild:e.fluid_rebuild_count()}
  })
}
self.onmessage = ({data:q}) => {
  const start = performance.now()
  try {
    if (q.seq !== ++seq) throw Error('Lost writer grant')
    if (q.op === 'close') { self.postMessage({seq, closed:true}); self.close(); return }
    if (q.op === 'open') {
      if (e || q.memory.buffer.byteLength !== 768 * 65536 || !Number.isInteger(q.at) || q.at%4 || q.at < 64 || q.at + 896 > 65536)
        throw Error('Invalid parent memory')
      port = q.at
      // A shared Wasm module has an initialization guard in its data.
      // A previous world may have left arbitrary data at that address.
      const owner=WebAssembly.Module.customSections(q.mod,'fluid.owner')
      if(owner.length!==1 || owner[0].byteLength!==12) throw Error('Unmarked Fluid program')
      const [lo,guard,hi]=new Uint32Array(owner[0])
      if(lo!==WORLD || hi!==q.memory.buffer.byteLength || guard<lo || guard+4>hi || guard%4)
        throw Error('Invalid Fluid admission')
      Atomics.store(new Int32Array(q.memory.buffer),guard/4,0)
      e = new WebAssembly.Instance(q.mod, {env:{memory:q.memory}}).exports
      requireSuccess(e.fluid_init())
    } else {
      const action=q.op==='sample'?0:q.op==='seek'?1:q.op==='relative'?2:q.op==='step'?3:-1
      if(action<0)throw Error('Unknown grant')
      if (!Number.isInteger(q.n) || q.n<0 || q.n>e.fluid_capacity())throw Error('Invalid pose count')
      if(q.n && (!Number.isInteger(q.start)||!e.fluid_receive(port,q.n,q.start,q.begin?1:0))){
        // An inadmissible contact leaves the entire prior visit usable.
        publish(performance.now()-start,5)
        return
      }
      const status=e.fluid_request(action,q.flags??0,q.now??0,q.date,q.phase)
      requireSuccess(status)
      if(status===2 || status===3){self.postMessage({seq,idle:true,atInlet:status===3});return}
      publish(performance.now()-start,status)
      return
    }
    publish(performance.now()-start)
  } catch (error) {
    self.postMessage({seq, error:String(error)})
    self.close()
  }
}
