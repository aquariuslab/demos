import {readFileSync} from 'node:fs'
import {strict as A} from 'node:assert'
import {buildSync} from 'esbuild'
const compiled=buildSync({stdin:{contents:"export * from './returnMap';export {acquire} from './branch'",resolveDir:'src/engine',loader:'ts'},bundle:true,format:'esm',write:false})
const {returnMap,opticalOrigin,onset,shift,rootR,rootI,coordinate,readCoordinate,acquire,origin}=await import('data:text/javascript;base64,'+Buffer.from(compiled.outputFiles[0].contents).toString('base64'))
import {CURATED_LANDMARKS,decimalStringToQ736,computePixelScaleExp,computeBaseHalfHeight,q736ToWords,doubleExpToQ736} from '../src/engine/landmarks.ts'
const wasm=readFileSync('./public/space/softspace_brot.wasm')
const m=new WebAssembly.Instance(new WebAssembly.Module(wasm)).exports
m.ss_v12_init();m.ss_brot_visit_ptr(4096)
const mem=m.memory.buffer,u=new Float64Array(mem,m.ss_brot_uniforms_ptr(),64)
const w=1206,h=2622
function view(z,pan=0,r=0,W=w,H=h,base={re:rootR,im:rootI}){
 const {re:rootR,im:rootI}=base
 const {mant,exp}=computePixelScaleExp('mandelbrot',W,H,H,z)
 const x=doubleExpToQ736(pan*mant,exp+shift(z)),y=doubleExpToQ736(r*mant,exp+shift(z))
 u.fill(0);u.set([0,1,W,H,0,0,z,computeBaseHalfHeight('mandelbrot',W,H),Math.min(100000,256*Math.ceil((512+z*80)/256)),1,0,0,2,1.12,0,mant,exp,0,0,0,1,-704])
 q736ToWords(rootR,new Uint32Array(mem,m.ss_brot_center_re_ptr(),25));q736ToWords(rootI,new Uint32Array(mem,m.ss_brot_center_im_ptr(),25))
 const skip=returnMap(u,rootR+x,rootI+y)
 A.equal(m.ss_v12_reference(0,9),9)
 m.ss_plate_refine(1)
 const p=m.ss_plate_prepare()
 A.ok(p,'no projection '+z)
 const lens=new Float32Array(mem,p,128),cmd=new Uint32Array(mem,p+512,27)
 A.equal(lens[116],1);A.equal(cmd[26],9);A.ok(lens.every(Number.isFinite))
 // A local prefix may have either parity. Check the two values as
 // delivered to the optical continuation, independently of colour time.
 A.equal(lens[93],2)
 const start=lens[22]-(skip-u[55])
 A.ok(Number.isInteger(start)&&start>=7)
 const plane=new Float32Array(mem,cmd[1],1024)
 for(let j=0;j<2;j++){
   const ref=4*(7+((start-7+j)&1))
   A.deepEqual(lens.slice(96+4*j,100+4*j),plane.slice(ref,ref+4))
 }
 const probe=(a,b)=>{
  m.ss_brot_probe_pixel(a,b)
  const [iter,esc,smooth,distance]=new Float64Array(mem,m.ss_brot_probe_out_ptr(),8)
  return {iter,esc,smooth,distance}
 }
 return {lens,cmd,skip,mant,exp,x,y,probe,plane}
}
function exact(z,b,base={re:rootR,im:rootI,prefix:7}){
 const {re:rootR,im:rootI,prefix}=base
 const Q=BigInt(Math.max(864,-b.exp+164)),unit=1n<<Q
 const prod=(x,y,a,c)=>[(x*a-y*c)>>Q,(x*c+y*a)>>Q]
 let x=rootR<<(Q-736n),y=rootI<<(Q-736n)
 for(let pass=0;pass<8;pass++){
   let a=0n,c=0n,d=0n,e=0n,l
   for(let i=1;i<=prefix+2;i++){
     let f=prod(a,c,d,e),g=prod(a,c,a,c)
     d=unit+2n*f[0];e=2n*f[1];a=g[0]+x;c=g[1]+y
     if(i===prefix)l=[a,c,d,e]
   }
   a-=l[0];c-=l[1];d-=l[2];e-=l[3]
   const q=d*d+e*e,xx=((a*d+c*e)<<Q)/q,yy=((c*d-a*e)<<Q)/q
   if(!xx&&!yy)break
   x-=xx;y-=yy
 }
 const t=Q-736n-BigInt(shift(z))
 const mx=BigInt(b.mant*2**52)<<(Q+BigInt(b.exp)-53n)
 const esc=(px,py)=>{
  const cx=x+(b.x<<t)+BigInt(2*px+1-w)*mx,cy=y+(b.y<<t)+BigInt(h-1-2*py)*mx
  let a=0n,c=0n,l=unit*unit*4n
  for(let i=0;i<b.skip+4096;i++){
   const v=a*a,j=c*c
   if(v+j>l)return i
   c=((2n*a*c)>>Q)+cy;a=((v-j)>>Q)+cx
  }
  return -1
 }
 return esc
}
// Replay the actual two-term lens after the shared polynomial. Crossing
// the old rebase boundary must not resume an unrelated critical prefix.
function optical(b,px,py){
 const o=b.lens, x=(px+.5-w/2+o[118]+o[110])*o[20],y=(h/2-.5-py+o[119]+o[111])*o[20]
 let dx=0,dy=0
 for(let k=54;k>=24;k-=2){
   const a=dx+o[k]+o[k+32],c=dy+o[k+1]+o[k+33]
   dx=a*x-c*y;dy=a*y+c*x
 }
 for(let j=0;j<4096;j++){
   const t=96+4*(j&1),a=o[t]+o[t+2],c=o[t+1]+o[t+3]
   if((a+dx)**2+(c+dy)**2>4)return j+o[22]+u[55]
   const nr=(2*a+dx)*dx-(2*c+dy)*dy
   dy=(2*a+dx)*dy+(2*c+dy)*dx;dx=nr
 }
 return -1
}
// A direct bigint orbit independently refines z9=z7 and checks the
// actual escape iteration. Exercise both sides of the old depth stop.
let verified=0
const original=m.memory.buffer
for(const z of [208,208.001,209.33,220,245,256,300,312.25,400,512,768,999,1024,1249.75,2000,4096,1e4,1e5,1e6,1e9]){
 for(const [dx,dy] of [[0,0],[103.375,-72.875]]){
   const b=view(z,dx,dy),truth=z<=2000?exact(z,b):null
   A.equal(m.memory.buffer,original)
   A.ok(Number.isSafeInteger(b.skip))
   if(z>208){
     for(const [real,v] of [[true,rootR+b.x],[false,rootI+b.y]]){
       const address=coordinate(real,v,z,0,true)
       A.equal(readCoordinate(real,address,z),v)
       A.throws(()=>readCoordinate(real,address,z+2),RangeError)
     }
   }
   const n=z<=512?30:z<=1024?12:z<=2000?3:30
   for(let i=0;i<n;i++){
     const px=Math.floor(((i*13)%6+.5)*w/6),py=Math.floor(((i*3)%5+.5)*h/5)
     const p=b.probe(px,py)
     A.ok(Number.isSafeInteger(p.iter)&&p.iter>=b.skip)
     if(truth){A.equal(p.iter,truth(px,py),'escape order at '+[z,dx,dy,px,py]);verified++}
   }
 }
}
console.log('independent bigint escape orders',verified,'and exact address round trips through 10^1000000000')

