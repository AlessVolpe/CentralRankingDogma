"""Independent, standard-library-only client for the installed crd-json CLI.

This is an integration example, not the future Python service or a native binding.
"""
from __future__ import annotations

import argparse
import json
import subprocess
from pathlib import Path
from typing import Any


class CRDTransportError(RuntimeError):
    """The subprocess failed, timed out, or broke the wire protocol."""


class CRDResponseError(CRDTransportError):
    """The native engine returned a well-formed application error."""

    def __init__(self, code: str, message: str, exit_code: int):
        super().__init__(f"{code}: {message} (exit {exit_code})")
        self.code = code
        self.exit_code = exit_code


def invoke(binary: str | Path, request: dict[str, Any], *, timeout: float = 30.0,
           observations_file: str | Path | None = None) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    """Run exactly one request, returning the response and optional progress events.

    Raises CRDResponseError for native error envelopes and
    CRDTransportError for process/stream/protocol failures.
    """
    if timeout <= 0:
        raise ValueError("timeout must be positive")
    if not isinstance(request, dict):
        raise TypeError("request must be a JSON object")
    command = [str(binary)]
    if observations_file is not None:
        command.extend(["--observations-file", str(observations_file)])
    payload = (json.dumps(request, ensure_ascii=False, allow_nan=False,
                          separators=(",", ":")) + "\n").encode("utf-8")
    try:
        completed = subprocess.run(command, input=payload, capture_output=True,
                                   timeout=timeout, check=False)
    except subprocess.TimeoutExpired as exc:
        raise CRDTransportError(f"crd-json timed out after {timeout}s") from exc
    except OSError as exc:
        raise CRDTransportError(f"cannot execute crd-json: {exc}") from exc

    stdout = completed.stdout
    if len(stdout) > 8 * 1024 * 1024:
        raise CRDTransportError("response exceeds the 8 MiB limit")
    if not stdout.endswith(b"\n") or stdout.count(b"\n") != 1:
        raise CRDTransportError("expected one newline-terminated JSON response")
    try:
        response = json.loads(stdout.decode("utf-8"))
    except (UnicodeError, ValueError) as exc:
        raise CRDTransportError("invalid UTF-8 or JSON on stdout") from exc
    if not isinstance(response, dict):
        raise CRDTransportError("response must be a JSON object")
    requested_version = request.get("schema_version")
    version = response.get("schema_version")
    # Pre-dispatch failures use the historical v1 bootstrap envelope. Accept
    # an unsupported-version error from an older executable, never its v1
    # success as a v2 result, and never retry with an implicit policy.
    error = response.get("error")
    bootstrap = (version == "1.0" and response.get("ok") is False and
                 completed.returncode != 0 and not completed.stderr and
                 isinstance(error, dict) and
                 (error.get("code") == "INVALID_SCHEMA_VERSION" or
                  (response.get("request_id") is None and error.get("code") in
                   ("INVALID_JSON", "LIMIT_EXCEEDED", "RESOURCE_EXHAUSTED", "IO_ERROR"))))
    if not bootstrap and (version not in ("1.0", "2.0") or version != requested_version):
        raise CRDTransportError("response schema_version does not match request")
    engine = response.get("engine")
    if not isinstance(engine, dict) or not isinstance(engine.get("id"), str) or not engine["id"]:
        raise CRDTransportError("missing native engine identity")
    request_id = request.get("request_id")
    if response.get("request_id") != request_id:
        # Native parse failures are allowed a null request_id.
        if not (completed.returncode != 0 and response.get("request_id") is None):
            raise CRDTransportError("response request_id does not match request")

    events = []
    last_attempts = last_accepted = 0
    try:
        for line in completed.stderr.splitlines():
            if not line:
                continue
            event = json.loads(line.decode("utf-8"))
            if (not isinstance(event, dict) or event.get("event") != "progress" or
                    event.get("schema_version") != version or
                    event.get("request_id") != request_id or
                    request.get("operation") != "simulate" or not request.get("emit_progress")):
                raise ValueError("unexpected progress event")
            attempts, accepted = event.get("attempts"), event.get("accepted_samples")
            if (type(attempts) is not int or type(accepted) is not int or
                    not last_attempts <= attempts <= 100000 or
                    not last_accepted <= accepted <= min(attempts, 10000)):
                raise ValueError("invalid or nonmonotonic progress counters")
            last_attempts, last_accepted = attempts, accepted
            events.append(event)
    except (UnicodeError, ValueError) as exc:
        raise CRDTransportError("invalid progress stream on stderr") from exc

    ok = response.get("ok")
    if ok is True and completed.returncode == 0:
        if response.get("operation") != request.get("operation") or "result" not in response:
            raise CRDTransportError("success envelope missing operation or result")
        result = response["result"]
        if not isinstance(result, dict):
            raise CRDTransportError("success result must be a JSON object")
        if version == "2.0" and request.get("operation") != "generate":
            if (result.get("effective_rules") != request.get("rules") or
                    result.get("effective_sporting_policy") != request.get("sporting_policy")):
                raise CRDTransportError("effective sporting configuration does not match request")
            policy = result.get("effective_sporting_policy")
            if not isinstance(policy, dict) or policy.get("fantasy_total_basis") not in ("intrinsic", "home_adjusted"):
                raise CRDTransportError("invalid effective sporting policy")
            if request.get("operation") in ("resolve", "simulate"):
                rows = result.get("standings" if request["operation"] == "resolve" else "baseline")
                if not isinstance(rows, list) or not rows:
                    raise CRDTransportError("missing standings")
                key = policy["fantasy_total_basis"] + "_fantasy_total_tenths"
                total_fields = ("intrinsic_fantasy_total_tenths",
                                "home_adjusted_fantasy_total_tenths", "fantasy_total_tenths")
                for row in rows:
                    if (not isinstance(row, dict) or
                            any(type(row.get(field)) is not int or not 0 <= row[field] <= 4294967295
                                for field in total_fields) or
                            row["fantasy_total_tenths"] != row[key] or
                            row["home_adjusted_fantasy_total_tenths"] < row["intrinsic_fantasy_total_tenths"]):
                        raise CRDTransportError("inconsistent fantasy totals")
        elif "effective_rules" in result or "effective_sporting_policy" in result:
            raise CRDTransportError("unexpected sporting configuration in result")
        if request.get("operation") == "simulate" and request.get("emit_progress"):
            if not events or (last_attempts, last_accepted) != (result.get("attempts"), result.get("accepted_samples")):
                raise CRDTransportError("terminal progress does not match result")
        return response, events
    if ok is False and completed.returncode != 0:
        err = response.get("error")
        if isinstance(err, dict) and isinstance(err.get("code"), str) and \
                isinstance(err.get("message"), str):
            raise CRDResponseError(err["code"], err["message"], completed.returncode)
    raise CRDTransportError("process exit status disagrees with JSON envelope")


def main() -> int:
    parser = argparse.ArgumentParser(description="Consume an installed crd-json binary")
    parser.add_argument("binary", type=Path, help="installed crd-json path")
    parser.add_argument("request", type=Path, help="JSON request file")
    parser.add_argument("--timeout", type=float, default=30.0)
    args = parser.parse_args()
    request = json.loads(args.request.read_text(encoding="utf-8"))
    response, events = invoke(args.binary, request, timeout=args.timeout)
    print(json.dumps(response, indent=2, ensure_ascii=False))
    print(f"Progress events: {len(events)}", file=__import__("sys").stderr)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except CRDTransportError as exc:
        raise SystemExit(str(exc)) from exc
