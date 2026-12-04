# Head-to-head ranking: controlled algorithmic pilot (3.2.0 PR 4)

**Status:** scoped synthetic observations, not a released-package benchmark,
provider-equivalence result or proof of statistical representativeness.
The [sporting-policy reference](../reference/sporting-policy.md) defines the
model and correctness argument; the [provider record](provider-compatibility.md)
retains the independent domain expectations and unresolved external evidence.

## Research questions and hypotheses

A group-dependent criterion cannot safely serve as a pairwise comparator.
PR 4 instead freezes prefix groups and fills the mini-table slot by scanning
resolved matches once. Does this implementation preserve the specified
ordered partition under both final backends, and what is its incremental
cost when the new criterion is active?

The deliberately slow [reference test](../../tests/contracts/test_head_to_head.c)
refines a pairwise relation matrix and scans all fixtures separately for each
team when computing mini-table values. It is not the measured production
algorithm. Exact expectations are calculated from original score cells and
fixture identities, without reading production resolved outcomes or keys.
With six unique criteria, the number of ordered policies containing both
championship points and head-to-head is

```math
\sum_{j=2}^{6}\binom{4}{j-2}j!=1370.
```

The exhaustive test evaluates these orders with four award configurations
(3/1/0, 0/1/3, 1/1/1, 0/0/0), two total bases and both actual backends:
21,920 resolutions on the exhaustive fixture alone. Independent exact cases
and seeded generated schedules extend the coverage beyond that fixture.
This is exhaustive in criterion orders, not in scores, calendars or policies.

Hypotheses for the performance pilot: the prefix sort adds work, the
fixture scan depends on the partition, and the extra ranking-stage wrapper
allocation is one `uint32_t` per team for active non-first head-to-head.
The ratio to a scalar-only control measures the added criterion, while the
ratio of explicit scalar to legacy also captures the dual-total and key
construction costs. Neither ratio should be generalized to arbitrary league
sizes or tie distributions.

## Controlled workloads

The optional [native benchmark](../../benchmarks/head_to_head_compare.c)
constructs one deterministic directed single round robin of $N-1$ rounds.
Every score is FINAL, thresholds are 660/40, awards 3/1/0, bonuses and corrections
disabled, and no calendar generator is invoked. Team $i$ has a constant score
of `660 + 40*tier(i)` per round, with three regimes:

| Regime | Tier | Prefix groups (for tested sizes) |
| --- | --- | --- |
| Dense | 0 | One group of size N |
| Cohorts | `i % 4` | Four equally sized groups |
| Singletons | i | N groups of size 1 |

Because every team plays every other once, the rank of a team is one plus the
number of higher-tier teams. Wins are the number of lower-tier teams, draws
are the tier size minus one, losses are the number of higher-tier teams.
These are closed-form expectations, verified before measurement. Each regime
is deliberately constructed so the added mini-table cannot change final
sporting ranks. This isolates cost from differences in output. It does not
represent a historical tie distribution.

The experimental factors are the final backend (heapsort or AVL), regime,
team count, and policy:

| Policy | Resolution path and criteria |
| --- | --- |
| Legacy | Legacy API: points, intrinsic total, goal difference |
| Scalar | Explicit policy: points, intrinsic total, goal difference |
| H2H | Explicit policy: points, intrinsic total, head-to-head, goal difference |

The active head-to-head prefix sort is common to both final backends; AVL
is not used to construct the prefix. All modes use the same snapshot within
a workload, and the benchmark checks exact expected positions and W/D/L in
an untimed warm-up for each cell. A deterministic 64-bit checksum of ranked
rows is compared during all measured iterations; this is a regression
sentinel, not collision-free proof of equality.

## Execution protocol and provenance

Baseline: CRD commit `9c76b90476c9a1a6f4ea563fd53e4d63e6fa9c83`, exact tree
`5d558f13d91087990298cf3da619b6b6f7559795`, plus PR 4 source. Measured on
2026-12-04 in a shared Linux x86-64 container (kernel 6.18.64), AMD EPYC
9V74, five visible logical CPUs, GCC 14.2.0, CMake 3.31.6, Ninja, `-O3 -DNDEBUG`.
No CPU affinity, isolation, frequency control or cross-machine normalization.
No private data and no random seed are needed for these deterministic inputs.

Measured changed-source SHA-256 values:

| Path | SHA-256 |
| --- | --- |
| `native/src/resolution/season_resolution.c` | `c14ddb79ff410230c8754f4623ab71c3fc9940cea9ebbef2808aa162f9aca9aa` |
| `native/include/season_resolution.h` | `47806ee8ba9f852fe69fa1070f10fdd1a0d505fba0a24021ca919d51e98d01ef` |
| `benchmarks/head_to_head_compare.c` | `610cce04766be57beca96a54920a704a3fecabc4f0fb1885ba3773f1ccf0bd7f` |
| `benchmarks/CMakeLists.txt` | `9f49992830ff11474cbf33f766e01b79ce67b5d24e80259454741792859f51ef` |

Reproduce with separate ordinary and instrumented Release builds:

