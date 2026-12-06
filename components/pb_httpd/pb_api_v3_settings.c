// SPDX-License-Identifier: MIT
#include "pb_api_v3_settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "pb_policy.h"   // pb_policy_follow_fit()

// ---- the document ----------------------------------------------------------------------

// The same rule as pb_api_v3_json.c: each failed add records a failure, and the
// builder then gives no document.
static cJSON *obj(bool *ok, cJSON *o, const char *k)
{
    cJSON *c = cJSON_AddObjectToObject(o, k);
    if (!c) *ok = false;
    return c;
}

static void str(bool *ok, cJSON *o, const char *k, const char *v)
{
    if (!v || !cJSON_AddStringToObject(o, k, v)) *ok = false;
}

static void num(bool *ok, cJSON *o, const char *k, double v)
{
    if (!cJSON_AddNumberToObject(o, k, v)) *ok = false;
}

static void boolean(bool *ok, cJSON *o, const char *k, bool v)
{
    if (!cJSON_AddBoolToObject(o, k, v)) *ok = false;
}

// A value with 1 decimal, as a raw literal (no float error in the text).
static void dec1(bool *ok, cJSON *o, const char *k, float v)
{
    char b[16];
    snprintf(b, sizeof b, "%.1f", (double)v);
    if (!cJSON_AddRawToObject(o, k, b)) *ok = false;
}

static void number_setting(bool *ok, cJSON *o, const char *k, float v, const pb_v3_range_t *r)
{
    cJSON *s = obj(ok, o, k);
    dec1(ok, s, "value", v);
    dec1(ok, s, "min", r->min);
    dec1(ok, s, "max", r->max);
    dec1(ok, s, "default", r->def);
}

static void bool_setting(bool *ok, cJSON *o, const char *k, bool v, bool def)
{
    cJSON *s = obj(ok, o, k);
    boolean(ok, s, "value", v);
    boolean(ok, s, "default", def);
}

static void enum_setting(bool *ok, cJSON *o, const char *k, const char *v, const char *def)
{
    cJSON *s = obj(ok, o, k);
    str(ok, s, "value", v);
    str(ok, s, "default", def);
}

