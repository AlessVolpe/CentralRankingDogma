# Research methodology: controlled calendar counterfactuals

The experimental procedures, private-data rules, run manifests and analysis
commands are maintained in the [3.1.2 research toolkit](../../research/README.md).

## Research question

How sensitive are championship outcomes to the allocation of a fixed set of historical team performances to alternative **valid** fixture calendars? A separate research axis studies the time and memory costs of fixture generation **and the ranking backend**. The 3.1.2 toolkit implements equivalent array/heapsort, maintained-sorted-array
and composite-key hashmap/BOSTree research workloads. This document specifies
the experimental protocol. The [completed 3.1.2 results](results-3.1.2.md)
report the measured **synthetic, one-period, independent-recombination**
workloads. Alternative samplers, chain dependence and historical data remain
outside that recorded experiment rather than being inferred from it.

## Experimental controls

1. Import an immutable full calendar and team-by-Serie-A-day FINAL/PENDING score matrix through `competition_t`.
2. Validate the strict rematch schedule. Generate alternatives using seeded `calendar_t` with preserved directed encounters and fixed real-day mappings.
3. For full-season outcome experiments, require all scores FINAL. Automatic goal conversion and deterministic single-calendar match resolution are implemented in [3.1.0](../milestones/3.1.0.md). A finalized-prefix analysis is also possible; it must be labelled provisional.
4. Produce batches with separately recorded random seeds, independent or chain mode, algorithm settings, attempt budgets and software commit.
5. Evaluate single-calendar outcomes with 3.1.0 and descriptive distributions over batches with 3.1.1. Independent scientific replications and inferential analysis remain 3.1.2 scope. Do not infer uniform-space probabilities from fixture diagnostics or sampling frequencies alone.

## Metrics and reproducibility

Record league size $N$, rounds $R$, original fixture hash, seed, sampling mode, generation counts, modified base/season rounds, accepted exchanges, search exhaustion counts, unique fingerprints, runtime, compiler, flags and hardware. Since fingerprints are not collision-proof, never equate distinct hashes with a formal proof of distinct calendars.

The empirical measure $\hat{p}(A)=k_A/n$ is descriptive for observed sampled calendars. Without established mixing and uniformity, it should **not** be presented as the exact proportion of all feasible calendars satisfying event $A$.

## Distinguish questions

- **Correctness:** does every generated calendar satisfy the constraints? Validate independently.
- **Reproducibility:** does a fixed seed/configuration replay the same output? Check via deterministic tests.
- **Exploration:** how many different fixture assignments are visited? Measure fingerprints and structural distances.
- **Representativeness:** does the sampling mechanism explore its state space fairly? This remains an open scientific question; finite diversity tests are insufficient.
- **Performance:** how do comparable heapsort and composite-key hashmap/BOSTree rank backends perform for completed seasons versus incremental standings updates? Keep ranking, generator, match-resolution and aggregation costs separate; see [performance](performance.md).

## Policy as an experimental factor (3.2.0)

Native policy-aware batches copy rules, sporting policy and generator options
before baseline resolution. Record these effective values using the new
configuration accessor alongside the immutable input identity, native build,
CSV/artifact hashes and completion status. Do not compare raw struct bytes or
use a seed or a calendar fingerprint as a complete provenance record.

For paired policy contrasts, keep the input snapshot, evaluated scope,
generator method/mode/options and seed fixed. Use the same attempt sequence
and uniqueness constraints; verify accepted calendar identities and sample
ordinals rather than assuming equal seeds alone establish pairing. Evaluate
the original calendar separately under each arm's own policy. A failure
invalidates that run; do not silently drop overflowing calendars or pool a
truncated run with complete runs. Distinguish normal partial completions from
errors and document the actual accepted denominator. Shared first place counts
for each tied team. Home-adjusted totals are not the intrinsic observations.

Changing award values can change the scale of championship points, so compare
rank-based quantities or state the units and scales of each arm explicitly.
Treat separate seed replications, not individual teams, inner iterations or
a pair of policies on one draw, as independent units when justified by the
protocol. Chain draws may be dependent. The exact six-calendar control in the
[Monte Carlo reference](../reference/monte-carlo.md) verifies native aggregation;
it is not evidence that a realistic league's schedule space is exhausted.
The existing 3.1.2 analyzer still intentionally rejects policy-aware CSV.
PR 7 provides a separate [paired wire 2.0 research workflow](policy-experiment.md)
with versioned manifests, independent fixture/rank/statistics verification,
complete matched batches and per-cell descriptive contrasts. It does not
pool scopes, samplers or policy configurations.

## Validity threats

A single league's historical team performances may not generalize to other seasons; score completeness matters; chain samples are autocorrelated; two-round moves may lack reachability; three-round backtracking is bounded; and fixed home/away counts remove some real-world variability. See [limitations](limitations.md) and [calendar sub-paper](../reference/calendar.md).

## References

Graph-model framing: [Januario et al. (2016)](../bibliography.md#januario-et-al-2016), [Ribeiro et al. (2023)](../bibliography.md#ribeiro-et-al-2023), and recoloring study [Urrutia et al. (2021)](../bibliography.md#urrutia-et-al-2021).
