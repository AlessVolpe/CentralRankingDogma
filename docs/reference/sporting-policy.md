# Sporting policy: configurable championship awards and ordered criteria

## Abstract

**Status:** PR 3 implements scalar policy-aware season ranking in addition to
PR 2 validation and scoring primitives. Head-to-head execution, policy-aware
batch execution and wire 2.0 remain planned; the released 3.1.4 package is
unchanged.
This contract separates match scoring, championship accumulation, sporting
order and presentation. It defines a general deterministic research policy;
provider equivalence is a separate evidence question. See the
[provider compatibility record](../research/provider-compatibility.md).

## 1. Introduction and scientific motivation

The same historical fantasy observations can yield different championship
outcomes under different calendars or sporting rules. A calendar experiment
must hold the effective sporting policy and match rules fixed across its
original baseline and every sample. Comparing different policies is a separate
experimental factor. The existing 3/1/0 awards and three scalar criteria remain
the legacy policy. The generic ranking containers do not interpret sporting
rules or match results.

## 2. Mathematical model

Let $V$ be the team set, $N=|V|$, $k$ the number of resolved rounds, and $M_k$
the directed fixtures in those rounds of the selected calendar. Scores are
nonnegative integer tenths of a fantasy point, fixed by team and mapped
matchday. Scope retains the [season resolution](season-resolution.md) contract:
full season requires all scores FINAL; finalized prefix ends at the first
round with any PENDING score. No later score contributes after that gap.

For goal thresholds $T_1,\ldots,T_8$ and post-eighth interval $d$:

```math
1\le T_1<T_2<\cdots<T_8\le 2^{32}-1,\qquad 1\le d\le 2^{32}-1.
```

The base goals for effective score $s$ are

```math
G(s)=\sum_{a=1}^{8}\mathbf{1}_{s\ge T_a}+
\begin{cases}\lfloor(s-T_8)/d\rfloor & s\ge T_8,\\0 & s<T_8.\end{cases}
```

Home advantage and the existing victory/draw corrections retain their order,
inclusive boundaries, flags and final-cycle semantics from [match scoring](match.md).
The first threshold need not be 660 in the new interface. Legacy match APIs
and wire 1.0 continue to require 660; defaults remain 660, 700, ..., 940 and
40 thereafter, with all modifiers disabled.

A policy specifies unsigned awards $p_w,p_d,p_l$ for win, draw and loss, each
in $[0,2^{32}-1]$, without an ordering constraint. If team $i$ has counts
$W_i,D_i,L_i$, championship points are

```math
P_i=p_w W_i+p_d D_i+p_l L_i,\qquad W_i+D_i+L_i=k.
```

Let $R$ be the full number of scheduled rounds in the snapshot, and $s_{i,r}$
the intrinsic score of team $i$ at zero-based round $r$. Write $b_{i,r}(C)$
for the configured home bonus if $i$ is at home in selected calendar $C$ and
the bonus applies to round $r$, otherwise zero. When final-cycle exclusion
is enabled, suppress the bonus from round
$\lfloor(R-1)/(N-1)\rfloor(N-1)$ onward, including an incomplete final cycle.
This boundary depends on $R$, not on the resolved prefix $k$; retain the
existing CRD cycle convention even for original calendars that are not
eligible for permutation. Apply the bonus exactly once, before goal bands
and match corrections.

```math
F_i^{\mathrm{intrinsic}}(k)=\sum_{r=0}^{k-1}s_{i,r},\qquad
F_i^{\mathrm{adjusted}}(C,k)=\sum_{r=0}^{k-1}(s_{i,r}+b_{i,r}(C)).
```

