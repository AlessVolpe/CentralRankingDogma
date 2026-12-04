/*
 * LeaderboardSystem deterministic season evaluation (milestone 3.1.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "season_resolution.h"
#include "ranking.h"
#include "alloc_internal.h"
#include "research_profile_internal.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

struct season_resolution {
    size_t round_count;
    size_t fixture_count;
    size_t team_count;
    standings_t *standings;
    season_fixture_result_t *fixtures;
    season_rank_entry_t *ranks;
    team_uuid_t *ids;
    uint32_t *adjusted_totals; /* team-index order; NULL for legacy results */
    sporting_fantasy_total_basis_t fantasy_total_basis;
};

void season_resolution_destroy(season_resolution_t *r) {
    if (r == NULL) return;
    standings_destroy(r->standings);
    free(r->fixtures);
    free(r->ranks);
    free(r->ids);
    free(r->adjusted_totals);
    free(r);
}

/* Completed keys are immutable and indexed by UUID-sorted team index. A fixed-length
 * lexicographic vector avoids arithmetic packing and comparator cycles.
 * Unused slots are zero; goals against is negated in int64_t. */
typedef struct scalar_order_key {
    int64_t values[6];
} scalar_order_key_t;

static int scalar_key_compare(const void *lhs, const void *rhs, void *unused) {
    (void)unused;
    const scalar_order_key_t *a = lhs, *b = rhs;
    for (size_t i = 0U; i < 6U; ++i) {
        if (a->values[i] != b->values[i])
            return a->values[i] > b->values[i] ? -1 : 1;
    }
    return 0;
}

static uint32_t ranking_fantasy_total(const season_resolution_t *r,
                                      const season_rank_entry_t *entry) {
    return r->fantasy_total_basis == SPORTING_FANTASY_TOTAL_HOME_ADJUSTED ?
           r->adjusted_totals[entry->team_index] : entry->fantasy_total_tenths;
}

static int scalar_key_fill(const season_resolution_t *r,
                             const season_rank_entry_t *entry,
                             const sporting_policy_t *policy,
                             size_t begin, size_t end,
                             scalar_order_key_t *key) {
    for (size_t i = begin; i < end; ++i) {
        switch (policy->criteria[i]) {
            case SPORTING_CHAMPIONSHIP_POINTS:
                key->values[i] = entry->standings.championship_points;
                break;
            case SPORTING_FANTASY_TOTAL:
                key->values[i] = ranking_fantasy_total(r, entry);
                break;
            case SPORTING_GOAL_DIFFERENCE:
                key->values[i] = entry->goal_difference;
                break;
            case SPORTING_GOALS_FOR:
                key->values[i] = entry->goal_stats.goals_for;
                break;
            case SPORTING_GOALS_AGAINST:
                key->values[i] = -(int64_t)entry->goal_stats.goals_against;
                break;
            case SPORTING_HEAD_TO_HEAD:
                /* A separate stage fills this slot when active. */
                break;
            default:
                return -EINVAL; /* defensive: policy already validated */
        }
    }
    return 0;
}

static int legacy_sporting_cmp(const season_rank_entry_t *a,
                               const season_rank_entry_t *b) {
    if (a->standings.championship_points != b->standings.championship_points)
        return a->standings.championship_points > b->standings.championship_points ? -1 : 1;
    if (a->fantasy_total_tenths != b->fantasy_total_tenths)
        return a->fantasy_total_tenths > b->fantasy_total_tenths ? -1 : 1;
    if (a->goal_difference != b->goal_difference)
        return a->goal_difference > b->goal_difference ? -1 : 1;
    return 0;
}

static int sporting_cmp(const season_rank_entry_t *a,
                         const season_rank_entry_t *b,
                         const scalar_order_key_t *keys) {
    return keys == NULL ? legacy_sporting_cmp(a, b) :
           scalar_key_compare(&keys[a->team_index], &keys[b->team_index], NULL);
}

static int rank_cmp(const season_rank_entry_t *a, const season_rank_entry_t *b,
                    const scalar_order_key_t *keys) {
    const int cmp = sporting_cmp(a, b, keys);
    if (cmp != 0) return cmp;
    /* competition indices follow sorted binary UUIDs, not input ordering. */
    if (a->team_index < b->team_index) return -1;
    if (a->team_index > b->team_index) return 1;
    return 0;
}

