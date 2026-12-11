// SPDX-License-Identifier: MIT
// pb_api_v3_printer — the "printer" object of the v3 state, from the status of
// the source (dc_source.h). Pure: each function reads only its arguments, so
// tests/pb_api_v3_host_test.c checks each source state.
#pragma once

#include <stdbool.h>

#include "dc_bambu.h"
#include "dc_moonraker.h"
#include "dc_prusa.h"
#include "dc_source.h"
#include "pb_api_v3_json.h"

// The v3 code of a source setting.
pb_v3_printer_source_t pb_v3_printer_source_of(dc_ctl_source_t source);

// Fill all fields of *out but klipper_helper_present (the policy snapshot has it).
void pb_v3_printer_from_prusa(const dc_prusa_status_t *ps, pb_v3_printer_t *out);
void pb_v3_printer_from_moonraker(const dc_moonraker_status_t *st, pb_v3_printer_t *out);
void pb_v3_printer_from_bambu(const dc_bambu_status_t *bs, pb_v3_printer_t *out);
// A source with no print state: Home Assistant and Klipper MQTT are controllers,
// and DC_SRC_NONE has no printer. configured: the source has a host.
void pb_v3_printer_from_link(dc_ctl_source_t source, bool configured, bool connected,
                             pb_v3_printer_t *out);

// The document of GET /api/v3/bambu/discovered: {scanning, printers}. n is at most
// DC_BAMBU_DISCOVER_MAX. NULL if an allocation failed.
cJSON *pb_v3_bambu_discovered_json(bool scanning, const dc_bambu_found_t *found, unsigned n);
