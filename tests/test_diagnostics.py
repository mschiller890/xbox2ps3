#!/usr/bin/env python3
"""Compile actual callback-side caches: verbose output must never print here."""
from pathlib import Path
import os
import subprocess
import tempfile
project = Path(__file__).resolve().parents[1]
source = (project / 'main/diag/diagnostics.c').read_text()

def function(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

prefix = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define ESP_LOG_NONE 0
#define ESP_LOG_INFO 3
static bool verbose = true;
static int log_level;
static void esp_log_level_set(const char *tag, int level) { (void)tag; log_level = level; }
static void bridge_set_diag_verbose(bool enabled) { verbose = enabled; }
static bool bridge_get_diag_verbose(void) { return verbose; }
/* Any attempted callback-side printf aborts this test. */
#define printf(...) abort()
'''
state = source[source.index('static bool s_quiet'):source.index('static void hex_string')]
actual = '\n'.join(function(name) for name in (
    'void diag_record_ps3_input(', 'void diag_log_ps3_feature('))
main = r'''
int main(void) {
    uint8_t report[49], request[64], response[64];
    memset(report, 0x55, sizeof(report));
    memset(request, 0x23, sizeof(request));
    memset(response, 0xab, sizeof(response));
    diag_init(); assert(diag_is_quiet() && !verbose && log_level == ESP_LOG_NONE);
    diag_record_ps3_input(report); assert(s_tx_generation == 0);
    diag_set_quiet(false); verbose = true;
    assert(!diag_is_quiet() && log_level == ESP_LOG_INFO);
    diag_record_ps3_input(report);
    assert(s_tx_generation == 1 && memcmp(s_last_tx, report, sizeof(report)) == 0);
    diag_log_ps3_feature(0xf4, false, request, 64, response, 64);
    assert(s_feature.generation == 1 && s_feature.request_len == 24 && s_feature.response_len == 24);
    assert(s_feature.request[23] == 0x23 && s_feature.response[23] == 0xab);
    diag_log_ps3_feature(1, true, NULL, 64, NULL, 64);
    assert(s_feature.generation == 2 && s_feature.request_len == 0 && s_feature.response_len == 0);
    diag_set_quiet(true); verbose = true; // Quiet wins over an accidental verbose flag.
    diag_record_ps3_input(report);
    diag_log_ps3_feature(2, false, request, 64, response, 64);
    assert(s_tx_generation == 1 && s_feature.generation == 2);
    puts("Quiet logging and bounded nonprinting callback caches: PASSED");
}
'''
with tempfile.TemporaryDirectory(prefix='quiet-test-') as tmp:
    path = Path(tmp)
    (path / 'test.c').write_text(prefix + state + actual + main)
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-Wall', '-Wextra',
                    '-Werror', '-fsanitize=address,undefined', '-g',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