/* In-place heapsort with a worst-case O(N log N) upper bound. A portable
 * C library need not guarantee an asymptotic bound for libc qsort(). */
static void swap_ranks(season_rank_entry_t *a, season_rank_entry_t *b) {
    season_rank_entry_t tmp = *a;
    *a = *b;
    *b = tmp;
}

/* Rank comparator is negative for the earlier sporting position. Build a
 * max-heap of the LATER positions so extraction produces the desired order. */
static void sift_down(season_rank_entry_t *r, size_t root, size_t end,
                      const scalar_order_key_t *keys) {
    while (root < end / 2U) {
        size_t child = root * 2U + 1U;
        size_t late = root;
        if (rank_cmp(&r[late], &r[child], keys) < 0) late = child;
        if (child + 1U < end && rank_cmp(&r[late], &r[child + 1U], keys) < 0)
            late = child + 1U;
        if (late == root) return;
        swap_ranks(&r[root], &r[late]);
        root = late;
    }
}

static void sort_ranks(season_rank_entry_t *r, size_t n,
                       const scalar_order_key_t *keys) {
    for (size_t i = n / 2U; i > 0U; --i) sift_down(r, i - 1U, n, keys);
    for (size_t end = n; end > 1U; --end) {
        swap_ranks(&r[0], &r[end - 1U]);
        sift_down(r, 0U, end - 1U, keys);
    }
}

/* Restore the UUID-indexed layout after prefix sorting. Each swap places
 * at least one entry in its final slot; no extra permutation storage. */
static void restore_team_order(season_rank_entry_t *ranks, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        while (ranks[i].team_index != i)
            swap_ranks(&ranks[i], &ranks[ranks[i].team_index]);
    }
}

/* Prefix equality defines the groups once, before the head-to-head slot
 * changes. Suffix values are still zero. The same preprocessing is used
 * by both final sorting backends. */
static int fill_head_to_head(season_resolution_t *r,
                             const sporting_policy_t *policy,
                             size_t slot, scalar_order_key_t *keys) {
    const size_t n = r->team_count;
    if (slot == 0U) {
        /* All resolved encounters are internal to the entire team set. */
        for (size_t i = 0U; i < n; ++i)
            keys[i].values[slot] = r->ranks[i].standings.championship_points;
        return 0;
    }
    uint32_t *groups = leaderboard_alloc_malloc(n * sizeof(*groups));
    if (groups == NULL) return -ENOMEM;
    sort_ranks(r->ranks, n, keys);
    uint32_t group = 0U;
    for (size_t i = 0U; i < n; ++i) {
        if (i != 0U && sporting_cmp(&r->ranks[i - 1U], &r->ranks[i], keys) != 0)
            ++group;
        groups[r->ranks[i].team_index] = group;
    }
    restore_team_order(r->ranks, n);
    /* If every prefix group is a singleton, no fixture is internal. */
    if ((size_t)group == n - 1U) {
        free(groups);
        return 0;
    }
    int status = 0;
    for (size_t i = 0U; i < r->fixture_count; ++i) {
        const season_fixture_result_t *m = &r->fixtures[i];
        const team_index_t h = m->fixture.home, a = m->fixture.away;
        if (groups[h] != groups[a]) continue;
        const uint32_t hg = m->result.home_goals, ag = m->result.away_goals;
        const championship_points_t *p = &policy->points;
        const uint32_t hp = hg > ag ? p->win : hg < ag ? p->loss : p->draw;
        const uint32_t ap = hg < ag ? p->win : hg > ag ? p->loss : p->draw;
        /* Nonnegative awards bound each subtotal by overall points.
         * Retain a defensive check independent of that invariant. */
        if (keys[h].values[slot] > (int64_t)UINT32_MAX - hp ||
            keys[a].values[slot] > (int64_t)UINT32_MAX - ap) {
            status = -EOVERFLOW;
            break;
        }
        keys[h].values[slot] += hp;
        keys[a].values[slot] += ap;
    }
    free(groups);
    return status;
}

