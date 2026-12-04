/*
 * Central Ranking Dogma policy-aware batch failure safety (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "monte_carlo.h"
#include "calendar_test_fixture.h"
#include "alloc_internal.h"

#include <errno.h>
#include <stdlib.h>

#define CHECK(p) do { if (!(p)) {                                      \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #p);             \
    return EXIT_FAILURE;                                                \
} } while (0)

static bool note_progress(const monte_carlo_progress_t *progress, void *ctx) {
    size_t *accepted = ctx;
    *accepted = progress->accepted_samples;
    return true;
}

static int allocation_sweep(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f,4U,3U)==0);
    for(size_t i=0U;i<12U;++i) f.scores[i].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    competition_t *c=NULL;
    CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;
    sporting_policy_t p;
    CHECK(match_rules_default(&rules)==0 && sporting_policy_default(&p)==0);
    p.criterion_count=2U; p.criteria[1]=SPORTING_HEAD_TO_HEAD;
    monte_carlo_options_t o=monte_carlo_options_default();
    o.calendar.method=CALENDAR_METHOD_ROUND_SHUFFLE;
    o.requested_samples=o.max_generation_attempts=2U;
    o.track_uniqueness=true; o.uniqueness_memory_limit_bytes=1024U*1024U;
    o.progress_every_attempts=1U;
    for(unsigned b=0U;b<2U;++b) {
        o.ranking_backend=(season_ranking_backend_t)b;
        size_t failed=0U, late=0U;
        bool finished=false;
        for(size_t at=0U;at<2048U;++at) {
            size_t accepted=0U;
            monte_carlo_result_t *r=(monte_carlo_result_t *)(uintptr_t)1U;
            leaderboard_alloc_fail_after(at);
            const int status=monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,note_progress,&accepted,&r);
            leaderboard_alloc_reset();
            if(status==-ENOMEM) {
                CHECK(r==NULL); ++failed;
                if(accepted!=0U) ++late;
            } else {
                CHECK(status==0 && r!=NULL && monte_carlo_result_accepted(r)==2U);
                monte_carlo_result_destroy(r);
                finished=true;break;
            }
        }
        CHECK(finished && failed>=10U && late>0U);
    }
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static int home_in_prefix(const calendar_t *calendar, team_index_t team, bool *home) {
    *home=false;
    for(size_t r=0U;r<2U;++r) for(size_t i=0U;i<2U;++i) {
        fixture_t f;
        CHECK(calendar_fixture_at(calendar,r,i,&f)==0);
        if(f.home==team) *home=true;
    }
    return EXIT_SUCCESS;
}

/* The baseline and first generated prefix fit uint32; the second has an
 * additional applicable home bonus which overflows the cumulative adjusted
 * total but NOT either individual match score. Never skip this failed draw. */
static int late_overflow(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f,4U,6U)==0);
    for(size_t r=0U;r<6U;++r) for(size_t t=0U;t<4U;++t)
        f.scores[r*4U+t].score=r<2U?(fantasy_score_t){650U,FANTASY_SCORE_FINAL}:
                                         (fantasy_score_t){0U,FANTASY_SCORE_PENDING};
    f.scores[2U].score.points_tenths=UINT32_MAX-1000U;
    f.scores[6U].score.points_tenths=900U;
    competition_t *c=NULL;
    CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules; sporting_policy_t p;
    CHECK(match_rules_default(&rules)==0 && sporting_policy_default(&p)==0);
    rules.home_advantage_enabled=true; rules.home_advantage_tenths=200U;
    /* Both bases require both totals to be representable. */
    CHECK(p.fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC);
    monte_carlo_options_t o=monte_carlo_options_default();
    o.calendar.method=CALENDAR_METHOD_ROUND_SHUFFLE;
    o.requested_samples=o.max_generation_attempts=3U;
    o.progress_every_attempts=1U;
    bool found=false;
    for(uint32_t seed=0U;seed<128U && !found;++seed) {
        o.calendar.seed=seed;
        calendar_generator_t *g=NULL;
        CHECK(calendar_generator_create(c,&o.calendar,&g)==0);
        bool home[2];
        for(size_t i=0U;i<2U;++i) {
            calendar_t *draw=NULL;
            CHECK(calendar_generator_next(g,&draw,NULL)==0);
            CHECK(home_in_prefix(draw,2U,&home[i])==EXIT_SUCCESS);
            calendar_destroy(draw);
        }
        calendar_generator_destroy(g);
        found=!home[0] && home[1];
    }
    CHECK(found);
    for(unsigned b=0U;b<2U;++b) {
        o.ranking_backend=(season_ranking_backend_t)b;
        size_t accepted=0U;
        FILE *csv=tmpfile(); CHECK(csv!=NULL);
        monte_carlo_result_t *r=(monte_carlo_result_t *)(uintptr_t)1U;
        CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,csv,note_progress,&accepted,&r)==-EOVERFLOW);
        CHECK(r==NULL && accepted==1U);
        CHECK(fseek(csv,0L,SEEK_SET)==0);
        char line[512];size_t lines=0U;
        while(fgets(line,sizeof(line),csv)!=NULL) ++lines;
        CHECK(lines==5U); /* partial CSV: header and first draw, invalid as dataset */
        CHECK(fclose(csv)==0);
        CHECK(monte_carlo_run(c,&rules,&o,NULL,NULL,NULL,&r)==0);
        CHECK(monte_carlo_result_accepted(r)==3U);
        monte_carlo_result_destroy(r);
    }
    /* A baseline overflow also fails before a sample is drawn. */
    p.points=(championship_points_t){UINT32_MAX,UINT32_MAX,UINT32_MAX};
    monte_carlo_result_t *r=(monte_carlo_result_t *)(uintptr_t)1U;
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,NULL,NULL,&r)==-EOVERFLOW && r==NULL);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static int invalid_inputs_and_io(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f,2U,1U)==0);
    f.scores[0].score=f.scores[1].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    competition_t *c=NULL;
    CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules; sporting_policy_t p;
    CHECK(match_rules_default(&rules)==0 && sporting_policy_default(&p)==0);
    monte_carlo_options_t o=monte_carlo_options_default();
    o.calendar.method=CALENDAR_METHOD_ROUND_SHUFFLE;
    o.requested_samples=o.max_generation_attempts=1U;
    monte_carlo_result_t *r;
