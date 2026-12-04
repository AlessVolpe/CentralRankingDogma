# Season resolution: schedule counterfactuals and championship rankings

## Abstract

Milestone 3.1.0 resolves one original or validated alternative calendar using immutable matchday-indexed fantasy performances. It publishes independently owned fixture results, championship standings and ranked positions, while preserving per-team fantasy totals under opponent permutations. The two supported scopes are a maximal finalized prefix and a fully finalized season. Legacy ranked outputs use points, scope-local intrinsic fantasy totals and goal difference. Milestone 3.2.0 PR 3 adds explicit configurable awards, match thresholds, ordered scalar criteria and dual fantasy totals. All paths use shared sporting positions for complete ties.

## 1. Introduction and scientific motivation

The research question is how a fixed set of fantasy performances changes sporting results when the opponent schedule changes. Unlike the separately implemented 3.1.1 Monte Carlo batch engine, this module **does not** generate calendars or draw random numbers. It evaluates one fully specified schedule. The unpermuted original competition is an indispensable reference and does **not** require meeting the stronger one-factorization constraints imposed on alternative calendars. In-place heapsort remains the default; the optional composite-key AVL backend integrates generic `ranking_t` since 3.1.2.

## 2. Mathematical model

Let an even-sized team set $V$ contain $N$ teams and a source competition have rounds $r\in\{0,\ldots,R-1\}$. Each round maps to an observed Serie A matchday $d_r$ and has exactly $N/2$ directed fixtures. The observed team score $s_{i,r}$ depends only on team $i$ and mapped day $d_r$, not the opponent chosen by a calendar. Write $k$ for the maximal finalized prefix length, so all team scores are `FINAL` for $r<k$ and either $k=R$ or at least one score of round $k$ is pending.

The invariant intrinsic fantasy total for evaluated rounds is

```math
F_i(k)=\sum_{r=0}^{k-1}s_{i,r}.
```

For a match with goals $(g_h,g_a)$ computed by [`match.h`](../../native/include/match.h), the two corresponding records receive win/loss, draw/draw or loss/win. For each team, legacy points are $P_i=3W_i+D_i$ and $G_i=W_i+D_i+L_i$. The explicit policy path uses $P_i=p_wW_i+p_dD_i+p_lL_i$, with the configured nonnegative awards defined in the [sporting-policy reference](sporting-policy.md). Each scored match updates the goals-for and goals-against accumulators, with $\mathrm{GD}_i=\mathrm{GF}_i-\mathrm{GA}_i$ represented in `int64_t`.

The legacy sporting ordering key is lexicographic, descending:

```math
K_i=(P_i,F_i(k),\mathrm{GD}_i).
```

The scalar-policy path constructs a lexicographic key in the declared criterion order: championship points, selected fantasy total, goal difference, goals for or goals against (ascending), each used at most once. Championship points are mandatory but need not be first. The adjusted fantasy total sums each intrinsic score plus its applicable home bonus; final-cycle exclusion uses the entire scheduled round count, not the evaluated prefix. See [sporting policy](sporting-policy.md) for the exact formulas. Teams with identical effective sporting keys share their **sporting rank**; UUID order is used only for a deterministic display order. The numeric rank convention uses standard competition positions (`1, 1, 3`), not dense ranks.

## 3. Algorithm and design

`season_resolve` takes a source `competition_t`, optional selected `calendar_t`, `match_rules_t`, and a resolution scope. A `NULL` candidate means the **original competition fixtures**; a non-NULL candidate must independently pass `calendar_validate`, including matchday mapping and directed pair-frequency constraints.

**FINALIZED_PREFIX:** resolve every round before the first round containing any PENDING score; an empty prefix is valid. A FINAL score after the first incomplete round is not evaluated.

**FULL_SEASON:** require `competition_is_simulation_ready` and reject unfinished snapshots with `-EAGAIN`.

