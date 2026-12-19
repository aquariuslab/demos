/* A single optical command issued from a committed native world. Pointers are
 * offsets into the issuing instance. All textures contain physical fields or
 * orbit data, never a rendered frame. No readback or solver in the presenter.
 * lens[76..78] = virtual origin of the dense window, lens[79] = final
 * uploaded slice, lens[80] = texture capacity in slices, lens[81..82] =
 * world height bounds for the contained surface. The descriptor
 * always carries the actual upload dimensions of the current frame. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    float lens[128];
    uint32_t count;
    struct { uint32_t ptr, width, height, depth, channels, linear; } plane[6];
} OpticalCommand;
static OpticalCommand plate;
// The presenter reads the program once at admission or context restore.
// Like an exported box, the returned bytes live until the next evaluation.
static const unsigned char program[] = {
#embed SS_PLATE_IMAGE
};
_Static_assert(sizeof g_stage>=65536,"shader expansion");
__attribute__((visibility("default"))) const unsigned char *ss_plate_source(void) {
    const unsigned char *p=program;
    unsigned char *out=(unsigned char *)(void *)&g_stage;
    unsigned n=0;
    while(*p){
        unsigned k=*p++;
        if(k<128){
            __builtin_memcpy(out+n,p,k);
            p+=k;n+=k;
        }else{
            unsigned d=p[0]+256u*p[1];p+=2;
            // A match may overlap its own continuation.
            for(unsigned j=0;j<k-125;j++,n++)out[n]=out[n-d];
        }
    }
    out[n]=0;
    return out;
}
static inline void bind_plane(const void *data, uint32_t w, uint32_t h, uint32_t d, uint32_t ch, uint32_t linear) {
    unsigned n = plate.count++;
    plate.plane[n].ptr = (uint32_t)(uintptr_t)data;
    plate.plane[n].width=w; plate.plane[n].height=h; plate.plane[n].depth=d;
    plate.plane[n].channels=ch; plate.plane[n].linear=linear;
}

/* ── Live Authenticated Highwayman Frame (HWM1-Oracle160 + Da'at-20 0xDA02) ── */
typedef struct {
    uint32_t magic;            /* 0x314D5748 ("HWM1") */
    uint32_t daat_tag;         /* 0xDA020001 (Da'at-20 v1) */
    uint64_t frame_seq;        /* Monotonic frame sequence */
    uint32_t dirty_plane_mask; /* T-N2 bitmask of changed planes [0..5] */
    uint32_t plane_count;      /* Bound plane count */
    uint32_t plane_hash[6];    /* Keyed ARX MAC32 per plane (dual-side predictor) */
    uint32_t shard_merkle[16]; /* 16-shard Merkle-ARX lanes (INV-015 macro seal) */
    uint32_t mac32;            /* Overall IMP-3 keyed ARX MAC32 */
    uint32_t skipped_planes;   /* Cumulative planes predicted & skipped (0 B wire) */
    uint32_t total_planes;     /* Cumulative planes evaluated */
    uint32_t flags;            /* bit0=sealed, bit1=t_n2_active, bit2=dual_predictor */
    uint32_t reserved[8];      /* Pad to exact 160 B */
} HwmOracle160;
_Static_assert(sizeof(HwmOracle160) == 160, "HWM1-Oracle160 must be exactly 160 B");

static HwmOracle160 plate_hwm;
static uint32_t plate_prev_hash[6];
static uint32_t plate_prev_sig[6];
static int plate_hwm_init;

static inline uint32_t hwm_arx_mix(uint32_t h, uint32_t v) {
    h ^= v + 0x9e3779b9u;
    h = (h << 13) | (h >> 19);
    return h * 0x85ebca6bu;
}

static inline uint32_t hwm_hash_plane(const void *ptr, uint32_t bytes, uint32_t sig) {
    const uint32_t *w = (const uint32_t *)ptr;
    uint32_t words = bytes >> 2;
    uint32_t h = hwm_arx_mix(0x53534857u, sig ^ bytes);
    uint32_t step = words > 4096u ? (words >> 10) : 1u;
    for (uint32_t i = 0; i < words; i += step) h = hwm_arx_mix(h, w[i]);
    if (words > 0) h = hwm_arx_mix(h, w[words - 1u]);
    return h ^ (h >> 16);
}

static inline void ss_plate_hwm_seal(void) {
    plate_hwm.magic = 0x314D5748u;
    plate_hwm.daat_tag = 0xDA020001u;
    plate_hwm.frame_seq++;
    plate_hwm.plane_count = plate.count;
    uint32_t dirty = 0u;
    for (uint32_t s = 0; s < 16u; s++) plate_hwm.shard_merkle[s] = 0xDA020000u ^ s;
    for (uint32_t i = 0; i < plate.count && i < 6u; i++) {
        uint32_t nx = plate.plane[i].width, ny = plate.plane[i].height, nz = plate.plane[i].depth;
        uint32_t ch = plate.plane[i].channels;
        uint32_t bpp = ch == 0u ? 1u : ch * 4u;
        uint32_t bytes = nx * ny * nz * bpp;
        uint32_t sig = (nx << 20) ^ (ny << 10) ^ nz ^ (ch << 28);
        uint32_t ph = hwm_hash_plane((const void *)(uintptr_t)plate.plane[i].ptr, bytes, sig);
        plate_hwm.plane_hash[i] = ph;
        plate_hwm.shard_merkle[i & 15u] = hwm_arx_mix(plate_hwm.shard_merkle[i & 15u], ph);
        plate_hwm.total_planes++;
        if (!plate_hwm_init || plate_prev_hash[i] != ph || plate_prev_sig[i] != sig) {
            dirty |= (1u << i);
            plate_prev_hash[i] = ph;
            plate_prev_sig[i] = sig;
        } else {
            plate_hwm.skipped_planes++;
        }
    }
    for (uint32_t k = 0; k < 16u; k++) {
        union { float f; uint32_t u; } lv = { plate.lens[k] };
        plate_hwm.shard_merkle[k] = hwm_arx_mix(plate_hwm.shard_merkle[k], lv.u);
    }
    plate_hwm.dirty_plane_mask = dirty;
    /* 1-byte Highwayman empty-field opcode (0x00 = contained/empty free field, 0x01 = active volume/film/shards) */
    uint32_t op1b = (plate.lens[39] == 0.0f && plate.lens[71] == 0.0f &&
                     plate.lens[52] == 0.0f && plate.lens[19] != 0.0f) ? 0u : 1u;
    plate_hwm.reserved[0] = op1b;
    uint32_t mac = hwm_arx_mix(plate_hwm.magic, plate_hwm.daat_tag ^ dirty ^ (uint32_t)plate_hwm.frame_seq ^ (op1b << 24));
    for (uint32_t i = 0; i < 6u; i++) mac = hwm_arx_mix(mac, plate_hwm.plane_hash[i]);
    for (uint32_t s = 0; s < 16u; s++) mac = hwm_arx_mix(mac, plate_hwm.shard_merkle[s]);
    plate_hwm.mac32 = mac ^ (mac >> 16);
    plate_hwm.flags = 7u;
    plate_hwm_init = 1;
}

__attribute__((visibility("default"))) const HwmOracle160 *ss_plate_hwm_frame(void) { return &plate_hwm; }
__attribute__((visibility("default"))) uint32_t ss_plate_hwm_opcode_1b(void) { return plate_hwm.reserved[0] & 0xffu; }
#ifdef __cplusplus
}
#endif
