#!/usr/bin/env bash
#
# Profiling front-end for the radix sort backends.
#
#   ./bench/profile.sh locks                 count synchronization calls
#                                            (threads mutex vs fork-tree waitpid)
#   ./bench/profile.sh hotspots [BACKEND] [N]  perf record + report
#   ./bench/profile.sh stat     [BACKEND] [N]  perf stat hardware counters
#   ./bench/profile.sh gprof                 gprof flat profile of the serial sort
#
# 'locks' uses callgrind and needs no hardware counters, so it works under WSL2
# where the PMU is often unavailable. 'hotspots' and 'stat' need perf:
#   sudo apt install linux-tools-generic     # perf may be absent on WSL2 kernels
# callgrind and gprof come from:
#   sudo apt install valgrind binutils

set -euo pipefail

BIN=./build/radix_sort
OUT=bench/results
RANGE="-2147483648:2147483647"
mkdir -p "$OUT"

need() { command -v "$1" >/dev/null || { echo "missing '$1' -- see the header of this script for the apt package" >&2; exit 1; }; }

cmd=${1:-locks}
backend=${2:-threads}
N=${3:-50000000}

case "$cmd" in
locks)
    need valgrind
    [ -x "$BIN" ] || { echo "build first: make" >&2; exit 1; }
    LN=${LN:-1000000}   # callgrind is ~50x slower; keep N small

    echo "counting synchronization calls at N=$LN (callgrind)..." >&2
    valgrind --tool=callgrind --callgrind-out-file="$OUT/cg.threads.out" \
        "$BIN" -b threads -n "$LN" -t 4 -s 1 -q --range "$RANGE" >/dev/null 2>&1
    rm -f "$OUT"/cg.shm.*.out
    valgrind --tool=callgrind --trace-children=yes --callgrind-out-file="$OUT/cg.shm.%p.out" \
        "$BIN" -b shared-memory -n "$LN" -d 4 -s 1 -q --range "$RANGE" >/dev/null 2>&1

    LN=$LN python3 - "$OUT" <<'PY'
import re, glob, os, sys
outdir = sys.argv[1]
N = int(os.environ["LN"])

def counts(path, targets):
    id2name, acc, cur = {}, {t: 0 for t in targets}, None
    for line in open(path):
        m = re.match(r'(cfn|fn)=\((\d+)\)(.*)', line)
        if m:
            kind, fid, rest = m.group(1), m.group(2), m.group(3).strip()
            if rest: id2name[fid] = rest
            if kind == 'cfn': cur = id2name.get(fid)
            continue
        if line.startswith('calls='):
            if cur:
                n = int(line.split()[0].split('=')[1])
                for t in targets:
                    if t in cur: acc[t] += n
            cur = None
    return acc

th = counts(f"{outdir}/cg.threads.out",
            ["pthread_mutex_lock", "pthread_create"])
# The shared-memory tree is profiled with --trace-children, under which valgrind
# forks per child; its raw fork count is therefore inflated by the tool. Only the
# hot-path mutex count is reported here, which is what the comparison hinges on.
shm_locks = 0
for p in glob.glob(f"{outdir}/cg.shm.*.out"):
    shm_locks += counts(p, ["pthread_mutex_lock"])["pthread_mutex_lock"]

print(f"\nhot-path synchronization at N={N:,}")
print(f"  threads:       pthread_mutex_lock {th['pthread_mutex_lock']:>10,}  "
      f"({th['pthread_mutex_lock']/N:.2f} per element),  pthread_create {th['pthread_create']}")
print(f"  shared-memory: pthread_mutex_lock {shm_locks:>10,}")
print("\nThe threads backend locks one shared mutex about once per element (O(N)),")
print("so the mutex cache line bounces across cores. The fork-tree backend takes")
print("no hot-path lock; its fork/waitpid coordination is O(2^depth), N-independent.")
PY
    ;;

hotspots)
    need perf
    [ -x "$BIN" ] || { echo "build first: make (with -g, already default)" >&2; exit 1; }
    args=(-b "$backend" -n "$N" -s 1 -q --range "$RANGE")
    [ "$backend" = "threads" ] && args+=(-t 4)
    case "$backend" in shared-memory|pipes|sockets) args+=(-d 4) ;; esac

    perf record -g --call-graph=dwarf -o "$OUT/perf.$backend.data" -- "$BIN" "${args[@]}"
    echo "=== perf report (top functions, $backend) ===" >&2
    perf report -i "$OUT/perf.$backend.data" --stdio | sed -n '1,40p'
    ;;

stat)
    need perf
    args=(-b "$backend" -n "$N" -s 1 -q --range "$RANGE")
    [ "$backend" = "threads" ] && args+=(-t 4)
    case "$backend" in shared-memory|pipes|sockets) args+=(-d 4) ;; esac
    perf stat -e task-clock,context-switches,cache-references,cache-misses,instructions,cycles \
        -- "$BIN" "${args[@]}"
    ;;

gprof)
    need gprof
    echo "building with -pg (make PROFILE=1) ..." >&2
    make PROFILE=1 >/dev/null
    ./build/radix_sort -b serial -n "${N}" -s 1 -q --range "$RANGE"
    gprof ./build/radix_sort gmon.out | sed -n '1,25p'
    rm -f gmon.out
    ;;

*)
    echo "usage: $0 {locks|hotspots|stat|gprof} [backend] [n]" >&2
    exit 2
    ;;
esac
