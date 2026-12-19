#define APP_VERSION           "softspace-fluid-neural-video-4.0-denserender"
#define N4_BLOCK              32
#define GENOME_LEN            32

#define TIER3_ROUNDS          1000
#define TIER3_DIVERSITY_START 800   /* 20% structural diversity reserve (rounds 800..999) */
#define TIER2_ROUNDS          50
#define N_FINALISTS           8
#define MAX_XOR_HIST          128
#define ARENA_SLOTS           131072u

/* Container physical dimensions (exact 16:9 aspect ratio) */
#define TANK_W                1.60f
#define TANK_H                0.90f
#define TANK_D                0.14f
#define GRAVITY_Y             (-9.81f)

/* Multi-scale real entity counts (64-bit addressing up to 1,000,000,000 = 10^9) */
#define NP_TIER3              384
#define NP_TIER2              1024
#define NP_LEGACY             6144
#define NP_SCALE_64K          65536
#define NP_SCALE_256K         262144
#define NP_HERO               1048576
#define NP_BONUS_2M           2097152
#define NP_SCALE_16M          16777216ull
#define NP_SCALE_128M         134217728ull
#define NP_SCALE_1B           1000000000ull
#define HOST_RAM_GUARD_FRAC   0.75
#define HOST_1B_MIN_RAM_MIB   16384.0

#define MAX_OBSTACLES         4
#define MAX_OMP_THREADS_CAP   16

/* Observation / rendering resolutions (all 16:9) */
#define T3_OBS_W              32
#define T3_OBS_H              18
#define T2_OBS_W              64
#define T2_OBS_H              36
#define TEST_OBS_W            160
#define TEST_OBS_H            90
#define HERO_OBS_W            320
#define HERO_OBS_H            180
#define VIDEO_W_720P          1280
#define VIDEO_H_720P          720
#define VIDEO_W_1080P         1920
#define VIDEO_H_1080P         1080
#define VIDEO_W               1280
#define VIDEO_H               720
#define VIDEO_FPS             30
#define VIDEO_FRAMES          150   /* 5.0 s at 30 fps with >= 1,048,576 real molecules */

/* N3b O(1)-Memory Reversible NeuralWaterNet (1,760 params = 55 N4 Full-H32 blocks)
 * Split hidden state h = (u, v) in R^12 x R^12 with MorphoSoftspace-2.0 Input-Anchored
 * Damped ODE coupling steps K in {1, 2, 4, 8}:
 *   u_{k+1} = (1 - beta_k) u_k + beta_k u_0 + alpha_k F(v_k)
 *   v_{k+1} = (1 - beta_k) v_k + beta_k v_0 + alpha_k G(u_{k+1})
 */
#define NW_IN                 16
#define NW_H                  24
#define NW_H2                 12
#define NW_FH                 24
#define NW_OUT                4
#define NW_K_MAX              8

#define NW_OFF_WIN            0
#define NW_OFF_BIN            (NW_OFF_WIN  + NW_H * NW_IN)           /* 384 */
#define NW_OFF_WF1            (NW_OFF_BIN  + NW_H)                   /* 408 */
#define NW_OFF_BF1            (NW_OFF_WF1  + NW_FH * NW_H2)          /* 696 */
#define NW_OFF_WF2            (NW_OFF_BF1  + NW_FH)                  /* 720 */
#define NW_OFF_BF2            (NW_OFF_WF2  + NW_H2 * NW_FH)          /* 1008 */
#define NW_OFF_WG1            (NW_OFF_BF2  + NW_H2)                  /* 1020 */
#define NW_OFF_BG1            (NW_OFF_WG1  + NW_FH * NW_H2)          /* 1308 */
#define NW_OFF_WG2            (NW_OFF_BG1  + NW_FH)                  /* 1332 */
#define NW_OFF_BG2            (NW_OFF_WG2  + NW_H2 * NW_FH)          /* 1620 */
#define NW_OFF_WOUT           (NW_OFF_BG2  + NW_H2)                  /* 1632 */
#define NW_OFF_BOUT           (NW_OFF_WOUT + NW_OUT * NW_H)          /* 1728 */
#define NW_OFF_ALPHA          (NW_OFF_BOUT + NW_OUT)                 /* 1732 */
#define NW_OFF_BETA           (NW_OFF_ALPHA + NW_K_MAX)              /* 1740 */
#define NW_RAW_PARAMS         (NW_OFF_BETA + NW_K_MAX)               /* 1748 */
#define NW_N4_BLOCKS          ((NW_RAW_PARAMS + N4_BLOCK - 1) / N4_BLOCK) /* 55 */
#define NW_PARAMS             (NW_N4_BLOCKS * N4_BLOCK)              /* 1760 */

/* 5 Competing Neon <-> Morphospace Coordination Topologies */
enum {
    COORD_NEON_ONLY       = 0,
    COORD_MORPHO_ONLY     = 1,
    COORD_SERIAL_PIPE     = 2,
    COORD_PARALLEL_SPLIT  = 3,
    COORD_SYMBIOTIC_BRAID = 4
};

/* 5 Substrate Carrier Modes */
enum {
    CARRIER_N1_RAW        = 0,
    CARRIER_PH_HOLO_1X    = 1,
    CARRIER_N4_SPARSE_K8  = 2,
    CARRIER_PH_BF16_SR    = 3,
    CARRIER_N4_FULL_H32   = 4
};

/* 32-Float Multi-Scale Genome (encoded normalized in [-1, 1] inside 1 N4 Full-H32 block) */
enum {
    G_COORD_PATTERN       = 0,  /* 0..4 coordination topology */
    G_NEON_BUDGET_FRAC    = 1,  /* [0.20, 0.80] Neon vs Morpho share */
    G_CARRIER_MODE        = 2,  /* 0..4 substrate carrier */
    /* Multi-Scale Hybrid APIC/FLIP + Narrow-Band PBF/SPH + Brick Solver Genes */
    G_REST_DENSITY        = 3,  /* [920, 1080] kg/m^3 target rest density */
    G_APIC_GRID_SCALE     = 4,  /* [0.75, 1.45] elastic APIC MAC / brick grid resolution multiplier */
    G_APIC_FLIP_BLEND     = 5,  /* [0.78, 0.98] FLIP/APIC vs PIC blend ratio */
    G_NARROW_BAND_TH      = 6,  /* [0.12, 0.65] narrow-band PBF surface/vorticity thickness */
    G_N3A_QUIESCENCE_TH   = 7,  /* [0.05, 0.45] m/s N3a trit=0 quiescence threshold */
    G_SCORR_K             = 8,  /* [0.0001, 0.0040] PBF tensile/surface-tension k */
    G_COHESION_K          = 9,  /* [0.00, 0.14] Akinci molecular cohesion */
    G_VORT_EPS            = 10, /* [0.00, 0.25] vorticity confinement */
    G_N5_ENERGY_TOL       = 11, /* [1.15, 2.50] N5 CFL/shock rollback trigger */
    /* Reversible NeuralWaterNet & Morphospace Genes */
    G_NN_LR_LOG10         = 12, /* [-2.80, -1.75] AdamW learning rate */
    G_NN_GRAD_CLIP        = 13, /* [0.50, 4.00] gradient norm clip */
    G_NN_WD               = 14, /* [0.0, 0.015] weight decay */
    G_ODE_ALPHA0          = 15, /* [0.20, 0.95] Morpho Axis-1 learned alpha_res init */
    G_ODE_ALPHA_DECAY     = 16, /* [0.55, 1.00] Morpho Axis-1 ODE damping */
    G_ODE_BETA_IN         = 17, /* [-0.05, 0.25] Morpho Axis-1 input anchor beta_in */
    G_ODE_K_IDX           = 18, /* 0..3 -> K in {1, 2, 4, 8} reversible ODE depth */
    G_TEMP_BLEND_PRIOR    = 19, /* [0.01, 0.14] temporal coherence prior */
    G_SKILL_KEEP_FRAC     = 20, /* [0.08, 0.45] Morpho Axis-2 sparse N2 XOR lighting overlay */
    G_N5_GRAD_TOL         = 21, /* [1.05, 1.35] Neon N5 training spike rollback tol */
    /* softspace / Hilbert Brick Compositor / Hi-Z / N2 Epoch Genes */
    G_HILBERT_DIRTY_TH    = 22, /* [0.001, 0.012] Hilbert 8x8 tile dirty skip threshold */
    G_SCOUT_MOTION_TH     = 23, /* [0.04, 0.35] Morpho Axis-3 1.00x<->2.00x threshold */
    G_N2_FRAME_DIFF_TH    = 24, /* [0.0005, 0.025] sparse N2 XOR particle-tile diff threshold */
    G_FOAM_VORT_GAIN      = 25, /* [0.50, 2.20] foam vorticity calibration */
    G_XSPH_C              = 26, /* [0.006, 0.090] XSPH viscosity */
    G_PBF_ITERS           = 27, /* 2..4 narrow-band PBF iterations */
    G_SUB_N3A_ENABLE      = 28, /* 0/1 N3a 0-byte activity/provenance trits */
    G_HIZ_CULL_TH         = 29, /* [0.45, 0.96] Hi-Z 8x8 early-occlusion brick cull threshold */
    G_N2_EPOCH_CADENCE    = 30, /* [1.0, 8.0] N2 XOR macro epoch SipHash cadence (frames) */
    G_MERKLE_INCR         = 31  /* 0/1 O(dirty*8) incremental 8-tier ren Merkle */
};

static const float GENOME_LO[GENOME_LEN] = {
    0.0f, 0.20f, 0.0f,
    920.0f, 0.75f, 0.78f, 0.12f, 0.05f, 0.0001f, 0.00f, 0.00f, 1.15f,
    -2.25f, 0.50f, 0.0f, 0.20f, 0.55f, -0.05f, 0.0f, 0.01f, 0.08f, 1.05f,
    0.001f, 0.04f, 0.0005f, 0.50f, 0.006f, 2.0f, 0.0f, 0.45f, 1.0f, 0.0f
};
static const float GENOME_HI[GENOME_LEN] = {
    4.0f, 0.80f, 4.0f,
    1080.0f, 1.45f, 0.98f, 0.65f, 0.45f, 0.0040f, 0.14f, 0.25f, 2.50f,
    -1.75f, 4.00f, 0.015f, 0.95f, 1.00f, 0.25f, 3.0f, 0.14f, 0.45f, 1.35f,
    0.012f, 0.35f, 0.0250f, 2.20f, 0.090f, 4.0f, 1.0f, 0.96f, 8.0f, 1.0f
};

/* Disjoint Zero-Leak Simulation Scenarios (TRAIN / VAL / TEST) */
enum {
    SCEN_TRAIN_DAM_CYL     = 0,
    SCEN_TRAIN_TWIN_POUR   = 1,
    SCEN_TRAIN_SLOSH_TANK  = 2,
    SCEN_VAL_CASCADE_BAFF  = 3,
    SCEN_VAL_ASYM_WAVE     = 4,
    SCEN_TEST_HERO_WATER   = 5,
    SCEN_TEST_DOUBLE_DAM   = 6
};
static inline uint64_t splitmix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

static inline uint64_t rng_next(uint64_t *s) {
    uint64_t x = *s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *s = x;
    return x;
}

static inline double rng_u01(uint64_t *s) {
    return (double)(rng_next(s) >> 11) * (1.0 / 9007199254740992.0);
}

