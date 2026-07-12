# Machine specification

The benchmark numbers in this repository were taken on the machine below. Record
the same fields when you re-run on other hardware, so a reader can weigh the
results against the environment that produced them. Regenerate the raw facts with:

```
uname -a
lscpu
nproc
free -h
cc --version
cat /etc/os-release
```

## Reference environment

| Field | Value |
|-------|-------|
| CPU | 13th Gen Intel Core i7-13620H |
| Physical cores | 8 |
| Logical CPUs | 16 (2 threads per core, SMT on) |
| L1d / L2 / L3 cache | 384 KiB / 10 MiB / 24 MiB |
| RAM | 7.6 GiB total, ~6.8 GiB available |
| Swap | 2.0 GiB |
| OS | Ubuntu 24.04.4 LTS (Noble) |
| Kernel | 6.6.87.2-microsoft-standard-WSL2 |
| Host | WSL2 on Windows, Hyper-V (`hypervisor` flag set) |
| Compiler | gcc 13.3.0 |

## Benchmark configuration

| Parameter | Value |
|-----------|-------|
| Generator seed | 1 (splitmix64, deterministic) |
| Value range | full signed, `-2147483648:2147483647` |
| Runs per point | 5 (reported as median; band spans min..max) |
| time_vs_n sizes | 1M, 2M, 5M, 10M, 20M, 50M, 100M |
| Parallelism sweep N | 50M |
| Threads sweep | 1, 2, 4, 8, 16 |
| Depth sweep | 0, 1, 2, 3, 4, 5, 6 |

## Notes on this environment

The host runs under WSL2, so a Hyper-V scheduler sits between the benchmark and
the physical cores, and the hybrid P-core/E-core layout of the i7-13620H is
presented to Linux as 16 uniform logical CPUs. Both add run-to-run variance: the
process backends showed up to ~30% spread between the fastest and slowest of five
runs, against ~10% for the serial and threads backends. Reporting the median over
five runs absorbs most of that noise; treat sub-10% differences between backends
as within measurement error.

The 7.6 GiB memory limit is a WSL default (half of host RAM). One array of 100M
`int` occupies 400 MB; the shared-memory backend holds a second copy in its mmap
region, and the pipe/socket backends allocate transfer and reply buffers, so peak
resident memory reaches ~800 MB at 100M elements. Raise the limit in
`%UserProfile%\.wslconfig` on the Windows side if you push N higher.

To pin the exact source state a result came from, record the commit alongside the
CSVs:

```
git rev-parse --short HEAD
```
