import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'

const mod=new WebAssembly.Module(readFileSync('public/space/softspace_vessel12.wasm'))
const fresh=()=>new WebAssembly.Instance(mod).exports
const a=fresh(),b=fresh(),N=488281250000000n,P=N/2n,seam=(P*11n/12n)*2n
A.ok(a.ss_mark_ptr()+2048*16<=a.memory.buffer.byteLength,'initial lane overlays')
// Independent integral. Remove the unperturbed phase at every sector on
// both layers, including phase discontinuities at the cut and its inverse.
function direct(l,t,lo,hi){
 let acc=0n
 for(let c=0n;c<12n;c++)for(const j of [0n,1n]){
  const at=(m,h)=>h?m.ss_sheet_excess(l,N,2n*t+j,P*c/12n,P*(c+1n)/12n,h):0n
  const cut=h=>at(a,h)-at(b,h)
  acc+=((BigInt(l)+c)&1n?1n:-1n)*(cut(hi)-cut(lo))
 }
 return acc
}
const put=(l,s,k,tag,p,v)=>()=>A.equal(a.ss_mark_flip(l,s+2**20*k+2**26*tag,p,v&255),1)
let tests=0,nonzero=0
for(const l of [538,577]){
 a.ss_rod_scale(3)
 A.equal(a.ss_sheet_edit(975,l,seam-38n,37),1)
 const changes=[put(l,960,44,52,seam,23),put(l,960,44,52,seam+1n,-19),
   put(l,971,0,0,seam-10n,128),put(l,975,0,0,seam-38n,17),
   put(l,999,0,0,seam-3n,-37),put(l,0,0,0,0n,-63),put(l,1,0,0,1n,63),
   put(l,750000,44,63,N-2n,-53),put(l,799999,0,0,N-14n,128),
   put(l,997,5,0,128n,7),put(l,999999,0,0,N-1n,-17)]
 for(const edit of changes)edit()
 for(const tier of [3,2,3]){
  a.ss_rod_scale(tier);b.ss_rod_scale(tier)
  const count=a.ss_rod_sheets()
  const times=[0n,1n,2n,3n,5n,18n,19n,20n,21n,65n,P/12n,P-1n,P,P+1n,73n*P+13n,1n<<43n,(1n<<44n)-1n]
  for(const t of times){
   for(const [lo,hi] of [[0,0],[0,1],[0,count],[1,2],[960,971],[971,972],[975,976],[974,981],[999,count],[1000,1000],[1000,1024],[750000,799999],[799999,800000],[750000,881072],[881071,999999],[999999,1000000]]){
    if(hi>count)continue
    const v=a.ss_rod_band(l,t,lo,hi)
    A.equal(v,direct(l,t,lo,hi),[l,tier,t,lo,hi].join('/'))
    tests++;if(v)nonzero++
   }
  }
  A.equal(a.ss_rod_band(l,0n,0,count+1),-(1n<<63n))
 }
 for(const edit of changes.reverse())edit()
 A.equal(a.ss_mark_count(),0)
 A.equal(a.ss_rod_band(l,19n,975,976),direct(l,19n,975,976))
 A.equal(a.ss_sheet_edit(975,l,seam-38n,0),1)
 A.equal(a.ss_rod_band(l,19n,0,1000000),0n)
}
A.ok(nonzero>0)
console.log('exact contact interval integrals',tests,'nonzero',nonzero)
