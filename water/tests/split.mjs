// Follow actual leaves independently. No popcount, packed prefix formula
// or native strip representation in the reference.
import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const fresh=()=>{const m=new WebAssembly.Instance(mod).exports;m.ss_rod_scale(3);return m}
const N=488281250000000n,H=N/2n,S=2n*(H*11n/12n),lane=7,sheet=53
const read=m=>[...new BigInt64Array(m.memory.buffer,m.ss_rod_receipts_ptr(),12)]
const add=(m,p,k,d,dx)=>m.ss_mark_flip(lane,sheet+k*2**20+(d-1)*2**26,p,dx&255)
function scatter(d,x){
 if(!d)return [x]
 return [...scatter(d-1,x),...scatter(d-1,-x)]
}
let hits=0,arcs=0
for(const [k,d] of [[2,2],[7,4],[8,8]]){
 const a=fresh(),b=fresh(),h=560n
 for(const m of [a,b])A.ok(m.ss_sheet_edit(sheet,lane,h,29))
 A.equal(add(a,h,k,k+1,37),0)
 for(const [p,x] of [[h,37],[h+1n,-19]]){
  const leaves=scatter(d,x)
  A.ok(add(a,p,k,d,x))
  for(let j=0;j<2**k;j++){
   const i=p-2n*BigInt(j),v=leaves[j%leaves.length]
   A.ok(add(b,i,0,1,v))
   A.equal(a.ss_mark_dx(lane,sheet,i),v)
  }
  // A point override can cancel a leaf and then restore exactly its parent.
  A.ok(add(a,p-2n,0,1,128))
  A.equal(a.ss_mark_dx(lane,sheet,p-2n),0)
  A.ok(add(a,p-2n,0,1,128))
  A.equal(a.ss_mark_dx(lane,sheet,p-2n),-x)
 }
 for(const n of [146n,460n,566n]){
  for(let layer=0n;layer<n;layer+=3n){
   for(let i=layer&1n;i<n;i+=2n){
    const hit=m=>m.ss_sheet_hit(sheet,lane,n,layer,i)
    A.equal(hit(a),hit(b));hits++
   }
   const i=layer*13n%(n/2n),j=i+(layer*17n+1n)%(n/2n+1n-i)
   for(const end of [sheet,sheet+1,1000000]){
    const q=m=>m.ss_sheet_excess(lane,n,layer,i,j,end)
    A.equal(q(a),q(b));arcs++
   }
  }
 }
 for(const t of [0n,1n,2n,278n,279n,280n,H-281n,H-279n,H-1n,H-S/2n-265n]){
  for(const m of [a,b])m.ss_wsim_begin(t)
  A.deepEqual(read(a),read(b));A.equal(a.ss_rod_channel(lane),b.ss_rod_channel(lane))
 }
 for(const [p,x] of [[h,37],[h+1n,-19]])A.ok(add(a,p,k,d,x))
 A.equal(a.ss_mark_count(),0)
}
console.log('independent hit numerators',hits,'signed aperture comparisons',arcs,'both parities')

// Intersect a tree with each translated sector. The independent oracle
// recursively splits partial subtrees and drops only complete zero sums.
function sum(x,width,lo,hi){
 if(lo>=width || hi<=0n)return 0
 if(width===1n)return x
 if(lo<=0n && hi>=width)return 0
 const mid=width/2n
 return sum(x,mid,lo,hi)+sum(-x,mid,lo-mid,hi-mid)
}
const b=fresh(),x=37
let count=0
for(const k of [1,2,3,13,31,32,33,43,44,45,46,47]){
 const m=fresh(),w=1n<<BigInt(k),p=S-92n
 const before=m.memory.buffer
 A.ok(add(m,p,k,k,x))
 A.equal(m.ss_mark_count(),1)
 for(const r of [0n,1n,2n,3n,17n,w/3n,w/2n,w-1n]){
  if(r>=w)continue
  A.equal(m.ss_mark_dx(lane,sheet,p-2n*r),sum(x,w,r,r+1n))
 }
 for(const tick of [0n,45n,46n,47n,48n,49n,50n,46n+w/3n,46n+w/2n,45n+w,46n+w,H-2n,H-1n]){
  for(const v of [m,b])v.ss_wsim_begin(tick)
  const base=read(b),head=p/2n+tick
  const delta=read(m).map((v,i)=>Number(v-base[i]))
  const oracle=delta.map((_,i)=>{
    let value=0
    for(const cycle of [-H,0n,H]){
      const left=H*BigInt(i)/12n+cycle,right=H*BigInt(i+1)/12n+cycle
      value-=2*sum(x,w,head-right+1n,head-left+1n)
    }
    return value
  })
  A.deepEqual(delta,oracle)
  A.equal(m.ss_rod_channel(lane)-b.ss_rod_channel(lane),oracle.reduce((a,v,i)=>a+(i%2?-v:v),0))
  count++
 }
 A.equal(m.memory.buffer,before)
 A.ok(add(m,p,k,k,x))
 A.equal(m.ss_mark_count(),0)
}
console.log('crossing and wrap, all 12 sectors and the actual lane drive',count,'up to',String(1n<<47n),'leaves in 16 bytes')
