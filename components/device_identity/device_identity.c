#include "device_identity.h"

#include <ctype.h>
#include <stdio.h>

#include "esp_mac.h"
#include "esp_err.h"
#include "esp_log.h"

static char s_name[32];
static char s_hostname[32];
static char s_serial[13];

static void ensure_init(void)
{
    if (s_serial[0] != '\0') return;

    uint8_t mac[6] = {0};
    esp_err_t err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (err != ESP_OK)
        ESP_LOGE("device_identity", "esp_read_mac failed: %s", esp_err_to_name(err));

    snprintf(s_serial, sizeof(s_serial), "%02X%02X%02X%02X%02X%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(s_name, sizeof(s_name), "%s-%02X%02X",
             CONFIG_DEVICE_IDENTITY_PREFIX, mac[4], mac[5]);

    size_t i = 0;
    for (; s_name[i] != '\0' && i < sizeof(s_hostname) - 1; i++)
        s_hostname[i] = (char)tolower((unsigned char)s_name[i]);
    s_hostname[i] = '\0';
}

const char *device_identity_name(void)     { ensure_init(); return s_name; }
const char *device_identity_hostname(void) { ensure_init(); return s_hostname; }
const char *device_identity_serial(void)   { ensure_init(); return s_serial; }
