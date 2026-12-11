#!/bin/sh
# Static checks of the product portal: the parts of the old API v2 contract check that do not
# belong to v2 (R3 of docs/ui-roadmap.md removed v2 and its checks).
# It reads managed_components/dc_portal/dc_portal.c, which the ESP-IDF build downloads.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
httpd="$root/components/pb_httpd/pb_httpd.c"
adapter="$root/components/db_portal/db_portal.c"
core_portal="$root/managed_components/dc_portal/dc_portal.c"
if [ ! -f "$core_portal" ]; then
    echo "$core_portal not found; run the ESP-IDF dependency build first" >&2
    exit 1
fi

grep -q '\.uri = "/metrics",.*HTTP_GET' "$httpd" || {
    echo "missing Prometheus route: GET /metrics" >&2
    exit 1
}
# /metrics has no auth check of its own. It is open like /api/v3/state, and the
# read gate of the setting read_auth (route_handler in pb_httpd.c) is its only
# gate. Prometheus then sends the bearer token.
if grep -Eq 'pb_httpd_auth_ok|auth_check|PB_AUTH_HEADER' "$root/components/pb_httpd/pb_httpd_metrics.c"; then
    echo "GET /metrics must not have its own auth check: read_auth is the one read gate" >&2
    exit 1
fi
grep -q 'if (!route->page && read_reject(req)) return route_finish(req, ESP_FAIL, start_us);' "$httpd" || {
    echo "route_handler must apply the read gate of read_auth (read_reject)" >&2
    exit 1
}

# http_server_request_duration_seconds counts each route. The product routes go through
# route_handler of pb_httpd.c (pb_httpd_register_route), and the built-in routes of dc_portal
# go through the run_route callback (pb_httpd_measure). A direct httpd registration in the
# product is not counted.
direct=$(grep -rln 'httpd_register_uri_handler(' "$root/components" "$root/main" --include='*.c' \
    | grep -v '/components/pb_httpd/pb_httpd.c$' || true)
if [ -n "$direct" ]; then
    echo "a route is registered with httpd_register_uri_handler(), so the request metric does not count it:" >&2
    echo "$direct" >&2
    exit 1
fi
grep -q 's_config.run_route(req, route->uri, route->handler' "$core_portal" || {
    echo "dc_portal.c does not run its built-in routes through run_route: pin a dragon-core with run_route" >&2
    exit 1
}
grep -q '\.run_route = ' "$adapter" || {
    echo "db_portal.c does not set run_route: the routes of dc_portal are not in the request metric" >&2
    exit 1
}

# /diag shows the first-heat check.
grep -q "s.first_heat" "$adapter" || {
    echo "/diag no longer shows the first-heat check" >&2
    exit 1
}
# /diag reads API v3 (R3 removed v2). Its JS hides a wrong field name in a try/catch,
# so each field that it reads must be a property name of api/openapi.yaml.
openapi="$root/api/openapi.yaml"
grep -q "fetch('/api/v3/info'" "$adapter" && grep -q "EventSource('/api/v3/events')" "$adapter" || {
    echo "/diag must read /api/v3/info and /api/v3/events" >&2
    exit 1
}
if grep -q '/api/v2' "$adapter"; then
    echo "db_portal.c has a /api/v2 path: R3 removed API v2" >&2
    exit 1
fi
for field in device_id firmware rref_kohm api_version sensors chamber ptc temperature_c status \
             heater output safety fault_latched code mode first_heat state stored ptc_rise_c \
             chamber_rise_c stock_hint advice_code; do
    grep -Eq "^ +$field:" "$openapi" || {
        echo "/diag reads the field $field, but api/openapi.yaml has no such property" >&2
        exit 1
    }
done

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
callback_line=$(grep -n 'config->register_product_routes(s_httpd' "$core_portal" | cut -d: -f1)
catchall_line=$(grep -n 'const httpd_uri_t catchall' "$core_portal" | cut -d: -f1)
builtins_line=$(grep -n 'register_builtin(&builtins\[i\])' "$core_portal" | cut -d: -f1)
# httpd takes the first matching route. The 404 route "/api/?*" of pb_api_v3.c is a product
# route, so the /api/v1 routes of dc_portal must come before the product routes.
if [ -z "$builtins_line" ] || [ "$builtins_line" -ge "$callback_line" ]; then
    echo "the /api/v1 routes of dc_portal must register before the product routes (and their /api/?* 404 route)" >&2
    exit 1
fi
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

echo "portal static contract checks: PASS"