The `fantasy_total_basis` policy field explicitly selects `intrinsic` or
`home_adjusted` for the fantasy-total ranking criterion. The effective
fantasy score means intrinsic plus applicable home bonus; goal corrections
do not change either fantasy total. Store both totals separately in new
policy-aware resolutions. Goals for $GF_i$ and goals against $GA_i$ use the final resolved goals;
$GD_i=GF_i-GA_i$ uses signed 64-bit arithmetic. A policy has one to six unique
criteria, includes `championship_points` exactly once, and can place it at any
position. Unknown criteria, duplicates and missing championship points are
invalid. Unused C array slots carry no semantic meaning.

| Criterion | Quantity | Direction |
| --- | --- | --- |
| `championship_points` | $P_i$ | Descending |
| `fantasy_total` | Selected intrinsic or home-adjusted total | Descending |
| `goal_difference` | $GD_i$ | Descending |
| `goals_for` | $GF_i$ | Descending |
| `goals_against` | $GA_i$ | Ascending |
| `head_to_head` | $H_i(S)$ | Descending |

For a current tied group $S\subseteq V$, head-to-head points are

```math
H_i(S)=\sum_{m\in M_k:\ i\text{ plays }j,\ i,j\in S}p(o_i(m)),
```

where $o_i(m)$ is the final outcome for $i$ in fixture $m$ and $p$ selects the
corresponding award. Include each resolved encounter once, both orientations,
including repeated encounters and draws. Use raw accumulated points, not
points per encounter, even for unequal encounter counts. No matches within a
group means zero head-to-head points. No goal-difference or goal-count
subcriteria are implicit in head-to-head.

The `head_to_head_scope` policy field selects `resolved_rounds` or
`completed_season_only`. The former evaluates the mini-table over $M_k$ even
for a provisional prefix. The latter skips the criterion entirely when
$k<R$; it is evaluated normally when $k=R$, regardless of whether the caller
selected full season or finalized prefix. Completion here refers to the
entire supplied schedule, not merely a completed scheduling cycle. The
caller must supply the actual complete championship schedule, rather than
truncate it to the currently observed rounds. A partial final scheduling
cycle is not a reason to suppress head-to-head once the whole schedule is
finalized. Both modes use raw points and one application, without recursion.

## 3. Algorithm and design

Start with a single ordered partition containing all teams. For each criterion
in declared order, skip inactive head-to-head as specified above and refine
each existing equivalence group independently:
compute the criterion for every member, sort by its specified direction, and
split at unequal values. Singletons need no refinement. For head-to-head,
freeze the group membership at entry to that stage and sum points only for
fixtures whose two participants belong to the same current group. Apply this
criterion **once**; do not recalculate on the smaller groups it produces.
Subsequent criteria operate on the remaining groups. If head-to-head is first,
its group is the entire team set and its values equal championship points.

The final partition determines sporting equality. Each group receives standard
competition rank (one plus the number of teams in preceding groups), not a
dense rank. UUID byte order determines presentation only within that group.
Do not use the outcome of a pair's direct matches as a comparator: it may be
cyclic. Both heapsort and AVL must consume an immutable, transitive ordering
key representing the refined partition and a separate presentation key. For
example, an ordinal per final group plus UUID is sufficient. The precise
implementation and performance trade-offs belong to PRs 3–4. A scalar-only
policy uses an equivalent lexicographic composite key without refinement in
PR 3. The current policy-aware resolver rejects every policy containing
head-to-head with `-ENOTSUP` until PR 4 implements that criterion; it does not
silently skip even an inactive declared head-to-head criterion.

The candidate Fantacalcio profile has championship points first, followed by
any unique sequence of the documented tie criteria, `home_adjusted` fantasy
totals and `completed_season_only` head-to-head. The maintainer confirms
these semantics and the remaining-group, nonrecursive, raw-points and
shared-rank behavior. Its first threshold, goal-band intervals and home bonus use half-point increments (multiples of
five in integer tenths); awards use integer increments without requiring
win > draw > loss. The general model remains more permissive in precision
and ordering. For example, 0/1/3 is valid reverse championship scoring; it
rewards losses without reversing the goal or outcome computation. No negative
awards are supported and no exact provider UI bounds are certified. Other
modifier precisions and the provider's post-eighth rule need observation; the
candidate profile also uses half-point intervals for the CRD tail.
The profile is a documented explicit configuration, not an implicit provider
algorithm switch or a certification of equivalence; see the
[provider compatibility record](../research/provider-compatibility.md).

