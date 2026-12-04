# Monte Carlo calendar experiments: descriptive sampling of counterfactual standings

## Abstract

Milestone 3.1.1 performs reproducible synchronous batches of independently generated
or stateful-chain fixture calendars. Each draw is evaluated by the deterministic
season resolver. Milestone 3.2.0 PR 5 integrates explicit sporting policies,
including group-dependent head-to-head, into both baseline and sample resolution.
Descriptive statistics are accumulated online; the original calendar is evaluated
separately under the same frozen configuration. The generator does **not** guarantee
uniform sampling or independent draws, and the resulting first-place frequencies
are **not** population championship-winning probabilities.

## 1. Introduction and scientific motivation

The question is how counterfactual fixture assignments change championship
outcomes when each team's historical fantasy performance is held fixed for its
original Serie A matchday. The 3.0.12 calendar generator supplies constrained
alternatives, and the 3.1.0 resolver evaluates one such calendar; 3.1.1
orchestrates repeated evaluations without changing those underlying contracts.

The original historical calendar is evaluated separately as the reference
baseline. A generator may also produce that calendar as an ordinary sample;
its appearance is not excluded from the simulation's observed distribution.
Statistical results are **descriptive for the selected sampling procedure**,
not claims about every mathematically feasible calendar.

## 2. Mathematical model

Let a source competition contain an even number of teams `N`, `R` fixture
rounds and fixed team-by-real-matchday scores. Let `k` be `R` when the full
season is FINAL, or the maximal consecutive finalized prefix length. The
engine rejects `k = 0` with `-EAGAIN` (the consuming web app can translate this
into a more informative message). For each sampled calendar `C_j`, the prior
season resolver produces sporting positions and championship points using the
same rules and policy for the baseline and every accepted draw. For a fixed
snapshot, scope and generator configuration, changing only the sporting policy
is a separate experimental treatment, not a change to the calendar sampler.

For an event `A`, the empirical frequency over **accepted draws** is

```math
\widehat{p}_m(A)=\frac{1}{m}\sum_{j=1}^m \mathbf{1}\{C_j\in A\}.
```

A team sharing first place receives one first-place observation, with no
invented tie-break. Consequently, summed first-place counts across all teams
may exceed the accepted sample count. Legacy batches retain exactly
`(championship_points, fantasy_total_tenths, goal_difference)`. Explicit
batches use the ordered criteria, activation scope, fantasy-total basis and
awards defined in [sporting policy](sporting-policy.md). UUID order remains
presentation **only**. Position counts use competition ranks:
`1,1,3` rather than dense ranking.

For home-advantage rules, the final scheduling cycle starts at zero-based
round index

```math
r_\mathrm{last}=\left\lfloor\frac{R-1}{N-1}\right\rfloor(N-1).
```

When configured, the home bonus is disabled for every round from this index
onward, even when the cycle is incomplete. With ten teams and 35 fixture
rounds, the final cycle comprises rounds 28–35. The boundary uses the full
competition's round count, even when only a finalized prefix is evaluated.

## 3. Algorithm and design

The batch creates one seeded `calendar_generator_t`, resolves the original
calendar once and then calls `calendar_generator_next` on each attempt.
Each accepted draw is evaluated by the same resolver dispatch used for the
baseline, accumulated and destroyed. `monte_carlo_run_with_policy` requires
explicit options, rules and policy; the legacy entry point retains its optional
options/default policy and its fixed first threshold. The batch snapshots
configuration values before resolving the baseline, so changes to the caller's
configuration storage during a synchronous callback cannot change the run.
The engine does not retain all sample standings or fixture results.

In **duplicate-inclusive mode**, repeated calendars contribute repeated
observations. This estimates the observed distribution of the configured
sampler, not a uniform distribution over valid schedules. In **unique-only
mode**, repeats are rejected and sampling continues until the requested number
of unique evaluated schedules, an attempt limit, cancellation, or a memory
budget. The resulting frequencies describe discovered unique schedules, not
a probability measure over the full configuration space.

