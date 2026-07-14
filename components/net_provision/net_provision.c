#include "net_provision.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"

#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_ble.h"

#include "device_identity.h"

static const char *TAG = "net_provision";

#define GOT_IP_BIT BIT0
static EventGroupHandle_t s_evt;

/* True while a BLE provisioning session is active. The provisioning manager
 * owns connection retries in that phase: if our retry-forever handler called
 * esp_wifi_connect() on every disconnect, the driver would sit in
 * "connecting" permanently and the manager's state-machine reset
 * (esp_wifi_set_config) would fail with ESP_ERR_WIFI_STATE, leaving failed
 * credentials latched (verified on hardware). */
static volatile bool s_provisioning;

static void event_handler(void *arg, esp_event_base_t base,
                          int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (!s_provisioning) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_provisioning) return;   /* manager owns retries during provisioning */
        ESP_LOGW(TAG, "WiFi disconnected, retrying");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "got ip: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(s_evt, GOT_IP_BIT);
    } else if (base == NETWORK_PROV_EVENT) {
        switch (id) {
        case NETWORK_PROV_START:
            ESP_LOGI(TAG, "BLE provisioning started");
            break;
        case NETWORK_PROV_WIFI_CRED_RECV: {
            wifi_sta_config_t *cfg = (wifi_sta_config_t *)data;
            ESP_LOGI(TAG, "received credentials for '%s'",
                     (const char *)cfg->ssid);
            break;
        }
        case NETWORK_PROV_WIFI_CRED_FAIL: {
            /* Bad password or AP not found; the manager already persisted
             * the failing creds to flash and latched its state machine to
             * FAIL, which would otherwise reject every subsequent attempt
             * (and, on power cycle, boot "provisioned" with bad creds into
             * a WiFi retry loop with BLE closed). Reset the state machine
             * so the persisted creds are cleared and the client can retry. */
            ESP_LOGW(TAG, "provisioning attempt failed - resetting state so client may retry");
            esp_err_t reset_err = network_prov_mgr_reset_wifi_sm_state_on_failure();
            if (reset_err != ESP_OK) {
                ESP_LOGE(TAG, "failed to reset provisioning state machine: %s",
                         esp_err_to_name(reset_err));
            }
            break;
        }
        case NETWORK_PROV_WIFI_CRED_SUCCESS:
            ESP_LOGI(TAG, "provisioning succeeded");
            break;
        case NETWORK_PROV_END:
            s_provisioning = false;   /* normal retry-forever policy resumes */
            ESP_LOGI(TAG, "provisioning ended");
            break;
        default:
            break;
        }
    }
}

esp_err_t net_provision_set_credentials(const char *ssid, const char *pass)
{
    wifi_config_t cfg = { 0 };
    strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
    if (pass != NULL)
        strncpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password) - 1);

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) return err;
    /* Default storage is flash, so this persists across reboots. */
    return esp_wifi_set_config(WIFI_IF_STA, &cfg);
}

bool net_provision_is_provisioned(void)
{
    wifi_config_t cfg;
    if (esp_wifi_get_config(WIFI_IF_STA, &cfg) != ESP_OK) return false;
    return cfg.sta.ssid[0] != '\0';
}

void net_provision_reset(void)
{
    ESP_LOGW(TAG, "erasing WiFi credentials, rebooting into BLE provisioning");
    esp_wifi_restore();   /* clears driver-stored STA config only */
    esp_restart();
}

static void log_provisioning_instructions(const char *name)
{
    ESP_LOGI(TAG, "unprovisioned - advertising over BLE as '%s'", name);
    ESP_LOGI(TAG,
        "provision with: python $IDF_PATH/tools/esp_prov/esp_prov.py "
        "--transport ble --service_name %s --sec_ver 1 --pop %s "
        "--ssid <SSID> --passphrase <PASSWORD>",
        name, CONFIG_NET_PROVISION_POP);
    ESP_LOGI(TAG,
        "QR payload: {\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\","
        "\"transport\":\"ble\"}",
        name, CONFIG_NET_PROVISION_POP);
}

esp_err_t net_provision_start(net_provision_legacy_creds_cb legacy_cb)
{
    s_evt = xEventGroupCreate();

    /* The app may have initialized netif and/or the default event loop
     * already (e.g. because its HAP stack starts before WiFi); tolerate
     * ESP_ERR_INVALID_STATE on both. */
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wcfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, NULL));

    network_prov_mgr_config_t pcfg = {
        .scheme = network_prov_scheme_ble,
        /* Frees BLE controller memory when provisioning ends or the manager
         * deinits — on already-provisioned boots BLE never even starts. */
        .scheme_event_handler = NETWORK_PROV_SCHEME_BLE_EVENT_HANDLER_FREE_BTDM,
        /* Tolerate transient AP hiccups; after 3 failed connects the manager
         * fires CRED_FAIL and we reset its state so the client can retry. */
        .network_prov_wifi_conn_cfg = { .wifi_conn_attempts = 3 },
    };
    ESP_ERROR_CHECK(network_prov_mgr_init(pcfg));

    bool provisioned = false;
    if (strlen(CONFIG_NET_PROVISION_DEV_WIFI_SSID) > 0) {
        /* Compiled-in dev creds always win (mirrors the pre-provisioning
         * firmware's behavior) — this is also the bench recovery path when
         * the driver store holds bad credentials. Empty in release builds. */
        ESP_LOGI(TAG, "seeding dev credentials for '%s'",
                 CONFIG_NET_PROVISION_DEV_WIFI_SSID);
        ESP_ERROR_CHECK(net_provision_set_credentials(
            CONFIG_NET_PROVISION_DEV_WIFI_SSID,
            CONFIG_NET_PROVISION_DEV_WIFI_PASSWORD));
        provisioned = true;
    } else {
        ESP_ERROR_CHECK(network_prov_mgr_is_wifi_provisioned(&provisioned));
    }

    if (!provisioned && legacy_cb != NULL) {
        char ssid[33] = {0}, pass[64] = {0};
        if (legacy_cb(ssid, sizeof(ssid), pass, sizeof(pass)) &&
            ssid[0] != '\0') {
            ESP_LOGI(TAG, "migrating legacy credentials for '%s'", ssid);
            ESP_ERROR_CHECK(net_provision_set_credentials(ssid, pass));
            provisioned = true;
        }
    }

    if (provisioned) {
        network_prov_mgr_deinit();   /* releases BLE memory (never started) */
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_LOGI(TAG, "connecting with stored credentials");
    } else {
        const char *name = device_identity_name();
        log_provisioning_instructions(name);
        s_provisioning = true;   /* suspend our retry policy; manager owns it */
        ESP_ERROR_CHECK(network_prov_mgr_start_provisioning(
            NETWORK_PROV_SECURITY_1, CONFIG_NET_PROVISION_POP, name, NULL));
        network_prov_mgr_wait();
        network_prov_mgr_deinit();   /* provisioning done; free BLE memory */
        s_provisioning = false;      /* belt-and-braces; NETWORK_PROV_END also clears */
    }

    xEventGroupWaitBits(s_evt, GOT_IP_BIT, pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "WiFi connected");
    return ESP_OK;
}