// Four independent holds at the same magnification, each on a different
// filament. Recover a previous address after replacing the cached chart.
// The reference below iterates the entire prefix and every later return.
const seeds=[
 [
  48.164666808448295,
  "-455588179730780205445631860721151127409304704902253033380414123666925330364000271412098611425603516593401548874238119680799670895093544371111038012115649255717691102473230579783490100124520376079425369514195361854044017545",
  "128441206699651184192631999366007703378663186380740329194867858173217916867254760516855759676454872862846845383742731047592383179131728578930819165444952323943040753500816453444630044993918509411274530173827062331782755254"
 ],
 [
  48.164666808448295,
  "-455588179730780205445631860721151127766813227560371619478484847077541427876535713679354838843185249649516065149704608314997746921175311793135304602716529490252030676834627342038506636562585450233834670358758789996068246409",
  "128441206699651184192631999366007702762247573929043944704047731435120815127568357812660918166588418108703976375305723824759324841415320878126532557216315040737175595823117647592556455821178386669359060703026372412194714550"
 ],
 [
  48.164666808448295,
  "-455588179730780205445631860721151128507874294260165494017314654621986594459568270000670050848637644825520053339006766170352508586713102057852245329821796598191350619782083199005369500872297147610575287091242566270177809289",
  "128441206699651184192631999366007703633632604099017431641369556487959272964175196972157684125025687417928442071169823457364755400469029684663550288066055817129785733897156396964771763327962708770267301489631547877779600310"
 ],
 [
  48.164666808448295,
  "-455588179730780205445631860721151127146889994393110391575284281830691291246182529132493005103599454510648441878877324048463637069634531333324130361943717620987770259008099457624330680053994648304864392130039136323156874121",
  "128441206699651184192631999366007701997596037754475263009041337732807041177106713291229801969858339694144423276343223663149787275677805953610806275619697970330645795065021181682517646147139926710230766412256877926625604534"
 ]
]
const local=seeds.map(([log,x,y])=>{
 const t=acquire(BigInt(x),BigInt(y),log)
 A.ok(t)
 const p=origin(t.re,t.im)
 A.ok(p.prefix>7)
 return p
})
A.equal(new Set(local.map(p=>p.re)).size,4)
let n=0
for(const z of [208.001,210,256,361.5,512,1024,1e5,1e9]){
 for(const p of local){
   const b=view(z,142.25,-335.125,w,h,p)
   A.equal(m.memory.buffer,original)
   const restored=origin(p.re+b.x,p.im+b.y,true)
   A.deepEqual(restored,p)
   for(const [real,v]of [[true,p.re+b.x],[false,p.im+b.y]]){
     const label=coordinate(real,v,z,0,true,real?p.re:p.im)
     A.equal(readCoordinate(real,label,z),v)
     A.throws(()=>readCoordinate(real,label,z+2),RangeError)
   }
   if(z>1024)continue
   const ref=exact(z,b,p)
   for(const [x,y]of [[0,0],[603,1311],[108,20],[1041,2412],[194,1831],[620,1195],[816,500],[460,1646]]){
     const expected=ref(x,y)
     A.equal(b.probe(x,y).iter,expected,'local escape order at '+[z,p.prefix,x,y])
     A.equal(optical(b,x,y),expected,'optical escape order at '+[z,p.prefix,x,y])
     n++
   }
 }
}
console.log('local return agreement',n,'prefix lengths',local.map(p=>p.prefix))

