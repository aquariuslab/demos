// Test the deployed entry document, including the script compiled by Vite.
import {readFileSync as read} from "node:fs"
import {runInNewContext} from "node:vm"
import {strict as A} from "node:assert"
import {createHash} from "node:crypto"
const name=JSON.parse(read("package.json")).name.replace(/^aquarius-/,"")
const html=read("dist/index.html","utf8")
const boot=html.match(/<script id="world-files" ([^>]+)>([\s\S]*?)<\/script>/)
const code=html.match(/<\/canvas><script>([\s\S]*?)<\/script>/)
const entry=html.match(/src="\.\/(assets\/index-[\w-]+\.js)"/)
A.ok(boot && code && entry && boot.index<entry.index)
const js=read("dist/"+entry[1],"utf8")
const dataset=Object.fromEntries([...boot[1].matchAll(/data-(\w+)="([^"]+)"/g)].map(x=>[x[1],x[2]]))
const tag={dataset}
const origin="https://"+name+".aquariuslab.org/"
const calls=[]
runInNewContext(boot[2],{URL,document:{currentScript:tag,baseURI:origin},location:new URL(origin),
  fetch:async u=>{calls.push(u);return {ok:true}}})
A.equal(calls.length,name==="beach"?2:1)
A.equal(new Set(calls).size,calls.length)
A.equal(tag.requests.size,calls.length)
A.ok(!html.includes('as="fetch"'))
for(const [key,path] of Object.entries(dataset)){
 const kind=key==="arrival"?"arrival":"softspace_"+name
 const ext=key==="arrival"?".key.gz":".wasm"
 const bytes=read("public/space/"+kind+ext)
 const digest=createHash("sha256").update(bytes).digest()
 A.equal(path,"./assets/"+kind+"-"+digest.toString("hex").slice(0,16)+ext)
 A.ok(calls.includes(new URL(path,origin).href))
 A.ok(js.includes(path) && js.includes("sha256-"+digest.toString("base64")))
 A.deepEqual(read("dist/"+path),bytes)
 A.deepEqual(read("dist/space/"+kind+ext),bytes)
}
const {instance:{exports:m}}=await WebAssembly.instantiate(read("dist/"+dataset.program),{})
const raw=new Uint8Array(m.memory.buffer,m.ss_plate_source())
const src=new TextDecoder().decode(raw.subarray(0,raw.indexOf(0)))
A.equal(src,read("native/plate.frag","utf8"))
const sources=[]
const gl={
  VERTEX_SHADER:1,FRAGMENT_SHADER:2,
  getExtension(){},createProgram(){return {}},createShader(type){return type},
  shaderSource(type,text){if(type===2)sources.push(text)},
  compileShader(){},attachShader(){},deleteShader(){},linkProgram(){},flush(){}
}
const canvas={getContext(type){A.equal(type,"webgl2");return gl}}
runInNewContext(code[1],{document:{getElementById(id){A.equal(id,name+"-viewport");return canvas}}})
A.deepEqual(sources,[src]);A.equal(canvas.pendingOptics.source,src)
console.log(name,"verified one request per input, fallback hashes and early shader identity")
