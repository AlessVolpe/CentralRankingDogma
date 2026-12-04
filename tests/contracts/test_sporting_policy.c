/*
 * Central Ranking Dogma sporting-policy validation contract (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "sporting_policy.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
    return EXIT_FAILURE; \
} } while (0)

int main(void) {
    sporting_policy_t p;
    CHECK(sporting_policy_default(NULL) == -EINVAL);
    CHECK(sporting_policy_validate(NULL) == -EINVAL);
    CHECK(sporting_policy_default(&p) == 0);
    CHECK(p.points.win == 3U && p.points.draw == 1U && p.points.loss == 0U);
    CHECK(p.criterion_count == 3U);
    CHECK(p.criteria[0] == SPORTING_CHAMPIONSHIP_POINTS &&
          p.criteria[1] == SPORTING_FANTASY_TOTAL &&
          p.criteria[2] == SPORTING_GOAL_DIFFERENCE);
    CHECK(p.head_to_head_scope == SPORTING_H2H_RESOLVED_ROUNDS);
    CHECK(p.fantasy_total_basis == SPORTING_FANTASY_TOTAL_INTRINSIC);
    CHECK(sporting_policy_validate(&p) == 0);

    p.points = (championship_points_t){0U, 1U, UINT32_MAX};
    p.criterion_count = 6U;
    for (size_t i = 0U; i < 6U; ++i)
        p.criteria[i] = (sporting_criterion_t)(5U - i);
    p.head_to_head_scope = SPORTING_H2H_COMPLETED_SEASON_ONLY;
    p.fantasy_total_basis = SPORTING_FANTASY_TOTAL_HOME_ADJUSTED;
    CHECK(sporting_policy_validate(&p) == 0);
    p.points = (championship_points_t){UINT32_MAX, UINT32_MAX, UINT32_MAX};
    CHECK(sporting_policy_validate(&p) == 0);
    p.points = (championship_points_t){0U, 0U, 0U};
    CHECK(sporting_policy_validate(&p) == 0);
    p.criteria[5] = SPORTING_HEAD_TO_HEAD;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criteria[5] = (sporting_criterion_t)6;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criteria[5] = (sporting_criterion_t)-1;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criterion_count = 5U; /* No championship points. */
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criterion_count = 0U;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criterion_count = SIZE_MAX;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.criterion_count = 1U;
    p.criteria[0] = SPORTING_CHAMPIONSHIP_POINTS;
    CHECK(sporting_policy_validate(&p) == 0); /* Ignore unused slots. */
    p.head_to_head_scope = (sporting_head_to_head_scope_t)2;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    p.head_to_head_scope = SPORTING_H2H_RESOLVED_ROUNDS;
    p.fantasy_total_basis = (sporting_fantasy_total_basis_t)-1;
    CHECK(sporting_policy_validate(&p) == -EINVAL);
    return EXIT_SUCCESS;
}
