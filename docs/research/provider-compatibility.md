# Leghe Fantacalcio compatibility: sporting-policy evidence and test plan

**Status:** public documentation reviewed 2026-12-04; maintainer supplied
provider domain clarifications on 2026-12-04. Independent platform observations
and provider support confirmation remain pending. No private league was
accessed during this review; no provider support response is recorded. This record concerns calendar-based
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

| Feature | Public evidence | Candidate CRD profile / evidence boundary |
| --- | --- | --- |
| Championship points | Configurable win/draw/loss | Maintainer: integer increments, no required award order, including reverse scoring; negative acceptance and exact bounds unverified |
| First threshold | Configurable | Maintainer: 0.5 increments; general CRD uses positive tenths; exact bounds unverified |
| Goal bands | Constant, decreasing intervals or individually defined | Maintainer: 0.5 increments; eight thresholds plus fixed later interval in CRD; verify provider tail behavior |
| Victory/draw limitations | Inclusive gap predicates, optional below-threshold cases | Existing semantics; verify boundary observations |
| Home advantage | Configurable; guide offers final-group exclusion for odd cycle counts | Maintainer: 0.5 increments, applies if enabled, respects exclusion even in incomplete final cycle; cumulative fantapunti include bonus |
| Overall ranking | Ordered criteria after points ties | Points first; maintainer confirms shared sporting rank after all criteria; independent observation pending |
| Head-to-head | Direct-encounter championship points, not goals | Maintainer: remaining tied group, no recursion, final championship only; raw points model, unequal completed-schedule counts and provider output need observation |
| AUTOGOAL | Separate optional correction | Not implemented; require disabled |
| Administrative awards, penalties, forfeits, ghost teams, byes | Outside supported model | Excluded, not silently approximated |

### Regulatory context and maintainer clarifications

