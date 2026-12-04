/*
 * Central Ranking Dogma mini-table reference verification (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "season_resolution.h"
#include "calendar_test_fixture.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(p) do { if (!(p)) {                                      \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #p);             \
    return EXIT_FAILURE;                                                \
} } while (0)

/* Deliberately slow independent oracle: retain pairwise equivalence/order
 * relations, scan the encounters separately for each team's mini-table,
 * and count strictly better teams. No sort, production keys, group labels,
 * ranking API or resolved production outputs participate in the oracle.
 * Scores below use the default 660/40 bands, no corrections, optional bonus. */
#define MAX_TEAMS 12U
#define MAX_MATCHES 240U

typedef struct oracle_team {
    uint64_t points, intrinsic, adjusted, gf, ga, wins, draws, losses;
} oracle_team_t;

typedef struct oracle_match {
    team_index_t h, a;
    uint32_t hg, ag;
    uint64_t hp, ap;
} oracle_match_t;

static uint32_t goals(uint32_t score) {
    return score < 660U ? 0U : 1U + (score - 660U) / 40U;
}

static int oracle_check(const competition_t *c, const calendar_t *calendar,
                        const match_rules_t *rules, const sporting_policy_t *p,
                        size_t prefix, season_resolution_scope_t scope) {
    const size_t n = competition_team_count(c), rounds = competition_round_count(c);
    CHECK(n <= MAX_TEAMS && prefix * (n / 2U) <= MAX_MATCHES);
    oracle_team_t t[MAX_TEAMS] = {{0}};
    oracle_match_t matches[MAX_MATCHES];
    size_t count = 0U;
    const size_t final_cycle = ((rounds - 1U) / (n - 1U)) * (n - 1U);
    for (size_t r = 0U; r < prefix; ++r) {
        for (size_t f = 0U; f < n / 2U; ++f) {
            fixture_t x;
            CHECK((calendar == NULL ? competition_fixture_at(c,r,f,&x) :
                   calendar_fixture_at(calendar,r,f,&x)) == 0);
            fantasy_score_t hs, as;
            CHECK(competition_score_at(c,x.home,r,&hs)==0);
            CHECK(competition_score_at(c,x.away,r,&as)==0);
            CHECK(hs.status==FANTASY_SCORE_FINAL && as.status==FANTASY_SCORE_FINAL);
            const uint32_t bonus = rules->home_advantage_enabled &&
                !(rules->home_advantage_exclude_final_cycle && r >= final_cycle) ?
                rules->home_advantage_tenths : 0U;
            const uint32_t hg=goals(hs.points_tenths+bonus), ag=goals(as.points_tenths);
            oracle_team_t *h=&t[x.home], *a=&t[x.away];
            h->intrinsic+=hs.points_tenths; a->intrinsic+=as.points_tenths;
            h->adjusted+=hs.points_tenths+bonus; a->adjusted+=as.points_tenths;
            h->gf+=hg; h->ga+=ag; a->gf+=ag; a->ga+=hg;
            uint64_t hp,ap;
            if (hg>ag) {++h->wins;++a->losses;hp=p->points.win;ap=p->points.loss;}
            else if (hg<ag) {++a->wins;++h->losses;hp=p->points.loss;ap=p->points.win;}
            else {++h->draws;++a->draws;hp=ap=p->points.draw;}
            h->points+=hp; a->points+=ap;
            matches[count++]=(oracle_match_t){x.home,x.away,hg,ag,hp,ap};
        }
    }
    int relation[MAX_TEAMS][MAX_TEAMS]={{0}};
    for(size_t k=0U;k<p->criterion_count;++k) {
        const sporting_criterion_t criterion=p->criteria[k];
        if(criterion==SPORTING_HEAD_TO_HEAD &&
           p->head_to_head_scope==SPORTING_H2H_COMPLETED_SEASON_ONLY && prefix<rounds) continue;
        int64_t value[MAX_TEAMS]={0};
        for(size_t i=0U;i<n;++i) {
            switch(criterion) {
                case SPORTING_CHAMPIONSHIP_POINTS: value[i]=(int64_t)t[i].points;break;
                case SPORTING_FANTASY_TOTAL: value[i]=(int64_t)(p->fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC?t[i].intrinsic:t[i].adjusted);break;
                case SPORTING_GOAL_DIFFERENCE: value[i]=(int64_t)t[i].gf-(int64_t)t[i].ga;break;
                case SPORTING_GOALS_FOR: value[i]=(int64_t)t[i].gf;break;
                case SPORTING_GOALS_AGAINST: value[i]=-(int64_t)t[i].ga;break;
                case SPORTING_HEAD_TO_HEAD:
                    for(size_t f=0U;f<count;++f) {
                        const oracle_match_t *m=&matches[f];
                        if(m->h==i && relation[i][m->a]==0) value[i]+=(int64_t)m->hp;
                        if(m->a==i && relation[i][m->h]==0) value[i]+=(int64_t)m->ap;
                    }
                    break;
                default: return EXIT_FAILURE;
            }
        }
        /* All values use the same frozen relation. Refine only after all
         * mini-table sums have been computed, and never revisit a stage. */
        for(size_t i=0U;i<n;++i) for(size_t j=0U;j<n;++j)
            if(relation[i][j]==0) relation[i][j]=value[i]>value[j]?-1:value[i]<value[j]?1:0;
    }
    for(unsigned b=0U;b<2U;++b) {
        const season_resolution_options_t opts={scope,(season_ranking_backend_t)b};
        season_resolution_t *r=NULL;
        CHECK(season_resolve_with_policy(c,calendar,rules,&opts,p,&r)==0);
        CHECK(season_resolution_round_count(r)==prefix && season_resolution_fixture_count(r)==count);
        for(size_t i=0U;i<n;++i) {
            size_t better=0U, before=0U;
            for(size_t j=0U;j<n;++j) {
                if(relation[j][i]<0) ++better;
                if(relation[j][i]<0 || (relation[j][i]==0 && j<i)) ++before;
            }
            season_rank_entry_t e;season_fantasy_totals_t totals;
            CHECK(season_resolution_rank_at(r,before,&e)==0);
            CHECK(e.team_index==i && e.sporting_rank==better+1U);
            CHECK(e.standings.championship_points==t[i].points && e.standings.wins==t[i].wins && e.standings.draws==t[i].draws && e.standings.losses==t[i].losses);
            CHECK(e.goal_stats.goals_for==t[i].gf && e.goal_stats.goals_against==t[i].ga && e.goal_stats.complete);
            CHECK(season_resolution_fantasy_totals_at(r,before,&totals)==0);
            CHECK(totals.intrinsic_fantasy_total_tenths==t[i].intrinsic && totals.home_adjusted_fantasy_total_tenths==t[i].adjusted);
            CHECK(totals.ranking_fantasy_total_tenths==(p->fantasy_total_basis==SPORTING_FANTASY_TOTAL_INTRINSIC?t[i].intrinsic:t[i].adjusted));
        }
        for(size_t i=0U;i<count;++i) {
            season_fixture_result_t f;
            CHECK(season_resolution_fixture_at(r,i,&f)==0);
            CHECK(f.fixture.home==matches[i].h && f.fixture.away==matches[i].a && f.result.home_goals==matches[i].hg && f.result.away_goals==matches[i].ag);
        }
        season_resolution_destroy(r);
    }
    return EXIT_SUCCESS;
}

