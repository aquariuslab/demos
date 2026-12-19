// Open exactly one bounded gzip member produced by arrival.mjs. The input,
// byte planes and symbol tables borrow lifetimes which cannot yet contain
// a valid rewind key, an exchange or a published surface. No allocation.
struct TideBits {
    const unsigned char *p;
    uint32_t bit, end;
    bool bad;
    uint32_t peek(unsigned n) {
        if(bit>=end){bad=true;return 0;}
        // The eight-byte gzip trailer supplies safe lookahead at the end.
        uint32_t word;
        __builtin_memcpy(&word,p+(bit>>3),4);
        return (word>>(bit&7))&((1u<<n)-1u);
    }
    unsigned get(unsigned n) {
        if(!n)return 0;
        unsigned v=peek(n);
        bit+=n;
        if(bit>end)bad=true;
        return v;
    }
};
struct TideCodes {
    uint32_t *slot;
    unsigned depth;
    bool build(const uint8_t *lens,unsigned count) {
        unsigned histogram[16]={},start[16]={};
        depth=0;
        for(unsigned k=0;k<count;k++)if(lens[k]){
            const unsigned n=lens[k];
            if(n>15)return false;
            histogram[n]++;
            if(n>depth)depth=n;
        }
        for(unsigned n=1;n<=depth;n++){
            start[n]=(start[n-1]+histogram[n-1])*2;
            if(start[n]+histogram[n]>(1u<<n))return false;
        }
        __builtin_memset(slot,0,sizeof(uint32_t)<<depth);
        for(unsigned k=0;k<count;k++)if(lens[k]){
            unsigned n=lens[k],x=__builtin_bitreverse32(start[n]++)>>(32-n);
            for(;x<(1u<<depth);x+=1u<<n)slot[x]=(k<<4)|n;
        }
        return true;
    }
    unsigned read(TideBits &s)const{
        const unsigned v=slot[s.peek(depth)];
        s.bit+=v&15;
        if(!v || s.bit>s.end)s.bad=true;
        return v>>4;
    }
};
static bool tide_member(const uint8_t *in,unsigned size,uint8_t *out,unsigned &length,uint32_t *scratch) {
    if(size<19 || size>room || in[0]!=31 || in[1]!=139 || in[2]!=8 || in[3])return false;
    uint32_t expected,crc;
    __builtin_memcpy(&expected,in+size-4,4);
    __builtin_memcpy(&crc,in+size-8,4);
    if(!expected || expected>length)return false;
    length=expected;
    TideBits s={in,80,(size-8)*8,false};
    TideCodes codes={scratch,0},distances={scratch+32768,0};
    bool last=false;
    unsigned produced=0;
    while(!last && !s.bad){
        last=s.get(1)!=0;
        const unsigned type=s.get(2);
        if(type==3 || s.bad)return false;
        if(type==0){
            s.bit=(s.bit+7)&~7u;
            const unsigned count=s.get(16),check=s.get(16);
            if(s.bad || (count^check)!=65535 || count>length-produced || count*8>s.end-s.bit)return false;
            __builtin_memcpy(out+produced,in+s.bit/8,count);
            produced+=count;s.bit+=8*count;
            continue;
        }
        uint8_t widths[320]={};
        unsigned a=288,b=32;
        if(type==1){
            for(unsigned i=0;i<a;i++)widths[i]=i<144?8:i<256?9:i<280?7:8;
            for(unsigned i=a;i<a+b;i++)widths[i]=5;
        }else{
            a=s.get(5)+257;b=s.get(5)+1;
            const unsigned c=s.get(4)+4;
            if(a>286 || b>32)return false;
            static const unsigned char order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            uint8_t lens[19]={};
            for(unsigned i=0;i<c;i++)lens[order[i]]=s.get(3);
            if(s.bad || !codes.build(lens,19))return false;
            for(unsigned i=0;i<a+b;){
                const unsigned v=codes.read(s);
                if(s.bad || (!i && v==16))return false;
                if(v<16){widths[i++]=(uint8_t)v;continue;}
                const unsigned repeat=v==16?3+s.get(2):v==17?3+s.get(3):11+s.get(7);
                if(repeat>a+b-i || s.bad)return false;
                const uint8_t byte=v==16?widths[i-1]:0;
                for(unsigned j=0;j<repeat;j++)widths[i++]=byte;
            }
        }
        if(!widths[256] || !codes.build(widths,a) || !distances.build(widths+a,b))return false;
        while(!s.bad){
            unsigned v=codes.read(s);
            if(s.bad || v>285)return false;
            if(v==256)break;
            if(v<256){
                if(produced==length)return false;
                out[produced++]=(uint8_t)v;
                continue;
            }
            static const uint16_t base[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
            const unsigned k=v-257,n=base[k]+s.get(k<8 || k==28?0:k/4-1);
            const unsigned d=distances.read(s);
            if(s.bad || d>29 || n>length-produced)return false;
            const unsigned e=d<4?0:d/2-1;
            const unsigned back=d<4?d+1:1+((2+(d&1))<<e)+s.get(e);
            if(s.bad || back>produced)return false;
            if(back>=n)__builtin_memcpy(out+produced,out+produced-back,n);
            else if(back==1)__builtin_memset(out+produced,out[produced-1],n);
            else for(unsigned j=0;j<n;j++)out[produced+j]=out[produced+j-back];
            produced+=n;
        }
    }
    if(s.bad || produced!=length || (s.bit+7)/8!=size-8)return false;
    for(unsigned i=0;i<256;i++){
        uint32_t c=i;
        for(int j=0;j<8;j++)c=(c>>1)^((0u-(c&1))&0xedb88320u);
        scratch[i]=c;
    }
    uint32_t hash=~0u;
    for(unsigned i=0;i<length;i++)hash=(hash>>8)^scratch[(hash^out[i])&255];
    return ~hash==crc;
}
