// One stationary finger, different delivery schedules. Dropped display
// callbacks must not change the volume or geometry accepted at this step.
import assert from 'node:assert/strict'
import {buildSync} from 'esbuild'
globalThis.document={hidden:false}
const output=buildSync({entryPoints:['src/engine/BeachComputerApp.ts'],bundle:true,
  write:false,format:'cjs',define:{'import.meta.env':'{}'}})
const mod={exports:{}}
Function('module','exports',output.outputFiles[0].text)(mod,mod.exports)
function pour(times,overrides={}){
  const a=Object.create(mod.exports.BeachComputerApp.prototype)
  a.world={footprints:[]}
  a.pool={simStep:630,latticeReady:true}
  a.stroke={hit:{x:-4.25578,z:-5.989806,hitKind:1},nextDrop:280,layers:0,dragged:false,...overrides}
  let calls=0
  a.commitContact=()=>calls++
  for(const t of times)a.pour(t)
  return {records:a.world.footprints,calls}
}
const regular=pour([279,280,412,544,676,808,940,1072,1700])
assert.equal(regular.records.length,7)
assert.equal(regular.calls,7)
for(const d of [1072,1800,3000]){
  assert.deepEqual(pour([d,d]),{records:regular.records,calls:1})
  assert.deepEqual(pour([280,581,d]),{records:regular.records,calls:3})
}
for(let n=0;n<7;n++){
  const next=280+132*n
  assert.deepEqual(pour([next-.1]).records,regular.records.slice(0,n))
  assert.deepEqual(pour([next]).records,regular.records.slice(0,n+1))
}
for(const state of [{dragged:true},{hit:{hitKind:2}}])assert.deepEqual(pour([2400],state),{records:[],calls:0})
console.log('seven layers agree at all deadlines and after gaps')
