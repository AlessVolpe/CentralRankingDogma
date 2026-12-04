/*
 * Central Ranking Dogma policy-aware season contract (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "season_resolution.h"
#include "calendar_test_fixture.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(p) do { if (!(p)) {                                      \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #p);             \
    return EXIT_FAILURE;                                                \
} } while (0)

/* Independent exact expectations for the three directed rounds below.
 * Thresholds 600,650,700,... and home bonus 20 give:
 * A-B 2:1, C-D 3:0; A-C 1:1, D-B 2:3; A-D 3:3, B-C 1:0. */
typedef struct expected_team {
    uint32_t intrinsic, adjusted, wins, draws, losses, gf, ga;
} expected_team_t;

static const expected_team_t expected[] = {
    {1940U,2000U,1U,2U,0U,6U,5U},
    {1910U,1930U,2U,0U,1U,5U,4U},
    {1930U,1950U,1U,1U,1U,4U,2U},
    {1950U,1970U,0U,1U,2U,5U,9U}
};

static int prepare_exact(calendar_test_fixture_t *f) {
    if (calendar_test_prepare(f,4U,3U) != 0) return -1;
    const unsigned pairings[3][4] = {{0U,1U,2U,3U},{0U,2U,3U,1U},{0U,3U,1U,2U}};
    const uint32_t scores[3][4] = {{650U,600U,700U,590U},
                                  {590U,700U,640U,650U},
                                  {700U,610U,590U,710U}};
    for (size_t r=0U;r<3U;++r) {
        for (size_t j=0U;j<2U;++j) {
            f->matches[r][j].home_uuid=f->ids[pairings[r][2U*j]];
            f->matches[r][j].away_uuid=f->ids[pairings[r][2U*j+1U]];
        }
        for (size_t i=0U;i<4U;++i)
            f->scores[r*4U+i].score=(fantasy_score_t){scores[r][i],FANTASY_SCORE_FINAL};
    }
    return 0;
}

static uint32_t points(const expected_team_t *e, const championship_points_t *p) {
    return e->wins*p->win + e->draws*p->draw + e->losses*p->loss;
}

/* Independent pairwise scalar comparison on precomputed expected rows.
 * No engine output, generic ranking, production key or sort is used. */
static int expected_compare(size_t a, size_t b, const sporting_policy_t *p) {
    const expected_team_t *x=&expected[a], *y=&expected[b];
    for (size_t k=0U;k<p->criterion_count;++k) {
        int64_t u=0,v=0;
        switch (p->criteria[k]) {
            case SPORTING_CHAMPIONSHIP_POINTS: u=points(x,&p->points);v=points(y,&p->points);break;
            case SPORTING_FANTASY_TOTAL:
                u=p->fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC?x->intrinsic:x->adjusted;
                v=p->fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC?y->intrinsic:y->adjusted;
                break;
            case SPORTING_GOAL_DIFFERENCE: u=(int64_t)x->gf-x->ga;v=(int64_t)y->gf-y->ga;break;
            case SPORTING_GOALS_FOR: u=x->gf;v=y->gf;break;
            case SPORTING_GOALS_AGAINST: u=x->ga;v=y->ga;
                if (u!=v) return u<v?-1:1;
                break;
            default: abort();
        }
        if (u!=v) return u>v?-1:1;
    }
    return 0;
}

