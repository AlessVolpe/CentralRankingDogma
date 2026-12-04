# Central Ranking Dogma JSON CLI 2.0: sporting-policy contract

**Status:** accepted design, not implemented. Target native release 3.2.0.
The installed 3.1.4 executable only accepts wire `1.0`.

## Version selection and compatibility

The same `crd-json` executable will dispatch by the explicit root
`schema_version` string (`"1.0"` or `"2.0"`). There is no auto-upgrade or
implicit fallback. Preserve [wire 1.0](json-cli-v1.md), its three schema
files, accepted fields, defaults, match validation and response semantics.
Native package version and wire version are independent; `--version` remains
package version output. Clients must pin and verify executable identity and
select an explicitly supported wire version. Do not retry an unsupported
policy as a v1 request.

PR 6 will add separate `schemas/crd-cli-v2-request.schema.json`,
`schemas/crd-cli-v2-response.schema.json` and
`schemas/crd-cli-v2-progress.schema.json`, with Draft 2020-12 schemas and
fixtures under `tests/fixtures/json_cli_v2/`. These are planned paths.
Unknown and duplicate properties remain rejected at every object boundary;
semantic cross-field validation remains native. Keep the existing transport,
UTF-8, strict integer, output, timeout/cancellation and trusted observation-file
contracts unless explicitly modified below. In particular, preserve the v1
resource bounds (4 MiB stdin, 8 MiB stdout, 2–20 even teams, 1–80 rounds,
1–10,000 samples/ordinal, 1–100,000 attempts, 256 MiB uniqueness maximum).

## Requests

V2 reuses the v1 snapshot shape (`teams`, `rounds`, `scores`), envelope fields,
operation names, scope and generator semantics. For `validate`, `resolve`
and `simulate`, both the complete `rules` and complete `sporting_policy`
objects are required at root. `rules` uses all eleven existing field names
and types; only the semantic first-goal constraint changes to the positive
configurable domain defined in the [sporting-policy reference](../reference/sporting-policy.md).
`generate` remains policy-independent and forbids both objects; its input
shape otherwise matches v1. Scope and all other operation-specific fields
retain their v1 requirements/defaults. No provider identifier or FDS metadata
is interpreted as an implicit policy. An example policy (not a whole request):

```json
{
  "championship_points": {"win": 3, "draw": 1, "loss": 0},
  "ranking_criteria": [
    "championship_points",
    "head_to_head",
    "fantasy_total",
    "goal_difference"
  ],
  "head_to_head_scope": "completed_season_only",
  "fantasy_total_basis": "home_adjusted"
}
```

All three award fields are required unsigned 32-bit integers. Criteria are
ordered strings, one to six, unique, including `championship_points`; the
six allowed values and directions are defined in the sporting-policy paper.
Both `head_to_head_scope` (`resolved_rounds` or `completed_season_only`) and
`fantasy_total_basis` (`intrinsic` or `home_adjusted`) are required enum
strings, even if the corresponding criterion is absent. No unknown/nullable policy, duplicate criterion, partial object, preset name,
implicit default, extra property or arbitrary direction field is accepted.
The schema can enforce basic shape, range, uniqueness and mandatory criterion;
native code checks the full semantic contract and arithmetic.

## Operations and responses

| Operation | V2 contract |
| --- | --- |
| `validate` | Validate snapshot and both explicit configurations; retain snapshot counts and readiness fields |
| `generate` | Same calendar operation and replay recipe as v1; no sporting configuration |
| `resolve` | Evaluate the selected original/replayed calendar under the explicit rules and policy |
| `simulate` | Evaluate the original baseline and each draw with exactly the same rules and policy |

A successful v2 `validate`, `resolve` or `simulate` result adds required
`effective_rules` and `effective_sporting_policy` objects, with the same
complete field shapes as the input. V2 resolution and simulation baseline
standings also expose the two explicit fantasy totals described below. They are the effective configured values before per-round
home advantage exclusion, not a list of per-fixture adjustments. `validate`
checks the snapshot and configuration validity, not successful arithmetic for
every future calendar. `simulation_ready` retains its score-completeness
meaning, not a promise of generation or resolution feasibility.

Retain existing v1 standings field names and types in v2, with explicit v2
semantics: championship points use configured awards; `fantasy_total_tenths`
is the selected ranking-basis total. Each v2 standings row also requires
`intrinsic_fantasy_total_tenths` and `home_adjusted_fantasy_total_tenths`, both
uint32, with the selected value equal to the corresponding explicit field.
The match result's raw score fields retain their existing meaning. The
provider profile skips head-to-head until the supplied full schedule is
finalized, not just until a round-robin cycle ends; results remain provisional
under the existing scope rule. Sporting ranks remain standard competition
ranks and UUID order remains presentation only.

