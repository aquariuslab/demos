/* Exact Clifford+T amplitudes. See proofs/lean/exact.lean.
 * Two pass h particles per amplitude. Each particle stores two signed
 * 27-bit coefficients. The first five pairs of spare bits hold n and k.
 * Trit 1 in cell zero selects this layout, trit 2 selects the ghz pair.
 * Gate scratch holds only the two amplitudes under transformation. */
typedef struct { int32_t a,b,c,d; } amp;
#define LOW54 ((UINT64_C(1)<<54)-1)
#define LOW27 ((UINT64_C(1)<<27)-1)

static unsigned metadata(void) {
    unsigned word=0;
    for (unsigned i=0;i<5;i++) word |= (unsigned)(decode(i)>>54)<<(2*i);
    return word;
}
static void set_meta(unsigned n, unsigned k) {
    unsigned word=n|(k<<3);
    for (unsigned i=0;i<5;i++)
        encode(i,(decode(i)&LOW54)|((uint64_t)((word>>(2*i))&3u)<<54),1);
}
int q_exact_n(void) { return exact_mode() ? (int)(metadata()&7u) : Q_INVALID; }
int q_exact_k(void) { return exact_mode() ? (int)(metadata()>>3) : Q_INVALID; }

static int32_t digit(uint64_t x) {
    return (int32_t)((x&LOW27)^(1u<<26)) - (1<<26);
}
static amp read_amp(unsigned i) {
    uint64_t l=decode(2*i), r=decode(2*i+1);
    return (amp){digit(l),digit(l>>27),digit(r),digit(r>>27)};
}
static void write_pair(unsigned j, int32_t a, int32_t b) {
    uint64_t digits=((uint64_t)a&LOW27)|(((uint64_t)b&LOW27)<<27);
    encode(j,(decode(j)&~LOW54)|digits,1);
}
static void write_amp(unsigned i, amp x) {
    write_pair(2*i,x.a,x.b);
    write_pair(2*i+1,x.c,x.d);
}
int q_exact_init(unsigned n, unsigned basis) {
    if (n<1 || n>7 || basis>=(1u<<n)) return Q_INVALID;
    for (unsigned i=0;i<256;i++) encode(i,i==2*basis,1);
    set_meta(n,0);
    return Q_OK;
}
static int readable(unsigned i) {
    int n=q_exact_n();
    return n>0 && i<(1u<<n);
}
int32_t q_exact_coeff(unsigned i, unsigned part) {
    if (!readable(i) || part>3u) return INT32_MIN;
    return digit(decode(2*i+part/2)>>(27*(part&1u)));
}
int64_t q_exact_prob(unsigned i, unsigned part) {
    if (!readable(i) || part>1u) return INT64_MIN;
    amp x=read_amp(i);
    int64_t a=x.a,b=x.b,c=x.c,d=x.d;
    return part ? a*(b-d)+c*(b+d) : a*a+b*b+c*c+d*d;
}

/* The sum of coefficient squares over the register is 2^k.
 * For k<=50 every coefficient is at most 2^25 in magnitude.
 * A butterfly fits in int32_t even before reduction. */
static amp merge_amp(amp x, amp y, int sign) {
    return (amp){x.a+sign*y.a,x.b+sign*y.b,x.c+sign*y.c,x.d+sign*y.d};
}
static unsigned factors(amp x) {
    if (((x.a^x.c)|(x.b^x.d))&1) return 0;
    return ((x.a|x.b)&1) ? 1u : 2u;
}
static amp reduce_amp(amp x, unsigned cut) {
    if (cut==1) return (amp){(x.b-x.d)/2,(x.a+x.c)/2,(x.b+x.d)/2,(x.c-x.a)/2};
    if (cut==2) return (amp){x.a/2,x.b/2,x.c/2,x.d/2};
    return x;
}
static int hadamard(unsigned n, unsigned mask) {
    unsigned k=(unsigned)q_exact_k()+1u, size=1u<<n;
    /* The unscaled butterfly squares to 2I. A common third factor of
     * sqrt(2) would imply a common factor in the canonical input.
     * Find the reduction before writing so a rejected gate is atomic. */
    unsigned cut=k<2 ? k : 2;
    for (unsigned i=0;i<size && cut;i++) if (!(i&mask)) {
        amp x=read_amp(i),y=read_amp(i|mask);
        unsigned a=factors(merge_amp(x,y,1)), b=factors(merge_amp(x,y,-1));
        if (a<cut) cut=a;
        if (b<cut) cut=b;
    }
    if (k-cut>50u) return Q_FULL;
    for (unsigned i=0;i<size;i++) if (!(i&mask)) {
        amp x=read_amp(i),y=read_amp(i|mask);
        write_amp(i,reduce_amp(merge_amp(x,y,1),cut));
        write_amp(i|mask,reduce_amp(merge_amp(x,y,-1),cut));
    }
    set_meta(n,k-cut);
    return Q_OK;
}
static amp rotate_amp(amp x, unsigned turns) {
    while (turns--) x=(amp){-x.d,x.a,x.b,x.c};
    return x;
}
int q_exact_gate(unsigned op, unsigned first, unsigned second) {
    int width=q_exact_n();
    if (width<1 || op>Q_SWAP || first>=(unsigned)width ||
        (op<Q_CX ? second!=0 : (first==second || second>=(unsigned)width)))
        return Q_INVALID;
    unsigned u=1u<<first,v=1u<<second,size=1u<<width;
    if (op==Q_H) return hadamard((unsigned)width,u);
    for (unsigned i=0;i<size;i++) if (i&u) {
        if (op==Q_X || op==Q_Y || op==Q_CX || op==Q_SWAP) {
            if ((op==Q_CX || op==Q_SWAP) && (i&v)) continue;
            unsigned j=i^(op==Q_CX ? v : op==Q_SWAP ? u|v : u);
            amp x=read_amp(i), y=read_amp(j);
            write_amp(i,op==Q_Y ? rotate_amp(y,2) : y);
            write_amp(j,op==Q_Y ? rotate_amp(x,6) : x);
        } else {
            if (op==Q_CZ && !(i&v)) continue;
            unsigned turns=op==Q_T ? 1u : op==Q_TDG ? 7u :
                           op==Q_S ? 2u : op==Q_SDG ? 6u : 4u;
            write_amp(i,rotate_amp(read_amp(i),turns));
        }
    }
    return Q_OK;
}
