#include "math.h"
#define sinf sine_polynomial
#define expf exponential_polynomial
#define coh(r,arg) sine_polynomial(arg)
#define drive(t,x,nozzle) (x)
#define init_cohesion() ((void)0)
