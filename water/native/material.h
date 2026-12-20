/* One OS-backed Web Crypto word per resolved marker per visit.
 * The pbit vault checks each batch, decodes the words at their actual
 * addresses, then unwinds to zero. The decoded material words live for
 * the whole visit and are immutable across replay and cold reconstruction. */
#include "pbit/pbit_core.c"
#include "material_direct.h"
#define MAT_API __attribute__((visibility("default")))
static uint32_t inlet[SS_OPT_MAX_ENTITIES],local_material[SS_OPT_MAX_ENTITIES];
static uint32_t *material=local_material;
static int installed;
MAT_API uint32_t *ss_material_inlet(void){return inlet;}
MAT_API uint32_t *ss_material_words(void){return material;}
// The site checks the shared material with ss_material_install at
// admission. Attached visits use that exact address without a second draw.
MAT_API int ss_site_material(uint32_t start){
    if(installed||start!=17*65536)return 0;
    material=(uint32_t *)(uintptr_t)start;
    installed=1;
    return SS_OPT_MAX_ENTITIES;
}
// Three duration deltas and an optional OS pressure class are independent
// operands, never a substitute for the OS random source. An identical
// invocation restores every inlet bit. No state advances between samples.
MAT_API int ss_material_fold(uint32_t network,uint32_t inflate,uint32_t link,uint32_t heat){
    if(installed||heat>4)return 0;
    uint64_t a=pbit_splitmix64(((uint64_t)network<<32)|inflate);
    uint64_t b=pbit_splitmix64(((uint64_t)link<<32)|heat);
    for(unsigned i=0;i<SS_OPT_MAX_ENTITIES;i+=2){
        uint64_t mask=pbit_splitmix64((a+i)^b);
        inlet[i]^=(uint32_t)mask;
        inlet[i+1]^=(uint32_t)(mask>>32);
    }
    return SS_OPT_MAX_ENTITIES;
}
MAT_API int ss_material_install(void){
    if(installed)return 0;
    material=local_material;
    const unsigned words=PBIT_HISTORY_CAP;
    const unsigned banks=SS_OPT_MAX_ENTITIES/(2*PBIT_HISTORY_CAP);
    _Static_assert(SS_OPT_MAX_ENTITIES%(2*PBIT_HISTORY_CAP)==0,"whole entropy banks");
    pbit_init(banks,0);
    for(unsigned k=0;k<banks;k++){
        unsigned start=k*2*words;
        for(unsigned j=0;j<words;j++){
            unsigned i=start+2*j;
            uint64_t value=(uint64_t)inlet[i]|((uint64_t)inlet[i+1]<<32);
            if(pbit_write(k,j,value,PBIT_N3A_DIRECT)!=0)return -1;
        }
        for(unsigned j=0;j<words;j++){
            unsigned i=start+2*j;
            uint64_t payload;
            const uint64_t expected=(uint64_t)inlet[i]|((uint64_t)inlet[i+1]<<32);
            if(!material_read(k,j,expected,&payload))return -2;
            material[i]=(uint32_t)payload;
            material[i+1]=(uint32_t)(payload>>32);
            if(material[i]!=inlet[i]||material[i+1]!=inlet[i+1])return -3;
        }
        if(pbit_rewind(words)!=(int)words||pbit_vault_count()||pbit_undo_depth())return -4;
        for(int j=0;j<4;j++)if(pbit_seal_word(j))return -5;
    }
    __builtin_memset(inlet,0,sizeof inlet);
    installed=1;
    pbit_init(banks,0);
    return SS_OPT_MAX_ENTITIES;
}

/* Live production pbit sparse manifold & O(1) 48-bit 3D Hilbert exports */
MAT_API uint64_t ss_pbit_hilbert48(uint32_t qx,uint32_t qy,uint32_t qz){
    return pbit_hilbert48_encode(qx&0xffffu,qy&0xffffu,qz&0xffffu);
}
MAT_API int ss_pbit_live_put(uint32_t bank,uint64_t coord,uint64_t payload,uint32_t n3a_mode){
    return pbit_write(bank,coord,payload,n3a_mode);
}
MAT_API uint64_t ss_pbit_live_get(uint32_t bank,uint64_t coord){
    const PbitProbeResult *r=pbit_probe(bank,coord);
    return (r && r->parity_ok && r->vacuum_inv_ok) ? r->payload64 : 0ull;
}
MAT_API uint32_t ss_pbit_live_n3a(uint32_t bank,uint64_t coord){
    const PbitProbeResult *r=pbit_probe(bank,coord);
    return r ? r->n3a_trit : PBIT_N3A_VACUUM;
}
MAT_API int ss_pbit_live_rewind(uint32_t steps){
    return pbit_rewind(steps);
}
MAT_API uint64_t ss_pbit_live_seal_word(uint32_t idx){
    return pbit_seal_word(idx);
}

