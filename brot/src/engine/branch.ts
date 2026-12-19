// A local address for a hold away from the opening spiral. A repelling
// two-cycle obeys z^2 + z + c + 1 = 0. Solve that identity at the point
// chosen by the existing potential search, retaining its whole prefix.
// A chart is disposable. Reentry derives it from the existing two axes.
const Q=864n,one=1n<<Q,guard=128n
// For |z| <= 2 the residual z² + z + c + 1 has derivative
// (2z+1)d + 1. Either signed axis can move by the full span.
// In the complex 1-norm, |2z+1| <= 4 sqrt(2)+1 < 7. The
// linear change is below 2(7|d|+1) spans, hence 16(|d|+1).
// Use the next binary disk to *find* a candidate. Still require
// the full nonlinear return and both rounded axes to agree.
function aperture(extent:bigint){
 const search=Q-guard-extent-4n
 return {search,limit:one<<search,span:1n<<extent}
}
type Disk=ReturnType<typeof aperture>
// Always keep the original solution when it exists. The camera
// admits 114 bits of signed displacement. A second search can use
// 128 instead of 150 without discarding a single address bit.
const wide=aperture(150n),local=aperture(128n)
const abs=(x:bigint)=>x<0n?-x:x
const round=(x:bigint)=>(x+(1n<<(guard-1n)))>>guard
type Tail={re:bigint,im:bigint,prefix:number,x:bigint,y:bigint,d:bigint,e:bigint,span:bigint,parameter:{re:bigint,im:bigint}}
let tail:Tail|undefined
function trace(a:bigint,b:bigint,end:number,{search,limit}:Disk,detect=false){
 let x=0n,y=0n,d=0n,e=0n
 for(let k=1;k<=end;k++){
   const nx=a+((x*x-y*y)>>Q),ny=b+((x*y)>>(Q-1n))
   const nd=one+((x*d-y*e)>>(Q-1n)),ne=(x*e+y*d)>>(Q-1n)
   x=nx;y=ny;d=nd;e=ne
   // An escape or a derivative outside the recoverable disk ends
   // this trace. The earlier iterates can still own a valid return.
   if(x*x+y*y>4n*one*one||abs(d)+abs(e)>limit)return {end:k}
   if(detect&&k>=8){
     const u=a+x+one+((x*x-y*y)>>Q),v=b+y+((x*y)>>(Q-1n))
     if(((abs(u)+abs(v))<<search)<one+abs(d)+abs(e))return {near:k}
   }
 }
 return {x,y,d,e}
}
function refine(a:bigint,b:bigint,prefix:number,window:bigint,disk:Disk):Tail|undefined{
 if(prefix<8)return
 let re=a<<guard,im=b<<guard
 const lx=4n*(re+one),ly=4n*im
 if(lx*lx+ly*ly<=one*one)return
 // Newton correction uses the analytic derivative of the full orbit.
 for(let step=0;step<16;step++){
   const z=trace(re,im,prefix,disk)
   if(z?.x===undefined)return
   const {x,y,d,e}=z
   const u=re+x+one+((x*x-y*y)>>Q),v=im+y+((x*y)>>(Q-1n))
   const r=d+one+((x*d-y*e)>>(Q-1n)),s=e+((x*e+y*d)>>(Q-1n))
   const m=r*r+s*s
   if(!m)return
   const cx=((u*r+v*s)<<Q)/m,cy=((v*r-u*s)<<Q)/m
   if(abs(cx)+abs(cy)<=16n){
     if(abs(u)+abs(v)>(one>>232n))return
     const cr=round(re),ci=round(im)
     if(abs(cr-a)+abs(ci-b)>=window)return
     return {re:cr,im:ci,prefix,x,y,d,e,span:disk.span,parameter:{re,im}}
   }
   re-=cx;im-=cy
 }
}
export function acquire(re:bigint,im:bigint,log:number){
 // Keep a further fifteen bits below the current field of view. At
 // these magnifications even a 16K-wide view retains subpixel aim.
 const bits=Math.floor(log*Math.LOG2E*Math.LN10)
 if(bits<120)return
 const window=1n<<BigInt(736-bits-15)
 return solve(re,im,log,window,wide)??solve(re,im,log,window,local)
}
function solve(re:bigint,im:bigint,log:number,window:bigint,disk:Disk){
 if(window<=disk.span)return
 const end=trace(re<<guard,im<<guard,16384,disk)?.end
 if(!end)return
 for(const n of [2,1,3]){
   const found=refine(re,im,end-n,window,disk)
   if(found){
     // The same cycle can solve the identity at many later iterates.
     // Derive its first appearance from the rounded axes on both paths.
     const root=disk===wide?find(found.re,found.im,wide):locate(found.re,found.im)
     if(root&&found.re===root.re&&found.im===root.im){
       tail=root
       return {re:root.re,im:root.im,log}
     }
   }
 }
}
export function recover(re:bigint,im:bigint,cold:boolean){
 if(tail&&abs(re-tail.re)<tail.span&&abs(im-tail.im)<tail.span)return tail
 if(!cold)return
 const root=locate(re,im)
 if(root&&abs(re-root.re)<root.span&&abs(im-root.im)<root.span)return tail=root
}
function locate(re:bigint,im:bigint){
 // The two signed axes alone must identify the same first return,
 // including after the disposable chart is gone.
 return find(re,im,wide)??find(re,im,local)
}
function find(re:bigint,im:bigint,disk:Disk){
 const {span}=disk
 const p=trace(re<<guard,im<<guard,16384,disk,true)?.near
 if(!p)return
 const found=refine(re,im,p,span*2n,disk)
 if(found)return refine(found.re,found.im,p,span,disk)

}

