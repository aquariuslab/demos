#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "qrun.h"

static void usage(FILE *stream) {
    fputs("usage: qrun [--all | --probe LIST] (BITS | --sites N) [GATE@SITE[,SITE...]] ...\n"
          "  qrun --all 00 h@0 t@0 h@0 cx@0,1\n"
          "  qrun --probe 0,1000000000000 --sites 1000000000001 h@0 cx@0,1000000000000\n"
          "Gates: x y z s sdg h t tdg cx cz swap ccx. Site zero is on the right.\n"
          "Put controls first. --sites starts N sites at zero.\n"
          "The default reports counts and rewind status. --all also writes every\n"
          "occupied address as a full bit string with [a,b,c,d,s,t].\n"
          "--probe reads one address. List the sites set to one, separated by commas.\n"
          "Use --probe zero for the all-zero address. Read states.probe in the output.\n"
          "Amplitude = (a+b*w+c*w^2+d*w^3)/sqrt(2)^power, w = exp(i*pi/4).\n"
          "Probability = (s+t*sqrt(2))/2^power. A null support means the count\n"
          "reached the unsigned 64-bit sentinel.\n", stream);
}

/* Read an unsigned decimal prefix with no sign or leading whitespace. */
static int decimal(const char **cursor, uint64_t *out) {
    const char *p = *cursor;
    uint64_t n = 0;
    if (*p < '0' || *p > '9') return 0;
    do {
        unsigned digit = (unsigned)(*p++ - '0');
        if (n > (UINT64_MAX - digit) / 10) return 0;
        n = n * 10 + digit;
    } while (*p >= '0' && *p <= '9');
    *cursor = p;
    *out = n;
    return 1;
}

static const char *parse(qr_program *p, const char *word, uint64_t sites) {
    static const char *const names[] = {
        "x", "y", "z", "s", "sdg", "h", "t", "tdg", "cx", "cz", "swap", "ccx"
    };
    const char *s = strchr(word, '@');
    if (!s) return "expected a gate followed by @ and its sites";
    const size_t len = (size_t)(s - word);
    const size_t count = sizeof(names) / sizeof(names[0]);
    size_t op = 0;
    while (op < count && (strlen(names[op]) != len || memcmp(names[op], word, len))) ++op;
    if (op == count) return "unknown gate";
    ++s;
    unsigned arity = op < Q_CX ? 1 : op <= Q_SWAP ? 2 : 3;
    uint64_t args[3] = {0};
    for (unsigned i = 0; i < arity; ++i) {
        if (i && *s++ != ',') return "missing gate operand";
        if (!decimal(&s, &args[i])) return "expected an unsigned 64-bit site index";
        if (args[i] >= sites) return "site outside register";
    }
    if (*s) return "unexpected text after gate operands";
    if (arity == 3) return qr_ccx(p, args[0], args[1], args[2]);
    return qr_add(p, op, args[0], args[1]);
}

