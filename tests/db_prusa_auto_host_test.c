// Host test of db_prusa_auto_input(): the map from a PrusaLink status to the
// AUTO inputs of pb_policy.
#include "db_prusa_auto.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The fields that db_prusa_auto.c reads, with their types. The run script also
// compiles this test against the real dc_prusa.h of dragon-core if it finds it,
// so these checks catch a stub that differs from the real header.
#define FIELD_IS(field, type) \
    _Static_assert(_Generic(((dc_prusa_status_t *)0)->field, type: 1, default: 0), \
                   "dc_prusa_status_t." #field " is not " #type)
FIELD_IS(online, bool);
FIELD_IS(bed_temp, float);
FIELD_IS(bed_target, float);
FIELD_IS(chamber_temp, float);
FIELD_IS(chamber_target, float);
_Static_assert(sizeof(((dc_prusa_status_t *)0)->printer_state) >= sizeof "ATTENTION",
               "printer_state too short");
_Static_assert(sizeof(((dc_prusa_status_t *)0)->material) > 1, "material is not a buffer");

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

// A zone table with one entry: ASA -> 45 °C.
static unsigned resolve_calls;
static bool fake_resolve(const char *material, uint8_t *target_c)
{
    resolve_calls++;
    if (strcmp(material, "ASA") != 0) return false;
    *target_c = 45;
    return true;
}

static dc_prusa_status_t online_status(float chamber_temp, float chamber_target)
{
    dc_prusa_status_t ps;
    memset(&ps, 0, sizeof ps);
    ps.state = DC_PRUSA_ONLINE;
    ps.online = true;
    ps.bed_temp = 98.5f;
    ps.bed_target = 100.0f;
    ps.chamber_temp = chamber_temp;
    ps.chamber_target = chamber_target;
    strcpy(ps.printer_state, "PRINTING");
    strcpy(ps.material, "ASA");
    return ps;
}

static db_auto_input_t map(const dc_prusa_status_t *ps)
{
    db_auto_input_t in;
    memset(&in, 0xa5, sizeof in);   // the function must set each field
    resolve_calls = 0;
    db_prusa_auto_input(ps, fake_resolve, &in);
    return in;
}

// The printer reports a chamber target: AUTO follows it and regulates from the
// printer's chamber value. The zone table is not read.
static void test_target_and_temp(void)
{
    dc_prusa_status_t ps = online_status(50.0f, 60.0f);
    db_auto_input_t in = map(&ps);
    CHECK(in.connected);
    CHECK(in.src_target == PB_SRC_TARGET_PRINTER_CHAMBER);
    CHECK(in.src_target_c == 60.0f);
    CHECK(in.chamber_src_c == 50.0f);
    CHECK(in.bed_c == 98.5f);
    CHECK(in.bed_target_c == 100.0f);
    CHECK(resolve_calls == 0);
}

// Target 0: the printer has no chamber target. AUTO stays idle, also with a
// zone for the loaded filament.
static void test_target_zero_is_idle(void)
{
    dc_prusa_status_t ps = online_status(31.0f, 0.0f);
    db_auto_input_t in = map(&ps);
    CHECK(in.connected);
    CHECK(in.src_target == PB_SRC_TARGET_PRINTER_CHAMBER);
    CHECK(in.src_target_c == 0.0f);
    CHECK(in.chamber_src_c == 31.0f);
    CHECK(in.bed_target_c == 100.0f);
    CHECK(resolve_calls == 0);
}

// Stock printer firmware: no chamber target. The filament zone applies as
// before, and regulation stays on the local NTC.
static void test_no_target_uses_filament_zone(void)
{
    dc_prusa_status_t ps = online_status(NAN, NAN);
    db_auto_input_t in = map(&ps);
    CHECK(in.connected);
    CHECK(in.src_target == PB_SRC_TARGET_FILAMENT_ZONE);
    CHECK(in.src_target_c == 45.0f);
    CHECK(isnan(in.chamber_src_c));
    CHECK(resolve_calls == 1);

    // A chamber value without a target does not change the old behaviour.
    ps = online_status(40.0f, NAN);
    in = map(&ps);
    CHECK(in.src_target == PB_SRC_TARGET_FILAMENT_ZONE);
    CHECK(isnan(in.chamber_src_c));

    // No zone for the filament: no source target.
    strcpy(ps.material, "PLA");
    in = map(&ps);
    CHECK(in.src_target == PB_SRC_TARGET_NONE);
    CHECK(in.src_target_c == 0.0f);

    // No filament reported (no print): no source target.
    ps.material[0] = '\0';
    in = map(&ps);
    CHECK(in.src_target == PB_SRC_TARGET_NONE);
    CHECK(in.src_target_c == 0.0f);
    CHECK(resolve_calls == 0);
}

// A chamber target with no chamber value: regulate from the local NTC.
static void test_target_without_temp(void)
{
    dc_prusa_status_t ps = online_status(NAN, 60.0f);
    db_auto_input_t in = map(&ps);
    CHECK(in.src_target == PB_SRC_TARGET_PRINTER_CHAMBER);
    CHECK(in.src_target_c == 60.0f);
    CHECK(isnan(in.chamber_src_c));
}

// Offline or stale: nothing reaches AUTO, also if old values are in the struct.
static void test_offline(void)
{
    dc_prusa_status_t ps = online_status(50.0f, 60.0f);
    ps.state = DC_PRUSA_OFFLINE;
    ps.online = false;
    db_auto_input_t in = map(&ps);
    CHECK(!in.connected);
    CHECK(in.src_target == PB_SRC_TARGET_NONE);
    CHECK(in.src_target_c == 0.0f);
    CHECK(isnan(in.chamber_src_c));
    CHECK(in.bed_c == 0.0f);
    CHECK(in.bed_target_c == 0.0f);
    CHECK(resolve_calls == 0);
}

// A bed value that is not a number gives 0, as before.
static void test_bed_nan(void)
{
    dc_prusa_status_t ps = online_status(NAN, NAN);
    ps.bed_temp = NAN;
    db_auto_input_t in = map(&ps);
    CHECK(in.bed_c == 0.0f);
    CHECK(in.bed_target_c == 100.0f);
}

// The printer keeps a chamber target also with no print: a menu preheat
// (M1700) or a filament load with preheat sets it, and only the end of a print,
// Cooldown or M141 S0 clears it. Thus AUTO follows the target only while the
// printer prints (PRINTING or PAUSED). In other states, the input holds the
// heat at 0, and the zone table and the bed preheat still do not apply.
static void test_target_only_during_a_print(void)
{
    static const char *const idle_states[] = {
        "IDLE", "READY", "BUSY", "FINISHED", "STOPPED", "ATTENTION", "ERROR",
    };
    for (size_t i = 0; i < sizeof idle_states / sizeof idle_states[0]; i++) {
        dc_prusa_status_t ps = online_status(45.0f, 60.0f);
        strcpy(ps.printer_state, idle_states[i]);
        db_auto_input_t in = map(&ps);
        CHECK(in.connected);
        CHECK(in.src_target == PB_SRC_TARGET_PRINTER_CHAMBER);
        CHECK(in.src_target_c == 0.0f);
        CHECK(isnan(in.chamber_src_c));
        CHECK(resolve_calls == 0);
    }

    dc_prusa_status_t ps = online_status(45.0f, 60.0f);
    strcpy(ps.printer_state, "PAUSED");
    db_auto_input_t in = map(&ps);
    CHECK(in.src_target == PB_SRC_TARGET_PRINTER_CHAMBER);
    CHECK(in.src_target_c == 60.0f);
    CHECK(in.chamber_src_c == 45.0f);

    strcpy(ps.printer_state, "PRINTING");
    in = map(&ps);
    CHECK(in.src_target_c == 60.0f);
}

// The event log has a printer state only after it holds for DB_PRINTER_LOG_HOLD_MS, so a
// short outage or a short state does not fill the ring.
static void test_printer_log_hold(void)
{
    db_printer_log_t l = { 0 };
    char prev[DB_PRINTER_LOG_LEN];
    CHECK(!db_printer_log_step(&l, "IDLE", 0, prev));
    CHECK(!db_printer_log_step(&l, "IDLE", DB_PRINTER_LOG_HOLD_MS - 1, prev));
    CHECK(db_printer_log_step(&l, "IDLE", DB_PRINTER_LOG_HOLD_MS, prev));
    CHECK(prev[0] == '\0' && strcmp(l.logged, "IDLE") == 0);
    CHECK(!db_printer_log_step(&l, "IDLE", 100000, prev));            // no change
    CHECK(!db_printer_log_step(&l, "offline", 101000, prev));         // a short outage
    CHECK(!db_printer_log_step(&l, "IDLE", 120000, prev));
    CHECK(!db_printer_log_step(&l, "offline", 200000, prev));
    CHECK(!db_printer_log_step(&l, "BUSY", 210000, prev));            // a new value restarts the hold
    CHECK(!db_printer_log_step(&l, "BUSY", 210000 + DB_PRINTER_LOG_HOLD_MS - 1, prev));
    CHECK(db_printer_log_step(&l, "BUSY", 210000 + DB_PRINTER_LOG_HOLD_MS, prev));
    CHECK(strcmp(prev, "IDLE") == 0 && strcmp(l.logged, "BUSY") == 0);
    // The uptime counter wraps (uint32_t ms): the hold still works.
    db_printer_log_t w = { 0 };
    CHECK(!db_printer_log_step(&w, "PRINTING", UINT32_MAX - 1000, prev));
    CHECK(db_printer_log_step(&w, "PRINTING", DB_PRINTER_LOG_HOLD_MS - 1001, prev));
}

int main(void)
{
    test_target_and_temp();
    test_target_zero_is_idle();
    test_no_target_uses_filament_zone();
    test_target_without_temp();
    test_offline();
    test_bed_nan();
    test_target_only_during_a_print();
    test_printer_log_hold();
    puts("db_prusa_auto host tests: PASS");
    return 0;
}