## 4. Invariants and correctness

For each team the championship point identity follows by adding exactly the
award for each resolved outcome; initialization is zero. Match updates are
atomic across both participants, including counters and goal statistics. The
award enum must not be interpreted numerically: existing result enum values
remain unchanged. Accumulated points, wins/draws/losses, both fantasy totals, goals
and scored-match counts remain unsigned 32-bit in policy-aware results. Check additions before writes;
use checked multiplication/addition if computing the point identity directly.
Reject unrepresentable totals with `-EOVERFLOW`, not wraparound, saturation or
silent sample rejection. Check home bonus, goal increments and adjacency
arithmetic explicitly under the enlarged threshold domain. Construct uniform
bands using checked arithmetic before publishing the configuration.

Because every threshold is positive and strictly increasing, $T_8\ge8$ and
$G(s)\le s\le2^{32}-1$. This bound alone does not justify unchecked arithmetic
for optional corrections; check an extra goal before incrementing. Compare
goal gaps without an unchecked `lower + 1`. The previously accepted goal
thresholds and ordinary legacy outcomes remain unchanged.

For each successful group refinement, earlier group order is preserved and
only equal-criterion teams remain together. Induction over the finite unique
criteria establishes an ordered partition of the team set. Assigning its
groups distinct increasing ordinals gives a transitive total preorder;
adding UUID produces a total presentation order without breaking sporting
equality. This proof assumes correct fixture resolution and group-local sums;
it is not a proof of provider behavior or of an unimplemented C routine.

Each team has exactly one observed score per evaluated round, so its intrinsic
total remains calendar-independent. The home-adjusted total may vary with
orientation and bonus eligibility; it is invariant only when the team's sum
of applicable bonuses is invariant. Both totals must be representable in a
new policy-aware result, even if only one is selected for ranking. Legacy
calls must not acquire a new failure solely because an unused adjusted total
would overflow: preserve their historical intrinsic-only accumulation path.
Goal totals across teams balance. All awards are
nonnegative, so any head-to-head subtotal cannot exceed the successful
team's overall points. An empty resolved prefix has all-zero statistics and
shared rank 1; as before, simulation rejects an empty prefix. An overflow or
allocation failure exposes no partially published result; a Monte Carlo real
error invalidates the batch, including any partial observation stream.

## 5. Complexity

There are at most six criteria. A reference refinement using comparison
sorting per group costs $O(N\log N)$ per stage because the sum of group sizes
is $N$. With a team-index-to-group mapping, one traversal of $M_k$ computes all
head-to-head sums in $O(kN)$ time and $O(N)$ extra storage, without an $N^2$
encounter matrix. Thus an implementation can achieve $O(kN+N\log N)$ total
resolution work excluding independent calendar validation, and $O(N)$
additional ranking workspace beyond the owned fixture/result data. Allocation,
key copies, backend traversal and preprocessing costs must be included in
benchmarks. These are design bounds, not measured 3.2.0 performance results.

## 6. Public C11 interface and ownership

PR 2 provides these declarations in [`sporting_policy.h`](../../native/include/sporting_policy.h):