A calendar is canonicalized as its ordered rounds, each holding directed
`(home_team_index, away_team_index)` pairs sorted by home then away index.
Fixture storage order is irrelevant; direction and round assignment are not.
Only the `k` evaluated rounds contribute to the canonical representation.
Thus two schedules differing solely in pending future fixtures are duplicates
for provisional experiments. A 64-bit FNV-1a hash supports a hash table and
raw-output diagnostics; collisions are resolved by comparing the complete
canonical fixture sequence. This is not `calendar_fingerprint`, which
intentionally ignores orientation.

For each team, the online Welford recurrence updates the championship-point
mean and second central moment. Reported point variance is the empirical
**population** variance `M2/m` (zero for one observation, undefined for no
observations). Goal-difference means are accumulated online. Minimum and
maximum observed championship points and rank-frequency counts are retained.

`match_rules_t` permits a fixed home-team bonus in score tenths, disabled
by default. The bonus is applied before goal-band calculation and before
victory/draw limitation predicates. `match_result_t.home_fantasy_tenths`
continues to report the **original** home performance; the resulting goals
reflect the effective score. Intrinsic team fantasy totals remain tied to the
real Serie A matchday. Explicit policies also accumulate applicable home
bonuses, and may rank by that adjusted total. Both totals must be representable
in uint32, even when ranking by the intrinsic value. Legacy batches retain the
intrinsic-only path without an added adjusted-total overflow check. Even team counts are required by the current calendar
model; common 8, 10 and 12 team leagues are supported without hardcoded cases.
The external input contract is responsible for respecting the underlying
Serie A season's maximum matchday count.

## 4. Invariants and correctness

**Fixed performances:** every generated schedule is evaluated with the same
historical team-by-matchday score matrix. Applicable home advantage never
modifies these intrinsic observations; it affects effective match scoring and,
when selected, the policy-aware ranking fantasy total.

**Exact calendar identity:** a matching fingerprint is not sufficient to
reject a duplicate. The complete directed fixture representation is compared
on hash collisions. Fixture storage order is irrelevant, but home/away
orientation and evaluated round assignments are not. The original calendar
is a separate baseline and is never counted as an additional sample.

**Sporting ties:** teams equal under all active configured criteria retain the
same sporting rank; UUID ordering only makes the presentation deterministic
and never invents a champion. Head-to-head uses resolved encounters and is
inactive for an incomplete supplied season when `completed_season_only` is
selected. Neither configured award ordering nor ranking-criterion order is
assumed by the online accumulator.

**Completion and failure:** a simulation performs `requested_samples`
successful observations or stops at `max_generation_attempts`; both limits
are explicit and finite. Normal exhaustion, cancellation and
uniqueness-memory caps return an owned partial result with a distinct
completion status. Invalid input, allocation failure, arithmetic overflow,
and generator/resolver errors return negative errno, destroy private results
and clear the output pointer. No failed resolution is silently skipped, even
if earlier observations were already accepted. Any observation stream from a
failed call is invalid as an experiment dataset. A memory or attempt budget
stop and cooperative cancellation are distinct from a real error; a zero-sample
successful partial result still owns the original baseline and configuration.

**Tracking budget:** exact uniqueness requires explicit memory. The budget
bounds live hash-table bucket payload and allocated canonical-node payload,
including peak coexistence of old and new bucket arrays during rehash.
General library allocation, returned statistics and allocator metadata are
not covered. When tracking is disabled, distinct/duplicate counts are
**unknown**, not zero. The existing 3.0.12 generator remains unchanged.

## 5. Complexity

Excluding calendar generation and resolver costs, team rank accumulation is
`O(N)` per accepted draw, plus `O(N^2)` retained rank frequencies.
Canonicalization requires `O(kN^2)` in the worst case for insertion sorting
within each round, but typically only 4–6 fixtures per round. With tracking
disabled, the batch retains `O(N^2 + kN)` space beyond the one-shot resolver
and generator. Exact unique tracking additionally costs `O(U kN)` space for
`U` distinct evaluated schedules, plus hash-table overhead. Duplicate checks
use expected near-constant bucket lookup under ordinary hash behavior but
make no worst-case constant-time claim; hash collisions always compare full
canonical directed schedules. A requested sample count can be impossible to
reach in uniqueness-enforced mode.

