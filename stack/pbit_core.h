/* pbit_core.h: the core's exports, declared once. a slab of fixed size answers for every coordinate of n * 10^15 bits. */
#ifndef PBIT_CORE_H
#define PBIT_CORE_H
#include <stdint.h>

#ifdef __wasm__
#define PBIT_EXPORT __attribute__((visibility("default")))
#else
#define PBIT_EXPORT
#endif

typedef struct {
    uint32_t lane[4]; /* IEEE-754 floats in [1.0, 2.0): 4 x 23 = 92 payload/parity bits */
} PbitParticle16;

typedef struct {
    uint32_t magic;       /* 0x314D5748u = "HWM1" */
    uint32_t flags;       /* bit0=vault_sealed, bit1=vacuum_skip_en */
    uint64_t bank_id;
    uint64_t start_coord;
    uint64_t count;
    uint64_t daat_seal[4];
} PbitHwm1Frame64;

typedef struct {
    uint64_t bank_id;
    uint64_t coord;
    uint64_t hilbert48;
    uint64_t zeckendorf_lo;
    uint64_t zeckendorf_hi;
    uint64_t payload64;
    uint32_t qx, qy, qz;
    uint32_t n3a_trit;
    uint32_t parity_ok;
    uint32_t vacuum_inv_ok;
    double   trig_cos;
    double   trig_sin;
    PbitParticle16 carrier;
} PbitProbeResult;

typedef struct {
    uint32_t passed;
    uint32_t hilbert_errors;
    uint32_t zeckendorf_errors;
    uint32_t parity_errors;
    uint32_t vacuum_inv_errors;
    uint32_t rewind_errors;
    uint32_t tamper_detected;
    uint32_t tamper_tested;
    uint32_t selftest_hash;
    uint32_t resident_slab_bytes;
    uint64_t logical_pbits;
} PbitSelftestReport;

PBIT_EXPORT uint64_t pbit_hilbert48_encode(uint32_t qx, uint32_t qy, uint32_t qz);
PBIT_EXPORT void pbit_hilbert48_decode(uint64_t key48, uint32_t *qx, uint32_t *qy, uint32_t *qz);
PBIT_EXPORT void pbit_init(uint64_t num_pbits, uint64_t seed_key);
PBIT_EXPORT uint32_t pbit_resident_slab_bytes(void);
PBIT_EXPORT uint32_t pbit_vault_count(void);
PBIT_EXPORT uint32_t pbit_undo_depth(void);
PBIT_EXPORT uint32_t pbit_undo_overflow_count(void);
PBIT_EXPORT uint64_t pbit_seal_word(uint32_t idx);
PBIT_EXPORT int32_t pbit_verify_vault(void);
PBIT_EXPORT int32_t pbit_write(uint64_t bank_id, uint64_t coord, uint64_t payload64, uint32_t n3a_trit);
PBIT_EXPORT int32_t pbit_rewind(uint32_t steps);
PBIT_EXPORT PbitProbeResult *pbit_probe(uint64_t bank_id, uint64_t coord);
PBIT_EXPORT uint64_t pbit_probe_fast(uint64_t bank_id, uint64_t coord, uint32_t *n3a_out);
PBIT_EXPORT uint64_t pbit_probe_batch(uint64_t bank_id, uint64_t start_coord, uint32_t count, uint64_t *out_payloads, uint8_t *out_trits);
PBIT_EXPORT void pbit_hwm1_seal_frame(uint64_t bank_id, uint64_t start_coord, uint64_t count, uint64_t batch_sink, PbitHwm1Frame64 *out_frame);
PBIT_EXPORT uint64_t pbit_bench_probes(uint64_t num_pbits, uint32_t n_ops);
PBIT_EXPORT uint64_t pbit_bench_fast_probes(uint64_t num_pbits, uint32_t n_ops);
PBIT_EXPORT uint8_t *pbit_merkle_root_buf(void);
PBIT_EXPORT int32_t pbit_bank_merkle_root(uint64_t bank_id, uint8_t *out_root);
PBIT_EXPORT PbitSelftestReport *pbit_selftest(uint64_t num_pbits);

#endif