static int ascending(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static const char *address(const char *spec, uint64_t sites, uint64_t **ones, size_t *n) {
    if (!strcmp(spec, "zero")) return NULL;
    size_t count = 1;
    for (const char *s = spec; *s; ++s) count += *s == ',';
    if (count > sites || count > SIZE_MAX / sizeof(uint64_t)) return "too many probe sites";
    uint64_t *v = malloc(count * sizeof(*v));
    if (!v) return "could not allocate the probe address";
    for (size_t i = 0; i < count; ++i) {
        if (!decimal(&spec, &v[i]) || v[i] >= sites || *spec != (i + 1 < count ? ',' : '\0')) {
            free(v);
            return "expected zero or a comma-separated list of sites in this register";
        }
        if (*spec) ++spec;
    }
    qsort(v, count, sizeof(*v), ascending);
    for (size_t i = 1; i < count; ++i) {
        if (v[i] == v[i - 1]) {
            free(v);
            return "probe sites must be distinct";
        }
    }
    *ones = v;
    *n = count;
    return NULL;
}

/* Emit each occupied address once. Keep only a comma flag between visits. */
static int emit(void *user, const char *bits, mpz_srcptr a, mpz_srcptr b,
                mpz_srcptr c, mpz_srcptr d, mpz_srcptr s, mpz_srcptr t) {
    int *started = user;
    mpz_srcptr values[] = {a, b, c, d, s, t};
    if (fputs(*started ? "," : "{\"states\":{", stdout) == EOF) return 1;
    *started = 1;
    if (putchar('"') == EOF || fputs(bits, stdout) == EOF || fputs("\":[", stdout) == EOF)
        return 1;
    for (size_t i = 0; i < 6; ++i) {
        if (i && putchar(',') == EOF) return 1;
        if (!mpz_out_str(stdout, 10, values[i])) return 1;
    }
    return putchar(']') == EOF;
}

static int finish(const qr_result *r, int started) {
    fputs(started ? "}," : "{", stdout);
#define FIELD(name) printf("\"" #name "\":%" PRIu64 ",", r->name)
    FIELD(sites);
    FIELD(gates);
    FIELD(power);
    FIELD(boundary_bytes);
    FIELD(pbit_words_rewound);
    FIELD(nodes);
    FIELD(peak_nodes);
    FIELD(peak_node_bytes);
    FIELD(peak_coeff_bits);
    FIELD(restored_nodes);
    FIELD(bank_bytes);
#undef FIELD
    fputs("\"support\":", stdout);
    if (r->support == UINT64_MAX) fputs("null", stdout);
    else printf("%" PRIu64, r->support);
    printf(",\"returned\":%s}\n", r->returned ? "true" : "false");
    if (fflush(stdout) == EOF || ferror(stdout)) {
        fputs("could not write circuit output\n", stderr);
        return 1;
    }
    return !r->returned;
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        usage(stdout);
        return 0;
    }
    int i = 1, all = 0, started = 0;
    uint64_t sites = 0;
    const char *basis = NULL, *probe = NULL;
    while (i < argc) {
        if (!strcmp(argv[i], "--all") || !strcmp(argv[i], "--probe")) {
            if (all || probe) {
                fputs("choose one of --probe and --all\n", stderr);
                return 2;
            }
            all = !strcmp(argv[i], "--all");
            ++i;
            if (!all) {
                if (i == argc) {
                    usage(stderr);
                    return 2;
                }
                probe = argv[i++];
            }
        } else if (!sites && !strcmp(argv[i], "--sites")) {
            if (++i == argc) {
                usage(stderr);
                return 2;
            }
            const char *s = argv[i++];
            if (!decimal(&s, &sites) || *s || !sites) {
                fputs("expected a positive 64-bit site count\n", stderr);
                return 2;
            }
        } else break;
    }
    if (!sites) {
        if (i == argc) {
            usage(stderr);
            return 2;
        }
        basis = argv[i++];
        sites = strspn(basis, "01");
        if (!sites || basis[sites]) {
            fputs("expected a nonempty binary basis or --sites N\n", stderr);
            return 2;
        }
    }

    qr_program program = {0};
    for (; i < argc; ++i) {
        const char *error = parse(&program, argv[i], sites);
        if (error) {
            fprintf(stderr, "%s: %s\n", argv[i], error);
            qr_free(&program);
            return 2;
        }
    }
    qr_result out = {0};
    const char *error;
    if (probe) {
        uint64_t *ones = NULL;
        size_t n = 0;
        error = address(probe, sites, &ones, &n);
        if (error) {
            fprintf(stderr, "%s\n", error);
            qr_free(&program);
            return 2;
        }
        error = qr_probe(&program, sites, basis, ones, n, emit, &started, &out);
        free(ones);
    } else {
        error = qr_run(&program, sites, basis, all ? emit : NULL, &started, &out);
    }
    qr_free(&program);
    if (error) {
        fprintf(stderr, "%s\n", error);
        return 1;
    }
    if ((all || probe) && !started) {
        fputs("missing circuit output\n", stderr);
        return 1;
    }
    return finish(&out, started);
}