## 6. Public C11 interface and ownership

`monte_carlo_run` is a synchronous ISO C11 API. On success, the caller owns
an opaque `monte_carlo_result_t` with an independent historical baseline,
UUID-indexed team summaries, and a team-by-rank frequency table. The source
competition must remain valid and immutable throughout the call. Configuration
objects are copied and no input pointer is retained by the result. The historical
baseline is not included in the accepted sample count.

`monte_carlo_run_with_policy` adds explicit policy-aware execution. Every
configuration pointer is required; NULL yields `-EINVAL` with `*out = NULL`
when the output pointer is valid. The new value type
`monte_carlo_configuration_t` contains the effective `match_rules_t`,
`monte_carlo_options_t`, `sporting_policy_t` and a `policy_aware` flag.
`monte_carlo_result_configuration` copies it out, including the effective
legacy policy and default options for legacy calls. It does not expose a mutable
view or require caller inputs to remain alive. Unused criterion slots have no
semantic meaning; do not hash or serialize native struct bytes. The accessor
is native configuration provenance, not a complete experiment identity.

`monte_carlo_options_t.ranking_backend` selects heapsort (default) or AVL
for both the independent historical baseline and every accepted sample.
The selection changes neither draws, seed handling nor sporting rules.

An optional progress callback receives attempted/accepted counts at its
configured attempt interval and can cancel synchronously. Interval zero
means a terminal notification only, not cancellable interim progress.
Callbacks must not reenter the same batch.

The optional caller-owned `FILE *` receives one raw CSV row per team per
accepted observation. Fields are: accepted sample index, generator attempt,
16-hex-digit **evaluated directed fingerprint**, team UUID, sporting rank,
championship points, original fantasy score total in tenths, goal difference,
goals for and against. `monte_carlo_write_summary_csv` writes reproducibility
metadata, aggregate calendar-generation diagnostics, original baseline results,
aggregate statistics and rank-frequency columns for the caller-owned summary
stream. These legacy column names, ordering, values and caller-managed flush
behavior are retained.

Policy-aware observation CSV appends `intrinsic_fantasy_total_tenths` and
`home_adjusted_fantasy_total_tenths` to the legacy header; its existing
`fantasy_points_tenths` column contains the selected ranking-basis total.
Policy-aware summary CSV appends `policy_aware` (value `1`) after the
rank-frequency columns. Both policy-aware writers flush before reporting
success and return `-EIO` on a detected flush/write failure. Neither closes
the stream or guarantees durable storage. The summary marker is a format
distinction, not the policy itself. Record the full effective configuration,
source snapshot, executable/build identity and artifact identities alongside
both CSVs. The [wire 2.0 contract](../integration/json-cli-v2.md) specifies
the policy-aware observation transport implemented in PR 6. The existing 3.1.2 analysis tool rejects either
policy-aware observation marker or the policy-aware summary marker; matching
original-calendar standings do not justify pooling different policies.

CSV is **not transactional**. A file can contain partial content following
`-EIO`, `-ENOMEM` or other failures, or following an explicitly partial
successful batch. Always check the returned completion status; do not label
truncated files as complete experiment datasets. A successful flush does not
make files transactional; discard the entire observation dataset on real batch
failure and check caller-side close/publication errors. Streams are never closed,
renamed or otherwise owned by the library.

## 7. Verification

`test_monte_carlo.c` exercises seeded replay, provisional and full evaluation,
exact uniqueness and attempt-budget completion, cancellation, zero-round
rejection, CSV rows and optional partial final-cycle home-advantage exclusion.
`test_monte_carlo_failures.c` injects allocation failures and checks output
transactionality. PR 5 adds
[`test_policy_monte_carlo.c`](../../tests/contracts/test_policy_monte_carlo.c)
and [`test_policy_monte_carlo_failures.c`](../../tests/adversarial/test_policy_monte_carlo_failures.c).
Sixteen combinations of full/prefix scope, head-to-head activation, fantasy
basis and ranking backend replay 16 generated calendars per combination
(256 samples and 2,048 team rows). Replays use the already independently
verified one-shot resolver, traverse directed fixtures by home index to check
fingerprints, check every CSV row, and recompute aggregate moments with a
separate two-pass calculation. Full scope uses independent shuffle; prefix
scope uses recombination in chain mode. Caller configuration is mutated from a
progress callback to verify the batch snapshot. The failure test sweeps
allocation sites on both backends, including failures after an accepted sample,
and checks late adjusted-total overflow, maximum awards, empty prefixes,
invalid configurations and immediate/buffered I/O failures (`/dev/full` on Linux).
A separate installed consumer exercises the new symbols. Build, sanitizer,
Windows UCRT64, installed-consumer and documentation verification remain
merge gates, not implied claims of success.

