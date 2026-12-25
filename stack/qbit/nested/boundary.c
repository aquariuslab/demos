/* Pass H particle codec from colonytech/qbit native/qbit.c.
   This adaptation takes an explicit page so the qrun ABI has one owner.
   A full uint64_t uses two normal-shell particles. */
#include "boundary.h"
#include <string.h>
#define ONE UINT32_C(0x3f800000)
static particle encoded(unsigned i, uint64_t value, unsigned trit) {
    uint32_t x=(uint32_t)value & 0x7ffffu, y=(uint32_t)(value>>19)&0x7ffffu;
    uint32_t z=(uint32_t)(value>>38)&0x3ffffu;
    uint32_t parity=(x^y^(z<<1)^0x15a5au)&0x1ffffu;
    return (particle){ONE|(x<<4),ONE|(y<<4),ONE|(z<<5),
        ONE|(trit<<21)|((i%12u)<<17)|parity};
}
static uint64_t decode(const qr_page *slab, unsigned i) {
    const particle p=slab->cells[i];
    return ((p.x>>4)&0x7ffffu) | ((uint64_t)((p.y>>4)&0x7ffffu)<<19) |
           ((uint64_t)((p.z>>5)&0x3ffffu)<<38);
}

void qr_put(qr_page *p,unsigned i,uint64_t word) {
    p->cells[2*i]=encoded(2*i,word & ((UINT64_C(1)<<56)-1),0);
    p->cells[2*i+1]=encoded(2*i+1,word>>56,2);
}
uint64_t qr_read(const qr_page *p,unsigned i) {
    return decode(p,2*i) | (decode(p,2*i+1)<<56);
}
void qr_clear(qr_page *p) {
    for (unsigned i=0; i<128; ++i) qr_put(p,i,0);
}
int qr_intact(const qr_page *p) {
    for (unsigned i=0; i<256; ++i) {
        uint64_t part=decode(p,i);
        if ((i&1) && part>255) return 0;
        particle ref=encoded(i,part,(i&1)?2:0);
        if (memcmp(&p->cells[i],&ref,sizeof ref)) return 0;
    }
    return 1;
}
