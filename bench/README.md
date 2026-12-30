# Experiment protocol

[Million-point CSV](results/million.csv) · [USGS CSV](results/usgs.csv) · [Catalog manifest](results/usgs.json)

![Median query time by plan on synthetic data](../docs/latency.svg)

## Reproduce

Build in Release mode using the [root instructions](../README.md). These commands need no network connection.

~~~sh
python -c "import gzip,pathlib; pathlib.Path('build/usgs.csv').write_bytes(gzip.decompress(pathlib.Path('demo/assets/usgs.csv.gz').read_bytes()))"
./build/meridian-bench --csv build/usgs.csv 1000 5 > build/usgs-times.csv
./build/meridian-bench --synthetic 1000000 400 5 > build/million-times.csv
~~~

To request a new catalog, run `python tools/fetch_usgs.py`. The service may revise individual events. The [frozen extraction](../demo/assets/SOURCES.md) is the input for the reported measurements. The plotting script `python tools/plot_benchmark.py` reads the published CSV and recreates the figure.

## Workload

- Intel Core i7-14650HX, Windows 11 x86-64, 16 GB installed, MinGW GCC 15.2.0, CMake Release, Ninja. One query thread, ordinary desktop scheduler, no core pinning or machine isolation.
- Synthetic generator seed 461. Uniform positions on a sphere, independent uniform UTC timestamps in 2024. The other dataset is 24,954 ComCat events with magnitude ≥2.5. Real locations are highly clustered.
- Query seed 2027. Uniform sphere centers and uniform valid start times for each window in 2024. Every query asks for 10 nearest events without a value restriction. One month means 30 days. A full year is 366 days. Many one-hour queries on the real catalog return fewer than ten hits.
- 8 warm-up queries per window, followed by 400 synthetic or 1,000 real queries. Repeat each query 5 times. Rotate execution order. Report nearest-rank percentiles over all timed calls, including repeated warm-cache trials. These samples are correlated. The experiment estimates in-process latency on this host, with no confidence claim across machines.
- The baseline sorts by timestamp, preprojects vectors and uses two binary searches, a contiguous scan and a bounded heap. Each tree has a 32-row leaf limit. Spatial uses weight 0, hybrid uses weight 1. Adaptive includes both searches for the exact time cardinality and uses indirect access for spatial and narrow scans.
- Timings cover queries returning materialized hits. The harness compares result length, ordered IDs and distances for **every** call outside the timing interval. An independent latitude/longitude oracle is in the correctness suite. Build time is one cold construction per plan, including input copies where required. Payload counts logical elements. It excludes allocator headroom, input, temporary scratch space, process overhead and stack.

## What changed after measuring

A pilot with query seed 907 showed that the pure spatial tree visited many leaves on short windows. Its time ranges overlapped nearly every query. This motivated a second view with time-aware splits and a fallback for very small time slices. The table and CSV use a different query seed. Dataset distributions are shared with the pilot, so the thresholds are not independently validated on new domains.

| Workload | Time scan p50 | Adaptive p50 | Adaptive p95 | Mean rows inspected by adaptive |
|---|---:|---:|---:|---:|
| Synthetic, 1 h | 2.8 µs | 4.5 µs | 9.6 µs | 113.1 |
| Synthetic, 1 d | 7.4 µs | 2.3 µs | 9.2 µs | 348.7 |
| Synthetic, 30 d | 216.0 µs | 3.3 µs | 9.5 µs | 180.8 |
| Synthetic, 366 d | 4,386.9 µs | 6.8 µs | 11.8 µs | 77.6 |
| USGS, 1 h | 0.5 µs | 0.5 µs | 1.9 µs | 2.8 |
| USGS, 1 d | 1.0 µs | 1.0 µs | 3.2 µs | 67.5 |
| USGS, 30 d | 5.9 µs | 1.4 µs | 3.6 µs | 144.4 |
| USGS, 366 d | 52.6 µs | 1.6 µs | 4.9 µs | 86.2 |

On the million-row hour slice the contiguous scan is faster. It touches the same number of rows but enjoys sequential reads. On the full year the spatial-only tree avoids both planner overhead and one level of indirection. Small latency differences can be scheduler noise. A workload consisting entirely of either case may be better served by a single access path.

The extra views cost about 21.3 MiB over a single tree at a million rows. On this run building the adaptive catalog took 670 ms, compared with 356 ms for the hybrid tree. For one-off queries the load and build costs dominate. Use a persistent process for the map or a batch stream.

This benchmark does not compare against PostGIS, alternative storage engines, or network APIs. Time alone does not explain pruning. Inspect `mean_inspected` and `mean_distances` alongside latency. In a new domain, vary the magnitude threshold, query k and local spatial clustering before changing the policy.