static int verify_order(const competition_t *c,const match_rules_t *rules,
                        const sporting_policy_t *p) {
    const uint32_t goal_pairs[6][2]={{2U,1U},{3U,0U},{1U,1U},{2U,3U},{3U,3U},{1U,0U}};
    for (unsigned backend=0U;backend<2U;++backend) {
        const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,(season_ranking_backend_t)backend};
        season_resolution_t *r=NULL;
        CHECK(season_resolve_with_policy(c,NULL,rules,&opts,p,&r)==0);
        CHECK(season_resolution_round_count(r)==3U && season_resolution_fixture_count(r)==6U);
        CHECK(season_resolution_team_count(r)==4U);
        for (size_t i=0U;i<4U;++i) {
            /* Compute rank and display position by counting strictly better
             * and tied lower-UUID teams, without using a sorting algorithm. */
            size_t better=0U,before=0U;
            for (size_t j=0U;j<4U;++j) {
                int cmp=expected_compare(j,i,p);
                if (cmp<0) ++better;
                if (cmp<0 || (cmp==0 && j<i)) ++before;
            }
            const expected_team_t *e=&expected[i];
            season_rank_entry_t entry;
            season_fantasy_totals_t totals;
            CHECK(season_resolution_rank_at(r,before,&entry)==0);
            CHECK(entry.team_index==i && entry.sporting_rank==better+1U);
            CHECK(entry.standings.team_index==i && entry.standings.championship_points==points(e,&p->points));
            CHECK(entry.standings.wins==e->wins && entry.standings.draws==e->draws && entry.standings.losses==e->losses);
            CHECK(entry.goal_stats.goals_for==e->gf && entry.goal_stats.goals_against==e->ga);
            CHECK(entry.goal_stats.scored_matches==3U && entry.goal_stats.complete);
            CHECK(entry.goal_difference==(int64_t)e->gf-e->ga);
            CHECK(entry.fantasy_total_tenths==e->intrinsic);
            CHECK(season_resolution_fantasy_totals_at(r,before,&totals)==0);
            CHECK(totals.intrinsic_fantasy_total_tenths==e->intrinsic);
            CHECK(totals.home_adjusted_fantasy_total_tenths==e->adjusted);
            CHECK(totals.ranking_fantasy_total_tenths==(p->fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC?e->intrinsic:e->adjusted));
        }
        for (size_t i=0U;i<6U;++i) {
            season_fixture_result_t m;
            CHECK(season_resolution_fixture_at(r,i,&m)==0);
            CHECK(m.result.home_goals==goal_pairs[i][0] && m.result.away_goals==goal_pairs[i][1]);
            fantasy_score_t raw;
            CHECK(competition_score_at(c,m.fixture.home,m.round_index,&raw)==0 && m.result.home_fantasy_tenths==raw.points_tenths);
            CHECK(competition_score_at(c,m.fixture.away,m.round_index,&raw)==0 && m.result.away_fantasy_tenths==raw.points_tenths);
        }
        season_resolution_destroy(r);
    }
    return EXIT_SUCCESS;
}

static int enumerate(const competition_t *c,const match_rules_t *rules,
                     sporting_policy_t *p,unsigned mask,size_t depth,size_t *count) {
    if ((mask&1U)!=0U) {
        p->criterion_count=depth;
        CHECK(verify_order(c,rules,p)==EXIT_SUCCESS);
        ++*count;
    }
    for (unsigned i=0U;i<5U;++i) {
        if ((mask&(1U<<i))!=0U) continue;
        p->criteria[depth]=(sporting_criterion_t)i;
        CHECK(enumerate(c,rules,p,mask|(1U<<i),depth+1U,count)==EXIT_SUCCESS);
    }
    return EXIT_SUCCESS;
}