static inline float clamp_f(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline int clamp_i(int x, int lo, int hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float smoothstep_f(float e0, float e1, float x) {
    float t = clamp_f((x - e0) / (e1 - e0 + 1e-8f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static inline uint32_t rotr32(uint32_t x, uint32_t r) { return (x >> r) | (x << (32u - r)); }
static inline uint32_t rotl32(uint32_t x, uint32_t r) { return (x << r) | (x >> (32u - r)); }
static void hilbert_ord_to_xyz(uint16_t ord, uint8_t xyz[3]) {
    uint32_t h = (uint32_t)ord & 0xFFFu;
    uint32_t g = h ^ (h >> 1u);
    uint32_t X[3] = {0u, 0u, 0u};
    for (uint32_t bit = 0; bit < 4u; ++bit) {
        X[0] |= ((g >> (3u * bit + 2u)) & 1u) << bit;
        X[1] |= ((g >> (3u * bit + 1u)) & 1u) << bit;
        X[2] |= ((g >> (3u * bit + 0u)) & 1u) << bit;
    }
    for (uint32_t Q = 2u; Q < 16u; Q <<= 1u) {
        uint32_t P = Q - 1u;
        for (int i = 2; i >= 0; --i) {
            if (X[i] & Q) X[0] ^= P;
            else { uint32_t t = (X[0] ^ X[i]) & P; X[0] ^= t; X[i] ^= t; }
        }
    }
    xyz[0] = (uint8_t)(X[0] & 0xFu);
    xyz[1] = (uint8_t)(X[1] & 0xFu);
    xyz[2] = (uint8_t)(X[2] & 0xFu);
}

static uint16_t hilbert_xyz_to_ord(const uint8_t xyz[3]) {
    uint32_t X[3] = {(uint32_t)(xyz[0] & 0xFu), (uint32_t)(xyz[1] & 0xFu), (uint32_t)(xyz[2] & 0xFu)};
    for (uint32_t Q = 8u; Q > 1u; Q >>= 1u) {
        uint32_t P = Q - 1u;
        for (int i = 0; i < 3; ++i) {
            if (X[i] & Q) X[0] ^= P;
            else { uint32_t t = (X[0] ^ X[i]) & P; X[0] ^= t; X[i] ^= t; }
        }
    }
    uint32_t g = 0u;
    for (uint32_t bit = 0; bit < 4u; ++bit) {
        g |= ((X[0] >> bit) & 1u) << (3u * bit + 2u);
        g |= ((X[1] >> bit) & 1u) << (3u * bit + 1u);
        g |= ((X[2] >> bit) & 1u) << (3u * bit + 0u);
    }
    uint32_t h = g;
    h ^= (h >> 1u); h ^= (h >> 2u); h ^= (h >> 4u); h ^= (h >> 8u);
    return (uint16_t)(h & 0xFFFu);
}

/* 10-bit/axis (30-bit) 3D Skilling Hilbert key for elastic sparse active voxels (up to 1024^3) */
static inline uint32_t hilbert3d_10bit_encode(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t X[3] = { x & 1023u, y & 1023u, z & 1023u };
    for (uint32_t Q = 512u; Q > 1u; Q >>= 1u) {
        uint32_t P = Q - 1u;
        for (int i = 0; i < 3; ++i) {
            if (X[i] & Q) X[0] ^= P;
            else { uint32_t t = (X[0] ^ X[i]) & P; X[0] ^= t; X[i] ^= t; }
        }
    }
    uint32_t g = 0u;
    for (uint32_t bit = 0; bit < 10u; ++bit) {
        g |= ((X[0] >> bit) & 1u) << (3u * bit + 2u);
        g |= ((X[1] >> bit) & 1u) << (3u * bit + 1u);
        g |= ((X[2] >> bit) & 1u) << (3u * bit + 0u);
    }
    uint32_t h = g;
    h ^= (h >> 1u); h ^= (h >> 2u); h ^= (h >> 4u); h ^= (h >> 8u); h ^= (h >> 16u);
    return h & 0x3FFFFFFFu;
}

static inline void hilbert3d_10bit_decode(uint32_t ord, uint32_t xyz[3]) {
    uint32_t h = ord & 0x3FFFFFFFu;
    uint32_t g = h ^ (h >> 1u);
    uint32_t X[3] = {0u, 0u, 0u};
    for (uint32_t bit = 0; bit < 10u; ++bit) {
        X[0] |= ((g >> (3u * bit + 2u)) & 1u) << bit;
        X[1] |= ((g >> (3u * bit + 1u)) & 1u) << bit;
        X[2] |= ((g >> (3u * bit + 0u)) & 1u) << bit;
    }
    for (uint32_t Q = 2u; Q < 1024u; Q <<= 1u) {
        uint32_t P = Q - 1u;
        for (int i = 2; i >= 0; --i) {
            if (X[i] & Q) X[0] ^= P;
            else { uint32_t t = (X[0] ^ X[i]) & P; X[0] ^= t; X[i] ^= t; }
        }
    }
    xyz[0] = X[0] & 1023u;
    xyz[1] = X[1] & 1023u;
    xyz[2] = X[2] & 1023u;
}

/* Fast O(1) 10-bit/axis (30-bit) 3D Morton LUT for nanosecond sparse active-voxel neighbor probes */
static uint32_t g_morton_lut[1024];
static int      g_morton_ready = 0;

static void morton_lut_init(void) {
    if (g_morton_ready) return;
    for (uint32_t i = 0; i < 1024u; ++i) {
        uint32_t x = i;
        x = (x | (x << 16u)) & 0x030000FFu;
        x = (x | (x << 8u))  & 0x0300F00Fu;
        x = (x | (x << 4u))  & 0x030C30C3u;
        x = (x | (x << 2u))  & 0x09249249u;
        g_morton_lut[i] = x;
    }
    g_morton_ready = 1;
}

static inline uint32_t morton3d_10bit_fast(uint32_t x, uint32_t y, uint32_t z) {
    return (g_morton_lut[x & 1023u] << 2u) | (g_morton_lut[y & 1023u] << 1u) | g_morton_lut[z & 1023u];
}

typedef struct __attribute__((aligned(16))) {
    uint32_t c0, c1, c2, c3;
} Particle16;

static inline uint32_t f32_to_u32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float    u32_to_f32(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

static inline uint16_t f32_to_bf16_sr(float f, uint64_t *rng) {
    uint32_t u = f32_to_u32(f);
    if (rng) u += (uint32_t)(rng_next(rng) & 0xFFFFu);
    else     u += 0x7FFFu + ((u >> 16u) & 1u);
    return (uint16_t)(u >> 16u);
}

static inline float bf16_to_f32(uint16_t h) { return u32_to_f32(((uint32_t)h) << 16u); }

static inline uint32_t mac32_words(uint32_t c0, uint32_t c1, uint32_t c2, uint32_t gidx) {
    uint32_t h = c0 ^ rotl32(c1, 11u) ^ rotl32(c2, 23u) ^ (gidx * 0x9E3779B9u);
    h ^= h >> 16u; h *= 0x85EBCA6Bu;
    h ^= h >> 13u; h *= 0xC2B2AE35u;
    h ^= h >> 16u;
    return h;
}

static inline Particle16 enc_v2_hardened_56b(uint64_t bits56, uint32_t trit, uint32_t gidx) {
    uint32_t lo32 = (uint32_t)(bits56 & 0xFFFFFFFFull) ^ (gidx * 2654435761u + 0x9E3779B9u);
    uint32_t hi24 = (uint32_t)((bits56 >> 32u) & 0xFFFFFFull) ^ ((gidx * 2246822519u + 0x85EBCA6Bu) & 0xFFFFFFu);
    uint32_t sec  = (uint32_t)(((bits56 >> 54u) & 0x3ull) | ((trit % 3u) << 2u));
    Particle16 p;
    p.c0 = 0x3F000000u | (lo32 & 0x007FFFFFu);
    p.c1 = 0x3F000000u | (((lo32 >> 23u) | ((hi24 & 0x3FFFu) << 9u)) & 0x007FFFFFu);
    p.c2 = 0x3F000000u | (((hi24 >> 14u) | (sec << 10u)) & 0x007FFFFFu);
    p.c3 = mac32_words(p.c0, p.c1, p.c2, gidx);
    return p;
}

static inline uint64_t dec_v2_hardened_56b(Particle16 p, uint32_t gidx, uint32_t *trit_out, uint32_t *mac_ok) {
    if (mac_ok) *mac_ok = (p.c3 == mac32_words(p.c0, p.c1, p.c2, gidx)) ? 1u : 0u;
    uint32_t m0 = p.c0 & 0x007FFFFFu;
    uint32_t m1 = p.c1 & 0x007FFFFFu;
    uint32_t m2 = p.c2 & 0x007FFFFFu;
    uint32_t lo32_e = m0 | ((m1 & 0x1FFu) << 23u);
    uint32_t hi24_e = ((m1 >> 9u) & 0x3FFFu) | ((m2 & 0x3FFu) << 14u);
    uint32_t sec = (m2 >> 10u) & 0xFu;
    uint32_t lo32 = lo32_e ^ (gidx * 2654435761u + 0x9E3779B9u);
    uint32_t hi24 = (hi24_e ^ ((gidx * 2246822519u + 0x85EBCA6Bu) & 0xFFFFFFu)) & 0xFFFFFFu;
    if (trit_out) *trit_out = (sec >> 2u) % 3u;
    return ((uint64_t)lo32) | (((uint64_t)hi24) << 32u);
}

/* v2_dense_88b: 11 raw payload bytes (88 bits) + 16-bit keyed ARX MAC + trit per Particle16
 * Used for NeuralWaterNet optimizer momentum (m_buf, v_buf) at 1.455x raw (zero inv errors) */
static inline Particle16 enc_v2_dense_88b(const uint8_t payload[11], uint32_t trit, uint32_t gidx) {
    uint32_t w0 = (uint32_t)payload[0] | ((uint32_t)payload[1] << 8u) |
                  ((uint32_t)payload[2] << 16u) | ((uint32_t)payload[3] << 24u);
    uint32_t w1 = (uint32_t)payload[4] | ((uint32_t)payload[5] << 8u) |
                  ((uint32_t)payload[6] << 16u) | ((uint32_t)payload[7] << 24u);
    uint32_t w2 = (uint32_t)payload[8] | ((uint32_t)payload[9] << 8u) |
                  ((uint32_t)payload[10] << 16u);
    uint32_t k0 = gidx * 2654435761u + 0x9E3779B9u;
    uint32_t k1 = gidx * 2246822519u + 0x85EBCA6Bu;
    uint32_t k2 = (gidx * 3266489917u + 0xC2B2AE35u) & 0x00FFFFFFu;
    Particle16 p;
    p.c0 = w0 ^ k0;
    p.c1 = w1 ^ k1;
    p.c2 = (w2 ^ k2) | ((trit % 3u) << 24u);
    uint32_t tag32 = mac32_words(p.c0, p.c1, p.c2, gidx ^ 0x88B88B88u);
    uint32_t mac16 = (tag32 ^ (tag32 >> 16u)) & 0xFFFFu;
    p.c3 = 0x3F000000u | (mac16 << 6u) | ((trit % 3u) << 4u) | ((tag32 >> 28u) & 0xFu);
    return p;
}

static inline uint32_t dec_v2_dense_88b(Particle16 p, uint32_t gidx, uint8_t out[11], uint32_t *trit_out) {
    uint32_t tag32 = mac32_words(p.c0, p.c1, p.c2, gidx ^ 0x88B88B88u);
    uint32_t exp_mac16 = (tag32 ^ (tag32 >> 16u)) & 0xFFFFu;
    uint32_t tr = (p.c2 >> 24u) & 0x3u;
    uint32_t exp_c3 = 0x3F000000u | (exp_mac16 << 6u) | ((tr % 3u) << 4u) | ((tag32 >> 28u) & 0xFu);
    uint32_t ok = (p.c3 == exp_c3 && tr < 3u) ? 1u : 0u;
    uint32_t k0 = gidx * 2654435761u + 0x9E3779B9u;
    uint32_t k1 = gidx * 2246822519u + 0x85EBCA6Bu;
    uint32_t k2 = (gidx * 3266489917u + 0xC2B2AE35u) & 0x00FFFFFFu;
    uint32_t w0 = p.c0 ^ k0;
    uint32_t w1 = p.c1 ^ k1;
    uint32_t w2 = (p.c2 & 0x00FFFFFFu) ^ k2;
    out[0] = (uint8_t)(w0 & 0xFFu); out[1] = (uint8_t)((w0 >> 8u) & 0xFFu);
    out[2] = (uint8_t)((w0 >> 16u) & 0xFFu); out[3] = (uint8_t)((w0 >> 24u) & 0xFFu);
    out[4] = (uint8_t)(w1 & 0xFFu); out[5] = (uint8_t)((w1 >> 8u) & 0xFFu);
    out[6] = (uint8_t)((w1 >> 16u) & 0xFFu); out[7] = (uint8_t)((w1 >> 24u) & 0xFFu);
    out[8] = (uint8_t)(w2 & 0xFFu); out[9] = (uint8_t)((w2 >> 8u) & 0xFFu);
    out[10] = (uint8_t)((w2 >> 16u) & 0xFFu);
    if (trit_out) *trit_out = tr % 3u;
    return ok;
}

static const uint32_t kCrtMod[12] = {97u,101u,103u,107u,109u,113u,127u,131u,137u,139u,149u,151u};
static const uint32_t kHarm[12]   = {1u,3u,5u,7u,9u,11u,13u,11u,9u,7u,5u,3u};

static inline void seal_v2_fwd(Particle16 *p, uint32_t step_k) {
    uint32_t m_idx = ((p->c2 >> 16u) & 15u) % 12u;
    uint32_t mod_m = kCrtMod[m_idx];
    uint32_t st = (step_k * kHarm[m_idx]) % mod_m;
    uint32_t limit = (0xFFFFFFFFu / mod_m) * mod_m;
    if (p->c3 < limit) {
        uint32_t q = p->c3 / mod_m, r = p->c3 - q * mod_m;
        p->c3 = q * mod_m + ((r + st) % mod_m);
    }
    uint32_t k0 = 0x9E3779B9u + step_k * 0x85EBCA6Bu;
    uint32_t k1 = 0xC2B2AE35u + step_k * 0x27D4EB2Fu;
    p->c0 = p->c0 + p->c1 + k0;
    p->c3 = rotr32(p->c3 ^ p->c0, 16u);
    p->c2 = p->c2 + p->c3 + k1;
    p->c1 = rotr32(p->c1 ^ p->c2, 12u);
}

static inline void seal_v2_inv(Particle16 *p, uint32_t step_k) {
    uint32_t k0 = 0x9E3779B9u + step_k * 0x85EBCA6Bu;
    uint32_t k1 = 0xC2B2AE35u + step_k * 0x27D4EB2Fu;
    p->c1 = rotl32(p->c1, 12u) ^ p->c2;
    p->c2 = p->c2 - p->c3 - k1;
    p->c3 = rotl32(p->c3, 16u) ^ p->c0;
    p->c0 = p->c0 - p->c1 - k0;
    uint32_t m_idx = ((p->c2 >> 16u) & 15u) % 12u;
    uint32_t mod_m = kCrtMod[m_idx];
    uint32_t st = (step_k * kHarm[m_idx]) % mod_m;
    uint32_t limit = (0xFFFFFFFFu / mod_m) * mod_m;
    if (p->c3 < limit) {
        uint32_t q = p->c3 / mod_m, r = p->c3 - q * mod_m;
        p->c3 = q * mod_m + ((r + mod_m - st) % mod_m);
    }
}

/* AVX2-accelerated 32-point orthonormal Fast Walsh-Hadamard Transform */
static inline void fwht32(float x[32]) {
#ifdef __AVX2__
    __m256 v0 = _mm256_loadu_ps(x + 0);
    __m256 v1 = _mm256_loadu_ps(x + 8);
    __m256 v2 = _mm256_loadu_ps(x + 16);
    __m256 v3 = _mm256_loadu_ps(x + 24);
    /* Stage 16 */
    __m256 a0 = _mm256_add_ps(v0, v2), a2 = _mm256_sub_ps(v0, v2);
    __m256 a1 = _mm256_add_ps(v1, v3), a3 = _mm256_sub_ps(v1, v3);
    /* Stage 8 */
    v0 = _mm256_add_ps(a0, a1); v1 = _mm256_sub_ps(a0, a1);
    v2 = _mm256_add_ps(a2, a3); v3 = _mm256_sub_ps(a2, a3);
    /* Stage 4 (swap 128-bit lanes) */
    const __m256 sign4 = _mm256_setr_ps(1.f, 1.f, 1.f, 1.f, -1.f, -1.f, -1.f, -1.f);
    const __m256 sign2 = _mm256_setr_ps(1.f, 1.f, -1.f, -1.f, 1.f, 1.f, -1.f, -1.f);
    const __m256 sign1 = _mm256_setr_ps(1.f, -1.f, 1.f, -1.f, 1.f, -1.f, 1.f, -1.f);
    const __m256 inv   = _mm256_set1_ps(0.17677669529663688f);
    __m256 arr[4] = { v0, v1, v2, v3 };
    for (int i = 0; i < 4; ++i) {
        __m256 v = arr[i];
        __m256 s4 = _mm256_permute2f128_ps(v, v, 0x01);
        v = _mm256_add_ps(_mm256_mul_ps(v, sign4), s4);
        __m256 s2 = _mm256_permute_ps(v, 0x4E); /* swap pairs (0,1)<->(2,3) */
        v = _mm256_add_ps(_mm256_mul_ps(v, sign2), s2);
        __m256 s1 = _mm256_permute_ps(v, 0xB1); /* swap adjacent (0<->1, 2<->3) */
        v = _mm256_add_ps(_mm256_mul_ps(v, sign1), s1);
        arr[i] = _mm256_mul_ps(v, inv);
    }
    _mm256_storeu_ps(x + 0,  arr[0]);
    _mm256_storeu_ps(x + 8,  arr[1]);
    _mm256_storeu_ps(x + 16, arr[2]);
    _mm256_storeu_ps(x + 24, arr[3]);
#else
    for (int len = 1; len < 32; len <<= 1) {
        for (int i = 0; i < 32; i += (len << 1)) {
            for (int j = 0; j < len; ++j) {
                float a = x[i + j], b = x[i + j + len];
                x[i + j] = a + b;
                x[i + j + len] = a - b;
            }
        }
    }
    const float inv = 0.17677669529663688f;
    for (int i = 0; i < 32; ++i) x[i] *= inv;
#endif
}

typedef struct {
    Particle16 outer[4];
    Particle16 inner[4];
} N4Block;

typedef struct {
    uint64_t particles_verified;
    uint64_t mac_errors;
    uint64_t v2_dense_88b_verified;
    uint64_t v2_dense_88b_errors;
    uint64_t siphash_tags_verified;
    uint64_t siphash_errors;
    uint64_t imp2_seal_errors;
    uint64_t imp2_prehist_errors;
    uint64_t tamper_attempts;
    uint64_t tamper_detected;
    uint64_t n2_unfolds_verified;
    uint64_t n5_commits;
    uint64_t n5_rejects_unfolded;
    uint64_t physics_n5_rollbacks;
    uint64_t rollback_memcmp_failures;
    double   max_restore_abs_err;
} AuditStats;

static AuditStats g_audit;

static void n4_encode_block(const float w[32], uint32_t bidx, uint32_t trit, N4Block *out) {
    float c[32];
    memcpy(c, w, 32 * sizeof(float));
    fwht32(c);
    float amax = 0.0f;
    for (int i = 0; i < 32; ++i) { float a = fabsf(c[i]); if (a > amax) amax = a; }
    if (amax < 1e-12f) amax = 1e-12f;
    uint16_t s_bf = f32_to_bf16_sr(amax, NULL);
    float s_dec = bf16_to_f32(s_bf);
    if (s_dec < 1e-12f) s_dec = 1e-12f;
    float inv_s = 31.0f / s_dec;

    int8_t q1[32];
    float res[32], rmax = 0.0f;
    for (int i = 0; i < 32; ++i) {
        int q = clamp_i((int)lrintf(c[i] * inv_s), -31, 31);
        q1[i] = (int8_t)q;
        res[i] = c[i] - ((float)q * (s_dec / 31.0f));
        float ar = fabsf(res[i]);
        if (ar > rmax) rmax = ar;
    }
    if (rmax < 1e-12f) rmax = 1e-12f;
    uint16_t rs_bf = f32_to_bf16_sr(rmax, NULL);
    float rs_dec = bf16_to_f32(rs_bf);
    if (rs_dec < 1e-12f) rs_dec = 1e-12f;
    float inv_rs = 31.0f / rs_dec;

    int8_t q2[32];
    for (int i = 0; i < 32; ++i)
        q2[i] = (int8_t)clamp_i((int)lrintf(res[i] * inv_rs), -31, 31);

    for (int p = 0; p < 4; ++p) {
        uint64_t bits_o = 0, bits_i = 0;
        for (int k = 0; k < 8; ++k) {
            uint64_t uo = (uint64_t)(q1[p * 8 + k] + 32) & 0x3Full;
            uint64_t ui = (uint64_t)(q2[p * 8 + k] + 32) & 0x3Full;
            bits_o |= uo << (k * 6);
            bits_i |= ui << (k * 6);
        }
        if (p == 0) { bits_o |= ((uint64_t)(s_bf & 0xFFu)) << 48u;  bits_i |= ((uint64_t)(rs_bf & 0xFFu)) << 48u; }
        if (p == 1) { bits_o |= ((uint64_t)(s_bf >> 8u)) << 48u;    bits_i |= ((uint64_t)(rs_bf >> 8u)) << 48u; }
        out->outer[p] = enc_v2_hardened_56b(bits_o, trit, bidx * 8u + (uint32_t)p);
        out->inner[p] = enc_v2_hardened_56b(bits_i, trit, bidx * 8u + 4u + (uint32_t)p);
    }
}

static void n4_decode_block(const N4Block *blk, uint32_t bidx, int master_2x,
                            float out_w[32], uint32_t *trit_out, uint64_t *mac_err_cnt, uint64_t *pv_cnt) {
    uint64_t bo[4], bi[4];
    uint32_t tr = 0;
    uint64_t merr = 0, pv = 0;
    for (int p = 0; p < 4; ++p) {
        uint32_t t0 = 0, ok0 = 0;
        bo[p] = dec_v2_hardened_56b(blk->outer[p], bidx * 8u + (uint32_t)p, &t0, &ok0);
        if (p == 0) tr = t0;
        if (!ok0) merr++;
        pv++;
    }
    uint16_t s_bf = (uint16_t)(((bo[0] >> 48u) & 0xFFu) | (((bo[1] >> 48u) & 0xFFu) << 8u));
    float s_dec = bf16_to_f32(s_bf) / 31.0f;
    float c[32];
    for (int p = 0; p < 4; ++p)
        for (int k = 0; k < 8; ++k)
            c[p * 8 + k] = (float)((int)((bo[p] >> (k * 6)) & 0x3Full) - 32) * s_dec;

    if (master_2x) {
        for (int p = 0; p < 4; ++p) {
            uint32_t ok1 = 0;
            bi[p] = dec_v2_hardened_56b(blk->inner[p], bidx * 8u + 4u + (uint32_t)p, NULL, &ok1);
            if (!ok1) merr++;
            pv++;
        }
        uint16_t rs_bf = (uint16_t)(((bi[0] >> 48u) & 0xFFu) | (((bi[1] >> 48u) & 0xFFu) << 8u));
        float rs_dec = bf16_to_f32(rs_bf) / 31.0f;
        for (int p = 0; p < 4; ++p)
            for (int k = 0; k < 8; ++k)
                c[p * 8 + k] += (float)((int)((bi[p] >> (k * 6)) & 0x3Full) - 32) * rs_dec;
    }
    fwht32(c);
    memcpy(out_w, c, 32 * sizeof(float));
    if (trit_out) *trit_out = tr;
    if (mac_err_cnt) *mac_err_cnt += merr;
    if (pv_cnt) *pv_cnt += pv;
}

typedef struct {
    N4Block *blocks;
    size_t   n_blocks;
    uint32_t base_id;
} N4Slab;

static void n4_slab_alloc(N4Slab *s, size_t n_blocks, uint32_t base_id) {
    s->blocks = (N4Block *)xalloc(n_blocks * sizeof(N4Block));
    s->n_blocks = n_blocks;
    s->base_id = base_id;
}

static void n4_slab_free(N4Slab *s) {
    free(s->blocks);
    s->blocks = NULL;
    s->n_blocks = 0;
}

static void n4_slab_encode(N4Slab *s, const float *w, uint32_t trit) {
    for (size_t b = 0; b < s->n_blocks; ++b)
        n4_encode_block(w + b * 32u, s->base_id + (uint32_t)b, trit, &s->blocks[b]);
}

static void n4_slab_decode(const N4Slab *s, int master_2x, float *w_out, uint32_t *trit0) {
    uint64_t merr = 0, pv = 0;
    for (size_t b = 0; b < s->n_blocks; ++b) {
        uint32_t tr = 0;
        n4_decode_block(&s->blocks[b], s->base_id + (uint32_t)b, master_2x,
                        w_out + b * 32u, (b == 0 && trit0) ? &tr : NULL, &merr, &pv);
        if (b == 0 && trit0) *trit0 = tr;
    }
    #pragma omp atomic
    g_audit.mac_errors += merr;
    #pragma omp atomic
    g_audit.particles_verified += pv;
}

static void n4_xor_buffers(void *dst, const void *delta, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *x = (const uint8_t *)delta;
    for (size_t i = 0; i < bytes; ++i) d[i] ^= x[i];
}

typedef struct {
    uint32_t *blk_idx;
    N4Block  *xor_blk;
    size_t    n_active;
    size_t    cap;
} SparseN2Xor;

static void sparse_n2_alloc(SparseN2Xor *d, size_t cap) {
    d->blk_idx = (uint32_t *)xalloc(cap * sizeof(uint32_t));
    d->xor_blk = (N4Block *)xalloc(cap * sizeof(N4Block));
    d->n_active = 0;
    d->cap = cap;
}

static void sparse_n2_free(SparseN2Xor *d) {
    free(d->blk_idx); free(d->xor_blk);
    memset(d, 0, sizeof(*d));
}

typedef struct {
    float cx, cy, r;
    int   kind; /* 0 = circle pillar, 1 = angled smooth capsule/baffle */
    float x1, y1;
} FluidObstacle;

typedef struct {
    int   scen_id;
    char  name[48];
    int   n_obs;
    FluidObstacle obs[MAX_OBSTACLES];
    int   has_pour;
    float pour_x, pour_y, pour_vx, pour_vy;
    float slosh_amp, slosh_freq;
    float light_dir_x, light_dir_y;
    int   split_id; /* 0=TRAIN, 1=VAL, 2=TEST */
} FluidScenario;

static FluidScenario get_scenario(int scen_id) {
    FluidScenario s;
    memset(&s, 0, sizeof(s));
    s.scen_id = scen_id;
    switch (scen_id) {
        case SCEN_TRAIN_DAM_CYL:
            snprintf(s.name, sizeof(s.name), "train_dam_cylinder");
            s.split_id = 0; s.n_obs = 1;
            s.obs[0] = (FluidObstacle){0.92f, 0.24f, 0.11f, 0, 0.0f, 0.0f};
            s.has_pour = 0; s.slosh_amp = 1.6f; s.slosh_freq = 3.2f;
            s.light_dir_x = -0.35f; s.light_dir_y = 0.90f;
            break;
        case SCEN_TRAIN_TWIN_POUR:
            snprintf(s.name, sizeof(s.name), "train_twin_pour_baffle");
            s.split_id = 0; s.n_obs = 1;
            s.obs[0] = (FluidObstacle){0.62f, 0.34f, 0.045f, 1, 1.05f, 0.22f};
            s.has_pour = 1; s.pour_x = 0.55f; s.pour_y = 0.78f; s.pour_vx = 0.65f; s.pour_vy = -1.2f;
            s.slosh_amp = 0.8f; s.slosh_freq = 2.6f;
            s.light_dir_x = 0.25f; s.light_dir_y = 0.94f;
            break;
        case SCEN_TRAIN_SLOSH_TANK:
            snprintf(s.name, sizeof(s.name), "train_slosh_basin");
            s.split_id = 0; s.n_obs = 1;
            s.obs[0] = (FluidObstacle){0.80f, 0.16f, 0.085f, 0, 0.0f, 0.0f};
            s.has_pour = 0; s.slosh_amp = 3.2f; s.slosh_freq = 4.1f;
            s.light_dir_x = 0.10f; s.light_dir_y = 0.97f;
            break;
        case SCEN_VAL_CASCADE_BAFF:
            snprintf(s.name, sizeof(s.name), "val_cascade_twin_baffles");
            s.split_id = 1; s.n_obs = 2;
            s.obs[0] = (FluidObstacle){0.42f, 0.44f, 0.040f, 1, 0.74f, 0.34f};
            s.obs[1] = (FluidObstacle){1.08f, 0.22f, 0.095f, 0, 0.0f, 0.0f};
            s.has_pour = 1; s.pour_x = 0.36f; s.pour_y = 0.80f; s.pour_vx = 0.85f; s.pour_vy = -1.35f;
            s.slosh_amp = 1.4f; s.slosh_freq = 3.5f;
            s.light_dir_x = -0.22f; s.light_dir_y = 0.95f;
            break;
        case SCEN_VAL_ASYM_WAVE:
            snprintf(s.name, sizeof(s.name), "val_asymmetric_wave_pillar");
            s.split_id = 1; s.n_obs = 1;
            s.obs[0] = (FluidObstacle){1.02f, 0.25f, 0.115f, 0, 0.0f, 0.0f};
            s.has_pour = 0; s.slosh_amp = 3.8f; s.slosh_freq = 4.6f;
            s.light_dir_x = 0.38f; s.light_dir_y = 0.91f;
            break;
        case SCEN_TEST_HERO_WATER:
            snprintf(s.name, sizeof(s.name), "test_hero_waterfall_hydrofoil");
            s.split_id = 2; s.n_obs = 2;
            s.obs[0] = (FluidObstacle){0.62f, 0.34f, 0.048f, 1, 0.92f, 0.26f};
            s.obs[1] = (FluidObstacle){1.18f, 0.22f, 0.105f, 0, 0.0f, 0.0f};
            s.has_pour = 1; s.pour_x = 0.24f; s.pour_y = 0.81f; s.pour_vx = 1.15f; s.pour_vy = -1.45f;
            s.slosh_amp = 2.1f; s.slosh_freq = 3.4f;
            s.light_dir_x = -0.28f; s.light_dir_y = 0.94f;
            break;
        default: /* SCEN_TEST_DOUBLE_DAM */
            snprintf(s.name, sizeof(s.name), "test_double_dam_twin_pillars");
            s.split_id = 2; s.n_obs = 2;
            s.obs[0] = (FluidObstacle){0.64f, 0.20f, 0.088f, 0, 0.0f, 0.0f};
            s.obs[1] = (FluidObstacle){0.98f, 0.26f, 0.088f, 0, 0.0f, 0.0f};
            s.has_pour = 0; s.slosh_amp = 2.5f; s.slosh_freq = 3.9f;
            s.light_dir_x = 0.20f; s.light_dir_y = 0.96f;
            break;
    }
    return s;
}

static float scen_obs_sdf(const FluidScenario *sc, float x, float y, float *nx_o, float *ny_o) {
    float best = 1e9f;
    float bnx = 0.0f, bny = 1.0f;
    for (int i = 0; i < sc->n_obs; ++i) {
        const FluidObstacle *ob = &sc->obs[i];
        float d, nx, ny;
        if (ob->kind == 0) {
            float dx = x - ob->cx, dy = y - ob->cy;
            float l = sqrtf(dx * dx + dy * dy) + 1e-7f;
            d = l - ob->r; nx = dx / l; ny = dy / l;
        } else {
            float sx = ob->x1 - ob->cx, sy = ob->y1 - ob->cy;
            float sl2 = sx * sx + sy * sy + 1e-8f;
            float t = clamp_f(((x - ob->cx) * sx + (y - ob->cy) * sy) / sl2, 0.0f, 1.0f);
            float qx = ob->cx + t * sx, qy = ob->cy + t * sy;
            float dx = x - qx, dy = y - qy;
            float l = sqrtf(dx * dx + dy * dy) + 1e-7f;
            d = l - ob->r; nx = dx / l; ny = dy / l;
        }
        if (d < best) { best = d; bnx = nx; bny = ny; }
    }
    if (nx_o) *nx_o = bnx;
    if (ny_o) *ny_o = bny;
    return best;
}

static inline void fluid_resolve_obstacle(const FluidObstacle *ob, float *x, float *y,
                                          float *vx, float *vy, float pad) {
    if (ob->kind == 0) {
        float dx = *x - ob->cx, dy = *y - ob->cy;
        float d2 = dx * dx + dy * dy;
        float rr = ob->r + pad;
        if (d2 < rr * rr) {
            float d = sqrtf(d2);
            float nx = (d > 1e-6f) ? (dx / d) : 0.0f;
            float ny = (d > 1e-6f) ? (dy / d) : 1.0f;
            *x = ob->cx + nx * rr;
            *y = ob->cy + ny * rr;
            if (vx && vy) {
                float vn = (*vx) * nx + (*vy) * ny;
                if (vn < 0.0f) {
                    *vx -= 1.15f * vn * nx;
                    *vy -= 1.15f * vn * ny;
                }
            }
        }
    } else {
        float sx = ob->x1 - ob->cx, sy = ob->y1 - ob->cy;
        float sl2 = sx * sx + sy * sy + 1e-8f;
        float t = clamp_f(((*x - ob->cx) * sx + (*y - ob->cy) * sy) / sl2, 0.0f, 1.0f);
        float qx = ob->cx + t * sx, qy = ob->cy + t * sy;
        float dx = *x - qx, dy = *y - qy;
        float d2 = dx * dx + dy * dy;
        float rr = ob->r + pad;
        if (d2 < rr * rr) {
            float d = sqrtf(d2);
            float nx = (d > 1e-6f) ? (dx / d) : 0.0f;
            float ny = (d > 1e-6f) ? (dy / d) : 1.0f;
            *x = qx + nx * rr;
            *y = qy + ny * rr;
            if (vx && vy) {
                float vn = (*vx) * nx + (*vy) * ny;
                if (vn < 0.0f) {
                    *vx -= 1.12f * vn * nx;
                    *vy -= 1.12f * vn * ny;
                }
            }
        }
    }
}

/* Contiguous 32-particle Hilbert-ordered AoSoA cavity tile (1,792 B = 56 B/particle working set) */
typedef struct __attribute__((aligned(64))) {
    float px[32], py[32], pz[32];
    float vx[32], vy[32], vz[32];
    float rho[32], vort[32];
    float c00[32], c01[32], c10[32], c11[32], c22[32]; /* compact APIC affine velocity matrix */
    uint8_t  active[32];
    uint8_t  band[32];      /* 0=bulk, 1=narrow-band free-surface / obstacle / high-vort */
    uint32_t hilbert_key;   /* 30-bit 3D Skilling Hilbert key of representative voxel */
    uint8_t  n3a_trit;      /* 0=quiescent bulk, 1=active laminar, 2=narrow-band surface/impact */
    uint8_t  dirty_flag;    /* 1 if tile moved beyond N2 diff threshold since last seal */
    uint16_t pad;
} FluidTile32;

/* Elastic Sparse 3D Skilling Hilbert Hashed Active-Voxel Grid (zero wasted empty-air cells!) */
typedef struct {
    uint32_t key;
    uint32_t ht_slot;
    uint16_t cx, cy, cz;
    uint16_t pad;
    int32_t  start, count, fill;
} ActiveVoxel;

typedef struct {
    int       sv_gx, sv_gy, sv_gz; /* unclamped physical cell dimensions (no 96x64x16 cap!) */
    uint32_t  hash_cap;            /* power-of-2 open-addressed hash table capacity */
    uint32_t  hash_mask;
    uint32_t *ht_key;              /* UINT32_MAX = empty slot; else 30-bit Hilbert key */
    int32_t  *ht_vox;              /* index into voxels[0..n_active-1] */
    ActiveVoxel *voxels;
    int32_t   vox_cap;
    int32_t   n_active;
    /* Pre-allocated narrow-band particle work arrays (zero malloc inside substeps!) */
    int32_t   nb_cap;
    int32_t   n_nb;
    int32_t  *nb_pid;    /* packed (tile << 5) | lane */
    int32_t  *nb_vid;    /* active voxel index */
    int32_t  *nb_sorted; /* sorted index into 0..n_nb-1 */
    float    *nb_px, *nb_py, *nb_pz;
    float    *nb_ox, *nb_oy, *nb_oz;
    float    *nb_vx, *nb_vy, *nb_vz;
    float    *nb_rho, *nb_lam;
    float    *nb_dpx, *nb_dpy, *nb_dpz;
} SparseVoxelGrid;

static uint32_t next_pow2_u32(uint32_t v) {
    if (v < 64u) return 64u;
    v--;
    v |= v >> 1; v |= v >> 2; v |= v >> 4; v |= v >> 8; v |= v >> 16;
    return v + 1u;
}

static void svg_alloc(SparseVoxelGrid *g, int sv_gx, int sv_gy, int sv_gz, int nb_cap) {
    memset(g, 0, sizeof(*g));
    g->sv_gx = sv_gx; g->sv_gy = sv_gy; g->sv_gz = sv_gz;
    g->nb_cap = nb_cap;
    int est_vox = nb_cap;
    if (est_vox < 512) est_vox = 512;
    if (est_vox > 262144) est_vox = 262144;
    g->vox_cap = est_vox;
    g->hash_cap = next_pow2_u32((uint32_t)est_vox * 2u);
    g->hash_mask = g->hash_cap - 1u;
    g->ht_key = (uint32_t *)xalloc((size_t)g->hash_cap * sizeof(uint32_t));
    g->ht_vox = (int32_t *)xalloc((size_t)g->hash_cap * sizeof(int32_t));
    g->voxels = (ActiveVoxel *)xalloc((size_t)g->vox_cap * sizeof(ActiveVoxel));
    for (uint32_t i = 0; i < g->hash_cap; ++i) g->ht_key[i] = UINT32_MAX;

    size_t nc = (size_t)nb_cap;
    g->nb_pid    = (int32_t *)xalloc(nc * sizeof(int32_t));
    g->nb_vid    = (int32_t *)xalloc(nc * sizeof(int32_t));
    g->nb_sorted = (int32_t *)xalloc(nc * sizeof(int32_t));
    g->nb_px  = (float *)xalloc(nc * sizeof(float)); g->nb_py  = (float *)xalloc(nc * sizeof(float)); g->nb_pz  = (float *)xalloc(nc * sizeof(float));
    g->nb_ox  = (float *)xalloc(nc * sizeof(float)); g->nb_oy  = (float *)xalloc(nc * sizeof(float)); g->nb_oz  = (float *)xalloc(nc * sizeof(float));
    g->nb_vx  = (float *)xalloc(nc * sizeof(float)); g->nb_vy  = (float *)xalloc(nc * sizeof(float)); g->nb_vz  = (float *)xalloc(nc * sizeof(float));
    g->nb_rho = (float *)xalloc(nc * sizeof(float)); g->nb_lam = (float *)xalloc(nc * sizeof(float));
    g->nb_dpx = (float *)xalloc(nc * sizeof(float)); g->nb_dpy = (float *)xalloc(nc * sizeof(float)); g->nb_dpz = (float *)xalloc(nc * sizeof(float));
}

static void svg_free(SparseVoxelGrid *g) {
    free(g->ht_key); free(g->ht_vox); free(g->voxels);
    free(g->nb_pid); free(g->nb_vid); free(g->nb_sorted);
    free(g->nb_px); free(g->nb_py); free(g->nb_pz);
    free(g->nb_ox); free(g->nb_oy); free(g->nb_oz);
    free(g->nb_vx); free(g->nb_vy); free(g->nb_vz);
    free(g->nb_rho); free(g->nb_lam);
    free(g->nb_dpx); free(g->nb_dpy); free(g->nb_dpz);
    memset(g, 0, sizeof(*g));
}

static inline uint32_t svg_hash_key(uint32_t key) {
    uint32_t h = key * 0x9E3779B1u;
    return h ^ (h >> 16u);
}

static void svg_clear(SparseVoxelGrid *g) {
    /* Exact O(n_active) sparse reset via recorded ht_slot (zero broken probe chains!) */
    for (int32_t v = 0; v < g->n_active; ++v)
        g->ht_key[g->voxels[v].ht_slot] = UINT32_MAX;
    g->n_active = 0;
    g->n_nb = 0;
}

static inline int32_t svg_find_voxel(const SparseVoxelGrid *g, uint32_t key) {
    uint32_t slot = svg_hash_key(key) & g->hash_mask;
    for (uint32_t probe = 0; probe < 64u; ++probe) {
        uint32_t k = g->ht_key[slot];
        if (k == key) return g->ht_vox[slot];
        if (k == UINT32_MAX) return -1;
        slot = (slot + 1u) & g->hash_mask;
    }
    return -1;
}

static inline int32_t svg_get_or_insert_voxel(SparseVoxelGrid *g, uint32_t key, uint16_t cx, uint16_t cy, uint16_t cz) {
    uint32_t slot = svg_hash_key(key) & g->hash_mask;
    for (uint32_t probe = 0; probe < 64u; ++probe) {
        uint32_t k = g->ht_key[slot];
        if (k == key) return g->ht_vox[slot];
        if (k == UINT32_MAX) {
            if (g->n_active >= g->vox_cap) return -1;
            int32_t vid = g->n_active++;
            g->ht_key[slot] = key;
            g->ht_vox[slot] = vid;
            g->voxels[vid] = (ActiveVoxel){ key, slot, cx, cy, cz, 0, 0, 0, 0 };
            return vid;
        }
        slot = (slot + 1u) & g->hash_mask;
    }
    return -1;
}

/* Matrix-Free Staggered MAC APIC/FLIP-PIC Grid with Per-Thread Zero-Contention Buffers */
typedef struct {
    float *mass;
    float *u, *wu;
    float *v, *wv;
    float *w, *ww;
} ApicThreadBuf;

typedef struct {
    int    gx, gy, gz, n_cells;
    int    nu, nv, nw;
    float  hx, hy, hz, inv_hx, inv_hy, inv_hz, cell_vol;
    float *mass;
    float *u, *wu, *u_prev;
    float *v, *wv, *v_prev;
    float *w, *ww, *w_prev;
    float *p, *div_rhs, *vort_cell;
    uint8_t *solid_mask;
    uint8_t *cell_type; /* 0=AIR, 1=FLUID, 2=SOLID */
    uint8_t *nb_cell;   /* 1=free-surface / obstacle-adjacent / high-vorticity narrow-band */
    int      n_threads;
    ApicThreadBuf tbuf[MAX_OMP_THREADS_CAP];
} ApicGrid;

static void apic_alloc(ApicGrid *a, int gx, int gy, int gz, const FluidScenario *sc) {
    memset(a, 0, sizeof(*a));
    a->gx = gx; a->gy = gy; a->gz = gz;
    a->n_cells = gx * gy * gz;
    a->nu = (gx + 1) * gy * gz;
    a->nv = gx * (gy + 1) * gz;
    a->nw = gx * gy * (gz + 1);
    a->hx = TANK_W / (float)gx; a->inv_hx = 1.0f / a->hx;
    a->hy = TANK_H / (float)gy; a->inv_hy = 1.0f / a->hy;
    a->hz = TANK_D / (float)gz; a->inv_hz = 1.0f / a->hz;
    a->cell_vol = a->hx * a->hy * a->hz;

    a->mass      = (float *)xalloc((size_t)a->n_cells * sizeof(float));
    a->u         = (float *)xalloc((size_t)a->nu * sizeof(float));
    a->wu        = (float *)xalloc((size_t)a->nu * sizeof(float));
    a->u_prev    = (float *)xalloc((size_t)a->nu * sizeof(float));
    a->v         = (float *)xalloc((size_t)a->nv * sizeof(float));
    a->wv        = (float *)xalloc((size_t)a->nv * sizeof(float));
    a->v_prev    = (float *)xalloc((size_t)a->nv * sizeof(float));
    a->w         = (float *)xalloc((size_t)a->nw * sizeof(float));
    a->ww        = (float *)xalloc((size_t)a->nw * sizeof(float));
    a->w_prev    = (float *)xalloc((size_t)a->nw * sizeof(float));
    a->p         = (float *)xalloc((size_t)a->n_cells * sizeof(float));
    a->div_rhs   = (float *)xalloc((size_t)a->n_cells * sizeof(float));
    a->vort_cell = (float *)xalloc((size_t)a->n_cells * sizeof(float));
    a->solid_mask = (uint8_t *)xalloc((size_t)a->n_cells);
    a->cell_type  = (uint8_t *)xalloc((size_t)a->n_cells);
    a->nb_cell    = (uint8_t *)xalloc((size_t)a->n_cells);

    /* Precompute static obstacle solid mask */
    for (int k = 0; k < gz; ++k) {
        for (int j = 0; j < gy; ++j) {
            float cy = ((float)j + 0.5f) * a->hy;
            for (int i = 0; i < gx; ++i) {
                float cx = ((float)i + 0.5f) * a->hx;
                int cid = (k * gy + j) * gx + i;
                float sd = scen_obs_sdf(sc, cx, cy, NULL, NULL);
                a->solid_mask[cid] = (sd < -0.15f * a->hx) ? 1u : 0u;
            }
        }
    }

    int nt = omp_get_max_threads();
    if (nt < 1) nt = 1;
    if (nt > MAX_OMP_THREADS_CAP) nt = MAX_OMP_THREADS_CAP;
    a->n_threads = nt;
    for (int t = 0; t < nt; ++t) {
        a->tbuf[t].mass = (float *)xalloc((size_t)a->n_cells * sizeof(float));
        a->tbuf[t].u    = (float *)xalloc((size_t)a->nu * sizeof(float));
        a->tbuf[t].wu   = (float *)xalloc((size_t)a->nu * sizeof(float));
        a->tbuf[t].v    = (float *)xalloc((size_t)a->nv * sizeof(float));
        a->tbuf[t].wv   = (float *)xalloc((size_t)a->nv * sizeof(float));
        a->tbuf[t].w    = (float *)xalloc((size_t)a->nw * sizeof(float));
        a->tbuf[t].ww   = (float *)xalloc((size_t)a->nw * sizeof(float));
    }
}

static void apic_free(ApicGrid *a) {
    free(a->mass); free(a->u); free(a->wu); free(a->u_prev);
    free(a->v); free(a->wv); free(a->v_prev);
    free(a->w); free(a->ww); free(a->w_prev);
    free(a->p); free(a->div_rhs); free(a->vort_cell);
    free(a->solid_mask); free(a->cell_type); free(a->nb_cell);
    for (int t = 0; t < a->n_threads; ++t) {
        free(a->tbuf[t].mass);
        free(a->tbuf[t].u); free(a->tbuf[t].wu);
        free(a->tbuf[t].v); free(a->tbuf[t].wv);
        free(a->tbuf[t].w); free(a->tbuf[t].ww);
    }
    memset(a, 0, sizeof(*a));
}

typedef struct {
    int    n;
    int    n_tiles;
    int    n_pad;
    float  h;
    float  dx;
    float  mass;
    float  poly6_c;
    float  spiky_c;
    float  w_dq;
    float  sim_time;
    int    pour_cursor;
    int    step_counter;
    FluidScenario scen;

    /* Contiguous 32-particle Hilbert-ordered AoSoA cavity tiles (double-buffered) */
    FluidTile32 *tiles;
    FluidTile32 *tiles_alt;

    /* Physical O(N) Hilbert radix-sort scratch (pre-allocated once!) */
    uint32_t *radix_cnt;  /* 65536 buckets */
    uint32_t *radix_pos;  /* 65536 buckets */
    uint16_t *part_bkt;   /* per-particle 16-bit Hilbert bucket */

    /* Elastic sparse active-voxel grid for narrow-band PBF/SPH */
    SparseVoxelGrid svg;
    /* Matrix-free staggered MAC APIC/FLIP-PIC grid */
    ApicGrid apic;

    /* Pure-Softspace² boundary state slabs (all pre-allocated, ZERO hot-loop malloc!) */
    N4Slab      state_slab;      /* n_tiles * 8 N4Blocks */
    N4Slab      prev_slab;       /* previous frame N4 slab for sparse N2 XOR diff */
    N4Slab      checkpoint_slab; /* persistent N5 checkpoint slab (no per-substep malloc!) */
    N4Block    *xdelta_buf;      /* persistent XOR rollback scratch buffer */
    SparseN2Xor frame_diff;

    /* Feature flags (for matched controls & single-component ablations) */
    int has_softspace;
    int master_2x;
    int enable_hilbert_reorder;
    int enable_n3a_quiescence;
    int enable_n2_xor_diffs;
    int legacy_pure_pbf;         /* 1 = force full-domain pure PBF (for legacy 6,144 comparison) */

    /* Granular timing & telemetry */
    double physics_ms;
    double codec_encode_ms;
    double codec_decode_ms;
    uint64_t total_frame_diff_active_blocks;
    uint64_t total_frame_diff_total_blocks;
    uint64_t total_n3a_quiescent_tiles;
    uint64_t total_n3a_laminar_tiles;
    uint64_t total_n3a_narrowband_tiles;
    uint64_t total_sparse_active_voxels;
    uint64_t total_sparse_grid_samples;

    /* Stability & conservation diagnostics */
    double sum_rel_density_err;
    int    density_samples;
    int    tunnel_events;
    int    energy_blowups;
    int    n5_rollbacks;
    double initial_ke;
    double peak_ke;
    double last_ke;
} FluidSim;

static inline void fluid_tile_color(float rho_i, float vx_i, float vy_i, float vz_i,
                                    float py_i, float vort_i, float rest_rho, float foam_vort_gain,
                                    float *cr, float *cg, float *cb) {
    float r_norm = clamp_f(rho_i / (rest_rho + 1e-5f), 0.15f, 1.35f);
    float spd = sqrtf(vx_i * vx_i + vy_i * vy_i + vz_i * vz_i);
    float s_norm = clamp_f(spd / 2.6f, 0.0f, 1.0f);
    float depth_norm = clamp_f(1.0f - (py_i / 0.58f), 0.0f, 1.0f);
    float v_norm = clamp_f((vort_i * 0.055f) * foam_vort_gain, 0.0f, 1.0f);
    float aeration = clamp_f((1.05f - r_norm) * 1.45f, 0.0f, 1.0f);
    float foam = clamp_f(0.55f * aeration * s_norm + 0.45f * v_norm * (0.4f + 0.6f * s_norm) +
                         0.30f * smoothstep_f(0.60f, 1.0f, s_norm) * aeration, 0.0f, 1.0f);
    float deep_w = clamp_f(depth_norm * smoothstep_f(0.65f, 1.05f, r_norm), 0.0f, 1.0f);
    float crest_w = clamp_f((1.0f - deep_w) * (0.35f + 0.65f * s_norm), 0.0f, 1.0f);
    float r = 0.02f * deep_w + 0.06f * (1.0f - deep_w) + 0.18f * crest_w;
    float g = 0.16f * deep_w + 0.48f * (1.0f - deep_w) + 0.30f * crest_w;
    float b = 0.44f * deep_w + 0.76f * (1.0f - deep_w) + 0.16f * crest_w;
    *cr = clamp_f(r * (1.0f - foam) + 0.94f * foam, 0.0f, 1.0f);
    *cg = clamp_f(g * (1.0f - foam) + 0.97f * foam, 0.0f, 1.0f);
    *cb = clamp_f(b * (1.0f - foam) + 1.00f * foam, 0.0f, 1.0f);
}

/* Included by the storage adapter after the pinned FluidSim definition.
 * Both live layouts borrow the idle Hilbert destination for the N5 checkpoint.
 * Only the shared layout also reuses the N5 buffers for N2. */
typedef enum {
    FLUID_ORIGINAL,
    FLUID_SEPARATE,
    FLUID_SHARED
} FluidWorkspace;

_Static_assert(sizeof(FluidTile32) >= 8u * sizeof(N4Block), "N5 checkpoint capacity");
_Static_assert(_Alignof(FluidTile32) >= _Alignof(N4Block), "N5 checkpoint alignment");

static void allocate_checkpoint(FluidSim *f, size_t blocks, uint32_t base_id, FluidWorkspace layout) {
    if (layout == FLUID_ORIGINAL || f->n != f->n_pad) {
        n4_slab_alloc(&f->checkpoint_slab, blocks, base_id);
        return;
    }
    f->checkpoint_slab = (N4Slab){(N4Block *)f->tiles_alt, blocks, base_id};
}

/* The caller detaches borrowed views before overwriting or freeing the
 * destination. An independently allocated previous slab keeps its owner. */
static int detach_checkpoint(FluidSim *f) {
    if (!f->tiles_alt || f->checkpoint_slab.blocks != (N4Block *)f->tiles_alt) return 0;
    if (f->prev_slab.blocks == f->checkpoint_slab.blocks) f->prev_slab.blocks = NULL;
    f->checkpoint_slab.blocks = NULL;
    return 1;
}

/* N5 has finished. The scatter fills every lane in a complete tile but
 * leaves padding untouched. Restore the allocator's original zero fill. */
static int prepare_scatter(FluidSim *f) {
    if (!detach_checkpoint(f)) return 0;
    memset(f->tiles_alt, 0, (size_t)f->n_tiles * sizeof(*f->tiles_alt));
    return 1;
}

/* After the swap, N2 writes each previous block it compares. The next N5
 * step overwrites the entire checkpoint before a rollback can read it. */
static void rebind_checkpoint(FluidSim *f) {
    f->checkpoint_slab.blocks = (N4Block *)f->tiles_alt;
    if (!f->prev_slab.blocks) f->prev_slab.blocks = f->checkpoint_slab.blocks;
}

#line 2193
static void fluid_init_storage(FluidSim *f, int n_particles, int scen_id, int use_softspace, int master_2x,
                          float apic_grid_scale, int enable_hilbert_reorder, int enable_n3a_quiescence,
                          int enable_n2_xor_diffs, int legacy_pure_pbf, double pool_fraction, FluidWorkspace layout) {
    memset(f, 0, sizeof(*f));
    f->n = n_particles;
    f->n_tiles = (n_particles + N4_BLOCK - 1) / N4_BLOCK;
    f->n_pad = f->n_tiles * N4_BLOCK;
    f->scen = get_scenario(scen_id);
    f->has_softspace = use_softspace;
    f->master_2x = master_2x;
    f->enable_hilbert_reorder = enable_hilbert_reorder;
    f->enable_n3a_quiescence = enable_n3a_quiescence;
    f->enable_n2_xor_diffs = enable_n2_xor_diffs;
    f->legacy_pure_pbf = legacy_pure_pbf;

    /* Dimensionally similar scaling: target fluid volume = 0.06048 m^3 across ALL N */
    const float vol_fluid = 0.06048f;
    float vp = vol_fluid / (float)n_particles;
    f->dx = cbrtf(vp);
    f->h  = 2.15f * f->dx;
    f->mass = 1000.0f * vp;
    float h = f->h;
    float pi = 3.14159265358979323846f;
    f->poly6_c = 315.0f / (64.0f * pi * powf(h, 9.0f));
    f->spiky_c = -45.0f / (pi * powf(h, 6.0f));
    float dq = 0.25f * h;
    float d2 = h * h - dq * dq;
    f->w_dq = f->poly6_c * d2 * d2 * d2;

    f->tiles     = (FluidTile32 *)xalloc((size_t)f->n_tiles * sizeof(FluidTile32));
    // Exact initialization for fields left untouched by SET_PART.
    for(int t=0;t<f->n_tiles;t++){
        FluidTile32 *tile=&f->tiles[t];
        memset(tile->c00,0,5*sizeof tile->c00);
        memset((unsigned char*)tile+offsetof(FluidTile32,hilbert_key),0,
               sizeof(*tile)-offsetof(FluidTile32,hilbert_key));
    }
    f->tiles_alt = (FluidTile32 *)xalloc((size_t)f->n_tiles * sizeof(FluidTile32));
    f->radix_cnt = (uint32_t *)xalloc(65536u * sizeof(uint32_t));
    f->radix_pos = (uint32_t *)xalloc(65536u * sizeof(uint32_t));
    f->part_bkt  = (uint16_t *)xalloc((size_t)f->n_pad * sizeof(uint16_t));

    /* Unclamped sparse active-voxel grid dimensions (supports 1M-4M+ without cell overpacking!) */
    morton_lut_init();
    int sv_gx = clamp_i((int)ceilf(TANK_W / h) + 2, 4, 1020);
    int sv_gy = clamp_i((int)ceilf(TANK_H / h) + 2, 4, 1020);
    int sv_gz = clamp_i((int)ceilf(TANK_D / h) + 2, 2, 1020);
    /* Free-surface narrow-band shell scales as O(N^(2/3)) rather than O(N) */
    int nb_cap = (n_particles <= 16384) ? f->n_pad : (int)(32.0f * powf((float)n_particles, 0.6667f));
    if (nb_cap > 49152 && n_particles > 65536) nb_cap = 49152;
    if (nb_cap > f->n_pad) nb_cap = f->n_pad;
    if (nb_cap < 4096) nb_cap = f->n_pad;
    svg_alloc(&f->svg, sv_gx, sv_gy, sv_gz, nb_cap);

    /* Elastic staggered MAC APIC/FLIP grid scaled to particle count and genome gene */
    float gs = clamp_f(apic_grid_scale, 0.75f, 1.45f);
    float target_cell = f->dx * 2.15f / gs;
    int mgx = clamp_i((int)ceilf(TANK_W / target_cell), 16, 136);
    int mgy = clamp_i((int)ceilf((float)mgx * (TANK_H / TANK_W)), 10, 78);
    int mgz = clamp_i((int)ceilf((float)mgx * (TANK_D / TANK_W)), 2, 12);
    apic_start=arena;
    apic_alloc(&f->apic, mgx, mgy, mgz, &f->scen);

    if (use_softspace) {
        size_t nblk = (size_t)f->n_tiles * 8u; /* px,py,pz,vx,vy,vz,rho,vort */
        uint32_t bid = 100000u + (uint32_t)(scen_id * 16384);
        n4_slab_alloc(&f->state_slab,      nblk, bid);
        if (layout != FLUID_SHARED) n4_slab_alloc(&f->prev_slab,       nblk, bid);
        allocate_checkpoint(f, nblk, bid, layout);
        if (layout != FLUID_SHARED) f->xdelta_buf = (N4Block *)xalloc(nblk * sizeof(N4Block));
        sparse_n2_alloc(&f->frame_diff, nblk);
        if (layout == FLUID_SHARED) {
            /* The N5 checkpoint and rollback scratch are finished before
             * N2 writes each previous block it reads and publishes a new delta. */
            f->prev_slab = f->checkpoint_slab;
            f->xdelta_buf = f->frame_diff.xor_blk;
        }
#line 2256
    }

    /* Populate initial dense water molecules directly into contiguous FluidTile32 tiles */
    uint64_t rng = splitmix64(0xF100D000ull ^ ((uint64_t)scen_id * 0x9E3779B97F4A7C15ull) ^ (uint64_t)n_particles);
    float sp = f->dx * 0.92f;
    int idx = 0;

    #define SET_PART(IDX, X, Y, Z, VX, VY, VZ, ACT) do { \
        int _t = (IDX) >> 5, _l = (IDX) & 31; \
        f->tiles[_t].px[_l] = (X); f->tiles[_t].py[_l] = (Y); f->tiles[_t].pz[_l] = (Z); \
        f->tiles[_t].vx[_l] = (VX); f->tiles[_t].vy[_l] = (VY); f->tiles[_t].vz[_l] = (VZ); \
        f->tiles[_t].rho[_l] = 1000.0f; f->tiles[_t].vort[_l] = 0.0f; \
        f->tiles[_t].active[_l] = (uint8_t)(ACT); f->tiles[_t].band[_l] = 0u; \
    } while (0)

    if (scen_id == SCEN_TEST_DOUBLE_DAM) {
        for (int side = 0; side < 2 && idx < n_particles; ++side) {
            int target = (side == 0) ? (n_particles / 2) : n_particles;
            float x0 = (side == 0) ? 0.04f : 1.12f;
            float x1 = (side == 0) ? 0.48f : 1.56f;
            for (float y = 0.04f; y < 0.84f && idx < target; y += sp) {
                for (float x = x0; x < x1 && idx < target; x += sp) {
                    for (float z = 0.02f; z < TANK_D - 0.02f && idx < target; z += sp) {
                        float px = clamp_f(x + (float)(rng_u01(&rng) - 0.5) * 0.15f * sp, 0.02f, TANK_W - 0.02f);
                        float py = clamp_f(y + (float)(rng_u01(&rng) - 0.5) * 0.15f * sp, 0.02f, TANK_H - 0.02f);
                        float pz = clamp_f(z + (float)(rng_u01(&rng) - 0.5) * 0.15f * sp, 0.015f, TANK_D - 0.015f);
                        SET_PART(idx, px, py, pz, (side == 0) ? 0.85f : -0.85f, 0.0f, 0.0f, 1);
                        idx++;
                    }
                }
            }
        }
        f->pour_cursor = idx;
    } else if (f->scen.has_pour) {
        int n_pool = (int)((double)n_particles * pool_fraction);
        for (float y = 0.03f; y < 0.52f && idx < n_pool; y += sp) {
            for (float x = 0.03f; x < TANK_W - 0.03f && idx < n_pool; x += sp) {
                float crest = (scen_id == SCEN_TEST_HERO_WATER)
                              ? (0.28f - 0.12f * (x / TANK_W) + 0.14f * expf(-18.0f * (x - 0.25f) * (x - 0.25f)))
                              : (0.24f + 0.10f * sinf(3.0f * x));
                if (y > crest) continue;
                for (float z = 0.02f; z < TANK_D - 0.02f && idx < n_pool; z += sp) {
                    float px = x + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp;
                    float py = y + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp;
                    for (int oi = 0; oi < f->scen.n_obs; ++oi)
                        fluid_resolve_obstacle(&f->scen.obs[oi], &px, &py, NULL, NULL, 0.015f);
                    px = clamp_f(px, 0.02f, TANK_W - 0.02f);
                    py = clamp_f(py, 0.02f, TANK_H - 0.02f);
                    float pz = clamp_f(z + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp, 0.015f, TANK_D - 0.015f);
                    SET_PART(idx, px, py, pz, (x < 0.50f) ? 0.65f : 0.15f, 0.0f, 0.0f, 1);
                    idx++;
                }
            }
        }
        f->pour_cursor = idx;
        while (idx < n_particles) {
            SET_PART(idx, f->scen.pour_x, f->scen.pour_y, 0.5f * TANK_D, 0.0f, 0.0f, 0.0f, 0);
            idx++;
        }
    } else {
        for (float y = 0.03f; y < 0.84f && idx < n_particles; y += sp) {
            for (float x = 0.03f; x < 0.78f && idx < n_particles; x += sp) {
                for (float z = 0.02f; z < TANK_D - 0.02f && idx < n_particles; z += sp) {
                    float px = x + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp;
                    float py = y + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp;
                    for (int oi = 0; oi < f->scen.n_obs; ++oi)
                        fluid_resolve_obstacle(&f->scen.obs[oi], &px, &py, NULL, NULL, 0.015f);
                    px = clamp_f(px, 0.02f, TANK_W - 0.02f);
                    py = clamp_f(py, 0.02f, TANK_H - 0.02f);
                    float pz = clamp_f(z + (float)(rng_u01(&rng) - 0.5) * 0.12f * sp, 0.015f, TANK_D - 0.015f);
                    SET_PART(idx, px, py, pz, 0.45f, 0.0f, 0.0f, 1);
                    idx++;
                }
            }
        }
        f->pour_cursor = idx;
    }
    while (idx < n_particles) {
        float px = 0.06f + (float)rng_u01(&rng) * 0.35f;
        float py = 0.12f + (float)rng_u01(&rng) * 0.42f;
        float pz = 0.02f + (float)rng_u01(&rng) * (TANK_D - 0.04f);
        SET_PART(idx, px, py, pz, 0.25f, 0.0f, 0.0f, 1);
        idx++;
    }
    #undef SET_PART

    for (int t = 0; t < f->n_tiles; ++t) {
        f->tiles[t].n3a_trit = 2u;
        f->tiles[t].dirty_flag = 1u;
    }
}

/* Physical O(N) 3D Skilling Hilbert reordering of particles into contiguous FluidTile32 tiles
 * Uses L1-resident 4,096-bucket (16 KB) exact 3D Skilling Hilbert curve (Manhattan-1 verified!) */
static uint16_t g_hilb4096_lut[4096];
static int      g_hilb4096_ready = 0;

static void hilb4096_lut_init(void) {
    if (g_hilb4096_ready) return;
    for (uint32_t x = 0; x < 16u; ++x)
        for (uint32_t y = 0; y < 16u; ++y)
            for (uint32_t z = 0; z < 16u; ++z) {
                uint8_t xyz[3] = {(uint8_t)x, (uint8_t)y, (uint8_t)z};
                g_hilb4096_lut[(x << 8u) | (y << 4u) | z] = hilbert_xyz_to_ord(xyz);
            }
    g_hilb4096_ready = 1;
}

static void fluid_hilbert_reorder(FluidSim *f) {
    if (!f->enable_hilbert_reorder) return;
    hilb4096_lut_init();
    const float sx = 15.99f / TANK_W, sy = 15.99f / TANK_H, sz = 15.99f / TANK_D;
    memset(f->radix_cnt, 0, 4097u * sizeof(uint32_t));

    /* Compute exact 12-bit 3D Skilling Hilbert bucket via 1-cycle L1 LUT; inactive tail -> bucket 4096 */
    #pragma omp parallel for schedule(static) if(f->n_tiles >= 512)
    for (int t = 0; t < f->n_tiles; ++t) {
        const FluidTile32 *tl = &f->tiles[t];
        int base = t << 5;
        for (int l = 0; l < 32; ++l) {
            int i = base + l;
            if (i >= f->n) break;
            if (!tl->active[l]) {
                f->part_bkt[i] = 4096u;
            } else {
                uint32_t hx = (uint32_t)clamp_i((int)(tl->px[l] * sx), 0, 15);
                uint32_t hy = (uint32_t)clamp_i((int)(tl->py[l] * sy), 0, 15);
                uint32_t hz = (uint32_t)clamp_i((int)(tl->pz[l] * sz), 0, 15);
                f->part_bkt[i] = g_hilb4096_lut[(hx << 8u) | (hy << 4u) | hz];
            }
        }
    }
    for (int i = 0; i < f->n; ++i) f->radix_cnt[f->part_bkt[i]]++;
    uint32_t sum = 0u;
    for (uint32_t b = 0; b < 4097u; ++b) {
        f->radix_pos[b] = sum;
        sum += f->radix_cnt[b];
    }
    int active_total = (int)f->radix_pos[4096u];

    const int borrowed_checkpoint = prepare_scatter(f);
#line 2411
    /* Scatter particles contiguously into double-buffered tiles_alt */
    for (int t = 0; t < f->n_tiles; ++t) {
        const FluidTile32 *src = &f->tiles[t];
        int base = t << 5;
        for (int l = 0; l < 32; ++l) {
            int i = base + l;
            if (i >= f->n) break;
            uint32_t dst_i = f->radix_pos[f->part_bkt[i]]++;
            int dt = (int)(dst_i >> 5u), dl = (int)(dst_i & 31u);
            FluidTile32 *dst = &f->tiles_alt[dt];
            dst->px[dl]  = src->px[l];  dst->py[dl]  = src->py[l];  dst->pz[dl]  = src->pz[l];
            dst->vx[dl]  = src->vx[l];  dst->vy[dl]  = src->vy[l];  dst->vz[dl]  = src->vz[l];
            dst->rho[dl] = src->rho[l]; dst->vort[dl]= src->vort[l];
            dst->c00[dl] = src->c00[l]; dst->c01[dl] = src->c01[l];
            dst->c10[dl] = src->c10[l]; dst->c11[dl] = src->c11[l]; dst->c22[dl] = src->c22[l];
            dst->active[dl] = src->active[l];
            dst->band[dl]   = src->band[l];
        }
    }
    for (int i = f->n; i < f->n_pad; ++i) {
        int dt = i >> 5, dl = i & 31;
        f->tiles_alt[dt].active[dl] = 0u;
        f->tiles_alt[dt].band[dl] = 0u;
    }

    #pragma omp parallel for schedule(static) if(f->n_tiles >= 512)
    for (int t = 0; t < f->n_tiles; ++t) {
        FluidTile32 *tl = &f->tiles_alt[t];
        uint32_t hx = (uint32_t)clamp_i((int)(tl->px[0] * sx), 0, 15);
        uint32_t hy = (uint32_t)clamp_i((int)(tl->py[0] * sy), 0, 15);
        uint32_t hz = (uint32_t)clamp_i((int)(tl->pz[0] * sz), 0, 15);
        tl->hilbert_key = g_hilb4096_lut[(hx << 8u) | (hy << 4u) | hz];
        tl->n3a_trit = 1u;
        tl->dirty_flag = 1u;
    }

    FluidTile32 *tmp = f->tiles;
    f->tiles = f->tiles_alt;
    f->tiles_alt = tmp;
    if (borrowed_checkpoint) rebind_checkpoint(f);
#line 2450
    f->pour_cursor = active_total;
}

/* Seal committed FluidTile32 state into N4 Full-H32 slab (embedding N3a 0-byte regime trits!) */
static void fluid_pack_n4(FluidSim *f, int force_all_tiles) {
    if (!f->has_softspace) return;
    double t0 = now_ms();
    int n_tiles = f->n_tiles;
    int respect_n3a = f->enable_n3a_quiescence && !force_all_tiles;

    #pragma omp parallel for schedule(static) if(n_tiles >= 128)
    for (int t = 0; t < n_tiles; ++t) {
        const FluidTile32 *tl = &f->tiles[t];
        if (respect_n3a && tl->n3a_trit == 0u && !tl->dirty_flag) continue;
        uint32_t tr = tl->n3a_trit;
        const float *ch[8] = { tl->px, tl->py, tl->pz, tl->vx, tl->vy, tl->vz, tl->rho, tl->vort };
        uint32_t base = (uint32_t)t * 8u;
        for (uint32_t c = 0; c < 8u; ++c) {
            uint32_t bi = base + c;
            n4_encode_block(ch[c], f->state_slab.base_id + bi, tr, &f->state_slab.blocks[bi]);
        }
    }
    f->codec_encode_ms += (now_ms() - t0);
}

static void fluid_unpack_n4(FluidSim *f, int master_2x) {
    if (!f->has_softspace) return;
    double t0 = now_ms();
    int n_tiles = f->n_tiles;
    uint64_t merr_tot = 0, pv_tot = 0;

    #pragma omp parallel for schedule(static) reduction(+:merr_tot,pv_tot) if(n_tiles >= 128)
    for (int t = 0; t < n_tiles; ++t) {
        FluidTile32 *tl = &f->tiles[t];
        float *ch[8] = { tl->px, tl->py, tl->pz, tl->vx, tl->vy, tl->vz, tl->rho, tl->vort };
        uint32_t base = (uint32_t)t * 8u;
        uint32_t tr = 1u;
        for (uint32_t c = 0; c < 8u; ++c) {
            uint32_t bi = base + c;
            n4_decode_block(&f->state_slab.blocks[bi], f->state_slab.base_id + bi,
                            master_2x, ch[c], (c == 0u) ? &tr : NULL, &merr_tot, &pv_tot);
        }
        tl->n3a_trit = (uint8_t)(tr % 3u);
    }
    #pragma omp atomic
    g_audit.mac_errors += merr_tot;
    #pragma omp atomic
    g_audit.particles_verified += pv_tot;
    f->codec_decode_ms += (now_ms() - t0);
}

/* Narrow-Band Micro-Scale PBF/SPH Solver on Elastic Sparse 3D Skilling Hilbert Active-Voxel Grid */
static void fluid_narrowband_pbf_pass(FluidSim *f, const float g[GENOME_LEN], float dt, int full_domain) {
    SparseVoxelGrid *svg = &f->svg;
    svg_clear(svg);

    const float h = f->h, h2 = h * h, inv_h = 1.0f / h, mass = f->mass;
    const float rest_rho = g[G_REST_DENSITY], inv_rho0 = 1.0f / rest_rho;
    const float poly6_c = f->poly6_c, spiky_c = f->spiky_c, inv_wdq = 1.0f / (f->w_dq + 1e-12f);
    const float scorr_k = g[G_SCORR_K];
    const float coh_k   = g[G_COHESION_K];
    const float vort_eps = g[G_VORT_EPS];
    const float xsph_c  = g[G_XSPH_C];
    const float min_d   = 0.56f * f->dx;
    const int   iters   = full_domain ? clamp_i((int)lrintf(g[G_PBF_ITERS]), 2, 4) : 1;
    const int   sv_gx = svg->sv_gx, sv_gy = svg->sv_gy, sv_gz = svg->sv_gz;

    /* 1. Gather narrow-band particles (N3a==2 surface/splash/obstacle cavities) & materialize ONLY occupied voxels */
    int n_nb = 0;
    for (int t = 0; t < f->n_tiles && n_nb < svg->nb_cap; ++t) {
        const FluidTile32 *tl = &f->tiles[t];
        if (!full_domain && tl->n3a_trit != 2u) continue;
        for (int l = 0; l < 32 && n_nb < svg->nb_cap; ++l) {
            if (!tl->active[l]) continue;
            if (!full_domain && !tl->band[l] && tl->vort[l] < 1.5f) continue;
            float x = tl->px[l], y = tl->py[l], z = tl->pz[l];
            uint16_t cx = (uint16_t)clamp_i((int)(x * inv_h), 0, sv_gx - 1);
            uint16_t cy = (uint16_t)clamp_i((int)(y * inv_h), 0, sv_gy - 1);
            uint16_t cz = (uint16_t)clamp_i((int)(z * inv_h), 0, sv_gz - 1);
            uint32_t mk = morton3d_10bit_fast(cx, cy, cz);
            int32_t vid = svg_get_or_insert_voxel(svg, mk, cx, cy, cz);
            if (vid < 0) break;
            svg->nb_pid[n_nb] = (t << 5) | l;
            svg->nb_vid[n_nb] = vid;
            svg->nb_px[n_nb]  = x; svg->nb_py[n_nb] = y; svg->nb_pz[n_nb] = z;
            svg->nb_ox[n_nb]  = x; svg->nb_oy[n_nb] = y; svg->nb_oz[n_nb] = z;
            svg->nb_vx[n_nb]  = tl->vx[l]; svg->nb_vy[n_nb] = tl->vy[l]; svg->nb_vz[n_nb] = tl->vz[l];
            svg->voxels[vid].count++;
            n_nb++;
        }
    }
    svg->n_nb = n_nb;
    f->total_sparse_active_voxels += (uint64_t)svg->n_active;
    f->total_sparse_grid_samples++;
    if (n_nb < 8) return;

    /* Prefix-sum active voxels & scatter narrow-band particle indices */
    int32_t sum = 0;
    for (int32_t v = 0; v < svg->n_active; ++v) {
        svg->voxels[v].start = sum;
        svg->voxels[v].fill  = sum;
        sum += svg->voxels[v].count;
    }
    for (int i = 0; i < n_nb; ++i) {
        int32_t vid = svg->nb_vid[i];
        svg->nb_sorted[svg->voxels[vid].fill++] = i;
    }

    /* 2. Narrow-Band PBF/SPH Constraint Iterations (s_corr + pairwise collision + Akinci cohesion) */
    for (int it = 0; it < iters; ++it) {
        #pragma omp parallel for schedule(static) if(n_nb >= 2048)
        for (int i = 0; i < n_nb; ++i) {
            int32_t vid = svg->nb_vid[i];
            int cx = svg->voxels[vid].cx, cy = svg->voxels[vid].cy, cz = svg->voxels[vid].cz;
            float xi = svg->nb_px[i], yi = svg->nb_py[i], zi = svg->nb_pz[i];
            float rho_i = 0.0f, sum_g2 = 0.0f, gi_x = 0.0f, gi_y = 0.0f, gi_z = 0.0f;

            int z0 = cz > 0 ? cz - 1 : 0, z1 = cz + 1 < sv_gz ? cz + 1 : sv_gz - 1;
            int y0 = cy > 0 ? cy - 1 : 0, y1 = cy + 1 < sv_gy ? cy + 1 : sv_gy - 1;
            int x0 = cx > 0 ? cx - 1 : 0, x1 = cx + 1 < sv_gx ? cx + 1 : sv_gx - 1;

            for (int nz = z0; nz <= z1; ++nz) {
                for (int ny = y0; ny <= y1; ++ny) {
                    for (int nx = x0; nx <= x1; ++nx) {
                        int32_t nv = svg_find_voxel(svg, morton3d_10bit_fast((uint32_t)nx, (uint32_t)ny, (uint32_t)nz));
                        if (nv < 0) continue;
                        int32_t st = svg->voxels[nv].start;
                        int32_t en = st + svg->voxels[nv].count;
                        if (en - st > 24) en = st + 24; /* strict O(1) per-voxel guard */
                        for (int32_t s = st; s < en; ++s) {
                            int j = svg->nb_sorted[s];
                            float dx = xi - svg->nb_px[j], dy = yi - svg->nb_py[j], dz = zi - svg->nb_pz[j];
                            float r2 = dx * dx + dy * dy + dz * dz;
                            if (r2 < h2) {
                                float diff = h2 - r2;
                                rho_i += mass * poly6_c * diff * diff * diff;
                                if (j != i && r2 > 1e-12f) {
                                    float r = sqrtf(r2);
                                    float hr = h - r;
                                    float sc = (mass * inv_rho0) * spiky_c * (hr * hr) / r;
                                    float gx_j = sc * dx, gy_j = sc * dy, gz_j = sc * dz;
                                    sum_g2 += gx_j * gx_j + gy_j * gy_j + gz_j * gz_j;
                                    gi_x += gx_j; gi_y += gy_j; gi_z += gz_j;
                                }
                            }
                        }
                    }
                }
            }
            sum_g2 += gi_x * gi_x + gi_y * gi_y + gi_z * gi_z;
            svg->nb_rho[i] = rho_i;
            float ci = rho_i * inv_rho0 - 1.0f;
            if (ci < 0.0f) ci = 0.0f;
            svg->nb_lam[i] = -ci / (sum_g2 + 120.0f);
        }

        #pragma omp parallel for schedule(static) if(n_nb >= 2048)
        for (int i = 0; i < n_nb; ++i) {
            int32_t vid = svg->nb_vid[i];
            int cx = svg->voxels[vid].cx, cy = svg->voxels[vid].cy, cz = svg->voxels[vid].cz;
            float xi = svg->nb_px[i], yi = svg->nb_py[i], zi = svg->nb_pz[i];
            float li = svg->nb_lam[i];
            float dpx = 0.0f, dpy = 0.0f, dpz = 0.0f;

            int z0 = cz > 0 ? cz - 1 : 0, z1 = cz + 1 < sv_gz ? cz + 1 : sv_gz - 1;
            int y0 = cy > 0 ? cy - 1 : 0, y1 = cy + 1 < sv_gy ? cy + 1 : sv_gy - 1;
            int x0 = cx > 0 ? cx - 1 : 0, x1 = cx + 1 < sv_gx ? cx + 1 : sv_gx - 1;

            for (int nz = z0; nz <= z1; ++nz) {
                for (int ny = y0; ny <= y1; ++ny) {
                    for (int nx = x0; nx <= x1; ++nx) {
                        int32_t nv = svg_find_voxel(svg, morton3d_10bit_fast((uint32_t)nx, (uint32_t)ny, (uint32_t)nz));
                        if (nv < 0) continue;
                        int32_t st = svg->voxels[nv].start;
                        int32_t en = st + svg->voxels[nv].count;
                        if (en - st > 24) en = st + 24;
                        for (int32_t s = st; s < en; ++s) {
                            int j = svg->nb_sorted[s];
                            if (j == i) continue;
                            float dx = xi - svg->nb_px[j], dy = yi - svg->nb_py[j], dz = zi - svg->nb_pz[j];
                            float r2 = dx * dx + dy * dy + dz * dz;
                            if (r2 < h2 && r2 > 1e-12f) {
                                float r = sqrtf(r2);
                                float inv_r = 1.0f / r;
                                float diff = h2 - r2;
                                float w_ij = poly6_c * diff * diff * diff;
                                float wr = w_ij * inv_wdq;
                                float wr2 = wr * wr;
                                float scorr = -scorr_k * (wr2 * wr2);
                                float hr = h - r;
                                float sc = (mass * inv_rho0) * (li + svg->nb_lam[j] + scorr) * spiky_c * (hr * hr) * inv_r;
                                dpx += sc * dx; dpy += sc * dy; dpz += sc * dz;
                                if (r < min_d) {
                                    float push = 0.14f * (min_d - r) * inv_r;
                                    dpx += push * dx; dpy += push * dy; dpz += push * dz;
                                } else if (coh_k > 0.0f) {
                                    float u = (r - min_d) / (h - min_d + 1e-6f);
                                    float pull = -coh_k * 0.035f * f->dx * coh(r,3.14159265f * u) * inv_r;
                                    dpx += pull * dx; dpy += pull * dy; dpz += pull * dz;
                                }
                            }
                        }
                    }
                }
            }
            float dmag2 = dpx * dpx + dpy * dpy + dpz * dpz;
            float max_dp = 0.30f * h;
            if (dmag2 > max_dp * max_dp) {
                float sc = max_dp / sqrtf(dmag2);
                dpx *= sc; dpy *= sc; dpz *= sc;
            }
            svg->nb_dpx[i] = dpx; svg->nb_dpy[i] = dpy; svg->nb_dpz[i] = dpz;
        }

        const float eps_w = 0.012f;
        #pragma omp parallel for schedule(static) if(n_nb >= 1024)
        for (int i = 0; i < n_nb; ++i) {
            float nx = clamp_f(svg->nb_px[i] + svg->nb_dpx[i], eps_w, TANK_W - eps_w);
            float ny = clamp_f(svg->nb_py[i] + svg->nb_dpy[i], eps_w, TANK_H - eps_w);
            float nz = clamp_f(svg->nb_pz[i] + svg->nb_dpz[i], 0.010f, TANK_D - 0.010f);
            for (int oi = 0; oi < f->scen.n_obs; ++oi)
                fluid_resolve_obstacle(&f->scen.obs[oi], &nx, &ny, NULL, NULL, 0.008f);
            svg->nb_px[i] = nx; svg->nb_py[i] = ny; svg->nb_pz[i] = nz;
        }
    }

    /* 3. Narrow-Band XSPH Viscosity + Vorticity Confinement -> write back into FluidTile32 */
    const float inv_dt = 1.0f / dt;
    #pragma omp parallel for schedule(static) if(n_nb >= 2048)
    for (int i = 0; i < n_nb; ++i) {
        int pid = svg->nb_pid[i];
        int t = pid >> 5, l = pid & 31;
        FluidTile32 *tl = &f->tiles[t];
        float dpx = svg->nb_px[i] - svg->nb_ox[i];
        float dpy = svg->nb_py[i] - svg->nb_oy[i];
        float dpz = svg->nb_pz[i] - svg->nb_oz[i];
        tl->px[l] = svg->nb_px[i];
        tl->py[l] = svg->nb_py[i];
        tl->pz[l] = svg->nb_pz[i];
        if (full_domain) {
            tl->vx[l] = dpx * inv_dt;
            tl->vy[l] = dpy * inv_dt;
            tl->vz[l] = dpz * inv_dt;
            tl->rho[l] = svg->nb_rho[i];
        } else {
            /* Coupled surface-tension + cohesion + collision impulse onto APIC velocity */
            tl->vx[l] += clamp_f(0.45f * dpx * inv_dt, -2.5f, 2.5f);
            tl->vy[l] += clamp_f(0.45f * dpy * inv_dt, -2.5f, 2.5f);
            tl->vz[l] += clamp_f(0.45f * dpz * inv_dt, -2.5f, 2.5f);
            if (svg->nb_rho[i] > 150.0f) tl->rho[l] = 0.65f * tl->rho[l] + 0.35f * svg->nb_rho[i];
        }
        /* Micro-scale vorticity confinement & XSPH damping on free surface */
        int32_t vid = svg->nb_vid[i];
        int32_t st = svg->voxels[vid].start, en = st + svg->voxels[vid].count;
        if (en - st > 16) en = st + 16;
        float dvx = 0.0f, dvy = 0.0f, dvz = 0.0f, omz = 0.0f;
        int cnt = 0;
        for (int32_t s = st; s < en; ++s) {
            int j = svg->nb_sorted[s];
            if (j == i) continue;
            float dx = svg->nb_px[i] - svg->nb_px[j];
            float dy = svg->nb_py[i] - svg->nb_py[j];
            dvx += svg->nb_vx[j] - svg->nb_vx[i];
            dvy += svg->nb_vy[j] - svg->nb_vy[i];
            dvz += svg->nb_vz[j] - svg->nb_vz[i];
            omz += (svg->nb_vx[j] - svg->nb_vx[i]) * dy - (svg->nb_vy[j] - svg->nb_vy[i]) * dx;
            cnt++;
        }
        if (cnt > 0) {
            float ic = 1.0f / (float)cnt;
            tl->vx[l] += xsph_c * 0.35f * dvx * ic;
            tl->vy[l] += xsph_c * 0.35f * dvy * ic;
            tl->vz[l] += xsph_c * 0.35f * dvz * ic;
            float micro_v = fabsf(omz * ic * inv_h) * 2.5f;
            if (micro_v > tl->vort[l]) tl->vort[l] = 0.5f * tl->vort[l] + 0.5f * micro_v;
            if (vort_eps > 0.0f && micro_v > 0.05f) {
                float sc = vort_eps * dt * 0.06f * (omz >= 0.0f ? 1.0f : -1.0f);
                tl->vx[l] += sc * (-tl->vy[l]);
                tl->vy[l] += sc * (tl->vx[l]);
            }
        }
    }
}

/* Matrix-Free Staggered MAC APIC/FLIP-PIC Pressure Projection + G2P + N3a Classification */
#include "pressure.h"
static void fluid_apic_flip_project(FluidSim *f, const float g[GENOME_LEN], float dt) {
    ApicGrid *a = &f->apic;
    const int gx = a->gx, gy = a->gy, gz = a->gz;
    const float inv_hx = a->inv_hx, inv_hy = a->inv_hy, inv_hz = a->inv_hz;
    const float hx = a->hx, hy = a->hy, hz = a->hz;
    const float pmass = f->mass;
    const float rest_rho = g[G_REST_DENSITY];
    const float flip_blend = g[G_APIC_FLIP_BLEND];
    const float nb_th = g[G_NARROW_BAND_TH];
    const float q_th = g[G_N3A_QUIESCENCE_TH];
    const float diff_th = g[G_N2_FRAME_DIFF_TH];

    /* 1. Parallel Zero-Contention P2G into per-thread buffers */
    for(int tid=0;tid<a->n_threads;tid++) {
        ApicThreadBuf *tb = &a->tbuf[tid];
        memset(tb->mass, 0, (size_t)a->n_cells * sizeof(float));
        memset(tb->u,    0, (size_t)a->nu * sizeof(float));
        memset(tb->wu,   0, (size_t)a->nu * sizeof(float));
        memset(tb->v,    0, (size_t)a->nv * sizeof(float));
        memset(tb->wv,   0, (size_t)a->nv * sizeof(float));
        memset(tb->w,    0, (size_t)a->nw * sizeof(float));
        memset(tb->ww,   0, (size_t)a->nw * sizeof(float));

        for (int t = tid * f->n_tiles / a->n_threads; t < (tid+1)*f->n_tiles / a->n_threads; ++t) {
            const FluidTile32 *tl = &f->tiles[t];
            for (int l = 0; l < 32; ++l) {
                if (!tl->active[l]) continue;
                float px = tl->px[l], py = tl->py[l], pz = tl->pz[l];
                float vx = tl->vx[l], vy = tl->vy[l], vz = tl->vz[l];
                float c00 = tl->c00[l], c01 = tl->c01[l], c10 = tl->c10[l], c11 = tl->c11[l], c22 = tl->c22[l];

                /* Cell-center mass (trilinear) */
                float fx = px * inv_hx - 0.5f, fy = py * inv_hy - 0.5f, fz = pz * inv_hz - 0.5f;
                int ix = clamp_i((int)floorf(fx), 0, gx - 2);
                int iy = clamp_i((int)floorf(fy), 0, gy - 2);
                int iz = clamp_i((int)floorf(fz), 0, gz - 2);
                float tx = clamp_f(fx - (float)ix, 0.0f, 1.0f);
                float ty = clamp_f(fy - (float)iy, 0.0f, 1.0f);
                float tz = clamp_f(fz - (float)iz, 0.0f, 1.0f);
                float wx0 = 1.0f - tx, wy0 = 1.0f - ty, wz0 = 1.0f - tz;

                int c0 = (iz * gy + iy) * gx + ix;
                int c1 = c0 + gx;
                int c2 = c0 + gy * gx;
                int c3 = c2 + gx;
                tb->mass[c0]     += pmass * wx0 * wy0 * wz0;
                tb->mass[c0 + 1] += pmass * tx  * wy0 * wz0;
                tb->mass[c1]     += pmass * wx0 * ty  * wz0;
                tb->mass[c1 + 1] += pmass * tx  * ty  * wz0;
                tb->mass[c2]     += pmass * wx0 * wy0 * tz;
                tb->mass[c2 + 1] += pmass * tx  * wy0 * tz;
                tb->mass[c3]     += pmass * wx0 * ty  * tz;
                tb->mass[c3 + 1] += pmass * tx  * ty  * tz;

                /* Staggered U face scatter with APIC affine term */
                float ux = px * inv_hx;
                int uix = clamp_i((int)floorf(ux), 0, gx - 1);
                float utx = clamp_f(ux - (float)uix, 0.0f, 1.0f);
                float uwx0 = 1.0f - utx;
                float udx0 = ((float)uix * hx) - px, udx1 = udx0 + hx;
                float udy0 = (((float)iy + 0.5f) * hy) - py, udy1 = udy0 + hy;
                int ustride_y = gx + 1, ustride_z = (gx + 1) * gy;
                int ub0 = iz * ustride_z + iy * ustride_y + uix;
                float vu00 = vx + c00 * udx0 + c01 * udy0, vu10 = vx + c00 * udx1 + c01 * udy0;
                float vu01 = vx + c00 * udx0 + c01 * udy1, vu11 = vx + c00 * udx1 + c01 * udy1;
                float ww00 = uwx0 * wy0 * wz0, ww10 = utx * wy0 * wz0;
                float ww01 = uwx0 * ty  * wz0, ww11 = utx * ty  * wz0;
                tb->u[ub0] += ww00 * vu00; tb->wu[ub0] += ww00;
                tb->u[ub0 + 1] += ww10 * vu10; tb->wu[ub0 + 1] += ww10;
                tb->u[ub0 + ustride_y] += ww01 * vu01; tb->wu[ub0 + ustride_y] += ww01;
                tb->u[ub0 + ustride_y + 1] += ww11 * vu11; tb->wu[ub0 + ustride_y + 1] += ww11;
                int ub1 = ub0 + ustride_z;
                ww00 = uwx0 * wy0 * tz; ww10 = utx * wy0 * tz;
                ww01 = uwx0 * ty  * tz; ww11 = utx * ty  * tz;
                tb->u[ub1] += ww00 * vu00; tb->wu[ub1] += ww00;
                tb->u[ub1 + 1] += ww10 * vu10; tb->wu[ub1 + 1] += ww10;
                tb->u[ub1 + ustride_y] += ww01 * vu01; tb->wu[ub1 + ustride_y] += ww01;
                tb->u[ub1 + ustride_y + 1] += ww11 * vu11; tb->wu[ub1 + ustride_y + 1] += ww11;

                /* Staggered V face scatter with APIC affine term */
                float vyf = py * inv_hy;
                int viy = clamp_i((int)floorf(vyf), 0, gy - 1);
                float vty = clamp_f(vyf - (float)viy, 0.0f, 1.0f);
                float vwy0 = 1.0f - vty;
                float vdx0 = (((float)ix + 0.5f) * hx) - px, vdx1 = vdx0 + hx;
                float vdy0 = ((float)viy * hy) - py, vdy1 = vdy0 + hy;
                int vstride_z = gx * (gy + 1);
                int vb0 = iz * vstride_z + viy * gx + ix;
                float vv00 = vy + c10 * vdx0 + c11 * vdy0, vv10 = vy + c10 * vdx1 + c11 * vdy0;
                float vv01 = vy + c10 * vdx0 + c11 * vdy1, vv11 = vy + c10 * vdx1 + c11 * vdy1;
                ww00 = wx0 * vwy0 * wz0; ww10 = tx * vwy0 * wz0;
                ww01 = wx0 * vty  * wz0; ww11 = tx * vty  * wz0;
                tb->v[vb0] += ww00 * vv00; tb->wv[vb0] += ww00;
                tb->v[vb0 + 1] += ww10 * vv10; tb->wv[vb0 + 1] += ww10;
                tb->v[vb0 + gx] += ww01 * vv01; tb->wv[vb0 + gx] += ww01;
                tb->v[vb0 + gx + 1] += ww11 * vv11; tb->wv[vb0 + gx + 1] += ww11;
                int vb1 = vb0 + vstride_z;
                ww00 = wx0 * vwy0 * tz; ww10 = tx * vwy0 * tz;
                ww01 = wx0 * vty  * tz; ww11 = tx * vty  * tz;
                tb->v[vb1] += ww00 * vv00; tb->wv[vb1] += ww00;
                tb->v[vb1 + 1] += ww10 * vv10; tb->wv[vb1 + 1] += ww10;
                tb->v[vb1 + gx] += ww01 * vv01; tb->wv[vb1 + gx] += ww01;
                tb->v[vb1 + gx + 1] += ww11 * vv11; tb->wv[vb1 + gx + 1] += ww11;

                /* Staggered W face scatter */
                float wzf = pz * inv_hz;
                int wiz = clamp_i((int)floorf(wzf), 0, gz - 1);
                float wtz = clamp_f(wzf - (float)wiz, 0.0f, 1.0f);
                float wwz0 = 1.0f - wtz;
                float wdz0 = ((float)wiz * hz) - pz, wdz1 = wdz0 + hz;
                float vw0 = vz + c22 * wdz0, vw1 = vz + c22 * wdz1;
                int wstride_z = gx * gy;
                int wb0 = wiz * wstride_z + iy * gx + ix;
                int wb1 = wb0 + wstride_z;
                tb->w[wb0] += wx0 * wy0 * wwz0 * vw0; tb->ww[wb0] += wx0 * wy0 * wwz0;
                tb->w[wb0 + 1] += tx * wy0 * wwz0 * vw0; tb->ww[wb0 + 1] += tx * wy0 * wwz0;
                tb->w[wb1] += wx0 * wy0 * wtz * vw1; tb->ww[wb1] += wx0 * wy0 * wtz;
                tb->w[wb1 + 1] += tx * wy0 * wtz * vw1; tb->ww[wb1 + 1] += tx * wy0 * wtz;
            }
        }
    }

    /* Reduce per-thread P2G buffers into master grid */
    for (int i = 0; i < a->n_cells; ++i) {
        float s = 0.0f;
        for (int t = 0; t < a->n_threads; ++t) s += a->tbuf[t].mass[i];
        a->mass[i] = s;
    }
    for (int i = 0; i < a->nu; ++i) {
        float su = 0.0f, sw = 0.0f;
        for (int t = 0; t < a->n_threads; ++t) { su += a->tbuf[t].u[i]; sw += a->tbuf[t].wu[i]; }
        a->u[i] = (sw > 1e-8f) ? (su / sw) : 0.0f;
        a->u_prev[i] = a->u[i];
    }
    for (int i = 0; i < a->nv; ++i) {
        float sv = 0.0f, sw = 0.0f;
        for (int t = 0; t < a->n_threads; ++t) { sv += a->tbuf[t].v[i]; sw += a->tbuf[t].wv[i]; }
        a->v[i] = (sw > 1e-8f) ? (sv / sw) : 0.0f;
        a->v_prev[i] = a->v[i];
    }
    for (int i = 0; i < a->nw; ++i) {
        float swv = 0.0f, sw = 0.0f;
        for (int t = 0; t < a->n_threads; ++t) { swv += a->tbuf[t].w[i]; sw += a->tbuf[t].ww[i]; }
        a->w[i] = (sw > 1e-8f) ? (swv / sw) : 0.0f;
        a->w_prev[i] = a->w[i];
    }

    // Canonical input coordinates for the pressure lift. FLIP already
    // owns the paired velocity bank used by the inverse.
    const float inv_cell_vol = 1.0f / a->cell_vol;
    memset(a->p,0,a->n_cells*4);
    memset(a->div_rhs,0,a->n_cells*4);
    transfer_dt=dt;
    pressure_lift(a,rest_rho,dt,0);

    /* 6. Compute grid vorticity & mark free-surface / obstacle-impact narrow-band cells */
    const float nb_vort_gate = 1.0f + nb_th * 12.0f;
    for (int k = 0; k < gz; ++k) {
        for (int j = 0; j < gy; ++j) {
            for (int i = 0; i < gx; ++i) {
                int cid = (k * gy + j) * gx + i;
                if (a->cell_type[cid] != 1u) { a->vort_cell[cid] = 0.0f; a->nb_cell[cid] = 0u; continue; }
                int jm = j > 0 ? j - 1 : 0, jp = j + 1 < gy ? j + 1 : gy - 1;
                int im = i > 0 ? i - 1 : 0, ip = i + 1 < gx ? i + 1 : gx - 1;
                float u_top = 0.5f * (a->u[(k*gy+jp)*(gx+1)+i] + a->u[(k*gy+jp)*(gx+1)+i+1]);
                float u_bot = 0.5f * (a->u[(k*gy+jm)*(gx+1)+i] + a->u[(k*gy+jm)*(gx+1)+i+1]);
                float v_rgt = 0.5f * (a->v[(k*(gy+1)+j)*gx+ip] + a->v[(k*(gy+1)+j+1)*gx+ip]);
                float v_lft = 0.5f * (a->v[(k*(gy+1)+j)*gx+im] + a->v[(k*(gy+1)+j+1)*gx+im]);
                float omz = (v_rgt - v_lft) * (0.5f * inv_hx) - (u_top - u_bot) * (0.5f * inv_hy);
                float vm = fabsf(omz);
                a->vort_cell[cid] = vm;
                int near_air_or_obs = 0;
                if (i > 0 && a->cell_type[cid - 1] != 1u) near_air_or_obs = 1;
                if (i + 1 < gx && a->cell_type[cid + 1] != 1u) near_air_or_obs = 1;
                if (j > 0 && a->cell_type[cid - gx] != 1u) near_air_or_obs = 1;
                if (j + 1 < gy && a->cell_type[cid + gx] != 1u) near_air_or_obs = 1;
                a->nb_cell[cid] = (near_air_or_obs || vm >= nb_vort_gate) ? 1u : 0u;
            }
        }
    }

    /* 7. Parallel G2P (APIC/FLIP-PIC transfer + N3a 0-byte activity/regime trit classification) */
    uint64_t q_cnt = 0, l_cnt = 0, nb_cnt = 0;
    const float q_th2 = q_th * q_th;
    const float diff_v_th = diff_th / (dt + 1e-5f);
    const int n3a_on = f->enable_n3a_quiescence;

    #pragma omp parallel for schedule(static) reduction(+:q_cnt,l_cnt,nb_cnt) if(f->n_tiles >= 128)
    for (int t = 0; t < f->n_tiles; ++t) {
        FluidTile32 *tl = &f->tiles[t];
        float max_spd2 = 0.0f;
        float max_dv = 0.0f;
        int has_nb = 0;
        int any_act = 0;

        for (int l = 0; l < 32; ++l) {
            if (!tl->active[l]) { tl->band[l] = 0u; continue; }
            any_act = 1;
            float px = tl->px[l], py = tl->py[l], pz = tl->pz[l];

            /* Interpolate U */
            float ux = px * inv_hx;
            float fy = py * inv_hy - 0.5f, fz = pz * inv_hz - 0.5f;
            int uix = clamp_i((int)floorf(ux), 0, gx - 1);
            int iy  = clamp_i((int)floorf(fy), 0, gy - 2);
            int iz  = clamp_i((int)floorf(fz), 0, gz - 2);
            float utx = clamp_f(ux - (float)uix, 0.0f, 1.0f);
            float ty  = clamp_f(fy - (float)iy, 0.0f, 1.0f);
            float tz  = clamp_f(fz - (float)iz, 0.0f, 1.0f);
            float uwx0 = 1.0f - utx, wy0 = 1.0f - ty, wz0 = 1.0f - tz;
            int usy = gx + 1, usz = (gx + 1) * gy;
            int ub0 = iz * usz + iy * usy + uix, ub1 = ub0 + usz;
            float u_pic =
                (uwx0*wy0*wz0)*a->u[ub0] + (utx*wy0*wz0)*a->u[ub0+1] +
                (uwx0*ty *wz0)*a->u[ub0+usy] + (utx*ty *wz0)*a->u[ub0+usy+1] +
                (uwx0*wy0*tz )*a->u[ub1] + (utx*wy0*tz )*a->u[ub1+1] +
                (uwx0*ty *tz )*a->u[ub1+usy] + (utx*ty *tz )*a->u[ub1+usy+1];
            float u_old =
                (uwx0*wy0*wz0)*a->u_prev[ub0] + (utx*wy0*wz0)*a->u_prev[ub0+1] +
                (uwx0*ty *wz0)*a->u_prev[ub0+usy] + (utx*ty *wz0)*a->u_prev[ub0+usy+1] +
                (uwx0*wy0*tz )*a->u_prev[ub1] + (utx*wy0*tz )*a->u_prev[ub1+1] +
                (uwx0*ty *tz )*a->u_prev[ub1+usy] + (utx*ty *tz )*a->u_prev[ub1+usy+1];
            /* APIC affine velocity gradient rows for u */
            float du_dx = ((a->u[ub0+1] - a->u[ub0]) * wy0 + (a->u[ub0+usy+1] - a->u[ub0+usy]) * ty) * inv_hx;
            float du_dy = ((a->u[ub0+usy] - a->u[ub0]) * uwx0 + (a->u[ub0+usy+1] - a->u[ub0+1]) * utx) * inv_hy;

            /* Interpolate V */
            float fx = px * inv_hx - 0.5f;
            float vyf = py * inv_hy;
            int ix  = clamp_i((int)floorf(fx), 0, gx - 2);
            int viy = clamp_i((int)floorf(vyf), 0, gy - 1);
            float tx  = clamp_f(fx - (float)ix, 0.0f, 1.0f);
            float vty = clamp_f(vyf - (float)viy, 0.0f, 1.0f);
            float wx0 = 1.0f - tx, vwy0 = 1.0f - vty;
            int vsz = gx * (gy + 1);
            int vb0 = iz * vsz + viy * gx + ix, vb1 = vb0 + vsz;
            float v_pic =
                (wx0*vwy0*wz0)*a->v[vb0] + (tx*vwy0*wz0)*a->v[vb0+1] +
                (wx0*vty *wz0)*a->v[vb0+gx] + (tx*vty *wz0)*a->v[vb0+gx+1] +
                (wx0*vwy0*tz )*a->v[vb1] + (tx*vwy0*tz )*a->v[vb1+1] +
                (wx0*vty *tz )*a->v[vb1+gx] + (tx*vty *tz )*a->v[vb1+gx+1];
            float v_old =
                (wx0*vwy0*wz0)*a->v_prev[vb0] + (tx*vwy0*wz0)*a->v_prev[vb0+1] +
                (wx0*vty *wz0)*a->v_prev[vb0+gx] + (tx*vty *wz0)*a->v_prev[vb0+gx+1] +
                (wx0*vwy0*tz )*a->v_prev[vb1] + (tx*vwy0*tz )*a->v_prev[vb1+1] +
                (wx0*vty *tz )*a->v_prev[vb1+gx] + (tx*vty *tz )*a->v_prev[vb1+gx+1];
            float dv_dx = ((a->v[vb0+1] - a->v[vb0]) * vwy0 + (a->v[vb0+gx+1] - a->v[vb0+gx]) * vty) * inv_hx;
            float dv_dy = ((a->v[vb0+gx] - a->v[vb0]) * wx0 + (a->v[vb0+gx+1] - a->v[vb0+1]) * tx) * inv_hy;

            /* Interpolate W */
            float wzf = pz * inv_hz;
            int wiz = clamp_i((int)floorf(wzf), 0, gz - 1);
            float wtz = clamp_f(wzf - (float)wiz, 0.0f, 1.0f);
            float wwz0 = 1.0f - wtz;
            int wsz = gx * gy;
            int wb0 = wiz * wsz + iy * gx + ix, wb1 = wb0 + wsz;
            float w_pic = (wx0*wy0*wwz0)*a->w[wb0] + (tx*wy0*wwz0)*a->w[wb0+1] +
                          (wx0*wy0*wtz )*a->w[wb1] + (tx*wy0*wtz )*a->w[wb1+1];
            float w_old = (wx0*wy0*wwz0)*a->w_prev[wb0] + (tx*wy0*wwz0)*a->w_prev[wb0+1] +
                          (wx0*wy0*wtz )*a->w_prev[wb1] + (tx*wy0*wtz )*a->w_prev[wb1+1];
            float dw_dz = (a->w[wb1] - a->w[wb0]) * inv_hz;

            float ovx = tl->vx[l], ovy = tl->vy[l], ovz = tl->vz[l];
            float nvx = clamp_f(flip_blend * (ovx + (u_pic - u_old)) + (1.0f - flip_blend) * u_pic, -12.0f, 12.0f);
            float nvy = clamp_f(flip_blend * (ovy + (v_pic - v_old)) + (1.0f - flip_blend) * v_pic, -12.0f, 12.0f);
            float nvz = clamp_f(flip_blend * (ovz + (w_pic - w_old)) + (1.0f - flip_blend) * w_pic, -12.0f, 12.0f);
            tl->vx[l] = nvx; tl->vy[l] = nvy; tl->vz[l] = nvz;
            tl->c00[l] = clamp_f(du_dx, -22.0f, 22.0f);
            tl->c01[l] = clamp_f(du_dy, -22.0f, 22.0f);
            tl->c10[l] = clamp_f(dv_dx, -22.0f, 22.0f);
            tl->c11[l] = clamp_f(dv_dy, -22.0f, 22.0f);
            tl->c22[l] = clamp_f(dw_dz, -22.0f, 22.0f);

            int cx = clamp_i((int)(px * inv_hx), 0, gx - 1);
            int cy = clamp_i((int)(py * inv_hy), 0, gy - 1);
            int cz = clamp_i((int)(pz * inv_hz), 0, gz - 1);
            int cid = (cz * gy + cy) * gx + cx;
            float rho_c = clamp_f(a->mass[cid] * inv_cell_vol, 120.0f, 1450.0f);
            tl->rho[l]  = 0.35f * tl->rho[l] + 0.65f * rho_c;
            tl->vort[l] = a->vort_cell[cid];
            tl->band[l] = a->nb_cell[cid];
            if (a->nb_cell[cid]) has_nb = 1;

            float s2 = nvx * nvx + nvy * nvy + nvz * nvz;
            if (s2 > max_spd2) max_spd2 = s2;
            float dv = fabsf(nvx - ovx) + fabsf(nvy - ovy) + fabsf(nvz - ovz);
            if (dv > max_dv) max_dv = dv;
        }

        if (!any_act) {
            tl->n3a_trit = 0u;
            tl->dirty_flag = 0u;
            q_cnt++;
        } else if (!n3a_on) {
            /* Ablation: without N3a quiescence, every active tile is marked active/dirty */
            tl->n3a_trit = 2u;
            tl->dirty_flag = 1u;
            nb_cnt++;
        } else if (has_nb) {
            tl->n3a_trit = 2u;
            tl->dirty_flag = 1u;
            nb_cnt++;
        } else if (max_spd2 < q_th2 && max_dv < diff_v_th) {
            tl->n3a_trit = 0u;
            tl->dirty_flag = 0u;
            q_cnt++;
        } else {
            tl->n3a_trit = 1u;
            tl->dirty_flag = (max_spd2 > diff_th * diff_th * 16.0f || max_dv > diff_v_th) ? 1u : 0u;
            l_cnt++;
        }
    }
    f->total_n3a_quiescent_tiles  += q_cnt;
    f->total_n3a_laminar_tiles    += l_cnt;
    f->total_n3a_narrowband_tiles += nb_cnt;
}

/* Execute one multi-scale N3b reversible symplectic + APIC/FLIP + Narrow-Band PBF substep */
#ifndef SOFTSPACE_OBSTACLE_SWEEP_H
#define SOFTSPACE_OBSTACLE_SWEEP_H

/* The generated adapter includes this after FluidSim is defined. */
#define SWEEP_WALL 0.012f
#define SWEEP_PAD 0.008f
#define SWEEP_SPEED 1.8f
#define SWEEP_MAX_LEGS 4096
#define SWEEP_SLOP 0.000002f

typedef struct {
    float ax, ay, bx, by, r;
} SweepCapsule;

typedef struct {
    float min_x, max_x, min_y, max_y;
    float cx, cy, vx, vy, dx, dy;
} SweepOutflow;

typedef struct {
    SweepCapsule shape;
    float dx, dy, fraction;
    SweepOutflow flow;
} SweepMove;

typedef struct {
    float dt;
    int count;
    SweepMove moves[MAX_OBSTACLES];
} SweepLeg;

typedef struct {
    int count;
    SweepLeg legs[SWEEP_MAX_LEGS];
} ObstacleSweep;

static SweepCapsule sweep_capsule(const FluidObstacle *o) {
    return (SweepCapsule){o->cx, o->cy, o->kind ? o->x1 : o->cx,
                         o->kind ? o->y1 : o->cy, o->r};
}

/* Entry of a point moving by (dx, dy) into a stationary capsule. In the
 * moving body's frame, this includes the opposite translation of the body.
 * Test the strip and the circular ends after rejecting the swept AABB. */
static inline float sweep_contact(SweepCapsule c, float x, float y, float dx, float dy,
                                  float *nx, float *ny) {
    if (fmaxf(x, x + dx) < fminf(c.ax, c.bx) - c.r ||
        fminf(x, x + dx) > fmaxf(c.ax, c.bx) + c.r ||
        fmaxf(y, y + dy) < fminf(c.ay, c.by) - c.r ||
        fminf(y, y + dy) > fmaxf(c.ay, c.by) + c.r)
        return INFINITY;

    float speed2 = dx * dx + dy * dy;
    if (speed2 <= SWEEP_SLOP * SWEEP_SLOP) return INFINITY;
    float sx = c.bx - c.ax, sy = c.by - c.ay;
    float len2 = sx * sx + sy * sy;
    float q = len2 > 0.0f ? clamp_f(((x - c.ax) * sx + (y - c.ay) * sy) / len2, 0.0f, 1.0f) : 0.0f;
    float ox = x - c.ax - q * sx, oy = y - c.ay - q * sy;
    float dist2 = ox * ox + oy * oy;
    if (dist2 < c.r * c.r) {
        if (ox * dx + oy * dy > 0.0f) return INFINITY;
        if (dist2 <= SWEEP_SLOP * SWEEP_SLOP) {
            ox = -dx; oy = -dy; dist2 = speed2;
        }
        float inv = 1.0f / sqrtf(dist2);
        *nx = ox * inv; *ny = oy * inv;
        return 0.0f;
    }

    float best = INFINITY;
    if (len2 > 0.0f) {
        float len = sqrtf(len2);
        float ux = sx / len, uy = sy / len;
        float h = (y - c.ay) * ux - (x - c.ax) * uy;
        float dh = dy * ux - dx * uy;
        if (dh != 0.0f) {
            float side = dh < 0.0f ? 1.0f : -1.0f;
            float t = (side * c.r - h) / dh;
            float along = (x - c.ax + dx * t) * ux + (y - c.ay + dy * t) * uy;
            if (t >= 0.0f && t <= 1.0f && along >= 0.0f && along <= len) {
                best = t;
                *nx = -uy * side; *ny = ux * side;
            }
        }
    }

    for (int end = 0; end < (len2 > 0.0f ? 2 : 1); ++end) {
        float ex = x - (end ? c.bx : c.ax), ey = y - (end ? c.by : c.ay);
        float toward = ex * dx + ey * dy;
        float gap = ex * ex + ey * ey - c.r * c.r;
        float disc = toward * toward - speed2 * gap;
        if (toward >= 0.0f || disc <= 0.0f || gap < 0.0f) continue;
        float t = gap / (-toward + sqrtf(disc));
        if (t < best && t <= 1.0f) {
            best = t;
            *nx = (ex + dx * t) / c.r;
            *ny = (ey + dy * t) / c.r;
        }
    }
    return best;
}

/* A coalesced chord can cut a corner through another body. Limit its
 * interaction with water to first body contact. The final pose is unchanged. */
static float sweep_body_contact(SweepCapsule a, SweepCapsule b, float dx, float dy) {
    float radius = a.r + b.r;
    a.r = b.r = radius;
    float nx, ny;
    float t = sweep_contact(b, a.ax, a.ay, dx, dy, &nx, &ny);
    t = fminf(t, sweep_contact(b, a.bx, a.by, dx, dy, &nx, &ny));
    t = fminf(t, sweep_contact(a, b.ax, b.ay, -dx, -dy, &nx, &ny));
    return fminf(t, sweep_contact(a, b.bx, b.by, -dx, -dy, &nx, &ny));
}

/* The grid has no open pressure face once a round end seals a corner.
 * Estimate the outgoing speed from swept area / remaining throat width,
 * bounded by the same impulse budget as direct contact. Compute the local
 * strip once per move. An already sealed gap has no outgoing flow. */
static void sweep_outflow(SweepMove *m, float dt) {
    if (m->fraction < 1.0f) return; /* No outflow through another body. */
    const float pad = SWEEP_WALL, r = m->shape.r;
    float dx = m->dx, dy = m->dy;
    int sideways = fabsf(dx) > fabsf(dy);
    float travel = fabsf(sideways ? dx : dy);
    if (travel <= SWEEP_SLOP) return;
    for (int end = 0; end < 2; ++end) {
        float cx = (end ? m->shape.bx : m->shape.ax) + dx, cy = (end ? m->shape.by : m->shape.ay) + dy;
        float offset = sideways ? (dx > 0.0f ? TANK_W - cx : cx) : (dy > 0.0f ? TANK_H - cy : cy);
        float height = sideways ? cy : cx, extent = sideways ? TANK_H : TANK_W;
        float gap = offset - r - pad;
        if (gap > r || gap + travel <= 0.0f || fminf(height, extent - height) > r + pad) continue;
        float flow = copysignf(fminf(SWEEP_SPEED, travel * r / (fmaxf(pad, gap) * dt)), extent * 0.5f - height);
        /* A coalesced move can engulf the entire gap in one frame. Only
         * its excess travel can displace an engulfed point, and at most
         * the projection of the radius on the corner bisector. */
        float excess = fmaxf(0.0f, travel - SWEEP_SPEED * dt);
        float spill = copysignf(fminf(r * sqrtf(0.5f), excess), flow);
        m->flow = (SweepOutflow) {
            .cx = cx, .cy = cy,
            .min_x = sideways ? (dx > 0.0f ? cx : 0.0f) : cx - r - pad,
            .max_x = sideways ? (dx > 0.0f ? TANK_W : cx) : cx + r + pad,
            .min_y = sideways ? cy - r - pad : (dy > 0.0f ? cy : 0.0f),
            .max_y = sideways ? cy + r + pad : (dy > 0.0f ? TANK_H : cy),
            .vx = sideways ? 0.0f : flow, .vy = sideways ? flow : 0.0f,
            .dx = sideways ? 0.0f : spill, .dy = sideways ? spill : 0.0f
        };
        return;
    }
}

static void sweep_add_leg(ObstacleSweep *path, const FluidObstacle *from,
                          const FluidObstacle *to, int count, float dt) {
    SweepLeg *leg = &path->legs[path->count++];
    leg->dt = dt;
    for (int i = 0; i < count; ++i) {
        SweepMove move = {.shape = sweep_capsule(&from[i]), .dx = to[i].cx - from[i].cx,
                          .dy = to[i].cy - from[i].cy, .fraction = 1.0f};
        if (fabsf(move.dx) <= SWEEP_SLOP && fabsf(move.dy) <= SWEEP_SLOP) continue;

        for (int j = 0; j < count; ++j) {
            if (j == i) continue;
            float dx = move.dx - (to[j].cx - from[j].cx);
            float dy = move.dy - (to[j].cy - from[j].cy);
            move.fraction = fminf(move.fraction, sweep_body_contact(move.shape, sweep_capsule(&from[j]), dx, dy));
        }
        if (move.fraction <= 0.0f) continue;
        move.shape.r += SWEEP_PAD;
        sweep_outflow(&move, dt);
        leg->moves[leg->count++] = move;
    }
}

static inline void sweep_limit_walls(float *x, float *y, float *vx, float *vy, float pad) {
    if (*x < pad) { *x = pad; *vx = fmaxf(*vx, 0.0f); }
    if (*x > TANK_W - pad) { *x = TANK_W - pad; *vx = fminf(*vx, 0.0f); }
    if (*y < pad) { *y = pad; *vy = fmaxf(*vy, 0.0f); }
    if (*y > TANK_H - pad) { *y = TANK_H - pad; *vy = fminf(*vy, 0.0f); }
}

typedef struct {
    float x, y;
} ContactPoint;

typedef struct {
    ContactPoint a, b;
    float r; /* A circle when positive, a segment otherwise. */
} ContactBoundary;

typedef struct {
    const FluidScenario *scene;
    float wall_pad, solid_pad, dist2;
    ContactPoint origin, nearest;
} ContactProjection;

static inline float contact_distance2(ContactPoint a, ContactPoint b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

static inline int contact_clear(const FluidScenario *scene, ContactPoint p, float pad) {
    for (int i = 0; i < scene->n_obs; ++i) {
        SweepCapsule c = sweep_capsule(&scene->obs[i]);
        float r = fmaxf(0.0f, c.r + pad - SWEEP_SLOP);
        float dx = c.bx - c.ax, dy = c.by - c.ay;
        float len2 = dx * dx + dy * dy;
        float t = len2 > 0.0f ? clamp_f(((p.x - c.ax) * dx + (p.y - c.ay) * dy) / len2, 0.0f, 1.0f) : 0.0f;
        ContactPoint center = {c.ax + t * dx, c.ay + t * dy};
        if (contact_distance2(p, center) < r * r) return 0;
    }
    return 1;
}

static void contact_consider(ContactProjection *p, ContactPoint at) {
    float lo = p->wall_pad, xhi = TANK_W - lo, yhi = TANK_H - lo;
    if (at.x < lo - SWEEP_SLOP || at.x > xhi + SWEEP_SLOP ||
        at.y < lo - SWEEP_SLOP || at.y > yhi + SWEEP_SLOP) return;
    at.x = clamp_f(at.x, lo, xhi);
    at.y = clamp_f(at.y, lo, yhi);
    float d2 = contact_distance2(at, p->origin);
    if (d2 >= p->dist2 || !contact_clear(p->scene, at, p->solid_pad)) return;
    p->dist2 = d2;
    p->nearest = at;
}

static ContactPoint contact_closest(ContactBoundary boundary, ContactPoint p) {
    float dx = p.x - boundary.a.x, dy = p.y - boundary.a.y;
    if (boundary.r > 0.0f) {
        float len = sqrtf(dx * dx + dy * dy);
        float scale = len > 0.0f ? boundary.r / len : 0.0f;
        return (ContactPoint){boundary.a.x + (len > 0.0f ? dx * scale : boundary.r),
                              boundary.a.y + dy * scale};
    }
    float sx = boundary.b.x - boundary.a.x, sy = boundary.b.y - boundary.a.y;
    float t = clamp_f((dx * sx + dy * sy) / (sx * sx + sy * sy), 0.0f, 1.0f);
    return (ContactPoint){boundary.a.x + t * sx, boundary.a.y + t * sy};
}

static void contact_segment_circle(ContactProjection *p, ContactBoundary segment, ContactBoundary circle) {
    float sx = segment.b.x - segment.a.x, sy = segment.b.y - segment.a.y;
    float dx = circle.a.x - segment.a.x, dy = circle.a.y - segment.a.y;
    float len2 = sx * sx + sy * sy;
    float center = (dx * sx + dy * sy) / len2;
    float px = dx - center * sx, py = dy - center * sy;
    float h2 = circle.r * circle.r - px * px - py * py;
    if (h2 < 0.0f) return;
    float h = sqrtf(h2 / len2);
    for (int side = -1; side <= 1; side += 2) {
        float t = center + (float)side * h;
        if (t >= 0.0f && t <= 1.0f)
            contact_consider(p, (ContactPoint){segment.a.x + t * sx, segment.a.y + t * sy});
    }
}

static void contact_intersections(ContactProjection *p, ContactBoundary a, ContactBoundary b) {
    if (a.r > 0.0f && b.r == 0.0f) { contact_segment_circle(p, b, a); return; }
    if (b.r > 0.0f && a.r == 0.0f) { contact_segment_circle(p, a, b); return; }

    float dx = b.a.x - a.a.x, dy = b.a.y - a.a.y;
    if (a.r > 0.0f) {
        float len2 = dx * dx + dy * dy;
        float sum = a.r + b.r, diff = a.r - b.r;
        if (len2 <= 0.0f || len2 > sum * sum || len2 < diff * diff) return;
        float t = 0.5f * (len2 + a.r * a.r - b.r * b.r) / len2;
        float h = sqrtf(fmaxf(0.0f, a.r * a.r / len2 - t * t));
        ContactPoint middle = {a.a.x + t * dx, a.a.y + t * dy};
        contact_consider(p, (ContactPoint){middle.x - h * dy, middle.y + h * dx});
        contact_consider(p, (ContactPoint){middle.x + h * dy, middle.y - h * dx});
        return;
    }

    float ax = a.b.x - a.a.x, ay = a.b.y - a.a.y;
    float bx = b.b.x - b.a.x, by = b.b.y - b.a.y;
    float det = ax * by - ay * bx;
    if (det == 0.0f) return;
    float t = (dx * by - dy * bx) / det;
    float u = (dx * ay - dy * ax) / det;
    if (t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f)
        contact_consider(p, (ContactPoint){a.a.x + t * ax, a.a.y + t * ay});
}

/* A closest legal position is a projection onto one boundary or a meeting
 * point of boundaries. Keep the four walls and every capsule side/end in
 * the same search so a correction cannot send water into a second solid. */
static ContactProjection contact_project(const FluidScenario *scene, ContactPoint from,
                                         float wall_pad, float solid_pad) {
    ContactProjection p = {.scene = scene, .wall_pad = wall_pad, .solid_pad = solid_pad,
                           .dist2 = INFINITY, .origin = from};
    contact_consider(&p, from);
    if (p.dist2 == 0.0f) return p;

    ContactBoundary bounds[4 + 4 * MAX_OBSTACLES];
    float min_dist2[4 + 4 * MAX_OBSTACLES];
    float xhi = TANK_W - wall_pad, yhi = TANK_H - wall_pad;
    const ContactPoint corners[4] = {{wall_pad, wall_pad}, {xhi, wall_pad}, {xhi, yhi}, {wall_pad, yhi}};
    int count = 4;
    for (int i = 0; i < 4; ++i)
        bounds[i] = (ContactBoundary){.a = corners[i], .b = corners[(i + 1) % 4]};
    for (int i = 0; i < scene->n_obs; ++i) {
        SweepCapsule c = sweep_capsule(&scene->obs[i]);
        float r = c.r + solid_pad;
        float dx = c.bx - c.ax, dy = c.by - c.ay;
        float len = sqrtf(dx * dx + dy * dy);
        bounds[count++] = (ContactBoundary){.a = {c.ax, c.ay}, .r = r};
        if (len <= SWEEP_SLOP) continue;
        bounds[count++] = (ContactBoundary){.a = {c.bx, c.by}, .r = r};
        float nx = -dy * r / len, ny = dx * r / len;
        bounds[count++] = (ContactBoundary){.a = {c.ax + nx, c.ay + ny}, .b = {c.bx + nx, c.by + ny}};
        bounds[count++] = (ContactBoundary){.a = {c.ax - nx, c.ay - ny}, .b = {c.bx - nx, c.by - ny}};
    }
    for (int i = 0; i < count; ++i) {
        ContactPoint closest = contact_closest(bounds[i], from);
        min_dist2[i] = contact_distance2(closest, from);
        contact_consider(&p, closest);
    }
    for (int i = 0; i < count; ++i) {
        if (min_dist2[i] > p.dist2) continue;
        for (int j = i + 1; j < count; ++j)
            if (min_dist2[j] <= p.dist2) contact_intersections(&p, bounds[i], bounds[j]);
    }
    return p;
}

static inline void sweep_resolve_contacts(const FluidScenario *scene, float *x, float *y,
                                          float *vx, float *vy, float wall_pad) {
    ContactPoint from = {*x, *y};
    int projected = 0;
    for (int i = 0; i < scene->n_obs; ++i) {
        float px = *x, py = *y;
        fluid_resolve_obstacle(&scene->obs[i], x, y, vx, vy, SWEEP_PAD);
        projected |= *x != px || *y != py;
    }
    if (!projected) return;

    int outside = *x < wall_pad || *x > TANK_W - wall_pad || *y < wall_pad || *y > TANK_H - wall_pad;
    if (!outside && (scene->n_obs < 2 || contact_clear(scene, (ContactPoint){*x, *y}, SWEEP_PAD))) return;

    sweep_limit_walls(x, y, vx, vy, wall_pad);
    /* The wall can consume the numerical skin. A point still outside
     * the solid may slide there instead of collapsing onto one vertex. */
    if (contact_clear(scene, (ContactPoint){*x, *y}, 0.0f)) return;

    ContactProjection p = contact_project(scene, from, wall_pad, SWEEP_PAD);
    /* If numerical padding closes a gap, retain the underlying solid
     * boundary as the constraint. Position correction adds no velocity. */
    if (!isfinite(p.dist2)) p = contact_project(scene, from, wall_pad, 0.0f);
    if (!isfinite(p.dist2)) return;
    *x = p.nearest.x; *y = p.nearest.y;
    if ((*x <= wall_pad && *vx < 0.0f) || (*x >= TANK_W - wall_pad && *vx > 0.0f)) *vx = 0.0f;
    if ((*y <= wall_pad && *vy < 0.0f) || (*y >= TANK_H - wall_pad && *vy > 0.0f)) *vy = 0.0f;
}

static void sweep_particles(FluidSim *f, const ObstacleSweep *path) {
    #pragma omp parallel for schedule(static) if(f->n_tiles >= 128)
    for (int t = 0; t < f->n_tiles; ++t) {
        FluidTile32 *tile = &f->tiles[t];
        for (int l = 0; l < 32; ++l) {
            if (!tile->active[l]) continue;
            float x = tile->px[l], y = tile->py[l];
            /* Forecast the contact points. The upstream solver still owns
             * ordinary particle drift. Only the contact pushes update x/y. */
            float predicted_x = x, predicted_y = y;
            float vx = tile->vx[l], vy = tile->vy[l];
            float speed2 = vx * vx + vy * vy;
            int touched = 0;
            for (int i = 0; i < path->count; ++i) {
                const SweepLeg *leg = &path->legs[i];
                float drift_x = vx * leg->dt, drift_y = vy * leg->dt;
                for (int j = 0; j < leg->count; ++j) {
                    const SweepMove *m = &leg->moves[j];
                    const SweepOutflow *flow = &m->flow;
                    if ((flow->vx || flow->vy) && predicted_x >= flow->min_x && predicted_x <= flow->max_x &&
                        predicted_y >= flow->min_y && predicted_y <= flow->max_y) {
                        vx += flow->vx; vy += flow->vy;
                        /* This impulse acts from the start of the leg.
                         * Carry its drift into the next forecast only. */
                        drift_x += flow->vx * leg->dt;
                        drift_y += flow->vy * leg->dt;
                        float dx = predicted_x - flow->cx, dy = predicted_y - flow->cy;
                        if (dx * dx + dy * dy < m->shape.r * m->shape.r &&
                            dx * flow->vx + dy * flow->vy < 0.0f) {
                            /* At the flank the point only grazes the moving end.
                             * Fade the extra spill there with the normal's forward
                             * component. Keep full spill up to the corner diagonal. */
                            float front = flow->vx ? fabsf(dy) : fabsf(dx);
                            float outward = flow->vx ? fabsf(dx) : fabsf(dy);
                            float distance = fmaxf(SWEEP_SLOP, hypotf(front, outward));
                            float amount = fminf(1.0f, sqrtf(2.0f) * front / distance);
                            x += amount * flow->dx; y += amount * flow->dy;
                            predicted_x += amount * flow->dx;
                            predicted_y += amount * flow->dy;
                        }
                        touched = 1;
                    }
                    float nx = 0.0f, ny = 0.0f;
                    float t = sweep_contact(m->shape, predicted_x, predicted_y,
                                            (vx * leg->dt - m->dx) * m->fraction,
                                            (vy * leg->dt - m->dy) * m->fraction, &nx, &ny);
                    if (t > 1.0f) continue;
                    float surface = (m->dx * nx + m->dy * ny) / leg->dt;
                    if (surface <= 0.0f) continue;
                    float closing = fminf(surface, SWEEP_SPEED) - (vx * nx + vy * ny);
                    if (closing <= 0.0f) continue;
                    vx += closing * nx;
                    vy += closing * ny;
                    float push = fminf(closing, SWEEP_SPEED) * leg->dt * m->fraction * (1.0f - t);
                    x += push * nx;
                    y += push * ny;
                    predicted_x += push * nx;
                    predicted_y += push * ny;
                    touched = 1;
                }
                if (i + 1 < path->count) {
                    predicted_x = clamp_f(predicted_x + drift_x, SWEEP_WALL, TANK_W - SWEEP_WALL);
                    predicted_y = clamp_f(predicted_y + drift_y, SWEEP_WALL, TANK_H - SWEEP_WALL);
                }
            }
            if (!touched) continue;
            /* Bound work across the entire path without changing the depth component. */
            float after2 = vx * vx + vy * vy;
            float cap2 = speed2 + SWEEP_SPEED * SWEEP_SPEED;
            if (after2 > cap2) {
                float scale = sqrtf(cap2 / after2);
                vx *= scale; vy *= scale;
            }
            sweep_limit_walls(&x, &y, &vx, &vy, SWEEP_WALL);
            tile->px[l] = x; tile->py[l] = y;
            tile->vx[l] = vx; tile->vy[l] = vy;
            tile->dirty_flag = 1u;
        }
    }
}

#endif

#line 3179
static double fluid_substep_raw(FluidSim *f, const float g[GENOME_LEN], float dt, int inject_stress, const ObstacleSweep *sweep, int keep_inside) {
    double tp0 = now_ms();
    const float rest_rho = g[G_REST_DENSITY];

    /* 1. Emit pouring water molecules from overhead nozzle if active */
    if (f->scen.has_pour && f->pour_cursor < f->n) {
        int emit_n = (int)ceilf((float)f->n * 0.0028f);
        if (emit_n < 2) emit_n = 2;
        uint64_t erng = splitmix64((uint64_t)(f->sim_time * 100000.0f) ^ (uint64_t)f->pour_cursor);
        float sweep = 0.08f * drive(f->sim_time,sinf(f->sim_time * 2.2f),1);
        nozzle_x=f->scen.pour_x+sweep;
        for (int k = 0; k < emit_n && f->pour_cursor < f->n; ++k) {
            int i = f->pour_cursor++;
            int t = i >> 5, l = i & 31;
            FluidTile32 *tl = &f->tiles[t];
            tl->px[l] = clamp_f(f->scen.pour_x + sweep + (float)(rng_u01(&erng) - 0.5) * 0.060f, 0.03f, TANK_W - 0.03f);
            tl->py[l] = clamp_f(f->scen.pour_y + (float)(rng_u01(&erng) - 0.5) * 0.035f, 0.04f, TANK_H - 0.03f);
            tl->pz[l] = clamp_f(0.5f * TANK_D + (float)(rng_u01(&erng) - 0.5) * (TANK_D * 0.65f), 0.015f, TANK_D - 0.015f);
            tl->vx[l] = f->scen.pour_vx + (float)(rng_u01(&erng) - 0.5) * 0.18f;
            tl->vy[l] = f->scen.pour_vy + (float)(rng_u01(&erng) - 0.5) * 0.15f;
            tl->vz[l] = (float)(rng_u01(&erng) - 0.5) * 0.12f;
            tl->rho[l] = rest_rho;
            tl->vort[l] = 0.0f;
            tl->active[l] = 1u;
            tl->band[l] = 1u;
            tl->n3a_trit = 2u;
            tl->dirty_flag = 1u;
        }
    }

    if (sweep) sweep_particles(f, sweep);
#line 3208
    float slosh_ax = drive(f->sim_time,f->scen.slosh_amp * sinf(f->scen.slosh_freq * f->sim_time) * expf(-0.14f * f->sim_time),0);

    /* 2. N3b Reversible Symplectic Half-Kick (AVX2-vectorizable contiguous FluidTile32 pass) */
    #pragma omp parallel for schedule(static) if(f->n_tiles >= 128)
    for (int t = 0; t < f->n_tiles; ++t) {
        FluidTile32 *tl = &f->tiles[t];
        for (int l = 0; l < 32; ++l) {
            if (!tl->active[l]) continue;
            float ax = slosh_ax;
            float ay = GRAVITY_Y;
            if (inject_stress && ((l & 1) == 0)) {
                ax += 280.0f * ((l & 2) ? 1.0f : -1.0f);
                ay += 220.0f;
            }
            tl->vx[l] += ax * dt;
            tl->vy[l] += ay * dt;
            if (f->legacy_pure_pbf) {
                tl->px[l] += tl->vx[l] * dt;
                tl->py[l] += tl->vy[l] * dt;
                tl->pz[l] += tl->vz[l] * dt;
            }
        }
    }

    /* 3. Multi-Scale Physics Solver:
     *    - Legacy pure-PBF mode (for 6,144 baseline comparison): full-domain PBF on sparse Hilbert grid
     *    - Upgraded Pure-Softspace² Hybrid mode: O(N) APIC/FLIP projection + Narrow-Band PBF/SPH in N3a==2 cavities
     */
    if (f->legacy_pure_pbf) {
        fluid_narrowband_pbf_pass(f, g, dt, 1);
        f->total_n3a_narrowband_tiles += (uint64_t)f->n_tiles;
    } else {
        fluid_apic_flip_project(f, g, dt);
        fluid_narrowband_pbf_pass(f, g, dt, 0);
    }

    /* 4. N3b Symplectic Position Drift + Smooth Obstacle/Wall Resolution + Energy/Density Telemetry */
    double ke_sum = 0.0, rel_rho_sum = 0.0;
    int active_cnt = 0, total_active = 0;
    int tun_inc = 0, blow_inc = 0;
    const float eps_w = 0.012f;
    const int do_drift = !f->legacy_pure_pbf;

    #pragma omp parallel for schedule(static) reduction(+:ke_sum,rel_rho_sum,active_cnt,total_active,tun_inc,blow_inc) if(f->n_tiles >= 128)
    for (int t = 0; t < f->n_tiles; ++t) {
        FluidTile32 *tl = &f->tiles[t];
        for (int l = 0; l < 32; ++l) {
            if (!tl->active[l]) continue;
            total_active++;
            float vx = tl->vx[l], vy = tl->vy[l], vz = tl->vz[l];
            float v2 = vx * vx + vy * vy + vz * vz;
            if (!isfinite(v2) || v2 > 400.0f) {
                blow_inc++;
                float sc = 8.0f / (sqrtf(isfinite(v2) ? v2 : 64.0f) + 1e-5f);
                vx *= sc; vy *= sc; vz *= sc;
                v2 = 64.0f;
            }
            if (do_drift) {
                float nx = tl->px[l] + vx * dt;
                float ny = tl->py[l] + vy * dt;
                float nz = tl->pz[l] + vz * dt;
                if (nx < -0.045f || nx > TANK_W + 0.045f || ny < -0.045f || ny > TANK_H + 0.12f)
                    tun_inc++;
                if (nx < eps_w) { nx = eps_w; if (vx < 0.0f) vx = -0.15f * vx; }
                if (nx > TANK_W - eps_w) { nx = TANK_W - eps_w; if (vx > 0.0f) vx = -0.15f * vx; }
                if (ny < eps_w) { ny = eps_w; if (vy < 0.0f) vy = -0.12f * vy; vx *= 0.985f; }
                if (ny > TANK_H - eps_w) { ny = TANK_H - eps_w; if (vy > 0.0f) vy = -0.12f * vy; }
                if (nz < 0.010f) { nz = 0.010f; if (vz < 0.0f) vz = -0.12f * vz; }
                if (nz > TANK_D - 0.010f) { nz = TANK_D - 0.010f; if (vz > 0.0f) vz = -0.12f * vz; }
                if (keep_inside) sweep_resolve_contacts(&f->scen, &nx, &ny, &vx, &vy, eps_w);
#line 3277
                else for (int oi = 0; oi < f->scen.n_obs; ++oi)
                    fluid_resolve_obstacle(&f->scen.obs[oi], &nx, &ny, &vx, &vy, 0.008f);
                tl->px[l] = nx; tl->py[l] = ny; tl->pz[l] = nz;
            }
            tl->vx[l] = vx; tl->vy[l] = vy; tl->vz[l] = vz;
            ke_sum += 0.5 * (double)v2;
            if (tl->rho[l] > 0.65f * rest_rho) {
                rel_rho_sum += fabs((double)tl->rho[l] - (double)rest_rho) / (double)rest_rho;
                active_cnt++;
            }
        }
    }

    f->tunnel_events += tun_inc;
    f->energy_blowups += blow_inc;
    if (active_cnt > 0) {
        f->sum_rel_density_err += rel_rho_sum / (double)active_cnt;
        f->density_samples++;
    }
    f->sim_time += dt;
    f->step_counter++;
    f->physics_ms += (now_ms() - tp0);
    double ke = (total_active > 0) ? (ke_sum / (double)total_active) : 0.0;
    if (f->step_counter == 1) f->initial_ke = ke;
    return ke;
}

/* Smart Pure-Softspace Boundary Guarded Frame Step:
 *   - Inner substeps stay native in AVX2 FluidTile32 scratchpads (ZERO hot-loop malloc!)
 *   - Seals N4 Full-H32 + sparse N2 XOR frame-diff at frame & checkpoint boundaries
 *   - Triggers bit-exact N5 XOR rollback (memcmp == 0, restore_abs_err == 0.0) on CFL/shock
 */
static unsigned before_tiles;
// PBF finished. Retire its sparse hash probes before borrowing dead voxel
// payloads. The hash keys stay disjoint and empty until the next pass.
static void *voxel_scratch(FluidSim *f,size_t bytes) {
    uintptr_t p=(uintptr_t)f->svg.ht_vox;
    if((p&63u)||p+bytes>apic_start)__builtin_trap();
    svg_clear(&f->svg);
    return (void*)p;
}
static void fluid_step_with_sweep(FluidSim *f, const float g[GENOME_LEN], float frame_dt,
                               int substeps, int inject_stress, int enable_n5_firewall,
                               const ObstacleSweep *sweep, int keep_inside) {
#line 3311
    float sub_dt = frame_dt / (float)substeps;
    float energy_tol = g[G_N5_ENERGY_TOL];
    size_t slab_bytes = f->has_softspace ? (f->state_slab.n_blocks * sizeof(N4Block)) : 0u;

    /* Seal checkpoint ONCE at frame boundary before speculative substeps (respecting crossover!) */
    int saved_pour = f->pour_cursor;
    float saved_time = f->sim_time;
    double ke_before = f->last_ke > 0.25 ? f->last_ke : 0.60;
    int tun_before = f->tunnel_events, blow_before = f->energy_blowups;

    if (f->has_softspace && enable_n5_firewall) {
        /* The first seal is already parked on entry to the grant. */
        // The N4 base is immutable until the firewall has classified the
        // step. Materialize a rejection checkpoint only if it is needed.
    }

    int rolled_back = 0;
    double ke_after = ke_before;
    for (int s = 0; s < substeps; ++s) {
        int do_stress = (inject_stress && s == 0);
        ke_after = fluid_substep_raw(f, g, sub_dt, do_stress, s == 0 ? sweep : NULL, keep_inside);
        if (f->has_softspace && enable_n5_firewall) {
            int active_pour = (f->pour_cursor < f->n) ? 1 : 0;
            int tun_thresh = active_pour ? ((f->n / 64) + 64) : ((f->n / 500) + 12);
            double ke_pad = active_pour ? 4.20 : 2.80;
            int unstable = (ke_after > ke_before * (double)energy_tol + ke_pad) ||
                           (f->tunnel_events > tun_before + tun_thresh) ||
                           (f->energy_blowups > blow_before);
            if (unstable) {
                /* Bit-exact N5 XOR rollback against persistent checkpoint_slab (ZERO heap malloc!) */
                N4Block *borrow=f->checkpoint_slab.blocks;
                f->checkpoint_slab.blocks=(N4Block*)voxel_scratch(f,slab_bytes);
                memcpy(f->checkpoint_slab.blocks,f->state_slab.blocks,slab_bytes);
                fluid_pack_n4(f, 1);
                memcpy(f->xdelta_buf, f->state_slab.blocks, slab_bytes);
                n4_xor_buffers(f->xdelta_buf, f->checkpoint_slab.blocks, slab_bytes);
                n4_xor_buffers(f->state_slab.blocks, f->xdelta_buf, slab_bytes);
                if (memcmp(f->state_slab.blocks, f->checkpoint_slab.blocks, slab_bytes) != 0) {
                    #pragma omp atomic
                    g_audit.rollback_memcmp_failures++;
                }
                f->checkpoint_slab.blocks=borrow;
                fluid_unpack_n4(f, f->master_2x);
                for (int i = saved_pour; i < f->pour_cursor; ++i)
                    f->tiles[i >> 5].active[i & 31] = 0u;
                f->pour_cursor = saved_pour;
                f->sim_time = saved_time;
                f->tunnel_events = tun_before;
                f->energy_blowups = blow_before;
                f->n5_rollbacks++;
                #pragma omp atomic
                g_audit.physics_n5_rollbacks++;
                rolled_back = 1;
                break;
            }
        }
    }
    if (rolled_back) {
        for (int s = 0; s < substeps * 2; ++s)
            ke_after = fluid_substep_raw(f, g, sub_dt * 0.5f, 0, s == 0 ? sweep : NULL, keep_inside);
    }

    f->last_ke = ke_after;
    if (ke_after > f->peak_ke) f->peak_ke = ke_after;

    /* Periodic physical O(N) 3D Skilling Hilbert reordering (amortized every 4-12 steps) */
    int reorder_cadence = (f->n_tiles >= 4096) ? 12 : 4;
    if ((f->step_counter % reorder_cadence) == 0) {
        double tr0 = now_ms();
        size_t used=before_tiles*sizeof(*f->tiles_alt);
        void *old=voxel_scratch(f,used);
        memcpy(old,f->tiles_alt,used);
        fluid_hilbert_reorder(f);
        memcpy(f->tiles_alt,old,used);
        f->physics_ms += (now_ms() - tr0);
    }

    /* Frame-boundary N4 Full-H32 seal + O(dirty) sparse N2 XOR frame-diff */
    if (f->has_softspace) {
        N4Block *borrow=f->prev_slab.blocks;
        f->prev_slab.blocks=(N4Block*)voxel_scratch(f,slab_bytes);
        int force_all = !f->enable_n2_xor_diffs || !f->enable_n3a_quiescence;
        double td0 = now_ms();
        /* Snapshot only tiles that will be re-sealed, then seal and XOR dirty tiles in O(dirty)! */
        int n_tiles = f->n_tiles;
        size_t active_blocks = 0;
        if (!force_all) {
            for (int t = 0; t < n_tiles; ++t) {
                if (f->tiles[t].n3a_trit == 0u && !f->tiles[t].dirty_flag) continue;
                memcpy(&f->prev_slab.blocks[(size_t)t * 8u], &f->state_slab.blocks[(size_t)t * 8u], 8u * sizeof(N4Block));
            }
        } else {
            memcpy(f->prev_slab.blocks, f->state_slab.blocks, slab_bytes);
        }
        f->codec_encode_ms += (now_ms() - td0);

        fluid_pack_n4(f, force_all);

        double td1 = now_ms();
        f->frame_diff.n_active = 0;
        if (f->enable_n2_xor_diffs) {
            for (int t = 0; t < n_tiles; ++t) {
                if (!force_all && f->tiles[t].n3a_trit == 0u && !f->tiles[t].dirty_flag) continue;
                size_t base = (size_t)t * 8u;
                for (size_t c = 0; c < 8u && f->frame_diff.n_active < f->frame_diff.cap; ++c) {
                    size_t bi = base + c;
                    if (memcmp(&f->prev_slab.blocks[bi], &f->state_slab.blocks[bi], sizeof(N4Block)) != 0) {
                        size_t idx = f->frame_diff.n_active++;
                        f->frame_diff.blk_idx[idx] = (uint32_t)bi;
                        N4Block tmp = f->state_slab.blocks[bi];
                        n4_xor_buffers(&tmp, &f->prev_slab.blocks[bi], sizeof(N4Block));
                        f->frame_diff.xor_blk[idx] = tmp;
                    }
                }
            }
            active_blocks = f->frame_diff.n_active;
        } else {
            active_blocks = f->state_slab.n_blocks;
        }
        f->codec_encode_ms += (now_ms() - td1);
        f->total_frame_diff_active_blocks += active_blocks;
        f->total_frame_diff_total_blocks  += f->state_slab.n_blocks;
        f->prev_slab.blocks=borrow;
    }
}

static const char *fluid_slots_reorder(uint32_t *slots, const FluidSim *f) {
    enum { BUCKETS = 4096 + 1 };
    uint32_t cursor[BUCKETS];
    const uint32_t n = (uint32_t)f->n;
    if (!slots || !f->part_bkt || !f->radix_pos || !n || n > NP_HERO || f->radix_pos[BUCKETS - 1] != n)
        return "Invalid particle order after the fluid step";
    cursor[0] = 0;
    for (unsigned b = 1; b < BUCKETS; ++b) {
        if (f->radix_pos[b - 1] > f->radix_pos[b]) return "Invalid particle bucket range";
        cursor[b] = f->radix_pos[b - 1];
    }
    uint32_t *new_slot = slots + n;
    for (uint32_t i = 0; i < n; ++i) {
        unsigned b = f->part_bkt[i];
        if (b >= BUCKETS || cursor[b] >= f->radix_pos[b]) return "Invalid particle bucket";
        new_slot[i] = cursor[b]++;
    }
    for (uint32_t id = 0; id < n; ++id) slots[id] = new_slot[slots[id]];
    return NULL;
}

static bool obstacle_translation(const FluidObstacle *a, const FluidObstacle *b, int count) {
    for (int i = 0; i < count; ++i) {
        if (a[i].kind != b[i].kind || a[i].r != b[i].r) return false;
        if (a[i].kind &&
            (fabsf((b[i].x1 - a[i].x1) - (b[i].cx - a[i].cx)) > SWEEP_SLOP ||
             fabsf((b[i].y1 - a[i].y1) - (b[i].cy - a[i].cy)) > SWEEP_SLOP)) return false;
    }
    return true;
}

/* Keep the existing turn on a repeated or continuing target. When the path
 * changes direction, preserve the point where it did so. */
static bool obstacle_turn(const FluidObstacle *a, const FluidObstacle *b,
                          const FluidObstacle *c, int count) {
    for (int i = 0; i < count; ++i) {
        float ux = b[i].cx - a[i].cx, uy = b[i].cy - a[i].cy;
        float vx = c[i].cx - b[i].cx, vy = c[i].cy - b[i].cy;
        float dot = ux * vx + uy * vy, cross = ux * vy - uy * vx;
        if (dot < 0.0f || fabsf(cross) > SWEEP_SLOP * (fabsf(ux) + fabsf(uy))) return true;
    }
    return false;
}
