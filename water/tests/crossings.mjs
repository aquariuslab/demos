import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
function machine(){
 const m=new WebAssembly.Instance(mod).exports
 m.ss_v12_init();m.ss_rod_scale(3)
 return m
}
const receipts=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
const n=488281250000000n,M=n/2n,wrap=x=>(x%M+M)%M
const edge=c=>M*BigInt(c)/12n
const flip=(m,l,s,p,v)=>A.ok(m.ss_mark_flip(l,s,p,v&255))
const drive=(m,l)=>m.ss_rod_channel_exact(l)
let checks=0,hits=0,spills=0
// Recompute the 24 uncontracted interval queries for each changed lane.
// Unchanged lanes come from a separate machine with no interventions.
function compare(m,ref,lanes,t) {
 const N=m.ss_rod_sites(),S=m.ss_rod_sheets()
 hits+=m.ss_rod_cut_contains(t)
 for(const x of [m,ref])x.ss_wsim_begin(t)
 const sum=receipts(ref)
 for(const l of lanes){
  let q=0n
  for(let c=0;c<12;c++){
   const a=N/2n*BigInt(c)/12n,b=N/2n*BigInt(c+1)/12n
   for(const h of [t*2n,t*2n+1n]){
    const d=m.ss_sheet_excess(l,N,h,a,b,S)
    sum[c]+=d-ref.ss_sheet_excess(l,N,h,a,b,S)
    q+=((c+l)&1)?d:-d
   }
  }
  A.equal(drive(m,l),q,'lane '+l+' at '+t)
 }
 A.deepEqual(receipts(m),sum,'sectors at '+t)
 checks++
}
{
 const m=machine(),ref=machine(),lanes=[0,14,473,1982,2047]
 for(let j=0;j<lanes.length;j++){
  const l=lanes[j]
  for(let r=0;r<12;r++)for(let h=0;h<2;h++){
   const offset=BigInt((r*71+j*97+h*151)%492-246)
   const p=2n*wrap(edge(r)+offset)+BigInt(h)
   flip(m,l,24+r*2+h,p,(r+1)*(h?-1:1))
  }
 }
 const leap=k=>compare(m,ref,lanes,wrap(BigInt(k)))
 leap(0)
 for(const k of [1,9,-7,-255,254,0,-256,256,-201,40,0]){
  A.equal(m.ss_rod_cut_contains(wrap(BigInt(k))),1)
  leap(k)
 }
 for(const k of [-257,259,512,-1031,0])leap(k)
 // A phase can land exactly on any of the 12 unequal seams, on
 // either side of the clock origin. Mix time jumps and fresh inputs.
 for(let k=0;k<140;k++){
  const t=(k*89%477)-238
  const lane=lanes[k%lanes.length],sheet=k+987
  const p=2n*wrap(edge(k%12)+BigInt(17-k))+BigInt(k%2)
  const previous=receipts(m)
  flip(m,lane,sheet,p,37);A.deepEqual(receipts(m),previous)
  A.equal(m.ss_rod_cut_contains(0n),1)
  leap(t)
  flip(m,lane,sheet,p,37^19);leap(-t)
  flip(m,lane,sheet,p,19);leap(t+2)
 }
 // Expansion and re-entry in a borrowed machine must leave the parent cut.
 const prior=receipts(m),held=drive(m,473)
 m.ss_visit_enter(3)
 try{
  m.ss_rod_scale(3);m.ss_mark_load(0)
  flip(m,473,4,edge(1)*2n-2n,41)
  for(const t of [1n,0n,129n,5n])compare(m,ref,[473],t)
 }finally{m.ss_visit_leave()}
 A.deepEqual(receipts(m),prior);A.equal(drive(m,473),held)
 leap(16)
}
{
 // A common wave of opposite amplitudes cancels across sheets. A point
 // can mask one of the cancelled rows. Mix in an independent odd wave,
 // a partial width, a tier change and a covered steering actuator.
 const m=machine(),ref=machine(),l=1982
 const pack=(s,k,d)=>s+k*2**20+d*2**26
 const head=edge(11)*2n+(1n<<44n)-64n
 for(const i of [0,1])flip(m,l,pack(896+64*i,44,52),head,i?37:-37)
 flip(m,2047,pack(64,44,52),head,23)
 flip(m,2047,pack(192,42,41),head+1n,-18)
 A.ok(m.ss_sheet_edit(959,l,head,11))
 function read(t){compare(m,ref,[0,l,2047],wrap(BigInt(t)))}
 read(0);read(117)
 for(const [s,p] of [[959,head],[1002,head-2n]]){
  flip(m,l,s,p,128);read(33);read(32)
  flip(m,l,s,p,128^17);read(-1);read(0)
  flip(m,l,s,p,17);read(75)
 }
 flip(m,0,0,4n,-31);read(1);flip(m,0,0,4n,-31);read(32)
 for(const tier of [2,0,1,2,3]){
  m.ss_rod_scale(tier);ref.ss_rod_scale(tier)
  for(const k of [33,32,0,1,-1])read(k)
 }
 flip(m,l,pack(960,44,52),head,37);read(0);read(33)
 A.ok(m.ss_mark_load(0));read(0);read(1)
}
{
 // More simultaneous independent crossings than fit in scratch. A full
 // schedule shortens the interval, never the physical intervention.
 const m=machine(),ref=machine()
 const list=[]
 if(m.ss_mark_ptr()+65536>m.memory.buffer.byteLength)m.memory.grow(1)
 for(let l=0;l<2048;l++)for(let j=0;j<2;j++){
  const p=wrap(edge((l+j)%12)-1n-BigInt(j)),v=1+(l*5+j)%63
  flip(m,l,500+j,2n*p,v);list.push([l,p,v])
 }
 for(const t of [0n,1n,2n,1n,0n,M-1n,M,M+1n]){
  if(!m.ss_rod_cut_contains(t))spills++
  for(const x of [m,ref])x.ss_wsim_begin(t)
  const expected=receipts(ref),delta=Array(2048).fill(0n)
  for(const [l,p,d] of list){
   const x=wrap(p+t),c=Number(((x+1n)*12n-1n)/M)
   const v=-2n*BigInt(d)
   expected[c]+=v;delta[l]+=((c+l)&1)?v:-v
  }
  A.deepEqual(receipts(m),expected)
  for(let l=0;l<2048;l++)A.equal(drive(m,l)-drive(ref,l),delta[l])
 }
 A.ok(spills>1)
}
{
 // Different time laws in the same lane. Keep the complete packets
 // inspectable while every pair fits inside a sector. The first
 // incomplete pair on each beam sets the two ends of the interval.
 const m=machine(),ref=machine(),l=1982,seam=edge(11),width=2n**44n
 const pack=(s,k,d)=>s+k*2**20+d*2**26
 const even=(seam-358n)*2n,odd=(seam-437n)*2n+1n
 flip(m,l,pack(0,44,63),even,37)
 flip(m,l,pack(131072,44,63),odd,-19)
 const read=k=>compare(m,ref,[l],wrap(BigInt(k)))
 read(0)
 A.equal(m.ss_rod_cut_contains(357n),1)
 A.equal(m.ss_rod_cut_contains(358n),0)
 A.equal(m.ss_rod_cut_contains(M-436n),1)
 A.equal(m.ss_rod_cut_contains(M-437n),0)
 A.equal(m.ss_mark_dx(l,131071,even-2n*(width-1n)),37)
 A.equal(m.ss_mark_dx(l,262143,odd-2n*(width-1n)),-19)
 for(const t of [1,357,-436,358,359,357,0,-436,-437,-438,0])read(t)
 // Odd tail starts one slot earlier on the second half layer.
 const low=edge(10)
 const third=(low+width+301n)*2n+1n
 flip(m,l,pack(262144,44,63),third,29)
 read(0)
 A.equal(m.ss_rod_cut_contains(301n),1)
 A.equal(m.ss_rod_cut_contains(302n),0)
 for(const t of [300,301,302,303,302,301,-89,0])read(t)
 // A point changes the inherited material even when a wave has no
 // direct impulse. This also moves the indices of exposed rows.
 flip(m,l,pack(900000,6,5),seam*2n+12n,18)
 flip(m,l,pack(900001,8,2),seam*2n+93n,-13)
 read(0)
 for(const [lane,sheet,p] of [[0,1,even],[l,2,even],[l,131073,odd],[l,900000,seam*2n+12n]]){
  flip(m,lane,sheet,p,128)
  for(const t of [1,257,301,302,0,-1])compare(m,ref,[0,l],wrap(BigInt(t)))
  flip(m,lane,sheet,p,128)
  read(0)
 }
 for(const tier of [2,1,0,3]){
  for(const w of [m,ref])w.ss_rod_scale(tier)
  for(const t of [0,1,-1,358,302,0])compare(m,ref,[0,l],wrap(BigInt(t)))
 }
}
{
 // Allocate both ends of the same scratch. Dense mixed rows must
 // remain exact on exhaustion and after a cold recomputation.
 const m=machine(),ref=machine(),l=82
 if(m.ss_mark_ptr()+65536>m.memory.buffer.byteLength)m.memory.grow(1)
 const k=6*2**20+5*2**26
 for(let j=0;j<2053;j++){
  const h=2n*(edge(11)+BigInt(j%51))+BigInt(j%2)
  flip(m,l,k+j,h,j%63+1)
 }
 for(let j=0;j<7;j++)flip(m,80,j,2n*(edge(1)-1n-BigInt(j)),37)
 for(const t of [0,1,2,4,8,-1,255,-256,257,0])compare(m,ref,[80,l],wrap(BigInt(t)))
}
console.log(JSON.stringify({checks,hits,spills,independentLaneComparisons:8*2048}))