Basic and advanced views, nullable zero-sample estimates, partial-completion
statuses, per-team rank frequencies and statistical denominators retain v1
semantics. The v1 CSV format and intrinsic total semantics remain unchanged.
PR 5 implements native policy-aware observation CSV with appended
`intrinsic_fantasy_total_tenths` and `home_adjusted_fantasy_total_tenths`;
`fantasy_points_tenths` is the selected ranking total. The policy-aware
native summary has a `policy_aware` marker. PR 6 must explicitly specify and
test the v2 transport representation using the native policy-aware batch API
and preserve the existing wire 1.0 CSV shape. Bind the CSV to the complete effective configuration in
application provenance; never interpret an adjusted column as intrinsic. Do not echo
rules/policy in v1 results or add them to the policy-independent generated
calendar replay recipe. For new research, the application must record the
wire version, native version and build identity, source snapshot identity,
complete effective rules/policy, scope, generator configuration, sample
ordinal or batch options and result identity together; a seed alone is not
a replay contract. A changed policy is a different experiment even if a
calendar recipe is identical. The existing `expected_engine_id` mismatch
continues to fail instead of silently replaying against a different build.

## Error and progress semantics

For a syntactically parsed root with recognized version, use that version in
success/error envelopes and, for v2, progress records. Before a version can
be recognized (invalid JSON, absent or unsupported version), emit the existing
v1 error envelope as the bootstrap format; no request is executed. Consumers
must accept this fallback only for pre-dispatch failure, never for a v2 success.
Reuse v1 exit codes and error vocabulary: malformed/missing/invalid policy or
rules map to `INVALID_REQUEST` (exit 2, field JSON Pointer when available),
unsupported version to `INVALID_SCHEMA_VERSION`, unrepresentable sporting
arithmetic to `LIMIT_EXCEEDED` (exit 2), invalid snapshot to `INVALID_SNAPSHOT`,
replay mismatch to `REPLAY_MISMATCH`. Preserve existing resource and I/O error
mapping. No partial success or finalized observation CSV on real arithmetic
failure. The v2 progress schema uses `schema_version: "2.0"` with the same
monotonic progress counters and request identity as v1. No progress from a
rejected request.

## FDS boundary

FDS 0.3.0 stores an independent canonical snapshot format 1 with a nullable
sporting policy, format/origin metadata and a historical CRD compatibility
classification. The adapter will project the explicit sporting fields and
rule configuration into the selected wire request, not forward the entire
snapshot or reinterpret a historical digest. Unknown policy is not a legacy
default. The stored FDS 0.3.0 declared policy lacks the two new semantic fields.
FDS 0.4.0 must explicitly resolve them, through a reviewed versioned policy
representation or separately recorded execution configuration; never infer
provider semantics merely from criterion order. An explicitly identified
legacy native-reference policy has intrinsic totals and the legacy criteria;
its translation can select `resolved_rounds` explicitly. Preserve frozen
snapshot bytes, origin metadata and digest, and bind the chosen execution
semantics to experiment provenance. The application must reject missing, invalid or unsupported sporting
semantics before policy-dependent execution; generation alone does not certify
resolution.
Provider compatibility is a separate claim requiring evidence, not a native
wire success flag. FDS's first-threshold constraint, including persistence
validation, must be migrated deliberately for new configurations in 0.4.0;
existing frozen revisions and canonical identifiers remain unchanged.
The adapter must also establish that input scores exclude home advantage;
provider cumulative adjusted totals are not interchangeable with intrinsic
observations. Half-point provider increments and the candidate provider
profile are adapter compatibility checks, not restrictions on the general
native wire domain.

## Acceptance

PR 6 must verify strict v1 compatibility, positive and negative v2 schema
examples, actual executable dispatch, per-operation configuration rules,
versioned errors and progress, configuration echo, legacy/default equivalence,
independent consumers, overflow, replay and bounded I/O. Include both total
bases and scope enums, missing/invalid enum values, complete/prefix gating,
selected-total consistency, adjusted-total overflow and versioned CSV semantics. Tests must distinguish
schema validity, native validity, runnable calendars and provider compatibility.
No new schema or executable capability is claimed in PR 1.
