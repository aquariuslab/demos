import {shift} from "./returnMap";
import {FRAC_BITS} from "./landmarks";
import {
  exactFromChart,
  solveDyadicFilamentSheets,
  type DyadicChartDescriptor,
  type DyadicFilamentSeed,
} from "./dyadicChart";

// Critical orbit, its first derivative and half its second derivative.
// d_k=0 gives a stationary image, not an escape boundary in c-space.
const P=912n,Q=1n<<P,oneQ=2**-Number(P),scale=2**-FRAC_BITS;
type Ray={k:number,escape:number,re:bigint,im:bigint,c:bigint,d:bigint,ar:number,ai:number,safe:number,third:number};
function refine(a:number,b:number,k:number):Ray|undefined {
  let c=BigInt(Math.round(a/oneQ)),d=BigInt(Math.round(b/oneQ));
  let targetX=0n,targetY=0n,ar=0,ai=0;
  for(let pass=0;pass<10;pass++){
    let x=0n,y=0n,u=0n,v=0n,h=0n,j=0n;
    for(let n=0;n<k;n++){
      const H=(2n*(x*h-y*j)+u*u-v*v)>>P;
      j=(2n*(x*j+y*h+u*v))>>P;h=H;
      const U=Q+((2n*(x*u-y*v))>>P);
      v=(2n*(x*v+y*u))>>P;u=U;
      const X=c+((x*x-y*y)>>P);
      y=d+((2n*x*y)>>P);x=X;
      if(x*x+y*y>4n*Q*Q)return;
    }
    if(u*u+v*v<1n<<600n){
      targetX=x;targetY=y;ar=Number(h)*oneQ;ai=Number(j)*oneQ;
      break;
    }
    let den=2n*(h*h+j*j);
    if(!den)return;
    c-=(u*h+v*j)*Q/den;d-=(v*h-u*j)*Q/den;
  }
  if(!ar&&!ai)return;
  // On a disk of radius r the displacement at n is <= L_n*r.
  // E and F bound the residuals after the linear and quadratic terms
  // divided by r² and r³. Retain strict escape inequalities and
  // exclude all other images, including the conjugate.
  let x=0n,y=0n,L=0,safe=1,E=0,F=0,third=0;
  const tx=Number(targetX)*oneQ,ty=Math.abs(Number(targetY)*oneQ);
  for(let n=1;n<2200;n++){
    const z=Math.hypot(Number(x)*oneQ,Number(y)*oneQ);
    if(n<=k){F=2*z*F+2*L*E;E=2*z*E+L*L;if(n===k)third=F}
    L=(2*z+.00025)*L+1;
    const X=c+((x*x-y*y)>>P);y=d+((2n*x*y)>>P);x=X;
    const r=Number(x)*oneQ,i=Number(y)*oneQ,m=Math.hypot(r,i);
    let gap=Math.min(.00024,Math.abs(m-2)-1e-12);
    if(n!==k)gap=Math.min(gap,.25*Math.hypot(r-tx,Math.abs(i)-ty)-1e-12);
    safe=Math.min(safe,gap/L);
    if(!(safe>0))return;
    if(m>2){
      if(n<45 || n<=k || !Number.isFinite(third))return;
      if(targetY<0n){targetY=-targetY;d=-d;ai=-ai}
      const q=P-BigInt(FRAC_BITS);
      return {k,escape:n,c,d,ar,ai,safe,third:third*1.0001,
        re:(targetX+(1n<<(q-1n)))>>q,im:(targetY+(1n<<(q-1n)))>>q};
    }
  }
}
function root(a:number,b:number,k:number){
  for(let pass=0;pass<14;pass++){
    let x=0,y=0,u=0,v=0,h=0,j=0;
    for(let n=0;n<k;n++){
      const H=2*(x*h-y*j+u*u-v*v);j=2*(x*j+y*h+2*u*v);h=H;
      const U=2*(x*u-y*v)+1;v=2*(x*v+y*u);u=U;
      const X=x*x-y*y+a;y=2*x*y+b;x=X;
      if(x*x+y*y>4)return;
    }
    const m=h*h+j*j,q=u*u+v*v;
    if(!(m>.1&&m<1e18)||q>.001*m)return;
    if(q<1e-12){
      if(Math.hypot(x-a,Math.abs(y)-Math.abs(b))>.18)return;
      return {a,b,k,x,y:Math.abs(y)};
    }
    a-=(u*h+v*j)/m;b-=(v*h-u*j)/m;
  }
}
// Delay the escape screen until the root could actually be visible.
// An exactly repeated binary64 state has identical successors.
function escapes(a:number,b:number){
  let r=0,i=0,u=0,v=0;
  for(let t=0;t<2200;t++){
    if(r*r+i*i>4)return t>=45;
    if(t&&r===u&&i===v)return false;
    if(!(t&(t-1))){u=r;v=i}
    const X=r*r-i*i+a;i=2*r*i+b;r=X;
  }
  return false;
}
type Approx=NonNullable<ReturnType<typeof root>>
// Search globally indexed parameter seeds near this touch. A starting
// guess alone is never a witness. Refine the derivative zero, its image,
// and the complete critical orbit before selecting it.
function find(re:bigint,im:bigint,radius:number,first=false){
  const tx=Number(re)*scale,ty=Math.abs(Number(im)*scale);
  const list:Approx[]=[],reach=radius+.195;
  for(let l=Math.floor(512*(ty-reach));l<=512*(ty+reach);l++)for(let m=Math.floor(512*(tx-reach));m<=512*(tx+reach);m++){
    const a=(m+.5)/512,b=(l+.5)/512;
    if((a-tx)**2+(b-ty)**2>reach*reach || b<0||(a+1)**2+b*b<.0625)continue;
    const q=(a-.25)**2+b*b;
    if(q*(q+a-.25)<.25*b*b)continue;
    let x=0,y=0,u=0,v=0,h=0,j=0,tried=0;
    for(let n=1;n<=128 && tried<8;n++){
      const H=2*(x*h-y*j+u*u-v*v);j=2*(x*j+y*h+2*u*v);h=H;
      const U=2*(x*u-y*v)+1;v=2*(x*v+y*u);u=U;
      const X=x*x-y*y+a;y=2*x*y+b;x=X;
      if(x*x+y*y>4||h*h+j*j>1e20)break;
      if(n<3 || u*u+v*v>Math.min(625,.0004*(h*h+j*j)) ||
         (x-a)**2+(Math.abs(y)-b)**2>.05)continue;
      tried++;
      if((x-tx)**2+(Math.abs(y)-ty)**2>(radius+.045)**2)continue;
      const p=root(a,b,n);
      if(p&&Math.hypot(p.x-tx,p.y-ty)<radius+1e-10&&
         Math.hypot(p.x-x,p.y-Math.abs(y))<.045&&Math.hypot(a-p.x,b-p.y)<.195&&
         !list.some(r=>r.k===n&&Math.hypot(p.x-r.x,p.y-r.y)<1e-8)&&escapes(p.a,p.b))list.push(p);
    }
  }
  list.sort((p,q)=>Math.hypot(p.x-tx,p.y-ty)-Math.hypot(q.x-tx,q.y-ty))
  const rays:Ray[]=[];
  for(const q of list){
    const p=refine(q.a,q.b,q.k);
    if(!p)continue;
    rays.push(p);
    if(first)break;
  }
  return rays;
}
const abs=(x:bigint)=>x<0n?-x:x;
const number=(x:bigint)=>Number(x)*scale;