// Material coordinates use the same integer partition as hilbertProbe.
// One top-face observation lives in the issuing machine. Its identity
// and trajectory can be read without building a second optical field.
extern uint32_t ss_rod_sheets(void);
extern uint64_t ss_rod_sites(void);
extern uint64_t ss_rod_head(void);
extern int32_t ss_sheet_offset2(uint32_t,uint32_t,uint64_t,uint64_t,uint32_t);
// Never form the 80-bit population or convert a global address to float.
// Every channel contains whole x rows. At the largest scale the combined
// four-parcel row index fits in 47 bits. Only the offset inside a row
// needs to be converted to a position in the co-moving parcel.
extern uint32_t ss_v12_exposed(void),ss_v12_divisions(void);
static inline double surface_offset2(unsigned cell,unsigned x,unsigned z,
                                   unsigned side,uint64_t rows,uint64_t layer,uint32_t dt,double fraction){
    uint64_t row=((uint64_t)((cell>>11)+1)*(side/2)-1)*side+z;
    uint64_t sheet=row/rows,site=(row-sheet*rows)*side+x;
    int32_t a=ss_sheet_offset2((uint32_t)sheet,cell&2047,layer,site,dt);
    if(!fraction)return a;
    // Every cusp is at an integer. Between adjacent units the free
    // path is linear, including when the next unit is the collision.
    int32_t b=ss_sheet_offset2((uint32_t)sheet,cell&2047,layer,site,dt+1);
    return a+(b-a)*fraction;
}
extern float *ss_wsim_px_ptr(void), *ss_wsim_py_ptr(void), *ss_wsim_pz_ptr(void);
typedef struct {
    uint32_t side,a,b,cell;
    double x,y,z,offset2;
} SurfacePacket;
static SurfacePacket packet;
MAT_API const SurfacePacket *ss_surface_packet(unsigned i,double pitch){
    if(!installed||i>=SS_OPT_MAX_ENTITIES||!(pitch>0)||!__builtin_isfinite(pitch))return 0;
    uint32_t sheets=ss_rod_sheets();
    unsigned side=6250*(sheets==1000000?1000:sheets==1000?100:ss_rod_sites()==488281250000ULL?1:10);
    uint64_t rows=ss_rod_sites()/side,layer=ss_rod_head()*2;
    uint32_t dt=0,cut=ss_v12_exposed();
    double fraction=0;
    if(cut){
        uint32_t steps=ss_v12_divisions();
        uint64_t numerator=4096ull*cut;
        uint32_t q=(uint32_t)(numerator/steps);
        layer=layer-2+(q>>11);
        dt=q&2047;
        fraction=(double)(numerator%steps)/steps;
    }
    uint32_t bits=material[i];
    unsigned a=(unsigned)(((uint64_t)(bits&65535)*side)>>16);
    unsigned b=(unsigned)(((uint64_t)(bits>>16)*side)>>16);
    double dx2=surface_offset2(i,a,b,side,rows,layer,dt,fraction);
    double d=pitch*.84;
    packet=(SurfacePacket){side,a,b,i,
        ss_wsim_px_ptr()[i]+d*((a+.5+dx2/2560.)/side-.5),
        ss_wsim_py_ptr()[i]+d*(.5-1./side),
        ss_wsim_pz_ptr()[i]+d*((b+.5)/side-.5),dx2};
    return &packet;
}

// The same surface supports incidence from either medium. Every height
// is already resident. The ray needs only this scalar field and its bounds.
static void wet_surface(float pitch){
    float low=g_surf_h[0],high=low;
    for(int i=1;i<SS_SURF_CELLS;i++){
        low=ss_fmin(low,g_surf_h[i]);high=ss_fmax(high,g_surf_h[i]);
    }
    plate.lens[64]=pitch;
    // Bilinear interpolation is convex. heightAt adds at most .020
    // for capillary rise. Allow for the last ray bisection at each end.
    plate.lens[81]=low-.0002f;
    plate.lens[82]=high+.0202f;
}
