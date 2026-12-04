# Leghe Fantacalcio compatibility: sporting-policy evidence and test plan

**Status:** public documentation reviewed 2026-12-04; platform observations and
provider support confirmation pending. No private league was accessed and no
support request has been submitted. This record concerns calendar-based
head-to-head championships, not every provider competition format.

## Evidence and boundaries

The provider describes configurable private-league regulations, rather than a
single mandatory rulebook. Its [calendar competition guide](../bibliography.md#fantacalcio-nd-calendar-competitions)
documents configurable win/draw/loss points, home advantage, and ordered
criteria for teams tied on championship points. Its
[private league recommendations](../bibliography.md#fantacalcio-nd-private-leagues),
sections 11 and 13, specify goal thresholds/bands and direct-encounter points
for classifica avulsa, explicitly not direct-encounter goals. The
[scoring options guide](../bibliography.md#fantacalcio-nd) describes the
configurable first threshold (default 66), subsequent bands, inclusive
victory/draw limitation and the optional AUTOGOAL rule.

| Feature | Public evidence | CRD 3.2.0 target / remaining uncertainty |
| --- | --- | --- |
| Championship points | Configurable win/draw/loss | General uint32 awards; actual UI limits unknown |
| First threshold | Configurable | Positive integer tenths; provider range/precision unknown |
| Goal bands | Constant, decreasing intervals or individually defined | Eight thresholds plus fixed later interval; verify provider tail behavior |
| Victory/draw limitations | Inclusive gap predicates, optional below-threshold cases | Existing semantics; verify boundary observations |
| Home advantage | Configurable; final group exclusion described | Existing cycle rule; check partial final cycles and score basis |
| Overall ranking | Ordered criteria after points ties | Provider-shaped subset: points first; direction and complete tie behavior need observation |
| Head-to-head | Direct-encounter championship points, not goals | Group membership, recursion, unequal counts, prefix and award configuration unverified |
| AUTOGOAL | Separate optional correction | Not implemented; require disabled |
| Administrative awards, penalties, forfeits, ghost teams, byes | Outside supported model | Excluded, not silently approximated |

A general policy can execute even if its provider compatibility is unknown.
Provider-shaped means championship points first and only the documented
criterion names. It is not a certification of a provider algorithm, supported
numerical ranges, schedule equivalence, or equality of actual results.
Provider-shaped execution uses the general CRD semantics unless a future
explicitly versioned and verified profile is defined. FDS must distinguish
native executability from provider equivalence; an unresolved provider-specific
semantics claim cannot be promoted merely because a native request succeeds.

## Independent synthetic expectations

The following schedules are constructed from scratch. Values are raw fantasy
scores in integer tenths, 3/1/0 awards, standard thresholds 660,700,... and
no optional modifiers. Letters denote stable synthetic teams; mapped days
are consecutive from one. Every row is a perfect matching; fixture direction
is the printed order. Calculate goals by threshold bands independently of
CRD. These are native contract expectations and potential discriminating
provider tests, not observations of the service.

### Case A: group membership after a scalar split

| Round | Fixture 1 and scores | Fixture 2 and scores |
| --- | --- | --- |
| 1 | A–B: 700–660 | C–D: 700–660 |
| 2 | A–C: 660–700 | B–D: 700–660 |
| 3 | A–D: 700–660 | B–C: 700–650 |

| Team | Overall points | Fantasy total (tenths) | H2H within A,B,C | H2H within A,B |
| --- | ---: | ---: | ---: | ---: |
| A | 6 | 2060 | 3 | 3 |
| B | 6 | 2060 | 3 | 0 |
| C | 6 | 2050 | 3 | Not evaluated |
| D | 0 | 1980 | Not evaluated | Not evaluated |

Policy `[championship_points, fantasy_total, head_to_head]` must yield A, B,
C, D at ranks 1,2,3,4 under general CRD semantics. Original points-group
head-to-head would instead leave A and B tied at rank 1, C at rank 3 and D
at rank 4. With `[championship_points, head_to_head]` the cyclic three-team
group remains tied at rank 1, D rank 4. The example detects direct pairwise
comparison and group membership differences.

### Case B: no implicit recursion after a head-to-head split

| Round | Fixture 1 and scores | Fixture 2 and scores |
| --- | --- | --- |
| 1 | A–B: 700–660 | C–D: 660–700 |
| 2 | A–C: 660–700 | B–D: 740–660 |
| 3 | A–D: 700–660 | B–C: 700–660 |
| 4 | B–A: 660–660 | D–C: 660–660 |
| 5 | C–A: 700–660 | D–B: 660–740 |
| 6 | D–A: 660–700 | C–B: 700–660 |

| Team | Overall points | Fantasy total (tenths) | H2H within A,B,C | H2H within A,B |
| --- | ---: | ---: | ---: | ---: |
| A | 10 | 4080 | 4 | 4 |
| B | 10 | 4160 | 4 | 1 |
| C | 10 | 4080 | 9 | Not evaluated |
| D | 4 | 4000 | Not evaluated | Not evaluated |

Policy `[championship_points, head_to_head, fantasy_total]` must produce C,
B, A, D at ranks 1,2,3,4. The next declared criterion separates A and B;
implicit recursion would instead produce C, A, B, D. Without the final
fantasy criterion, C is rank 1, A and B share rank 2, D is rank 4.

### Case C: unequal direct encounters in a finalized prefix

The first four rounds of a six-round double round-robin are finalized;
rounds five and six are pending. Use the same calendar as Case B.

| Round | Fixture 1 and scores | Fixture 2 and scores |
| --- | --- | --- |
| 1 | A–B: 700–660 | C–D: 700–660 |
| 2 | A–C: 700–660 | B–D: 660–700 |
| 3 | A–D: 700–660 | B–C: 700–660 |
| 4 | B–A: 660–660 | D–C: 660–660 |

| Team | Overall points | H2H within B,C,D | Internal encounters |
| --- | ---: | ---: | ---: |
| A | 10 | Not evaluated | Not evaluated |
| B | 4 | 3 | 2 |
| C | 4 | 4 | 3 |
| D | 4 | 4 | 3 |

Under `[championship_points, head_to_head]`, A ranks first, C and D share
rank 2, and B ranks fourth. Normalization would instead place B second
(3/2 versus 4/3), with C and D sharing rank 3. This distinguishes the raw
points rule from encounter-normalized alternatives.

### Additional discriminating tests

- Repeated and opposite-orientation fixtures, arbitrary awards and draws:
  count each evaluated encounter once, using the configured outcome award.
- Pending gap: no match after the first incomplete round contributes to
  overall points, fantasy totals, or a head-to-head mini-table.
- No direct encounters and exact ties: no invented goal-based criterion,
  standard shared sporting rank, UUID order only for CRD presentation.
- Different first threshold: configure 650, then 690, etc.; scores 649,650,
  689,690 yield 0,1,1,2 base goals. Compare inclusive modifier boundaries,
  home bonus and final-cycle exclusion against independent expectations.
- Nondefault awards: for 2 wins, 1 draw, 1 loss and awards 2/1/1, the total
  is six. Zero and maximum awards are general CRD numerical tests, not
  evidence of provider UI acceptance.

## Provider support and observation protocol

The official [Leghe support page](https://leghe.fantacalcio.it/contatti)
provides a message/support route. A maintainer can ask the questions below
in Italian. Record the date, exact question and answer, public or permitted
citation and provider version/season if known. Do not equate lack of a reply
with agreement. No credentials, real team names or private league data should
be committed. Do not automate access to unauthorized accounts or modify an
active league solely to produce evidence.

Questions for the provider:

1. If fantasy total precedes classifica avulsa, does the mini-table contain
   all teams tied on championship points or only teams still tied after
   previous criteria? Case A gives differing expected results.
2. If classifica avulsa separates some but not all teams, is it reapplied to
   the remaining subgroup or is the next selected criterion used? Case B
   gives differing expected results.
3. Are internal encounters counted by raw configured championship awards or
   normalized by meetings? Are incomplete seasons and unequal counts treated
   differently? Is the mini-table computed before all pairings are completed?
   Case C distinguishes raw and normalized points.
4. What happens when no direct meetings have occurred, or all selected
   criteria remain equal? Is display ordering also a sporting tie-break?
5. What award, threshold and band values and decimal precision are allowed?
   How are goals beyond the last configured band calculated? Does last-group
   home bonus exclusion also cover an incomplete group? Are aggregate
   fantasy totals before or after home advantage?

If authorized test observations become available, record complete settings,
raw score basis, selected criteria, directed fixtures, resolved matchdays,
reported goals, overall points and displayed ranks. Compare independently
calculated predictions with observed provider output; distinguish display
order from sporting rank. Use controlled synthetic/authorized examples and
retain only appropriately licensed or permissioned anonymized evidence.
A support answer can clarify documented semantics but is not a substitute for
runtime observations. PR 4 implements the accepted general mini-table model;
PR 7 records observed provider agreement and discrepancies. Any unresolved
provider-specific case remains unverified, not silently assumed equivalent.
