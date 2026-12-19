// The solar input is independent of the signed 120 Hz lattice date.
import {readFileSync} from "node:fs"
import {strict as A} from "node:assert"
import ts from "typescript"
const source = ts.transpile(readFileSync("src/engine/sun.ts","utf8"),{module:ts.ModuleKind.ESNext,target:ts.ScriptTarget.ES2022})
const {ShoreSun,position}=await import("data:text/javascript;base64,"+Buffer.from(source).toString("base64"))
const s=new ShoreSun(), w={sunElev:0,sunAzim:0}, today=+new Date(2026,11,18,17,0,0)
s.read(w,today,false)
const visible={...w}
A.equal(s.minute,1020)
A.ok(Math.abs(w.sunElev-.06723)<.0001)
s.read(w,today+300,false)
A.ok(w.sunElev<visible.sunElev)
s.set(w,0,today)
A.ok(!s.live&&w.sunElev<0)
const midnight={...w}
s.read(w,today+3600000,false)
A.deepEqual(w,midnight)
s.set(w,1020,today)
A.deepEqual(w,visible)
s.set(w,null,today+3600000)
A.ok(s.live&&s.minute===1080&&w.sunElev<0)
const vector=()=>[Math.cos(w.sunElev)*Math.sin(w.sunAzim),Math.sin(w.sunElev),Math.cos(w.sunElev)*Math.cos(w.sunAzim)]
for(const date of [new Date(2024,1,29),new Date(2026,2,21),new Date(2026,5,21),new Date(2026,11,21)]){
  let last,crossings=0
  for(let m=0;m<=1440;m++){
    position(w,date,m)
    const ray=vector()
    A.ok(Math.abs(Math.hypot(...ray)-1)<1e-12)
    if(last){
      A.ok(Math.hypot(...last.map((v,i)=>ray[i]-v))<.0045)
      if(last[1]*ray[1]<0)crossings++
    }
    last=ray
  }
  A.equal(crossings,2)
}
console.log("solar continuity 5760 minutes, two horizon crossings per day, manual and live restore")