```c
typedef enum sporting_criterion {
    SPORTING_CHAMPIONSHIP_POINTS = 0,
    SPORTING_FANTASY_TOTAL = 1,
    SPORTING_GOAL_DIFFERENCE = 2,
    SPORTING_GOALS_FOR = 3,
    SPORTING_GOALS_AGAINST = 4,
    SPORTING_HEAD_TO_HEAD = 5
} sporting_criterion_t;

typedef struct championship_points {
    uint32_t win;
    uint32_t draw;
    uint32_t loss;
} championship_points_t;

typedef enum sporting_head_to_head_scope {
    SPORTING_H2H_RESOLVED_ROUNDS = 0,
    SPORTING_H2H_COMPLETED_SEASON_ONLY = 1
} sporting_head_to_head_scope_t;

typedef enum sporting_fantasy_total_basis {
    SPORTING_FANTASY_TOTAL_INTRINSIC = 0,
    SPORTING_FANTASY_TOTAL_HOME_ADJUSTED = 1
} sporting_fantasy_total_basis_t;

typedef struct sporting_policy {
    championship_points_t points;
    size_t criterion_count;
    sporting_criterion_t criteria[6];
    sporting_head_to_head_scope_t head_to_head_scope;
    sporting_fantasy_total_basis_t fantasy_total_basis;
} sporting_policy_t;

int sporting_policy_default(sporting_policy_t *out);
int sporting_policy_validate(const sporting_policy_t *policy);
```

The default constructor explicitly selects 3/1/0, the legacy three criteria,
`SPORTING_H2H_RESOLVED_ROUNDS` and `SPORTING_FANTASY_TOTAL_INTRINSIC`.
Validation rejects unknown values of either new enum, including when a
criterion is absent. Both are part of effective policy provenance even when
inactive. No automatic detection of a provider profile is required.

Use the existing public `match_rules_t` layout. New entry points accept a
positive first threshold; existing functions retain their 660 restriction.
The following scoring and standings functions are implemented in PR 2;
the season and Monte Carlo signatures remain design targets:

```c
int match_rules_uniform_from(uint32_t first_tenths, uint32_t step_tenths,
                             uint32_t after_eight_tenths, match_rules_t *out);
int match_rules_validate_configurable(const match_rules_t *rules);
int match_resolve_scores_configurable(const match_rules_t *rules,
                                      uint32_t hs, uint32_t as,
                                      match_result_t *out);
int match_effective_home_score(const match_rules_t *rules,
                               uint32_t intrinsic_home_tenths, uint32_t *out);
int standings_create_with_points(const competition_t *competition,
                                 const championship_points_t *points,
                                 standings_t **out);
int season_resolve_with_policy(const competition_t *competition,
                               const calendar_t *selected_calendar,
                               const match_rules_t *rules,
                               const season_resolution_options_t *options,
                               const sporting_policy_t *policy,
                               season_resolution_t **out);
int monte_carlo_run_with_policy(const competition_t *competition,
                                const match_rules_t *rules,
                                const monte_carlo_options_t *options,
                                const sporting_policy_t *policy,
                                FILE *observation_csv,
                                monte_carlo_progress_fn progress,
                                void *progress_context,
                                monte_carlo_result_t **out);
```

The effective-home helper uses the same checked arithmetic as the match
resolver. Its caller supplies round-effective rules, with cycle exclusions
already applied. The legacy uniform constructor retains its historical
`-EINVAL` result for arithmetic overflow; the new constructor reports
`-EOVERFLOW`. PR 3 implements policy-aware
fantasy totals and scalar ranking. The existing `match_result_t` raw score
fields and the intrinsic `season_rank_entry_t.fantasy_total_tenths` field are
preserved. New policy-aware results expose intrinsic, adjusted and selected
totals through `season_resolution_fantasy_totals_at()` and the copied
`season_fantasy_totals_t` value. The accessor uses a zero-based display
position. Ranking uses the explicitly selected total, not necessarily that
legacy field. Legacy-only results return `-ENOTSUP` from the new accessor;
they incur no new adjusted-total overflow check. The effective bonus used by accumulation
must be the same checked value used by match resolution. Neither old struct
layouts nor legacy-only result arithmetic are extended implicitly.

