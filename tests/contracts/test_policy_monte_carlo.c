/*
 * Central Ranking Dogma policy-aware batch contract (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "monte_carlo.h"
#include "calendar_test_fixture.h"

#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(p) do { if (!(p)) {                                      \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #p);             \
    return EXIT_FAILURE;                                                \
} } while (0)

#define TEAMS 8U
#define SAMPLES 16U

static bool near(double a, double b) {
    const double d = a - b;
    const double magnitude = b < 0.0 ? -b : b;
    return d >= -1e-10 * (1.0 + magnitude) && d <= 1e-10 * (1.0 + magnitude);
}

/* Compare public values, never object representations (padding). */
static int compare_configuration(const monte_carlo_result_t *r,
                                  const match_rules_t *rules,
                                  const monte_carlo_options_t *o,
                                  const sporting_policy_t *p, bool explicit_policy) {
    monte_carlo_configuration_t c;
    CHECK(monte_carlo_result_configuration(r, &c) == 0);
    CHECK(c.policy_aware == explicit_policy);
    for (size_t i = 0U; i < 8U; ++i)
        CHECK(c.rules.goal_thresholds_tenths[i] == rules->goal_thresholds_tenths[i]);
#define FIELD(group, original, field) CHECK(c.group.field == (original)->field)
    FIELD(rules, rules, post_eighth_step_tenths);
    FIELD(rules, rules, limit_victory_enabled);
    FIELD(rules, rules, limit_victory_max_gap_tenths);
    FIELD(rules, rules, limit_victory_include_subthreshold);
    FIELD(rules, rules, limit_draw_enabled);
    FIELD(rules, rules, limit_draw_min_gap_tenths);
    FIELD(rules, rules, limit_draw_include_subthreshold);
    FIELD(rules, rules, home_advantage_enabled);
    FIELD(rules, rules, home_advantage_tenths);
    FIELD(rules, rules, home_advantage_exclude_final_cycle);
    FIELD(options, o, scope);
    FIELD(options, o, ranking_backend);
    FIELD(options, o, requested_samples);
    FIELD(options, o, max_generation_attempts);
    FIELD(options, o, unique_only);
    FIELD(options, o, track_uniqueness);
    FIELD(options, o, uniqueness_memory_limit_bytes);
    FIELD(options, o, progress_every_attempts);
    FIELD(options, o, calendar.method);
    FIELD(options, o, calendar.sampling_mode);
    FIELD(options, o, calendar.seed);
    FIELD(options, o, calendar.moves_per_sample);
    FIELD(options, o, calendar.enable_three_round);
    FIELD(options, o, calendar.three_round_attempts);
    FIELD(options, o, calendar.three_round_node_limit);
    FIELD(options, o, calendar.chain_warmup_moves);
    FIELD(options, o, calendar.chain_thinning_moves);
    FIELD(policy, p, points.win);
    FIELD(policy, p, points.draw);
    FIELD(policy, p, points.loss);
    FIELD(policy, p, criterion_count);
    FIELD(policy, p, head_to_head_scope);
    FIELD(policy, p, fantasy_total_basis);
#undef FIELD
    for (size_t i = 0U; i < p->criterion_count; ++i)
        CHECK(c.policy.criteria[i] == p->criteria[i]);
    /* The returned value is a copy, not a mutable view. */
    c.policy.points.win ^= UINT32_MAX;
    c.options.requested_samples = 0U;
    CHECK(monte_carlo_result_configuration(r, &c) == 0);
    CHECK(c.policy.points.win == p->points.win && c.options.requested_samples == o->requested_samples);
    return EXIT_SUCCESS;
}

