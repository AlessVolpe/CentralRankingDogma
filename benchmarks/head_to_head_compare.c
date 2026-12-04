/*
 * Central Ranking Dogma controlled mini-table benchmark (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 * Synthetic scores and deterministic schedules only; no provider data.
 */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "season_resolution.h"
#ifdef CRD_RESEARCH_PROFILE
#include "research_profile_internal.h"
#endif
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define MAX_TEAMS 128U
#define MAX_CYCLES 3U

typedef enum tie_regime {
    REGIME_DENSE = 0, REGIME_COHORTS = 1, REGIME_SINGLETONS = 2
} tie_regime_t;

typedef struct workload {
    char ids[MAX_TEAMS][TEAM_UUID_TEXT_SIZE];
    competition_team_input_t teams[MAX_TEAMS];
    competition_fixture_input_t fixtures[MAX_CYCLES*(MAX_TEAMS-1U)*(MAX_TEAMS/2U)];
    competition_round_input_t rounds[MAX_CYCLES*(MAX_TEAMS-1U)];
    competition_score_input_t scores[MAX_CYCLES*MAX_TEAMS*(MAX_TEAMS-1U)];
} workload_t;

static void require(int ok, const char *why) {
    if (!ok) { fprintf(stderr, "head_to_head_compare: %s\n", why); exit(EXIT_FAILURE); }
}

static size_t number(const char *text, size_t max) {
    char *end=NULL;
    errno=0;
    const unsigned long v=strtoul(text,&end,10);
    require(errno==0 && end!=text && *end=='\0' && text[0]!='-' && v>0U && v<=max,
            "invalid numeric option");
    return (size_t)v;
}

static double wall_time(void) {
#ifdef _WIN32
    LARGE_INTEGER tick,frequency;
    require(QueryPerformanceCounter(&tick) && QueryPerformanceFrequency(&frequency) && frequency.QuadPart>0,
            "monotonic clock unavailable");
    return (double)tick.QuadPart/(double)frequency.QuadPart;
#else
    struct timespec t;
    require(clock_gettime(CLOCK_MONOTONIC,&t)==0,"monotonic clock unavailable");
    return (double)t.tv_sec+(double)t.tv_nsec*1e-9;
#endif
}

static double cpu_time(void) {
    const clock_t t=clock();
    require(t!=(clock_t)-1,"CPU clock unavailable");
    return (double)t/CLOCKS_PER_SEC;
}

static size_t tier(size_t i,tie_regime_t regime) {
    return regime==REGIME_DENSE?0U:regime==REGIME_COHORTS?i%4U:i;
}

static competition_t *make_competition(size_t n,tie_regime_t regime,size_t cycles,size_t evaluated_cycles) {
    workload_t *w=calloc(1U,sizeof(*w));
    require(w!=NULL,"allocating workload");
    size_t positions[MAX_TEAMS];
    for(size_t i=0U;i<n;++i) {
        require(snprintf(w->ids[i],sizeof(w->ids[i]),"00000000-0000-4000-8000-%012u",(unsigned)(i+1U))==36,
                "UUID formatting");
        w->teams[i]=(competition_team_input_t){w->ids[i],"Synthetic"};
        positions[i]=i;
    }
    for(size_t r=0U;r<cycles*(n-1U);++r) {
        const uint32_t day=(uint32_t)(r+1U);
        competition_fixture_input_t *matches=&w->fixtures[r*(n/2U)];
        for(size_t f=0U;f<n/2U;++f) {
            size_t h=positions[f],a=positions[n-1U-f];
            if(((r%(n-1U))+f+r/(n-1U))%2U!=0U) {const size_t tmp=h;h=a;a=tmp;}
            matches[f]=(competition_fixture_input_t){w->ids[h],w->ids[a]};
        }
        w->rounds[r]=(competition_round_input_t){day,matches,n/2U};
        for(size_t i=0U;i<n;++i) {
            const bool final=r<evaluated_cycles*(n-1U);
            w->scores[r*n+i]=(competition_score_input_t){w->ids[i],day,
                {final?660U+40U*(uint32_t)tier(i,regime):0U,
                 final?FANTASY_SCORE_FINAL:FANTASY_SCORE_PENDING}};
        }
        const size_t last=positions[n-1U];
        for(size_t i=n-1U;i>1U;--i) positions[i]=positions[i-1U];
        positions[1]=last;
    }
    const competition_input_t input={w->teams,n,w->rounds,cycles*(n-1U),w->scores,cycles*n*(n-1U)};
    competition_t *c=NULL;
    const int status=competition_create(&input,&c);
    free(w);
    require(status==0,"constructing competition");
    return c;
}

/* Complete evaluated round-robin cycles with constant tier scores and no modifiers:
 * each team defeats all lower tiers, draws with its own, loses to higher.
 * These expectations are independent of CRD's sorting and scoring paths. */