// Memoize one cell of parameter-space work. The key is a function
// of the exact aperture, so a cold visit makes the same selection.
const tile=1n<<BigInt(FRAC_BITS-22);
let cell:{x:bigint,y:bigint,rays:Ray[]}|undefined;
function local(re:bigint,im:bigint){
  const x=re&-tile,y=abs(im)&-tile;
  if(cell?.x!==x||cell.y!==y)cell={x,y,rays:find(x+tile/2n,y+tile/2n,2**-22)};
  let best:Ray|undefined,dist=Infinity;
  for(const p of cell.rays){
    const d=Math.hypot(number(p.re-re),number(p.im-abs(im)));
    if(d<dist){best=p;dist=d;}
  }
  return best;
}
// A deep address is W + d·2^-(736+lift), where W is the stationary
// image, not its rounded word key. Recover W by the same local solve
// on a fresh entry. Both signed coordinates must agree with that key.
export const densityOnset=210;
export const densityShift=(z:number)=>z>densityOnset?shift(z):0;
export function densityOrigin(re:bigint,im:bigint){
  const p=local(re,im),span=1n<<150n;
  if(!p||abs(re-p.re)>=span||abs(abs(im)-p.im)>=span)return;
  return {re:p.re,im:im<0n?-p.im:p.im};
}
export function holdDensity(re:bigint,im:bigint,pitch:number){
  const radius=Math.min(.16,9*pitch);
  const p=radius<1e-9?local(re,im):find(re,im,radius,true)[0];
  if(!p||Math.hypot(number(p.re-re),number(p.im-abs(im)))>radius)return;
  return {re:p.re,im:im<0n?-p.im:p.im};
}

