#!/usr/bin/env python3
"""Black-box wire 2.0 contracts; no bindings or private native headers."""
from __future__ import annotations

import copy
import csv
import json
import os
import signal
import statistics
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures" / "json_cli_v2"
LEGACY = ROOT / "tests" / "fixtures" / "json_cli_v1"
BINARY = os.environ.get("CRD_JSON_BINARY")
MAX = 2**32 - 1
try:
    from jsonschema import Draft202012Validator
except ImportError:
    Draft202012Validator = None


def load(name, directory=FIXTURES):
    return json.loads((directory / f"{name}.request.json").read_text(encoding="utf-8"))


def uuid(i):
    return f"00000000-0000-4000-8000-{i+1:012d}"


def snapshot(pairings, scores, n=4):
    """Rows contain team-indexed score tenths or None for PENDING."""
    return {
        "teams": [{"uuid": uuid(i), "name": f"Team {i}"} for i in range(n)],
        "rounds": [
            {"serie_a_matchday": r + 4, "fixtures": [
                {"home_uuid": uuid(h), "away_uuid": uuid(a)} for h, a in row
            ]} for r, row in enumerate(pairings)
        ],
        "scores": [
            {"team_uuid": uuid(i), "serie_a_matchday": r + 4,
             "points_tenths": value if value is not None else 0,
             "status": "FINAL" if value is not None else "PENDING"}
            for r, row in enumerate(scores) for i, value in enumerate(row)
        ],
    }


def default_configuration(req):
    req["rules"]["goal_thresholds_tenths"] = [660 + 40 * i for i in range(8)]
    req["rules"]["home_advantage_enabled"] = False
    req["rules"]["home_advantage_tenths"] = 0
    req["sporting_policy"] = {
        "championship_points": {"win": 3, "draw": 1, "loss": 0},
        "ranking_criteria": ["championship_points", "fantasy_total", "goal_difference"],
        "head_to_head_scope": "resolved_rounds", "fantasy_total_basis": "intrinsic",
    }
    return req


def legacy_result(result):
    result = copy.deepcopy(result)
    result.pop("effective_rules", None)
    result.pop("effective_sporting_policy", None)
    for key in ("standings", "baseline"):
        for row in result.get(key, []):
            row.pop("intrinsic_fantasy_total_tenths")
            row.pop("home_adjusted_fantasy_total_tenths")
    return result


