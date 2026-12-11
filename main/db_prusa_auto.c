// SPDX-License-Identifier: MIT
#include "db_prusa_auto.h"

#include <math.h>
#include <string.h>

void db_prusa_auto_input(const dc_prusa_status_t *ps, db_zone_resolve_fn resolve,
                         db_auto_input_t *out)
{
    *out = (db_auto_input_t){
        .connected = false,
        .bed_c = 0.0f,
        .bed_target_c = 0.0f,
        .src_target_c = 0.0f,
        .src_target = PB_SRC_TARGET_NONE,
        .chamber_src_c = NAN,
    };
    if (!ps->online) return;

    out->connected = true;
    if (isfinite(ps->bed_temp)) out->bed_c = ps->bed_temp;
    out->bed_target_c = ps->bed_target;

    if (isfinite(ps->chamber_target)) {
        // The printer keeps a chamber target also with no print: a menu preheat
        // (Buddy M1700) or a filament load with preheat sets it, and only the end
        // of a print, Cooldown or M141 S0 clears it. The printer safety timer does
        // not clear it. Thus follow it only during a print, the same gate as the
        // filament material of dc_prusa. Else hold the heat at 0, and do not fall
        // back to the zone table or the bed preheat.
        out->src_target = PB_SRC_TARGET_PRINTER_CHAMBER;
        if (strcmp(ps->printer_state, "PRINTING") == 0 ||
            strcmp(ps->printer_state, "PAUSED") == 0) {
            // pb_policy_set_env_target() clamps it to 0..PB_HEATER_ABS_MAX_TARGET_C.
            out->src_target_c = ps->chamber_target;
            if (isfinite(ps->chamber_temp)) out->chamber_src_c = ps->chamber_temp;
        }
        return;
    }

    if (ps->material[0] && resolve) {
        uint8_t zone_target = 0;
        if (resolve(ps->material, &zone_target)) {
            out->src_target = PB_SRC_TARGET_FILAMENT_ZONE;
            out->src_target_c = (float)zone_target;
        }
    }
}

static void copy_state(char dst[DB_PRINTER_LOG_LEN], const char *src)
{
    size_t n = 0;
    while (n < DB_PRINTER_LOG_LEN - 1 && src[n] != '\0') {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

bool db_printer_log_step(db_printer_log_t *l, const char *state, uint32_t now_ms,
                         char prev[DB_PRINTER_LOG_LEN])
{
    char now[DB_PRINTER_LOG_LEN];
    copy_state(now, state);
    if (strcmp(now, l->logged) == 0) {
        l->pending[0] = '\0';
        return false;
    }
    if (strcmp(now, l->pending) != 0) {
        copy_state(l->pending, now);
        l->pending_since_ms = now_ms;
        return false;
    }
    if ((uint32_t)(now_ms - l->pending_since_ms) < DB_PRINTER_LOG_HOLD_MS) return false;
    copy_state(prev, l->logged);
    copy_state(l->logged, now);
    l->pending[0] = '\0';
    return true;
}
