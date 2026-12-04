# Match scoring: fixed-point goals and optional corrections

## Abstract

The `match.h` module provides an allocation-free, deterministic conversion from two finalized team fantasy scores into a scored head-to-head result. Historical inputs are represented in integer tenths. The default profile is the actual league's 66-point first-goal threshold, four-point goal intervals through the eighth goal, and a four-point interval thereafter. Two optional corrections, *limita vittoria* and *limita pareggio*, are disabled by default. Milestone 3.1.1 adds an optional, default-disabled home advantage in integer tenths and optional final-cycle exclusion; athlete-level bonus/malus is not implemented.

## 1. Introduction and scientific motivation

To compare championship outcomes under constrained fixture permutations, the same observed performance must yield the same goals regardless of opponent assignment or evaluation order. Score conversion is therefore pure: no stochastic process, global configuration, fixture identity or standings state is consulted. The domain rules follow the documented Leghe Fantacalcio *scontri diretti* options (Fantacalcio, n.d.). The user-supplied league-settings screenshot specifies the 66/4 default; the official guide explains that leagues may select variable goal bands and optional match corrections.

## 2. Mathematical model

Let $s\in\{0,\ldots,2^{32}-1\}$ denote a finalized, nonnegative fantasy score in tenths. Define strictly increasing integer thresholds $1\le T_1<T_2<\cdots<T_8\le 2^{32}-1$ and a positive post-eighth interval $\Delta_9$. The configurable native interface accepts this domain; legacy functions and wire 1.0 require $T_1=660$.

```math
G(s)=\sum_{j=1}^{8}\mathbf{1}[s\ge T_j]
+\mathbf{1}[s\ge T_8]\left\lfloor\frac{s-T_8}{\Delta_9}\right\rfloor.
```

For the default league, $(T_1,\ldots,T_8)=(660,700,740,780,820,860,900,940)$ and $\Delta_9=40$. In particular $G(659)=0$, $G(660)=1$, $G(940)=8$, $G(979)=8$, and $G(980)=9$. Configurations for other leagues may have irregular $T_2,\ldots,T_8$ and a different $\Delta_9$. The legacy first threshold must remain 660; PR 2 adds an explicit configurable-threshold interface.

For historical raw scores $(s_h,s_a)$ and a configured home bonus $b\ge 0$, use effective scores $s_h^*=s_h+b$ and $s_a^*=s_a$, rejecting unsigned overflow. Define $s_+=\max(s_h^*,s_a^*)$, $s_-=\min(s_h^*,s_a^*)$, $\delta=s_+-s_-$, and base goals $g_+=G(s_+)$, $g_-=G(s_-)$. The higher-scoring side is unambiguous when $s_h^*\ne s_a^*$. Disabling the bonus sets $b=0$.

- **Victory limitation:** if enabled, $g_+=g_-+1$ and $\delta\le X_v$, subtract one goal from the higher-scoring side. If $g_-=0$, this also requires the explicit `limit_victory_include_subthreshold` flag.
- **Draw limitation:** if enabled, $g_+=g_-$, $s_+>s_-$ and $\delta\ge X_d$, award one additional goal to the higher-scoring side. If $g_+=0$, this also requires the explicit `limit_draw_include_subthreshold` flag.

Both gap thresholds are in integer tenths, inclusive. The predicates are disjoint: one requires adjacent bands, the other equal bands. Correction conditions use **base** goals before applying either rule. Equal *effective* fantasy scores never activate a correction. With home advantage enabled, orientation influences both the effective score and correction eligibility.

## 3. Algorithm and design

The implementation performs eight threshold comparisons, then integer division above $T_8$. A single `match_result_t` retains the original unmodified scores, adjusted goals, and a `match_adjustment_t` value identifying the correction. `match_rules_default` and `match_rules_uniform` provide explicit reproducible profiles; alternative nonuniform thresholds can be assigned and checked using `match_rules_validate_configurable` (or `match_rules_validate` for legacy configurations). The season resolver suppresses home advantage on the last scheduling cycle if that flag is enabled, including an incomplete final cycle. The new `match_effective_home_score` helper uses the same checked home-score arithmetic as the scorer; its caller supplies already selected round-effective rules. It does not infer a scheduling cycle.

