#!/usr/bin/env python3
"""Run or audit the predeclared 3.2.0 matched-policy pilot matrix.

Each cell is one fixed synthetic snapshot and seed. Retain all replications;
no pooling across scopes, sizes, samplers, or backends is performed here.
"""
from __future__ import annotations

import argparse
import csv
import io
from pathlib import Path
import tempfile
import subprocess

from policy_experiment import capture, digest, encoded, read_json, require, sha, verify, write_json
from policy_pilot import design, SEEDS


SCHEMA = "crd-policy-pilot-matrix-v1"


def designs(samples):
    for n in (8, 10, 12):
        for scope in ("FULL_SEASON", "FINALIZED_PREFIX"):
            for seed in SEEDS:
                yield f"{n}-{scope.lower()}-{seed}-heap", design(n, scope, seed, samples)
    for scope in ("FULL_SEASON", "FINALIZED_PREFIX"):
        for backend, method, mode in (("avl", "recombine", "independent"),
                                      ("heapsort", "shuffle", "chain")):
            label = f"10-{scope.lower()}-1301-{backend}-{method}-{mode}"
            yield label, design(10, scope, 1301, samples, backend, method, mode)


def index_entry(root, label, summary):
    return dict(workload=label, manifest_sha256=sha(root/label/"manifest.json"), summary=summary)


def check_controls(root, records):
    identities = set()
    for record in records:
        m = read_json(root/record["workload"]/"manifest.json")
        identities.add((m["source_revision"], m["source_tree"], m["binary_sha256"], encoded(m["engine"])))
    require(len(identities)==1, "mixed native identity in pilot matrix")
    lookup = {r["workload"]: r["summary"] for r in records}
    for scope in ("full_season", "finalized_prefix"):
        heap = f"10-{scope}-1301-heap"
        avl = f"10-{scope}-1301-avl-recombine-independent"
        a, b = lookup[heap], lookup[avl]
        # Same exact generated calendars, rank distributions and aggregate
        # values. Only the declared final backend differs.
        ignored = {"ranking_backend", "design_sha256"}
        require({k:v for k,v in a.items() if k not in ignored} ==
                {k:v for k,v in b.items() if k not in ignored}, "backend result mismatch")
        for arm in a["arms"]:
            for suffix in ("observations.csv", "response.json"):
                name = f"{arm}.{suffix}"
                require(sha(root/heap/name) == sha(root/avl/name), "backend artifact mismatch")
    for r in records:
        s = r["summary"]
        pairs = {(p["left"],p["right"]): p for p in s["contrasts"]}
        if s["scope"] == "FULL_SEASON":
            require(pairs["h2h_resolved","h2h_completed"]["changed_team_draws"] == 0,
                    "full-season gate must be inactive as a contrast")
        else:
            require(pairs["scalar_adjusted","h2h_completed"]["changed_team_draws"] == 0,
                    "provisional completed-only head-to-head must be skipped")


def table(records):
    stream = io.StringIO(newline="")
    rows = []
    for record in records:
        s = record["summary"]
        for contrast in s["contrasts"]:
            rows.append(dict(workload=record["workload"], teams=s["teams"], scope=s["scope"],
                scheduled_rounds=s["scheduled_rounds"], evaluated_rounds=s["evaluated_rounds"],
                backend=s["ranking_backend"], method=s["generator"]["method"],
                mode=s["generator"]["sampling_mode"], seed=s["generator"]["seed"], samples=s["samples"],
                unique_evaluated_directed_calendars=s["unique_evaluated_directed_calendars"],
                manifest_sha256=record["manifest_sha256"], **contrast))
    writer=csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue().encode("utf-8")


def arm_table(records):
    stream = io.StringIO(newline="")
    rows = []
    for r in records:
        s = r["summary"]
        for arm, a in s["arms"].items():
            rows.append(dict(workload=r["workload"], teams=s["teams"], scope=s["scope"],
                scheduled_rounds=s["scheduled_rounds"], evaluated_rounds=s["evaluated_rounds"],
                backend=s["ranking_backend"], method=s["generator"]["method"],
                mode=s["generator"]["sampling_mode"], seed=s["generator"]["seed"], samples=s["samples"],
                arm=arm, policy_sha256=a["policy_sha256"],
                mean_abs_baseline_rank_displacement=a["mean_abs_baseline_rank_displacement"],
                shared_first_draws=a["shared_first_draws"],
                total_first_place_counts=sum(a["first_place_counts"].values())))
    writer=csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
    writer.writeheader()
    writer.writerows(rows)
    return stream.getvalue().encode("utf-8")


def matrix_metadata(records, samples):
    return dict(schema=SCHEMA, samples=samples, records=records)


def run(binary, directory, samples, revision, tree, build):
    require(not directory.exists(), "matrix destination already exists")
    directory.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory.parent,prefix=".policy-matrix-") as temporary:
        root=Path(temporary)/"matrix"
        root.mkdir()
        records=[]
        for label, d in designs(samples):
            summary=capture(binary,d,root/label,revision,tree,build)
            records.append(index_entry(root,label,summary))
        check_controls(root,records)
        write_json(root/"matrix.json",matrix_metadata(records,samples))
        (root/"contrasts.csv").write_bytes(table(records))
        (root/"arms.csv").write_bytes(arm_table(records))
        root.rename(directory)
    return records


def audit(root):
    require(root.is_dir() and not root.is_symlink(), "invalid matrix directory")
    saved=read_json(root/"matrix.json")
    require(set(saved)=={"schema","samples","records"} and saved["schema"]==SCHEMA
            and type(saved["samples"]) is int and 1<=saved["samples"]<=256, "invalid matrix metadata")
    expected=list(designs(saved["samples"]))
    require({p.name for p in root.iterdir()}=={name for name,_ in expected}|{"matrix.json","contrasts.csv","arms.csv"}, "matrix cell set mismatch")
    records=[]
    for label,d in expected:
        s=verify(root/label)
        require(s["design_sha256"]==digest(d), "matrix design changed")
        records.append(index_entry(root,label,s))
    check_controls(root,records)
    require(encoded(saved)==encoded(matrix_metadata(records,saved["samples"])) and
            (root/"contrasts.csv").read_bytes()==table(records) and
            (root/"arms.csv").read_bytes()==arm_table(records), "matrix summaries changed")
    return records


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest="command",required=True)
    execute=sub.add_parser("capture")
    execute.add_argument("binary",type=Path)
    execute.add_argument("directory",type=Path)
    execute.add_argument("--samples",type=int,default=32)
    for field in ("source-revision","source-tree","build-description"):
        execute.add_argument("--"+field,required=True)
    check=sub.add_parser("verify")
    check.add_argument("directory",type=Path)
    a=parser.parse_args()
    try:
        records=run(a.binary,a.directory,a.samples,a.source_revision,a.source_tree,a.build_description) if a.command=="capture" else audit(a.directory)
        print(f"Verified {len(records)} cells; {sum(r['summary']['samples'] for r in records)} matched calendar ordinals.")
    except (ValueError,TypeError,KeyError,OSError,subprocess.SubprocessError) as exc:
        parser.error(str(exc))


if __name__=="__main__":
    main()