cJSON *pb_v3_settings_json(const pb_v3_settings_t *c, const pb_v3_settings_limits_t *l)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    num(&ok, o, "api_version", 3);
    number_setting(&ok, o, "max_target_c", c->max_target_c, &l->max_target_c);
    number_setting(&ok, o, "comms_timeout_s", (float)c->comms_timeout_s, &l->comms_timeout_s);
    number_setting(&ok, o, "cool_release_c", c->cool_release_c, &l->cool_release_c);

    cJSON *fb = obj(&ok, o, "foldback_cut_c");
    if (c->foldback_cut_c > 0.0f)
        dec1(&ok, fb, "value", c->foldback_cut_c);
    else if (!cJSON_AddNullToObject(fb, "value"))
        ok = false;
    dec1(&ok, fb, "min", l->foldback_cut_c.min);
    dec1(&ok, fb, "max", l->foldback_cut_c.max);
    if (!cJSON_AddNullToObject(fb, "default")) ok = false;
    dec1(&ok, fb, "auto_c", l->foldback_auto_c);

    number_setting(&ok, o, "filter_temp_c", c->filter_temp_c, &l->filter_temp_c);
    bool_setting(&ok, o, "filter_auto", c->filter_auto, l->filter_auto_def);
    // The follow range ends at the whole degrees of the current maximum target: the same
    // ceiling as pb_v3_settings_patch(). Thus the page shows the limit that the device checks.
    const float ceiling = floorf(c->max_target_c);
    const pb_v3_range_t fmin = { l->follow_lowest_c, ceiling, l->follow_min_def };
    const pb_v3_range_t fmax = { l->follow_lowest_c, ceiling, l->follow_max_def };
    number_setting(&ok, o, "follow_min_c", c->follow_min_c, &fmin);
    number_setting(&ok, o, "follow_max_c", c->follow_max_c, &fmax);
    enum_setting(&ok, o, "follow_above", pb_v3_follow_above_str(c->follow_above),
                 pb_v3_follow_above_str(PB_V3_FOLLOW_ABOVE_DEF));
    enum_setting(&ok, o, "boot_mode", pb_v3_boot_mode_str(c->boot_mode),
                 pb_v3_boot_mode_str(PB_V3_BOOT_MODE_DEF));
    bool_setting(&ok, o, "leds_enabled", c->leds_enabled, PB_V3_LEDS_ENABLED_DEF);
    cJSON *swap = obj(&ok, o, "swap_thermistors");
    boolean(&ok, swap, "value", c->swap_thermistors);
    boolean(&ok, swap, "default", PB_V3_SWAP_DEF);
    boolean(&ok, swap, "active", l->swap_active);
    const pb_v3_range_t off = { -l->offset_max_c, l->offset_max_c, 0.0f };
    number_setting(&ok, o, "chamber_offset_c", c->chamber_offset_c, &off);
    number_setting(&ok, o, "ptc_offset_c", c->ptc_offset_c, &off);
    enum_setting(&ok, o, "heater_method", pb_v3_heater_method_str(c->heater_method),
                 pb_v3_heater_method_str(PB_V3_HEATER_METHOD_DEF));
    bool_setting(&ok, o, "read_auth", c->read_auth, PB_V3_READ_AUTH_DEF);
    cJSON *ui = obj(&ok, o, "ui");
    bool_setting(&ok, ui, "update_check", c->ui_update_check, PB_V3_UI_UPDATE_DEF);
    enum_setting(&ok, ui, "temperature_unit", pb_v3_temperature_unit_str(c->ui_temperature_unit),
                 pb_v3_temperature_unit_str(PB_V3_UI_UNIT_DEF));
    // The fixed hard cutoffs are not settings. The page shows them next to the limits that
    // a person can change.
    cJSON *cut = obj(&ok, o, "cutoffs");
    dec1(&ok, cut, "ptc_c", l->ptc_cutoff_c);
    dec1(&ok, cut, "chamber_c", l->chamber_cutoff_c);
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

// ---- the patch -------------------------------------------------------------------------

static bool fail(pb_v3_setting_error_t *err, const char *field,
                 pb_v3_setting_constraint_t constraint, float limit)
{
    snprintf(err->field, sizeof err->field, "%s", field);
    err->constraint = constraint;
    err->limit = limit;
    return false;
}

// A number in the range r. An integer if whole.
static bool get_number(const cJSON *v, const char *field, const pb_v3_range_t *r, bool whole,
                       float *out, pb_v3_setting_error_t *err)
{
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble))
        return fail(err, field, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    double d = v->valuedouble;
    if (whole && floor(d) != d) return fail(err, field, PB_V3_SETTING_CONSTRAINT_INTEGER, NAN);
    if (d < r->min) return fail(err, field, PB_V3_SETTING_CONSTRAINT_MINIMUM, r->min);
    if (d > r->max) return fail(err, field, PB_V3_SETTING_CONSTRAINT_MAXIMUM, r->max);
    *out = (float)d;
    return true;
}

