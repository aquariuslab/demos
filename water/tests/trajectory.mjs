import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {transpile, ModuleKind, ScriptTarget} from 'typescript'

const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const instance=()=>new WebAssembly.Instance(mod).exports
const load=async file=>import('data:text/javascript;base64,'+Buffer.from(transpile(
  readFileSync('src/engine/'+file+'.ts','utf8'),{module:ModuleKind.ESNext,target:ScriptTarget.ES2022}
)).toString('base64'))
const {FluidKernel,LATTICE_N,LATTICE_CELLS}=await load('fluidKernel')
function world(tier){
  const f=new FluidKernel(),m=instance()
  m.ss_v12_init()
  f.setVolumeScale(1.54,tier)
  f.initContainedWater('tumbler')
  f.bindMachine(m,mod,Uint32Array.from({length:f.count},(_,i)=>Math.imul(i+7,0x9e3779b9)))
  return {m,f}
}
// First test the native sheet against the independently executed signed
// lattice, including the sign bit at the twisted seam.
{
 const {f,m}=world(3)
 const host={
  latField:new Int32Array(LATTICE_CELLS),
  latMom:new Int32Array(LATTICE_CELLS),
  stepReversibleLattice(direction){
    const N = LATTICE_N;
    const f = this.latField;
    const p = this.latMom;
    const fwd = direction > 0;

    const kick = () => {
      for (let z = 0; z < N; z++) {
        const row = z * N;
        const mirrorRow = (N - 1 - z) * N;
        const north = z > 0 ? row - N : row;
        const south = z + 1 < N ? row + N : row;
        for (let x = 0; x < N; x++) {
          const i = row + x;
          const c = f[i];
          const west = x > 0 ? f[row + x - 1] : (-f[mirrorRow + N - 1] | 0);
          const east = x + 1 < N ? f[row + x + 1] : (-f[mirrorRow] | 0);
          const delta =
            (Math.trunc((west - c) / 4) +
              Math.trunc((east - c) / 4) +
              Math.trunc((f[north + x] - c) / 4) +
              Math.trunc((f[south + x] - c) / 4)) |
            0;
          p[i] = fwd ? (p[i] + delta) | 0 : (p[i] - delta) | 0;
        }
      }
    };
    const drift = () => {
      for (let i = 0; i < LATTICE_CELLS; i++) {
        f[i] = fwd ? (f[i] + p[i]) | 0 : (f[i] - p[i]) | 0;
      }
    };

    for (let sub = 0; sub < 2; sub++) {
      if (fwd) {
        kick();
        drift();
      } else {
        drift();
        kick();
      }
    }
  }
 }
 for(let i=0;i<1024;i++){
  f.latField[i]=host.latField[i]=i%32?Math.imul(13+i,0x96dd1ca5):-2147483648
  f.latMom[i]=host.latMom[i]=Math.imul(55+i,0x12345657)
 }
 const initial=f.stateDigest()
 for(const dir of [1,-1]){
  for(let j=0;j<137;j++)host.stepReversibleLattice(dir)
  m.ss_lattice_span(dir,137n)
  A.deepEqual(f.latField,host.latField)
  A.deepEqual(f.latMom,host.latMom)
 }
 A.equal(f.stateDigest(),initial)
}
function run(tier){
 const {m,f}=world(tier),limit=BigInt(m.ss_rod_sheets())*2048n*m.ss_rod_sites()
 const first=f.stateDigest(),times=2048000000
 f.stepExact(-times);const past=f.stateDigest()
 f.stepExact(-7);f.stepExact(7)
 A.equal(f.stateDigest(),past)
 f.stepExact(times)
 A.equal(f.stateDigest(),first)
 A.equal(f.inputs.size,0)
 A.ok(f.setContact(limit-2n,37));A.ok(f.setContact(limit-4n,19))
 f.triggerPourImpulse(1.29);f.stepExact(1)
 const values=()=>[m.memory.buffer.byteLength,m.ss_visit_bytes(),f.inputs.size,f.contactBytes]
 const start=values(),hist=new Map([[0,first],[3,f.stateDigest()]])
 A.equal(start[3],32)
 const buffer=m.memory.buffer
 for(const key of ['px','py','pz','vx','vy','vz','previous','current','body','latField','latMom','viscousHeat','rodEdits']){
  A.equal(f[key].buffer,buffer,key)
 }
 let transferred=0
 const undo=[]
 for(const ctor of [Uint8Array,Int32Array,Uint32Array,Float32Array,Float64Array]){
  const proto=ctor.prototype
  for(const k of ['set','slice']){
   const original=proto[k], own=Object.hasOwn(proto,k)
   proto[k]=function(...args){
    const src=k==='slice'?this:args[0]
    if(src?.buffer===m.memory.buffer && (k==='slice'||this.buffer!==src.buffer))transferred+=src.byteLength
    return original.apply(this,args)
   }
   undo.push(()=>{if(own)proto[k]=original;else delete proto[k]})
  }
 }
 try{
  for(const i of [29,73,127,174,287,361]){
   f.stepExact(i-f.simStep);hist.set(i,f.stateDigest());A.deepEqual(values(),start)
  }
  for(const i of [0,361,73,174,127,287,29,3,361]){
   f.stepExact(i-f.simStep)
   A.equal(f.stateDigest(),hist.get(i),'crossing '+i)
  }
 }finally{for(const fn of undo)fn()}
 A.equal(transferred,0)
 A.equal(f.decoder.wasmSim,m)
 A.equal(m.memory.buffer,buffer)
 A.equal(f.inputs.size,start[2])
 f.stepExact(2-f.simStep)
 A.ok(f.setContact(limit-4n,-19))
 f.triggerPourImpulse(1.29);f.stepExact(26)
 A.notEqual(f.stateDigest(),hist.get(29))
 console.log(String(limit),start,'bytes after replay',m.ss_visit_bytes(),'copied',transferred)
 return start
}
A.deepEqual(run(2),run(3))
