# Geometry, execution and storage

## Contract

The CSV dialect is exactly five unquoted numeric fields, headed `id,time_ms,lon,lat,value`. IDs are unique unsigned 64-bit integers. Timestamps are signed 64-bit milliseconds, excluding `INT64_MAX` which is the open-end sentinel. Longitude comes first and lies in [−180, 180]. Latitude lies in [−90, 90]. Measurements must be finite. The CLI emits IDs and timestamps as strings to preserve integers in JavaScript.

A filter accepts `from <= time_ms < until` and `minimum <= value <= maximum`. Adjacent time windows never double-count a boundary event. The radius is inclusive, and k must be positive. A kNN result contains up to k eligible rows in ascending order of squared chord then ID. The radius query is independent.

## Why the lower bound works

For longitude λ and latitude φ in radians, map a point to

~~~text
u = (cos φ cos λ, cos φ sin λ, sin φ)
d² = ||u − v||² = 2 − 2 cos θ = 4 sin²(θ/2)
distance = 2R asin(min(1, sqrt(d²)/2)), R = 6371.0088 km
~~~

For θ in [0, π], the order is monotone. Each node stores a Cartesian bounding box. Clamp each coordinate of the query to its interval. The sum of squared differences is a lower bound because the box contains every point in that subtree. The closest box point need not be on the sphere. Choosing the more distant endpoint in each dimension gives an upper bound. Both bounds can be loose.

The best-first search uses a min-heap of node bounds and a max-heap of at most k candidate tuples. Discard a subtree only when its bound is **strictly greater** than the current kth squared chord. An equal-distance point could still have a smaller ID. If the minimum remaining bound is too large, every remaining subtree can be skipped.

The count path uses a depth-first traversal. A time or value disjunction excludes a node. An insufficient radius excludes it by the lower bound. When both scalar intervals fit and the upper distance is within the radius, the entire subtree contributes its count without evaluating individual points. Partial coverage descends. Leaf comparisons and bounds use the same conversion to km.

**Numerical limits.** Exact means exhaustive-equivalent under this floating-point spherical model. Equal computed chords break ties by ID. Mathematical ties represented by different rounded chords can order differently. Near antipodes the conversion loses precision. Longitudes ±180° share an explicit vector, and the poles ignore longitude. An earlier build used sin(π) on two execution paths and lost an identical point at zero radius. The regression lives in [edge_cases](../tests/test_index.cpp).

## Layout and plans

A build picks the widest XYZ axis or a normalized time span, then selects the median with ID as the final tie breaker. The time spread score is `2 × time_weight × local_span / global_span`, with a zero score for constant timestamps. Span subtraction uses unsigned arithmetic before conversion to avoid signed overflow. The weight affects layout only. Time never contributes to spatial distance.

A node stores a contiguous row range and its right-child offset. The left child is the next node. The primary tree physically partitions the rows. The optional spatial tree partitions 32-bit offsets into that same array. An extra timestamp column and time-sorted offsets allow two binary searches for the time window cardinality. No second copy of the full point payload is needed.

| Plan | Default trigger in order | Cost to watch |
|---|---|---|
| `time_slice` | ≤512 eligible by time | Indirect random reads |
| `spatial` | At least 25% of all rows | Time can be interleaved at leaves |
| `hybrid` | Remaining windows | More overlapping spatial bounds |

These thresholds are heuristics chosen after initial runs. They are configurable through `Policy`. They ignore k, magnitude distribution and spatial skew. The policy is used only for kNN. A plain `Index` avoids both secondary views. A `Catalog` requires a positive primary time weight.

`work.filtered + work.outside + work.summarized + work.inspected == size()` for each successful query. The classes are disjoint. A leaf row rejected by a scalar test is inspected, while an entire rejected subtree contributes to filtered. A row counted in distances is already included in inspected.

Build uses O(n) storage and O(n log n) expected time for fixed positive leaf size. The balanced tree gives logarithmic recursion depth. The sequential time slice costs O(log n + m log(k+1)) for m eligible by time. An adversarial kNN query may traverse every node and use O(n) frontier space, with O(n log n) worst-case heap work. A count may inspect every row. No sublinear worst-case guarantee is assumed.

## Snapshot v1

All fields are little-endian. Doubles are IEEE 754 binary64. The file contains no native struct padding and no serialized pointers.

| Offset | Bytes | Meaning |
|---:|---:|---|
| 0 | 8 | ASCII `MRDN0001` |
| 8 | 4 | Unsigned event count n |
| 12 | 4 | Maximum leaf size |
| 16 | 8 | Time weight |
| 24 | 40n | Rows in leaf order. ID, time, longitude, latitude, value |
| 24 + 40n | 4 | IEEE CRC32 over bytes [8, 24 + 40n) |

The parser rejects inconsistent lengths before reserving the row array. It validates the checksum, IDs, coordinates, values and parameters. A snapshot stores the leaf partition order. On load, median split sizes determine all child ranges. Bounds are rebuilt bottom-up, so the reader does not trust external offsets or floating-point summaries. Restoring bounds is O(n). Sorting IDs for uniqueness still costs O(n log n). Enabling the optional catalog rebuilds its secondary views.

CRC32 is for accidental corruption. Keep the original CSV, use trusted files and allow room for transient buffers. `save` directly writes the requested path and provides no crash-atomic replacement guarantee. The CLI refuses to overwrite an existing snapshot.
