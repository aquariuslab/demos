import {strict as A} from 'node:assert'
import fs from 'node:fs'
const ex=new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync('public/space/softspace_vessel12.wasm'))).exports
let count=0
for(let tier=0;tier<4;tier++){
 ex.ss_rod_scale(tier)
 const N=ex.ss_rod_sites(),S=ex.ss_rod_sheets()
 A.equal(N*2048n*BigInt(S),10n**BigInt(15+3*tier))
 for(const sheet of [0,S-1])for(const k of [0n,N-1n,N*3n+21n]){
  const a=k%2n?N-1n:36n,b=(a+1n)%N
  const x=(k,s)=>ex.ss_sheet_position(sheet,201,N,k,s)
  const gap=x(k,b)+(b===0n?1280n*N:0n)-x(k,a)-256n
  A.equal(BigInt(ex.ss_sheet_hit(sheet,201,N,k,a)),gap)
  A.equal(x(k+1n,a),x(k,a)+gap-1024n)
 }
 for(const limit of [1,Math.min(S,17),Math.min(S,997)]){
  for(const k of [0n,1n,12n,47n]){
   const n=48n
   ex.ss_rod_edit(201,4n,23)
   let sum=0n
   for(let j=0;j<limit;j++)for(let i=k%2n;i<n;i+=2n){
    sum+=BigInt(ex.ss_sheet_hit(j,201,n,k,i)-1024);count++
   }
   A.equal(sum,ex.ss_sheet_excess(201,n,k,0n,n/2n,limit))
  }
 }
 ex.ss_wsim_begin(48n)
 console.log({tier,N,S,drive:ex.ss_rod_channel(201),count})
}
