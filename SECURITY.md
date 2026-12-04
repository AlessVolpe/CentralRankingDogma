# Security policy

## Supported versions

Central Ranking Dogma is a research-oriented native library. Security fixes
are intended for the current `master` branch and subsequent reviewed releases.
The current published version is available on the
[releases page](https://github.com/AlessVolpe/CentralRankingDogma/releases).
No independent maintenance branches or fixed support periods are established.
A release is not a security certification or a guarantee of suitability for
an untrusted production workload.

## Reporting a vulnerability

Use GitHub's [private vulnerability reporting form](https://github.com/AlessVolpe/CentralRankingDogma/security/advisories/new)
when enabled, or use the repository's Security tab and Advisories section.
Repository administrators must enable private vulnerability reporting for
this channel to be available. If it is unavailable, contact the maintainer
privately before sharing vulnerability details; do not disclose them publicly.

Include the affected release or exact revision, operating system, compiler,
build options, impact and a minimal safe reproduction when possible. For
memory-safety failures, include relevant sanitizer diagnostics; for transport
failures, use synthetic JSON inputs. Remove credentials, private league data
and personal information. Only test systems and data you are authorized to use.

The maintainer will assess reports as availability permits and coordinate
remediation and disclosure. No fixed response or remediation SLA is promised.

For vulnerabilities in the separate Python web application, consult the
[FDS security policy](https://github.com/AlessVolpe/FantacalcioDummySystem/security/policy).