static uint64_t digest(const season_resolution_t *r,size_t n,tie_regime_t regime,size_t cycles,bool verify) {
    uint64_t hash=UINT64_C(14695981039346656037);
    require(season_resolution_round_count(r)==cycles*(n-1U) && season_resolution_team_count(r)==n,"result dimensions");
    for(size_t pos=0U;pos<n;++pos) {
        season_rank_entry_t e;
        require(season_resolution_rank_at(r,pos,&e)==0,"reading ranking");
        require(e.team_index<n,"team index");
        if(verify) {
            const size_t own=tier(e.team_index,regime);
            size_t above=0U,same=0U,below=0U,tied_before=0U;
            for(size_t i=0U;i<n;++i) {
                const size_t other=tier(i,regime);
                if(other>own) ++above;
                else if(other<own) ++below;
                else {++same;if(i<e.team_index)++tied_before;}
            }
            require(e.sporting_rank==above+1U && pos==above+tied_before &&
                    e.standings.championship_points==cycles*(3U*below+same-1U) &&
                    e.standings.wins==cycles*below && e.standings.draws==cycles*(same-1U) && e.standings.losses==cycles*above &&
                    e.fantasy_total_tenths==cycles*(n-1U)*(660U+40U*own),"independent tier expectation");
        }
        const uint32_t values[]={e.team_index,e.sporting_rank,e.standings.championship_points,
                                 e.fantasy_total_tenths,e.goal_stats.goals_for,e.goal_stats.goals_against};
        for(size_t j=0U;j<sizeof(values)/sizeof(values[0]);++j) {
            hash^=values[j];hash*=UINT64_C(1099511628211);
        }
    }
    return hash;
}

static season_resolution_t *evaluate(const competition_t *c,const match_rules_t *rules,
                                     const season_resolution_options_t *opts,unsigned mode) {
    season_resolution_t *r=NULL;
    sporting_policy_t policy;
    require(sporting_policy_default(&policy)==0,"default policy");
    if(mode==2U) {
        policy.criterion_count=4U;
        policy.criteria[2]=SPORTING_HEAD_TO_HEAD;
        policy.criteria[3]=SPORTING_GOAL_DIFFERENCE;
    }
    const int status=mode==0U?season_resolve_with_options(c,NULL,rules,opts,&r):
        season_resolve_with_policy(c,NULL,rules,opts,&policy,&r);
    require(status==0 && r!=NULL,"resolving workload");
    return r;
}

int main(int argc,char **argv) {
    if(argc!=4 && argc!=6) {
        fprintf(stderr,"usage: %s <even teams:2..128> <blocks:1..100> <iterations:1..100000> [scheduled_cycles:1..3 evaluated_cycles:1..scheduled_cycles]\n",argv[0]);
        return EXIT_FAILURE;
    }
    const size_t n=number(argv[1],MAX_TEAMS),blocks=number(argv[2],100U),iterations=number(argv[3],100000U);
    require(n>=2U && n%2U==0U,"even team count required");
    const size_t cycles=argc==6?number(argv[4],MAX_CYCLES):1U;
    const size_t evaluated_cycles=argc==6?number(argv[5],cycles):1U;
    const season_resolution_scope_t scope=cycles==evaluated_cycles?
        SEASON_RESOLVE_FULL_SEASON:SEASON_RESOLVE_FINALIZED_PREFIX;
    const char *regimes[]={"dense","cohorts","singletons"};
    const char *modes[]={"legacy","scalar","h2h"};
    const char *backends[]={"heap","avl"};
    match_rules_t rules;require(match_rules_default(&rules)==0,"default rules");
    puts("teams,rounds,scheduled_rounds,regime,block,backend,policy,iterations,wall_seconds,cpu_seconds,ranking_wall_seconds,ranking_cpu_seconds,ranking_allocations,ranking_requested_bytes,checksum");
    for(unsigned regime=0U;regime<3U;++regime) {
        const tie_regime_t kind=(tie_regime_t)regime;
        competition_t *c=make_competition(n,kind,cycles,evaluated_cycles);
        uint64_t expected=0U;
        /* Untimed warm-up and closed-form reference check for every cell. */
        for(unsigned cell=0U;cell<6U;++cell) {
            const season_resolution_options_t opts={scope,(season_ranking_backend_t)(cell/3U)};
            season_resolution_t *r=evaluate(c,&rules,&opts,cell%3U);
            const uint64_t h=digest(r,n,kind,evaluated_cycles,true);
            if(cell==0U)expected=h;
            require(h==expected,"warm-up backend/policy mismatch");
            season_resolution_destroy(r);
        }
        for(size_t block=0U;block<blocks;++block) {
            /* Deterministically rotate order so every six-block cycle
             * visits each policy/backend in every within-block position. */
            for(unsigned offset=0U;offset<6U;++offset) {
                const unsigned cell=(unsigned)((offset+block)%6U),mode=cell%3U,b=cell/3U;
                const season_resolution_options_t opts={scope,(season_ranking_backend_t)b};
#ifdef CRD_RESEARCH_PROFILE
                leaderboard_profile_reset();
#endif
                const double start=wall_time(),cpu=cpu_time();
                for(size_t i=0U;i<iterations;++i) {
                    season_resolution_t *r=evaluate(c,&rules,&opts,mode);
                    require(digest(r,n,kind,evaluated_cycles,false)==expected,"measured result mismatch");
                    season_resolution_destroy(r);
                }
                const double elapsed=wall_time()-start,used_cpu=cpu_time()-cpu;
                printf("%zu,%zu,%zu,%s,%zu,%s,%s,%zu,%.9f,%.9f,",n,evaluated_cycles*(n-1U),cycles*(n-1U),regimes[regime],block,backends[b],modes[mode],iterations,elapsed,used_cpu);
#ifdef CRD_RESEARCH_PROFILE
                leaderboard_profile_sample_t stats;
                require(leaderboard_profile_read(LEADERBOARD_PROFILE_RANKING,&stats)==0 && stats.calls==iterations,"ranking profile accounting");
                printf("%.9f,%.9f,%" PRIu64 ",%" PRIu64 ",",stats.wall_seconds,stats.cpu_seconds,stats.wrapper_allocations,stats.wrapper_requested_bytes);
#else
                printf(",,,,");
#endif
                printf("%" PRIu64 "\n",expected);
            }
        }
        competition_destroy(c);
    }
    require(!ferror(stdout),"writing benchmark CSV");
    return EXIT_SUCCESS;
}
