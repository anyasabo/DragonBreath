// SPDX-License-Identifier: MIT
#pragma once
// Map one PrusaLink status (dc_prusa) to the AUTO inputs of pb_policy.
// Pure: no locks, no I/O, no logs. tests/db_prusa_auto_host_test.c tests it.

#include <stdbool.h>
#include <stdint.h>

#include "dc_prusa.h"
#include "pb_policy.h"

// The filament zone lookup (dc_bambu_zone_resolve() in the firmware).
typedef bool (*db_zone_resolve_fn)(const char *material, uint8_t *target_c);

// The arguments of pb_policy_set_env_target().
typedef struct {
    bool  connected;
    float bed_c;
    float bed_target_c;
    float src_target_c;          // °C; 0 = no heat from the source
    pb_src_target_t src_target;  // what sets src_target_c
    float chamber_src_c;         // printer chamber value for regulation; NAN = local NTC
} db_auto_input_t;

// - Offline or stale: not connected, no target, NAN chamber value.
// - The printer reports chamber_target (finite): during a print (PRINTING or
//   PAUSED), AUTO follows it (0 = idle) and regulates from chamber_temp if it is
//   finite. In other states the target is 0. The zone table is not read.
// - No chamber_target (NAN, stock printer firmware): the zone of ps->material,
//   with regulation from the local NTC, as before.
void db_prusa_auto_input(const dc_prusa_status_t *ps, db_zone_resolve_fn resolve,
                         db_auto_input_t *out);