// The two slower spirals use the same signed register and two return
// slots. Check the transport against direct high-precision iteration
// across both the optical transition and the address exponent change.
let count=0
for(const [index,prefix,period] of [[2,24,1],[4,5,2]]){
  const spec=CURATED_LANDMARKS.mandelbrot[index]
  const re=decimalStringToQ736(spec.centerRe),im=decimalStringToQ736(spec.centerIm)
  const p=origin(re,im,true)
  A.ok(p && p.prefix===prefix)
  A.equal(p.fixed,period===1)
  for(const z of (period===1?[96,120,156,208,208.01,256,699,1024,1e9]:[208.001,256,699,1024,1e9])){
    const b=view(z,142.25,-335.125,w,h,p)
    A.equal(m.memory.buffer,original)
    A.equal(opticalOrigin(re+b.x,im+b.y,z),p)
    if(z>onset)for(const [real,q] of [[true,re+b.x],[false,im+b.y]]){
      const tag=coordinate(real,q,z,0,true,real?re:im)
      A.equal(readCoordinate(real,tag,z),q)
    }
    if(z>1024)continue
    const probe=exact(z,b,p)
    for(const [x,y]of [[0,0],[603,1311],[108,20],[1041,2412],[194,1831],[620,1195],[816,500],[460,1646]]){
      const expected=probe(x,y)
      const label=[index,z,x,y]
      A.ok(expected>0,'independent order '+label)
      A.equal(b.probe(x,y).iter,expected,'native order '+label)
      A.equal(optical(b,x,y),expected,'optical order '+label)
      count++
    }
  }
}
console.log('named returns at exact escape order',count)