static int compare_baseline(const season_resolution_t *a, const season_resolution_t *b) {
    const size_t n = season_resolution_team_count(a);
    CHECK(n == season_resolution_team_count(b));
    CHECK(season_resolution_round_count(a) == season_resolution_round_count(b));
    CHECK(season_resolution_fixture_count(a) == season_resolution_fixture_count(b));
    for (size_t i = 0U; i < n; ++i) {
        season_rank_entry_t x, y;
        season_fantasy_totals_t u, v;
        CHECK(season_resolution_rank_at(a, i, &x) == 0 && season_resolution_rank_at(b, i, &y) == 0);
        CHECK(x.team_index == y.team_index && x.sporting_rank == y.sporting_rank);
        CHECK(x.fantasy_total_tenths == y.fantasy_total_tenths && x.goal_difference == y.goal_difference);
        CHECK(x.standings.championship_points == y.standings.championship_points);
        CHECK(x.standings.wins == y.standings.wins && x.standings.draws == y.standings.draws && x.standings.losses == y.standings.losses);
        CHECK(x.goal_stats.goals_for == y.goal_stats.goals_for && x.goal_stats.goals_against == y.goal_stats.goals_against);
        CHECK(x.goal_stats.scored_matches == y.goal_stats.scored_matches && x.goal_stats.complete && y.goal_stats.complete);
        CHECK(season_resolution_fantasy_totals_at(a, i, &u) == 0 && season_resolution_fantasy_totals_at(b, i, &v) == 0);
        CHECK(u.intrinsic_fantasy_total_tenths == v.intrinsic_fantasy_total_tenths);
        CHECK(u.home_adjusted_fantasy_total_tenths == v.home_adjusted_fantasy_total_tenths);
        CHECK(u.ranking_fantasy_total_tenths == v.ranking_fantasy_total_tenths);
    }
    for (size_t i = 0U; i < season_resolution_fixture_count(a); ++i) {
        season_fixture_result_t x, y;
        CHECK(season_resolution_fixture_at(a, i, &x) == 0 && season_resolution_fixture_at(b, i, &y) == 0);
        CHECK(x.round_index == y.round_index && x.fixture_index == y.fixture_index && x.serie_a_matchday == y.serie_a_matchday);
        CHECK(x.fixture.home == y.fixture.home && x.fixture.away == y.fixture.away);
        CHECK(x.result.home_goals == y.result.home_goals && x.result.away_goals == y.result.away_goals);
        CHECK(x.result.home_fantasy_tenths == y.result.home_fantasy_tenths && x.result.away_fantasy_tenths == y.result.away_fantasy_tenths);
        CHECK(x.result.adjustment == y.result.adjustment);
    }
    return EXIT_SUCCESS;
}

static uint64_t hash_word(uint64_t hash, uint32_t word) {
    for (unsigned byte = 0U; byte < 4U; ++byte) {
        hash = (hash ^ (word & 255U)) * UINT64_C(1099511628211);
        word >>= 8U;
    }
    return hash;
}

/* Independently traverse fixtures by increasing home index instead of using
 * the production canonicalization sort. Fingerprints diagnose, not certify,
 * schedule identity; the one-shot replay also verifies every ranked row. */
static int directed_hash(const calendar_t *c, size_t rounds, uint64_t *out) {
    const size_t n = calendar_team_count(c);
    uint64_t h = hash_word(hash_word(UINT64_C(14695981039346656037), (uint32_t)n), (uint32_t)rounds);
    for (size_t r = 0U; r < rounds; ++r)
        for (size_t t = 0U; t < n; ++t)
            for (size_t f = 0U; f < n / 2U; ++f) {
                fixture_t pair;
                CHECK(calendar_fixture_at(c, r, f, &pair) == 0);
                if (pair.home == t) h = hash_word(hash_word(h, pair.home), pair.away);
            }
    *out = h;
    return EXIT_SUCCESS;
}

typedef struct mutate_context {
    match_rules_t *rules;
    monte_carlo_options_t *options;
    sporting_policy_t *policy;
    size_t calls;
} mutate_context_t;

static bool mutate_inputs(const monte_carlo_progress_t *progress, void *context) {
    mutate_context_t *m = context;
    ++m->calls;
    if (progress->accepted_samples == 1U) {
        m->rules->goal_thresholds_tenths[0] = 0U;
        m->options->requested_samples = 0U;
        m->options->calendar.seed = 0U;
        m->policy->criterion_count = 0U;
        m->policy->points.win = UINT32_MAX;
    }
    return true;
}

/* Independently replay the same generator, verify every CSV row, then use
 * a two-pass offline calculation rather than Welford for statistics. */
