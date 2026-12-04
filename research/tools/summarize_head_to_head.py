"""Summarize paired blocks from crd-head-to-head-compare (stdlib only).

Keep instrumented and ordinary runs separate. Ratios compare policies within
one size, regime, backend and block; repetitions inside a block are not
independent statistical observations.
"""
from __future__ import annotations

import argparse
import csv
import math
import statistics
import sys
from collections import defaultdict
from pathlib import Path


POLICIES = {"legacy", "scalar", "h2h"}
REGIMES = {"dense", "cohorts", "singletons"}
BACKENDS = {"heap", "avl"}
PROFILE_FIELDS = ("ranking_wall_seconds", "ranking_cpu_seconds",
                  "ranking_allocations", "ranking_requested_bytes")


def summarize(path: Path) -> list[dict[str, object]]:
    blocks: dict[tuple[int, int, int, str, int], dict[tuple[str, str], dict[str, str]]] = defaultdict(dict)
    profiled: bool | None = None
    checksums: dict[tuple[int, int, int, str], str] = {}
    with path.open(newline="", encoding="utf-8") as source:
        for row in csv.DictReader(source):
            n, rounds, block, iterations = (int(row[k]) for k in ("teams", "rounds", "block", "iterations"))
            scheduled = int(row.get("scheduled_rounds", rounds))
            regime, backend, policy = (row[k] for k in ("regime", "backend", "policy"))
            if (n < 2 or n > 128 or n % 2 or not 1 <= rounds <= scheduled <= 3*(n-1)
                    or rounds % (n-1) or scheduled % (n-1) or block < 0 or iterations <= 0
                    or regime not in REGIMES or backend not in BACKENDS or policy not in POLICIES):
                raise ValueError("invalid workload or cell identity")
            fields_present = [bool(row[k]) for k in PROFILE_FIELDS]
            if any(fields_present) != all(fields_present):
                raise ValueError("incomplete profile fields")
            has_profile = all(fields_present)
            if profiled is None:
                profiled = has_profile
            elif profiled != has_profile:
                raise ValueError("do not combine profiled and ordinary runs")
            for k in ("wall_seconds", "cpu_seconds") + (PROFILE_FIELDS[:2] if has_profile else ()):
                elapsed = float(row[k])
                if not math.isfinite(elapsed) or elapsed < 0 or (k.endswith("wall_seconds") and elapsed == 0):
                    raise ValueError("invalid or zero wall timing; increase iterations")
            if has_profile and any(int(row[k]) < 0 for k in PROFILE_FIELDS[2:]):
                raise ValueError("negative allocation diagnostic")
            key = n, scheduled, rounds, regime
            checksum = row["checksum"]
            if not checksum.isdecimal() or not 0 <= int(checksum) < 2**64:
                raise ValueError("invalid checksum")
            if checksums.setdefault(key, checksum) != checksum:
                raise ValueError("sporting result checksum mismatch")
            cells = blocks[n, scheduled, rounds, regime, block]
            if (backend, policy) in cells:
                raise ValueError("duplicate cell")
            cells[backend, policy] = row
    if not blocks:
        raise ValueError("no observations")
    groups: dict[tuple[int, int, int, str, str], list[tuple[float, float, float | None, int | None, int | None]]] = defaultdict(list)
    workload_blocks: dict[tuple[int, int, int, str], set[int]] = defaultdict(set)
    for (n, scheduled, rounds, regime, block), cells in blocks.items():
        if set(cells) != {(b, p) for b in BACKENDS for p in POLICIES}:
            raise ValueError("incomplete paired block")
        if len({r["iterations"] for r in cells.values()}) != 1:
            raise ValueError("unmatched iteration count")
        workload_blocks[n, scheduled, rounds, regime].add(block)
        for backend in sorted(BACKENDS):
            legacy, scalar, h2h = (cells[backend, p] for p in ("legacy", "scalar", "h2h"))
            extra_bytes = extra_calls = ranking_ratio = None
            if profiled:
                iterations = int(h2h["iterations"])
                ranking_ratio = float(h2h["ranking_wall_seconds"]) / float(scalar["ranking_wall_seconds"])
                byte_diff = int(h2h["ranking_requested_bytes"]) - int(scalar["ranking_requested_bytes"])
                call_diff = int(h2h["ranking_allocations"]) - int(scalar["ranking_allocations"])
                if byte_diff % iterations or call_diff % iterations:
                    raise ValueError("nonconstant per-resolution allocation difference")
                extra_bytes, extra_calls = byte_diff // iterations, call_diff // iterations
            groups[n, scheduled, rounds, regime, backend].append((float(h2h["wall_seconds"]) / float(scalar["wall_seconds"]),
                                                float(scalar["wall_seconds"]) / float(legacy["wall_seconds"]),
                                                ranking_ratio, extra_bytes, extra_calls))
    for n, scheduled, rounds in {key[:3] for key in workload_blocks}:
        sets = [workload_blocks[n, scheduled, rounds, regime] for regime in REGIMES]
        if not sets[0] or any(s != sets[0] for s in sets) or sets[0] != set(range(len(sets[0]))):
            raise ValueError("missing or unmatched regime blocks")
    output = []
    for (n, scheduled, rounds, regime, backend), data in sorted(groups.items()):
        ratios = [r[0] for r in data]
        result: dict[str, object] = {
            "teams": n, "scheduled_rounds": scheduled, "rounds": rounds, "regime": regime, "backend": backend, "blocks": len(data),
            "h2h_scalar_wall_median": f"{statistics.median(ratios):.6f}",
            "h2h_scalar_wall_min": f"{min(ratios):.6f}",
            "h2h_scalar_wall_max": f"{max(ratios):.6f}",
            "scalar_legacy_wall_median": f"{statistics.median(r[1] for r in data):.6f}",
            "h2h_scalar_ranking_wall_median": "", "extra_ranking_allocations": "",
            "extra_ranking_requested_bytes": "",
        }
        if profiled:
            ranking_ratios = [r[2] for r in data if r[2] is not None]
            bytes_set, calls_set = {r[3] for r in data}, {r[4] for r in data}
            if len(bytes_set) != 1 or len(calls_set) != 1:
                raise ValueError("inconsistent allocation differences across blocks")
            result.update(h2h_scalar_ranking_wall_median=f"{statistics.median(ranking_ratios):.6f}",
                          extra_ranking_allocations=next(iter(calls_set)),
                          extra_ranking_requested_bytes=next(iter(bytes_set)))
        output.append(result)
    return output


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("observations", type=Path)
    args = parser.parse_args()
    try:
        rows = summarize(args.observations)
    except (ValueError, KeyError, TypeError, OSError) as exc:
        parser.error(str(exc))
    writer = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)


if __name__ == "__main__":
    main()
