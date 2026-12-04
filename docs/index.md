# Scientific documentation and developer reference

GitHub Markdown is the canonical documentation source for the **3.1.4 native C11 implementation**, released on 2026-11-20. See the [release verification record](development/release-verification.md). The 3.1.2 papers and result files describe scoped historical research evidence, not the current package version. The JSON subprocess adapter and its independent Python example consumer are implemented. The separate [FDS application](https://github.com/AlessVolpe/FantacalcioDummySystem) implements backend foundations and competition management; native integration remains planned. The next CRD milestone is [3.2.0](milestones/3.2.0.md).

## Research reading path

1. [Research objective and experimental method](research/methodology.md)
2. [Common notation and units](notation.md)
3. [Internal C architecture](architecture/internal-c.md) and [data flow](architecture/data-flow.md)
4. [Competition](reference/competition.md), [calendar](reference/calendar.md), [match scoring](reference/match.md), [season resolution](reference/season-resolution.md), and [Monte Carlo](reference/monte-carlo.md) sub-papers
5. [Measured 3.1.2 results](research/results-3.1.2.md), [performance methodology](research/performance.md), [known limitations](research/limitations.md), and [bibliography](bibliography.md)
6. [Roadmap and implementation milestones](roadmap.md)

## Developer reading path

1. [Repository layout](development/repository-layout.md), [build instructions](development/building.md) and [installed consumers](development/packaging.md)
2. [System boundary](architecture/system.md), [internal C architecture](architecture/internal-c.md)
3. [API-level reference](#module-sub-papers) and [failure contracts](reference/failure-safety.md)
4. [Local verification matrix](development/local-verification.md), [3.1.3 JSON CLI contract](integration/json-cli-v1.md), [3.1.4 migration guide](development/migration-3.1.4.md) and [contribution style](STYLE_GUIDE.md)

## Module sub-papers

| Generic infrastructure | Domain and simulation foundation |
| --- | --- |
| [Hashmap](reference/hashmap.md) | [Team identity](reference/team.md) |
| [BOSTree](reference/bostree.md) | [Competition snapshot](reference/competition.md) |
| [Ranking](reference/ranking.md) | [Calendar permutation](reference/calendar.md) |
| [MT19937](reference/prng.md) | [Championship standings](reference/standings.md) |
| [Failure safety](reference/failure-safety.md) | [Match scoring](reference/match.md) |
| | [Season resolution](reference/season-resolution.md) |
| | [Monte Carlo experiments](reference/monte-carlo.md) |
| | [Sporting policy (3.2.0 development)](reference/sporting-policy.md) |

## 3.2.0 integration and verification

- [Sporting-policy contract](reference/sporting-policy.md)
- [JSON CLI 2.0 contract](integration/json-cli-v2.md)
- [Provider evidence and verification plan](research/provider-compatibility.md)
- [Head-to-head algorithm and performance pilot](research/head-to-head-experiment.md)
- [Matched-policy sensitivity experiments and evidence](research/policy-experiment.md)

## Architecture

- [Internal native C design](architecture/internal-c.md), the primary architecture document
- [Future system and Python boundary](architecture/system.md)
- [Scientific data flow and temporal validity](architecture/data-flow.md)

## Development and source provenance

- [Canonical roadmap](roadmap.md), [individual milestones](milestones/) and [repository ownership map](development/repository-layout.md)
- [Documentation standards](STYLE_GUIDE.md) and [CI instructions](development/documentation.md)
- [Automated native releases](development/release-automation.md), [3.1.4 release acceptance and compatibility audit](development/release-verification.md), and [local verification](development/local-verification.md)
- [Human-readable references](bibliography.md) and [central BibTeX](references.bib)
- [Unmodified historical snapshots](archive/README.md), retained to prevent silent loss of earlier scientific and implementation material

**Interpretation rule:** a proof establishes its stated assumptions; a test establishes its observed cases; neither implies statistical uniformity or general correctness beyond the documented contract. See [limitations](research/limitations.md).
