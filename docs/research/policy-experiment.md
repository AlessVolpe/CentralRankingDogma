# Sporting-policy sensitivity: paired calendar experiments (3.2.0 PR 7)

**Status:** synthetic pilot and independent native verification, not a
provider-equivalence study or inference about a population of leagues.
The native package version remains 3.1.4 until release closure.

## Research question and design

How does the sensitivity of championship outcomes to fixture assignment
change when sporting policies change? Within the specified counterfactual
model, hold team-by-day performances, original directed calendar, match
rules, evaluated scope and generator configuration fixed. Vary only the
ordered sporting policy. Every arm resolves its own original baseline;
never use one arm's standings as another arm's baseline. The independent
reference implementation is research-only, not an alternative production
sporting resolver or an FDS integration dependency.

The five predeclared arms are:

| Arm | Awards (W/D/L) | Criteria in order | Total basis | Head-to-head scope |
| --- | --- | --- | --- | --- |
| A: `scalar_intrinsic` | 3/1/0 | Points, fantasy, GD | Intrinsic | Resolved rounds (unused) |
| B: `scalar_adjusted` | 3/1/0 | Points, fantasy, GD | Home-adjusted | Resolved rounds (unused) |
| C: `h2h_resolved` | 3/1/0 | Points, H2H, fantasy, GD | Home-adjusted | Resolved rounds |
| D: `h2h_completed` | 3/1/0 | Points, H2H, fantasy, GD | Home-adjusted | Completed season only |
| E: `reverse_completed` | 0/1/3 | Points, H2H, fantasy, GD | Home-adjusted | Completed season only |

D and E use candidate provider-style policies, not independently certified
provider settings. The input generator [policy_pilot.py](../../research/tools/policy_pilot.py)
constructs three directed scheduling cycles with alternating pair orientation
for 8, 10 and 12 teams (21, 27 and 33 scheduled rounds). Full seasons are
FINAL; prefixes evaluate 10, 12 and 14 rounds respectively, with explicit
pending gaps and some later FINAL cells. Synthetic raw scores are an integer
modular function of team and mapped round; the design is deliberately not
calibrated to real score distributions. Rules use thresholds 660/40, home
bonus 20 with final-cycle exclusion, inclusive victory gap 5 and draw gap 30,
with both below-threshold correction flags disabled. All values are tenths.

The primary matrix has 18 cells: three sizes, two scopes, seeds 1301, 2027
and 5489, 32 attempts/accepted draws per cell, independent recombination,
32 moves per draw, three-round search enabled with four restarts and a 4000
node limit, heapsort. All generator values are explicit. Additional controls:
for ten teams and seed 1301, both scopes use AVL on the same recombination
sequence; both scopes also use shuffle/chain with warm-up 8 and thinning 4.
These four cells are separately labelled. They are not independent primary
replications or a comparison isolating sampler mode (method and mode both
change in the chain control). The matrix keeps duplicates if they occur;
no unique-only filtering. The runner rejects incomplete batches, even
otherwise valid budget-limited or cancelled results, and nonempty scope is
required. It is intentionally bounded to 256 draws per seed because ordinal
reconstruction through the CLI repeats earlier generator steps.

## Independent verification and provenance

[policy_experiment.py](../../research/tools/policy_experiment.py) captures
wire 2.0 requests, generated-calendar responses, successful simulation
responses and observation CSVs. It validates the request/response schemas,
requires a single exact engine identity and complete explicit configuration,
and compares native effective rules and policy against the requested values.
All raw artifacts are bound to a versioned manifest by SHA-256. The manifest
records the actual executable hash, engine ID/version, declared source
revision/tree and build description, platform, Python version, capture-tool
and schema hashes, and canonical JSON competition identity. Source labels
are declarations, not binary attestation. SHA-256 provides integrity relative
to the retained digest, not a signature or proof of authenticity.

For every attempt ordinal it obtains a full directed calendar and validates
perfect matchings, mapped days, unique first-cycle opponents, periodicity and
exact source directed pair counts. It independently computes the unordered
calendar fingerprint and the evaluated directed prefix fingerprint. Prefix
uniqueness is checked using exact tuples, not fingerprint equality alone.
The native batch does not export its full internal schedule for each draw:
matching ordinals, deterministic replay, matching evaluated fingerprints,
all oracle row values and generator diagnostics support pairing. This is not
a collision-proof proof of the batch's internal calendar identity. Full
reconstructed calendars and canonical SHA-256 values are retained in the
supplementary archive.