Keep headers self-contained, ISO C11 and C++ linkage guards. All new
configuration pointers are required, read-only and borrowed for the call.
The standings constructor copies awards into opaque owned storage; reset
preserves them. The season and batch APIs must not retain borrowed pointers
or expose internal mutable state. A batch uses a single effective policy for
baseline and every accepted sample. Preserve public struct layouts, existing
symbols, enum values, return conventions and old default results. Legacy
wrappers select the legacy policy and legacy match validation; they must not
accidentally accept a non-660 threshold. Use `-EINVAL` for invalid configuration,
`-EOVERFLOW` for arithmetic overflow, and existing scope/allocation/I/O errors.
Constructors set valid output pointers to NULL on failure; value-output
constructors and match resolution leave output values unchanged on failure.

## 7. Verification

PRs 2–7 will add independent exact expectations for thresholds 1 and
`UINT32_MAX` boundary configurations, irregular bands, goal modifiers, point
awards including zero and maximum values, rollback/reset, every criterion and
criterion order, duplicate/unknown criteria, cyclic encounters, group splitting,
unequal encounters and empty/pending prefixes. Add complete-schedule gating
(including fully resolved finalized-prefix calls and incomplete final cycles),
reverse awards, effective-total overflow, raw/effective totals under orientation
changes, unchanged legacy overflow behavior, and final-cycle exclusion based
on the full schedule rather than its prefix. For threshold arrays the maximum
first threshold with eight strictly increasing entries is `UINT32_MAX - 7`.
Include original and generated calendars, deterministic replay, shared ranks,
UUID invariance of sporting ranks, both ranking backends and Monte Carlo
statistics with arbitrary awards. Preserve existing legacy C, JSON, installed
consumer, fault injection, sanitizer, research and benchmark checks.
Independent synthetic expectations and the provider evidence plan are in the
[provider record](../research/provider-compatibility.md). PR 2 adds
[sporting-policy validation](../../tests/contracts/test_sporting_policy.c),
[configurable match scoring](../../tests/contracts/test_configurable_match.c)
and [configurable standings rollback](../../tests/adversarial/test_configurable_standings.c)
contracts. PR 3 adds [scalar policy resolution](../../tests/contracts/test_policy_resolution.c)
and [failure safety](../../tests/adversarial/test_policy_resolution_failures.c)
coverage, including all 261 valid scalar criterion orders. Head-to-head and
provider equivalence remain unverified. See the [milestone record](../milestones/3.2.0.md)
for scoped execution evidence.

## 8. Limitations

The policy does not reconstruct footballer scoring, political scores,
administrative adjustments, forfeits, ghost teams, byes, or `AUTOGOAL`.
General policies may be mathematically valid but unsupported by the provider.
Maintainer-confirmed provider rules are not independently observed results;
provider range limits, precise modifier behavior, complete-tie presentation
and actual aggregate outputs still need empirical verification. Inputs must be
intrinsic scores before home advantage, not provider-adjusted totals. If an
import contains adjusted values, the application must establish a reversible,
verified conversion or reject it; it must never add the bonus twice. A complete tie is not a random tie-break or a single champion;
Monte Carlo first-place frequency counts every team sharing rank 1, so summed
frequencies may exceed one. Neither calendar generation nor statistical
representativeness is changed by the sporting-policy contract.

## References

[FIGC (2026)](../bibliography.md#figc-2026) provides the regulatory mini-table
context, not the complete Fantacalcio algorithm. Its further goal-based
criteria, playoffs and drawing of lots are not imported into CRD.
[Fantacalcio (n.d.)](../bibliography.md#fantacalcio-nd),
[Fantacalcio (n.d.), calendar competitions](../bibliography.md#fantacalcio-nd-calendar-competitions),
and [Fantacalcio (n.d.), private leagues](../bibliography.md#fantacalcio-nd-private-leagues)
provide the documented provider context. See also the existing
[standings](standings.md), [season resolution](season-resolution.md),
[ranking](ranking.md) and [Monte Carlo](monte-carlo.md) references, and the
[3.2.0 milestone](../milestones/3.2.0.md).
