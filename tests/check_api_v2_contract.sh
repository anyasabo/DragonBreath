#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
httpd="$root/components/pb_httpd/pb_httpd.c"
adapter="$root/components/db_portal/db_portal.c"
core_portal="$root/managed_components/dc_portal/dc_portal.c"
# The dashboard/control UI is supplied by the pinned dragon-core dc_ui component.
portal="${DC_UI_HTML:-}"
if [ -z "$portal" ]; then
    for candidate in \
        "$root/managed_components/dc_ui/www/app.html" \
        "$root/../dragon-core/components/dc_ui/www/app.html"
    do
        if [ -f "$candidate" ]; then portal="$candidate"; break; fi
    done
fi
if [ ! -f "$portal" ]; then
    echo "dc_ui SPA not found; run the ESP-IDF dependency build first" >&2
    exit 1
fi

for route in info state command heartbeat events health; do
    grep -q "\"/api/v2/$route\"" "$httpd" || {
        echo "missing API v2 route: $route" >&2
        exit 1
    }
done

for field in '"schema"' '"product"' '"display_name"'; do
    grep -q "$field" "$httpd" || {
        echo "api v2 info is missing shared-SPA descriptor field: $field" >&2
        exit 1
    }
done

# These product-surface capabilities drive dc_ui's runtime page gating. Keep the
# producer side explicit so the shared SPA path is exercised by DragonBreath.
for capability in power_on auto drying timed_power_on auto_follow_range; do
    grep -q "cJSON_CreateString(\"$capability\")" "$httpd" || {
        echo "api v2 info is missing shared-SPA capability: $capability" >&2
        exit 1
    }
done

# Boot diagnostics in the public state, and the open Prometheus route.
grep -q '"reset_reason"' "$httpd" || {
    echo "state document is missing reset_reason" >&2
    exit 1
}
grep -q '\.uri = "/metrics",.*HTTP_GET' "$httpd" || {
    echo "missing Prometheus route: GET /metrics" >&2
    exit 1
}
# /metrics has no auth check of its own. It is open like /api/v2/state, and the
# read gate of the setting read_auth (route_handler in pb_httpd.c) is its only
# gate. Prometheus then sends the bearer token.
if grep -Eq 'pb_httpd_auth_ok|auth_reject|PB_AUTH_HEADER' "$root/components/pb_httpd/pb_httpd_metrics.c"; then
    echo "GET /metrics must not have its own auth check: read_auth is the one read gate" >&2
    exit 1
fi
grep -A1 'if (read_reject(req)) {' "$httpd" | grep -q 'err = route_finish(req, ESP_FAIL, start_us);' || {
    echo "route_handler must apply the read gate of read_auth (read_reject)" >&2
    exit 1
}

if grep -Eq '\.uri = "/(status|target|heartbeat|reset)"' "$httpd"; then
    echo "alpha API route was reintroduced" >&2
    exit 1
fi

# Dashboard/control ownership invariants (now in the shared dc_ui SPA, $portal):
grep -q "EventSource('/api/v2/events')" "$portal"    # SSE observer
grep -q "if(polling)" "$portal"                      # serialized poll fallback (no overlapping fetches)
grep -q "lease_id:id" "$portal"                      # heartbeat sends the exact device-issued lease
grep -q "takeLease(r.lease_id, r)" "$portal"         # lease (and its time) taken only from the command response
grep -q "indexOf('timed_power_on')" "$portal"        # timed Manual run only if the device advertises it
grep -q "indexOf('auto_follow_range')" "$portal"     # AUTO settings only if the device advertises them
grep -q "/settings?follow_min=" "$portal"             # the AUTO settings post the follow range
grep -q "l.owner!==actor" "$portal"                  # a stale/foreign lease is dropped
grep -q "s.target.maximum_c" "$portal"               # UI honors the runtime max-target ceiling
grep -q 'id="a-range"' "$portal"                     # Automatic: chamber-target control present
grep -q 'id="d-range"' "$portal"                     # Dry: target control present
grep -q 'id="a-action"' "$portal"                    # Automatic: primary action present
grep -q 'id="d-action"' "$portal"                    # Dry: primary action present
grep -q 'id="a-msg"' "$portal"                       # Automatic: command feedback line present
grep -q 'id="d-msg"' "$portal"                       # Dry: command feedback line present
grep -q 'if(ui.schema!=null && ui.schema!==1) return' "$portal" # unknown UI schema degrades safely
grep -q "command('auto', {target_c:fields.autoT.val" "$portal"         # auto sends the user's target+threshold
grep -q "command('drying_start', {target_c:fields.dryT.val" "$portal"  # dry sends the user's target+hours
grep -q "Rejected: '+" "$portal"                     # command rejection surfaced to the user
# The command replay cache is keyed by the actor id and the request id.
grep -q 'strcmp(e->actor_id, actor_id)' "$root/components/pb_httpd/pb_httpd_replay.c"
grep -q 'pb_replay_find(&s_replay, actor_id_buf, request_id)' "$httpd"