The reference scorer uses integer threshold arithmetic and independently
applies the two optional corrections. The ranking oracle uses explicit
successive tied groups and separate per-team direct-encounter scans, unlike
the production prefix/key algorithm. Each native baseline and CSV row is
checked against this oracle, including ranks, championship points, both
fantasy totals, selected total, GF/GA and goal difference. Independent
population variance, means, first-place counts and complete rank frequencies
are recomputed and compared with both native statistical views. JSON numbers
are compared with a declared tolerance (relative 1e-10, absolute 1e-7) only
for floating-point summaries; integer results are exact. Cases A–D and
modifier boundaries have separate fixed expectations in the
[reference tests](../../research/tests/test_policy_experiment.py).

The [matrix runner](../../research/tools/policy_matrix.py) checks the exact
predeclared cell set, one native identity, policy and calendar identities,
full-season activation equality and provisional completed-only equality.
For the two mirrored backend controls it checks byte-identical native
observation CSV and response JSON artifacts in addition to the complete
oracle summaries. The legacy 3.1.2 analyzer still rejects policy-aware files;
this is a distinct versioned workflow, not an extension of legacy pooling.

## Metrics and observed outcomes

Let $r_{i,j}^{(p)}$ be team $i$'s standard competition rank on draw $j$ under
policy $p$ and $r_{i,0}^{(p)}$ its original-calendar rank. Within one cell
of $N$ teams and $m$ accepted draws define calendar sensitivity as

```math
D_p=\frac{1}{mN}\sum_{j=1}^{m}\sum_{i=1}^{N}|r_{i,j}^{(p)}-r_{i,0}^{(p)}|.
```

The paired policy contrast is

```math
C_{p,q}=\frac{1}{mN}\sum_{j=1}^{m}\sum_{i=1}^{N}|r_{i,j}^{(p)}-r_{i,j}^{(q)}|.
```

Also count changed team-draw ranks and changed first-place **sets**, not
just a single UUID-ordered winner. Rank-1 counts include every tied team;
summed team frequencies may exceed one. The primary table reports the
median and range of nine equally weighted cell values for each scope.
These are descriptive cell summaries, not confidence intervals. Rank units
are not normalized across sizes; use the per-cell tables for size-specific
interpretation. Summed changed-first-place counts use 288 primary calendar
ordinals per scope, not 288 independent real-world observations.

| Contrast | Full season median (range) | Prefix median (range) | Changed first-place sets (full / prefix) |
| --- | ---: | ---: | ---: |
| A to B | 0 (0–0) | 0.021 (0–0.088) | 0/288; 8/288 |
| B to C | 0.069 (0.047–0.109) | 0.125 (0.081–0.188) | 10/288; 7/288 |
| C to D | 0 (0–0) | 0.125 (0.081–0.188) | 0/288; 7/288 |
| D to E | 4.944 (3.883–5.943) | 4.906 (3.906–5.906) | 288/288; 288/288 |

| Arm | Full season median D (range) | Prefix median D (range) |
| --- | ---: | ---: |
| A | 1.550 (1.043–1.797) | 1.297 (1.180–1.531) |
| B | 1.550 (1.043–1.797) | 1.306 (1.180–1.536) |
| C | 1.575 (1.070–1.823) | 1.328 (1.227–1.698) |
| D | 1.575 (1.070–1.823) | 1.306 (1.180–1.536) |
| E | 1.594 (1.031–1.719) | 1.550 (1.227–2.156) |

There were 22 cells, 704 matched attempt ordinals (including 64 mirrored
backend ordinals and 64 chain-control ordinals), 110 completed native batches,
3520 accepted policy-aware draws and 35200 team observation rows verified.
Every cell had 32 distinct evaluated directed prefixes among the 32 draws.
There were no shared first-place draws in the primary pilot. Separate exact
fixtures exercise sporting ties; absence of tied leaders here is not a general
finding. Gate equality on completed seasons and gate omission on incomplete
ones are expected controls. The full-season fantasy-basis contrast was zero
in these workloads, not a universal result. Reverse awards produced large
rank differences but do not necessarily increase calendar sensitivity under
every policy, league or score distribution.

## Expanded mini-table performance experiment

The [PR 4 pilot](head-to-head-experiment.md) remains frozen. PR 7 extends the
optional benchmark to three scheduled cycles and either two or three complete
evaluated cycles, still using deterministic constant tiers. This controlled
workload preserves closed-form rank and award expectations across legacy,
scalar and resolved-round H2H policies. It isolates extra ranking work under
one dense group, four cohorts or singleton groups; it is not a simulation of
real score distributions. The policy pilot above separately exercises prefixes
ending partway through a cycle. The extended CSV has both scheduled and
evaluated rounds; the summarizer distinguishes them and still reads the
historical single-cycle format.