static int replay_case(bool full, unsigned scope_mode, unsigned basis, unsigned backend) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f, TEAMS, 14U) == 0);
    for (size_t r = 0U; r < 14U; ++r)
        for (size_t t = 0U; t < TEAMS; ++t)
            f.scores[r * TEAMS + t].score = full || r < 8U ?
                (fantasy_score_t){(uint32_t)(620U + ((31U*r+19U*t+7U*r*t)%170U)), FANTASY_SCORE_FINAL} :
                (fantasy_score_t){0U, FANTASY_SCORE_PENDING};
    competition_t *c = NULL;
    CHECK(competition_create(&f.input, &c) == 0);
    match_rules_t rules;
    CHECK(match_rules_uniform_from(650U, 40U, 35U, &rules) == 0);
    rules.home_advantage_enabled = true;
    rules.home_advantage_tenths = 15U;
    rules.home_advantage_exclude_final_cycle = true;
    rules.limit_victory_enabled = true;
    rules.limit_victory_max_gap_tenths = 10U;
    sporting_policy_t p;
    CHECK(sporting_policy_default(&p) == 0);
    p.points = (championship_points_t){0U, 2U, 5U};
    p.criterion_count = 6U;
    const sporting_criterion_t criteria[] = {SPORTING_FANTASY_TOTAL, SPORTING_CHAMPIONSHIP_POINTS,
        SPORTING_HEAD_TO_HEAD, SPORTING_GOALS_AGAINST, SPORTING_GOALS_FOR, SPORTING_GOAL_DIFFERENCE};
    memcpy(p.criteria, criteria, sizeof(criteria));
    p.head_to_head_scope = (sporting_head_to_head_scope_t)scope_mode;
    p.fantasy_total_basis = (sporting_fantasy_total_basis_t)basis;
    monte_carlo_options_t o = monte_carlo_options_default();
    o.scope = full ? SEASON_RESOLVE_FULL_SEASON : SEASON_RESOLVE_FINALIZED_PREFIX;
    o.ranking_backend = (season_ranking_backend_t)backend;
    o.requested_samples = o.max_generation_attempts = SAMPLES;
    o.calendar.seed = 1301U;
    o.calendar.method = full ? CALENDAR_METHOD_ROUND_SHUFFLE : CALENDAR_METHOD_RECOMBINE;
    o.calendar.sampling_mode = full ? CALENDAR_SAMPLING_INDEPENDENT : CALENDAR_SAMPLING_CHAIN;
    o.calendar.chain_warmup_moves = 3U;
    o.calendar.chain_thinning_moves = 2U;
    o.progress_every_attempts = 1U;
    o.track_uniqueness = true;
    o.uniqueness_memory_limit_bytes = 1024U * 1024U;
    const match_rules_t saved_rules = rules;
    const sporting_policy_t saved_p = p;
    const monte_carlo_options_t saved_o = o;
    mutate_context_t context = {&rules, &o, &p, 0U};
    FILE *csv = tmpfile();
    CHECK(csv != NULL);
    monte_carlo_result_t *batch = NULL;
    CHECK(monte_carlo_run_with_policy(c, &rules, &o, &p, csv, mutate_inputs, &context, &batch) == 0);
    CHECK(context.calls == SAMPLES-1U && o.requested_samples == 0U && p.criterion_count == 0U);
    CHECK(monte_carlo_result_completion(batch) == MONTE_CARLO_COMPLETED);
    CHECK(monte_carlo_result_accepted(batch) == SAMPLES && monte_carlo_result_attempts(batch) == SAMPLES);
    CHECK(monte_carlo_result_evaluated_rounds(batch) == (full ? 14U : 8U));
    CHECK(compare_configuration(batch, &saved_rules, &saved_o, &saved_p, true) == EXIT_SUCCESS);
    const season_resolution_options_t so = {saved_o.scope, saved_o.ranking_backend};
    season_resolution_t *baseline = NULL;
    CHECK(season_resolve_with_policy(c, NULL, &saved_rules, &so, &saved_p, &baseline) == 0);
    CHECK(compare_baseline(monte_carlo_result_baseline(batch), baseline) == EXIT_SUCCESS);
    CHECK(fseek(csv, 0L, SEEK_SET) == 0);
    char line[512], expected[512];
    CHECK(fgets(line, sizeof(line), csv) != NULL);
    CHECK(strcmp(line, "sample,attempt,evaluated_directed_fingerprint,team_uuid,sporting_rank,championship_points,fantasy_points_tenths,goal_difference,goals_for,goals_against,intrinsic_fantasy_total_tenths,home_adjusted_fantasy_total_tenths\n") == 0);
    calendar_generator_t *g = NULL;
    CHECK(calendar_generator_create(c, &saved_o.calendar, &g) == 0);
    uint32_t points[TEAMS][SAMPLES] = {{0}};
    int64_t gd[TEAMS][SAMPLES] = {{0}};
    size_t frequencies[TEAMS][TEAMS] = {{0}};
    for (size_t sample = 0U; sample < SAMPLES; ++sample) {
        calendar_t *draw = NULL;
        CHECK(calendar_generator_next(g, &draw, NULL) == 0);
        season_resolution_t *r = NULL;
        CHECK(season_resolve_with_policy(c, draw, &saved_rules, &so, &saved_p, &r) == 0);
        uint64_t hash;
        CHECK(directed_hash(draw, season_resolution_round_count(r), &hash) == EXIT_SUCCESS);
        for (size_t pos = 0U; pos < TEAMS; ++pos) {
            season_rank_entry_t e;
            season_fantasy_totals_t totals;
            team_uuid_t id;
            char uuid[TEAM_UUID_TEXT_SIZE];
            CHECK(season_resolution_rank_at(r, pos, &e) == 0);
            CHECK(season_resolution_fantasy_totals_at(r, pos, &totals) == 0);
            CHECK(season_resolution_team_uuid_at(r, e.team_index, &id) == 0 && team_uuid_format(&id, uuid) == 0);
            CHECK(e.team_index < TEAMS && e.sporting_rank >= 1U && e.sporting_rank <= TEAMS);
            points[e.team_index][sample] = e.standings.championship_points;
            gd[e.team_index][sample] = e.goal_difference;
            ++frequencies[e.team_index][e.sporting_rank - 1U];
            const int len = snprintf(expected, sizeof(expected), "%zu,%zu,%016" PRIx64 ",%s,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRId64 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 "\n",
                sample+1U, sample+1U, hash, uuid, e.sporting_rank, e.standings.championship_points,
                totals.ranking_fantasy_total_tenths, e.goal_difference, e.goal_stats.goals_for,
                e.goal_stats.goals_against, totals.intrinsic_fantasy_total_tenths, totals.home_adjusted_fantasy_total_tenths);
            CHECK(len > 0 && (size_t)len < sizeof(expected));
            CHECK(fgets(line, sizeof(line), csv) != NULL && strcmp(line, expected) == 0);
        }
        season_resolution_destroy(r);
        calendar_destroy(draw);
    }
    CHECK(fgets(line, sizeof(line), csv) == NULL && feof(csv));
    CHECK(fclose(csv) == 0);
    calendar_generator_destroy(g);
    competition_destroy(c);
    /* Provenance and baseline remain valid after caller-owned data changes
     * and after destruction of the entire competition and generator. */
    CHECK(compare_configuration(batch, &saved_rules, &saved_o, &saved_p, true) == EXIT_SUCCESS);
    CHECK(compare_baseline(monte_carlo_result_baseline(batch), baseline) == EXIT_SUCCESS);
    season_resolution_destroy(baseline);
    for (team_index_t t = 0U; t < TEAMS; ++t) {
        double mean = 0.0, variance = 0.0, mean_gd = 0.0;
        uint32_t lo = UINT32_MAX, hi = 0U;
        for (size_t j = 0U; j < SAMPLES; ++j) {
            mean += points[t][j]; mean_gd += (double)gd[t][j];
            if (points[t][j] < lo) lo = points[t][j];
            if (points[t][j] > hi) hi = points[t][j];
        }
        mean /= SAMPLES; mean_gd /= SAMPLES;
        for (size_t j = 0U; j < SAMPLES; ++j) {
            const double delta = points[t][j] - mean;
            variance += delta*delta;
        }
        variance /= SAMPLES;
        monte_carlo_team_stats_t stats;
        CHECK(monte_carlo_result_team_at(batch, t, &stats) == 0);
        CHECK(stats.observations == SAMPLES && stats.has_observations);
        CHECK(stats.min_points == lo && stats.max_points == hi);
        CHECK(near(stats.mean_points, mean) && near(stats.population_variance_points, variance) && near(stats.mean_goal_difference, mean_gd));
        CHECK(stats.first_place_finishes == frequencies[t][0]);
        for (uint32_t rank = 1U; rank <= TEAMS; ++rank) {
            size_t count;
            CHECK(monte_carlo_result_rank_frequency(batch, t, rank, &count) == 0 && count == frequencies[t][rank-1U]);
        }
    }
    monte_carlo_result_destroy(batch);
    return EXIT_SUCCESS;
}