let filamentCache: { key: string; sheets: DyadicFilamentSeed[] } | null = null;

export function getCachedFilamentSheets(): readonly DyadicFilamentSeed[] {
  return filamentCache?.sheets ?? [];
}

// A local proposal starts within two scaled radii of the stationary
// parameter and moves at most 1.6 sqrt(-2 log(1e-12)) radii. Enclose
// sixteen. The cubic remainder must stay below 1e-7 physical pixels.
// The two spare Julia slots carry the projected value and the unused
// escape-reference slots carry the jet, scale and verified escape.
// Beyond single-chart stationary rays (or on any child dyadic chart past 10^210..10^1000+),
// bind directly to BigInt-solved boundary-filament importance sheets (u[22]=2).
export function densityOrbit(
  u: Float64Array,
  re: bigint,
  im: bigint,
  dyadicChart?: DyadicChartDescriptor,
  filamentOut?: Float64Array,
) {
  u[26]=0;
  if(u[6]<12)return;
  const hasDyadic = !!dyadicChart && dyadicChart.depth > 0;
  if (!hasDyadic) {
    const p=local(re,im);
    if(p){
      const lift=densityShift(u[6]);
      // Keep the true pixel exponent in slot 16. In this chart a regular
      // parameter displacement has exponent -lift and a stationary
      // displacement has exponent -lift/2, so both project into this disk.
      const pixel=u[15]*2**(u[16]+lift);
      const x=number(p.re-re)/pixel,y=number((im<0n?-p.im:p.im)-im)/pixel;
      if(lift){
        u[26]=lift;u[10]=x;u[11]=y;
        u[17]=0;u[22]=0;
      }
      if(Math.abs(x)<=u[3]*.5-2&&Math.abs(y)<=u[2]*.5-2){
        const half=Math.hypot(u[2],u[3])*.5,mag=Math.hypot(p.ar,p.ai);
        const width=Math.sqrt(half*pixel/mag),r=16*width;
        if(r<p.safe && (p.third*r*r/pixel)*r<=1e-7){
          u[10]=x;u[11]=y;u[17]=p.escape;
          u[18]=half*p.ar/mag;u[19]=(im<0n?-1:1)*half*p.ai/mag;
          u[20]=width;u[21]=p.k;u[22]=1;
          return;
        }
      }
      if (lift) return;
    }
  }

  // Generalized arbitrary-depth boundary-filament importance sampling (u[22] = 2)
  if (!filamentOut || (!hasDyadic && u[6] <= densityOnset)) return;
  const exact = hasDyadic
    ? exactFromChart(dyadicChart!, re, im)
    : { re, im, qBits: FRAC_BITS };
  const cacheKey = `${exact.qBits}:${exact.re.toString(16)}:${exact.im.toString(16)}`;
  let sheets: DyadicFilamentSeed[];
  if (filamentCache && filamentCache.key === cacheKey) {
    sheets = filamentCache.sheets;
  } else {
    sheets = solveDyadicFilamentSheets(exact.re, exact.im, exact.qBits, 4, 45, 2400);
    filamentCache = { key: cacheKey, sheets };
  }
  if (sheets.length === 0) return;

  // Lift exponent so pscale = mant * 2^(exp + lift) stays around 2^-20 (zero double underflow past 10^1000)
  const lift = Math.max(0, -20 - Math.trunc(u[16]));
  const halfPx = Math.hypot(u[2], u[3]) * 0.5;
  u[26] = lift;
  u[20] = halfPx;
  u[21] = sheets.length;
  u[22] = 2;
  u[17] = sheets[0].escapeIter;
  filamentOut.fill(0);
  for (let i = 0; i < sheets.length && i < 8; i++) {
    const s = sheets[i];
    const lm = Math.hypot(s.jacRe, s.jacIm) || 1;
    const off = i * 8;
    // Slight deterministic sub-viewport stagger across distinct solved sheets so intersecting arcs separate cleanly
    const ang = (i * 2.399963229728653) % (Math.PI * 2);
    const radPx = i === 0 ? 0 : Math.min(u[2], u[3]) * 0.12 * (0.4 + 0.2 * i);
    filamentOut[off + 0] = Math.cos(ang) * radPx;
    filamentOut[off + 1] = Math.sin(ang) * radPx;
    filamentOut[off + 2] = s.jacRe / lm;
    filamentOut[off + 3] = s.jacIm / lm;
    filamentOut[off + 4] = s.curvRe;
    filamentOut[off + 5] = s.curvIm;
    filamentOut[off + 6] = s.escapeIter;
    filamentOut[off + 7] = 1.0 / (1.0 + 0.15 * i);
  }
}
