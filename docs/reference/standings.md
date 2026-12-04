# Standings: mutable championship results

## Abstract

`standings_t` accumulates league points, win/draw/loss counters and optionally complete goals-for/against statistics for scored matches. It is separate from the immutable team-performance snapshot.

## 1. Introduction and scientific motivation

A team can win different numbers of matches under different calendars despite unchanged fantasy scores. Standings must therefore be fresh per simulation and never stored as permanent attributes of `team_t`.

## 2. Mathematical model

For each team, with wins $W$, draws $D$ and losses $L$, PR 2 permits explicit unsigned integer awards $p_w,p_d,p_l$. The general points invariant is

```math
P_{\rm league}=p_wW+p_dD+p_lL,\qquad G=W+D+L.
```

`G` is the number of recorded results. This is an **accumulation rule**, not a sporting tie-breaker or match outcome function.

## 3. Algorithm and design

An individual result increments its corresponding counter and adds the configured award. The original constructor selects 3/1/0; `standings_create_with_points` copies arbitrary uint32 awards, including reverse, equal or zero awards. Outcome enum values are identifiers, not numeric point awards. A scored match additionally updates each team's goals for, goals against and scored-match count. The result-oriented operations remain valid but do not reconstruct goals. All checked increments must fit within unsigned 32-bit integer bounds before either participant changes.

## 4. Invariants and correctness

`standings_record_match` and `standings_record_scored_match` are both atomic across both teams, including overflow failures. For each team, `complete` is derived from the equality `scored_matches == wins + draws + losses`; this comparison uses wide intermediates. A fresh or reset zero-game table is complete. Legacy-only and mixed histories are explicitly incomplete. The point identity remains true after any successful update and after `standings_reset`. A standings collection copies team UUIDs and its award configuration and can outlive its source competition. Reset preserves the configuration. Zero awards never suppress outcome or goal counters. Both participants' candidate states are checked before either changes.

## 5. Complexity

Storing one record per team uses $\Theta(N)$ space. Access by index and local result arithmetic are constant-time operations after validation. UUID lookup may require searching the retained identifier mapping, so no unspecified bound is promised.

## 6. Public C11 interface and ownership

[`standings.h`](../../native/include/standings.h) exposes `standings_create`, `standings_entry_at`, `standings_entry_for_uuid`, `standings_record_result`, `standings_record_match`, `standings_reset` and `standings_destroy`, with 3.1.0 additions `standings_record_scored_match` and `standings_goal_stats_at`. PR 2 adds `standings_create_with_points` and the public `championship_points_t` configuration from [sporting policy](sporting-policy.md). `standing_entry_t` retains its original published field layout; the opaque standings allocation privately owns goal counters and a copy of the awards. The `home` argument to `standings_record_match` identifies the fixture's first side and **does not introduce home advantage**.

## 7. Verification

Tests cover 3/1/0 accumulation, counters, UUID/index lookup, reset, invalid results, scored-match statistics, mixed legacy histories, atomic overflow and allocation failures. The [configurable standings contract](../../tests/adversarial/test_configurable_standings.c) additionally covers reverse, zero and maximum awards, configuration ownership, allocation failures at all four constructor allocation sites and checked two-team rollback. See [verification](../development/verification.md).

## 8. Limitations

`standings_t` does not compute fantasy goals or independently select ranked positions. [Match scoring](match.md) supplies outcomes and [season resolution](season-resolution.md) applies them. Manually updated standings with incomplete goal statistics must not be silently used for sporting goal-difference tie-breaking; the generic `ranking_t` remains separate.

## References

The implemented scoring rule is a project league convention, not a theorem derived from external research. See [3.0.11 milestone](../milestones/3.0.11.md) and the [archived standings contract](../archive/standings-contract-3.0.11.md).