The input score must already be FINAL. The low-level function intentionally accepts numeric values rather than a `fantasy_score_t`: it cannot silently interpret PENDING as an observation. The season resolver is responsible for status validation.

## 4. Invariants and correctness

**Threshold monotonicity.** Since $T_{j+1}>T_j$ and $\Delta_9>0$, $G$ is nondecreasing. For each threshold $T_j$ with $j\le8$, crossing the boundary changes the corresponding indicator from zero to one; for $s\ge T_8$ each $\Delta_9$ tenths adds exactly one subsequent goal. Positive strictly increasing integer thresholds imply $T_8\ge8$ and $G(s)\le s$, so base goals fit `uint32_t` even at the minimum threshold. The configurable scorer checks goal adjacency by subtraction and checks a correction increment before writing it.

**Conditional orientation symmetry.** With home advantage disabled, exchanging input home and away scores exchanges the two result goal values without affecting their multiset or correction kind. With an active home bonus, exchanging the teams can change goals and the resulting outcome. Orientation is therefore significant in canonical schedule identity.

**Correction exclusivity.** `limit_victory` requires unequal adjacent base goal counts; `limit_draw` requires equal base goal counts. Their intersection is empty.

**Failure atomicity.** Validation precedes assignment of the returned value. On error, a non-NULL caller-owned result is unchanged. The implementation allocates no memory.

## 5. Complexity

With exactly eight configurable thresholds, goal conversion and optional corrections use $O(1)$ time and $O(1)$ auxiliary memory. This is independent of score magnitude and number of league rounds. No floating-point rounding or random sampling is performed.

## 6. Public C11 interface and ownership

[`include/match.h`](../../native/include/match.h) exposes `match_rules_t`, `match_result_t`, `match_rules_default`, `match_rules_uniform`, `match_rules_validate`, and `match_resolve_scores`. All inputs are borrowed and read-only; the returned result is copied into caller memory. Errors are `-EINVAL` for invalid arguments or configurations. Uniform-profile constructors also reject threshold arithmetic that cannot be represented. PR 2 adds `match_rules_uniform_from`, `match_rules_validate_configurable`, `match_resolve_scores_configurable` and `match_effective_home_score`. The new constructor reports `-EOVERFLOW` for unrepresentable thresholds; the legacy constructor retains `-EINVAL`. Home-score overflow is `-EOVERFLOW` in either scorer. All value outputs remain unchanged on failure. No global state exists. See [sporting policy](sporting-policy.md) for the future season integration.

## 7. Verification

[`test_match.c`](../../tests/contracts/test_match.c) covers boundary-adjacent values at every default threshold, goals nine through eleven, configurable post-eighth intervals, irregular bands, invalid rule profiles, equal-score immunity, both correction predicates and their below-threshold flags, operand exchange, and error-atomic output. The [historical ten-team regression](../../tests/contracts/test_season_resolution.c) supplies independent fixture-level expectations for the first eight completed rounds. It contains no scores above the eighth goal; post-eighth behavior is tested synthetically and is specified by the league-settings screenshot, **not** inferred from the workbook.

The [configurable match contract](../../tests/contracts/test_configurable_match.c) additionally exercises positive configurable thresholds, extreme integer boundaries, shared home-score arithmetic, correction predicates and legacy/configurable agreement on a fixed score grid.

## 8. Limitations

This module does not reconstruct athlete contributions, apply political scores, handle missing lineups or determine sport-specific draws beyond the documented optional corrections. Optional home advantage is evaluated before goal bands, using checked addition; the season resolver excludes it during the last (possibly incomplete) scheduling cycle when configured. Original match scores and team fantasy totals are never modified. Validation of the external platform's optional corrections for every possible league configuration is not established by the unmodified historical baseline. Integer tenths must be provided by the adapter; this module does not parse decimal floats.

## References

The external rules source is [Fantacalcio (n.d.), *Impostazione delle Opzioni Calcolo*](https://leghe.fantacalcio.it/guide-leghe-fantacalcio/gestione-lega/impostazione-delle-opzioni-calcolo-79), recorded in the [central bibliography](../bibliography.md) and [BibTeX](../references.bib). The concrete 66/4 defaults are supplied by the league-settings screenshot and the [3.1.0 milestone contract](../milestones/3.1.0.md). See [season-resolution reference](season-resolution.md) for score-status gating and reproducible standings.
