#!/usr/bin/env python3
"""Deterministic synthetic design generator, not a model fitted to league data."""
from __future__ import annotations

import argparse
from pathlib import Path

from policy_experiment import SCHEMA, write_json

SEEDS = (1301, 2027, 5489)


def design(teams, scope, seed, samples=32, backend="heapsort", method="recombine", mode="independent"):
    if teams not in (4, 8, 10, 12, 20) or scope not in ("FULL_SEASON", "FINALIZED_PREFIX"):
        raise ValueError("unsupported pilot dimension")
    # Three cycles, alternating the direction of every pair. A partial scope
    # ends after one cycle plus three rounds; later observations include a gap.
    period = teams - 1
    count = 3*period
    k = period+min(3, period-1) if scope == "FINALIZED_PREFIX" else count
    ids = [f"00000000-0000-4000-8000-{i+1:012d}" for i in range(teams)]
    order = list(range(teams))
    rounds, scores = [], []
    # Integer modular design, independent of Python's random implementation.
    # Score dispersion and team tiers are intentionally modest, not calibrated.
    for r in range(count):
        matches = []
        for f in range(teams//2):
            h,a = order[f],order[-1-f]
            if ((r%period)+f+(r//period))%2:
                h,a = a,h
            matches.append(dict(home_uuid=ids[h], away_uuid=ids[a]))
        rounds.append(dict(serie_a_matchday=r+1, fixtures=matches))
        for t in range(teams):
            # Keep some finalized cells after the first gap to exercise prefix gating.
            pending = r == k or (r > k and (r+t)%4 != 0)
            if scope == "FULL_SEASON":
                pending = False
            val = 610+5*((17*t+13*r+7*t*r+3*r*r+11*(t%3))%25)+10*(t%4)
            scores.append(dict(team_uuid=ids[t], serie_a_matchday=r+1,
                               points_tenths=0 if pending else val,
                               status="PENDING" if pending else "FINAL"))
        order = [order[0],order[-1],*order[1:-1]]
    def policy(awards, criteria, gate, basis):
        return dict(championship_points=dict(zip(("win","draw","loss"),awards)),
                    ranking_criteria=criteria, head_to_head_scope=gate, fantasy_total_basis=basis)
    scalar = ["championship_points","fantasy_total","goal_difference"]
    h2h = ["championship_points","head_to_head","fantasy_total","goal_difference"]
    arms = [
        ("scalar_intrinsic",policy((3,1,0),scalar,"resolved_rounds","intrinsic")),
        ("scalar_adjusted",policy((3,1,0),scalar,"resolved_rounds","home_adjusted")),
        ("h2h_resolved",policy((3,1,0),h2h,"resolved_rounds","home_adjusted")),
        ("h2h_completed",policy((3,1,0),h2h,"completed_season_only","home_adjusted")),
        ("reverse_completed",policy((0,1,3),h2h,"completed_season_only","home_adjusted")),
    ]
    return dict(schema=SCHEMA, competition=dict(teams=[dict(uuid=u,name=f"Synthetic {i+1}") for i,u in enumerate(ids)],
                                               rounds=rounds,scores=scores),scope=scope,samples=samples,
                ranking_backend=backend,generator=dict(method=method,sampling_mode=mode,seed=seed,
                    moves_per_sample=32,enable_three_round=True,three_round_attempts=4,three_round_node_limit=4000,
                    chain_warmup_moves=8 if mode=="chain" else 0,chain_thinning_moves=4 if mode=="chain" else 0),
                rules=dict(goal_thresholds_tenths=list(range(660,941,40)),post_eighth_step_tenths=40,
                    limit_victory_enabled=True,limit_victory_max_gap_tenths=5,limit_victory_include_subthreshold=False,
                    limit_draw_enabled=True,limit_draw_min_gap_tenths=30,limit_draw_include_subthreshold=False,
                    home_advantage_enabled=True,home_advantage_tenths=20,home_advantage_exclude_final_cycle=True),
                arms=[dict(id=name,policy=p) for name,p in arms])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output",type=Path)
    parser.add_argument("--teams",type=int,choices=(4,8,10,12,20),required=True)
    parser.add_argument("--scope",choices=("FULL_SEASON","FINALIZED_PREFIX"),required=True)
    parser.add_argument("--seed",type=int,required=True)
    parser.add_argument("--samples",type=int,default=32)
    parser.add_argument("--backend",choices=("heapsort","avl"),default="heapsort")
    parser.add_argument("--method",choices=("shuffle","recombine"),default="recombine")
    parser.add_argument("--mode",choices=("independent","chain"),default="independent")
    a=parser.parse_args()
    if a.output.exists():
        parser.error("output already exists")
    write_json(a.output,design(a.teams,a.scope,a.seed,a.samples,a.backend,a.method,a.mode))


if __name__=="__main__":
    main()
