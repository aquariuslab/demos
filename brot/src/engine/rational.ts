function bigToDoubleQ(q: bigint, qBits: number): number {
  if (q === 0n) return 0;
  const neg = q < 0n;
  const mag = neg ? -q : q;
  const shift = mag.toString(2).length - 54;
  const mant = shift >= 0 ? Number(mag >> BigInt(shift)) : Number(mag) * 2 ** -shift;
  const val = mant * 2 ** (shift - qBits);
  return neg ? -val : val;
}

// The centre orbit alone needs absolute coordinates. Write the scaled
// rational recurrence into the visit's idle reference field at arbitrary qBits.
export function rationalOrbit(out:Float64Array,re:bigint,im:bigint,degree:number,nova:boolean,qBits=736){
  const q=BigInt(qBits),one=1n<<q,d=BigInt(degree),k=d-1n;
  const tolShift=2n*q-92n;
  const tol=tolShift>0n?(1n<<tolShift):1n;
  let x=nova?one:re,y=nova?0n:im;
  const a=nova?re:0n,b=nova?im:0n;
  for(let i=0;i<out.length;i+=2){
    const u=bigToDoubleQ(x,qBits),v=bigToDoubleQ(y,qBits);
    if(!Number.isFinite(u+v)||Math.max(Math.abs(u),Math.abs(v))>1e14)return i/2;
    out[i]=u;out[i+1]=v;
    let r=(x*x-y*y)>>q,s=(x*y)>>(q-1n);
    if(degree===5)[r,s]=[(r*r-s*s)>>q,(r*s)>>(q-1n)];
    const den=r*r+s*s;
    if(!den)return i/2+1;
    const nx=(k*x+(r<<(2n*q))/den)/d+a,ny=(k*y-(s<<(2n*q))/den)/d+b;
    if((nx===x && ny===y)||((nx-x)**2n+(ny-y)**2n)<tol)return i/2+1;
    x=nx;y=ny;
  }
  return out.length/2;
}
