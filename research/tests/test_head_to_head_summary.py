"""Regression for paired mini-table experiment summaries."""
from __future__ import annotations

import csv
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from summarize_head_to_head import summarize


RESULTS = Path(__file__).resolve().parents[1] / "results" / "3.2.0"


def test_frozen_pilot_results() -> None:
    plain = summarize(RESULTS / "head-to-head-plain-pilot.csv")
    profile = summarize(RESULTS / "head-to-head-profile-pilot.csv")
    assert len(plain) == len(profile) == 18
    for p, q in zip(plain, profile):
        assert (p["teams"], p["regime"], p["backend"]) == (q["teams"], q["regime"], q["backend"])
        assert p["blocks"] == q["blocks"] == 6
        assert p["extra_ranking_requested_bytes"] == ""
        assert q["extra_ranking_requested_bytes"] == 4 * int(q["teams"])
        assert q["extra_ranking_allocations"] == 1


@pytest.mark.parametrize("corruption", ["missing", "duplicate", "checksum", "mixed_profile", "iterations"])
def test_reject_unmatched_blocks(tmp_path: Path, corruption: str) -> None:
    with (RESULTS / "head-to-head-profile-pilot.csv").open(newline="", encoding="utf-8") as source:
        reader = csv.DictReader(source)
        rows = list(reader)
    if corruption == "missing":
        rows.pop()
    elif corruption == "duplicate":
        rows.append(rows[0])
    elif corruption == "checksum":
        rows[0]["checksum"] = "0"
    elif corruption == "mixed_profile":
        rows[0]["ranking_wall_seconds"] = ""
    else:
        rows[0]["iterations"] = "1"
    path = tmp_path / "bad.csv"
    with path.open("w", newline="", encoding="utf-8") as target:
        writer = csv.DictWriter(target, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    with pytest.raises(ValueError):
        summarize(path)


def test_distinguish_scheduled_and_evaluated_cycles(tmp_path: Path) -> None:
    with (RESULTS / "head-to-head-plain-pilot.csv").open(newline="", encoding="utf-8") as source:
        rows = [r for r in csv.DictReader(source) if r["teams"] == "8"]
    extended = [dict(r, scheduled_rounds=str(cycles*7)) for cycles in (1, 3) for r in rows]
    path = tmp_path / "mixed-scopes.csv"
    with path.open("w", newline="", encoding="utf-8") as target:
        writer = csv.DictWriter(target, fieldnames=list(extended[0]))
        writer.writeheader()
        writer.writerows(extended)
    results = summarize(path)
    assert len(results) == 12
    assert {r["scheduled_rounds"] for r in results} == {7, 21}
    assert all(r["rounds"] == 7 and r["blocks"] == 6 for r in results)


def test_frozen_repeated_results() -> None:
    import hashlib
    import json
    metadata=json.loads((RESULTS/"head-to-head-repeated-evidence.json").read_text(encoding="utf-8"))
    paths=[RESULTS/f"head-to-head-{v}-repeated.csv" for v in ("plain","profile")]
    for path in paths:
        assert hashlib.sha256(path.read_bytes()).hexdigest()==metadata["observations"][path.name]
    plain,profile=(summarize(path) for path in paths)
    assert len(plain)==len(profile)==36
    for a,b in zip(plain,profile):
        assert (a["teams"],a["scheduled_rounds"],a["rounds"],a["regime"],a["backend"]) == (b["teams"],b["scheduled_rounds"],b["rounds"],b["regime"],b["backend"])
        assert a["scheduled_rounds"]==3*(a["teams"]-1)
        assert a["rounds"] in (2*(a["teams"]-1),3*(a["teams"]-1))
        assert a["blocks"]==b["blocks"]==6
        assert b["extra_ranking_allocations"]==1
        assert b["extra_ranking_requested_bytes"]==4*b["teams"]
