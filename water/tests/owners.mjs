// The lane sum and the twelve sector sums can each conceal an effect
// that remains observable in the 3D liquid. Rebuild all four contributions
// from independent prefix measurements on both half layers.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const module=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const m=new WebAssembly.Instance(module).exports
m.ss_v12_init()
let checks=0,points=0
const groups=[0,1,2,3]
const read=lane=>groups.map(g=>m.ss_rod_parcel_exact(lane+2048*g))
const halves=lane=>groups.flatMap(g=>[0,1].map(side=>m.ss_rod_half_exact(lane+2048*g,side)))
const sum=l=>l.reduce((a,b)=>a+b,0n)
function check(t,lanes){
 m.ss_wsim_begin(t)
 const n=m.ss_rod_sites(),s=m.ss_rod_sheets()
 for(const lane of lanes){
  const expected=groups.map(()=>0n),split=Array(8).fill(0n)
  for(let c=0;c<12;c++){
   const a=n*BigInt(c)/24n,b=n*BigInt(c+1)/24n
   for(const half of [2n*t,2n*t+1n]){
    // Intersect each sector with the eight actual material blocks.
    // This uses neither the crossing calendar nor the 16-part index.
    for(let h=0;h<8;h++){
      const x=n*BigInt(h)/16n,y=n*BigInt(h+1)/16n
      const l=s===1&&x>a?x:a,r=s===1&&y<b?y:b
      if(l>=r)continue
      const upto=rows=>rows?m.ss_sheet_excess(lane,n,half,l,r,rows):0n
      split[h]+=(s===1?upto(1):upto((h+1)*s/8)-upto(h*s/8))*((lane+c)%2?1n:-1n)
    }
    let prior=0n
    for(let g=0;g<(s===1?1:4);g++){
     const stop=s===1?1:(g+1)*s/4
     const upto=m.ss_sheet_excess(lane,n,half,a,b,stop)
     const owner=s===1?Number(a/(n/8n)):g
     expected[owner]+=(upto-prior)*((lane+c)%2?1n:-1n)
     prior=upto
    }
   }
  }
  A.deepEqual(halves(lane),split,'halves in lane '+lane+' date '+t+' sheets '+s)
  A.deepEqual(read(lane),expected,'lane '+lane+' date '+t+' sheets '+s)
  A.equal(sum(expected),m.ss_rod_channel_exact(lane))
  checks+=4
 }
}
const flip=(lane,row,origin,dx)=>A.equal(m.ss_mark_flip(lane,row,origin,dx&255),1)
for(const tier of [0,1,2,3]){
 m.ss_rod_scale(tier);A.ok(m.ss_mark_load(0))
 const n=m.ss_rod_sites(),s=m.ss_rod_sheets()
 const seam=k=>2n*(n*BigInt(k)/24n)
 const lanes=[0,11,684,2047]
 const phases=[0n,1n,2n,255n,256n,257n,194582n,n/2n-1n,n/2n,n/2n+1n,0n]
 for(const l of lanes){
  for(let c=1;c<=12;c++){
   for(let h=0;h<=1;h++){
    const row=s===1?0:(c%4)*s/4+h
    flip(l,row,seam(c)-2n+BigInt(h),h?37:-19)
    points++
   }
  }
  // In one sheet the newly exposed interior seam preserves the
  // sector, even as the left site changes from one half to the other.
  for(let h=1n;h<=7n;h+=2n){
   for(const parity of [0n,1n]){
    const site=s===1 ? n*h/8n-2n+parity : seam(Number(h))+parity+2n
    const row=s===1 ? 0 : Number(h)*s/8-1+Number(parity)
    flip(l,row,site,31);points++
   }
  }
  A.ok(m.ss_sheet_edit(s-1,l,seam(3)+1n,27))
 }
 for(const t of phases)check(t,lanes)
 for(const l of lanes){
  flip(l,0,seam(8)-2n,19^29)
  check(2n,lanes);check(n/2n-1n,lanes)
  flip(l,0,seam(8)-2n,29)
  A.ok(m.ss_rod_edit(l,0n,0))
 }
 for(const t of phases.toReversed())check(t,lanes)
}
A.ok(m.ss_mark_load(0))
const n=m.ss_rod_sites(),l=2047
const head=2n*(n*11n/24n)
const key=s=>s+44*2**20+63*2**26
check(0n,[l]);const initial=read(l)
// Opposite changes on distinct quarters cancel on the entire lane.
// Each 2^61-leaf family has its own signed contribution.
flip(l,key(0),head,37);flip(l,key(750000),head,-37)
check(0n,[l])
const delta=read(l).map((v,j)=>v-initial[j])
A.equal(sum(delta),0n)
A.equal(delta[0],-delta[3]);A.equal(Number(delta[0]<0n?-delta[0]:delta[0]),4*37*131072)
A.equal(delta[1],0n);A.equal(delta[2],0n)
// A transverse slab touches two quarters. Point precedence includes
// a zero override, and rebasing keeps the completed reading intact.
flip(l,key(240000),head+1n,17)
flip(l,249999,head+1n,128);flip(l,250000,head+1n,19)
for(const t of [0n,1n,32n,33n,n/2n-1n,0n])check(t,[l])
const parent=read(l),parentSplit=halves(l)
m.ss_visit_enter(2)
try{
 A.ok(m.ss_mark_load(0));m.ss_rod_scale(0);flip(l,0,0n,39)
 check(22n,[l])
}finally{m.ss_visit_leave()}
A.deepEqual(read(l),parent);A.deepEqual(halves(l),parentSplit)
check(0n,[l])
console.log(JSON.stringify({owners:checks,halves:2*checks,points,cancellation:delta.map(Number)}))
