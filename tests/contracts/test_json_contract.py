"""Schema and example contract tests for implemented JSON CLI v1 and v2.

These fixtures are illustrative; they do not assert native algorithm outputs.
"""
from __future__ import annotations

import json
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[2]
SCHEMAS = ROOT / "schemas"
FIXTURES = ROOT / "tests" / "fixtures" / "json_cli_v1"


class JsonCliV1ContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.validators = {}
        for kind in ("request", "response", "progress"):
            path = SCHEMAS / f"leaderboard-cli-v1-{kind}.schema.json"
            data = json.loads(path.read_text(encoding="utf-8"))
            Draft202012Validator.check_schema(data)
            cls.validators[kind] = Draft202012Validator(data)

    def test_positive_fixtures(self) -> None:
        expected = {
            "validate.request.json": "request",
            "validate-pending.request.json": "request",
            "generate.request.json": "request",
            "generate-chain.request.json": "request",
            "resolve-original.request.json": "request",
            "resolve-prefix.request.json": "request",
            "resolve-generated.request.json": "request",
            "simulate.request.json": "request",
            "simulate-advanced.request.json": "request",
            "validate.response.json": "response",
            "generate.response.json": "response",
            "resolve.response.json": "response",
            "simulate.response.json": "response",
            "simulate-basic.response.json": "response",
            "simulate-advanced.response.json": "response",
            "error.response.json": "response",
            "progress.event.json": "progress",
        }
        for name, kind in expected.items():
            with self.subTest(fixture=name):
                data = json.loads((FIXTURES / name).read_text(encoding="utf-8"))
                self.validators[kind].validate(data)
        self.assertEqual(set(expected), {p.name for p in FIXTURES.glob("*.json")
                                         if not p.name.startswith(("invalid-", "semantic-"))})

    def test_invalid_fixtures(self) -> None:
        paths = sorted(FIXTURES.glob("invalid-*.json"))
        self.assertGreaterEqual(len(paths), 8)
        for path in paths:
            with self.subTest(fixture=path.name):
                kind = "request" if path.name.endswith(".request.json") else (
                    "response" if path.name.endswith(".response.json") else "progress")
                data = json.loads(path.read_text(encoding="utf-8"))
                self.assertFalse(self.validators[kind].is_valid(data))

    def test_semantic_rejection_is_separate(self) -> None:
        """JSON Schema cannot check duplicate UUIDs across snapshot records."""
        path = FIXTURES / "semantic-duplicate-team.request.json"
        data = json.loads(path.read_text(encoding="utf-8"))
        self.validators["request"].validate(data)
        teams = data["competition"]["teams"]
        self.assertEqual(teams[0]["uuid"], teams[1]["uuid"])

    def test_response_operations_have_disjoint_success_shapes(self) -> None:
        requests = ["validate", "generate", "generate-chain", "resolve-original", "resolve-generated", "resolve-prefix", "simulate", "simulate-advanced"]
        for name in requests:
            with self.subTest(operation=name):
                data = json.loads((FIXTURES / f"{name}.request.json").read_text(encoding="utf-8"))
                self.assertTrue(self.validators["request"].is_valid(data))
        for name in ("validate", "generate", "resolve", "simulate"):
            with self.subTest(operation=name):
                data = json.loads((FIXTURES / f"{name}.response.json").read_text(encoding="utf-8"))
                data["operation"] = "simulate" if name != "simulate" else "resolve"
                self.assertFalse(self.validators["response"].is_valid(data))


class JsonCliV2ContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.validators = {}
        for version, prefix in (("1.0", "leaderboard-cli-v1"), ("2.0", "crd-cli-v2")):
            for kind in ("request", "response", "progress"):
                path = SCHEMAS / f"{prefix}-{kind}.schema.json"
                data = json.loads(path.read_text(encoding="utf-8"))
                Draft202012Validator.check_schema(data)
                cls.validators[version, kind] = Draft202012Validator(data)

    def test_examples_are_versioned_and_strict(self):
        paths = sorted((ROOT / "tests" / "fixtures" / "json_cli_v2").glob("*.json"))
        self.assertGreaterEqual(len(paths), 20)
        for path in paths:
            with self.subTest(fixture=path.name):
                kind = ("request" if path.name.endswith(".request.json") else
                        "response" if path.name.endswith(".response.json") else "progress")
                data = json.loads(path.read_text(encoding="utf-8"))
                valid = not path.name.startswith("invalid-")
                self.assertEqual(self.validators["2.0", kind].is_valid(data), valid)
                self.assertFalse(self.validators["1.0", kind].is_valid(data))
                if valid and not path.name.startswith("semantic-"):
                    self.assertEqual(data["schema_version"], "2.0")

    def test_policy_shape_and_native_semantics_are_distinct(self):
        directory = ROOT / "tests" / "fixtures" / "json_cli_v2"
        validator = self.validators["2.0", "request"]
        data = json.loads((directory / "validate.request.json").read_text(encoding="utf-8"))
        p = data["sporting_policy"]
        for field in ("head_to_head_scope", "fantasy_total_basis", "championship_points", "ranking_criteria"):
            saved = p.pop(field)
            self.assertFalse(validator.is_valid(data))
            p[field] = saved
        for criteria in ([], ["fantasy_total"], ["championship_points"] * 2,
                         ["championship_points", "unknown"]):
            old = p["ranking_criteria"]
            p["ranking_criteria"] = criteria
            self.assertFalse(validator.is_valid(data))
            p["ranking_criteria"] = old
        p["ranking_criteria"] = ["championship_points"]
        validator.validate(data)
        p["championship_points"] = {"win": 4294967295, "draw": 0, "loss": 4294967295}
        validator.validate(data)
        # Ascending bands are semantic, not expressible using these schemas.
        nonascending = json.loads((directory / "semantic-nonascending-threshold.request.json").read_text(encoding="utf-8"))
        validator.validate(nonascending)
        self.assertEqual(nonascending["rules"]["goal_thresholds_tenths"][:2], [650, 650])

    def test_all_v1_successes_and_progress_reject_v2_schema(self):
        for path in FIXTURES.glob("*.json"):
            if path.name.startswith("invalid-"):
                continue
            kind = ("request" if path.name.endswith(".request.json") else
                    "response" if path.name.endswith(".response.json") else "progress")
            data = json.loads(path.read_text(encoding="utf-8"))
            self.assertFalse(self.validators["2.0", kind].is_valid(data))

    def test_response_operation_boundaries(self):
        directory = ROOT / "tests" / "fixtures" / "json_cli_v2"
        validator = self.validators["2.0", "response"]
        for name in ("validate", "resolve", "simulate", "generate"):
            data = json.loads((directory / f"{name}.response.json").read_text(encoding="utf-8"))
            validator.validate(data)
            if name == "generate":
                data["result"]["effective_sporting_policy"] = {}
            else:
                del data["result"]["effective_sporting_policy"]
            self.assertFalse(validator.is_valid(data))
        data = json.loads((directory / "simulate-advanced.response.json").read_text(encoding="utf-8"))
        data["result"]["basic"] = {"teams": []}
        self.assertFalse(validator.is_valid(data))


if __name__ == "__main__":
    unittest.main()
