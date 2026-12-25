#ifndef QBIT_H
#define QBIT_H
#include <stdint.h>

/* Two base-10^15 digits. Sizes are inclusive through (10^15, 0).
 * Site indices are zero based, strictly smaller than the configured size.
 * All operations refer to the current register in this module instance. */
enum q_gate_id { Q_X, Q_Y, Q_Z, Q_S, Q_SDG, Q_H, Q_T, Q_TDG, Q_CX, Q_CZ, Q_SWAP };
enum q_status { Q_OK = 0, Q_INVALID = -1, Q_FULL = -2 };
int q_init(uint64_t hi, uint64_t lo, unsigned phase);
int q_gate(unsigned gate, uint64_t bank, uint64_t offset);
int q_cz(uint64_t a, uint64_t b, uint64_t c, uint64_t d);
int q_bit(uint64_t bank, uint64_t offset, unsigned branch);
int q_same(uint64_t a, uint64_t b, uint64_t c, uint64_t d);
int q_even(uint64_t prefix_hi, uint64_t prefix_lo);
int q_phase(void);
int q_used(void);
int q_bytes(void);
const void *q_ptr(void);
/* one kernel for every register of a slab: later operations refer to the 4,096 bytes named here, on a 16-byte boundary.
 * null names the module's own register, which stands until a caller binds another. */
int q_bind(void *page);
/* n distinct sites in ascending order, two digits each: one x gate on each, in one merge. */
int q_layer(const uint64_t *sites, unsigned n);
int q_sites(uint64_t *out);

/* pair mode reuses the single register. side 0 selects a, side 1 selects b.
 * q_used counts all flips across both sides. q_capacity reports the limit.
 * q_link acts on two sites. q_mesh acts on all pairs in two prefixes.
 * q_joint returns four times the probability. outcome = 2*a_odd + b_odd. */
int q_pair_init(uint64_t ah, uint64_t al, uint64_t bh, uint64_t bl,
                unsigned pa, unsigned pb);
int q_pair_phase(unsigned side);
int q_pair_gate(unsigned side, unsigned gate, uint64_t hi, uint64_t lo);
int q_pair_bit(unsigned side, uint64_t hi, uint64_t lo, unsigned branch);
int q_pair_cz(unsigned side, uint64_t a, uint64_t b, uint64_t c, uint64_t d);
int q_link(uint64_t a, uint64_t b, uint64_t c, uint64_t d);
int q_mesh(uint64_t a, uint64_t b, uint64_t c, uint64_t d);
int q_joint(uint64_t a, uint64_t b, uint64_t c, uint64_t d, unsigned outcome);
int q_rank(void);
int q_capacity(void);
int q_soft_init(uint64_t ah,uint64_t al,uint64_t bh,uint64_t bl,unsigned pa,unsigned pb);
/* 0 and 1 drive a and b. 2 drives both and links them. */
int q_drive(unsigned which, int32_t steps);
int q_clock(unsigned which);
/* exact circuit mode. site zero is the low bit. cx takes control first.
 * use second=0 for single-site gates. a rejected gate preserves the slab.
 * amplitude = sum(coeff[j] * exp(i*pi*j/4)) / sqrt(2)^k.
 * probability = (prob[0]+sqrt(2)*prob[1])/2^k. invalid queries return
 * INT32_MIN for coefficients and INT64_MIN for probability terms. */
int q_exact_init(unsigned n, unsigned basis);
int q_exact_gate(unsigned op, unsigned first, unsigned second);
int q_exact_n(void);
int q_exact_k(void);
int32_t q_exact_coeff(unsigned i, unsigned part);
int64_t q_exact_prob(unsigned i, unsigned part);
#endif