/* Exact published synthetic cases A/B/C. Rows are indexed by team A..D. */
static int prepare_case(calendar_test_fixture_t *f, char which, size_t rounds) {
    if(calendar_test_prepare(f,4U,rounds)!=0) return -1;
    const unsigned a[3][4]={{0,1,2,3},{0,2,1,3},{0,3,1,2}};
    const unsigned bc[6][4]={{0,1,2,3},{0,2,1,3},{0,3,1,2},{1,0,3,2},{2,0,3,1},{3,0,2,1}};
    const uint32_t sa[3][4]={{700,660,700,660},{660,700,700,660},{700,700,650,660}};
    const uint32_t sb[6][4]={{700,660,660,700},{660,740,700,660},{700,700,660,660},{660,660,660,660},{660,740,700,660},{700,660,700,660}};
    const uint32_t sc[4][4]={{700,660,700,660},{700,660,660,700},{700,700,660,660},{660,660,660,660}};
    for(size_t r=0U;r<rounds;++r) {
        const unsigned *pair=which=='A'?a[r]:bc[r];
        for(size_t j=0U;j<2U;++j) f->matches[r][j]=(competition_fixture_input_t){f->ids[pair[j*2U]],f->ids[pair[j*2U+1U]]};
        for(size_t i=0U;i<4U;++i) {
            const bool final=which!='C'||r<4U;
            const uint32_t score=!final?0U:which=='A'?sa[r][i]:which=='B'?sb[r][i]:sc[r][i];
            f->scores[r*4U+i].score=(fantasy_score_t){score,final?FANTASY_SCORE_FINAL:FANTASY_SCORE_PENDING};
        }
    }
    return 0;
}

