#!/usr/bin/env python3
"""PR D integration checks against an installed (not build-tree) executable."""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "examples" / "python_subprocess_consumer"))
from crd_consumer import invoke, CRDResponseError, CRDTransportError

BINARY = os.environ.get("CRD_INSTALLED_JSON_BINARY")
FIXTURES = ROOT / "tests" / "fixtures" / "json_cli_v1"
FIXTURES_V2 = ROOT / "tests" / "fixtures" / "json_cli_v2"


@unittest.skipUnless(BINARY and Path(BINARY).is_file(), "requires installed crd-json")
class InstalledConsumerTests(unittest.TestCase):
    def fixture(self, name):
        return json.loads((FIXTURES / name).read_text(encoding="utf-8"))

    def test_version(self):
        cp = subprocess.run([BINARY, "--version"], input=b"", capture_output=True,
                            timeout=10, check=True)
        self.assertEqual(cp.stderr, b"")
        version = re.search(
            r"(?m)^project\(CentralRankingDogma VERSION ([0-9]+\.[0-9]+\.[0-9]+) LANGUAGES C\)$",
            (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"),
        )
        self.assertIsNotNone(version)
        self.assertEqual(cp.stdout, f"crd-json {version.group(1)}\n".encode("ascii"))

    def test_validate(self):
        request = self.fixture("validate.request.json")
        response, events = invoke(BINARY, request)
        self.assertTrue(response["ok"])
        self.assertEqual(response["result"]["team_count"], 2)
        self.assertEqual(events, [])

    def test_generate_and_replay(self):
        request = self.fixture("generate.request.json")
        response, _ = invoke(BINARY, request)
        self.assertEqual(response["result"]["calendar"]["kind"], "generated")
        replay = response["result"]["replay"]
        resolution = self.fixture("resolve-original.request.json")
        resolution["calendar"] = replay
        resolved, _ = invoke(BINARY, resolution)
        self.assertEqual(resolved["result"]["calendar_kind"], "generated")

    def test_simulate_progress_and_csv(self):
        request = self.fixture("simulate.request.json")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "observations.csv"
            response, events = invoke(BINARY, request, observations_file=path)
            self.assertEqual(response["result"]["completion"], "completed")
            self.assertTrue(events)
            self.assertEqual(events[-1]["accepted_samples"], 3)
            self.assertTrue(path.is_file())
            self.assertIn("team_uuid", path.read_text(encoding="utf-8").splitlines()[0])
            self.assertFalse(list(Path(tmp).glob("*.lb-partial-*")))

    def test_error_envelope(self):
        req = self.fixture("validate.request.json")
        req["schema_version"] = "invalid"
        with self.assertRaises(CRDResponseError) as caught:
            invoke(BINARY, req)
        self.assertEqual(caught.exception.code, "INVALID_SCHEMA_VERSION")
        self.assertEqual(caught.exception.exit_code, 2)

    def test_v2_resolve_and_replay(self):
        req = json.loads((FIXTURES_V2 / "generate.request.json").read_text(encoding="utf-8"))
        response, events = invoke(BINARY, req)
        self.assertEqual(response["schema_version"], "2.0")
        self.assertEqual(events, [])
        resolution = json.loads((FIXTURES_V2 / "resolve-original.request.json").read_text(encoding="utf-8"))
        resolution["calendar"] = response["result"]["replay"]
        resolved, _ = invoke(BINARY, resolution)
        result = resolved["result"]
        self.assertEqual(result["effective_sporting_policy"], resolution["sporting_policy"])
        self.assertEqual(result["calendar_kind"], "generated")
        self.assertEqual(result["standings"][0]["championship_points"], 3)
        self.assertEqual(result["standings"][1]["home_adjusted_fantasy_total_tenths"], 685)

    def test_v2_simulation_progress_and_csv(self):
        req = json.loads((FIXTURES_V2 / "simulate.request.json").read_text(encoding="utf-8"))
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "policy.csv"
            response, events = invoke(BINARY, req, observations_file=path)
            self.assertEqual(response["schema_version"], "2.0")
            self.assertEqual(response["result"]["accepted_samples"], 3)
            self.assertTrue(all(e["schema_version"] == "2.0" for e in events))
            self.assertEqual(events[-1]["accepted_samples"], 3)
            self.assertIn("home_adjusted_fantasy_total_tenths", path.read_text(encoding="utf-8").splitlines()[0])
            self.assertFalse(list(Path(tmp).glob("*.lb-partial-*")))

    def test_v2_error_envelope(self):
        req = json.loads((FIXTURES_V2 / "validate.request.json").read_text(encoding="utf-8"))
        del req["sporting_policy"]
        with self.assertRaises(CRDResponseError) as caught:
            invoke(BINARY, req)
        self.assertEqual(caught.exception.code, "INVALID_REQUEST")
        self.assertEqual(caught.exception.exit_code, 2)

    def test_timeout(self):
        # A deliberately slow independent child checks subprocess timeout and
        # reaping, without timing assumptions about the fast native C engine.
        with tempfile.TemporaryDirectory() as tmp:
            sleeper = Path(tmp) / "slow.py"
            sleeper.write_text("#!/usr/bin/env python3\nimport time\ntime.sleep(10)\n", encoding="utf-8")
            sleeper.chmod(0o755)
            with self.assertRaisesRegex(CRDTransportError, "timed out"):
                invoke(sleeper, self.fixture("validate.request.json"),
                       timeout=0.1, observations_file=None)


class ConsumerVersionContractTests(unittest.TestCase):
    """Independent consumer rejection behavior, without a native process."""

    def example(self, name):
        return json.loads((FIXTURES_V2 / name).read_text(encoding="utf-8"))

    def invoke_fake(self, request, response, *, status=0, events=()):
        cp = subprocess.CompletedProcess(args=["crd-json"], returncode=status,
            stdout=(json.dumps(response) + "\n").encode("utf-8"),
            stderr=b"".join((json.dumps(e) + "\n").encode("utf-8") for e in events))
        with mock.patch("crd_consumer.subprocess.run", return_value=cp) as run:
            try:
                return invoke("crd-json", request)
            finally:
                run.assert_called_once()  # Never silently retry with v1.

    def test_mismatched_success_and_post_dispatch_error_rejected(self):
        req = self.example("validate.request.json")
        success = self.example("validate.response.json")
        success["schema_version"] = "1.0"
        with self.assertRaisesRegex(CRDTransportError, "schema_version"):
            self.invoke_fake(req, success)
        error = self.example("error.response.json")
        error["schema_version"] = "1.0"
        with self.assertRaisesRegex(CRDTransportError, "schema_version"):
            self.invoke_fake(req, error, status=2)

    def test_bootstrap_version_error_is_not_a_retry(self):
        req = self.example("validate.request.json")
        error = self.example("error.response.json")
        error["schema_version"] = "1.0"
        error["error"].update(code="INVALID_SCHEMA_VERSION", path="/schema_version")
        with self.assertRaises(CRDResponseError) as caught:
            self.invoke_fake(req, error, status=2)
        self.assertEqual(caught.exception.code, "INVALID_SCHEMA_VERSION")
        error["request_id"] = None
        error["error"].update(code="INVALID_JSON", path=None)
        with self.assertRaises(CRDResponseError) as caught:
            self.invoke_fake(req, error, status=2)
        self.assertEqual(caught.exception.code, "INVALID_JSON")

    def test_configuration_and_total_mismatch_rejected(self):
        req = self.example("resolve-original.request.json")
        response = self.example("resolve.response.json")
        self.invoke_fake(req, response)
        response["result"]["effective_sporting_policy"]["fantasy_total_basis"] = "intrinsic"
        with self.assertRaisesRegex(CRDTransportError, "configuration"):
            self.invoke_fake(req, response)
        response = self.example("resolve.response.json")
        response["result"]["standings"][1]["fantasy_total_tenths"] = 665
        with self.assertRaisesRegex(CRDTransportError, "fantasy totals"):
            self.invoke_fake(req, response)

    def test_progress_identity_and_monotonicity_rejected(self):
        req = self.example("simulate.request.json")
        response = self.example("simulate.response.json")
        event = self.example("progress.event.json")
        self.invoke_fake(req, response, events=[event])
        for field, value in (("schema_version", "1.0"), ("request_id", "wrong"),
                             ("accepted_samples", event["attempts"] + 1), ("attempts", True)):
            with self.subTest(field=field):
                bad = dict(event, **{field: value})
                with self.assertRaises(CRDTransportError):
                    self.invoke_fake(req, response, events=[bad])
        with self.assertRaises(CRDTransportError):
            self.invoke_fake(req, response, events=[event, dict(event, attempts=1, accepted_samples=1)])
        with self.assertRaisesRegex(CRDTransportError, "terminal progress"):
            self.invoke_fake(req, response, events=[])


if __name__ == "__main__":
    unittest.main()
