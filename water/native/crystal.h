/* The material bank has already passed direct Pass-H admission. Address a
 * flaw in undeformed glass coordinates. No advancing random cursor, so
 * rejecting a branch cannot consume another tip's material. */
static uint64_t flaw_address(V3 p){
    const float s=8192.f;
    return pbit_hilbert48_encode((uint32_t)(32768.f+p.x*s),
        (uint32_t)(32768.f+p.y*s),(uint32_t)(32768.f+p.z*s));
}
static uint64_t flaw_key(uint64_t site,unsigned channel){
    uint64_t k=pbit_splitmix64(site^((uint64_t)channel<<48));
    unsigned idx=(unsigned)(k%(SS_OPT_MAX_ENTITIES/2))*2;
    uint64_t bits=installed?material[idx]|((uint64_t)material[idx+1]<<32):0;
    return pbit_splitmix64(bits^k);
}
static float opening_sample(uint64_t key,unsigned trial){
    uint64_t v=pbit_splitmix64(key^trial);
    return (float)(v>>40)*(1.f/16777216.f)-.5f;
}
