/*
 * LeaderboardSystem mutable championship standings (milestone 3.0.11).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef LEADERBOARD_STANDINGS_H
#define LEADERBOARD_STANDINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "competition.h"
#include "sporting_policy.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Outcome identifiers, not configurable championship awards or fantasy points. */
typedef enum standings_result {
    STANDINGS_LOSS = 0,
    STANDINGS_DRAW = 1,
    STANDINGS_WIN = 3
} standings_result_t;

typedef struct standing_entry {
    team_index_t team_index;
    uint32_t championship_points; /* configured win/draw/loss awards */
    uint32_t wins;
    uint32_t draws;
    uint32_t losses;
} standing_entry_t;

typedef struct standings standings_t;

/* Goal values describe only scored matches. Complete is true only when
 * scored_matches equals the corresponding W+D+L count. */
typedef struct standings_goal_stats {
    uint32_t goals_for;
    uint32_t goals_against;
    uint32_t scored_matches;
    bool complete;
} standings_goal_stats_t;

/* Creates zeroed standings with the same UUID-sorted indices as competition.
 * Copies the team UUIDs; the source competition can be destroyed afterwards.
 * Accepts partially completed competition snapshots. All allocations are
 * owned by standings_t. Returns 0 or negative errno; *out=NULL on failure. */
int standings_create(const competition_t *competition, standings_t **out);
/* Same ownership and failure contract as standings_create, with a required
 * award configuration copied by value. Any uint32_t awards are valid.
 * standings_create selects the legacy 3/1/0 awards. */
int standings_create_with_points(const competition_t *competition,
                                 const championship_points_t *points,
                                 standings_t **out);
void standings_destroy(standings_t *standings);
size_t standings_team_count(const standings_t *standings);

/* A successful lookup copies the entry into caller memory. No pointer into
 * mutable internal state escapes. Invalid input: -EINVAL; unknown UUID:
 * -ENOENT; out-of-bounds team index: -ERANGE. */
int standings_entry_at(const standings_t *standings, team_index_t team_index,
                       standing_entry_t *out);
int standings_index_for_uuid(const standings_t *standings,
                             const char *uuid_text, team_index_t *out_index);
int standings_entry_for_uuid(const standings_t *standings,
                             const char *uuid_text, standing_entry_t *out);

/* Reuse a collection for the next calendar simulation, leaving its team
 * identities and configured awards intact. NULL is allowed. */
void standings_reset(standings_t *standings);

/* Increment one team's match result. No opponent relationship is inferred;
 * prefer standings_record_match() for a two-team result. Successful updates
 * preserve the configured win/draw/loss point identity (3/1/0 by default).
 * Overflow leaves state intact.
 * Invalid input/result: -EINVAL; invalid index: -ERANGE; overflow: -EOVERFLOW. */
int standings_record_result(standings_t *standings, team_index_t team_index,
                            standings_result_t result);

/* Apply the outcome to BOTH teams atomically. home_result is the home team's
 * outcome; the away result is inferred (win/loss inverted, draw/draw).
 * "Home" is an identifier for a fixture's first team, NOT a points bonus.
 * Both entries are unchanged on any error, including arithmetic overflow.
 * Rejects self matches and invalid result enums with -EINVAL. */
int standings_record_match(standings_t *standings,
                           team_index_t home, team_index_t away,
                           standings_result_t home_result);

/* Atomic across both participants, including goal and result counters.
 * Does not deduplicate fixtures or validate season scheduling. */
int standings_record_scored_match(standings_t *standings,
                                  team_index_t home, team_index_t away,
                                  uint32_t home_goals, uint32_t away_goals);
/* Copies goal statistics for scored matches; the boolean reports whether
 * any legacy result-only updates prevent complete goal accounting. */
int standings_goal_stats_at(const standings_t *standings,
                            team_index_t index, standings_goal_stats_t *out);

#ifdef __cplusplus
}
#endif
#endif /* LEADERBOARD_STANDINGS_H */
