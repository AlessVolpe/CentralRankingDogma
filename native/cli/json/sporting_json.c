/*
 * Central Ranking Dogma private JSON sporting adapter (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "sporting_json.h"

static int put(json_value_t *o, const char *key, json_value_t *value) {
    if(!value) return -1;
    if(json_put(o,key,value)) {json_free(value);return -1;}
    return 0;
}
static int str(json_value_t *o,const char *key,const char *s) {return put(o,key,json_text(s));}
static int num(json_value_t *o,const char *key,uint64_t n) {return put(o,key,json_number(n));}
static int signed_num(json_value_t *o,const char *key,int64_t n) {return put(o,key,json_signed(n));}
/* Return a fully owned JSON object for a native sorted ranking entry. */
json_value_t *sporting_rank_json(const season_resolution_t *r, size_t position, bool wire_v2) {
    season_rank_entry_t e;
    if(season_resolution_rank_at(r,position,&e))return NULL;
    team_uuid_t id;
    if(season_resolution_team_uuid_at(r,e.team_index,&id))return NULL;
    char uuid[TEAM_UUID_TEXT_SIZE];
    if(team_uuid_format(&id,uuid))return NULL;
    json_value_t *o=json_new(JSON_OBJECT);
    if(!o)return NULL;
    season_fantasy_totals_t totals={0};
    if(wire_v2 && season_resolution_fantasy_totals_at(r,position,&totals)) {json_free(o);return NULL;}
    uint64_t played=(uint64_t)e.standings.wins+e.standings.draws+e.standings.losses;
    if(str(o,"team_uuid",uuid)||num(o,"sporting_rank",e.sporting_rank)||
       num(o,"championship_points",e.standings.championship_points)||
       num(o,"fantasy_total_tenths",wire_v2?totals.ranking_fantasy_total_tenths:e.fantasy_total_tenths)||
       signed_num(o,"goal_difference",e.goal_difference)||num(o,"played",played)||
       num(o,"wins",e.standings.wins)||num(o,"draws",e.standings.draws)||
       num(o,"losses",e.standings.losses)||num(o,"goals_for",e.goal_stats.goals_for)||
       num(o,"goals_against",e.goal_stats.goals_against)) {json_free(o);return NULL;}
    if(wire_v2 && (num(o,"intrinsic_fantasy_total_tenths",totals.intrinsic_fantasy_total_tenths) ||
       num(o,"home_adjusted_fantasy_total_tenths",totals.home_adjusted_fantasy_total_tenths))) {json_free(o);return NULL;}
    return o;
}