static int exact_order(const competition_t *c,const match_rules_t *rules,
                       const sporting_policy_t *p,season_resolution_scope_t scope,
                       const unsigned order[4],const unsigned ranks[4]) {
    for(unsigned b=0U;b<2U;++b) {
        const season_resolution_options_t opts={scope,(season_ranking_backend_t)b};
        season_resolution_t *r=NULL;CHECK(season_resolve_with_policy(c,NULL,rules,&opts,p,&r)==0);
        for(size_t i=0U;i<4U;++i) {
            season_rank_entry_t e;CHECK(season_resolution_rank_at(r,i,&e)==0);
            CHECK(e.team_index==order[i] && e.sporting_rank==ranks[i]);
        }
        season_resolution_destroy(r);
    }
    return EXIT_SUCCESS;
}

static int known_cases(void) {
    calendar_test_fixture_t f;competition_t *c=NULL;
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    const unsigned abcd[]={0,1,2,3}, ordinal[]={1,2,3,4};
    CHECK(prepare_case(&f,'A',3U)==0 && competition_create(&f.input,&c)==0);
    p.criteria[2]=SPORTING_HEAD_TO_HEAD;
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,abcd,ordinal)==EXIT_SUCCESS);
    p.criteria[1]=SPORTING_HEAD_TO_HEAD;p.criterion_count=2U;
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,abcd,(unsigned[]){1,1,1,4})==EXIT_SUCCESS);
    competition_destroy(c);
    CHECK(prepare_case(&f,'B',6U)==0 && competition_create(&f.input,&c)==0);
    p.criterion_count=3U;p.criteria[2]=SPORTING_FANTASY_TOTAL;
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,(unsigned[]){2,1,0,3},ordinal)==EXIT_SUCCESS);
    p.criterion_count=2U;
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,(unsigned[]){2,0,1,3},(unsigned[]){1,2,2,4})==EXIT_SUCCESS);
    competition_destroy(c);
    for(size_t rounds=4U;rounds<=6U;rounds+=2U) {
        CHECK(prepare_case(&f,'C',rounds)==0 && competition_create(&f.input,&c)==0);
        for(unsigned mode=0U;mode<2U;++mode) {
            p.head_to_head_scope=(sporting_head_to_head_scope_t)mode;
            if(rounds==6U && mode==1U)
                CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FINALIZED_PREFIX,abcd,(unsigned[]){1,2,2,2})==EXIT_SUCCESS);
            else CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FINALIZED_PREFIX,(unsigned[]){0,2,3,1},(unsigned[]){1,2,2,4})==EXIT_SUCCESS);
            CHECK(oracle_check(c,NULL,&rules,&p,4U,SEASON_RESOLVE_FINALIZED_PREFIX)==EXIT_SUCCESS);
            if(rounds==4U) CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,(unsigned[]){0,2,3,1},(unsigned[]){1,2,2,4})==EXIT_SUCCESS);
        }
        if(rounds==6U) {
            season_resolution_t *r=NULL;const season_resolution_options_t o={SEASON_RESOLVE_FULL_SEASON,SEASON_RANKING_HEAPSORT};
            CHECK(season_resolve_with_policy(c,NULL,&rules,&o,&p,&r)==-EAGAIN && r==NULL);
        }
        competition_destroy(c);
    }
    return EXIT_SUCCESS;
}

