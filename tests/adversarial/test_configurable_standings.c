/*
 * Central Ranking Dogma configurable standings and rollback (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "standings.h"
#include "standings_internal.h"
#include "alloc_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
    return EXIT_FAILURE; \
} } while (0)

static bool row_equal(const standing_entry_t *a, const standing_entry_t *b) {
    return a->team_index == b->team_index &&
        a->championship_points == b->championship_points &&
        a->wins == b->wins && a->draws == b->draws && a->losses == b->losses;
}

static bool goals_equal(const standings_goal_stats_t *a,
                         const standings_goal_stats_t *b) {
    return a->goals_for == b->goals_for && a->goals_against == b->goals_against &&
        a->scored_matches == b->scored_matches && a->complete == b->complete;
}

int main(void) {
    const competition_team_input_t teams[] = {
        {"00000000-0000-4000-8000-000000000001", "First"},
        {"00000000-0000-4000-8000-000000000002", "Second"}
    };
    const competition_fixture_input_t fixture = {teams[0].uuid, teams[1].uuid};
    const competition_round_input_t round = {12U, &fixture, 1U};
    const competition_score_input_t scores[] = {
        {teams[0].uuid, 12U, {0U, FANTASY_SCORE_PENDING}},
        {teams[1].uuid, 12U, {0U, FANTASY_SCORE_PENDING}}
    };
    const competition_input_t input = {teams, 2U, &round, 1U, scores, 2U};
    competition_t *c = NULL;
    CHECK(competition_create(&input, &c) == 0);

    championship_points_t points = {0U, 1U, 3U};
    standings_t *s = (standings_t *)(uintptr_t)1U;
    CHECK(standings_create_with_points(c, NULL, &s) == -EINVAL && s == NULL);
    s = (standings_t *)(uintptr_t)1U;
    CHECK(standings_create_with_points(NULL, &points, &s) == -EINVAL && s == NULL);
    CHECK(standings_create_with_points(c, &points, NULL) == -EINVAL);
    for (size_t i = 0U; i < 5U; ++i) {
        s = (standings_t *)(uintptr_t)1U;
        leaderboard_alloc_fail_after(i);
        const int status = standings_create_with_points(c, &points, &s);
        leaderboard_alloc_reset();
        if (i < 4U) CHECK(status == -ENOMEM && s == NULL);
        else { CHECK(status == 0 && s != NULL); standings_destroy(s); }
    }
    CHECK(standings_create_with_points(c, &points, &s) == 0);
    points = (championship_points_t){9U, 9U, 9U}; /* Copied, not borrowed. */
    CHECK(standings_record_scored_match(s, 0U, 1U, 2U, 1U) == 0);
    CHECK(standings_record_scored_match(s, 1U, 0U, 0U, 0U) == 0);
    CHECK(standings_record_match(s, 0U, 1U, STANDINGS_LOSS) == 0);
    CHECK(standings_record_result(s, 0U, STANDINGS_LOSS) == 0);
    standing_entry_t h, a;
    standings_goal_stats_t hg, ag;
    CHECK(standings_entry_at(s, 0U, &h) == 0);
    CHECK(standings_entry_at(s, 1U, &a) == 0);
    CHECK(h.wins == 1U && h.draws == 1U && h.losses == 2U && h.championship_points == 7U);
    CHECK(a.wins == 1U && a.draws == 1U && a.losses == 1U && a.championship_points == 4U);
    CHECK(standings_goal_stats_at(s, 0U, &hg) == 0);
    CHECK(hg.goals_for == 2U && hg.goals_against == 1U && hg.scored_matches == 2U && !hg.complete);
    CHECK(standings_record_result(s, 0U, (standings_result_t)2) == -EINVAL);
    CHECK(row_equal(&h, &s->entries[0]));
    standings_reset(s);
    CHECK(standings_record_scored_match(s, 1U, 0U, 1U, 2U) == 0);
    CHECK(standings_entry_at(s, 0U, &h) == 0 && h.wins == 1U && h.championship_points == 0U);
    CHECK(standings_entry_at(s, 1U, &a) == 0 && a.losses == 1U && a.championship_points == 3U);
    CHECK(standings_goal_stats_at(s, 0U, &hg) == 0 && hg.complete);
    standings_destroy(s);

    /* Each outcome's award may be UINT32_MAX; exact maximum succeeds once. */
    points = (championship_points_t){UINT32_MAX, UINT32_MAX, UINT32_MAX};
    CHECK(standings_create_with_points(c, &points, &s) == 0);
    for (size_t i = 0U; i < 3U; ++i) {
        const standings_result_t outcomes[] = {STANDINGS_WIN, STANDINGS_DRAW, STANDINGS_LOSS};
        standings_reset(s);
        CHECK(standings_record_result(s, 1U, outcomes[i]) == 0);
        CHECK(standings_entry_at(s, 1U, &a) == 0 && a.championship_points == UINT32_MAX);
        CHECK(standings_entry_at(s, 0U, &h) == 0);
        hg = s->goals[0]; ag = s->goals[1];
        CHECK(standings_record_result(s, 1U, outcomes[i]) == -EOVERFLOW);
        CHECK(standings_record_match(s, 0U, 1U, outcomes[i]) == -EOVERFLOW);
        CHECK(standings_record_scored_match(s, 0U, 1U, 2U, 1U) == -EOVERFLOW);
        CHECK(row_equal(&h, &s->entries[0]) && row_equal(&a, &s->entries[1]));
        CHECK(goals_equal(&hg, &s->goals[0]) && goals_equal(&ag, &s->goals[1]));
    }
    standings_destroy(s);

    /* Zero awards do not suppress W/D/L or goal counters. */
    points = (championship_points_t){0U, 0U, 0U};
    CHECK(standings_create_with_points(c, &points, &s) == 0);
    competition_destroy(c); /* The collection also owns its team IDs. */
    CHECK(standings_record_scored_match(s, 0U, 1U, 1U, 0U) == 0);
    CHECK(standings_record_scored_match(s, 0U, 1U, 0U, 0U) == 0);
    CHECK(standings_record_scored_match(s, 0U, 1U, 0U, 1U) == 0);
    CHECK(standings_entry_at(s, 0U, &h) == 0);
    CHECK(h.championship_points == 0U && h.wins == 1U && h.draws == 1U && h.losses == 1U);
    CHECK(standings_goal_stats_at(s, 0U, &hg) == 0);
    CHECK(hg.complete && hg.goals_for == 1U && hg.goals_against == 1U);
    /* Even with zero awards, each W/D/L counter is checked independently. */
    for (size_t i = 0U; i < 3U; ++i) {
        const standings_result_t outcomes[] = {STANDINGS_WIN, STANDINGS_DRAW, STANDINGS_LOSS};
        standings_reset(s);
        uint32_t *counters[] = {&s->entries[1].wins, &s->entries[1].draws, &s->entries[1].losses};
        *counters[i] = UINT32_MAX;
        h = s->entries[0]; a = s->entries[1];
        CHECK(standings_record_match(s, 1U, 0U, outcomes[i]) == -EOVERFLOW);
        CHECK(row_equal(&h, &s->entries[0]) && row_equal(&a, &s->entries[1]));
    }
    standings_reset(s);
    CHECK(standings_record_scored_match(s, 0U, 1U, UINT32_MAX, 0U) == 0);
    h = s->entries[0]; a = s->entries[1]; hg = s->goals[0]; ag = s->goals[1];
    CHECK(standings_record_scored_match(s, 0U, 1U, 1U, 0U) == -EOVERFLOW);
    CHECK(row_equal(&h, &s->entries[0]) && row_equal(&a, &s->entries[1]));
    CHECK(goals_equal(&hg, &s->goals[0]) && goals_equal(&ag, &s->goals[1]));
    standings_destroy(s);
    return EXIT_SUCCESS;
}