static int all_scalar_orders(void) {
    calendar_test_fixture_t f;
    CHECK(prepare_exact(&f)==0);
    /* The canonical order must be independent of input roster order. */
    competition_team_input_t t=f.teams[0];f.teams[0]=f.teams[3];f.teams[3]=t;
    competition_t *c=NULL;
    CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;
    CHECK(match_rules_uniform_from(600U,50U,40U,&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=20U;
    sporting_policy_t p;
    CHECK(sporting_policy_default(&p)==0);
    const championship_points_t awards[]={{3U,1U,0U},{0U,1U,3U},{1U,1U,1U}};
    size_t count=0U;
    for (size_t i=0U;i<3U;++i) for (unsigned basis=0U;basis<2U;++basis) {
        p.points=awards[i];p.fantasy_total_basis=(sporting_fantasy_total_basis_t)basis;
        CHECK(enumerate(c,&rules,&p,0U,0U,&count)==EXIT_SUCCESS);
    }
    CHECK(count==1566U); /* 261 ordered subsets * 3 awards * 2 bases */
    season_resolution_t *r=(season_resolution_t *)(uintptr_t)1U;
    CHECK(season_resolve(c,NULL,&rules,SEASON_RESOLVE_FULL_SEASON,&r)==-EINVAL && r==NULL);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static int verify_bonus_schedule(const competition_t *c,const calendar_t *calendar,
                                  size_t resolved,bool excluded) {
    uint32_t homes[4]={0};
    for (size_t round=0U;round<resolved;++round) {
        if (excluded && round>=6U) continue; /* seven scheduled rounds, not prefix */
        for (size_t j=0U;j<2U;++j) {
            fixture_t fixture;
            CHECK((calendar==NULL?competition_fixture_at(c,round,j,&fixture):
                   calendar_fixture_at(calendar,round,j,&fixture))==0);
            ++homes[fixture.home];
        }
    }
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=20U;
    rules.home_advantage_exclude_final_cycle=excluded;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    p.criterion_count=2U;
    for (unsigned mode=0U;mode<2U;++mode) for (unsigned backend=0U;backend<2U;++backend) {
        p.fantasy_total_basis=(sporting_fantasy_total_basis_t)mode;
        season_resolution_options_t opts={SEASON_RESOLVE_FINALIZED_PREFIX,(season_ranking_backend_t)backend};
        season_resolution_t *r=NULL;
        CHECK(season_resolve_with_policy(c,calendar,&rules,&opts,&p,&r)==0);
        CHECK(season_resolution_round_count(r)==resolved);
        CHECK(season_resolution_fixture_count(r)==resolved*2U);
        for (size_t i=0U;i<4U;++i) {
            size_t better=0U,before=0U;
            for (size_t j=0U;j<4U;++j) {
                bool more=mode!=0U && homes[j]>homes[i];
                bool equal=mode==0U || homes[j]==homes[i];
                if (more) ++better;
                if (more || (equal && j<i)) ++before;
            }
            season_rank_entry_t e;season_fantasy_totals_t totals;
            CHECK(season_resolution_rank_at(r,before,&e)==0);
            CHECK(e.team_index==i && e.sporting_rank==better+1U);
            CHECK(e.standings.championship_points==resolved && e.goal_difference==0);
            CHECK(e.goal_stats.goals_for==resolved && e.goal_stats.goals_against==resolved);
            CHECK(season_resolution_fantasy_totals_at(r,before,&totals)==0);
            CHECK(totals.intrinsic_fantasy_total_tenths==660U*resolved);
            CHECK(totals.home_adjusted_fantasy_total_tenths==660U*resolved+20U*homes[i]);
            CHECK(totals.ranking_fantasy_total_tenths==660U*resolved+(mode==0U?0U:20U*homes[i]));
        }
        season_resolution_destroy(r);
    }
    return EXIT_SUCCESS;
}

static int bonus_and_scope(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,4U,7U)==0);
    for (size_t i=0U;i<28U;++i) f.scores[i].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    /* Full, gap with later FINAL cells, and empty prefix. */
    const size_t lengths[]={7U,4U,0U};
    for (size_t j=0U;j<3U;++j) {
        const size_t k=lengths[j];
        if (k<7U) f.scores[k*4U].score=(fantasy_score_t){0U,FANTASY_SCORE_PENDING};
        competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
        CHECK(verify_bonus_schedule(c,NULL,k,false)==EXIT_SUCCESS);
        CHECK(verify_bonus_schedule(c,NULL,k,true)==EXIT_SUCCESS);
        calendar_options_t opts=calendar_options_default();
        opts.seed=592U;opts.method=CALENDAR_METHOD_ROUND_SHUFFLE;
        calendar_generator_t *g=NULL;CHECK(calendar_generator_create(c,&opts,&g)==0);
        for (size_t draw=0U;draw<8U;++draw) {
            calendar_t *candidate=NULL;CHECK(calendar_generator_next(g,&candidate,NULL)==0);
            CHECK(verify_bonus_schedule(c,candidate,k,true)==EXIT_SUCCESS);
            calendar_destroy(candidate);
        }
        calendar_generator_destroy(g);
        match_rules_t rules;CHECK(match_rules_default(&rules)==0);
        sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
        const season_resolution_options_t full={SEASON_RESOLVE_FULL_SEASON,SEASON_RANKING_HEAPSORT};
        season_resolution_t *r=NULL;
        if (k<7U) CHECK(season_resolve_with_policy(c,NULL,&rules,&full,&p,&r)==-EAGAIN && r==NULL);
        else {CHECK(season_resolve_with_policy(c,NULL,&rules,&full,&p,&r)==0);season_resolution_destroy(r);}
        competition_destroy(c);
        if (k<7U) f.scores[k*4U].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    }
    return EXIT_SUCCESS;
}

/* Provider record case D: identical intrinsic scores and outcomes, but
 * fixture orientation changes the adjusted order. Separate original
 * snapshots avoid implying arbitrary reversal is a valid generated draw. */
static int reversed_orientation(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,4U,3U)==0);
    const unsigned pairings[3][4]={{0U,1U,2U,3U},{0U,2U,1U,3U},{0U,3U,1U,2U}};
    for (size_t r=0U;r<3U;++r) for (size_t j=0U;j<2U;++j) {
        f.matches[r][j].home_uuid=f.ids[pairings[r][2U*j]];
        f.matches[r][j].away_uuid=f.ids[pairings[r][2U*j+1U]];
    }
    for (size_t i=0U;i<12U;++i) f.scores[i].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=20U;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    p.fantasy_total_basis=SPORTING_FANTASY_TOTAL_HOME_ADJUSTED;
    for (unsigned reverse=0U;reverse<2U;++reverse) {
        competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
        for (unsigned b=0U;b<2U;++b) {
            const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,(season_ranking_backend_t)b};
            season_resolution_t *r=NULL;
            CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
            for (size_t i=0U;i<4U;++i) {
                season_rank_entry_t e;season_fantasy_totals_t t;
                CHECK(season_resolution_rank_at(r,i,&e)==0);
                CHECK(e.team_index==(reverse==0U?i:3U-i) && e.sporting_rank==i+1U);
                CHECK(e.standings.championship_points==3U && e.goal_difference==0);
                CHECK(season_resolution_fantasy_totals_at(r,i,&t)==0);
                CHECK(t.intrinsic_fantasy_total_tenths==1980U);
                CHECK(t.home_adjusted_fantasy_total_tenths==1980U+20U*(3U-i));
                CHECK(t.ranking_fantasy_total_tenths==t.home_adjusted_fantasy_total_tenths);
            }
            season_resolution_destroy(r);
        }
        competition_destroy(c);
        for (size_t r=0U;r<3U;++r) for (size_t j=0U;j<2U;++j) {
            const char *home=f.matches[r][j].home_uuid;
            f.matches[r][j].home_uuid=f.matches[r][j].away_uuid;
            f.matches[r][j].away_uuid=home;
        }
    }
    return EXIT_SUCCESS;
}

