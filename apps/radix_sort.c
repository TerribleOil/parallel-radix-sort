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

static void usage(FILE *out, const char *prog) {
    fprintf(out,
        "Usage: %s [options]\n"
        "\n"
        "Sort integers with a selectable parallel backend. Data is generated\n"
        "deterministically from a seed, or read from a file. Timing and a summary\n"
        "go to stderr; sorted data goes to --output.\n"
        "\n"
        "Options:\n"
        "  -b, --backend NAME   serial | shared-memory | threads | pipes | sockets\n"
        "                       (default: serial)\n"
        "  -n, --size N         elements to generate when no --input (default: 1000000)\n"
        "  -d, --depth D        recursion depth for the fork-tree backends (default: 3)\n"
        "  -t, --threads T      worker budget for the threads backend (default: 4)\n"
        "  -s, --seed S         PRNG seed for generation (default: 1)\n"
        "      --range LO:HI    inclusive generation range (default: 0:2147483647)\n"
        "  -i, --input FILE     read integers from FILE instead of generating (- = stdin)\n"
        "  -o, --output FILE    write sorted integers to FILE (- = stdout)\n"
        "  -c, --check          verify the result against the serial reference\n"
        "  -q, --quiet          suppress the summary line on stderr\n"
        "  -l, --list           list backends and exit\n"
        "  -h, --help           show this help and exit\n",
        prog);
}

static void list_backends(FILE *out) {
    size_t cnt = 0;
    const sort_backend_t *const *bs = backend_list(&cnt);
    for (size_t i = 0; i < cnt; i++)
        fprintf(out, "  %-14s %s\n", bs[i]->name, bs[i]->summary);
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

int main(int argc, char **argv) {
    const char *backend_name = "serial";
    long size = 1000000, depth = 3, threads = 4;
    unsigned long long seed = 1;
    int lo = 0, hi = INT_MAX;
    const char *input = NULL, *output = NULL;
    int do_check = 0, quiet = 0;

    static const struct option opts[] = {
        {"backend", required_argument, 0, 'b'},
        {"size",    required_argument, 0, 'n'},
        {"depth",   required_argument, 0, 'd'},
        {"threads", required_argument, 0, 't'},
        {"seed",    required_argument, 0, 's'},
        {"range",   required_argument, 0, 'R'},
        {"input",   required_argument, 0, 'i'},
        {"output",  required_argument, 0, 'o'},
        {"check",   no_argument,       0, 'c'},
        {"quiet",   no_argument,       0, 'q'},
        {"list",    no_argument,       0, 'l'},
        {"help",    no_argument,       0, 'h'},
        {0, 0, 0, 0}
    };

    int c;
    long tmp;
    while ((c = getopt_long(argc, argv, "b:n:d:t:s:i:o:cqlh", opts, NULL)) != -1) {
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
        case 'R':
            if (parse_range(optarg, &lo, &hi) != 0) { fprintf(stderr, "invalid --range (expect LO:HI, LO<=HI)\n"); return 2; }
            break;
        case 'i': input = optarg; break;
        case 'o': output = optarg; break;
        case 'c': do_check = 1; break;
        case 'q': quiet = 1; break;
        case 'l': list_backends(stdout); return 0;
        case 'h': usage(stdout, argv[0]); return 0;
        default:  usage(stderr, argv[0]); return 2;
        }
    }

    const sort_backend_t *backend = backend_lookup(backend_name);
    if (!backend) {
        fprintf(stderr, "unknown backend: %s\nAvailable:\n", backend_name);
        list_backends(stderr);
        return 2;
    }

    /* Acquire input data. */
    int *data = NULL;
    size_t n = 0;
    if (input) {
        if (radix_read_file(input, &data, &n) != 0) {
            fprintf(stderr, "failed to read %s: %s\n", input, strerror(errno));
            return 1;
        }
    } else {
        n = (size_t)size;
        data = malloc(n ? n * sizeof(int) : 1);
        if (!data) { fprintf(stderr, "out of memory\n"); return 1; }
        if (radix_gen(data, n, lo, hi, seed) != 0) {
            fprintf(stderr, "invalid range\n");
            free(data);
            return 2;
        }
    }

    /* Optional independent reference for --check. */
    int *ref = NULL;
    if (do_check) {
        ref = malloc(n ? n * sizeof(int) : 1);
        if (!ref) { fprintf(stderr, "out of memory\n"); free(data); return 1; }
        memcpy(ref, data, n * sizeof(int));
        radix_sort_serial(ref, n);
    }

    radix_config_t cfg = radix_config_default();
    cfg.max_depth   = (int)depth;
    cfg.max_threads = (int)threads;

    double t0 = radix_now_sec();
    int rc = backend->sort(data, n, &cfg);
    double t1 = radix_now_sec();

    if (rc != 0) {
        fprintf(stderr, "sort failed: %s\n", strerror(errno));
        free(data);
        free(ref);
        return 1;
    }

    int check_ok = 1;
    if (do_check) {
        check_ok = radix_is_sorted(data, n) && memcmp(data, ref, n * sizeof(int)) == 0;
        free(ref);
    }

    if (output) {
        if (radix_write_file(output, data, n) != 0) {
            fprintf(stderr, "failed to write %s: %s\n", output, strerror(errno));
            free(data);
            return 1;
        }
    }

    if (!quiet) {
        double secs = t1 - t0;
        double mps  = secs > 0.0 ? (double)n / secs / 1e6 : 0.0;
        fprintf(stderr, "backend=%s n=%zu ", backend->name, n);
        if (input)
            fprintf(stderr, "source=%s ", (strcmp(input, "-") == 0) ? "stdin" : input);
        else
            fprintf(stderr, "seed=%llu range=[%d,%d] ", seed, lo, hi);
        fprintf(stderr, "depth=%d threads=%d time=%.4fs throughput=%.2f M/s",
                cfg.max_depth, cfg.max_threads, secs, mps);
        if (do_check)
            fprintf(stderr, " check=%s", check_ok ? "ok" : "FAILED");
        fprintf(stderr, "\n");
    }

    free(data);
    return check_ok ? 0 : 1;
}