/* All six round permutations for a four-team single cycle, enumerated
 * independently of the generator and Welford. See the batch reference for
 * the exact population moments and the scope of this finite experiment. */
static int finite_population(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f, 4U, 3U) == 0);
    const uint32_t scores[3][4] = {{690,650,690,650},{650,710,690,650},{690,690,640,650}};
    for (size_t r=0U; r<3U; ++r) for (size_t t=0U; t<4U; ++t)
        f.scores[r*4U+t].score = (fantasy_score_t){scores[r][t], FANTASY_SCORE_FINAL};
    const unsigned counts[2][4][4] = {{{3,3,0,0},{2,3,1,0},{1,0,4,1},{0,0,1,5}},
                                      {{0,5,0,1},{0,0,4,2},{1,1,1,3},{5,0,1,0}}};
    const uint32_t sums[2][4] = {{30,34,28,6},{18,16,22,42}};
    const uint32_t squares[2][4] = {{162,198,150,12},{60,48,96,318}};
    const uint32_t mins[2][4] = {{3,4,2,0},{1,1,1,3}};
    const uint32_t maxs[2][4] = {{7,7,7,3},{4,4,6,9}};
    const int gd_sums[4] = {6,8,-2,-12};
    competition_t *c = NULL;
    CHECK(competition_create(&f.input,&c) == 0);
    match_rules_t rules;
    CHECK(match_rules_uniform_from(650U,40U,40U,&rules) == 0);
    rules.home_advantage_enabled = true;
    rules.home_advantage_tenths = 20U;
    sporting_policy_t p;
    CHECK(sporting_policy_default(&p) == 0);
    p.criterion_count = 4U;
    p.criteria[1] = SPORTING_HEAD_TO_HEAD;
    p.criteria[2] = SPORTING_FANTASY_TOTAL;
    p.criteria[3] = SPORTING_GOAL_DIFFERENCE;
    p.head_to_head_scope = SPORTING_H2H_COMPLETED_SEASON_ONLY;
    p.fantasy_total_basis = SPORTING_FANTASY_TOTAL_HOME_ADJUSTED;
    monte_carlo_options_t o = monte_carlo_options_default();
    o.scope = SEASON_RESOLVE_FULL_SEASON;
    o.calendar.method = CALENDAR_METHOD_ROUND_SHUFFLE;
    o.calendar.seed = 1301U;
    o.requested_samples = 20U; o.max_generation_attempts = 150U;
    o.unique_only = o.track_uniqueness = true;
    o.uniqueness_memory_limit_bytes = 1024U*1024U;
    for (size_t arm=0U; arm<2U; ++arm) for (unsigned b=0U; b<2U; ++b) {
        p.points = arm==0U ? (championship_points_t){3,1,0} : (championship_points_t){0,1,3};
        o.ranking_backend = (season_ranking_backend_t)b;
        monte_carlo_result_t *r = NULL;
        CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,NULL,NULL,&r) == 0);
        CHECK(monte_carlo_result_completion(r) == MONTE_CARLO_ATTEMPT_LIMIT);
        CHECK(monte_carlo_result_accepted(r) == 6U && monte_carlo_result_attempts(r) == 150U);
        size_t distinct, duplicates;
        CHECK(monte_carlo_result_uniqueness(r,&distinct,&duplicates)==0 && distinct==6U && duplicates==144U);
        for (team_index_t t=0U; t<4U; ++t) {
            monte_carlo_team_stats_t s;
            CHECK(monte_carlo_result_team_at(r,t,&s)==0 && s.observations==6U && s.has_observations);
            CHECK(s.min_points==mins[arm][t] && s.max_points==maxs[arm][t]);
            const double mean=sums[arm][t]/6.0;
            CHECK(near(s.mean_points,mean) && near(s.population_variance_points,squares[arm][t]/6.0-mean*mean));
            CHECK(near(s.mean_goal_difference,gd_sums[t]/6.0) && s.first_place_finishes==counts[arm][t][0]);
            for(uint32_t rank=1U;rank<=4U;++rank) {
                size_t observed;
                CHECK(monte_carlo_result_rank_frequency(r,t,rank,&observed)==0 && observed==counts[arm][t][rank-1U]);
            }
        }
        monte_carlo_result_destroy(r);
    }
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static bool cancel_now(const monte_carlo_progress_t *p, void *unused) {
    (void)p; (void)unused;
    return false;
}

