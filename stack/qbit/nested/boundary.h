#ifndef QR_BOUNDARY_H
#define QR_BOUNDARY_H
#include <stdint.h>
typedef struct { uint32_t x,y,z,w; } particle;
typedef struct { _Alignas(16) particle cells[256]; } qr_page;
_Static_assert(sizeof(qr_page)==4096,"one qbit boundary page");
enum { ROOT, WIDTH, CLOCK, POWER, COUNT, START, BATCH=41 };
_Static_assert(START+3*BATCH==128,"all page words accounted for");
void qr_clear(qr_page *);
uint64_t qr_read(const qr_page *,unsigned);
void qr_put(qr_page *,unsigned,uint64_t);
int qr_intact(const qr_page *);
#endif
