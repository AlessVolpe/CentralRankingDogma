#!/usr/bin/env python3
"""Differential wire-1 check against a pre-v2 native executable.

Run against two real executables on the same host, not example responses.
Engine IDs are deliberately build-specific; generated recipes are replayed
against their originating executable before comparing results.
"""
from __future__ import annotations

import argparse
import copy
import itertools
import json
import subprocess
import tempfile
from pathlib import Path

from test_json_cli_v2_native import LEGACY, load, snapshot


def invoke(binary, request, observations=None):
    args = [str(binary)]
    if observations is not None:
        args += ["--observations-file", str(observations)]
    cp = subprocess.run(args, input=json.dumps(request).encode("utf-8"),
                        capture_output=True, timeout=30, check=False)
    if cp.stdout.count(b"\n") != 1 or not cp.stdout.endswith(b"\n"):
        raise RuntimeError(f"Invalid stdout from {binary}: {cp.stdout!r}")
    return cp.returncode, json.loads(cp.stdout), cp.stderr


def normalize(response):
    """Exclude only build identity, not version, sporting values or errors."""
    rc, body, progress = response
    body = copy.deepcopy(body)
    body["engine"]["id"] = "build-specific"
    if body.get("ok") and body.get("operation") == "generate":
        body["result"]["replay"]["expected_engine_id"] = "build-specific"
    return rc, body, progress


def compare(a, b, label):
    if normalize(a) != normalize(b):
        raise AssertionError(f"Wire-1 discrepancy: {label}\n{normalize(a)!r}\n{normalize(b)!r}")


def circle(n, rounds, pending=False):
    teams = list(range(n))
    base = []
    for _ in range(n-1):
        base.append([(teams[i], teams[n-1-i]) for i in range(n//2)])
        teams = [teams[0], teams[-1], *teams[1:-1]]
    pairings = [base[r % (n-1)] if (r//(n-1)) % 2 == 0 else
                [(a,h) for h,a in base[r % (n-1)]] for r in range(rounds)]
    scores = [[None if pending and r >= n else 590 + ((i*67+r*31+i*r*9) % 310)
               for i in range(n)] for r in range(rounds)]
    return snapshot(pairings, scores, n)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    binaries = [args.baseline.resolve(), args.candidate.resolve()]
    fixture_count = 0
    for path in sorted(LEGACY.glob("*.request.json")):
        req = json.loads(path.read_text(encoding="utf-8"))
        compare(*(invoke(b, req) for b in binaries), path.name)
        fixture_count += 1
    generated = load("generate-chain", LEGACY)
    resolutions = []
    for binary in binaries:
        rc, response, _ = invoke(binary, generated)
        if rc != 0:
            raise AssertionError(response)
        req = load("resolve-original", LEGACY)
        req.update(competition=generated["competition"], scope="FINALIZED_PREFIX",
                   calendar=response["result"]["replay"])
        resolutions.append(invoke(binary, req))
    compare(*resolutions, "same-build replay")
    if resolutions[0][0] != 0:
        raise AssertionError(resolutions[0])
    workloads = 0
    for n, backend, method, mode in itertools.product(
            (4,8,10), ("heapsort", "avl"), ("shuffle", "recombine"), ("independent", "chain")):
        req = load("simulate", LEGACY)
        pending = mode == "chain"
        req.update(competition=circle(n, 2*(n-1), pending), ranking_backend=backend,
                   scope="FINALIZED_PREFIX" if pending else "FULL_SEASON", requested_samples=8,
                   max_generation_attempts=8, generator=dict(method=method, sampling_mode=mode, seed=1301))
        req["rules"] = {"goal_thresholds_tenths":[660+40*i for i in range(8)],
            "post_eighth_step_tenths":40,"limit_victory_enabled":False,
            "limit_victory_max_gap_tenths":0,"limit_victory_include_subthreshold":False,
            "limit_draw_enabled":True,"limit_draw_min_gap_tenths":40,
            "limit_draw_include_subthreshold":False,"home_advantage_enabled":True,
            "home_advantage_tenths":20,"home_advantage_exclude_final_cycle":True}
        with tempfile.TemporaryDirectory() as tmp:
            outputs = [Path(tmp)/f"observations-{i}.csv" for i in range(2)]
            results = [invoke(b, req, file) for b,file in zip(binaries,outputs)]
            compare(*results, (n,backend,method,mode))
            if results[0][0] != 0 or results[0][1]["result"]["accepted_samples"] != 8:
                raise AssertionError(results[0])
            if outputs[0].read_bytes() != outputs[1].read_bytes():
                raise AssertionError(f"CSV discrepancy: {(n,backend,method,mode)}")
        workloads += 1
    print(f"Matched {fixture_count} legacy fixtures, one same-build replay, "
          f"{workloads} simulations ({8*workloads} accepted draws per executable), "
          f"{workloads} byte-identical observation CSVs.")


if __name__ == "__main__":
    main()
