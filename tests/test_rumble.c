#include <assert.h>
#include <stdio.h>
#include "rumble.h"

int main(void)
{
    rumble_state_t s = {0};
    uint8_t input[48] = {0}, out[8];
    assert(!rumble_parse(&s, 2, input, 48, 0));
    assert(!rumble_parse(&s, 1, NULL, 48, 0));
    assert(!rumble_parse(&s, 1, input, 4, 0));
    assert(!rumble_parse(&s, 1, input, 49, 0));
    input[1] = input[3] = 0xFF; input[2] = 1; input[4] = 255;
    assert(rumble_parse(&s, 1, input, 48, 100));
    assert(rumble_prepare(&s, 100, out));
    const uint8_t full[] = {15, 0, 0, 100, 100, 50, 0, 1};
    assert(!memcmp(out, full, 8));
    for (unsigned i = 0; i < 1000; i++) {
        input[4] = i & 255;
        assert(rumble_parse(&s, 1, input, 48, 101));
        assert(!rumble_prepare(&s, 101, out));
    }
    /* A stop must replace all earlier commands, rather than follow a FIFO. */
    rumble_stop(&s);
    rumble_complete(&s, true);
    assert(!rumble_prepare(&s, 149, out));
    assert(rumble_prepare(&s, 150, out) && out[3] == 0 && out[4] == 0);
    assert(out[5] == 0 && out[7] == 0);
    rumble_complete(&s, true);
    assert(!rumble_prepare(&s, 10000, out));
    input[1] = input[3] = 0xFF; input[4] = 128;
    rumble_parse(&s, 1, input, 48, 10000);
    assert(rumble_prepare(&s, 10000, out) && out[3] == 50);
    rumble_complete(&s, true);
    assert(!rumble_prepare(&s, 10249, out));
    assert(rumble_prepare(&s, 10250, out)); /* finite pulse refresh */
    rumble_complete(&s, true);
    assert(rumble_prepare(&s, 20000, out)); /* DS3 FF is indefinite */
    rumble_complete(&s, true);
    /* Finite motor durations, including a 32-bit millisecond wrap. */
    input[1] = 5; input[3] = 10;
    rumble_parse(&s, 1, input, 48, UINT32_MAX - 25);
    s.have_sent = s.attempted = false;
    assert(rumble_prepare(&s, UINT32_MAX - 25, out));
    rumble_complete(&s, true);
    assert(rumble_prepare(&s, 24, out) && out[4] == 0 && out[3] == 50);
    rumble_complete(&s, true);
    assert(rumble_prepare(&s, 74, out) && !out[3] && !out[4]);
    /* Lost acknowledgements halt writes, rather than growing a BT queue. */
    assert(!rumble_prepare(&s, 1073, out));
    assert(!rumble_prepare(&s, 1074, out) && s.blocked);
    s = (rumble_state_t){0};
    for (unsigned i = 0; i < 3; i++) {
        assert(rumble_prepare(&s, i * 50, out));
        rumble_complete(&s, false);
        assert(!rumble_prepare(&s, i * 50 + 1, out));
    }
    assert(s.failures == 3 && s.blocked);
    puts("PASS rumble parsing, finite pulses, stop priority, ACK bound and rate limits");
}
