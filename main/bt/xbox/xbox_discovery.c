#include "xbox_discovery.h"

typedef struct { bool xbox; bool microsoft; bool hid; } ad_info_t;

static bool xbox_name(const uint8_t *s, size_t len)
{
    static const char *names[] = {"xbox", "x-box"};
    for (size_t n = 0; n < 2; n++) {
        for (size_t i = 0; i < len; i++) {
            size_t j = 0;
            while (names[n][j] && i + j < len) {
                uint8_t c = s[i + j];
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                if (c != (uint8_t)names[n][j]) break;
                j++;
            }
            if (!names[n][j]) return true;
        }
    }
    return false;
}

static void parse(const uint8_t *data, size_t len, ad_info_t *info)
{
    if (!data) return;
    for (size_t i = 0; i < len;) {
        size_t field = data[i++];
        if (field == 0) break;
        if (field > len - i) break;
        uint8_t type = data[i];
        const uint8_t *value = &data[i + 1];
        size_t size = field - 1;
        if ((type == 0x08 || type == 0x09) && xbox_name(value, size)) info->xbox = true;
        if (type == 0xff && size >= 2 && value[0] == 0x06 && value[1] == 0x00)
            info->microsoft = true;
        if (type == 0x02 || type == 0x03) {
            for (size_t j = 0; j + 1 < size; j += 2)
                if (value[j] == 0x12 && value[j + 1] == 0x18) info->hid = true;
        }
        i += field;
    }
}

bool xbox_ble_advertisement_matches(const uint8_t *adv, size_t adv_len,
                                    const uint8_t *response, size_t response_len)
{
    ad_info_t info = {0};
    parse(adv, adv_len, &info);
    parse(response, response_len, &info);
    return info.xbox || (info.microsoft && info.hid);
}
