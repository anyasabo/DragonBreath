// SPDX-License-Identifier: MIT
// pb_api_v3_printer — the "printer" object of the v3 state. See the header.
//
// "printing" and "paused" use the same rules as the AUTO inputs of each source
// (main/app_main.c, main/db_prusa_auto.c): the page shows a print exactly when
// AUTO sees one.
#include "pb_api_v3_printer.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

pb_v3_printer_source_t pb_v3_printer_source_of(dc_ctl_source_t source)
{
    switch (source) {
    case DC_SRC_KLIPPER:      return PB_V3_PRINTER_SOURCE_KLIPPER;
    case DC_SRC_BAMBU:        return PB_V3_PRINTER_SOURCE_BAMBU;
    case DC_SRC_HA:           return PB_V3_PRINTER_SOURCE_HOME_ASSISTANT;
    case DC_SRC_KLIPPER_MQTT: return PB_V3_PRINTER_SOURCE_KLIPPER_MQTT;
    case DC_SRC_PRUSA:        return PB_V3_PRINTER_SOURCE_PRUSALINK;
    case DC_SRC_NONE:
    default:                  return PB_V3_PRINTER_SOURCE_NONE;
    }
}

// A printer that is not connected: no value is current.
static void reset(pb_v3_printer_t *out, dc_ctl_source_t source, pb_v3_printer_state_t state)
{
    *out = (pb_v3_printer_t){
        .state = state,
        .source = pb_v3_printer_source_of(source),
        .chamber_target_c = NAN,
        .chamber_c = NAN,
        .bed_target_c = NAN,
    };
}

static float finite_or_nan(float v) { return isfinite(v) ? v : NAN; }

// The values of printer.state of PrusaLink (Prusa-Firmware-Buddy). BUSY and
// ATTENTION can come during a print, so they give "unknown", not "idle".
static pb_v3_printer_state_t prusa_state(const char *s)
{
    if (!strcmp(s, "PRINTING")) return PB_V3_PRINTER_STATE_PRINTING;
    if (!strcmp(s, "PAUSED")) return PB_V3_PRINTER_STATE_PAUSED;
    static const char *const idle[] = { "IDLE", "READY", "FINISHED", "STOPPED", "ERROR" };
    for (size_t i = 0; i < sizeof idle / sizeof idle[0]; i++)
        if (!strcmp(s, idle[i])) return PB_V3_PRINTER_STATE_IDLE;
    return PB_V3_PRINTER_STATE_UNKNOWN;
}

void pb_v3_printer_from_prusa(const dc_prusa_status_t *ps, pb_v3_printer_t *out)
{
    if (ps->state == DC_PRUSA_DISABLED) {
        reset(out, DC_SRC_PRUSA, PB_V3_PRINTER_STATE_NOT_CONFIGURED);
        return;
    }
    // online is false also for a stale ONLINE status (dc_prusa.h).
    if (!ps->online) {
        reset(out, DC_SRC_PRUSA, PB_V3_PRINTER_STATE_OFFLINE);
        return;
    }
    reset(out, DC_SRC_PRUSA, prusa_state(ps->printer_state));
    out->source_connected = true;
    out->chamber_target_c = finite_or_nan(ps->chamber_target);
    out->chamber_c = finite_or_nan(ps->chamber_temp);
    out->bed_target_c = finite_or_nan(ps->bed_target);
    snprintf(out->material, sizeof out->material, "%s", ps->material);
}

void pb_v3_printer_from_moonraker(const dc_moonraker_status_t *st, pb_v3_printer_t *out)
{
    if (st->state == DC_MK_DISABLED) {
        reset(out, DC_SRC_KLIPPER, PB_V3_PRINTER_STATE_NOT_CONFIGURED);
        return;
    }
    if (st->state != DC_MK_SUBSCRIBED) {
        reset(out, DC_SRC_KLIPPER, PB_V3_PRINTER_STATE_OFFLINE);
        return;
    }
    pb_v3_printer_state_t state;
    if (st->printer == DC_PRINTER_PAUSED)
        state = PB_V3_PRINTER_STATE_PAUSED;
    else if (st->printing || st->printer == DC_PRINTER_PRINTING || st->printer == DC_PRINTER_PREPARING)
        state = PB_V3_PRINTER_STATE_PRINTING;
    else if (st->printer == DC_PRINTER_UNKNOWN)
        state = PB_V3_PRINTER_STATE_UNKNOWN;
    else
        state = PB_V3_PRINTER_STATE_IDLE;
    reset(out, DC_SRC_KLIPPER, state);
    out->source_connected = true;
    out->bed_target_c = finite_or_nan(st->bed_target);
    snprintf(out->material, sizeof out->material, "%s", st->material);
}

