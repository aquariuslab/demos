// Adversarial current-state intervention. Lower-level test of a real assembled
// world, with momentum at its self-negating endpoint. A sign flip that loses
// the wall parity will put the particle in a different cell on return.
import {readFileSync} from 'node:fs'
import {strict as check} from 'node:assert'
const file=process.argv[2]||'native/fluid.wasm';
const program=new WebAssembly.Module(readFileSync(file));
const mem=new WebAssembly.Memory({initial:768,maximum:768,shared:true}),bytes=Buffer.from(mem.buffer);
const [lo,guard,hi]=new Uint32Array(WebAssembly.Module.customSections(program,'fluid.owner')[0]);
const sig=[];
for(const axis of [0,1,2]){
 for(const v of [-2147483648,-2147483647,2147483647]){
  Atomics.store(new Int32Array(mem.buffer),guard/4,0);
  const e=new WebAssembly.Instance(program,{env:{memory:mem}}).exports;
  check.equal(e.fluid_init(),1);check(e.fluid_step());
  const p=e.fluid_state(),stride=(e.fluid_mass()-p)/65536;
  const stage=bytes.subarray(p,p+e.fluid_state_bytes());
  for(let i=0;i<e.fluid_count();i+=41)stage.writeInt32LE(v,i*stride+12+4*axis);
  const ref=Buffer.from(stage);check(e.fluid_seek(0));check(e.fluid_seek(1));
  let miss=0;for(let i=0;i<e.fluid_count();i++)if(!ref.subarray(i*stride,(i+1)*stride).equals(stage.subarray(i*stride,(i+1)*stride)))miss++;
  console.log('xyz'[axis],v,miss,ref.equals(stage));if(!ref.equals(stage))process.exitCode=1;
 }
}
