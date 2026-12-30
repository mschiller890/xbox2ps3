#include "ps3_port.h"

uint8_t ps3_port_from_led_mask(uint8_t led_mask)
{
    switch (led_mask & PS3_OUTPUT_LED_MASK) {
    case 0x02: return 1; /* LED1 */
    case 0x04: return 2; /* LED2 */
    case 0x08: return 3; /* LED3 */
    case 0x10: return 4; /* LED4 */
    case 0x12: return 5; /* LED1 + LED4 */
    case 0x14: return 6; /* LED2 + LED4 */
    case 0x18: return 7; /* LED3 + LED4 */
    default: return PS3_PORT_UNKNOWN;
    }
}

uint8_t ps3_port_from_output_report(uint8_t report_id,
                                    const uint8_t *data, size_t len)
{
    if (report_id != PS3_OUTPUT_LED_REPORT_ID || !data ||
        len < PS3_OUTPUT_LED_MIN_LEN) {
        return PS3_PORT_UNKNOWN;
    }
    return ps3_port_from_led_mask(data[PS3_OUTPUT_LED_OFFSET]);
}

bool ps3_port_is_valid(uint8_t port)
{
    return port >= PS3_PORT_MIN && port <= PS3_PORT_MAX;
}

const char *ps3_port_label(uint8_t port)
{
    static const char *const labels[] = {
        "PS3", "P1", "P2", "P3", "P4", "P5", "P6", "P7",
    };
    if (!ps3_port_is_valid(port)) {
        return labels[0];
    }
    return labels[port];
}
