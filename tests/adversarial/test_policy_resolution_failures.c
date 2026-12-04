/*
 * Central Ranking Dogma policy-aware season failure contract (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "season_resolution.h"
#include "calendar_test_fixture.h"
#include "alloc_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(p) do { if (!(p)) {                                      \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#p);                \
    return EXIT_FAILURE;                                                \
} } while (0)

static int allocation_and_validation(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,4U,3U)==0);
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    for (unsigned backend=0U;backend<2U;++backend) {
        season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,(season_ranking_backend_t)backend};
        size_t failures=0U;bool success=false;
        for (size_t i=0U;i<256U;++i) {
            season_resolution_t *r=(season_resolution_t *)(uintptr_t)1U;
            leaderboard_alloc_fail_after(i);
            const int status=season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r);
            leaderboard_alloc_reset();
            if (status==-ENOMEM) {CHECK(r==NULL);++failures;}
            else {CHECK(status==0 && r!=NULL);season_resolution_destroy(r);success=true;break;}
        }
        CHECK(success && failures>=10U);
    }
    season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,SEASON_RANKING_HEAPSORT};
    season_resolution_t *r=(season_resolution_t *)(uintptr_t)1U;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,NULL,&r)==-EINVAL && r==NULL);
    CHECK(season_resolve_with_policy(c,NULL,&rules,NULL,&p,&r)==-EINVAL && r==NULL);
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,NULL)==-EINVAL);
    opts.ranking_backend=(season_ranking_backend_t)99;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EINVAL && r==NULL);
    opts.ranking_backend=SEASON_RANKING_HEAPSORT;
    p.criteria[1]=SPORTING_CHAMPIONSHIP_POINTS;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EINVAL && r==NULL);
    p.criteria[1]=SPORTING_HEAD_TO_HEAD;
    /* Exercise every active mini-table allocation, including its group map. */
    for (unsigned backend=0U;backend<2U;++backend) {
        opts.ranking_backend=(season_ranking_backend_t)backend;
        size_t failures=0U;bool success=false;
        for (size_t i=0U;i<256U;++i) {
            r=(season_resolution_t *)(uintptr_t)1U;
            leaderboard_alloc_fail_after(i);
            const int status=season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r);
            leaderboard_alloc_reset();
            if (status==-ENOMEM) {CHECK(r==NULL);++failures;}
            else {CHECK(status==0 && r!=NULL);season_resolution_destroy(r);success=true;break;}
        }
        CHECK(success && failures>=11U);
    }
    p.head_to_head_scope=SPORTING_H2H_COMPLETED_SEASON_ONLY;
    opts.scope=SEASON_RESOLVE_FINALIZED_PREFIX;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
    season_resolution_destroy(r);
    competition_destroy(c);
    /* Inactive head-to-head must be skipped, not reject the valid policy. */
    f.scores[0].score=(fantasy_score_t){0U,FANTASY_SCORE_PENDING};
    CHECK(competition_create(&f.input,&c)==0);
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
    CHECK(season_resolution_round_count(r)==0U);
    season_resolution_destroy(r);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static int overflow(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,2U,2U)==0);
    /* Same home team both rounds is valid for original resolution. Each
     * effective score fits, and legacy intrinsic totals fit. The explicit
     * adjusted total (4.4 billion) alone exceeds UINT32_MAX. */
    f.matches[1][0]=f.matches[0][0];
    for (size_t i=0U;i<4U;++i) f.scores[i].score=(fantasy_score_t){2000000000U,FANTASY_SCORE_FINAL};
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=200000000U;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    for (unsigned backend=0U;backend<2U;++backend) {
        const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,(season_ranking_backend_t)backend};
        season_resolution_t *r=NULL;
        CHECK(season_resolve_with_options(c,NULL,&rules,&opts,&r)==0);
        season_resolution_destroy(r);
        for (unsigned basis=0U;basis<2U;++basis) {
            p.fantasy_total_basis=(sporting_fantasy_total_basis_t)basis;
            r=(season_resolution_t *)(uintptr_t)1U;
            CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EOVERFLOW && r==NULL);
        }
        rules.home_advantage_exclude_final_cycle=true;
        CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
        season_resolution_destroy(r);
        rules.home_advantage_exclude_final_cycle=false;
    }
    rules.home_advantage_enabled=false;
    p.points.draw=UINT32_MAX;
    const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,SEASON_RANKING_HEAPSORT};
    season_resolution_t *r=NULL;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EOVERFLOW && r==NULL);
    competition_destroy(c);
    /* Per-fixture bonus overflow. */
    CHECK(calendar_test_prepare(&f,2U,1U)==0);
    f.scores[0].score=(fantasy_score_t){UINT32_MAX,FANTASY_SCORE_FINAL};
    CHECK(competition_create(&f.input,&c)==0);
    CHECK(sporting_policy_default(&p)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=1U;
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EOVERFLOW && r==NULL);
    competition_destroy(c);
    /* Goals against can overflow even when each team's intrinsic and
     * effective totals fit: two different opponents score UINT32_MAX. */
    CHECK(calendar_test_prepare(&f,4U,3U)==0);
    for(size_t i=0U;i<12U;++i) f.scores[i].score=(fantasy_score_t){0U,FANTASY_SCORE_FINAL};
    /* Circle method holds A at home; D then C are its first opponents. */
    f.scores[3].score.points_tenths=UINT32_MAX;
    f.scores[6].score.points_tenths=UINT32_MAX;
    CHECK(competition_create(&f.input,&c)==0);
    CHECK(match_rules_uniform_from(1U,1U,1U,&rules)==0);
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==-EOVERFLOW && r==NULL);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

/* Exercise exact signed comparison at the full uint32 goal range, not
 * merely small negative goal differences. All outcomes award zero points. */
static int extreme_scalar_keys(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,2U,1U)==0);
    f.scores[0].score=(fantasy_score_t){0U,FANTASY_SCORE_FINAL};
    f.scores[1].score=(fantasy_score_t){UINT32_MAX,FANTASY_SCORE_FINAL};
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;CHECK(match_rules_uniform_from(1U,1U,1U,&rules)==0);
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    p.points=(championship_points_t){0U,0U,0U};p.criterion_count=2U;
    p.criteria[0]=SPORTING_CHAMPIONSHIP_POINTS;
    const sporting_criterion_t criteria[]={SPORTING_FANTASY_TOTAL,SPORTING_GOAL_DIFFERENCE,
                                           SPORTING_GOALS_FOR,SPORTING_GOALS_AGAINST};
    for(size_t i=0U;i<4U;++i) for(unsigned b=0U;b<2U;++b) {
        p.criteria[1]=criteria[i];
        const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,(season_ranking_backend_t)b};
        season_resolution_t *r=NULL;CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
        season_rank_entry_t first,last;
        CHECK(season_resolution_rank_at(r,0U,&first)==0 && season_resolution_rank_at(r,1U,&last)==0);
        CHECK(first.team_index==1U && first.sporting_rank==1U && last.team_index==0U && last.sporting_rank==2U);
        CHECK(first.goal_difference==(int64_t)UINT32_MAX && last.goal_difference==-(int64_t)UINT32_MAX);
        season_resolution_destroy(r);
    }
    competition_destroy(c);
    return EXIT_SUCCESS;
}

int main(void) {
    CHECK(allocation_and_validation()==EXIT_SUCCESS);
    CHECK(overflow()==EXIT_SUCCESS);
    CHECK(extreme_scalar_keys()==EXIT_SUCCESS);
    return EXIT_SUCCESS;
}
