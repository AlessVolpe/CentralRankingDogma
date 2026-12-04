/*
 * Central Ranking Dogma private JSON sporting adapter (3.2.0).
 * Copyright (C) 2026 Alessandro Volpe
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef CRD_SPORTING_JSON_H
#define CRD_SPORTING_JSON_H
#include "json_value.h"
#include "season_resolution.h"

/* Shared by resolve and simulate baseline; owns the returned JSON tree. */
json_value_t *sporting_rank_json(const season_resolution_t *r, size_t position, bool wire_v2);
#endif