```sh
cmake -S . -B build-h2h-plain -G Ninja -DCMAKE_BUILD_TYPE=Release -DCRD_BUILD_BENCHMARKS=ON -DCRD_WARNINGS_AS_ERRORS=ON
cmake --build build-h2h-plain --parallel
cmake -S . -B build-h2h-profile -G Ninja -DCMAKE_BUILD_TYPE=Release -DCRD_BUILD_BENCHMARKS=ON -DCRD_RESEARCH_PROFILE=ON -DCRD_WARNINGS_AS_ERRORS=ON
cmake --build build-h2h-profile --parallel
mkdir -p research/output/h2h
for mode in plain profile; do
  for pair in '8 3000' '20 1000' '64 200'; do
    set -- $pair
    ./build-h2h-$mode/crd-head-to-head-compare "$1" 6 "$2" > "research/output/h2h/$mode-$1.csv"
  done
  { head -n 1 "research/output/h2h/$mode-8.csv"; for n in 8 20 64; do tail -n +2 "research/output/h2h/$mode-$n.csv"; done; } > "research/output/h2h/$mode.csv"
  python3 research/tools/summarize_head_to_head.py "research/output/h2h/$mode.csv" > "research/output/h2h/$mode-summary.csv"
done
```

For Windows, use the equivalent executable and commands in UCRT64; do not
compare those absolute timings with this Linux pilot. Do not overwrite the
frozen result files when repeating the experiment.

There are six sequential blocks per size and regime. Each block contains
all six backend/policy cells, cyclically rotated so every cell occurs once
in every position over six blocks. Each cell repeats a full resolution,
checksum read and destruction 3,000, 1,000 or 200 times at N=8,20,64
respectively. The snapshot is constructed outside timing. The ordinary
build records monotonic elapsed and process CPU time per cell. The separate
instrumented build additionally records the ranking region's elapsed/CPU
seconds, allocation-wrapper call count and cumulative requested bytes. The
ranking region includes prefix preprocessing, key allocation, final sorting
and shared-rank assignment; it is not the time of the fixture scan alone.
Instrumentation adds overhead: never pool its timings with ordinary ones.

The unit of replication is a block, not each inner iteration. The
[summary tool](../../research/tools/summarize_head_to_head.py) rejects missing
cells, duplicate cells, mixed instrumentation, checksum mismatches and
unmatched iteration counts; it reports paired medians and ranges. Ratios are
computed within the same size, regime, backend and block before aggregation.
Six blocks in a shared container do not justify independent-sample confidence
intervals, p-values or claims about a population of leagues.

## Observed results

Raw evidence: [ordinary CSV](../../research/results/3.2.0/head-to-head-plain-pilot.csv)
and [instrumented CSV](../../research/results/3.2.0/head-to-head-profile-pilot.csv).
Each has 324 rows and 453,600 measured resolutions; total 648 rows and
907,200 resolutions, plus untimed warm-ups. All cells produced matching
checksums within their workload. SHA-256:

- Ordinary: `8ee58d39eaef4081bdb0b5b1fd0d3276e56da57a26a9c49088e646f3ea4cbce1`.
- Instrumented: `1296d0ffeeb7dcf09b4cc9b8dc1902ed14b024c8697d460515ce6bcde3211601`.

The ordinary-build end-to-end ratio below is median(H2H wall / scalar wall)
over the six matched blocks. Ratios above 1 indicate additional elapsed
cost, not a loss of sporting correctness. Values rounded to three decimals.

| Teams | Regime | Heapsort | AVL |
| ---: | --- | ---: | ---: |
| 8 | Dense | 1.165 | 1.090 |
| 8 | Cohorts | 1.174 | 1.106 |
| 8 | Singletons | 1.089 | 1.036 |
| 20 | Dense | 1.126 | 1.089 |
| 20 | Cohorts | 1.067 | 1.054 |
| 20 | Singletons | 1.077 | 1.073 |
| 64 | Dense | 1.100 | 1.059 |
| 64 | Cohorts | 1.042 | 1.044 |
| 64 | Singletons | 1.030 | 1.007 |

Across these 18 cells the median added elapsed cost is approximately
0.7–17.4%; individual block ratios range from approximately 0.673 to 1.780.
This variation matters. It would be inappropriate to rank backends by
these relative ratios, infer universal speedups, or interpret a ratio below
one as proof that the added work is free. Absolute and scalar/legacy values
are retained in the raw files and reproducible summary.

The instrumented ranking-stage allocation differences between H2H and scalar
were exactly one wrapper call and 32, 80 or 256 requested bytes per resolution
at 8, 20 or 64 teams, across both backends and all regimes. This is consistent
with a single `uint32_t` group map, not a measurement of peak RSS, allocator
metadata or total process memory. The instrumented ranking-stage median
H2H/scalar ratios at N=64 were:

| Regime | Heapsort | AVL |
| --- | ---: | ---: |
| Dense | 3.491 | 1.295 |
| Cohorts | 2.948 | 1.254 |
| Singletons | 1.908 | 1.121 |

A large relative increase in a short ranking region can coexist with a much
smaller end-to-end increase because scoring and result construction dominate
some workloads. These ratios reflect the combined ranking region, including
instrumentation and both sorts. They do not measure theoretical asymptotic
complexity, or demonstrate that one final backend is absolutely faster.

## Limitations and follow-up

This pilot varies only size and deliberately controlled tie regimes on a
fixed single-round-robin schedule. It does not model actual provider settings,
measure calendar generation, repeated Monte Carlo calls or distributions of
real-world ties. The large synthetic sizes are C API stress workloads, not
supported FDS league sizes. Snapshot construction, candidate validation and
external transport are excluded from the measured loop. Wrapper requested
bytes are cumulative and do not capture peak memory. A more rigorous PR 7
experiment should add matched realistic, partial-season and repeated-schedule
workloads, policy-dependent rank displacement, multiple independent runs,
platform metadata, and where justified whole-process heap profiling. Preserve
these pilot records rather than silently replacing them with later results.

PR 7 extends this controlled design to repeated scheduling cycles and
completed-cycle prefixes. Its new raw observations and separate policy
sensitivity study are in the [PR 7 report](policy-experiment.md). The PR 4
observations and source identities above remain unchanged.