static int enumerate(const competition_t *c,const match_rules_t *rules,
                     sporting_policy_t *p,unsigned mask,size_t depth,size_t *count) {
    if((mask&33U)==33U) { /* both championship points and head-to-head */
        p->criterion_count=depth;
        CHECK(oracle_check(c,NULL,rules,p,6U,SEASON_RESOLVE_FULL_SEASON)==EXIT_SUCCESS);
        ++*count;
    }
    for(unsigned i=0U;i<6U;++i) if((mask&(1U<<i))==0U) {
        p->criteria[depth]=(sporting_criterion_t)i;
        CHECK(enumerate(c,rules,p,mask|(1U<<i),depth+1U,count)==EXIT_SUCCESS);
    }
    return EXIT_SUCCESS;
}

static int exhaustive_orders(void) {
    calendar_test_fixture_t f;competition_t *c=NULL;
    CHECK(prepare_case(&f,'B',6U)==0 && competition_create(&f.input,&c)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=20U;
    rules.home_advantage_exclude_final_cycle=true;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    const championship_points_t awards[]={{3,1,0},{0,1,3},{1,1,1},{0,0,0}};
    for(size_t a=0U;a<4U;++a) for(unsigned basis=0U;basis<2U;++basis) {
        p.points=awards[a];p.fantasy_total_basis=(sporting_fantasy_total_basis_t)basis;
        size_t count=0U;CHECK(enumerate(c,&rules,&p,0U,0U,&count)==EXIT_SUCCESS);
        CHECK(count==1370U);
    }
    competition_destroy(c);
    return EXIT_SUCCESS;
}

static int generated_and_pending(void) {
    calendar_test_fixture_t f;
    CHECK(calendar_test_prepare(&f,8U,14U)==0);
    /* Later FINAL values after a pending gap must not enter the mini-table. */
    for(size_t i=0U;i<8U*14U;++i) f.scores[i].score=(fantasy_score_t){660U+(uint32_t)((i*37U+i/8U*19U)%160U),FANTASY_SCORE_FINAL};
    f.scores[8U*5U].score=(fantasy_score_t){0U,FANTASY_SCORE_PENDING};
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.home_advantage_enabled=true;rules.home_advantage_tenths=15U;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    const sporting_criterion_t orders[][4]={{SPORTING_CHAMPIONSHIP_POINTS,SPORTING_HEAD_TO_HEAD,SPORTING_FANTASY_TOTAL,SPORTING_GOAL_DIFFERENCE},{SPORTING_FANTASY_TOTAL,SPORTING_HEAD_TO_HEAD,SPORTING_GOALS_AGAINST,SPORTING_CHAMPIONSHIP_POINTS},{SPORTING_HEAD_TO_HEAD,SPORTING_GOALS_FOR,SPORTING_CHAMPIONSHIP_POINTS,SPORTING_FANTASY_TOTAL}};
    calendar_options_t genopts=calendar_options_default();genopts.seed=531U;
    for(unsigned method=0U;method<2U;++method) {
        genopts.method=(calendar_method_t)method;
        calendar_generator_t *g=NULL;CHECK(calendar_generator_create(c,&genopts,&g)==0);
        for(size_t draw=0U;draw<8U;++draw) {
            calendar_t *cal=NULL;CHECK(calendar_generator_next(g,&cal,NULL)==0);
            for(size_t o=0U;o<3U;++o) for(unsigned mode=0U;mode<2U;++mode) {
                p.criterion_count=4U;for(size_t k=0U;k<4U;++k)p.criteria[k]=orders[o][k];
                p.head_to_head_scope=(sporting_head_to_head_scope_t)mode;
                p.fantasy_total_basis=SPORTING_FANTASY_TOTAL_HOME_ADJUSTED;
                p.points=(championship_points_t){2U,1U,1U};
                CHECK(oracle_check(c,cal,&rules,&p,5U,SEASON_RESOLVE_FINALIZED_PREFIX)==EXIT_SUCCESS);
            }
            calendar_destroy(cal);
        }
        calendar_generator_destroy(g);
    }
    competition_destroy(c);
    /* A group with no internal meetings, and a maximum representable
     * mini-table subtotal from an actual mutual draw. */
    CHECK(calendar_test_prepare(&f,4U,1U)==0);
    for(size_t i=0U;i<4U;++i)f.scores[i].score=(fantasy_score_t){660U,FANTASY_SCORE_FINAL};
    CHECK(competition_create(&f.input,&c)==0);
    CHECK(match_rules_default(&rules)==0);CHECK(sporting_policy_default(&p)==0);
    p.criteria[1]=SPORTING_HEAD_TO_HEAD;p.criterion_count=2U;p.points.draw=UINT32_MAX;
    CHECK(oracle_check(c,NULL,&rules,&p,1U,SEASON_RESOLVE_FULL_SEASON)==EXIT_SUCCESS);
    competition_destroy(c);
    /* Two winning teams share points but have not played one another. */
    f.scores[0].score.points_tenths=700U;f.scores[1].score.points_tenths=700U;
    CHECK(competition_create(&f.input,&c)==0);p.points=(championship_points_t){3,1,0};
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,(unsigned[]){0,1,2,3},(unsigned[]){1,1,3,3})==EXIT_SUCCESS);
    competition_destroy(c);
    f.scores[0].score=(fantasy_score_t){0U,FANTASY_SCORE_PENDING};
    CHECK(competition_create(&f.input,&c)==0);
    CHECK(oracle_check(c,NULL,&rules,&p,0U,SEASON_RESOLVE_FINALIZED_PREFIX)==EXIT_SUCCESS);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