# Remembered mode parameters must stay in the authoritative snapshot and state
# document: the dashboard pre-fills from them and buttons re-arm from them.
grep -q "s.params" "$portal" || {
    echo "dashboard no longer reads the params snapshot" >&2
    exit 1
}
for field in manual_target_c auto_target_c auto_bed_threshold_c dry_target_c dry_hours; do
    grep -q "\"$field\"" "$httpd" || {
        echo "state document is missing params.$field" >&2
        exit 1
    }
    grep -q "pr.$field" "$portal" || {
        echo "dashboard no longer pre-fills from params.$field" >&2
        exit 1
    }
done
# The boot mode is readable in the state params and settable in /settings.
grep -q '"boot_mode", pb_policy_boot_mode_str' "$httpd" || {
    echo "state document is missing params.boot_mode" >&2
    exit 1
}
# The fork parses the /settings query in a pure header (host-tested).
grep -q 'httpd_query_key_value(q, "boot_mode"' "$root/components/pb_httpd/pb_httpd_input.h" || {
    echo "POST /settings no longer accepts boot_mode" >&2
    exit 1
}
grep -q 's->params.manual_target_c' "$httpd" || {
    echo "state document no longer uses the lock-consistent params snapshot" >&2
    exit 1
}
grep -q 'expected->valuedouble < UINT32_MAX' "$httpd"

# Bambu chamber-control diagnostics: the public state must expose the printer
# chamber sample and its age so hardware validation can distinguish live external
# regulation from local-NTC fallback without altering heater behavior.
for field in printer_chamber_temperature_c printer_chamber_age_ms; do
    grep -q "\"$field\"" "$httpd" || {
        echo "state document is missing environment.$field" >&2
        exit 1
    }
done

# Product-owned heater diagnostics must make the PID command, approach policy,
# and dominant constraint observable without moving actuator policy into core.
for field in commanded_duty approach_limit constraint method; do
    grep -q "\"$field\"" "$httpd" || {
        echo "state document is missing heater.$field" >&2
        exit 1
    }
done

# First-heat check: the state document and /diag must show its result.
for field in first_heat ptc_rise_c ch_rise_c stock_hint; do
    grep -q "\"$field\"" "$httpd" || {
        echo "state document is missing first_heat.$field" >&2
        exit 1
    }
done
grep -q "s.first_heat" "$adapter" || {
    echo "/diag no longer shows the first-heat check" >&2
    exit 1
}

# Ownership boundary: core owns HTTP/provisioning/recovery; the product adapter
# supplies API registration, authorization, heater safety and image identity.
grep -q 'dc_portal_start(&cfg)' "$adapter"
grep -q 'pb_httpd_register(server)' "$adapter"
grep -q 'snap.mode == PB_MODE_OFF && !snap.heater_output' "$adapter"
grep -q 'panda_breath' "$adapter"
grep -q '\.uri = "/km-config"' "$adapter" || {
    echo "shipped Klipper-MQTT config generator route is missing" >&2
    exit 1
}
grep -q '########## moonraker.conf ##########' "$adapter"
grep -q '########## printer.cfg ##########' "$adapter"
grep -q 'mosquitto ACL (least privilege)' "$adapter"
# tests/check_openapi_routes.py counts the handlers against this limit. Here
# only a floor: the v2 routes need 48.
uri_max=$(sed -n 's/.*httpd\.max_uri_handlers = \([0-9]*\);.*/\1/p' "$adapter")
[ -n "$uri_max" ] && [ "$uri_max" -ge 48 ] || {
    echo "DragonBreath product routes no longer have a sufficient handler budget" >&2
    exit 1
}
callback_line=$(grep -n 'config->register_product_routes(s_httpd' "$core_portal" | cut -d: -f1)
catchall_line=$(grep -n 'const httpd_uri_t catchall' "$core_portal" | cut -d: -f1)
if [ "$callback_line" -ge "$catchall_line" ]; then
    echo "product routes (including favicon) must register before the SPA catch-all" >&2
    exit 1
fi
plan_line=$(grep -n 'db_portal_plan_product_save' "$adapter" | cut -d: -f1)
first_setter_line=$(grep -n 'dc_moonraker_set_config' "$adapter" | cut -d: -f1)
source_setter_line=$(grep -n 'dc_source_set(plan.source)' "$adapter" | cut -d: -f1)
if [ "$plan_line" -ge "$first_setter_line" ] || [ "$source_setter_line" -le "$first_setter_line" ]; then
    echo "product saves must fully plan before persistence and bind the source last" >&2
    exit 1
fi
grep -q '"/api/v1/provisioning"' "$core_portal"
grep -q '"/api/v1/system/update"' "$core_portal"
grep -q '"/api/v1/system/reset"' "$core_portal"

if grep -q 'cJSON_AddStringToObject(lease, "id"' "$httpd"; then
    echo "unauthenticated state exposes raw lease id" >&2
    exit 1
fi

echo "api v2 static contract checks: PASS"
