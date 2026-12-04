# Central Ranking Dogma JSON CLI 2.0: sporting-policy contract

**Status:** implemented in 3.2.0 development PR 6. The published v3.1.4
release accepts only wire `1.0`; development builds implement both versions.
No new package release is implied by implementation acceptance.

## Version selection and compatibility

The same `crd-json` executable dispatches by the explicit root
`schema_version` string (`"1.0"` or `"2.0"`). There is no auto-upgrade or
implicit fallback. [Wire 1.0](json-cli-v1.md), its three schema files,
accepted fields, defaults, match validation and response semantics are retained.
Native package version and wire version are independent; `--version` remains
package version output. Clients must pin and verify executable identity and
select an explicitly supported wire version. Do not retry an unsupported
policy as a v1 request. The compiled `engine.id` includes source content,
compiler/configuration and selected build options. CMake reconfigures on
native source/header content changes, so an incremental edit refreshes the
identity. This is a conservative replay guard, not a cryptographic digest
of the installed binary; record and verify the actual artifact separately.

The separate Draft 2020-12 contracts and illustrative fixtures are:

- [Request schema](../../schemas/crd-cli-v2-request.schema.json)
- [Response schema](../../schemas/crd-cli-v2-response.schema.json)
- [Progress schema](../../schemas/crd-cli-v2-progress.schema.json)
- [Example resolution request](../../tests/fixtures/json_cli_v2/resolve-original.request.json)
- [Example simulation response](../../tests/fixtures/json_cli_v2/simulate.response.json)

The examples use illustrative build identity; a generated replay recipe must
be obtained from the executable actually used. The policy-independent replay
recipe has no wire-version field and can be reused across v1 and v2 on the
same build and source snapshot.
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
native code checks the full semantic contract and arithmetic. JSON Schema
integer typing alone does not distinguish an integer token from a mathematically
integral decimal such as `1.0`; the native transport rejects decimal/exponent
tokens for all integer fields. Duplicate JSON members also require parser
validation.

## Operations and responses

| Operation | V2 contract |
| --- | --- |
| `validate` | Validate snapshot and both explicit configurations; retain snapshot counts and readiness fields |
| `generate` | Same calendar operation and replay recipe as v1; no sporting configuration |
| `resolve` | Evaluate the selected original/replayed calendar under the explicit rules and policy |
| `simulate` | Evaluate the original baseline and each draw with exactly the same rules and policy |

A successful v2 `validate`, `resolve` or `simulate` result adds required
`effective_rules` and `effective_sporting_policy` objects, with the same
complete field shapes as the input. These objects are the complete configured
values before per-round home advantage exclusion, not a list of per-fixture
adjustments. The adapter copies the fully validated explicit JSON values
because the native API performs no normalization or default substitution on
this path. V2 resolution and simulation baseline standings also expose the
two explicit cumulative totals described below, after applicable bonuses. `validate`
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
V2 `simulate` invokes `monte_carlo_run_with_policy`. The optional trusted
`--observations-file PATH` writes native policy-aware observation CSV with
this header (one row per team per accepted draw):

```text
sample,attempt,evaluated_directed_fingerprint,team_uuid,sporting_rank,championship_points,fantasy_points_tenths,goal_difference,goals_for,goals_against,intrinsic_fantasy_total_tenths,home_adjusted_fantasy_total_tenths
```

`fantasy_points_tenths` is the selected ranking total. The native summary CSV
(which the CLI does not export) has a `policy_aware` marker. V1 retains its
existing CSV shape, without the two appended fields, and intrinsic semantics.
Both protocols stage observations next to the destination and publish only
after successful batch execution and response serialization. The legacy
3.1.2 research analyzer rejects the policy-aware format. PR 7 provides a
separate [provenance-aware research workflow](../research/policy-experiment.md)
for matched complete wire 2.0 batches; it does not pool these with v1 files. Bind the
CSV to the complete effective configuration in application provenance; never
interpret an adjusted column as intrinsic. Rules/policy are absent in v1
results and in the policy-independent generated calendar replay recipe. For new research, the application must record the
wire version, native version and build identity, source snapshot identity,
complete effective rules/policy, scope, generator configuration, sample
ordinal or batch options and result identity together; a seed alone is not
a replay contract. A changed policy is a different experiment even if a
calendar recipe is identical. The existing `expected_engine_id` mismatch
continues to fail instead of silently replaying against a different build.

## Error and progress semantics

For a syntactically parsed root with recognized version, use that version in
success/error envelopes and, for v2, progress records. Before a version can
be recognized (invalid JSON, absent or unsupported version, input size or early I/O/resource
failure), emit the existing v1 error envelope as the bootstrap format; no
request is executed. Consumers must accept this fallback only for pre-dispatch
failure, never for a v2 success. A pre-v2 executable may return a v1
`INVALID_SCHEMA_VERSION` error for a v2 request; this is a failure, not an
invitation to retry with v1. The independent Python example checks version,
request identity, effective configuration, selected totals and progress; it
is not a production schema-validation or resource-isolation boundary.
Reuse v1 exit codes and error vocabulary: malformed/missing/invalid policy or
rules map to `INVALID_REQUEST` (exit 2, field JSON Pointer when available),
unsupported version to `INVALID_SCHEMA_VERSION`, unrepresentable sporting
arithmetic to `LIMIT_EXCEEDED` (exit 2), invalid snapshot to `INVALID_SNAPSHOT`,
replay mismatch to `REPLAY_MISMATCH`. Preserve existing resource and I/O error
mapping. No partial success or finalized observation CSV on real arithmetic
failure. The v2 progress schema uses `schema_version: "2.0"` with the same
monotonic progress counters and request identity as v1. A request rejected
before execution emits no progress. If a valid batch fails after some draws
(e.g. adjusted-total overflow), earlier progress may already be visible.
It is not a successful result or a valid partial dataset; the final error
envelope is authoritative and staged observations are discarded.

With current CLI dimension bounds, v2 native `-EOVERFLOW` from sporting
resolution or simulation maps to `LIMIT_EXCEEDED`; `-ENOMEM` remains
`RESOURCE_EXHAUSTED`. Snapshot aggregate overflow is also `LIMIT_EXCEEDED`
in v2. V1 retains its historical mappings.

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

The [v2 native contract](../../tests/integration/test_json_cli_v2_native.py)
exercises dispatch, required configuration, both total bases and activation
modes, exact ranking cases, generated replay, legacy/default equivalence,
versioned errors and progress, CSV replay and independently recomputed batch
statistics, zero-sample and partial completion, late overflow and resource
bounds. It runs through CTest with a real executable, with schema checks
when `jsonschema` is available. Linux Release verification and the automatic
Linux release gate install the pinned validator before configuring CMake.
The [schema contract](../../tests/contracts/test_json_contract.py)
checks both versions, positive and negative examples and schema/native
validation distinctions. The [installed consumer tests](../../tests/integration/test_installed_json_consumer.py)
verify version-aware subprocess handling and reject inconsistent mocked
responses.

The optional [legacy differential runner](../../tests/integration/compare_json_v1.py)
compares real pre-v2 and v2-capable executables on the same host:

```sh
python tests/integration/compare_json_v1.py /path/to/old/crd-json /path/to/new/crd-json
```

It retains all legacy sporting values and error/status information, excludes
only build-specific identity fields, compares same-build replays and compares
observation CSV bytes. See the [milestone evidence](../milestones/3.2.0.md).
Tests distinguish schema validity, native validity, runnable calendars and
provider compatibility. Successful transport verification is not independent
provider evidence.
