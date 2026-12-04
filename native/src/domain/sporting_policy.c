/*
 * Central Ranking Dogma sporting policy (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "sporting_policy.h"

#include <errno.h>
#include <stdbool.h>

int sporting_policy_default(sporting_policy_t *out) {
    if (out == NULL) return -EINVAL;
    const sporting_policy_t policy = {
        {3U, 1U, 0U}, 3U,
        {SPORTING_CHAMPIONSHIP_POINTS, SPORTING_FANTASY_TOTAL,
         SPORTING_GOAL_DIFFERENCE},
        SPORTING_H2H_RESOLVED_ROUNDS, SPORTING_FANTASY_TOTAL_INTRINSIC
    };
    *out = policy;
    return 0;
}

int sporting_policy_validate(const sporting_policy_t *policy) {
    if (policy == NULL || policy->criterion_count == 0U ||
        policy->criterion_count > 6U ||
        (policy->head_to_head_scope != SPORTING_H2H_RESOLVED_ROUNDS &&
         policy->head_to_head_scope != SPORTING_H2H_COMPLETED_SEASON_ONLY) ||
        (policy->fantasy_total_basis != SPORTING_FANTASY_TOTAL_INTRINSIC &&
         policy->fantasy_total_basis != SPORTING_FANTASY_TOTAL_HOME_ADJUSTED))
        return -EINVAL;

    bool seen[6] = {false};
    for (size_t i = 0U; i < policy->criterion_count; ++i) {
        /* Convert only after checking enum membership. */
        const sporting_criterion_t criterion = policy->criteria[i];
        switch (criterion) {
            case SPORTING_CHAMPIONSHIP_POINTS:
            case SPORTING_FANTASY_TOTAL:
            case SPORTING_GOAL_DIFFERENCE:
            case SPORTING_GOALS_FOR:
            case SPORTING_GOALS_AGAINST:
            case SPORTING_HEAD_TO_HEAD:
                break;
            default:
                return -EINVAL;
        }
        const size_t index = (size_t)criterion;
        if (seen[index]) return -EINVAL;
        seen[index] = true;
    }
    return seen[SPORTING_CHAMPIONSHIP_POINTS] ? 0 : -EINVAL;
}
