//
// net_provision.h — WiFi bring-up with BLE provisioning (ESP-IDF Unified
// Provisioning, Security1 + proof-of-possession). Credentials live in the
// WiFi driver's own NVS storage.
//
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* Consulted once at boot when the driver store is empty, to migrate
 * credentials from an app-specific legacy store. Return true and fill ssid
 * (and pass, may be left empty for open networks) to migrate. */
typedef bool (*net_provision_legacy_creds_cb)(char *ssid, size_t ssid_len,
                                              char *pass, size_t pass_len);

/* Initialize netif/event-loop/WiFi and connect as STA, first running BLE
 * provisioning if no credentials are stored (advertises as
 * device_identity_name(), logs an esp_prov command line and QR payload).
 * Blocks until the station has an IP. legacy_cb may be NULL. */
esp_err_t net_provision_start(net_provision_legacy_creds_cb legacy_cb);

/* True once the WiFi driver store holds an SSID. Valid after
 * net_provision_start() has initialized WiFi. */
bool net_provision_is_provisioned(void);

/* Persist new credentials into the driver store. Takes effect on the next
 * (re)connect — callers typically reboot afterwards. */
esp_err_t net_provision_set_credentials(const char *ssid, const char *pass);

/* Erase stored WiFi credentials and reboot into BLE provisioning.
 * Never returns. Does NOT touch other NVS data (HAP pairing survives). */
void net_provision_reset(void);
