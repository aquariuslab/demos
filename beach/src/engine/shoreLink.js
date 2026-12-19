// The reader and the solver own separate mutable globals. All three
// row workers see the same solver, with one 64 KiB stack per worker.
// The ordinary module owns its memory and has no imports.
export async function openCoast(mod, region = null, band = 0) {
  if (!WebAssembly.Module.imports(mod).length) return WebAssembly.instantiate(mod, {})
  const page = 65536
  const memory = region || new WebAssembly.Memory({initial:448, maximum:4096, shared:true})
  // Pages 0..27 belong to the site. The reader stack uses page 28.
  const base = region ? (band>=0 ? 400 : 29)*page : page
  if(region && band===-1){
    // This is the unique admission before ANY row worker starts. LLVM's
    // memory initializer owns the static data and BSS of each image.
    // Re-arm its two once flags. Never clear pages owned by the site.
    const info=new Uint8Array(WebAssembly.Module.customSections(mod,'dylink.0')[0])
    let pos=0
    function uleb(){
      let n=0
      for(let shift=0;shift<=28 && pos<info.length;shift+=7){
        const b=info[pos++]
        n+=(b&127)*2**shift
        if(b<128)return n
      }
      throw Error('Invalid coast layout')
    }
    if(uleb()!==1)throw Error('Missing coast layout')
    uleb()
    const bytes=uleb()
    if(bytes<4 || bytes>303*page || bytes%4)throw Error('Invalid coast span')
    const words=new Int32Array(memory.buffer)
    for(const offset of [base,400*page])Atomics.store(words,(offset+bytes-4)/4,0)
  }
  const global = n => new WebAssembly.Global({value:"i32",mutable:true}, n)
  return WebAssembly.instantiate(mod, {
    env: {memory, __memory_base:base, __table_base:0, __stack_pointer:global(base-Math.max(0,band)*page)},
    "GOT.mem": {__heap_base:global(base+(region && band===-1 ? 303 : 304)*page)}
  })
}
