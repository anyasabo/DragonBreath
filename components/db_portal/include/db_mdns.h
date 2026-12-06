// SPDX-License-Identifier: MIT
// db_mdns: the TXT records of the _http._tcp service of DragonBreath (roadmap I2). An
// integration (for example a Prusa Connect Local module) finds the heater with mDNS and
// reads the API version from the records, with no request to each host of the LAN.
//
// The records: product=dragonbreath, api=/api/v3, device_id=ID and fw=VERSION.
// device_id comes from the MAC address, which the LAN already sees. The firmware
// build is also visible with no sign-in: the ETag of the page. Thus the records show
// nothing new to the LAN, also with read_auth on.
//
// Pure: db_mdns_txt() reads only its arguments. tests/db_mdns_host_test.c covers it.
#pragma once

#include <stddef.h>

#define DB_MDNS_TXT_MAX 4

// The layout of mdns_txt_item_t of espressif/mdns: the glue in db_portal.c copies
// the items. The values point to the arguments: they must live until the copy.
typedef struct {
    const char *key;
    const char *value;
} db_mdns_txt_item_t;

// Fill `out` with the records and return their count. A value that is NULL or
// empty, or that makes a record longer than 255 bytes (RFC 6763 6.1), is left out.
size_t db_mdns_txt(db_mdns_txt_item_t out[DB_MDNS_TXT_MAX], const char *device_id,
                   const char *fw);