After validation, the resolver creates privately owned standings, fixture records, UUID values and ranking entries. It reads original fantasy scores by `(team_index, round_index)` even when the selected fixtures are permuted. At the end, entries are sorted and shared sporting ranks assigned. All published outputs are copies and survive source-object destruction. No partial results are exposed on failure.

`season_resolve_with_options()` adds a selectable backend. HEAPSORT retains the
legacy path; AVL constructs a domain-specific composite key for each team and
uses the generic hashmap/BOSTree `ranking_t` to enumerate sorted entries.
Shared sporting ranks are assigned after sorting, independently of UUID order.

`season_resolve_with_policy()` validates the explicit policy and uses the
configurable match and standings interfaces. Both intrinsic and home-adjusted
totals are accumulated with checked additions. The round-effective scoring
rules are also passed to `match_effective_home_score`, so no second bonus
convention exists. Adjusted totals are indexed by team identity, not display
position. The resolver constructs one immutable vector of six `int64_t`
values per team; unused slots are zero and goals against is negated after
widening. Both heapsort and AVL use the same policy keys and compare them
lexicographically. Legacy calls retain the original compact AVL key and
intrinsic-only accumulation path. No head-to-head policy is executable in
PR 3: return `-ENOTSUP` even if that criterion would be inactive.

## 4. Invariants and correctness

**Score invariance.** Each team contributes exactly one observed score for each selected round, so $F_i(k)$ is independent of the selected fixture matching. The implementation adds these scores in a separate team-major step, not via opponents; this prevents double-counting and links the invariant directly to the algorithm. Only the intrinsic total is necessarily calendar-invariant. In explicit resolutions each selected fixture also contributes its checked effective home score and intrinsic away score exactly once to the adjusted totals.

**Result accounting.** As each round is a perfect matching and every pair is updated atomically, each team receives exactly $k$ results. Thus $W_i+D_i+L_i=k$ and $P_i=p_wW_i+p_dD_i+p_lL_i$ (legacy awards 3/1/0). Each fixture contributes its home goals once to total GF and once to the opponent's total GA, and conversely for away goals, so

```math
\sum_{i\in V}\mathrm{GF}_i=\sum_{i\in V}\mathrm{GA}_i.
```

**Ranking independence.** Because UUIDs are sorted by binary value in `competition_t`, the original team index supplies a stable presentation-only tie key. A pair tied on every selected sporting criterion shares the same rank. Lexicographic comparison of fixed-width signed vectors is transitive, and negating widened goals against implements ascending order without overflow. Subsequent positions skip the occupied slots in standard competition ranking.

**Transaction boundary.** Every intermediate allocation and arithmetic check occurs before `*out` is assigned. On `-ENOMEM`, `-EOVERFLOW`, `-EINVAL`, `-ENOTSUP` or `-EAGAIN`, all privately constructed records are destroyed and no partial season result is published. The implementation does not mutate its source objects or generator RNG state.

## 5. Complexity

For $N$ teams and $k$ resolved rounds, fixture processing, copying and the fixed eight-threshold score conversion cost $\Theta(kN)$ time; ranking costs $O(N\log N)$ through the explicit in-place heapsort. The result owns $\Theta(kN+N)$ memory (fixture records, standings, UUIDs and sorted entries). A non-NULL candidate incurs additional `calendar_validate` work and temporary space; its independent complexity is specified in the [calendar paper](calendar.md). Lookup by rank index or fixture index is constant time, excluding caller-side formatting.

The alternative backend inserts $N$ keys in $O(N\log N)$ tree work, with
expected hashmap lookup and additional key copies and tree storage. The cost
of allocation and cache locality was studied for the legacy workload in [3.1.2](../research/results-3.1.2.md); PR 3 adds $O(N)$ adjusted totals and temporary scalar keys, with no new asymptotic sorting cost. Policy-specific performance remains to be measured.

## 6. Public C11 interface and ownership

