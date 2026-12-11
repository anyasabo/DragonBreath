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

// The printer state for the event log. A state goes in the log only after it holds for
// DB_PRINTER_LOG_HOLD_MS: an unreliable link (the status is stale after 15 s) or a short
// state then does not fill the 64 lines of the log. Only the control task uses it.
#define DB_PRINTER_LOG_HOLD_MS 30000u
#define DB_PRINTER_LOG_LEN     16

typedef struct {
    char logged[DB_PRINTER_LOG_LEN];    // the state of the last line ("": none yet)
    char pending[DB_PRINTER_LOG_LEN];   // a new state that waits for the hold time
    uint32_t pending_since_ms;
} db_printer_log_t;

// Feed the current state ("IDLE", "PRINTING", or the PrusaLink state "offline").
// True if a line is due: prev gets the state before ("" for the first line), and
// l->logged the new state.
bool db_printer_log_step(db_printer_log_t *l, const char *state, uint32_t now_ms,
                         char prev[DB_PRINTER_LOG_LEN]);
