/*
 * Central Ranking Dogma configurable match scoring contract (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "match.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
    return EXIT_FAILURE; \
} } while (0)

static bool same_rules(const match_rules_t *a, const match_rules_t *b) {
    for (size_t i = 0U; i < 8U; ++i)
        if (a->goal_thresholds_tenths[i] != b->goal_thresholds_tenths[i]) return false;
    return a->post_eighth_step_tenths == b->post_eighth_step_tenths &&
        a->limit_victory_enabled == b->limit_victory_enabled &&
        a->limit_victory_max_gap_tenths == b->limit_victory_max_gap_tenths &&
        a->limit_victory_include_subthreshold == b->limit_victory_include_subthreshold &&
        a->limit_draw_enabled == b->limit_draw_enabled &&
        a->limit_draw_min_gap_tenths == b->limit_draw_min_gap_tenths &&
        a->limit_draw_include_subthreshold == b->limit_draw_include_subthreshold &&
        a->home_advantage_enabled == b->home_advantage_enabled &&
        a->home_advantage_tenths == b->home_advantage_tenths &&
        a->home_advantage_exclude_final_cycle == b->home_advantage_exclude_final_cycle;
}

static bool same_result(const match_result_t *a, const match_result_t *b) {
    return a->home_fantasy_tenths == b->home_fantasy_tenths &&
           a->away_fantasy_tenths == b->away_fantasy_tenths &&
           a->home_goals == b->home_goals && a->away_goals == b->away_goals &&
           a->adjustment == b->adjustment;
}

int main(void) {
    match_rules_t r;
    match_result_t x = {11U, 22U, 33U, 44U, MATCH_ADJUST_LIMIT_DRAW};
    const match_result_t sentinel = x;
    CHECK(match_rules_uniform_from(605U, 35U, 45U, &r) == 0);
    CHECK(r.goal_thresholds_tenths[7] == 850U);
    CHECK(match_rules_validate_configurable(&r) == 0);
    CHECK(match_rules_validate(&r) == -EINVAL);
    CHECK(match_resolve_scores(&r, 605U, 0U, &x) == -EINVAL);
    CHECK(same_result(&x, &sentinel));
    for (uint32_t i = 0U; i < 8U; ++i) {
        const uint32_t t = 605U + 35U * i;
        CHECK(match_resolve_scores_configurable(&r, t-1U, t, &x) == 0);
        CHECK(x.home_goals == i && x.away_goals == i+1U);
        CHECK(match_resolve_scores_configurable(&r, t+1U, t, &x) == 0);
        CHECK(x.home_goals == i+1U && x.away_goals == i+1U);
    }
    CHECK(match_resolve_scores_configurable(&r, 894U, 895U, &x) == 0);
    CHECK(x.home_goals == 8U && x.away_goals == 9U);
    r.goal_thresholds_tenths[1] = 630U;
    CHECK(match_resolve_scores_configurable(&r, 629U, 630U, &x) == 0);
    CHECK(x.home_goals == 1U && x.away_goals == 2U);
    r.goal_thresholds_tenths[1] = 605U;
    CHECK(match_rules_validate_configurable(&r) == -EINVAL);
    r.goal_thresholds_tenths[1] = 630U;
    r.post_eighth_step_tenths = 0U;
    CHECK(match_rules_validate_configurable(&r) == -EINVAL);
    CHECK(match_rules_validate_configurable(NULL) == -EINVAL);
    CHECK(match_resolve_scores_configurable(NULL, 0U, 0U, &x) == -EINVAL);
    CHECK(match_resolve_scores_configurable(&r, 0U, 0U, NULL) == -EINVAL);
    CHECK(match_rules_uniform_from(605U, 35U, 45U, &r) == 0);
    const match_rules_t before = r;
    CHECK(match_rules_uniform_from(0U, 1U, 1U, &r) == -EINVAL);
    CHECK(match_rules_uniform_from(1U, 0U, 1U, &r) == -EINVAL);
    CHECK(match_rules_uniform_from(1U, 1U, 0U, &r) == -EINVAL);
    CHECK(match_rules_uniform_from(1U, 1U, 1U, NULL) == -EINVAL);
    CHECK(match_rules_uniform_from(UINT32_MAX-6U, 1U, 1U, &r) == -EOVERFLOW);
    CHECK(match_rules_uniform_from(1U, UINT32_MAX, 1U, &r) == -EOVERFLOW);
    CHECK(match_rules_uniform(UINT32_MAX, 1U, &r) == -EINVAL);
    CHECK(same_rules(&r, &before));
    CHECK(match_rules_uniform_from(UINT32_MAX-7U, 1U, 1U, &r) == 0);
    CHECK(match_resolve_scores_configurable(&r, UINT32_MAX, UINT32_MAX-1U, &x) == 0);
    CHECK(x.home_goals == 8U && x.away_goals == 7U);
    CHECK(match_rules_uniform_from(1U, 1U, 1U, &r) == 0);
    r.limit_victory_enabled = true;
    r.limit_victory_max_gap_tenths = 1U;
    CHECK(match_resolve_scores_configurable(&r, UINT32_MAX, UINT32_MAX-1U, &x) == 0);
    CHECK(x.home_goals == UINT32_MAX-1U && x.away_goals == UINT32_MAX-1U);
    CHECK(x.adjustment == MATCH_ADJUST_LIMIT_VICTORY);
    r.limit_victory_enabled = false;
    CHECK(match_resolve_scores_configurable(&r, UINT32_MAX, 0U, &x) == 0);
    CHECK(x.home_goals == UINT32_MAX && x.away_goals == 0U);
    r.limit_draw_enabled = true;
    r.limit_draw_min_gap_tenths = 1U;
    CHECK(match_resolve_scores_configurable(&r, UINT32_MAX, UINT32_MAX, &x) == 0);
    CHECK(x.home_goals == UINT32_MAX && x.adjustment == MATCH_ADJUST_NONE);

    CHECK(match_rules_uniform_from(605U, 35U, 45U, &r) == 0);
    r.home_advantage_enabled = true;
    r.home_advantage_tenths = 15U;
    r.home_advantage_exclude_final_cycle = true;
    uint32_t effective = 0U;
    CHECK(match_effective_home_score(&r, 590U, &effective) == 0 && effective == 605U);
    CHECK(match_resolve_scores_configurable(&r, 590U, 604U, &x) == 0);
    CHECK(x.home_fantasy_tenths == 590U && x.away_fantasy_tenths == 604U);
    CHECK(x.home_goals == 1U && x.away_goals == 0U);
    r.limit_victory_enabled = true;
    r.limit_victory_max_gap_tenths = 1U;
    r.limit_victory_include_subthreshold = true;
    CHECK(match_resolve_scores_configurable(&r, 590U, 604U, &x) == 0);
    CHECK(x.home_goals == 0U && x.away_goals == 0U && x.adjustment == MATCH_ADJUST_LIMIT_VICTORY);
    r.limit_victory_enabled = false;
    r.limit_draw_enabled = true;
    r.limit_draw_min_gap_tenths = 10U;
    r.limit_draw_include_subthreshold = true;
    CHECK(match_resolve_scores_configurable(&r, 580U, 585U, &x) == 0);
    CHECK(x.home_goals == 1U && x.away_goals == 0U && x.adjustment == MATCH_ADJUST_LIMIT_DRAW);
    const match_result_t last = x;
    CHECK(match_effective_home_score(&r, UINT32_MAX, &effective) == -EOVERFLOW && effective == 605U);
    CHECK(match_resolve_scores_configurable(&r, UINT32_MAX, 0U, &x) == -EOVERFLOW);
    CHECK(same_result(&x, &last));
    CHECK(match_effective_home_score(NULL, 0U, &effective) == -EINVAL);
    CHECK(match_effective_home_score(&r, 0U, NULL) == -EINVAL);
    r.home_advantage_tenths = 0U;
    CHECK(match_rules_validate_configurable(&r) == -EINVAL);
    r.home_advantage_enabled = false; /* Caller suppresses bonus for final cycle. */
    r.home_advantage_tenths = UINT32_MAX;
    CHECK(match_effective_home_score(&r, UINT32_MAX, &effective) == 0 && effective == UINT32_MAX);

    /* Exhaustive ordinary grid: identical output for every legacy-valid rule. */
    CHECK(match_rules_default(&r) == 0);
    for (unsigned flags = 0U; flags < 8U; ++flags) {
        r.home_advantage_enabled = (flags & 1U) != 0U;
        r.home_advantage_tenths = 20U;
        r.limit_victory_enabled = (flags & 2U) != 0U;
        r.limit_victory_max_gap_tenths = 20U;
        r.limit_victory_include_subthreshold = true;
        r.limit_draw_enabled = (flags & 4U) != 0U;
        r.limit_draw_min_gap_tenths = 10U;
        r.limit_draw_include_subthreshold = true;
        for (uint32_t h = 620U; h <= 1040U; h += 5U)
            for (uint32_t a = 620U; a <= 1040U; a += 5U) {
                match_result_t old, newer;
                CHECK(match_resolve_scores(&r, h, a, &old) == 0);
                CHECK(match_resolve_scores_configurable(&r, h, a, &newer) == 0);
                CHECK(same_result(&old, &newer));
            }
    }
    return EXIT_SUCCESS;
}
