#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "xbox_hid_parse.h"

#ifdef __cplusplus
extern "C" {
#endif

void diag_init(void);
void diag_set_quiet(bool quiet);
bool diag_is_quiet(void);
void diag_start(void);
void diag_print_status(void);

/* Bounded cache only; UART formatting runs in the diagnostics task. */
void diag_record_ps3_input(const uint8_t report[49]);
void diag_log_ps3_feature(uint8_t report_id, bool is_get,
                          const uint8_t *req, size_t req_len,
                          const uint8_t *resp, size_t resp_len);

#ifdef __cplusplus
}
#endif
