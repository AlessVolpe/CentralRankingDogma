#!/usr/bin/env python3
"""Capture and verify matched-calendar wire 2.0 policy experiments.

Research-only independent oracle; never used by the native engine or FDS.
Complete batches, all attempts accepted, fixed rules/backend across arms.
"""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import itertools
import json
import math
from pathlib import Path
import platform
import re
import statistics
import subprocess
import tempfile

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = "crd-policy-pairs-v1"
MANIFEST = "crd-policy-evidence-v1"
MAX = 2**32 - 1
FIELDS = (
    "sample", "attempt", "evaluated_directed_fingerprint", "team_uuid",
    "sporting_rank", "championship_points", "fantasy_points_tenths",
    "goal_difference", "goals_for", "goals_against",
    "intrinsic_fantasy_total_tenths", "home_adjusted_fantasy_total_tenths",
)
GENERATOR_FIELDS = {
    "method", "sampling_mode", "seed", "moves_per_sample", "enable_three_round",
    "three_round_attempts", "three_round_node_limit", "chain_warmup_moves",
    "chain_thinning_moves",
}
VALIDATORS = {
    name: Draft202012Validator(json.loads(
        (ROOT / "schemas" / f"crd-cli-v2-{name}.schema.json").read_text(encoding="utf-8")))
    for name in ("request", "response")
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def strict_json(raw):
    def pairs(items):
        result = {}
        for key, value in items:
            require(key not in result, "duplicate JSON key")
            result[key] = value
        return result

    def reject(value):
        raise ValueError(f"nonfinite JSON value: {value}")

    def finite(value):
        number = float(value)
        require(math.isfinite(number), "nonfinite JSON number")
        return number

    return json.loads(raw, object_pairs_hook=pairs, parse_constant=reject, parse_float=finite)


def read_json(path):
    return strict_json(path.read_bytes())


def encoded(value):
    return (json.dumps(value, sort_keys=True, separators=(",", ":"),
                       ensure_ascii=True, allow_nan=False) + "\n").encode("utf-8")


def write_json(path, value):
    path.write_bytes(encoded(value))


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def digest(value):
    return hashlib.sha256(encoded(value)).hexdigest()


def schema_hashes():
    return {name: sha(ROOT / "schemas" / f"crd-cli-v2-{name}.schema.json") for name in VALIDATORS}


def validate_wire(kind, value):
    error = next(VALIDATORS[kind].iter_errors(value), None)
    require(error is None, f"wire {kind} schema violation: {error.message if error else ''}")


def common(design, operation, label):
    return dict(schema_version="2.0", request_id=label, operation=operation,
                competition=design["competition"])


def generation_request(design, ordinal):
    return dict(common(design, "generate", f"draw-{ordinal}"),
                generator=design["generator"], sample_index=ordinal)


def simulation_request(design, arm):
    # Deliberately retain duplicate attempts. A complete common attempt
    # sequence, not a policy-dependent accepted subset, is the estimand.
    return dict(common(design, "simulate", arm["id"]), scope=design["scope"],
                generator=design["generator"], requested_samples=design["samples"],
                max_generation_attempts=design["samples"], statistics="both",
                track_uniqueness=True, unique_only=False,
                uniqueness_memory_limit_bytes=64 * 1024 * 1024,
                emit_progress=False, progress_every_attempts=1,
                ranking_backend=design["ranking_backend"], rules=design["rules"],
                sporting_policy=arm["policy"])


def design_check(design):
    def no_float(value):
        if isinstance(value, dict):
            for item in value.values():
                no_float(item)
        elif isinstance(value, list):
            for item in value:
                no_float(item)
        else:
            require(not isinstance(value, float), "design must use exact integer inputs")
    no_float(design)
    require(set(design) == {"schema", "competition", "scope", "generator", "samples",
                            "rules", "ranking_backend", "arms"} and design["schema"] == SCHEMA,
            "unknown design format")
    require(set(design["generator"]) == GENERATOR_FIELDS, "generator options must be explicit")
    require(type(design["samples"]) is int and 1 <= design["samples"] <= 256,
            "research runner supports 1..256 draws per seed")
    require(isinstance(design["arms"], list) and 2 <= len(design["arms"]) <= 8,
            "require 2..8 policy arms")
    ids, policies = set(), set()
    for arm in design["arms"]:
        require(set(arm) == {"id", "policy"} and isinstance(arm["id"], str)
                and re.fullmatch(r"[a-z][a-z0-9_]{0,30}", arm["id"]), "invalid arm identity")
        require(arm["id"] not in ids and digest(arm["policy"]) not in policies,
                "duplicate arm or policy")
        ids.add(arm["id"])
        policies.add(digest(arm["policy"]))
        validate_wire("request", simulation_request(design, arm))
        criteria = arm["policy"]["ranking_criteria"]
        require(len(set(criteria)) == len(criteria) and "championship_points" in criteria,
                "invalid ordered policy")
    validate_wire("request", generation_request(design, 1))
    rules = design["rules"]
    t = rules["goal_thresholds_tenths"]
    require(0 < t[0] and all(a < b for a, b in zip(t, t[1:])), "invalid goal thresholds")
    snapshot(design)


def snapshot(design):
    c = design["competition"]
    teams = sorted(t["uuid"] for t in c["teams"])
    days = [r["serie_a_matchday"] for r in c["rounds"]]
    require(len(teams) == len(set(teams)) and len(teams) % 2 == 0
            and len(days) == len(set(days)), "invalid team/day identities")
    cells = {(s["team_uuid"], s["serie_a_matchday"]): s for s in c["scores"]}
    require(len(cells) == len(c["scores"]) == len(teams)*len(days)
            and set(cells) == set(itertools.product(teams, days)), "incomplete score matrix")
    require(all(s["status"] == "FINAL" or s["points_tenths"] == 0 for s in cells.values()),
            "pending score is not zero")
    k = next((i for i, d in enumerate(days) if any(cells[t, d]["status"] != "FINAL"
                                                     for t in teams)), len(days))
    require(k > 0 and (design["scope"] == "FINALIZED_PREFIX" or k == len(days)),
            "research requires nonempty evaluated scope")
    return teams, days, cells, k


def schedule(design, rounds):
    """Independent constraints, including directed multiplicities and periodicity."""
    teams, days, _, _ = snapshot(design)
    require([r["serie_a_matchday"] for r in rounds] == days, "calendar day mapping mismatch")
    pairs = [sorted((f["home_uuid"], f["away_uuid"]) for f in r["fixtures"]) for r in rounds]
    undirected = [sorted(tuple(sorted(f)) for f in row) for row in pairs]
    period = len(teams) - 1
    for i, row in enumerate(pairs):
        require(sorted(t for f in row for t in f) == teams, "not a perfect matching")
        if i >= period:
            require(undirected[i] == undirected[i % period], "nonperiodic schedule")
    base = list(itertools.chain.from_iterable(undirected[:period]))
    require(len(set(base)) == len(base), "duplicate opponents in base cycle")
    source = Counter((f["home_uuid"], f["away_uuid"])
                     for r in design["competition"]["rounds"] for f in r["fixtures"])
    require(Counter(itertools.chain.from_iterable(pairs)) == source, "directed counts changed")
    return pairs


def fnv_words(words):
    h = 14695981039346656037
    for word in words:
        for byte in word.to_bytes(4, "little"):
            h = ((h ^ byte) * 1099511628211) % 2**64
    return f"{h:016x}"


def unordered_fingerprint(teams, days, pairs):
    idx = {t: i for i, t in enumerate(teams)}
    words = [len(teams), len(pairs)]
    for day, row in zip(days, pairs):
        opponents = dict(row + [(a, h) for h, a in row])
        words.extend([day, *(idx[opponents[t]] for t in teams)])
    return fnv_words(words)


def fingerprint(teams, pairs):
    """Documented native evaluated-directed FNV-1a, not full-calendar identity."""
    idx = {t: i for i, t in enumerate(teams)}
    words = [len(teams), len(pairs)]
    for row in pairs:
        for h, a in row:
            words.extend((idx[h], idx[a]))
    return fnv_words(words)


def goal_count(score, rules):
    thresholds = rules["goal_thresholds_tenths"]
    return sum(score >= t for t in thresholds) + max(0, score-thresholds[-1]) // rules["post_eighth_step_tenths"]


def goals(home, away, rules):
    scores = [home, away]
    g = [goal_count(s, rules) for s in scores]
    high = int(away > home)
    low = 1-high
    gap = scores[high]-scores[low]
    if (rules["limit_victory_enabled"] and g[high] == g[low]+1
            and gap <= rules["limit_victory_max_gap_tenths"]
            and (g[low] or rules["limit_victory_include_subthreshold"])):
        g[high] -= 1
    elif (rules["limit_draw_enabled"] and g[high] == g[low] and gap > 0
          and gap >= rules["limit_draw_min_gap_tenths"]
          and (g[high] or rules["limit_draw_include_subthreshold"])):
        g[high] += 1
    return g


def oracle(design, pairs, policy, context=None):
    """Slow reference: explicit tied groups and separate per-team encounter scans.

    Independent of the native key vector, sorting backends and aggregators.
    """
    teams, days, cells, k = context or snapshot(design)
    rules, awards = design["rules"], policy["championship_points"]
    entries = {t: dict(team_uuid=t, championship_points=0, wins=0, draws=0, losses=0,
                       played=k, goals_for=0, goals_against=0,
                       intrinsic_fantasy_total_tenths=0, home_adjusted_fantasy_total_tenths=0)
               for t in teams}
    matches = []
    final_start = ((len(days)-1)//(len(teams)-1))*(len(teams)-1)
    for ri, row in enumerate(pairs[:k]):
        bonus = rules["home_advantage_tenths"] if (rules["home_advantage_enabled"] and not (
            rules["home_advantage_exclude_final_cycle"] and ri >= final_start)) else 0
        for h, a in row:
            hs, aas = (cells[t, days[ri]]["points_tenths"] for t in (h, a))
            require(hs+bonus <= MAX, "reference effective score overflow")
            hg, ag = goals(hs+bonus, aas, rules)
            outcome = ("win", "loss") if hg > ag else ("loss", "win") if hg < ag else ("draw", "draw")
            hp, ap = (awards[o] for o in outcome)
            matches.append((h, a, hp, ap))
            for t, f, against, raw, extra, points, o in (
                (h, hg, ag, hs, bonus, hp, outcome[0]), (a, ag, hg, aas, 0, ap, outcome[1])):
                e = entries[t]
                e["championship_points"] += points
                e[{"win":"wins", "draw":"draws", "loss":"losses"}[o]] += 1
                e["goals_for"] += f
                e["goals_against"] += against
                e["intrinsic_fantasy_total_tenths"] += raw
                e["home_adjusted_fantasy_total_tenths"] += raw+extra
    for e in entries.values():
        require(all(v <= MAX for v in e.values() if isinstance(v, int)), "reference accumulator overflow")
        e["goal_difference"] = e["goals_for"]-e["goals_against"]
        e["fantasy_total_tenths"] = e[policy["fantasy_total_basis"]+"_fantasy_total_tenths"]
    groups = [teams]
    for criterion in policy["ranking_criteria"]:
        if criterion == "head_to_head" and policy["head_to_head_scope"] == "completed_season_only" and k != len(days):
            continue
        refined = []
        for group in groups:
            buckets = defaultdict(list)
            for t in group:
                if criterion == "head_to_head":
                    # No recursive mini-table recomputation after the split.
                    value = sum(hp if t == h else ap if t == a else 0
                                for h, a, hp, ap in matches if h in group and a in group)
                else:
                    value = entries[t]["fantasy_total_tenths" if criterion == "fantasy_total" else criterion]
                buckets[value].append(t)
            refined.extend(buckets[v] for v in sorted(buckets, reverse=criterion != "goals_against"))
        groups = refined
    rank = 1
    for group in groups:
        for t in group:
            entries[t]["sporting_rank"] = rank
        rank += len(group)
    return entries


def call(binary, request, observations=None):
    args = [str(binary)]
    if observations is not None:
        args += ["--observations-file", str(observations)]
    p = subprocess.run(args, input=encoded(request), capture_output=True, timeout=120, check=False)
    require(p.returncode == 0 and not p.stderr, f"native {request['operation']} failed (exit {p.returncode})")
    response = strict_json(p.stdout)
    envelope(request, response)
    return response


def envelope(request, response, engine=None):
    validate_wire("response", response)
    require(response["ok"] and response["request_id"] == request["request_id"]
            and response["operation"] == request["operation"], "response identity mismatch")
    if engine is not None:
        require(response["engine"] == engine, "mixed engine identities")


def artifact_names(design):
    return {"design.json", "calendars.json"} | {
        f"{a['id']}.{suffix}" for a in design["arms"]
        for suffix in ("request.json", "response.json", "observations.csv")}


def capture(binary, design, directory, source_revision, source_tree, build_description):
    design_check(design)
    binary = binary.resolve(strict=True)
    require(re.fullmatch(r"[0-9a-f]{40}", source_revision) and re.fullmatch(r"[0-9a-f]{40}", source_tree)
            and bool(build_description.strip()), "require declared source revision/tree and build description")
    require(not directory.exists(), "output directory already exists")
    directory.parent.mkdir(parents=True, exist_ok=True)
    binary_hash = sha(binary)
    # No published manifest or target directory if any execution/verification fails.
    with tempfile.TemporaryDirectory(dir=directory.parent, prefix=".policy-pairs-") as temp:
        work = Path(temp)/"evidence"
        work.mkdir()
        write_json(work/"design.json", design)
        generated = [call(binary, generation_request(design, i)) for i in range(1, design["samples"]+1)]
        write_json(work/"calendars.json", generated)
        engine = generated[0]["engine"]
        for arm in design["arms"]:
            label = arm["id"]
            req = simulation_request(design, arm)
            write_json(work/f"{label}.request.json", req)
            response = call(binary, req, work/f"{label}.observations.csv")
            write_json(work/f"{label}.response.json", response)
        require(sha(binary) == binary_hash, "executable changed during capture")
        manifest = dict(schema=MANIFEST, wire_version="2.0", engine=engine,
                        binary_sha256=binary_hash, source_revision=source_revision,
                        source_tree=source_tree, build_description=build_description,
                        platform=platform.platform(), python=platform.python_version(),
                        competition_sha256=digest(design["competition"]),
                        capture_tool_sha256=sha(Path(__file__)), wire_schema_sha256=schema_hashes(),
                        artifacts={name: sha(work/name) for name in sorted(artifact_names(design))})
        write_json(work/"manifest.json", manifest)
        result = verify(work)
        work.rename(directory)
    return result


def parse_rows(path):
    with path.open(newline="", encoding="utf-8") as source:
        reader = csv.DictReader(source)
        require(tuple(reader.fieldnames or ()) == FIELDS, "wrong policy observation header")
        for row in reader:
            require(set(row) == set(FIELDS) and all(v is not None for v in row.values()), "malformed CSV row")
            for name in FIELDS:
                if name not in {"team_uuid", "evaluated_directed_fingerprint"}:
                    require(re.fullmatch(r"-?(0|[1-9][0-9]*)", row[name]) is not None, "invalid integer observation")
                    row[name] = int(row[name])
            yield row


def close(a, b):
    return isinstance(a, (int, float)) and math.isfinite(a) and math.isclose(a, b, rel_tol=1e-10, abs_tol=1e-7)


def verify(directory):
    require(directory.is_dir() and not directory.is_symlink(), "invalid evidence directory")
    for name in ("manifest.json", "design.json"):
        require((directory/name).is_file() and not (directory/name).is_symlink(), "nonregular artifact")
    manifest = read_json(directory/"manifest.json")
    require(set(manifest) == {"schema", "wire_version", "engine", "binary_sha256", "source_revision",
                             "source_tree", "build_description", "platform", "python", "competition_sha256", "artifacts",
                             "capture_tool_sha256", "wire_schema_sha256"}
            and manifest["schema"] == MANIFEST and manifest["wire_version"] == "2.0", "invalid manifest version/fields")
    for key in ("binary_sha256", "competition_sha256", "capture_tool_sha256"):
        require(re.fullmatch(r"[0-9a-f]{64}", manifest[key]), "invalid digest")
    for key in ("source_revision", "source_tree"):
        require(re.fullmatch(r"[0-9a-f]{40}", manifest[key]), "invalid source identity")
    require(all(isinstance(manifest[k], str) and manifest[k].strip() for k in ("build_description", "platform", "python")), "missing environment")
    require(manifest["wire_schema_sha256"] == schema_hashes(), "wire schema identity mismatch")
    design = read_json(directory/"design.json")
    design_check(design)
    names = artifact_names(design)
    require(set(manifest["artifacts"]) == names and {p.name for p in directory.iterdir()} == names|{"manifest.json"},
            "missing or unexpected evidence artifact")
    for name in names|{"manifest.json"}:
        require((directory/name).is_file() and not (directory/name).is_symlink(), "nonregular artifact")
        if name != "manifest.json":
            require(sha(directory/name) == manifest["artifacts"][name], f"artifact hash mismatch: {name}")
    require(digest(design["competition"]) == manifest["competition_sha256"], "snapshot identity mismatch")
    context = snapshot(design)
    teams, days, _, k = context
    samples = design["samples"]
    original = schedule(design, design["competition"]["rounds"])
    generated = read_json(directory/"calendars.json")
    require(isinstance(generated, list) and len(generated) == samples, "incomplete calendar transcript")
    calendars, prefixes = [], []
    for i, response in enumerate(generated, 1):
        req = generation_request(design, i)
        envelope(req, response, manifest["engine"])
        result = response["result"]
        require(result["replay"] == dict(kind="generated", generator=design["generator"], sample_index=i,
                                         expected_engine_id=manifest["engine"]["id"]), "replay mismatch")
        pairs = schedule(design, result["calendar"]["rounds"])
        require(result["calendar"]["fingerprint"] == unordered_fingerprint(teams, days, pairs),
                "generated calendar fingerprint mismatch")
        calendars.append(pairs)
        prefixes.append(tuple(tuple(row) for row in pairs[:k]))
    unique = len(set(prefixes))
    summary, rank_vectors, baseline_vectors = {}, {}, {}
    diagnostics = None
    for arm in design["arms"]:
        label, policy = arm["id"], arm["policy"]
        req = simulation_request(design, arm)
        require(encoded(read_json(directory/f"{label}.request.json")) == encoded(req), "request not bound to design")
        response = read_json(directory/f"{label}.response.json")
        envelope(req, response, manifest["engine"])
        result = response["result"]
        require(result["completion"] == "completed" and result["attempts"] == result["requested_samples"] == result["accepted_samples"] == samples
                and result["evaluated_rounds"] == k and result["provisional"] == (k != len(days))
                and result["observations_file"] and result["statistics_view"] == "both"
                and encoded(result["effective_rules"]) == encoded(design["rules"])
                and encoded(result["effective_sporting_policy"]) == encoded(policy),
                "partial or inconsistent simulation")
        require(result["advanced"]["uniqueness"] == dict(tracked=True, unique_calendars=unique,
                                                        duplicate_attempts=samples-unique), "unique prefix counts mismatch")
        arm_diagnostics = result["advanced"]["calendar_diagnostics"]
        if diagnostics is None:
            diagnostics = arm_diagnostics
        require(diagnostics == arm_diagnostics, "generator diagnostics changed across policy arms")
        baseline = oracle(design, original, policy, context)
        expected_order = sorted(baseline.values(), key=lambda e: (e["sporting_rank"], e["team_uuid"]))
        require(result["baseline"] == expected_order, "baseline oracle mismatch")
        stats = {t: [] for t in teams}
        rows = iter(parse_rows(directory/f"{label}.observations.csv"))
        ranks = []
        for i, pairs in enumerate(calendars, 1):
            expected = oracle(design, pairs, policy, context)
            fp = fingerprint(teams, pairs[:k])
            ranks.append([expected[t]["sporting_rank"] for t in teams])
            for e in sorted(expected.values(), key=lambda e: (e["sporting_rank"], e["team_uuid"])):
                t = e["team_uuid"]
                row = next(rows, None)
                want = {f: e[f] for f in FIELDS if f in e}
                want.update(sample=i, attempt=i, evaluated_directed_fingerprint=fp,
                            fantasy_points_tenths=e["fantasy_total_tenths"])
                require(row == want, f"observation oracle mismatch: {label}, draw {i}, {t}")
                stats[t].append(e)
        require(next(rows, None) is None, "extra observation rows")
        basic = {r["team_uuid"]: r for r in result["basic"]["teams"]}
        advanced = {r["team_uuid"]: r for r in result["advanced"]["teams"]}
        require(sorted(basic) == sorted(advanced) == teams and len(result["basic"]["teams"]) == len(result["advanced"]["teams"]) == len(teams), "invalid statistics team set")
        for t, observations in stats.items():
            positions = [e["sporting_rank"] for e in observations]
            points = [e["championship_points"] for e in observations]
            b, a = basic[t], advanced[t]
            require(b["baseline_rank"] == baseline[t]["sporting_rank"] and a["observations"] == samples
                    and a["rank_frequencies"] == [{"rank": j, "count": positions.count(j)} for j in range(1, len(teams)+1)]
                    and close(b["first_place_frequency"], positions.count(1)/samples)
                    and close(b["mean_sporting_rank"], statistics.mean(positions))
                    and close(b["mean_championship_points"], statistics.mean(points))
                    and close(a["variance_championship_points"], statistics.pvariance(points))
                    and close(a["mean_goal_difference"], statistics.mean(e["goal_difference"] for e in observations)),
                    "native aggregate mismatch")
        base_ranks = [baseline[t]["sporting_rank"] for t in teams]
        baseline_vectors[label] = base_ranks
        rank_vectors[label] = ranks
        summary[label] = {
            "policy_sha256": digest(policy),
            "mean_abs_baseline_rank_displacement": statistics.mean(abs(x-y) for row in ranks for x,y in zip(row,base_ranks)),
            "mean_rank": {t: statistics.mean(row[j] for row in ranks) for j,t in enumerate(teams)},
            "baseline_rank": dict(zip(teams,base_ranks)),
            "first_place_counts": {t: sum(row[j] == 1 for row in ranks) for j,t in enumerate(teams)},
            "shared_first_draws": sum(row.count(1)>1 for row in ranks),
            "rank_frequencies": {t: [sum(row[j] == r for row in ranks) for r in range(1,len(teams)+1)] for j,t in enumerate(teams)},
        }
    contrasts = []
    for left,right in itertools.combinations(rank_vectors,2):
        a,b = rank_vectors[left],rank_vectors[right]
        contrasts.append(dict(left=left,right=right,
            mean_abs_rank_difference=statistics.mean(abs(x-y) for ar,br in zip(a,b) for x,y in zip(ar,br)),
            changed_team_draws=sum(x!=y for ar,br in zip(a,b) for x,y in zip(ar,br)),
            changed_first_place_sets=sum([x==1 for x in ar]!=[y==1 for y in br] for ar,br in zip(a,b)),
            baseline_rank_difference=statistics.mean(abs(x-y) for x,y in zip(baseline_vectors[left],baseline_vectors[right]))))
    return dict(schema="crd-policy-pairs-summary-v1", competition_sha256=manifest["competition_sha256"],
                design_sha256=digest(design), engine=manifest["engine"], binary_sha256=manifest["binary_sha256"],
                teams=len(teams), scheduled_rounds=len(days), evaluated_rounds=k,
                scope=design["scope"], generator=design["generator"], ranking_backend=design["ranking_backend"],
                samples=samples, unique_evaluated_directed_calendars=unique, calendar_diagnostics=diagnostics,
                full_calendar_sha256=[digest(p) for p in calendars], arms=summary, contrasts=contrasts)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    run = sub.add_parser("capture")
    run.add_argument("binary", type=Path)
    run.add_argument("design", type=Path)
    run.add_argument("directory", type=Path)
    for field in ("source-revision", "source-tree", "build-description"):
        run.add_argument("--"+field, required=True)
    check = sub.add_parser("verify")
    check.add_argument("directory", type=Path)
    replay = sub.add_parser("replay")
    replay.add_argument("directory", type=Path)
    replay.add_argument("binary", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "capture":
            result = capture(args.binary, read_json(args.design), args.directory,
                             args.source_revision,args.source_tree,args.build_description)
        else:
            result = verify(args.directory)
            if args.command == "replay":
                manifest = read_json(args.directory/"manifest.json")
                require(sha(args.binary) == manifest["binary_sha256"], "binary hash mismatch")
                with tempfile.TemporaryDirectory() as temp:
                    dest = Path(temp)/"replay"
                    capture(args.binary, read_json(args.directory/"design.json"), dest,
                            manifest["source_revision"], manifest["source_tree"], manifest["build_description"])
                    require(read_json(dest/"manifest.json")["artifacts"] == manifest["artifacts"],
                            "artifact replay mismatch")
        print(json.dumps(result, indent=2, sort_keys=True, allow_nan=False))
    except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