static int create_policy_keys(season_resolution_t *r,
                              const sporting_policy_t *policy,
                              bool complete, scalar_order_key_t *keys) {
    size_t split = policy->criterion_count;
    for (size_t i = 0U; i < policy->criterion_count; ++i) {
        if (policy->criteria[i] == SPORTING_HEAD_TO_HEAD &&
            (policy->head_to_head_scope == SPORTING_H2H_RESOLVED_ROUNDS || complete)) {
            split = i;
            break;
        }
    }
    for (size_t i = 0U; i < r->team_count; ++i) {
        int status = scalar_key_fill(r, &r->ranks[i], policy, 0U, split, &keys[i]);
        if (status != 0) return status;
    }
    if (split == policy->criterion_count) return 0;
    int status = fill_head_to_head(r, policy, split, keys);
    if (status != 0) return status;
    for (size_t i = 0U; i < r->team_count; ++i) {
        status = scalar_key_fill(r, &r->ranks[i], policy, split + 1U,
                                 policy->criterion_count, &keys[i]);
        if (status != 0) return status;
    }
    return 0;
}

/* A domain-specific key; unlike the generic ranking's ID tiebreak, equality
 * here means a genuine sporting tie. Never pack into one signed integer. */
typedef struct sporting_order_key {
    uint32_t points;
    uint32_t fantasy_tenths;
    int64_t goal_difference;
} sporting_order_key_t;

static int sporting_key_compare(const void *lhs, const void *rhs, void *unused) {
    (void)unused;
    const sporting_order_key_t *a = lhs;
    const sporting_order_key_t *b = rhs;
    if (a->points != b->points) return a->points > b->points ? -1 : 1;
    if (a->fantasy_tenths != b->fantasy_tenths)
        return a->fantasy_tenths > b->fantasy_tenths ? -1 : 1;
    if (a->goal_difference != b->goal_difference)
        return a->goal_difference > b->goal_difference ? -1 : 1;
    return 0;
}

/* The original team index is UUID-sorted. Its fixed-width hexadecimal text
 * is consequently a portable ID-order tiebreak that exactly matches the
 * reference heapsort, without relying on host byte order or UUID padding. */
static int sort_ranks_avl(season_rank_entry_t *ranks, size_t n,
                          const scalar_order_key_t *keys) {
    ranking_t *tree = keys == NULL ?
        ranking_new_custom(sizeof(sporting_order_key_t), sporting_key_compare, NULL) :
        ranking_new_custom(sizeof(scalar_order_key_t), scalar_key_compare, NULL);
    if (tree == NULL) return -ENOMEM;
    int status = 0;
    for (size_t i = 0U; i < n; ++i) {
        const sporting_order_key_t key = {
            ranks[i].standings.championship_points,
            ranks[i].fantasy_total_tenths,
            ranks[i].goal_difference
        };
        char id[9];
        (void)snprintf(id, sizeof(id), "%08" PRIx32, (uint32_t)ranks[i].team_index);
        const void *selected_key = keys == NULL ? (const void *)&key :
                                   (const void *)&keys[ranks[i].team_index];
        status = ranking_upsert_key(tree, id, selected_key);
        if (status != 0) goto done;
    }
    season_rank_entry_t *sorted = leaderboard_alloc_malloc(n * sizeof(*sorted));
    if (sorted == NULL) { status = -ENOMEM; goto done; }
    for (size_t pos = 0U; pos < n; ++pos) {
        const char *id = NULL;
        status = ranking_at_key(tree, pos, &id, NULL);
        if (status != 0) break;
        const unsigned long index = strtoul(id, NULL, 16);
        if (index >= n) { status = -EINVAL; break; }
        sorted[pos] = ranks[index];
    }
    if (status == 0) memcpy(ranks, sorted, n * sizeof(*sorted));
    free(sorted);
done:
    ranking_destroy(tree);
    return status;
}