/* Both A and B have 1370 intrinsic tenths and three points. The draw
 * limitation turns B's first 699:670 effective-score advantage into a
 * 2:1 win; raw goal bands would leave the mini-table tied. UUID order must
 * not hide a failure to use the corrected goals. */
static int corrected_outcome(void) {
    calendar_test_fixture_t f;CHECK(calendar_test_prepare(&f,4U,2U)==0);
    const unsigned pair[2][4]={{0,1,2,3},{0,3,1,2}};
    const uint32_t scores[2][4]={{670,699,660,700},{700,671,740,660}};
    for(size_t r=0U;r<2U;++r) {
        for(size_t j=0U;j<2U;++j) f.matches[r][j]=(competition_fixture_input_t){f.ids[pair[r][j*2U]],f.ids[pair[r][j*2U+1U]]};
        for(size_t i=0U;i<4U;++i) f.scores[r*4U+i].score=(fantasy_score_t){scores[r][i],FANTASY_SCORE_FINAL};
    }
    competition_t *c=NULL;CHECK(competition_create(&f.input,&c)==0);
    match_rules_t rules;CHECK(match_rules_default(&rules)==0);
    rules.limit_draw_enabled=true;rules.limit_draw_min_gap_tenths=25U;
    sporting_policy_t p;CHECK(sporting_policy_default(&p)==0);
    p.criteria[0]=SPORTING_FANTASY_TOTAL;p.criteria[1]=SPORTING_HEAD_TO_HEAD;p.criteria[2]=SPORTING_CHAMPIONSHIP_POINTS;
    CHECK(exact_order(c,&rules,&p,SEASON_RESOLVE_FULL_SEASON,(unsigned[]){2,1,0,3},(unsigned[]){1,2,3,4})==EXIT_SUCCESS);
    competition_destroy(c);
    return EXIT_SUCCESS;
}

int main(void) {
    CHECK(known_cases()==EXIT_SUCCESS);
    CHECK(exhaustive_orders()==EXIT_SUCCESS);
    CHECK(generated_and_pending()==EXIT_SUCCESS);
    CHECK(corrected_outcome()==EXIT_SUCCESS);
    return EXIT_SUCCESS;
}