@unittest.skipUnless(BINARY and Path(BINARY).is_file(), "set CRD_JSON_BINARY")
class NativeCliV2Contract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schemas = {}
        if Draft202012Validator is not None:
            for version, prefix in (("1.0", "leaderboard-cli-v1"), ("2.0", "crd-cli-v2")):
                for kind in ("response", "progress"):
                    cls.schemas[version, kind] = Draft202012Validator(json.loads(
                        (ROOT / "schemas" / f"{prefix}-{kind}.schema.json").read_text(encoding="utf-8")))

    def call(self, request, *, version="2.0", args=()):
        raw = request if isinstance(request, bytes) else json.dumps(request).encode("utf-8")
        cp = subprocess.run([BINARY, *args], input=raw, capture_output=True, timeout=30)
        self.assertTrue(cp.stdout.endswith(b"\n"), cp.stderr)
        self.assertEqual(cp.stdout.count(b"\n"), 1)
        self.assertLessEqual(len(cp.stdout), 8 * 1024 * 1024)
        response = json.loads(cp.stdout)
        self.assertEqual(response["schema_version"], version, response)
        self.assertEqual(response["ok"], cp.returncode == 0, response)
        if (version, "response") in self.schemas:
            self.schemas[version, "response"].validate(response)
        events = [json.loads(line) for line in cp.stderr.splitlines()]
        last = (0, 0)
        for event in events:
            self.assertEqual(event["schema_version"], version)
            self.assertEqual(event["request_id"], response["request_id"])
            self.assertEqual(event["event"], "progress")
            counts = event["attempts"], event["accepted_samples"]
            self.assertTrue(counts[0] >= last[0] and counts[1] >= last[1])
            self.assertLessEqual(counts[1], counts[0])
            last = counts
            if (version, "progress") in self.schemas:
                self.schemas[version, "progress"].validate(event)
        if response["ok"] and isinstance(request, dict):
            result = response["result"]
            self.assertEqual(response["request_id"], request["request_id"])
            self.assertEqual(response["operation"], request["operation"])
            if version == "2.0" and request["operation"] != "generate":
                self.assertEqual(result["effective_rules"], request["rules"])
                self.assertEqual(result["effective_sporting_policy"], request["sporting_policy"])
                basis = request["sporting_policy"]["fantasy_total_basis"]
                key = ("intrinsic_fantasy_total_tenths" if basis == "intrinsic"
                       else "home_adjusted_fantasy_total_tenths")
                for row in result.get("standings", result.get("baseline", [])):
                    self.assertEqual(row["fantasy_total_tenths"], row[key])
                    self.assertGreaterEqual(row["home_adjusted_fantasy_total_tenths"],
                                            row["intrinsic_fantasy_total_tenths"])
            else:
                self.assertNotIn("effective_rules", result)
                self.assertNotIn("effective_sporting_policy", result)
            if request.get("emit_progress"):
                self.assertTrue(events)
                self.assertEqual(last, (result["attempts"], result["accepted_samples"]))
            else:
                self.assertEqual(events, [])
        return cp.returncode, response, events

    def success(self, req, **kwargs):
        rc, response, events = self.call(req, **kwargs)
        self.assertEqual(rc, 0, response)
        return response["result"], events

    def error(self, req, code="INVALID_REQUEST", status=2, *, version="2.0", args=(), progress=False):
        rc, response, events = self.call(req, version=version, args=args)
        self.assertEqual((rc, response["error"]["code"]), (status, code), response)
        self.assertNotIn("result", response)
        if not progress:
            self.assertEqual(events, [])
        return response, events

    def test_explicit_config_required_and_cross_version_rejection(self):
        for name in ("validate", "resolve-original", "simulate"):
            for field in ("rules", "sporting_policy"):
                with self.subTest(name=name, field=field):
                    req = load(name)
                    req.pop(field)
                    response, _ = self.error(req)
                    self.assertEqual(response["error"]["path"], "/" + field)
                    req[field] = None
                    self.error(req)
            req = load(name)
            req["schema_version"] = "1.0"
            self.error(req, version="1.0")
        for field in ("rules", "sporting_policy"):
            req = load("generate")
            req[field] = load("validate")[field]
            self.error(req)
        req = load("validate")
        req["schema_version"] = "1.0"
        del req["sporting_policy"]
        self.error(req, version="1.0")

    def test_version_bootstrap_and_malformed_input(self):
        for version in ("3.0", "2", 2, None):
            req = load("validate")
            req["schema_version"] = version
            self.error(req, "INVALID_SCHEMA_VERSION", version="1.0")
        req = load("validate")
        del req["schema_version"]
        self.error(req, "INVALID_SCHEMA_VERSION", version="1.0")
        for raw in (b'{"schema_version":"2.0",',
                    b'{"schema_version":"2.0","schema_version":"1.0"}',
                    b'{"schema_version":"2.0","sporting_policy":{"win":1,"win":2}}',
                    b'{"schema_version":"2.0","a":"\xff"}',
                    b'{"schema_version":"2.0","a":"\\ud800"}',
                    b'{"schema_version":"2.0"} true'):
            self.error(raw, "INVALID_JSON", version="1.0")
        req = load("validate")
        req["request_id"] = "invalid id"
        response, _ = self.error(req)
        self.assertIsNone(response["request_id"])
        req = load("validate")
        req["operation"] = "unknown"
        self.error(req)
        self.error(b" " * (4 * 1024 * 1024 + 1), "LIMIT_EXCEEDED", version="1.0")

    def test_invalid_policy_fields_and_strict_integer_types(self):
        cases = [
            ("ranking_criteria", []),
            ("ranking_criteria", ["fantasy_total"]),
            ("ranking_criteria", ["championship_points", "championship_points"]),
            ("ranking_criteria", ["championship_points", "unexpected"]),
            ("ranking_criteria", ["championship_points", None]),
            ("ranking_criteria", ["championship_points"] * 7),
            ("head_to_head_scope", "completed_cycle_only"),
            ("head_to_head_scope", None),
            ("fantasy_total_basis", "adjusted"),
            ("fantasy_total_basis", 1),
            ("extra", True),
        ]
        for field, value in cases:
            req = load("validate")
            req["sporting_policy"][field] = value
            with self.subTest(field=field, value=value):
                self.error(req)
        for field in ("head_to_head_scope", "fantasy_total_basis", "championship_points", "ranking_criteria"):
            req = load("validate")
            del req["sporting_policy"][field]
            self.error(req)
        for value in (-1, MAX + 1, 1.0, 1.5, True, "1", None):
            req = load("validate")
            req["sporting_policy"]["championship_points"]["win"] = value
            self.error(req)
        for field in ("win", "draw", "loss"):
            req = load("validate")
            del req["sporting_policy"]["championship_points"][field]
            self.error(req)
        req = load("validate")
        req["sporting_policy"]["championship_points"]["extra"] = 1
        self.error(req)
        # Unused modes are still mandatory, not inferred from criterion order.
        req = load("validate")
        req["sporting_policy"]["ranking_criteria"] = ["championship_points"]
        self.success(req)
        req["sporting_policy"].pop("fantasy_total_basis")
        self.error(req)

    def test_native_rules_validation_and_snapshot_semantics(self):
        req = load("validate")
        result, _ = self.success(req)
        self.assertTrue(result["simulation_ready"])
        for field in req["rules"]:
            bad = copy.deepcopy(req)
            del bad["rules"][field]
            self.error(bad)
        for thresholds in ([0, 1, 2, 3, 4, 5, 6, 7], [650] * 8,
                           [650, 640, 740, 780, 820, 860, 900, 940],
                           [650] * 7, [650.0 + 40*i for i in range(8)]):
            bad = copy.deepcopy(req)
            bad["rules"]["goal_thresholds_tenths"] = thresholds
            self.error(bad)
        bad = copy.deepcopy(req)
        bad["rules"]["post_eighth_step_tenths"] = 0
        self.error(bad)
        bad = copy.deepcopy(req)
        bad["rules"]["home_advantage_enabled"] = 1
        self.error(bad)
        bad = copy.deepcopy(req)
        bad["rules"]["unknown"] = 0
        self.error(bad)
        bad = copy.deepcopy(req)
        bad["competition"]["teams"][1]["uuid"] = bad["competition"]["teams"][0]["uuid"]
        self.error(bad, "INVALID_SNAPSHOT", 3)
        # A valid snapshot may not satisfy the stricter calendar generator.
        req["competition"] = snapshot([[(0, 1), (2, 3)]] * 3, [[660]*4]*3)
        self.success(req)
        gen = load("generate")
        gen["competition"] = req["competition"]
        self.error(gen, "UNSUPPORTED_CALENDAR", 3)
        sim = load("simulate")
        sim["competition"] = req["competition"]
        self.error(sim, "UNSUPPORTED_CALENDAR", 3)

    def test_configurable_threshold_and_reverse_scoring(self):
        req = load("resolve-original")
        # With first threshold 650 and home bonus 20, 635 becomes 655.
        req["competition"]["scores"][0]["points_tenths"] = 635
        result, _ = self.success(req)
        home, away = req["competition"]["teams"]
        rows = {r["team_uuid"]: r for r in result["standings"]}
        self.assertEqual(result["standings"][0]["team_uuid"], away["uuid"])
        self.assertEqual((rows[home["uuid"]]["fantasy_total_tenths"],
                          rows[home["uuid"]]["intrinsic_fantasy_total_tenths"],
                          rows[home["uuid"]]["championship_points"]), (655, 635, 0))
        self.assertEqual(rows[away["uuid"]]["championship_points"], 3)
        fixture = result["fixtures"][0]
        self.assertEqual((fixture["home_fantasy_tenths"], fixture["home_goals"], fixture["away_goals"]), (635, 1, 0))
        req["sporting_policy"]["fantasy_total_basis"] = "intrinsic"
        intrinsic, _ = self.success(req)
        self.assertEqual(intrinsic["standings"][1]["fantasy_total_tenths"], 635)
        req["rules"]["home_advantage_exclude_final_cycle"] = True
        excluded, _ = self.success(req)
        self.assertEqual(excluded["fixtures"][0]["home_goals"], 0)
        self.assertEqual(excluded["standings"][0]["championship_points"], 1)
        legacy = copy.deepcopy(req)
        legacy["schema_version"] = "1.0"
        legacy.pop("sporting_policy")
        self.error(legacy, version="1.0")  # v1 still requires first threshold 660.

    def test_head_to_head_activation_and_nonrecursive_exact_cases(self):
        pairings = [[(0, 1), (2, 3)], [(0, 2), (1, 3)], [(0, 3), (1, 2)],
                    [(1, 0), (3, 2)], [(2, 0), (3, 1)], [(3, 0), (2, 1)]]
        req = default_configuration(load("resolve-original"))
        policy = req["sporting_policy"]
        policy["ranking_criteria"] = ["championship_points", "head_to_head"]
        scores = [[700,660,700,660], [700,660,660,700], [700,700,660,660], [660]*4, [None]*4, [None]*4]
        req["competition"] = snapshot(pairings, scores)
        self.error(req, "PENDING_SCORES", 3)
        req["scope"] = "FINALIZED_PREFIX"
        for backend in ("heapsort", "avl"):
            req["ranking_backend"] = backend
            for scope, order, ranks in (("resolved_rounds", [0,2,3,1], [1,2,2,4]),
                                        ("completed_season_only", [0,1,2,3], [1,2,2,2])):
                policy["head_to_head_scope"] = scope
                result, _ = self.success(req)
                self.assertTrue(result["provisional"])
                self.assertEqual(result["evaluated_rounds"], 4)
                self.assertEqual([x["team_uuid"] for x in result["standings"]], [uuid(i) for i in order])
                self.assertEqual([x["sporting_rank"] for x in result["standings"]], ranks)
        # Completed schedule, same first four rounds: the final-only criterion activates.
        req["competition"] = snapshot(pairings[:4], scores[:4])
        result, _ = self.success(req)
        self.assertFalse(result["provisional"])
        self.assertEqual([x["team_uuid"] for x in result["standings"]], [uuid(i) for i in [0,2,3,1]])
        # Case B: do not recalculate a smaller mini-table after the first refinement.
        req["competition"] = snapshot(pairings, [[700,660,660,700], [660,740,700,660],
            [700,700,660,660], [660]*4, [660,740,700,660], [700,660,700,660]])
        policy["ranking_criteria"].append("fantasy_total")
        result, _ = self.success(req)
        self.assertEqual([x["team_uuid"] for x in result["standings"]], [uuid(i) for i in [2,1,0,3]])
        # Empty prefix is a valid resolution but not a simulation.
        req["competition"]["scores"][0].update(status="PENDING", points_tenths=0)
        result, _ = self.success(req)
        self.assertEqual(result["fixtures"], [])
        self.assertTrue(all(x["sporting_rank"] == 1 and x["fantasy_total_tenths"] == 0 for x in result["standings"]))
        sim = load("simulate")
        sim.update(competition=req["competition"], scope="FINALIZED_PREFIX")
        self.error(sim, "PENDING_SCORES", 3)

    def test_generate_replay_and_default_equivalence(self):
        for name in ("validate", "generate", "resolve-original", "simulate", "simulate-advanced"):
            with self.subTest(name=name):
                legacy = load(name, LEGACY)
                req = load(name)
                if name != "generate":
                    default_configuration(req)
                a, _ = self.success(legacy, version="1.0")
                b, _ = self.success(req)
                self.assertEqual(a, legacy_result(b))
        # A generated recipe belongs to a build and snapshot, not a wire
        # version. Test both crossing directions on the same executable.
        gen = load("generate-chain")
        result, _ = self.success(gen)
        legacy_gen = copy.deepcopy(gen)
        legacy_gen["schema_version"] = "1.0"
        legacy_recipe, _ = self.success(legacy_gen, version="1.0")
        self.assertEqual(result["replay"], legacy_recipe["replay"])
        req = default_configuration(load("resolve-original"))
        req["calendar"] = result["replay"]
        req["competition"] = gen["competition"]
        req["scope"] = "FINALIZED_PREFIX"
        resolved, _ = self.success(req)
        self.assertEqual(resolved["calendar_kind"], "generated")
        legacy = copy.deepcopy(req)
        legacy["schema_version"] = "1.0"
        legacy.pop("sporting_policy")
        replayed, _ = self.success(legacy, version="1.0")
        self.assertEqual(replayed, legacy_result(resolved))
        req["calendar"]["expected_engine_id"] = "other-build"
        self.error(req, "REPLAY_MISMATCH", 3)

    def test_all_criteria_and_maximum_awards(self):
        req = load("resolve-original")
        req["sporting_policy"]["ranking_criteria"] = [
            "goals_against", "goals_for", "fantasy_total", "head_to_head",
            "goal_difference", "championship_points"]
        req["sporting_policy"]["championship_points"] = dict(win=MAX, draw=MAX, loss=MAX)
        for backend in ("heapsort", "avl"):
            req["ranking_backend"] = backend
            result, _ = self.success(req)
            self.assertEqual(result["standings"][0]["goals_against"], 0)
            self.assertTrue(all(r["championship_points"] == MAX for r in result["standings"]))
        sim = load("simulate")
        sim.update(rules=req["rules"], sporting_policy=req["sporting_policy"])
        batch, _ = self.success(sim)
        self.assertTrue(all(r["mean_championship_points"] == MAX for r in batch["basic"]["teams"]))
        self.assertTrue(all(r["variance_championship_points"] == 0 for r in batch["advanced"]["teams"]))

    def test_simulation_csv_replay_and_statistics(self):
        req = load("simulate")
        pairings = [[(0, 1), (2, 3)], [(0, 2), (1, 3)], [(0, 3), (1, 2)]]
        req["competition"] = snapshot(pairings, [[670,660,740,650],[690,730,660,640],[665,650,700,720]])
        req["generator"] = {"method":"shuffle", "sampling_mode":"independent", "seed":1301}
        req["requested_samples"] = req["max_generation_attempts"] = 6
        for basis in ("intrinsic", "home_adjusted"):
            req["sporting_policy"]["fantasy_total_basis"] = basis
            with tempfile.TemporaryDirectory() as tmp:
                dest = Path(tmp) / "observations.csv"
                batch, events = self.success(req, args=("--observations-file", str(dest)))
                self.assertEqual(batch["accepted_samples"], 6)
                self.assertEqual(events[-1]["accepted_samples"], 6)
                self.assertTrue(batch["observations_file"])
                self.assertEqual(list(Path(tmp).glob("*.lb-partial-*")), [])
                with dest.open(newline="", encoding="utf-8") as file:
                    reader = csv.DictReader(file)
                    self.assertEqual(reader.fieldnames[-2:], ["intrinsic_fantasy_total_tenths", "home_adjusted_fantasy_total_tenths"])
                    rows = list(reader)
                self.assertEqual(len(rows), 24)
                resolve = load("resolve-original")
                for k in ("competition", "rules", "sporting_policy", "scope"):
                    resolve[k] = req[k]
                baseline, _ = self.success(resolve)
                self.assertEqual(batch["baseline"], baseline["standings"])
                by_team = {uuid(i): [] for i in range(4)}
                for ordinal in range(1, 7):
                    gen = load("generate")
                    gen.update(competition=req["competition"], generator=req["generator"], sample_index=ordinal)
                    generated, _ = self.success(gen)
                    resolve["calendar"] = generated["replay"]
                    replay, _ = self.success(resolve)
                    expected = {r["team_uuid"]:r for r in replay["standings"]}
                    observed = rows[(ordinal-1)*4:ordinal*4]
                    self.assertEqual({row["team_uuid"] for row in observed}, set(expected))
                    for row in observed:
                        self.assertEqual((int(row["sample"]), int(row["attempt"])), (ordinal, ordinal))
                        target = expected[row["team_uuid"]]
                        self.assertEqual(int(row["fantasy_points_tenths"]), target["fantasy_total_tenths"])
                        for k in ("championship_points", "sporting_rank", "goal_difference",
                                  "intrinsic_fantasy_total_tenths", "home_adjusted_fantasy_total_tenths"):
                            self.assertEqual(int(row[k]), target[k], (ordinal, k))
                        by_team[row["team_uuid"]].append(target)
                for team in batch["basic"]["teams"]:
                    points = [r["championship_points"] for r in by_team[team["team_uuid"]]]
                    ranks = [r["sporting_rank"] for r in by_team[team["team_uuid"]]]
                    self.assertAlmostEqual(team["mean_championship_points"], statistics.mean(points))
                    self.assertAlmostEqual(team["mean_sporting_rank"], statistics.mean(ranks))
                for team in batch["advanced"]["teams"]:
                    records = by_team[team["team_uuid"]]
                    self.assertAlmostEqual(team["variance_championship_points"], statistics.pvariance(r["championship_points"] for r in records))
                    self.assertAlmostEqual(team["mean_goal_difference"], statistics.mean(r["goal_difference"] for r in records))
                    for f in team["rank_frequencies"]:
                        self.assertEqual(f["count"], sum(r["sporting_rank"] == f["rank"] for r in records))

    def test_partial_completion_and_zero_sample_views(self):
        req = load("simulate")
        req["unique_only"] = True
        req["max_generation_attempts"] = 3
        batch, _ = self.success(req)
        self.assertEqual((batch["completion"], batch["accepted_samples"]), ("attempt_limit", 1))
        req["uniqueness_memory_limit_bytes"] = 1
        for view in ("basic", "advanced", "both"):
            req["statistics"] = view
            batch, _ = self.success(req)
            self.assertEqual((batch["completion"], batch["accepted_samples"]), ("uniqueness_memory_limit", 0))
            self.assertEqual("basic" in batch, view != "advanced")
            self.assertEqual("advanced" in batch, view != "basic")
            for row in batch.get("basic", {}).get("teams", []):
                self.assertIsNone(row["mean_championship_points"])
                self.assertIsNone(row["mean_sporting_rank"])
            for row in batch.get("advanced", {}).get("teams", []):
                self.assertIsNone(row["variance_championship_points"])
                self.assertTrue(all(f["count"] == 0 for f in row["rank_frequencies"]))

    def test_late_overflow_never_publishes_csv(self):
        pairings = [[(0,3),(1,2)],[(0,2),(3,1)],[(0,1),(2,3)],
                    [(3,0),(2,1)],[(2,0),(1,3)],[(1,0),(3,2)]]
        # Team 2 is away in the first two original rounds; adding one bonus
        # overflows the cumulative total but not either individual score.
        comp = snapshot(pairings, [[650,650,MAX-1000,650],[650,650,900,650]]+[[None]*4]*4)
        req = default_configuration(load("simulate"))
        req.update(competition=comp, scope="FINALIZED_PREFIX", requested_samples=3,
                   max_generation_attempts=3, track_uniqueness=False)
        req.pop("uniqueness_memory_limit_bytes")
        req["rules"].update(home_advantage_enabled=True, home_advantage_tenths=200)
        gen = load("generate")
        gen["competition"] = comp
        # Discover a reproducible seed by inspecting actual generated schedules,
        # not by assuming an undocumented PRNG sequence across builds.
        for seed in range(128):
            generator = {"method":"shuffle", "sampling_mode":"independent", "seed":seed}
            gen["generator"] = generator
            found = []
            for i in (1,2):
                gen["sample_index"] = i
                g, _ = self.success(gen)
                found.append(any(f["home_uuid"] == uuid(2) for r in g["calendar"]["rounds"][:2] for f in r["fixtures"]))
            if found == [False, True]:
                req["generator"] = generator
                break
        else:
            self.fail("No late overflow seed in bounded search")
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "observations.csv"
            target.write_bytes(b"sentinel\n")
            _, events = self.error(req, "LIMIT_EXCEEDED", args=("--observations-file", str(target)), progress=True)
            self.assertEqual(events[-1]["accepted_samples"], 1)
            self.assertEqual(target.read_bytes(), b"sentinel\n")
            self.assertEqual(list(Path(tmp).glob("*.lb-partial-*")), [])
            # Same inputs are valid through the legacy intrinsic-only path.
            legacy = copy.deepcopy(req)
            legacy["schema_version"] = "1.0"
            legacy.pop("sporting_policy")
            result, _ = self.success(legacy, version="1.0")
            self.assertEqual(result["accepted_samples"], 3)
        # Validation certifies shape and configuration, not arithmetic for
        # every future calendar. Baseline overflow must fail at resolution.
        validate = load("validate")
        validate.update(competition=comp, rules=req["rules"], sporting_policy=req["sporting_policy"])
        validate["sporting_policy"]["championship_points"] = dict(win=MAX, draw=MAX, loss=MAX)
        self.success(validate)
        resolve = load("resolve-original")
        resolve.update(competition=comp, rules=validate["rules"], sporting_policy=validate["sporting_policy"], scope="FINALIZED_PREFIX")
        self.error(resolve, "LIMIT_EXCEEDED")

    def test_observation_io_errors_and_cleanup(self):
        req = load("simulate")
        with tempfile.TemporaryDirectory() as tmp:
            missing = Path(tmp) / "missing" / "observations.csv"
            self.error(req, "IO_ERROR", 5, args=("--observations-file", str(missing)))
            directory = Path(tmp) / "destination"
            directory.mkdir()
            self.error(req, "IO_ERROR", 5, args=("--observations-file", str(directory)), progress=True)
            self.assertTrue(directory.is_dir())
            self.assertEqual(list(Path(tmp).glob("*.lb-partial-*")), [])

    @unittest.skipUnless(os.name == "posix", "POSIX cooperative signals")
    def test_v2_signal_cancellation(self):
        req = load("simulate")
        req.update(requested_samples=10000, max_generation_attempts=10000,
                   track_uniqueness=False, unique_only=False)
        req.pop("uniqueness_memory_limit_bytes")
        with subprocess.Popen([BINARY], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE) as proc:
            assert proc.stdin is not None and proc.stderr is not None
            proc.stdin.write(json.dumps(req).encode("utf-8"))
            proc.stdin.close()
            proc.stdin = None
            first = proc.stderr.readline()
            self.assertTrue(first)
            self.assertEqual(json.loads(first)["schema_version"], "2.0")
            proc.send_signal(signal.SIGINT)
            stdout, stderr = proc.communicate(timeout=20)
        response = json.loads(stdout)
        self.assertEqual(proc.returncode, 0, (response, stderr))
        self.assertEqual(response["schema_version"], "2.0")
        result = response["result"]
        self.assertEqual(result["completion"], "cancelled")
        self.assertLess(result["accepted_samples"], req["requested_samples"])
        last = json.loads((first + stderr).splitlines()[-1])
        self.assertEqual(last["schema_version"], "2.0")
        self.assertEqual(last["accepted_samples"], result["accepted_samples"])
        if ("2.0", "response") in self.schemas:
            self.schemas["2.0", "response"].validate(response)

    def test_maximum_snapshot_and_output_bounds(self):
        n, rounds = 20, 80
        # Original-only resolution does not require generator compatibility.
        pairs = [(i, n-1-i) for i in range(n//2)]
        req = load("resolve-original")
        req["competition"] = snapshot([pairs]*rounds, [[660]*n]*rounds, n)
        result, _ = self.success(req)
        self.assertEqual(len(result["fixtures"]), 800)
        self.assertEqual(len(result["standings"]), 20)
        req["competition"]["rounds"].append(req["competition"]["rounds"][-1])
        self.error(req, "LIMIT_EXCEEDED")


if __name__ == "__main__":
    unittest.main()
