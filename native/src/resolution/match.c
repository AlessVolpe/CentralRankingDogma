/*
 * LeaderboardSystem deterministic fantasy match scoring (milestone 3.1.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "match.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stddef.h>

int match_rules_default(match_rules_t *out) {
    return match_rules_uniform(40U, 40U, out);
}

int match_rules_uniform(uint32_t step, uint32_t after_eight, match_rules_t *out) {
    const int status = match_rules_uniform_from(660U, step, after_eight, out);
    /* Preserve the legacy constructor's invalid-configuration return code. */
    return status == -EOVERFLOW ? -EINVAL : status;
}

int match_rules_uniform_from(uint32_t first, uint32_t step,
                             uint32_t after_eight, match_rules_t *out) {
    if (out == NULL || first == 0U || step == 0U || after_eight == 0U)
        return -EINVAL;
    if (step > (UINT32_MAX - first) / 7U) return -EOVERFLOW;
    match_rules_t rules = {0};
    for (size_t i = 0U; i < 8U; ++i)
        rules.goal_thresholds_tenths[i] = first + (uint32_t)i * step;
    rules.post_eighth_step_tenths = after_eight;
    *out = rules;
    return 0;
}

int match_rules_validate(const match_rules_t *r) {
    if (r == NULL || r->goal_thresholds_tenths[0] != 660U) return -EINVAL;
    return match_rules_validate_configurable(r);
}

int match_rules_validate_configurable(const match_rules_t *r) {
    if (r == NULL || r->goal_thresholds_tenths[0] == 0U ||
        r->post_eighth_step_tenths == 0U) return -EINVAL;
    for (size_t i = 1U; i < 8U; ++i)
        if (r->goal_thresholds_tenths[i] <= r->goal_thresholds_tenths[i-1U])
            return -EINVAL;
    /* An enabled modifier with a zero difference threshold is meaningful:
     * <=0 for victory and >=0 for draw, when goal bands qualify. */
    if (r->home_advantage_enabled && r->home_advantage_tenths == 0U)
        return -EINVAL;
    return 0;
}

static uint32_t basic_goals(const match_rules_t *r, uint32_t score) {
    uint32_t goals = 0U;
    for (size_t i = 0U; i < 8U; ++i)
        if (score >= r->goal_thresholds_tenths[i]) ++goals;
    if (score >= r->goal_thresholds_tenths[7])
        goals += (score - r->goal_thresholds_tenths[7]) /
                 r->post_eighth_step_tenths;
    return goals;
}

/* Caller has already validated the round-effective configuration. */
static int effective_home_score(const match_rules_t *rules, uint32_t hs,
                                uint32_t *out) {
    const uint32_t bonus = rules->home_advantage_enabled ?
                           rules->home_advantage_tenths : 0U;
    if (hs > UINT32_MAX - bonus) return -EOVERFLOW;
    *out = hs + bonus;
    return 0;
}

int match_effective_home_score(const match_rules_t *rules, uint32_t hs,
                               uint32_t *out) {
    if (out == NULL || match_rules_validate_configurable(rules) != 0)
        return -EINVAL;
    return effective_home_score(rules, hs, out);
}

/* Shared scorer; legacy and configurable entry points differ only in
 * validation. T8 >= 8 and tail >= 1 imply basic_goals(score) <= score. */
static int resolve_validated(const match_rules_t *rules, uint32_t hs,
                             uint32_t as, match_result_t *out) {
    uint32_t effective_home;
    const int status = effective_home_score(rules, hs, &effective_home);
    if (status != 0) return status;
    const uint32_t home = basic_goals(rules, effective_home);
    const uint32_t away = basic_goals(rules, as);
    match_result_t next = {hs, as, home, away, MATCH_ADJUST_NONE};
    if (effective_home != as) {
        const bool higher_home = effective_home > as;
        const uint32_t gap = higher_home ? effective_home - as : as - effective_home;
        const uint32_t higher_goals = higher_home ? home : away;
        const uint32_t lower_goals = higher_home ? away : home;
        if (rules->limit_victory_enabled &&
            higher_goals > lower_goals && higher_goals - lower_goals == 1U &&
            gap <= rules->limit_victory_max_gap_tenths &&
            (lower_goals != 0U || rules->limit_victory_include_subthreshold)) {
            if (higher_home) --next.home_goals;
            else --next.away_goals;
            next.adjustment = MATCH_ADJUST_LIMIT_VICTORY;
        } else if (rules->limit_draw_enabled && higher_goals == lower_goals &&
                   gap >= rules->limit_draw_min_gap_tenths &&
                   (higher_goals != 0U || rules->limit_draw_include_subthreshold)) {
            if (higher_goals == UINT32_MAX) return -EOVERFLOW;
            if (higher_home) ++next.home_goals;
            else ++next.away_goals;
            next.adjustment = MATCH_ADJUST_LIMIT_DRAW;
        }
    }
    *out = next;
    return 0;
}

int match_resolve_scores(const match_rules_t *rules, uint32_t hs,
                         uint32_t as, match_result_t *out) {
    if (out == NULL || match_rules_validate(rules) != 0) return -EINVAL;
    return resolve_validated(rules, hs, as, out);
}

int match_resolve_scores_configurable(const match_rules_t *rules, uint32_t hs,
                                      uint32_t as, match_result_t *out) {
    if (out == NULL || match_rules_validate_configurable(rules) != 0)
        return -EINVAL;
    return resolve_validated(rules, hs, as, out);
}