static int finalized_prefix(const competition_t *c, size_t n, size_t r,
                            season_resolution_scope_t scope, size_t *out) {
    if (scope == SEASON_RESOLVE_FULL_SEASON &&
        !competition_is_simulation_ready(c)) return -EAGAIN;
    if (scope != SEASON_RESOLVE_FULL_SEASON &&
        scope != SEASON_RESOLVE_FINALIZED_PREFIX) return -EINVAL;
    for (size_t round = 0U; round < r; ++round) {
        for (size_t team = 0U; team < n; ++team) {
            fantasy_score_t score;
            int status = competition_score_at(c, (team_index_t)team, round, &score);
            if (status != 0) return status;
            if (score.status != FANTASY_SCORE_FINAL) {
                if (scope == SEASON_RESOLVE_FULL_SEASON) return -EAGAIN;
                *out = round;
                return 0;
            }
        }
    }
    *out = r;
    return 0;
}

/* NULL policy is internal-only: preserve the legacy threshold validation,
 * result arithmetic and allocation path. Public explicit calls reject NULL. */
static int resolve(const competition_t *competition,
                   const calendar_t *selected_calendar,
                   const match_rules_t *rules,
                   const season_resolution_options_t *options,
                   const sporting_policy_t *policy,
                   season_resolution_t **out) {
    if (out == NULL) return -EINVAL;
    *out = NULL;
    if (competition == NULL ||
        (policy == NULL ? match_rules_validate(rules) :
                          match_rules_validate_configurable(rules)) != 0 ||
        options == NULL ||
        (options->scope != SEASON_RESOLVE_FULL_SEASON &&
         options->scope != SEASON_RESOLVE_FINALIZED_PREFIX) ||
        (options->ranking_backend != SEASON_RANKING_HEAPSORT &&
         options->ranking_backend != SEASON_RANKING_AVL)) return -EINVAL;
    if (policy != NULL && sporting_policy_validate(policy) != 0) return -EINVAL;
    const size_t n = competition_team_count(competition);
    const size_t r = competition_round_count(competition);
    if (n == 0U || n > UINT32_MAX || (n & 1U) != 0U ||
        n > SIZE_MAX / sizeof(team_uuid_t) ||
        n > SIZE_MAX / sizeof(season_rank_entry_t) ||
        (policy != NULL && (n > SIZE_MAX / sizeof(uint32_t) ||
                            n > SIZE_MAX / sizeof(scalar_order_key_t)))) return -EOVERFLOW;
    /* The final (possibly partial) N-1-round scheduling cycle starts here. */
    const size_t final_cycle_start = ((r - 1U) / (n - 1U)) * (n - 1U);
    if (selected_calendar != NULL) {
        int status = calendar_validate(competition, selected_calendar);
        if (status != 0) return status;
    }
    size_t rounds = 0U;
    int status = finalized_prefix(competition, n, r, options->scope, &rounds);
    if (status != 0) return status;
    const size_t fixtures_per_round = n / 2U;
    if (rounds > SIZE_MAX / fixtures_per_round) return -EOVERFLOW;
    const size_t count = rounds * fixtures_per_round;
    if (count > SIZE_MAX / sizeof(season_fixture_result_t)) return -EOVERFLOW;
    season_resolution_t *result = leaderboard_alloc_calloc(1U, sizeof(*result));
    if (result == NULL) return -ENOMEM;
    scalar_order_key_t *keys = NULL;
    result->team_count = n;
    result->round_count = rounds;
    result->fixture_count = count;
    result->ids = leaderboard_alloc_calloc(n, sizeof(*result->ids));
    result->ranks = leaderboard_alloc_calloc(n, sizeof(*result->ranks));
    if (count != 0U)
        result->fixtures = leaderboard_alloc_calloc(count, sizeof(*result->fixtures));
    if (result->ids == NULL || result->ranks == NULL ||
        (count != 0U && result->fixtures == NULL)) {
        status = -ENOMEM;
        goto fail;
    }
    if (policy != NULL) {
        result->adjusted_totals = leaderboard_alloc_calloc(n, sizeof(*result->adjusted_totals));
        if (result->adjusted_totals == NULL) { status = -ENOMEM; goto fail; }
        result->fantasy_total_basis = policy->fantasy_total_basis;
    }
    status = policy == NULL ? standings_create(competition, &result->standings) :
        standings_create_with_points(competition, &policy->points, &result->standings);
    if (status != 0) goto fail;

    for (size_t ti = 0U; ti < n; ++ti) {
        const char *name = NULL;
        uint32_t total = 0U;
        bool complete = false;
        status = competition_team_at(competition, (team_index_t)ti,
                                     &result->ids[ti], &name, &total, &complete);
        if (status != 0) goto fail;
        result->ranks[ti].team_index = (team_index_t)ti;
    }
    for (size_t ri = 0U; ri < rounds; ++ri) {
        uint32_t day = 0U;
        status = competition_round_matchday(competition, ri, &day);
        if (status != 0) goto fail;
        /* Intrinsic scores are accumulated once per round irrespective of
         * opponents. Only explicit policy results also accumulate bonuses. */
        for (size_t ti = 0U; ti < n; ++ti) {
            fantasy_score_t score;
            status = competition_score_at(competition, (team_index_t)ti, ri, &score);
            if (status != 0) goto fail;
            if (score.status != FANTASY_SCORE_FINAL) { status = -EINVAL; goto fail; }
            uint32_t *total = &result->ranks[ti].fantasy_total_tenths;
            if (score.points_tenths > UINT32_MAX - *total) {
                status = -EOVERFLOW;
                goto fail;
            }
            *total += score.points_tenths;
        }
        for (size_t fi = 0U; fi < fixtures_per_round; ++fi) {
            fixture_t f;
            status = selected_calendar == NULL ?
                competition_fixture_at(competition, ri, fi, &f) :
                calendar_fixture_at(selected_calendar, ri, fi, &f);
            if (status != 0) goto fail;
            if (f.home >= n || f.away >= n || f.home == f.away) {
                status = -EINVAL;
                goto fail;
            }
            fantasy_score_t home, away;
            status = competition_score_at(competition, f.home, ri, &home);
            if (status != 0) goto fail;
            status = competition_score_at(competition, f.away, ri, &away);
            if (status != 0) goto fail;
            if (home.status != FANTASY_SCORE_FINAL ||
                away.status != FANTASY_SCORE_FINAL) { status = -EINVAL; goto fail; }
            season_fixture_result_t *record =
                &result->fixtures[ri * fixtures_per_round + fi];
            match_rules_t round_rules = *rules;
            if (round_rules.home_advantage_exclude_final_cycle &&
                ri >= final_cycle_start)
                round_rules.home_advantage_enabled = false;
            status = policy == NULL ?
                match_resolve_scores(&round_rules, home.points_tenths,
                                     away.points_tenths, &record->result) :
                match_resolve_scores_configurable(&round_rules, home.points_tenths,
                                                  away.points_tenths, &record->result);
            if (status != 0) goto fail;
            if (policy != NULL) {
                uint32_t effective_home;
                status = match_effective_home_score(&round_rules, home.points_tenths,
                                                    &effective_home);
                if (status != 0) goto fail;
                uint32_t *h = &result->adjusted_totals[f.home];
                uint32_t *a = &result->adjusted_totals[f.away];
                if (effective_home > UINT32_MAX - *h ||
                    away.points_tenths > UINT32_MAX - *a) {
                    status = -EOVERFLOW;
                    goto fail;
                }
                *h += effective_home;
                *a += away.points_tenths;
            }
            status = standings_record_scored_match(result->standings,
                      f.home, f.away, record->result.home_goals,
                      record->result.away_goals);
            if (status != 0) goto fail;
            record->fixture = f;
            record->round_index = ri;
            record->fixture_index = fi;
            record->serie_a_matchday = day;
        }
    }
    for (size_t ti = 0U; ti < n; ++ti) {
        season_rank_entry_t *entry = &result->ranks[ti];
        status = standings_entry_at(result->standings, (team_index_t)ti,
                                    &entry->standings);
        if (status != 0) goto fail;
        status = standings_goal_stats_at(result->standings, (team_index_t)ti,
                                         &entry->goal_stats);
        if (status != 0) goto fail;
        if (!entry->goal_stats.complete) { status = -EINVAL; goto fail; }
        entry->goal_difference = (int64_t)entry->goal_stats.goals_for -
                                 (int64_t)entry->goal_stats.goals_against;
    }
    LB_PROFILE_BEGIN(LEADERBOARD_PROFILE_RANKING);
    if (policy != NULL) {
        keys = leaderboard_alloc_calloc(n, sizeof(*keys));
        if (keys == NULL) { status = -ENOMEM; goto ranking_done; }
        status = create_policy_keys(result, policy, rounds == r, keys);
        if (status != 0) goto ranking_done;
    }
    if (options->ranking_backend == SEASON_RANKING_AVL) {
        status = sort_ranks_avl(result->ranks, n, keys);
        if (status != 0) goto ranking_done;
    } else {
        sort_ranks(result->ranks, n, keys);
    }
    for (size_t i = 0U; i < n; ++i) {
        if (i > 0U && sporting_cmp(&result->ranks[i-1U], &result->ranks[i], keys) == 0)
            result->ranks[i].sporting_rank = result->ranks[i-1U].sporting_rank;
        else result->ranks[i].sporting_rank = (uint32_t)(i + 1U);
    }
ranking_done:
    LB_PROFILE_END(LEADERBOARD_PROFILE_RANKING);
    if (status != 0) goto fail;
    free(keys);
    *out = result;
    return 0;
fail:
    free(keys);
    season_resolution_destroy(result);
    return status;
}