static int legacy_and_ownership(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,4U,3U)==0);
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=20U;
    const season_resolution_options_t opts={SEASON_RESOLVE_FULL_SEASON,SEASON_RANKING_AVL};
    season_resolution_t *legacy=NULL,*r=NULL;
    CHECK(season_resolve_with_options(c,NULL,&rules,&opts,&legacy)==0);
    CHECK(season_resolve_with_policy(c,NULL,&rules,&opts,&p,&r)==0);
    for (size_t i=0U;i<4U;++i) {
        season_rank_entry_t a,b;season_fantasy_totals_t totals;
        CHECK(season_resolution_rank_at(legacy,i,&a)==0 && season_resolution_rank_at(r,i,&b)==0);
        CHECK(a.team_index==b.team_index && a.sporting_rank==b.sporting_rank);
        CHECK(a.fantasy_total_tenths==b.fantasy_total_tenths && a.goal_difference==b.goal_difference);
        CHECK(a.standings.championship_points==b.standings.championship_points);
        CHECK(a.standings.wins==b.standings.wins && a.standings.draws==b.standings.draws && a.standings.losses==b.standings.losses);
        CHECK(a.goal_stats.goals_for==b.goal_stats.goals_for && a.goal_stats.goals_against==b.goal_stats.goals_against);
        CHECK(season_resolution_fantasy_totals_at(r,i,&totals)==0 && totals.ranking_fantasy_total_tenths==a.fantasy_total_tenths);
    }
    season_fantasy_totals_t marker={1U,2U,3U};
    CHECK(season_resolution_fantasy_totals_at(legacy,0U,&marker)==-ENOTSUP);
    CHECK(season_resolution_fantasy_totals_at(r,4U,&marker)==-ERANGE);
    CHECK(season_resolution_fantasy_totals_at(NULL,0U,&marker)==-EINVAL);
    CHECK(season_resolution_fantasy_totals_at(r,0U,NULL)==-EINVAL);
    CHECK(marker.intrinsic_fantasy_total_tenths==1U && marker.home_adjusted_fantasy_total_tenths==2U && marker.ranking_fantasy_total_tenths==3U);
    season_resolution_destroy(legacy);
    season_fantasy_totals_t before,after;
    CHECK(season_resolution_fantasy_totals_at(r,0U,&before)==0);
    competition_destroy(c);p.fantasy_total_basis=SPORTING_FANTASY_TOTAL_HOME_ADJUSTED;
    rules.home_advantage_tenths=UINT32_MAX;
    CHECK(season_resolution_fantasy_totals_at(r,0U,&after)==0);
    CHECK(before.intrinsic_fantasy_total_tenths==after.intrinsic_fantasy_total_tenths &&
          before.home_adjusted_fantasy_total_tenths==after.home_adjusted_fantasy_total_tenths &&
          before.ranking_fantasy_total_tenths==after.ranking_fantasy_total_tenths);
    season_resolution_destroy(r);
    return EXIT_SUCCESS;
}

int main(void) {
    CHECK(all_scalar_orders()==EXIT_SUCCESS);
    CHECK(bonus_and_scope()==EXIT_SUCCESS);
    CHECK(reversed_orientation()==EXIT_SUCCESS);
    CHECK(legacy_and_ownership()==EXIT_SUCCESS);
    return EXIT_SUCCESS;
}
