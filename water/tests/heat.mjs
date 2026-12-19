// Independent visit, live OS-backed material words, unmodified release program.
import {readFileSync} from 'node:fs'
import {strict as assert} from 'node:assert'
import {webcrypto} from 'node:crypto'
import {transpile,ModuleKind,ScriptTarget} from 'typescript'
const js=transpile(readFileSync('src/engine/fluidKernel.ts','utf8'),
  {module:ModuleKind.ESNext,target:ScriptTarget.ES2022})
const {FluidKernel,CONTAINER_ORDER}=await import('data:text/javascript;base64,'+Buffer.from(js).toString('base64'))
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const vessel=process.argv[2]||'tumbler'
assert.ok(CONTAINER_ORDER.slice(0,4).includes(vessel))
const m=new WebAssembly.Instance(mod).exports
m.ss_v12_init()
const f=new FluidKernel()
const words=webcrypto.getRandomValues(new Uint32Array(f.count))
f.bindMachine(m,mod,words)
assert.deepEqual(f.materialWords,words)
assert.equal(m.pbit_vault_count(),0)
f.initContainedWater(vessel)
assert.equal(f.viscousHeatJ,0)
const initial=f.stateDigest()
f.applySplashImpulse(.54,.43,.52)
f.stepExact(26)
const prior=f.viscousHeat.slice(),tap=f.viscousHeatJ
assert.ok(tap>0 && Number.isFinite(tap))
f.triggerPourImpulse(1.34)
f.stepExact(90)
const last=f.viscousHeat.slice(),pour=f.viscousHeatJ,final=f.stateDigest()
assert.ok(last.every((v,i)=>v>=prior[i]&&Number.isFinite(v)))
assert.ok(pour>tap)
f.stepExact(-116)
assert.equal(f.stateDigest(),initial)
assert.equal(f.viscousHeatJ,0)
f.stepExact(26)
assert.deepEqual(f.viscousHeat,prior)
f.stepExact(90)
assert.equal(f.stateDigest(),final)
assert.deepEqual(f.viscousHeat,last)
console.log(JSON.stringify({vessel,count:words.length,tapJ:tap,pourJ:pour,replayed:116}))