### Exact finite-population control

Four teams A–D play the following directed round matchings in a single cycle:
`AD BC`, `AC DB`, `AB CD`. The score matrix is in integer tenths; it stays
attached to the mapped day for every schedule permutation.

| Round | A | B | C | D |
| --- | ---: | ---: | ---: | ---: |
| 1 | 690 | 650 | 690 | 650 |
| 2 | 650 | 710 | 690 | 650 |
| 3 | 690 | 690 | 640 | 650 |

Use first threshold 650, uniform step 40 including post-eighth, home bonus
20, no cycle exclusion or corrections. Criteria are championship points,
head-to-head (completed season only), adjusted fantasy total, goal difference.
For each of the six permutations of the three matchings, calculate goals by
`0` below 650 and `1 + (score - 650) / 40` with integer division otherwise.
Add the specified bonus to home scores. Compute total awards, then direct
encounter awards within equal-championship-point groups once, followed by
the remaining criteria. Independent enumeration gives the following points
and sporting ranks (team order A–D, permutation digits are original matching
indices 1–3).

| Permutation | Standard points | Standard ranks | Reverse points | Reverse ranks |
| --- | --- | --- | --- | --- |
| 123 | 4,4,7,1 | 2,3,1,4 | 4,4,1,7 | 2,3,4,1 |
| 132 | 6,6,6,0 | 1,2,3,4 | 3,3,3,9 | 2,3,4,1 |
| 213 | 3,5,2,3 | 2,1,4,3 | 3,2,5,3 | 2,4,1,3 |
| 231 | 4,7,4,1 | 2,1,3,4 | 4,1,4,7 | 2,4,3,1 |
| 312 | 7,6,3,1 | 1,2,3,4 | 1,3,6,7 | 4,3,2,1 |
| 321 | 6,6,6,0 | 1,2,3,4 | 3,3,3,9 | 2,3,4,1 |

With seed 1301, request 20 unique schedules and permit 150 attempts in
independent round-shuffle mode. All six possible schedules are discovered;
144 attempts are duplicates. Both backends and awards 3/1/0 and 0/1/3 produce
the exact enumeration's rank counts, min/max points, mean, population variance
and mean goal difference. The standard rank-1 counts are 3,2,1,0; reverse
counts are 0,0,1,5. The denominator is six, not 20 or 150. The return status
is `MONTE_CARLO_ATTEMPT_LIMIT`, not a completed 20-sample batch. This finite
control exhausts the selected shuffle space by independent enumeration; it
makes no extrapolation to uniformity or coverage for general samplers.

## 8. Limitations

Neither finite diversity statistics nor observed first-place frequencies prove
statistical uniformity. Chain draws may be autocorrelated; neither mixing nor
effective sample size has been established. Descriptive statistics do not
include confidence intervals or assume independent observations. Integer
counters and seed/configuration are the primary reproducibility metadata;
floating-point results depend on the target's floating-point semantics and
compiler flags.

The scoped 3.1.2 evaluation is preserved. Wider policy-sensitive research,
independent replications, paired policy comparisons and uncertainty treatment
remain distinct from these native contract tests. See [research methodology](../research/methodology.md).
The legacy analysis program is intentionally not an analyzer for the new CSV
format; provenance-aware analysis and provider verification remain PR 7 scope.

## References

See [calendar mathematics](calendar.md), [match rules](match.md),
[season resolution](season-resolution.md) and the [experimental methodology](../research/methodology.md) for assumptions and threats to inference.
