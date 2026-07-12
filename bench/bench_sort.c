#define _GNU_SOURCE

#include "radixsort/backend.h"
#include "radixsort/radix.h"
#include "radixsort/util.h"

#include <errno.h>
#include <getopt.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

/*
 * Benchmark harness for one (backend, n, parallelism, seed) point. It runs the
 * sort RUNS times on freshly generated input and prints one CSV row per run:
 *
 *   backend,n,threads,depth,seed,run,time_sec,peak_rss_kb
 *
 * Only the sort is timed (CLOCK_MONOTONIC via radix_now_sec); input generation
 * and the sanity check are outside the timed region. Emitting raw per-run rows
 * (rather than a pre-computed median) keeps the analysis honest: the aggregator
 * takes the median downstream and the run-to-run spread stays visible.
 *
 * peak_rss_kb is the resident-set high-water mark from getrusage. It is exact
 * for the serial and threads backends (single address space) and reflects the
 * coordinator process for the fork-tree backends, whose workers hold only a
 * slice of the array; the authoritative cross-backend memory comparison is done
 * separately with /usr/bin/time -v and massif.
 *
 * The heavy sweeps are driven by run_bench.sh; this binary is one data point.
 */

static const char *CSV_HEADER =
    "backend,n,threads,depth,seed,run,time_sec,peak_rss_kb";

static void usage(FILE *out, const char *prog) {
    fprintf(out,
        "Usage: %s -b BACKEND -n N [options]\n"
        "\n"
        "Emit CSV timing rows for one benchmark point to stdout.\n"
        "\n"
        "  -b, --backend NAME   serial | shared-memory | threads | pipes | sockets\n"
        "  -n, --size N         number of elements (default: 1000000)\n"
        "  -d, --depth D        recursion depth, fork-tree backends (default: 3)\n"
        "  -t, --threads T      worker budget, threads backend (default: 4)\n"
        "  -s, --seed S         PRNG seed (default: 1)\n"
        "  -r, --runs R         timed runs for this point (default: 5)\n"
        "      --range LO:HI    inclusive generation range (default: full signed)\n"
        "      --header         print the CSV header line and exit\n"
        "  -h, --help           show this help and exit\n",
        prog);
}

static int parse_long(const char *s, long *out) {
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') return -1;
    *out = v;
    return 0;
}

static int parse_range(const char *s, int *lo, int *hi) {
    const char *colon = strchr(s, ':');
    if (!colon || colon == s || colon[1] == '\0') return -1;

    char *end;
    errno = 0;
    long l = strtol(s, &end, 10);
    if (errno != 0 || end != colon) return -1;
    long h = strtol(colon + 1, &end, 10);
    if (errno != 0 || *end != '\0') return -1;

    if (l < INT_MIN || l > INT_MAX || h < INT_MIN || h > INT_MAX || l > h) return -1;
    *lo = (int)l;
    *hi = (int)h;
    return 0;
}

/* Resident-set high-water mark in kilobytes (Linux reports ru_maxrss in KB). */
static long peak_rss_kb(void) {
    struct rusage self, child;
    long kb = 0;
    if (getrusage(RUSAGE_SELF, &self) == 0)
        kb = self.ru_maxrss;
    if (getrusage(RUSAGE_CHILDREN, &child) == 0 && child.ru_maxrss > kb)
        kb = child.ru_maxrss;
    return kb;
}

int main(int argc, char **argv) {
    const char *backend_name = "serial";
    long size = 1000000, depth = 3, threads = 4, runs = 5;
    unsigned long long seed = 1;
    int lo = INT_MIN, hi = INT_MAX; /* full signed range by default */

    enum { OPT_RANGE = 1000, OPT_HEADER };
    static const struct option opts[] = {
        {"backend", required_argument, 0, 'b'},
        {"size",    required_argument, 0, 'n'},
        {"depth",   required_argument, 0, 'd'},
        {"threads", required_argument, 0, 't'},
        {"seed",    required_argument, 0, 's'},
        {"runs",    required_argument, 0, 'r'},
        {"range",   required_argument, 0, OPT_RANGE},
        {"header",  no_argument,       0, OPT_HEADER},
        {"help",    no_argument,       0, 'h'},
        {0, 0, 0, 0}
    };

    int c;
    long tmp;
    while ((c = getopt_long(argc, argv, "b:n:d:t:s:r:h", opts, NULL)) != -1) {
        switch (c) {
        case 'b': backend_name = optarg; break;
        case 'n':
            if (parse_long(optarg, &tmp) != 0 || tmp < 0) { fprintf(stderr, "invalid --size\n"); return 2; }
            size = tmp; break;
        case 'd':
            if (parse_long(optarg, &tmp) != 0 || tmp < 0) { fprintf(stderr, "invalid --depth\n"); return 2; }
            depth = tmp; break;
        case 't':
            if (parse_long(optarg, &tmp) != 0 || tmp < 1) { fprintf(stderr, "invalid --threads\n"); return 2; }
            threads = tmp; break;
        case 's':
            if (parse_long(optarg, &tmp) != 0 || tmp < 0) { fprintf(stderr, "invalid --seed\n"); return 2; }
            seed = (unsigned long long)tmp; break;
        case 'r':
            if (parse_long(optarg, &tmp) != 0 || tmp < 1) { fprintf(stderr, "invalid --runs\n"); return 2; }
            runs = tmp; break;
        case OPT_RANGE:
            if (parse_range(optarg, &lo, &hi) != 0) { fprintf(stderr, "invalid --range\n"); return 2; }
            break;
        case OPT_HEADER:
            printf("%s\n", CSV_HEADER);
            return 0;
        case 'h': usage(stdout, argv[0]); return 0;
        default:  usage(stderr, argv[0]); return 2;
        }
    }

    const sort_backend_t *backend = backend_lookup(backend_name);
    if (!backend) {
        fprintf(stderr, "unknown backend: %s\n", backend_name);
        return 2;
    }

    size_t n = (size_t)size;
    int   *work  = malloc(n ? n * sizeof(int) : 1);
    double *times = malloc((size_t)runs * sizeof(double));
    if (!work || !times) {
        fprintf(stderr, "out of memory\n");
        free(work);
        free(times);
        return 1;
    }

    radix_config_t cfg = radix_config_default();
    cfg.max_depth   = (int)depth;
    cfg.max_threads = (int)threads;

    for (long run = 0; run < runs; run++) {
        /* Fresh, identical input each run: same seed -> same array, so runs
           differ only in measurement noise, not in the work performed. */
        if (radix_gen(work, n, lo, hi, seed) != 0) {
            fprintf(stderr, "generation failed\n");
            free(work);
            free(times);
            return 1;
        }

        double t0 = radix_now_sec();
        int rc = backend->sort(work, n, &cfg);
        double t1 = radix_now_sec();

        if (rc != 0) {
            fprintf(stderr, "sort failed (backend=%s n=%zu): %s\n",
                    backend_name, n, strerror(errno));
            free(work);
            free(times);
            return 1;
        }
        if (!radix_is_sorted(work, n)) {
            fprintf(stderr, "result not sorted (backend=%s n=%zu)\n", backend_name, n);
            free(work);
            free(times);
            return 1;
        }
        times[run] = t1 - t0;
    }

    long rss = peak_rss_kb();
    for (long run = 0; run < runs; run++)
        printf("%s,%zu,%d,%d,%llu,%ld,%.6f,%ld\n",
               backend_name, n, cfg.max_threads, cfg.max_depth,
               seed, run, times[run], rss);

    free(work);
    free(times);
    return 0;
}
