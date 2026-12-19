// Validate the memory ABI at every build. The dylink.0 memory-size
// subsection includes all static data and the once-only init word.
import {readFileSync} from 'node:fs'
import assert from 'node:assert/strict'
import {openCoast} from '../src/engine/shoreLink.js'
const mod=new WebAssembly.Module(readFileSync(process.argv[2]))
const [info]=WebAssembly.Module.customSections(mod,'dylink.0')
const bytes=new Uint8Array(info)
let pos=0
function uleb(){
  let n=0
  for(let s=0;s<=28;s+=7){
    assert.ok(pos<bytes.length)
    const v=bytes[pos++]
    n+=(v&127)*2**s
    if(v<128)return n
  }
  throw Error('bad dylink.0')
}
assert.equal(uleb(),1)
uleb()
const size=uleb()
assert.ok(size<=303*65536 && uleb()<=16 && uleb()===0)
assert.deepEqual(WebAssembly.Module.imports(mod).map(x=>x.module+'.'+x.name).sort(),
  ['GOT.mem.__heap_base','env.__memory_base','env.__stack_pointer','env.__table_base','env.memory'])
const memory=new WebAssembly.Memory({initial:768,maximum:4096,shared:true})
for(let i=0;i<3;i++){
  const {exports:m}=await openCoast(mod,memory,i)
  assert.equal(m.memory,memory)
  const keep=new Float32Array(memory.buffer,m.ss_beach_fp_keep_ptr(),1)
  if(!i)keep[0]=.125
  assert.equal(keep[0],.125)
  assert.ok(m.ss_beach_rec_ptr()>=400*65536)
}
console.log('Coast regions verified, shared static bytes',size)
