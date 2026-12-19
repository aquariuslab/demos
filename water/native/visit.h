/* N2 overlays. The cold decoder mounts its own columns and never touches
 * the live basis. 64-word tiles use the same layout in either direction.
 * A bit names a changed tile; all payload words are exact XOR differences.
 * This is a state codec, independent of camera, framebuffer and time. */
#if defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif
#include "live.h"
#define ss_current ss_n2_state()
unsigned ss_in_child;
#define ss_previous bases[ss_in_child]
static _Alignas(16) uint32_t bases[2][SS_PAD], ss_patch[SS_BITMAP+SS_PAD];
SS_EXPORT uint32_t ss_n2_words(void){return SS_WORDS;}
SS_EXPORT uint32_t *ss_n2_base(void){return ss_previous;}
SS_EXPORT uint32_t *ss_n2_patch(void){return ss_patch;}
SS_EXPORT uint32_t ss_n2_commit(void){
    for(unsigned i=0;i<SS_BITMAP;i++)ss_patch[i]=0;
    unsigned pos=SS_BITMAP;
    for(unsigned tile=0;tile<SS_TILES;tile++){
        const unsigned start=tile*SS_TILE;
#if defined(__wasm_simd128__)
        v128_t changed=wasm_i32x4_splat(0);
        for(unsigned j=0;j<SS_TILE;j+=4){
            v128_t v=wasm_v128_load(ss_current+start+j);
            v128_t dx=wasm_v128_xor(v,wasm_v128_load(ss_previous+start+j));
            changed=wasm_v128_or(changed,dx);
            wasm_v128_store(ss_patch+pos+j,dx);
            wasm_v128_store(ss_previous+start+j,v);
        }
        if(!wasm_v128_any_true(changed))continue;
#else
        unsigned changed=0;
        for(unsigned j=0;j<SS_TILE;j++){
            uint32_t v=ss_current[start+j];
            changed|=ss_patch[pos+j]=v^ss_previous[start+j];
            ss_previous[start+j]=v;
        }
        if(!changed)continue;
#endif
        ss_patch[tile/32]|=1u<<(tile%32);
        pos+=SS_TILE;
    }
    return pos;
}
static inline int apply_live(const uint32_t *overlay,unsigned length,uint32_t *live){
    /* Validate the whole address stream before editing a single tile. */
    if(length<SS_BITMAP || length>SS_BITMAP+SS_PAD)return 0;
    unsigned expected=SS_BITMAP;
    for(unsigned i=0;i<SS_BITMAP;i++){
        unsigned left=SS_TILES>i*32?SS_TILES-i*32:0;
        if(left<32 && (overlay[i]>>left))return 0;
        expected+=SS_TILE*__builtin_popcount(overlay[i]);
    }
    if(length!=expected)return 0;
    unsigned pos=SS_BITMAP;
    for(unsigned i=0;i<SS_BITMAP;i++){
        uint32_t mask=overlay[i];
        while(mask){
            unsigned start=(i*32+__builtin_ctz(mask))*SS_TILE;
            for(unsigned j=0;j<SS_TILE;j++){
                ss_previous[start+j]^=overlay[pos+j];
                if(live)live[start+j]^=overlay[pos+j];
            }
            pos+=SS_TILE;
            mask&=mask-1;
        }
    }
    return 1;
}

static int apply_overlay(const uint32_t *overlay,unsigned length){
    return apply_live(overlay,length,0);
}
SS_EXPORT int ss_n2_apply(unsigned length){return apply_overlay(ss_patch,length);}
#include "journal.h"
#include "lattice.h"

/* The site admits input and observes the world through separate ports.
 * Elapsed machine time survives an absent aperture. Only ss_v12_hold
 * freezes the machine. A suspended host can drain its debt on resumption. */
static int site_active,site_lead,site_quiet,site_direction=1,site_paused;
SS_EXPORT int ss_site_active(void){return site_active;}
SS_EXPORT int ss_site_lead(void){return site_lead;}
SS_EXPORT void ss_site_input(void){
    if(!site_active||site_paused)site_lead=1;
    site_active=1;
    site_quiet=0;
}
SS_EXPORT void ss_site_play(int direction,int paused){
    site_direction=direction<0?-1:1;
    site_paused=paused;
    if(paused)site_lead=0;
}
SS_EXPORT int ss_site_plan(double now){
    if(frozen_at>=0||site_paused||!site_active)return 0;
    return site_direction*(site_lead?1:(int)ss_v12_due(now));
}
// The observer takes the next signed crossing. Further crossings
// stay due on the physical clock and can run between observations.
// A hidden or absent observer still has the full timer plan.
SS_EXPORT int ss_site_display(double now){
    int plan=ss_site_plan(now);
    return (plan>0)-(plan<0);
}
// The next clock edge after this solve is already known. If the next
// display can arrive before that edge, let it take the endpoint and
// expose the central pressure solve now. No refresh preset or frame count.
SS_EXPORT int ss_site_interior(double now,double interval){
    return interval>0. && site_direction>0 && !site_lead && !site_paused &&
        frozen_at<0 && site_active && epoch_ms>=0 &&
        now+interval<epoch_ms+((double)issued+1.)*(1000./60.);
}
SS_EXPORT int ss_site_commit(int supported){
    site_lead=0;
    /* A pending observation owns its signed endpoint, including when
     * replacing an earlier touch removes a later splash. */
    site_quiet=(site_direction>0 && supported && !(original && !revision))?site_quiet+1:0;
    if(site_quiet==12)site_active=0;
    return site_active;
}
SS_EXPORT double ss_site_delay(double now){
    if(frozen_at>=0||site_paused||!site_active)return -1.;
    if(site_lead || epoch_ms<0)return 0.;
    const double dt=epoch_ms+(double)issued*(1000./60.)-now;
    return dt>0.?dt:0.;
}