static bool get_bool(const cJSON *v, const char *field, bool *out, pb_v3_setting_error_t *err)
{
    if (!cJSON_IsBool(v)) return fail(err, field, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    *out = cJSON_IsTrue(v);
    return true;
}

// A string of a generated enum: str_fn gives the name of each of count values.
static bool get_enum(const cJSON *v, const char *field, const char *(*str_fn)(unsigned),
                     unsigned count, unsigned *out, pb_v3_setting_error_t *err)
{
    if (cJSON_IsString(v)) {
        for (unsigned i = 0; i < count; i++) {
            if (strcmp(v->valuestring, str_fn(i)) == 0) {
                *out = i;
                return true;
            }
        }
    }
    return fail(err, field, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
}

static const char *follow_above_name(unsigned i) { return pb_v3_follow_above_str((pb_v3_follow_above_t)i); }
static const char *boot_mode_name(unsigned i) { return pb_v3_boot_mode_str((pb_v3_boot_mode_t)i); }
static const char *method_name(unsigned i) { return pb_v3_heater_method_str((pb_v3_heater_method_t)i); }
static const char *unit_name(unsigned i) { return pb_v3_temperature_unit_str((pb_v3_temperature_unit_t)i); }

static bool patch_ui(const cJSON *ui, pb_v3_settings_t *s, uint32_t *changed,
                     pb_v3_setting_error_t *err)
{
    if (!cJSON_IsObject(ui)) return fail(err, "ui", PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    const cJSON *f;
    cJSON_ArrayForEach(f, ui) {
        char field[32];
        snprintf(field, sizeof field, "ui.%.24s", f->string);
        if (!strcmp(f->string, "update_check")) {
            if (!get_bool(f, field, &s->ui_update_check, err)) return false;
            *changed |= PB_V3_SET_UI_UPDATE;
        } else if (!strcmp(f->string, "temperature_unit")) {
            unsigned u;
            if (!get_enum(f, field, unit_name, PB_V3_TEMPERATURE_UNIT__COUNT, &u, err)) return false;
            s->ui_temperature_unit = (pb_v3_temperature_unit_t)u;
            *changed |= PB_V3_SET_UI_UNIT;
        } else {
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_UNKNOWN_FIELD, NAN);
        }
    }
    return true;
}

bool pb_v3_settings_patch(const cJSON *body, const pb_v3_settings_t *cur,
                          const pb_v3_settings_limits_t *l, pb_v3_settings_t *out,
                          uint32_t *changed, pb_v3_setting_error_t *err)
{
    *out = *cur;
    *changed = 0;
    if (!cJSON_IsObject(body) || !body->child)
        return fail(err, "", PB_V3_SETTING_CONSTRAINT_TYPE, NAN);

    // The follow values: checked after the loop, against the new maximum.
    bool has_fmin = false, has_fmax = false;
    float fmin = 0.0f, fmax = 0.0f;
    const pb_v3_range_t follow_any = { 0.0f, 255.0f, 0.0f };
    const pb_v3_range_t off = { -l->offset_max_c, l->offset_max_c, 0.0f };
    float v;
    unsigned e;
    const cJSON *f;
    cJSON_ArrayForEach(f, body) {
        const char *k = f->string;
        if (!strcmp(k, "max_target_c")) {
            if (!get_number(f, k, &l->max_target_c, false, &out->max_target_c, err)) return false;
            *changed |= PB_V3_SET_MAX_TARGET;
        } else if (!strcmp(k, "comms_timeout_s")) {
            if (!get_number(f, k, &l->comms_timeout_s, true, &v, err)) return false;
            out->comms_timeout_s = (uint32_t)v;
            *changed |= PB_V3_SET_COMMS;
        } else if (!strcmp(k, "cool_release_c")) {
            if (!get_number(f, k, &l->cool_release_c, false, &out->cool_release_c, err)) return false;
            *changed |= PB_V3_SET_COOL_RELEASE;
        } else if (!strcmp(k, "foldback_cut_c")) {
            if (cJSON_IsNull(f)) {
                out->foldback_cut_c = 0.0f;   // auto
            } else if (!get_number(f, k, &l->foldback_cut_c, false, &out->foldback_cut_c, err)) {
                return false;
            }
            *changed |= PB_V3_SET_FOLDBACK;
        } else if (!strcmp(k, "filter_temp_c")) {
            if (!get_number(f, k, &l->filter_temp_c, false, &out->filter_temp_c, err)) return false;
            *changed |= PB_V3_SET_FILTER_TEMP;
        } else if (!strcmp(k, "filter_auto")) {
            if (!get_bool(f, k, &out->filter_auto, err)) return false;
            *changed |= PB_V3_SET_FILTER_AUTO;
        } else if (!strcmp(k, "follow_min_c")) {
            if (!get_number(f, k, &follow_any, true, &fmin, err)) return false;
            has_fmin = true;
        } else if (!strcmp(k, "follow_max_c")) {
            if (!get_number(f, k, &follow_any, true, &fmax, err)) return false;
            has_fmax = true;
        } else if (!strcmp(k, "follow_above")) {
            if (!get_enum(f, k, follow_above_name, PB_V3_FOLLOW_ABOVE__COUNT, &e, err)) return false;
            out->follow_above = (pb_v3_follow_above_t)e;
            *changed |= PB_V3_SET_FOLLOW;
        } else if (!strcmp(k, "boot_mode")) {
            if (!get_enum(f, k, boot_mode_name, PB_V3_BOOT_MODE__COUNT, &e, err)) return false;
            out->boot_mode = (pb_v3_boot_mode_t)e;
            *changed |= PB_V3_SET_BOOT_MODE;
        } else if (!strcmp(k, "leds_enabled")) {
            if (!get_bool(f, k, &out->leds_enabled, err)) return false;
            *changed |= PB_V3_SET_LEDS;
        } else if (!strcmp(k, "swap_thermistors")) {
            if (!get_bool(f, k, &out->swap_thermistors, err)) return false;
            *changed |= PB_V3_SET_SWAP;
        } else if (!strcmp(k, "chamber_offset_c")) {
            if (!get_number(f, k, &off, false, &out->chamber_offset_c, err)) return false;
            *changed |= PB_V3_SET_CHAMBER_OFF;
        } else if (!strcmp(k, "ptc_offset_c")) {
            if (!get_number(f, k, &off, false, &out->ptc_offset_c, err)) return false;
            *changed |= PB_V3_SET_PTC_OFF;
        } else if (!strcmp(k, "heater_method")) {
            if (!get_enum(f, k, method_name, PB_V3_HEATER_METHOD__COUNT, &e, err)) return false;
            out->heater_method = (pb_v3_heater_method_t)e;
            *changed |= PB_V3_SET_METHOD;
        } else if (!strcmp(k, "read_auth")) {
            if (!get_bool(f, k, &out->read_auth, err)) return false;
            *changed |= PB_V3_SET_READ_AUTH;
        } else if (!strcmp(k, "ui")) {
            if (!patch_ui(f, out, changed, err)) return false;
        } else {
            char field[32];
            snprintf(field, sizeof field, "%.31s", k);
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_UNKNOWN_FIELD, NAN);
        }
    }

    // The follow range, as v2 (pb_httpd_follow.h): the stored range fitted under
    // the new maximum, then the given values, each in lowest..maximum, min <= max.
    uint8_t mn = cur->follow_min_c, mx = cur->follow_max_c;
    pb_policy_follow_fit(&mn, &mx, out->max_target_c);
    const float ceiling = floorf(out->max_target_c);
    if (has_fmin) {
        if (fmin < l->follow_lowest_c)
            return fail(err, "follow_min_c", PB_V3_SETTING_CONSTRAINT_MINIMUM, l->follow_lowest_c);
        if (fmin > ceiling)
            return fail(err, "follow_min_c", PB_V3_SETTING_CONSTRAINT_MAXIMUM, ceiling);
        mn = (uint8_t)fmin;
    }
    if (has_fmax) {
        if (fmax < l->follow_lowest_c)
            return fail(err, "follow_max_c", PB_V3_SETTING_CONSTRAINT_MINIMUM, l->follow_lowest_c);
        if (fmax > ceiling)
            return fail(err, "follow_max_c", PB_V3_SETTING_CONSTRAINT_MAXIMUM, ceiling);
        mx = (uint8_t)fmax;
    }
    if (mn > mx)
        return fail(err, has_fmin ? "follow_min_c" : "follow_max_c",
                    PB_V3_SETTING_CONSTRAINT_FOLLOW_ORDER, has_fmin ? mx : mn);
    if (mn != cur->follow_min_c || mx != cur->follow_max_c || has_fmin || has_fmax)
        *changed |= PB_V3_SET_FOLLOW;
    out->follow_min_c = mn;
    out->follow_max_c = mx;
    return true;
}

cJSON *pb_v3_setting_error_json(const pb_v3_setting_error_t *err)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    str(&ok, o, "error", pb_v3_error_code_str(PB_V3_ERROR_CODE_INVALID_SETTING));
    str(&ok, o, "field", err->field);
    str(&ok, o, "constraint", pb_v3_setting_constraint_str(err->constraint));
    if (isfinite(err->limit))
        dec1(&ok, o, "limit", err->limit);
    else if (!cJSON_AddNullToObject(o, "limit"))
        ok = false;
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

// ---- zones -----------------------------------------------------------------------------

cJSON *pb_v3_session_json(bool token_set, bool token_required, bool signed_in)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    num(&ok, o, "api_version", 3);
    boolean(&ok, o, "token_set", token_set);
    boolean(&ok, o, "token_required", token_required);
    boolean(&ok, o, "signed_in", signed_in);
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

cJSON *pb_v3_zones_json(const pb_v3_zone_t *zones, unsigned n, unsigned max_c,
                        unsigned custom_max)
{
    cJSON *o = cJSON_CreateObject();
    bool ok = o != NULL;
    num(&ok, o, "api_version", 3);
    num(&ok, o, "max_c", max_c);
    num(&ok, o, "custom_max", custom_max);
    cJSON *arr = cJSON_AddArrayToObject(o, "zones");
    if (!arr) ok = false;
    for (unsigned i = 0; ok && i < n; i++) {
        cJSON *z = cJSON_CreateObject();
        if (!z || !cJSON_AddItemToArray(arr, z)) {
            cJSON_Delete(z);
            ok = false;
            break;
        }
        str(&ok, z, "name", zones[i].name);
        num(&ok, z, "target_c", zones[i].target_c);
        num(&ok, z, "default_c", zones[i].default_c);
        boolean(&ok, z, "custom", zones[i].custom);
    }
    if (ok) return o;
    cJSON_Delete(o);
    return NULL;
}

static int find_zone(const pb_v3_zone_t *zones, unsigned n, const char *name)
{
    for (unsigned i = 0; i < n; i++)
        if (strcasecmp(zones[i].name, name) == 0) return (int)i;
    return -1;
}

static bool zone_name(const cJSON *v, const char *field, char *out, pb_v3_setting_error_t *err)
{
    if (!cJSON_IsString(v) || !v->valuestring[0])
        return fail(err, field, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    if (strlen(v->valuestring) > PB_V3_ZONE_NAME_MAX)
        return fail(err, field, PB_V3_SETTING_CONSTRAINT_TOO_LONG, PB_V3_ZONE_NAME_MAX);
    snprintf(out, PB_V3_ZONE_NAME_MAX + 1, "%s", v->valuestring);
    return true;
}

bool pb_v3_zones_put_parse(const cJSON *body, const pb_v3_zone_t *zones, unsigned n,
                           unsigned max_c, unsigned custom_max, pb_v3_zones_put_t *out,
                           pb_v3_setting_error_t *err)
{
    memset(out, 0, sizeof *out);
    if (!cJSON_IsObject(body) || !body->child)
        return fail(err, "", PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    char field[32];
    const cJSON *f;
    cJSON_ArrayForEach(f, body) {
        if (strcmp(f->string, "zones") && strcmp(f->string, "remove")) {
            snprintf(field, sizeof field, "%.31s", f->string);
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_UNKNOWN_FIELD, NAN);
        }
        if (!cJSON_IsArray(f)) return fail(err, f->string, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
    }

    unsigned customs = 0;
    for (unsigned i = 0; i < n; i++) customs += zones[i].custom;

    const cJSON *rm = cJSON_GetObjectItemCaseSensitive(body, "remove");
    const cJSON *e;
    unsigned i = 0;
    cJSON_ArrayForEach(e, rm) {
        snprintf(field, sizeof field, "remove[%u]", i++);
        if (out->n_remove == PB_V3_ZONES_MAX)
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_TOO_MANY, PB_V3_ZONES_MAX);
        char *name = out->remove[out->n_remove];
        if (!zone_name(e, field, name, err)) return false;
        int at = find_zone(zones, n, name);
        if (at < 0 || !zones[at].custom)
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_NOT_CUSTOM, NAN);
        out->n_remove++;
        customs--;
    }

    const cJSON *set = cJSON_GetObjectItemCaseSensitive(body, "zones");
    i = 0;
    cJSON_ArrayForEach(e, set) {
        unsigned at_entry = i++;
        if (out->n_set == PB_V3_ZONES_MAX) {
            snprintf(field, sizeof field, "zones[%u]", at_entry);
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_TOO_MANY, PB_V3_ZONES_MAX);
        }
        if (!cJSON_IsObject(e)) {
            snprintf(field, sizeof field, "zones[%u]", at_entry);
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_TYPE, NAN);
        }
        const cJSON *k;
        cJSON_ArrayForEach(k, e) {
            if (strcmp(k->string, "name") && strcmp(k->string, "target_c")) {
                snprintf(field, sizeof field, "zones[%u].%.12s", at_entry, k->string);
                return fail(err, field, PB_V3_SETTING_CONSTRAINT_UNKNOWN_FIELD, NAN);
            }
        }
        pb_v3_zone_t *z = &out->set[out->n_set];
        snprintf(field, sizeof field, "zones[%u].name", at_entry);
        if (!zone_name(cJSON_GetObjectItemCaseSensitive(e, "name"), field, z->name, err))
            return false;
        snprintf(field, sizeof field, "zones[%u].target_c", at_entry);
        const pb_v3_range_t r = { 0.0f, (float)max_c, 0.0f };
        float t;
        if (!get_number(cJSON_GetObjectItemCaseSensitive(e, "target_c"), field, &r, true, &t, err))
            return false;
        z->target_c = (uint8_t)t;
        // A new name adds a custom zone. A name of this body counts once.
        bool removed = false;
        for (unsigned j = 0; j < out->n_remove; j++)
            removed |= strcasecmp(out->remove[j], z->name) == 0;
        bool known = find_zone(zones, n, z->name) >= 0 && !removed;
        bool repeated = find_zone(out->set, out->n_set, z->name) >= 0;
        if (!known && !repeated && ++customs > custom_max) {
            snprintf(field, sizeof field, "zones[%u].name", at_entry);
            return fail(err, field, PB_V3_SETTING_CONSTRAINT_TOO_MANY, (float)custom_max);
        }
        out->n_set++;
    }
    return true;
}

bool pb_v3_first_heat_parse(const cJSON *body, pb_v3_first_heat_action_t *out)
{
    const cJSON *a = cJSON_IsObject(body) ? cJSON_GetObjectItemCaseSensitive(body, "action") : NULL;
    if (!cJSON_IsString(a) || cJSON_GetArraySize(body) != 1) return false;
    for (unsigned i = 0; i < PB_V3_FIRST_HEAT_ACTION__COUNT; i++) {
        if (!strcmp(a->valuestring, pb_v3_first_heat_action_str((pb_v3_first_heat_action_t)i))) {
            *out = (pb_v3_first_heat_action_t)i;
            return true;
        }
    }
    return false;
}
