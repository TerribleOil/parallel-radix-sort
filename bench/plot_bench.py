#!/usr/bin/env python3
"""Render summary figures from the radix sort benchmark CSVs.

Consumes the two files written by run_bench.sh (schema:
backend,n,threads,depth,seed,run,time_sec,peak_rss_kb) and produces:

  scaling_vs_n.png       wall time and throughput as N grows, all backends
  scaling_vs_parallelism.png  speedup vs the parallelism knob at a fixed N

Each curve is the per-point median over the runs; the shaded band spans the
run-to-run min..max, so measurement noise stays visible. Usage:

  python3 bench/plot_bench.py \
      --time-vs-n bench/results/time_vs_n.csv \
      --parallelism bench/results/time_vs_parallelism.csv \
      --outdir bench/results
"""

import argparse
import os

import matplotlib
matplotlib.use("Agg")  # headless: write files, open no window
import matplotlib.pyplot as plt
import pandas as pd

# Stable per-backend style so a backend looks identical across every panel.
STYLE = {
    "serial":        ("#555555", "o"),
    "shared-memory": ("#1b9e77", "s"),
    "threads":       ("#d95f02", "X"),
    "pipes":         ("#7570b3", "^"),
    "sockets":       ("#e7298a", "D"),
}
FORK_BACKENDS = ["shared-memory", "pipes", "sockets"]


def summarize(df, keys):
    """Median / min / max of time_sec over the runs, plus derived throughput."""
    g = df.groupby(keys, as_index=False).agg(
        t=("time_sec", "median"),
        tmin=("time_sec", "min"),
        tmax=("time_sec", "max"),
        n=("n", "first"),
    )
    g["mps"] = g["n"] / g["t"] / 1e6
    return g


def plot_scaling_vs_n(df, outpath):
    fig, (ax_t, ax_m) = plt.subplots(1, 2, figsize=(12, 5))

    for backend, (color, marker) in STYLE.items():
        sub = df[df.backend == backend]
        if sub.empty:
            continue
        g = summarize(sub, ["backend", "n"]).sort_values("n")
        ax_t.fill_between(g.n, g.tmin, g.tmax, color=color, alpha=0.15)
        ax_t.plot(g.n, g.t, color=color, marker=marker, label=backend)
        ax_m.plot(g.n, g.mps, color=color, marker=marker, label=backend)

    ax_t.set_xscale("log"); ax_t.set_yscale("log")
    ax_t.set_xlabel("elements (N)"); ax_t.set_ylabel("wall time (s), median")
    ax_t.set_title("Sort time vs N (log-log)")
    ax_t.grid(True, which="both", alpha=0.3)

    ax_m.set_xscale("log")
    ax_m.set_xlabel("elements (N)"); ax_m.set_ylabel("throughput (M elements/s)")
    ax_m.set_title("Throughput vs N")
    ax_m.grid(True, which="both", alpha=0.3)
    ax_m.legend(title="backend", fontsize=9)

    fig.suptitle("Radix sort: scaling with input size", fontsize=13)
    fig.tight_layout()
    fig.savefig(outpath, dpi=150)
    plt.close(fig)
    return outpath


def plot_scaling_vs_parallelism(df, serial_baseline, n_fixed, outpath):
    fig, (ax_thr, ax_fork) = plt.subplots(1, 2, figsize=(12, 5))

    # threads backend: speedup vs worker budget
    sub = df[df.backend == "threads"]
    if not sub.empty:
        g = summarize(sub, ["threads"]).sort_values("threads")
        color, marker = STYLE["threads"]
        speedup = serial_baseline / g.t
        ax_thr.plot(g.threads, speedup, color=color, marker=marker, label="threads")
        ax_thr.axhline(1.0, color="gray", ls=":", alpha=0.6, label="serial")
        # Linear ideal (speedup == workers) reaches 16x here; annotate rather
        # than draw it, so the actual curve's shape stays readable.
        ax_thr.annotate("linear ideal off-scale\n(16x at 16 threads)",
                        xy=(0.5, 0.92), xycoords="axes fraction",
                        fontsize=8, color="gray", ha="left", va="top")
    ax_thr.set_xscale("log", base=2)
    ax_thr.set_ylim(0.8, 1.6)
    ax_thr.set_xlabel("worker budget (threads)")
    ax_thr.set_ylabel(f"speedup over serial (N={n_fixed:,})")
    ax_thr.set_title("Threads backend: speedup vs workers")
    ax_thr.grid(True, which="both", alpha=0.3)
    ax_thr.legend(fontsize=9, loc="lower left")

    # fork-tree backends: speedup vs recursion depth
    for backend in FORK_BACKENDS:
        sub = df[df.backend == backend]
        if sub.empty:
            continue
        g = summarize(sub, ["depth"]).sort_values("depth")
        color, marker = STYLE[backend]
        ax_fork.plot(g.depth, serial_baseline / g.t, color=color, marker=marker, label=backend)
    ax_fork.axhline(8.0, color="gray", ls="--", alpha=0.5, label="8 physical cores")
    ax_fork.axhline(1.0, color="gray", ls=":", alpha=0.6, label="serial")
    ax_fork.set_xlabel("recursion depth (leaf workers = 2^depth)")
    ax_fork.set_ylabel(f"speedup over serial (N={n_fixed:,})")
    ax_fork.set_title("Fork-tree backends: speedup vs depth")
    ax_fork.grid(True, alpha=0.3)
    ax_fork.legend(fontsize=9)

    fig.suptitle("Radix sort: scaling with parallelism", fontsize=13)
    fig.tight_layout()
    fig.savefig(outpath, dpi=150)
    plt.close(fig)
    return outpath


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--time-vs-n", default="bench/results/time_vs_n.csv")
    ap.add_argument("--parallelism", default="bench/results/time_vs_parallelism.csv")
    ap.add_argument("--outdir", default="bench/results")
    ap.add_argument("--n-fixed", type=int, default=50_000_000,
                    help="N at which the parallelism sweep was taken")
    args = ap.parse_args()

    os.makedirs(args.outdir, exist_ok=True)
    n_df = pd.read_csv(args.time_vs_n)
    p_df = pd.read_csv(args.parallelism)

    # Serial baseline for the speedup axis: median serial time at the sweep's N.
    serial_at_n = n_df[(n_df.backend == "serial") & (n_df.n == args.n_fixed)]
    if serial_at_n.empty:
        raise SystemExit(f"no serial row at N={args.n_fixed} in {args.time_vs_n}")
    serial_baseline = serial_at_n["time_sec"].median()

    out1 = plot_scaling_vs_n(n_df, os.path.join(args.outdir, "scaling_vs_n.png"))
    out2 = plot_scaling_vs_parallelism(
        p_df, serial_baseline, args.n_fixed,
        os.path.join(args.outdir, "scaling_vs_parallelism.png"))
    print(f"wrote {out1}\nwrote {out2}")


if __name__ == "__main__":
    main()
