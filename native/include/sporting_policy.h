/*
 * Central Ranking Dogma sporting policy (milestone 3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef CRD_SPORTING_POLICY_H
#define CRD_SPORTING_POLICY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum sporting_criterion {
    SPORTING_CHAMPIONSHIP_POINTS = 0,
    SPORTING_FANTASY_TOTAL = 1,
    SPORTING_GOAL_DIFFERENCE = 2,
    SPORTING_GOALS_FOR = 3,
    SPORTING_GOALS_AGAINST = 4,
    SPORTING_HEAD_TO_HEAD = 5
} sporting_criterion_t;

typedef struct championship_points {
    uint32_t win;
    uint32_t draw;
    uint32_t loss;
} championship_points_t;

typedef enum sporting_head_to_head_scope {
    SPORTING_H2H_RESOLVED_ROUNDS = 0,
    SPORTING_H2H_COMPLETED_SEASON_ONLY = 1
} sporting_head_to_head_scope_t;

typedef enum sporting_fantasy_total_basis {
    SPORTING_FANTASY_TOTAL_INTRINSIC = 0,
    SPORTING_FANTASY_TOTAL_HOME_ADJUSTED = 1
} sporting_fantasy_total_basis_t;

typedef struct sporting_policy {
    championship_points_t points;
    size_t criterion_count;
    sporting_criterion_t criteria[6];
    sporting_head_to_head_scope_t head_to_head_scope;
    sporting_fantasy_total_basis_t fantasy_total_basis;
} sporting_policy_t;

/* Explicit legacy policy: 3/1/0, points/fantasy total/goal difference,
 * resolved-round head-to-head scope and intrinsic fantasy totals.
 * Returns -EINVAL for NULL; otherwise copies the complete value. */
int sporting_policy_default(sporting_policy_t *out);
/* All uint32_t awards are valid. Require 1..6 unique known criteria,
 * including championship points exactly once, and both valid mode enums.
 * Unused array slots are ignored. Validation is allocation-free and does not
 * certify provider equivalence or season-level arithmetic feasibility. */
int sporting_policy_validate(const sporting_policy_t *policy);

#ifdef __cplusplus
}
#endif
#endif /* CRD_SPORTING_POLICY_H */
