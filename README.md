# Meridian Index

[![CI](https://github.com/Okhffrdsdvbb/meridian-index/actions/workflows/ci.yml/badge.svg)](https://github.com/Okhffrdsdvbb/meridian-index/actions/workflows/ci.yml)
[中文说明](docs/zh.md) · [Design](docs/design.md) · [Experiments](bench/README.md) · [Data sources](demo/assets/SOURCES.md)

**Find the closest events on Earth within a time window.** Meridian is a C++20 library and CLI for exact spherical nearest neighbors and radius counts. A local map shows which parts of the index a query could skip.

Ask for the nearest five earthquakes in one hour, then change the window to a year. With the bundled 2024 catalog, the first query is usually a short scan. The second can skip entire spatial subtrees. Each answer reports the plan, rows inspected and point distances evaluated.

![The offline explorer querying 24,954 USGS earthquake events](docs/explorer.png)

## Try the map offline

[Download the single HTML file](https://github.com/Okhffrdsdvbb/meridian-index/releases/latest/download/meridian-offline.html) and open it in a modern browser. It runs the same C++ index compiled to WebAssembly. The data, land outlines and query engine are embedded. No server or package installation is needed. [Build and verify the bundle](docs/browser.md).

Start with **Date line → Year** and look for 1,555 events inside the circle. Switch to **1 h**. The nearest-neighbor plan changes from `spatial` to `time_slice`.

## Build the native version

The library uses the C++ standard library. The map and independent reference tests use Python 3.10+ with no pip installs. A frozen catalog and land outlines are included.

~~~sh
git clone https://github.com/Okhffrdsdvbb/meridian-index.git
cd meridian-index
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
python demo/server.py
~~~

Open [127.0.0.1:8765](http://127.0.0.1:8765). Move the center, change the time window and compare the inspected row count. The circle controls only the radius count. The nearest five can be farther away. On Windows with MinGW, add `-G Ninja` to the first CMake command. Linux distributions that name the interpreter `python3` can use that command.

## Check a date-line query

~~~sh
./build/meridian build examples/dateline.csv build/example.mri 2
./build/meridian knn build/example.mri 180 0 2 10 30
./build/meridian count build/example.mri 180 0 40 10 30
~~~

Expected neighbors are IDs **5** and **9**, approximately 11.12 and 33.36 km away on opposite sides of the date line. ID 13 is closer but arrives at time 30, the exclusive upper bound. The count is **2**. With a multi-configuration generator the executable is in `build/Release`.

For repeated queries, keep the index open and ask the planner to choose an access path.

~~~sh
printf 'knn 180 0 2 10 30\ncount 180 0 40 10 30\n' | ./build/meridian auto build/example.mri
~~~

The [public header](include/meridian/index.hpp) also supports embedding the index directly. Indexes are immutable and allow concurrent readers.

## When does an extra index pay off?

On one Windows laptop, the following **median microseconds per k=10 query** came from 1,000,000 synthetic points. A strong baseline scans only the requested time slice and precomputes coordinates. Every timed answer was compared with that baseline. [Raw samples summarized by workload](bench/results/million.csv) · [Reproduction and limitations](bench/README.md)

| UTC window | Time scan | Spatial | Hybrid | Adaptive |
|---|---:|---:|---:|---:|
| 1 hour | **2.8** | 793.4 | 49.8 | 4.5 |
| 1 day | 7.4 | 24.7 | 2.6 | **2.3** |
| 30 days | 216.0 | 3.4 | **2.8** | 3.3 |
| Full year | 4,386.9 | **6.2** | 19.2 | 6.8 |

The adaptive catalog takes about 88.3 MiB of logical payload versus 67.0 MiB for one tree. On narrow windows its indirect row access loses to the contiguous scan. The [USGS experiment](bench/results/usgs.csv) shows a different crossover point. Timings exclude loading, HTTP and rendering.

## How it works

- Project lon/lat to unit vectors. Squared chord length preserves spherical distance order, including across the antimeridian.
- Store a median-split tree in preorder. Each node bounds three coordinates, time and a numeric measurement.
- Visit lower bounds in ascending order for kNN. Count a subtree in one step when its upper bound and scalar ranges fit.
- Optionally add a sorted time column and spatial permutation over the same rows. The planner uses exact time cardinality to pick an access path.
- Save ordered leaves in a versioned, CRC-checked snapshot. Rebuild derived bounds on load.

See [geometry, format, complexity and failure modes](docs/design.md). The model is a sphere. It ignores altitude, ellipsoid flattening, depth and location uncertainty. The index is in memory, batch-built, and designed for experiments on static point catalogs. It does not implement transactions, live updates or routing.

## Verification and attribution

Tests include exact ordered-ID comparisons, a separate Python haversine oracle, corrupted snapshots, concurrent readers and HTTP requests against the frozen data. The CI workflow also exercises Clang sanitizers. [Flatbush](https://github.com/mourner/flatbush) and [GeoFlatbush](https://github.com/mourner/geoflatbush) are useful comparison designs. Meridian uses its own median partitions, Cartesian bounds and time planner.

This implementation and its documentation were developed with OpenAI Codex. Experiments include the scripts and observed results. The [data credits](demo/assets/SOURCES.md) apply separately to USGS and Natural Earth material.
