# Sporting policy: configurable championship awards and ordered criteria

## Abstract

**Status:** accepted design for milestone 3.2.0, not implemented in 3.1.4.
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

The raw fantasy total $F_i$ sums the team's unadjusted scores for those $k$
rounds. Goals for $GF_i$ and goals against $GA_i$ use the final resolved goals;
$GD_i=GF_i-GA_i$ uses signed 64-bit arithmetic. A policy has one to six unique
criteria, includes `championship_points` exactly once, and can place it at any
position. Unknown criteria, duplicates and missing championship points are
invalid. Unused C array slots carry no semantic meaning.

| Criterion | Quantity | Direction |
| --- | --- | --- |
| `championship_points` | $P_i$ | Descending |
| `fantasy_total` | $F_i$ | Descending |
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

## 3. Algorithm and design

Start with a single ordered partition containing all teams. For each criterion
in declared order, refine each existing equivalence group independently:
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
policy may use an equivalent lexicographic composite key without refinement.

The provider-shaped subset has championship points first, followed by any
unique sequence of the documented tie criteria. This is a structural profile,
not a claim of provider equivalence. No separate unverified provider algorithm
is silently selected. Provider-specific differences, if established, require
an explicitly reviewed semantic extension, not a change to this general policy.

## 4. Invariants and correctness

For each team the championship point identity follows by adding exactly the
award for each resolved outcome; initialization is zero. Match updates are
atomic across both participants, including counters and goal statistics. The
award enum must not be interpreted numerically: existing result enum values
remain unchanged. Accumulated points, wins/draws/losses, fantasy totals, goals
and scored-match counts remain unsigned 32-bit. Check additions before writes;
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

Each team has exactly one observed score per evaluated round, so $F_i$ remains
calendar-independent. Goal totals across teams balance. All awards are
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

Planned additive declarations in `sporting_policy.h` (not installed yet):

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

typedef struct sporting_policy {
    championship_points_t points;
    size_t criterion_count;
    sporting_criterion_t criteria[6];
} sporting_policy_t;

int sporting_policy_default(sporting_policy_t *out);
int sporting_policy_validate(const sporting_policy_t *policy);
```

Use the existing public `match_rules_t` layout. New entry points accept a
positive first threshold; existing functions retain their 660 restriction.
The following signatures are design targets for their implementation PRs:

```c
int match_rules_uniform_from(uint32_t first_tenths, uint32_t step_tenths,
                             uint32_t after_eight_tenths, match_rules_t *out);
int match_rules_validate_configurable(const match_rules_t *rules);
int match_resolve_scores_configurable(const match_rules_t *rules,
                                      uint32_t hs, uint32_t as,
                                      match_result_t *out);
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
unequal encounters and empty/pending prefixes. For threshold arrays the maximum
first threshold with eight strictly increasing entries is `UINT32_MAX - 7`.
Include original and generated calendars, deterministic replay, shared ranks,
UUID invariance of sporting ranks, both ranking backends and Monte Carlo
statistics with arbitrary awards. Preserve existing legacy C, JSON, installed
consumer, fault injection, sanitizer, research and benchmark checks.
Independent synthetic expectations and the provider evidence plan are in the
[provider record](../research/provider-compatibility.md). No new runtime tests
are asserted in this contract-only PR.

## 8. Limitations

The policy does not reconstruct footballer scoring, political scores,
administrative adjustments, forfeits, ghost teams, byes, or `AUTOGOAL`.
General policies may be mathematically valid but unsupported by the provider.
Provider ranges, tie behavior and raw fantasy-score basis need independent
confirmation. A complete tie is not a random tie-break or a single champion;
Monte Carlo first-place frequency counts every team sharing rank 1, so summed
frequencies may exceed one. Neither calendar generation nor statistical
representativeness is changed by the sporting-policy contract.

## References

[Fantacalcio (n.d.)](../bibliography.md#fantacalcio-nd),
[Fantacalcio (n.d.), calendar competitions](../bibliography.md#fantacalcio-nd-calendar-competitions),
and [Fantacalcio (n.d.), private leagues](../bibliography.md#fantacalcio-nd-private-leagues)
provide the documented provider context. See also the existing
[standings](standings.md), [season resolution](season-resolution.md),
[ranking](ranking.md) and [Monte Carlo](monte-carlo.md) references, and the
[3.2.0 milestone](../milestones/3.2.0.md).