void pb_v3_printer_from_bambu(const dc_bambu_status_t *bs, pb_v3_printer_t *out)
{
    if (bs->state == DC_BAMBU_DISABLED) {
        reset(out, DC_SRC_BAMBU, PB_V3_PRINTER_STATE_NOT_CONFIGURED);
        return;
    }
    if (bs->state != DC_BAMBU_SUBSCRIBED) {
        reset(out, DC_SRC_BAMBU, PB_V3_PRINTER_STATE_OFFLINE);
        return;
    }
    // bs->printing is true for PREPARE, RUNNING and PAUSE (dc_bambu.h).
    pb_v3_printer_state_t state;
    if (bs->print_state == DC_BAMBU_PRINT_PAUSED)
        state = PB_V3_PRINTER_STATE_PAUSED;
    else if (bs->printing)
        state = PB_V3_PRINTER_STATE_PRINTING;
    else if (bs->print_state == DC_BAMBU_PRINT_UNKNOWN)
        state = PB_V3_PRINTER_STATE_UNKNOWN;
    else
        state = PB_V3_PRINTER_STATE_IDLE;
    reset(out, DC_SRC_BAMBU, state);
    out->source_connected = true;
    out->bed_target_c = finite_or_nan(bs->bed_target);
    // dc_bambu sets NaN for an old sample, and an age of UINT32_MAX if it has none.
    out->chamber_c = bs->chamber_temp_age_ms == UINT32_MAX ? NAN : finite_or_nan(bs->chamber_temp);
    snprintf(out->material, sizeof out->material, "%s", bs->filament);
}

void pb_v3_printer_from_link(dc_ctl_source_t source, bool configured, bool connected,
                             pb_v3_printer_t *out)
{
    pb_v3_printer_state_t state = !configured ? PB_V3_PRINTER_STATE_NOT_CONFIGURED
                                : !connected  ? PB_V3_PRINTER_STATE_OFFLINE
                                : PB_V3_PRINTER_STATE_UNKNOWN;
    reset(out, source, state);
    out->source_connected = configured && connected;
}

// ---- GET /api/v3/bambu/discovered -------------------------------------------------------

// Add a string field of a char array of size bytes. The string has at most size - 1 bytes
// (the maxLength of the schema), also if the array has no NUL.
#define FOUND_FIELD_FITS(f) (sizeof ((dc_bambu_found_t *)0)->f <= 64)
_Static_assert(FOUND_FIELD_FITS(host) && FOUND_FIELD_FITS(serial) && FOUND_FIELD_FITS(model)
               && FOUND_FIELD_FITS(name), "add_field() buffer");

static bool add_field(cJSON *o, const char *k, const char *v, size_t size)
{
    char b[64];
    snprintf(b, sizeof b, "%.*s", (int)(size - 1), v);
    return cJSON_AddStringToObject(o, k, b) != NULL;
}

cJSON *pb_v3_bambu_discovered_json(bool scanning, const dc_bambu_found_t *found, unsigned n)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o && cJSON_AddBoolToObject(o, "scanning", scanning);
    cJSON *arr = ok ? cJSON_AddArrayToObject(o, "printers") : NULL;
    ok = ok && arr;
    for (unsigned i = 0; ok && i < n && i < DC_BAMBU_DISCOVER_MAX; i++) {
        const dc_bambu_found_t *f = &found[i];
        cJSON *p = cJSON_CreateObject();
        if (!p || !cJSON_AddItemToArray(arr, p)) {
            cJSON_Delete(p);
            ok = false;
            break;
        }
        ok = add_field(p, "host", f->host, sizeof f->host)
             && add_field(p, "serial", f->serial, sizeof f->serial)
             && add_field(p, "model", f->model, sizeof f->model)
             && add_field(p, "name", f->name, sizeof f->name)
             && cJSON_AddNumberToObject(p, "age_s", f->age_s);
    }
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}
