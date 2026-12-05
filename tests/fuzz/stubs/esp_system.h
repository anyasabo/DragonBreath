#pragma once
#include <stdint.h>
void esp_restart(void);
uint32_t esp_get_free_heap_size(void);
uint32_t esp_get_minimum_free_heap_size(void);
// esp_reset_reason_t: one copy for the host tests and the fuzz harness.
#include "../../stubs/esp_system.h"
