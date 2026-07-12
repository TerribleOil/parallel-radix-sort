#!/usr/bin/env bash
#
# Measure peak resident memory per backend at a fixed N and write bench/results/
# memory.csv. Uses /usr/bin/time -v, which reports the maximum resident set size
# of the coordinator process. That is exact for serial and threads (one address
# space) and is the dominant term for the fork-tree backends, whose workers hold
# only a slice of the array; MASSIF=1 adds an allocation-timeline deep dive.
#
# Requires the 'time' package (the shell builtin `time` does not accept -v):
#   sudo apt install time valgrind
#
# Override N, DEPTH, THREADS via the environment. Example:
#   N=100000000 ./bench/measure_mem.sh

set -euo pipefail

TIME=/usr/bin/time
BIN=./build/radix_sort
OUT=bench/results
RANGE="-2147483648:2147483647"

N=${N:-50000000}
DEPTH=${DEPTH:-4}
THREADS=${THREADS:-2}

command -v "$TIME" >/dev/null || { echo "need /usr/bin/time: sudo apt install time" >&2; exit 1; }
[ -x "$BIN" ] || { echo "build first: make" >&2; exit 1; }
mkdir -p "$OUT"

CSV="$OUT/memory.csv"
echo "backend,n,depth,threads,peak_rss_kb" > "$CSV"

for b in serial shared-memory threads pipes sockets; do
    args=(-b "$b" -n "$N" -s 1 -q --range "$RANGE")
    [ "$b" = "threads" ] && args+=(-t "$THREADS")
    case "$b" in shared-memory|pipes|sockets) args+=(-d "$DEPTH") ;; esac

    log=$("$TIME" -v "$BIN" "${args[@]}" 2>&1 >/dev/null)
    rss=$(printf '%s\n' "$log" | awk -F': ' '/Maximum resident set size/{print $2}')
    printf '%s,%s,%s,%s,%s\n' "$b" "$N" "$DEPTH" "$THREADS" "$rss" | tee -a "$CSV"
done
echo "wrote $CSV" >&2

# --- optional allocation-timeline profile (slow; MASSIF=1 to enable) ----
if [ "${MASSIF:-0}" = "1" ]; then
    command -v valgrind >/dev/null || { echo "need valgrind for MASSIF=1" >&2; exit 1; }
    MN=${MN:-5000000}

    # serial/threads allocate the array on the heap: default massif tracks it.
    valgrind --tool=massif --massif-out-file="$OUT/massif.serial.out" \
        "$BIN" -b serial -n "$MN" -s 1 -q --range "$RANGE" >/dev/null 2>&1
    echo "=== massif: serial (heap) ==="; ms_print "$OUT/massif.serial.out" | sed -n '1,32p'

    # shared-memory places the array in an mmap region: track pages, not heap.
    valgrind --tool=massif --pages-as-heap=yes --massif-out-file="$OUT/massif.shm.out" \
        "$BIN" -b shared-memory -n "$MN" -d "$DEPTH" -s 1 -q --range "$RANGE" >/dev/null 2>&1
    echo "=== massif: shared-memory (pages) ==="; ms_print "$OUT/massif.shm.out" | sed -n '1,32p'
fi