[`include/season_resolution.h`](../../native/include/season_resolution.h) defines `season_resolution_scope_t`, `season_fixture_result_t`, `season_rank_entry_t` and the opaque `season_resolution_t`. `season_resolve` creates an owned result or sets the output pointer to NULL on failure; `season_resolution_destroy` releases every owned resource. Accessors return copies. Public indexes always use the same UUID-sorted team-index mapping as the source competition. The mutable `standings_t` remains internal to the completed season output; its public scored-match and goal-statistics APIs are covered in [standings](standings.md).

`season_resolution_options_t` selects `SEASON_RANKING_HEAPSORT` (default)
or `SEASON_RANKING_AVL`. Invalid options return `-EINVAL` and a NULL output.

`season_resolve_with_policy()` requires a non-NULL validated policy and
options, and accepts positive configurable first-goal thresholds.
`season_resolution_fantasy_totals_at()` copies a `season_fantasy_totals_t`
containing intrinsic, home-adjusted and selected ranking totals at the same
zero-based display position as `season_resolution_rank_at()`. The existing
`season_rank_entry_t.fantasy_total_tenths` always remains intrinsic. Both
new totals must fit uint32 even if the adjusted value is not selected;
legacy calls do not accumulate adjusted totals and the new accessor returns
`-ENOTSUP` for a valid position in a legacy result. Invalid arguments and
positions return `-EINVAL` and `-ERANGE`; outputs remain unchanged on error.

Results are single-threaded immutable snapshots after publication. Neither
selected calendars, scoring rules nor policies are modified or retained by
reference.

## 7. Verification

[`test_season_resolution.c`](../../tests/contracts/test_season_resolution.c) exercises the original baseline, generated alternatives, finalized-prefix stopping rules, empty prefixes, score invariance, shared ties and ownership. The historical 2026/27 regression fixture contains ten teams, 35 scheduled league rounds and the first eight rounds finalized. Forty precomputed fixture goal pairs are checked independently, together with all ten championship point totals, scope-local fantasy totals, goal differences, $\sum P_i=106$ and $\sum GF_i=166$. These finite observations do not imply uniform calendar sampling.

[`test_resolution_failures.c`](../../tests/adversarial/test_resolution_failures.c) exercises fault-injected construction and two-team rollback, legacy/scored state completeness and invalid arguments. The installed public C headers, Windows UCRT64, GCC Linux and sanitizer jobs remain release gates. No new CI result is asserted before the branch is tested on GitHub.

The [policy resolution contract](../../tests/contracts/test_policy_resolution.c)
enumerates all 261 ordered scalar subsets containing championship points,
with both total bases, three award configurations and both backends. Its
expected fixture goals and standings are precomputed, and rank positions are
calculated by counting strictly better teams and equal lower-UUID teams.
Additional cases cover original and generated schedules, reversed orientation,
partial final cycles, pending gaps, empty prefixes and owned results.
The [policy failure contract](../../tests/adversarial/test_policy_resolution_failures.c)
checks allocation rollback, unsupported/invalid policies, both total domains,
point and goal overflow, and exact comparison at the uint32 boundary.

## 8. Limitations

The one-shot resolver does not generate Monte Carlo samples, prove a distribution of calendar outcomes, rank incomplete goal-statistics collections or select arbitrary nonconsecutive round subsets. The intrinsic and adjusted totals include **only** resolved rounds, not any separately finalized scores occurring after a gap. All results assume opponent-independent historical fantasy performances, which is a counterfactual modeling assumption rather than an empirical causal claim. Head-to-head execution, policy-aware Monte Carlo and wire 2.0 remain subsequent PRs. Provider equivalence is not inferred from scalar tests.

## References

The [match scoring paper](match.md) specifies sporting goal rules. See the [competition snapshot](competition.md), [calendar mathematics](calendar.md), [standings](standings.md) and [research methodology](../research/methodology.md) for architectural assumptions and reproducibility limits. The source workbook and settings screenshot are described in the [3.1.0 milestone record](../milestones/3.1.0.md); academic scheduling context and source bibliography remain in [bibliography](../bibliography.md).
