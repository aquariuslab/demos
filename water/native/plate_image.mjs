// Keep the exact shader in the immutable program. Each copy addresses
// bytes already present in this same expansion. Zero ends the stream.
import {readFileSync,writeFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const src=readFileSync(new URL('./plate.frag',import.meta.url))
A.ok(src.length<65536 && !src.includes(0))
const prior=new Map(),code=[],lit=[]
function flush(){
 if(lit.length)code.push(lit.length,...lit)
 lit.length=0
}
for(let i=0;i<src.length;){
 const at=src.length-i>=4?prior.get(src.readUInt32BE(i)):undefined
 let n=0
 if(at!==undefined)while(n<130&&i+n<src.length&&src[at+n]===src[i+n])n++
 if(n>=4){
  flush()
  const delta=i-at
  code.push(128+n-3,delta&255,delta>>>8)
 }else{
  n=1;lit.push(src[i])
  if(lit.length===127)flush()
 }
 for(let j=i;j<i+n&&j+4<=src.length;j++)prior.set(src.readUInt32BE(j),j)
 i+=n
}
flush();code.push(0)
const decoded=[]
for(let i=0;i<code.length;){
 const token=code[i++]
 if(token===0){A.equal(i,code.length);break}
 if(token<128)for(let j=0;j<token;j++)decoded.push(code[i++])
 else{
  const from=decoded.length-(code[i++]+256*code[i++])
  A.ok(from>=0)
  for(let j=0;j<token-125;j++)decoded.push(decoded[from+j])
 }
}
A.deepEqual(Buffer.from(decoded),src)
writeFileSync(process.argv[2],Buffer.from(code))
