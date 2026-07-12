#define _POSIX_C_SOURCE 200809L

#include "radixsort/util.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ */
/* PRNG (splitmix64)                                                    */
/* ------------------------------------------------------------------ */
void radix_rng_seed(radix_rng_t *rng, uint64_t seed) {
    rng->state = seed;
}

uint64_t radix_rng_u64(radix_rng_t *rng) {
    uint64_t z = (rng->state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

/* ------------------------------------------------------------------ */
/* Generation                                                          */
/* ------------------------------------------------------------------ */
int radix_gen(int *a, size_t n, int lo, int hi, uint64_t seed) {
    if (lo > hi) { errno = EINVAL; return -1; }

    radix_rng_t rng;
    radix_rng_seed(&rng, seed);

    /* span is 1..2^32; 64-bit math avoids overflow at the int extremes. */
    uint64_t span = (uint64_t)((int64_t)hi - (int64_t)lo) + 1u;
    for (size_t i = 0; i < n; i++) {
        uint64_t off = radix_rng_u64(&rng) % span;
        a[i] = (int)((int64_t)lo + (int64_t)off);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* File I/O                                                            */
/* ------------------------------------------------------------------ */
int radix_read_file(const char *path, int **out, size_t *out_n) {
    int use_stdin = (path == NULL || strcmp(path, "-") == 0);
    FILE *fp = use_stdin ? stdin : fopen(path, "r");
    if (!fp) return -1;

    size_t cap = 1024, len = 0;
    int *buf = malloc(cap * sizeof(int));
    if (!buf) {
        if (!use_stdin) fclose(fp);
        errno = ENOMEM;
        return -1;
    }

    long long v;
    int rc;
    while ((rc = fscanf(fp, "%lld", &v)) == 1) {
        if (v < INT_MIN || v > INT_MAX) {
            free(buf);
            if (!use_stdin) fclose(fp);
            errno = ERANGE;
            return -1;
        }
        if (len == cap) {
            size_t ncap = cap * 2;
            int *nb = realloc(buf, ncap * sizeof(int));
            if (!nb) {
                free(buf);
                if (!use_stdin) fclose(fp);
                errno = ENOMEM;
                return -1;
            }
            buf = nb;
            cap = ncap;
        }
        buf[len++] = (int)v;
    }

    int parse_err = (rc != EOF); /* stopped on a non-integer token */
    if (!use_stdin) fclose(fp);
    if (parse_err) {
        free(buf);
        errno = EINVAL;
        return -1;
    }

    *out   = buf;
    *out_n = len;
    return 0;
}

int radix_write_file(const char *path, const int *a, size_t n) {
    int use_stdout = (path == NULL || strcmp(path, "-") == 0);
    FILE *fp = use_stdout ? stdout : fopen(path, "w");
    if (!fp) return -1;

    for (size_t i = 0; i < n; i++) {
        if (fprintf(fp, "%d\n", a[i]) < 0) {
            int saved = errno;
            if (!use_stdout) fclose(fp);
            errno = saved;
            return -1;
        }
    }

    if (use_stdout) {
        fflush(fp);
        return 0;
    }
    return (fclose(fp) == 0) ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* Timing                                                              */
/* ------------------------------------------------------------------ */
double radix_now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
