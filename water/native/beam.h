/* Each key-light path depends on the vessel, the incident light and
 * the optical medium. A path that never attempts a free-surface
 * crossing depends on the water only through its wet/dry choices at
 * the walls. Test each choice at its actual world point. Any crossing,
 * a fourth test or a changed choice takes the original walk. */
typedef struct {
    SsVHit first;
    int tests;
    unsigned wet;
    V3 at[3];
    float land[6],flux[3];
} Beam;
typedef struct {
    SsVessel vessel;
    V3 key,absorb;
    float scatter,index,dispersion,x,z,scale;
    int liquid,metal;
} BeamSetup;
typedef struct {
    BeamSetup setup;
    Beam paths[SS_PHOTON_CELLS];
    float shadow[SS_OPT_CAUSTIC_CELLS];
    int x0,x1,z0,z1;
} BeamField;
_Static_assert(sizeof(BeamField)<=SS_BEAM_BYTES,"light paths in existing band");
static int beams_ready;
static inline BeamField *beam_field(void){
    return (BeamField *)(void *)(*ss_water_band()+SS_BEAM_BEGIN);
}
static inline int beam_open(BeamField *b){
    BeamSetup s={g_scene.ves,g_scene.key_dir,g_scene.sig_a,g_scene.sig_s,
        g_scene.n_liq,g_scene.disp,g_scene.caust_min_x,g_scene.caust_min_z,
        g_scene.caust_scale,g_scene.liquid_on,g_uniforms[SS_U_METALLIC]>.5f};
    int same=beams_ready;
    for(unsigned i=0;same && i<sizeof s;i+=4){
        uint32_t u,v;
        __builtin_memcpy(&u,(const char *)&s+i,4);
        __builtin_memcpy(&v,(const char *)&b->setup+i,4);
        same=u==v;
    }
    beams_ready=0;
    b->setup=s;
    return same;
}
static inline void beam_wall(Beam *b,V3 p,int wet){
    if((unsigned)b->tests<3u){
        b->at[b->tests]=p;
        b->wet|=(unsigned)wet<<b->tests++;
    }else b->tests=-1;
}
static inline int beam_kept(const Beam *b){
    if(b->tests<0)return 0;
    for(int j=0;j<b->tests;j++){
        V3 p=b->at[j];
        if((p.y<ss_surf_height(p.x,p.z))!=((b->wet>>j)&1u))return 0;
    }
    return 1;
}