int season_resolve_with_options(const competition_t *competition,
                                const calendar_t *selected_calendar,
                                const match_rules_t *rules,
                                const season_resolution_options_t *options,
                                season_resolution_t **out) {
    return resolve(competition, selected_calendar, rules, options, NULL, out);
}

int season_resolve_with_policy(const competition_t *competition,
                               const calendar_t *selected_calendar,
                               const match_rules_t *rules,
                               const season_resolution_options_t *options,
                               const sporting_policy_t *policy,
                               season_resolution_t **out) {
    if (out == NULL) return -EINVAL;
    *out = NULL;
    if (policy == NULL) return -EINVAL;
    return resolve(competition, selected_calendar, rules, options, policy, out);
}

int season_resolve(const competition_t *competition,
                   const calendar_t *selected_calendar,
                   const match_rules_t *rules,
                   season_resolution_scope_t scope,
                   season_resolution_t **out) {
    const season_resolution_options_t options = {
        scope, SEASON_RANKING_HEAPSORT
    };
    return season_resolve_with_options(competition, selected_calendar,
                                       rules, &options, out);
}

size_t season_resolution_round_count(const season_resolution_t *r) {
    return r == NULL ? 0U : r->round_count;
}
size_t season_resolution_fixture_count(const season_resolution_t *r) {
    return r == NULL ? 0U : r->fixture_count;
}
size_t season_resolution_team_count(const season_resolution_t *r) {
    return r == NULL ? 0U : r->team_count;
}
int season_resolution_fixture_at(const season_resolution_t *r, size_t index,
                                 season_fixture_result_t *out) {
    if (r == NULL || out == NULL) return -EINVAL;
    if (index >= r->fixture_count) return -ERANGE;
    *out = r->fixtures[index];
    return 0;
}
int season_resolution_rank_at(const season_resolution_t *r, size_t position,
                              season_rank_entry_t *out) {
    if (r == NULL || out == NULL) return -EINVAL;
    if (position >= r->team_count) return -ERANGE;
    *out = r->ranks[position];
    return 0;
}
int season_resolution_fantasy_totals_at(const season_resolution_t *r,
                                       size_t position,
                                       season_fantasy_totals_t *out) {
    if (r == NULL || out == NULL) return -EINVAL;
    if (position >= r->team_count) return -ERANGE;
    if (r->adjusted_totals == NULL) return -ENOTSUP;
    const season_rank_entry_t *entry = &r->ranks[position];
    const season_fantasy_totals_t totals = {
        entry->fantasy_total_tenths,
        r->adjusted_totals[entry->team_index],
        ranking_fantasy_total(r, entry)
    };
    *out = totals;
    return 0;
}
int season_resolution_team_uuid_at(const season_resolution_t *r,
                                   team_index_t index, team_uuid_t *out) {
    if (r == NULL || out == NULL) return -EINVAL;
    if (index >= r->team_count) return -ERANGE;
    *out = r->ids[index];
    return 0;
}