The measured workloads are 8/10/12 teams, two evaluated scopes, six blocks,
1000 resolutions per cell, three regimes and six backend/policy cells. Each
build produced 648 block records and 648000 timed resolutions, total 1296
records and 1296000 timed resolutions, excluding warm-up. Ordinary and
instrumented runs were made separately. All measured result checksums matched
within their workload and the untimed checks agreed with the independent
closed-form expectation. Median H2H/scalar ordinary elapsed-time ratios across
36 cells ranged from 0.987083 to 1.122483. Instrumented ratios ranged from
0.951239 to 1.170437. Individual timing variation and instrumentation effects
preclude claims of universal speed advantage; a ratio below one is not proof
of a negative incremental computational cost. The profiled additional ranking
allocation was exactly one wrapper call and 32/40/48 requested bytes per
resolution at 8/10/12 teams. This is not peak heap or RSS.

Raw observations and metadata:
[ordinary](../../research/results/3.2.0/head-to-head-plain-repeated.csv),
[instrumented](../../research/results/3.2.0/head-to-head-profile-repeated.csv),
[provenance](../../research/results/3.2.0/head-to-head-repeated-evidence.json).
Native source is the exact PR #39 tree, with the PR 7 benchmark extension
identified by its source hash. GCC 14.2.0, CMake 3.31.6, Linux x86-64,
AMD EPYC 9V74, shared container with four-CPU quota. The timing runs were
sequential, without intentional concurrent experiments; scheduling, CPU
frequency and other host activity were not controlled. No timing threshold
is a CI gate. PR 8 will change the hashmap callback implementation, so these
observations remain identified as pre-repair evidence.

## Reproduction and evidence

The [contrast table](../../research/results/3.2.0/policy-pilot-contrasts.csv),
[arm table](../../research/results/3.2.0/policy-pilot-arms.csv) and
[provenance index](../../research/results/3.2.0/policy-pilot-index.json) are
retained in Git. The complete supplementary archive is distributed separately;
its [SHA-256](../../research/results/3.2.0/policy-pilot-supplementary-sha256.txt)
identifies the exact ZIP. No provider data, private identifiers or executable
is included. Extract into a trusted local directory; this tooling is not an
untrusted archive-processing service. Audit every capture and recompute the
summary tables with:

```sh
python research/tools/policy_matrix.py verify /path/to/extracted/policy-matrix
```

To regenerate the matrix (new output directory, actual executable from a clean
identified source tree):

```sh
python research/tools/policy_matrix.py capture build-release/crd-json research/output/policy-pilot --source-revision "$(git rev-parse HEAD)" --source-tree "$(git rev-parse 'HEAD^{tree}')" --build-description "GCC Release, Ninja, strict warnings, ordinary build"
```

Use the actual build description rather than copying the example if different.
The observed pilot used engine `3.1.4-c9a2c283c054834d`, executable SHA-256
`34d221ff71607f2cb6cbc35c33fef52a8376f75d9389653f93233d74552a9ea7`,
source `03ddf51d68386c83ff4ef2cd4774d70134b19013`, tree
`92ebb4fcd22de5466edef08b52b7b5182bca53c9`. Python 3.13.5 and jsonschema 4.26.0
were used locally (CI pins 4.25.1). Rebuilding elsewhere does not promise
identical engine/binary identity. `policy_experiment.py replay DIRECTORY BINARY`
requires the exact captured executable hash and compares all captured artifact
hashes after a fresh verified execution. Offline `verify` checks integrity
and correctness but cannot authenticate historical execution provenance.

For performance, use separate ordinary and instrumented Release builds.
For each team count 8, 10 and 12, run with evaluated cycles 2 and 3:

```sh
./build-release/crd-head-to-head-compare 10 6 1000 3 2 > research/output/h2h-10-prefix.csv
python research/tools/summarize_head_to_head.py research/output/h2h-10-prefix.csv
```

The instrumented executable accepts the same arguments; keep its CSV separate.
Concatenate complete cells with a single header if summarizing a full matrix.
Use fresh output paths, report actual platform and source identities, and do
not overwrite the frozen observations.

## Limitations and future research

Fixed synthetic observations do not constitute a sample of real leagues.
Neither the exact finite-calendar fixture nor this pilot proves uniform
sampling, mixing, reachability, causality outside the counterfactual model,
or provider equivalence. Full and prefix snapshots differ in completeness;
compare within scopes, not as interchangeable treatments. Three seeds per
size/scope do not justify asymptotic inference. No CI timing threshold, p-value,
confidence interval or cross-platform speed claim is asserted. More seeds,
authorized historical leagues, separately controlled sampler experiments and
post-repair performance observations remain future work. The
[provider compatibility record](provider-compatibility.md) separates public
documentation and maintainer clarifications from missing runtime observations.