[FIGC (2026)](../bibliography.md#figc-2026), official communication 244/A,
27 May 2026, describes the 2026/27 Serie A mini-table for tied teams: points
from mutual encounters, their goal difference, overall goal difference,
overall goals scored and finally lots. The regulation also contains special
playoff rules. This establishes a regulatory analogy, not provider code:
Fantacalcio specifies only direct-encounter points for its selectable
classifica avulsa criterion. FIGC does not establish Fantacalcio's group
refinement, provisional ranking or numeric options.

The project maintainer's domain clarifications (2026-12-04) are design input,
not independently reproduced platform observations:

- When head-to-head follows other criteria, use only the remaining tied teams.
- Apply it once; proceed to the next criterion rather than recomputing.
- Apply it only at the end of the championship. A deep complete tie is a tie.
- First threshold, goal intervals and home advantage change in increments of
  half a fantasy point; championship awards change by integers. Award ordering
  is not restricted (reverse Fantacalcio is possible).
- Applicable home bonus is included in cumulative fantasy points, and final
  cycle exclusion also covers an incomplete final cycle.

The guide offers final-cycle exclusion for odd cycle counts; the general CRD
flag remains explicit, without imposing provider UI availability rules. Do not
claim equivalence for settings that the provider does not expose.

The maintainer's report does not establish negative award acceptance, all UI
bounds, victory/draw gap precision or the provider's post-eighth behavior.
The candidate profile uses the nonnegative CRD domain, half-point increments
for the specified fields, points first, `home_adjusted` and
`completed_season_only`. It uses raw direct-encounter points per the public
criterion description and no implicit goal criteria. The raw-points behavior
with unequal encounter counts in a *completed* schedule needs observation.
Do not claim provider compatibility merely because a general native request
succeeds; actual numerical bounds, modifier/schedule equivalence, displayed
ranks and supported settings still require evidence. AUTOGOAL must be off.
The FDS adapter must distinguish native executability from provider equivalence.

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

For `completed_season_only` with rounds five and six pending, skip head-to-head:
A ranks first and B, C and D share rank 2. If the same four rounds constitute
the *entire* scheduled championship (one complete cycle and one partial
cycle), all scores are FINAL and the criterion becomes active. General CRD
then expects A, C/D, B with ranks 1,2,2,4. The completed-schedule variant is
needed to distinguish provider raw points from normalization without confusing
the result with the provider's provisional head-to-head gate.

### Case D: intrinsic versus home-adjusted cumulative totals

Use Case A's three-round fixture orientations with every intrinsic score 660,
3/1/0 awards, standard thresholds, a home bonus of 20 tenths, and no other
modifiers. Each match has one goal per side (660 and 680 are in the same band),
so every team earns three championship points. Reverse every fixture orientation
in a second calendar, retaining each team's observations by round.

| Team | Intrinsic total | Adjusted original | Adjusted reversed |
| --- | ---: | ---: | ---: |
| A | 1980 | 2040 | 1980 |
| B | 1980 | 2020 | 2000 |
| C | 1980 | 2000 | 2020 |
| D | 1980 | 1980 | 2040 |

With `[championship_points, fantasy_total]`, intrinsic ranks are all 1 in
both calendars; home-adjusted ranks are A,B,C,D and D,C,B,A respectively.
A separate four-round schedule appends round four B–A and D–C, with the same
intrinsic scores and final-cycle bonus exclusion enabled. Round four receives
no bonus, so completed intrinsic totals are 2640 each and adjusted totals
are 2700,2680,2660,2640 respectively. When round four is pending, the first
three rounds retain their bonuses because exclusion uses the entire scheduled
round count, not the current finalized prefix. These are native arithmetic
and ranking expectations, not claims about provider-generated calendars.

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
  is six. For 0/1/3, a loss gives three, a win gives zero, and a draw gives one.
  Zero and maximum awards are general CRD numerical tests, not evidence of
  provider UI acceptance. Check half-point settings without restricting
  general tenths precision.

## Provider support and observation protocol

The official [Leghe support page](https://leghe.fantacalcio.it/contatti)
provides a message/support route. A maintainer can ask the remaining questions below
in Italian if further clarification is necessary. Record the date, exact question and answer, public or permitted
citation and provider version/season if known. Do not equate lack of a reply
with agreement. No credentials, real team names or private league data should
be committed. Do not automate access to unauthorized accounts or modify an
active league solely to produce evidence.

Remaining questions for support or authorized observation:

1. Does a completed championship with unequal internal encounter counts use
   raw configured awards (including nonstandard awards), rather than a
   normalized average? Test the completed variant of Case C.
2. Are negative outcome awards permitted? What are the exact numerical input
   limits, and precision for victory/draw gap modifiers and the post-eighth
   goal interval? Do not infer this from reverse scoring.
3. Confirm the provider's goal-band tail behavior and exact modifier boundaries,
   including below-threshold cases with AUTOGOAL disabled.
4. Independently confirm the maintainer's reported group refinement, completed
   championship gate, sporting ties and cumulative bonus behavior with Cases
   A–D and suitable authorized observations.

If authorized test observations become available, record complete settings,
raw score basis, selected criteria, directed fixtures, resolved matchdays,
reported goals, overall points and displayed ranks. Compare independently
calculated predictions with observed provider output; distinguish display
order from sporting rank. Use controlled synthetic/authorized examples and
retain only appropriately licensed or permissioned anonymized evidence.
A support answer can clarify documented semantics but is not a substitute for
runtime observations. PRs 3–4 implement both explicit total bases and head-to-head scopes. The
[head-to-head native contract](../../tests/contracts/test_head_to_head.c)
now verifies Cases A–C against both native backends, including the completed
partial-cycle variant of Case C. PR 7 records the public documentation review and independent native
expectations; provider runtime observations remain unavailable. Any unresolved
provider-specific case remains unverified, not silently assumed equivalent.

## PR 7 independent public-source review (2026-12-04)

The provider's public [calendar competition guide](https://leghe.fantacalcio.it/guide-leghe-fantacalcio/gestione-competizioni/crea-una-competizione-a-calendario-web-81),
[private league recommendations](https://www.fantacalcio.it/regolamenti/leghe-private)
and [calculation options guide](https://leghe.fantacalcio.it/guide-leghe-fantacalcio/gestione-lega/impostazione-delle-opzioni-calcolo-79)
were independently consulted again. The documents support configurable
outcome awards, optional home bonus, ordered criteria after equal overall
points, direct-encounter points rather than goals, configurable thresholds
and bands, and inclusive adjacent-band/equal-band corrections. The
calendar guide limits its stated last-cycle bonus option to odd cycle counts.
This review does not certify every UI value or implementation detail. In
particular, the recommendations concern final standings; that wording does
not itself prove the live service's provisional activation behavior.

| Evidence item | PR 7 status |
| --- | --- |
| Public feature and mathematical descriptions | Reviewed; compatible at described feature level |
| Maintainer clarifications on grouping, recursion, gates and totals | Recorded; not independently observed |
| Exact Cases A–D and modifier boundary expectations | Independently verified by the research oracle and existing native/wire contracts |
| Runtime observation of actual provider goals and ranks with complete settings | Not available |
| Negative awards, numeric limits, post-eighth rule and unequal completed-schedule counts | Unverified |
| Provider compatibility certification | Not established; no blanket compatibility claim |

For later authorized observations, record a case ID, provider version/season
and date, permissions or public source, complete settings (including
AUTOGOAL disabled and absence of administrative adjustments), input intrinsic
scores and directed fixtures, all observed goals/points/fantapunti, displayed
ranks and tie semantics. Preserve a redacted artifact hash when redistribution
is permitted. Record separately the expected output and any discrepancy.
If a setting or raw basis cannot be observed, mark the case inconclusive rather
than inventing values. The [PR 7 research report](policy-experiment.md) provides
native synthetic evidence only. No account access, scraping, provider support
response or externally observed championship was used in this PR. Independent
runtime provider validation remains a distinct requirement before any provider
equivalence claim, even after the general native release.
