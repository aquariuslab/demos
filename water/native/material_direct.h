/* Include after the pinned pbit source. A material bank contains only
 * addressed DIRECT carriers. There is no procedural fallback on a miss.
 * Check every encoded bit, including the three salt and six tag bits. */
static inline int material_decode(uint64_t bank,uint64_t coord,PbitParticle16 value,uint64_t expected,uint64_t *word){
    uint64_t decoded;
    uint32_t mode;
    if(!pbit_pass_h_decode(bank,coord,value,&decoded,&mode)||mode!=PBIT_N3A_DIRECT||decoded!=expected)return 0;
    const uint32_t salt=(uint32_t)((coord^bank)&7u);
    const uint32_t parity=value.lane[3]&0x1ffffu;
    const uint32_t tag=(uint32_t)(pbit_splitmix64(parity^coord)>>11)&63u;
    if(((value.lane[2]>>20)&7u)!=salt||((value.lane[3]>>17)&63u)!=tag)return 0;
    if(!pbit_check_vacuum_involution(value))return 0;
    *word=decoded;
    return 1;
}

static inline int material_read(uint64_t bank,uint64_t coord,uint64_t expected,uint64_t *word){
    uint32_t index=pbit_vault_find(bank,coord);
    if(index>=PBIT_VAULT_SLOTS)return 0;
    const PbitVaultSlot *slot=&g_vault[index];
    if(!slot->occupied||slot->bank_id!=bank||slot->coord!=coord)return 0;
    return material_decode(bank,coord,slot->carrier,expected,word);
}
