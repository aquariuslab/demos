# Exhaustive partition of the first-return map on the complete post-wrap integer lattice.
# Keep y = 128*x + c in 2^-57 units. Split only where the unrounded binade or wrap changes.
# Fail on a halfway case at 2^-50 (then parity would depend on x), a fractional return, any
# missing interval, an unexpected shift, a changed tau, or a second result for nonzero x.
from math import gcd
H=3602879701896397
T=7074237752028440*128
D=(H+64)//128
assert H/2**57==.025 and T/2**57==float.fromhex('0x1.921fb54442d18p+2')
def ceil128(v):return (v+127)//128
pending=[(0,D,0)]
finished=[]
for n in range(1,254):
    nxt=[]
    for lo,hi,c in pending:
        while lo<hi:
            bits=(128*lo+c+H).bit_length()
            end=min(hi,ceil128((1<<bits)-c-H))
            assert lo<end
            u=1<<max(0,bits-53)
            q,r=divmod(c+H,u)
            assert u<=128 and not (u==128 and 2*r==u)
            k=u*(q+int(2*r>u or (2*r==u and q%2)))
            split=max(lo,min(end,ceil128(T-k)))
            if lo<split:nxt.append((lo,split,k))
            if split<end:
                assert (k-T)%128==0
                finished.append((split,end,n,(k-T)//128))
            lo=end
    pending=nxt
assert not pending
pos=0
for lo,hi,n,c in sorted(finished):
    print(lo,hi,n,c)
    assert lo==pos
    pos=hi
assert pos==D
print('period stride',D,'gcd',gcd(9215836590949,D))
R=9215836590949
I=1404212428951
assert D==28147497671066
assert R*I%D==1
assert ((-I)%D) > (2**32-1)//251
assert divmod((1<<19)*R,D)==(171658,9379375621884)
assert (32767*I+32768*(D-1))<2**64
assert ((1<<19)*R+34*D)<2**64
for lo,hi,n,c in finished:
    assert (lo==0 and hi==1) or lo>=1
    assert (hi<=R) or (lo>=R)
    assert n==251+int(lo<R)
    assert c==D*int(lo<R)-R-int(lo==0)
print('Every coordinate covered. All return times and displacements proved.')
