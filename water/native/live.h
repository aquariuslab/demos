#ifndef SS_LIVE_H
#define SS_LIVE_H
#include <stdint.h>
/* This layout is the N2 basis, in the same order as the visit ABI.
 * The solver, the contact ports and the optical query address it in place. */
enum {
  SS_PARCELS = 8192, SS_ACTUATORS = 2048, SS_GLASS_WORDS = 8+384*29+6,
  SS_WORDS = SS_PARCELS*17/2 + SS_ACTUATORS*3 + SS_GLASS_WORDS + 36,
  SS_TILE = 64, SS_TILES = (SS_WORDS+SS_TILE-1)/SS_TILE,
  SS_BITMAP = ((SS_TILES+127)/128)*4, SS_PAD = SS_TILES*SS_TILE
};
typedef struct {
    uint64_t word[SS_ACTUATORS];
    uint32_t sheet[SS_ACTUATORS];
} SSActuator;
typedef struct {
    float x[SS_PARCELS], y[SS_PARCELS], z[SS_PARCELS];
    float vx[SS_PARCELS], vy[SS_PARCELS], vz[SS_PARCELS];
    double heat[SS_PARCELS];
    uint8_t n3a[SS_PARCELS], inside[SS_PARCELS];
    SSActuator actuator;
} SSColumns;
// One signed child borrows the solver during an unobserved evaluation.
// Its live inputs and its previous basis are the only extra large arrays.
extern unsigned ss_in_child;
enum { SS_BAND_COEFFICIENTS=1<<18, SS_CONTACT_BUCKETS=32*32*32 };
typedef struct {
    uint16_t ends[SS_CONTACT_BUCKETS+1];
    uint16_t slot[SS_PARCELS], order[SS_PARCELS], occupied[SS_PARCELS];
} ContactIndex;
typedef struct {
    uint32_t start[SS_ACTUATORS+1];
    int32_t port[SS_ACTUATORS],q[SS_BAND_COEFFICIENTS];
    float cx[SS_PARCELS],cy[SS_PARCELS],cz[SS_PARCELS];
    ContactIndex index;
} ContactBands;
// The water pressure stage has returned its working space when
// glass contacts start. One bit per prism, in the same walk order.
typedef struct {
    uint64_t xz[64*64][6], y[64][6];
    uint16_t leaf[384];
} ShardSupport;
ShardSupport *ss_water_shards(void);
ContactBands *ss_water_bands(void);
int ss_contact_bands(void);
float ss_contact_residual(unsigned parcel,float normal,float overlap);
SSColumns *ss_columns(void);
uint32_t *ss_n2_state(void);
#endif
