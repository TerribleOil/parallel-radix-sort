#!/usr/bin/env bash
#
# Drive the benchmark harness over two slices and write CSV under bench/results:
#   time_vs_n.csv            wall time as N grows, each backend at a good config
#   time_vs_parallelism.csv  wall time vs the parallelism knob at a fixed N
#
# Heavy; launched by hand. Record the environment in MACHINE.md alongside the
# results. Both files share the schema emitted by bench_sort:
#   backend,n,threads,depth,seed,run,time_sec,peak_rss_kb
#
# Knobs below are calibrated for a 16-logical-CPU machine; adjust NS / *_SWEEP
# and RUNS to taste. Rough wall time on such a machine is ~15 minutes.

set -euo pipefail

BIN=./build/bench_sort
OUT=bench/results
mkdir -p "$OUT"

[ -x "$BIN" ] || { echo "build first: make bench" >&2; exit 1; }

# --- parameters ---------------------------------------------------------
SEED=1
RUNS=5
RANGE="-2147483648:2147483647"   # full signed range exercises the sign path

NS="1000000 2000000 5000000 10000000 20000000 50000000 100000000"
N_FIXED=50000000                 # operating point for the parallelism sweeps

# Representative per-backend parallelism for the time-vs-N slice, taken from the
# calibration probe: the fork tree peaks near depth 4, the threads backend near
# 2 workers. Each backend is shown at roughly its best so the comparison is fair.
DEPTH_BEST=4
THREADS_BEST=2

THREAD_SWEEP="1 2 4 8 16"        # threads backend
DEPTH_SWEEP="0 1 2 3 4 5 6"      # fork-tree backends

BACKENDS="serial shared-memory threads pipes sockets"
FORK_BACKENDS="shared-memory pipes sockets"

is_fork() { case " $FORK_BACKENDS " in *" $1 "*) return 0 ;; *) return 1 ;; esac; }

# --- slice 1: time vs N -------------------------------------------------
N_CSV="$OUT/time_vs_n.csv"
"$BIN" --header > "$N_CSV"
for b in $BACKENDS; do
    for n in $NS; do
        if [ "$b" = "threads" ]; then
            "$BIN" -b "$b" -n "$n" -t "$THREADS_BEST" -s "$SEED" -r "$RUNS" --range "$RANGE" >> "$N_CSV"
        elif is_fork "$b"; then
            "$BIN" -b "$b" -n "$n" -d "$DEPTH_BEST" -s "$SEED" -r "$RUNS" --range "$RANGE" >> "$N_CSV"
        else
            "$BIN" -b "$b" -n "$n" -s "$SEED" -r "$RUNS" --range "$RANGE" >> "$N_CSV"
        fi
        echo "  time_vs_n: $b n=$n" >&2
    done
done

# --- slice 2: time vs parallelism (fixed N) -----------------------------
P_CSV="$OUT/time_vs_parallelism.csv"
"$BIN" --header > "$P_CSV"
for t in $THREAD_SWEEP; do
    "$BIN" -b threads -n "$N_FIXED" -t "$t" -s "$SEED" -r "$RUNS" --range "$RANGE" >> "$P_CSV"
    echo "  time_vs_parallelism: threads t=$t" >&2
done
for b in $FORK_BACKENDS; do
    for d in $DEPTH_SWEEP; do
        "$BIN" -b "$b" -n "$N_FIXED" -d "$d" -s "$SEED" -r "$RUNS" --range "$RANGE" >> "$P_CSV"
        echo "  time_vs_parallelism: $b d=$d" >&2
    done
done

echo "wrote $N_CSV and $P_CSV" >&2
