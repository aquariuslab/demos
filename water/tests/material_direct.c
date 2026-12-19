#include <assert.h>
#include <stdio.h>
#include "../native/pbit/pbit_core.c"
#include "../native/material_direct.h"
int main(void){
    pbit_init(4,0);
    uint64_t out=0;
    unsigned flips=0;
    for(uint32_t bank=0;bank<4;bank++){
        for(uint32_t j=0;j<PBIT_HISTORY_CAP;j++){
            assert(!material_read(bank,j,0,&out));
            const uint64_t payload=j<1?0:j==1?UINT64_MAX:pbit_splitmix64(((uint64_t)bank<<32)|j);
            assert(!pbit_write(bank,j,payload,PBIT_N3A_DIRECT));
            assert(material_read(bank,j,payload,&out)&&out==payload);
            const PbitProbeResult *full=pbit_probe(bank,j);
            assert(full->parity_ok&&full->vacuum_inv_ok&&full->payload64==out);
            for(unsigned bit=0;bit<128;bit++){
                PbitParticle16 damaged=full->carrier;
                damaged.lane[bit/32]^=1u<<(bit%32);
                assert(!material_decode(bank,j,damaged,payload,&out));
                assert(out==payload);
                flips++;
            }
        }
        assert(pbit_rewind(PBIT_HISTORY_CAP)==PBIT_HISTORY_CAP);
        assert(!pbit_vault_count()&&!pbit_undo_depth());
        for(int i=0;i<4;i++)assert(!pbit_seal_word(i));
    }
    printf("4096 direct values matched, %u altered bits rejected, four banks returned to zero\n",flips);
}