// A self-contained address can omit low bits only if this precise
// prefix reproduces the same signed parameter on reopening.
export function recoverSeed(re:bigint,im:bigint,prefix:number,trim:bigint){
 if(trim<128n||trim>736n||prefix<8||prefix>=16384)return
 const p=refine(re,im,prefix,2n<<trim,local)
 if(p)return locate(p.re,p.im)
}

// Dynamic-precision two-cycle root refinement for child dyadic charts beyond Q=864.
// Uses Q = BigInt(qBits + 128) so Newton continuation has zero fixed-window ceiling.
export function refineDynamicCycle(
  reQ: bigint,
  imQ: bigint,
  qBits: number,
  prefix: number,
): { re: bigint; im: bigint; qBits: number; prefix: number } | undefined {
  if (prefix < 4 || qBits < 736) return undefined;
  const g = 128n;
  const Qd = BigInt(qBits) + g;
  const qm1 = Qd - 1n;
  const oneD = 1n << Qd;
  const fourD = 4n * oneD * oneD;
  let re = reQ << g;
  let im = imQ << g;
  for (let step = 0; step < 16; step++) {
    let x = 0n, y = 0n, d = 0n, e = 0n;
    let ok = true;
    for (let k = 1; k <= prefix; k++) {
      const nx = re + ((x * x - y * y) >> Qd);
      const ny = im + ((x * y) >> qm1);
      const nd = oneD + ((x * d - y * e) >> qm1);
      const ne = (x * e + y * d) >> qm1;
      x = nx; y = ny; d = nd; e = ne;
      if (x * x + y * y > fourD) { ok = false; break; }
    }
    if (!ok) return undefined;
    const u = re + x + oneD + ((x * x - y * y) >> Qd);
    const v = im + y + ((x * y) >> qm1);
    const r = d + oneD + ((x * d - y * e) >> qm1);
    const s = e + ((x * e + y * d) >> qm1);
    const m = r * r + s * s;
    if (m === 0n) return undefined;
    const cx = ((u * r + v * s) << Qd) / m;
    const cy = ((v * r - u * s) << Qd) / m;
    re -= cx;
    im -= cy;
    if (abs(cx) + abs(cy) <= 16n) {
      const half = 1n << (g - 1n);
      return { re: (re + half) >> g, im: (im + half) >> g, qBits, prefix };
    }
  }
  return undefined;
}