#define INVALID(comp, rr, opts, pp, err) do {                          \
    r=(monte_carlo_result_t *)(uintptr_t)1U;                              \
    CHECK(monte_carlo_run_with_policy(comp,rr,opts,pp,NULL,NULL,NULL,&r)==(err) && r==NULL); \
} while(0)
    INVALID(NULL,&rules,&o,&p,-EINVAL);
    INVALID(c,NULL,&o,&p,-EINVAL);
    INVALID(c,&rules,NULL,&p,-EINVAL);
    INVALID(c,&rules,&o,NULL,-EINVAL);
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,NULL,NULL,NULL)==-EINVAL);
    p.criteria[1]=SPORTING_CHAMPIONSHIP_POINTS;
    INVALID(c,&rules,&o,&p,-EINVAL);
    CHECK(sporting_policy_default(&p)==0);
    rules.goal_thresholds_tenths[0]=0U;
    INVALID(c,&rules,&o,&p,-EINVAL);
    CHECK(match_rules_uniform_from(655U,40U,40U,&rules)==0);
    r=(monte_carlo_result_t *)(uintptr_t)1U;
    CHECK(monte_carlo_run(c,&rules,&o,NULL,NULL,NULL,&r)==-EINVAL && r==NULL);
    o.unique_only=true;
    INVALID(c,&rules,&o,&p,-EINVAL);
    o.unique_only=false;
    p.points=(championship_points_t){UINT32_MAX,UINT32_MAX,UINT32_MAX};
    CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,NULL,NULL,NULL,&r)==0);
    monte_carlo_team_stats_t stats;
    CHECK(monte_carlo_result_team_at(r,0U,&stats)==0 && stats.observations==1U &&
          stats.min_points==UINT32_MAX && stats.max_points==UINT32_MAX &&
          stats.mean_points==(double)UINT32_MAX && stats.population_variance_points==0.0);
    monte_carlo_configuration_t configuration={0};
    configuration.policy.points.win=19U;
    CHECK(monte_carlo_result_configuration(NULL,&configuration)==-EINVAL && configuration.policy.points.win==19U);
    CHECK(monte_carlo_result_configuration(r,NULL)==-EINVAL);
    monte_carlo_result_destroy(r);
#ifdef __linux__
    /* /dev/full fails writes even with a successfully opened stream. Cover
     * both immediate failure and a buffered failure detected at final flush. */
    for(unsigned buffered=0U;buffered<2U;++buffered) {
        FILE *stream=fopen("/dev/full","w");
        CHECK(stream!=NULL);
        char buffer[8192];
        CHECK(setvbuf(stream,buffer,buffered?_IOFBF:_IONBF,sizeof(buffer))==0);
        r=(monte_carlo_result_t *)(uintptr_t)1U;
        CHECK(monte_carlo_run_with_policy(c,&rules,&o,&p,stream,NULL,NULL,&r)==-EIO && r==NULL);
        (void)fclose(stream);
    }
#endif
    competition_destroy(c);
    f.scores[0].score=(fantasy_score_t){0U,FANTASY_SCORE_PENDING};
    CHECK(competition_create(&f.input,&c)==0);
    INVALID(c,&rules,&o,&p,-EAGAIN);
    o.scope=SEASON_RESOLVE_FULL_SEASON;
    INVALID(c,&rules,&o,&p,-EAGAIN);
#undef INVALID
    competition_destroy(c);
    return EXIT_SUCCESS;
}

int main(void) {
    CHECK(allocation_sweep()==EXIT_SUCCESS);
    CHECK(late_overflow()==EXIT_SUCCESS);
    CHECK(invalid_inputs_and_io()==EXIT_SUCCESS);
    return EXIT_SUCCESS;
}