static int legacy_and_partial(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f,4U,3U)==0);
    for(size_t i=0U;i<12U;++i) f.scores[i].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    competition_t *c=NULL;
    CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules; CHECK(match_rules_default(&rules)==0);
    sporting_policy_t p; CHECK(sporting_policy_default(&p)==0);
    monte_carlo_options_t o=monte_carlo_options_default();
    o.calendar.method=CALENDAR_METHOD_ROUND_SHUFFLE;
    o.requested_samples=o.max_generation_attempts=3U;
    FILE *legacy=tmpfile(), *explicit_csv=tmpfile(), *ls=tmpfile(), *ps=tmpfile();
    CHECK(legacy && explicit_csv && ls && ps);
    monte_carlo_result_t *a=NULL,*b=NULL;
    CHECK(monte_carlo_run(c,&rules,&o,legacy,NULL,NULL,&a)==0);
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,explicit_csv,NULL,NULL,&b)==0);
    CHECK(compare_configuration(a,&rules,&o,&p,false)==EXIT_SUCCESS);
    CHECK(compare_configuration(b,&rules,&o,&p,true)==EXIT_SUCCESS);
    CHECK(monte_carlo_write_summary_csv(a,ls)==0 && monte_carlo_write_summary_csv(b,ps)==0);
    CHECK(fseek(ls,0L,SEEK_SET)==0 && fseek(ps,0L,SEEK_SET)==0);
    char l[1024], e[1024]; size_t rows=0U;
    while(fgets(l,sizeof(l),ls)!=NULL) {
        CHECK(fgets(e,sizeof(e),ps)!=NULL);
        size_t len=strlen(l); CHECK(len>0U && l[len-1U]=='\n');
        CHECK(strncmp(l,e,len-1U)==0 && strcmp(e+len-1U,rows==0U?",policy_aware\n":",1\n")==0);
        ++rows;
    }
    CHECK(rows==5U && fgets(e,sizeof(e),ps)==NULL);
    CHECK(fclose(ls)==0 && fclose(ps)==0);
    CHECK(fseek(legacy,0L,SEEK_SET)==0 && fseek(explicit_csv,0L,SEEK_SET)==0);
    rows=0U;
    while(fgets(l,sizeof(l),legacy)!=NULL) {
        CHECK(fgets(e,sizeof(e),explicit_csv)!=NULL);
        size_t len=strlen(l); CHECK(len>0U && l[len-1U]=='\n');
        l[len-1U]='\0'; CHECK(strncmp(l,e,len-1U)==0 && e[len-1U]==',');
        CHECK(strcmp(e+len-1U,rows==0U?",intrinsic_fantasy_total_tenths,home_adjusted_fantasy_total_tenths\n":",1980,1980\n")==0);
        ++rows;
    }
    CHECK(rows==13U && fgets(e,sizeof(e),explicit_csv)==NULL);
    CHECK(fclose(legacy)==0 && fclose(explicit_csv)==0);
    monte_carlo_result_destroy(a);monte_carlo_result_destroy(b);
    p.criterion_count=2U; p.criteria[1]=SPORTING_HEAD_TO_HEAD;
    p.points=(championship_points_t){0,0,0};
    o.progress_every_attempts=1U;
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,cancel_now,NULL,&b)==0);
    CHECK(monte_carlo_result_completion(b)==MONTE_CARLO_CANCELLED && monte_carlo_result_accepted(b)==1U);
    for(team_index_t t=0U;t<4U;++t) {
        monte_carlo_team_stats_t s;
        CHECK(monte_carlo_result_team_at(b,t,&s)==0 && s.first_place_finishes==1U && s.mean_points==0.0 && s.population_variance_points==0.0);
    }
    monte_carlo_result_destroy(b);
    o.unique_only=o.track_uniqueness=true; o.uniqueness_memory_limit_bytes=1U;
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,NULL,NULL,&b)==0);
    CHECK(monte_carlo_result_completion(b)==MONTE_CARLO_UNIQUENESS_MEMORY_LIMIT && monte_carlo_result_accepted(b)==0U);
    monte_carlo_team_stats_t empty;
    CHECK(monte_carlo_result_team_at(b,0U,&empty)==0 && !empty.has_observations && empty.observations==0U);
    CHECK(compare_configuration(b,&rules,&o,&p,true)==EXIT_SUCCESS);
    monte_carlo_result_destroy(b);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

int main(void) {
    for(unsigned full=0U;full<2U;++full) for(unsigned scope=0U;scope<2U;++scope)
        for(unsigned basis=0U;basis<2U;++basis) for(unsigned b=0U;b<2U;++b)
            CHECK(replay_case(full!=0U,scope,basis,b)==EXIT_SUCCESS);
    CHECK(finite_population()==EXIT_SUCCESS);
    CHECK(legacy_and_partial()==EXIT_SUCCESS);
    return EXIT_SUCCESS;
}
