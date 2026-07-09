# esp32-homekit-common

Shared ESP-IDF components for my ESP32 HomeKit devices
(esp32-homekit-cam, ESP32-homekit-garage-opener, and future projects).

| Component | Purpose |
|---|---|
| `device_identity` | Unique per-device name/hostname/serial derived from the eFuse MAC (`"<Prefix>-XXXX"`). |
| `net_provision` | WiFi bring-up with BLE provisioning (ESP-IDF Unified Provisioning via `espressif/network_provisioning`, Security1 + proof-of-possession). |

## Consuming

In a project's `main/idf_component.yml`:

```yaml
dependencies:
  device_identity:
    git: https://github.com/larsakeekstrand/esp32-homekit-common.git
    path: components/device_identity
    version: v0.1.0
  net_provision:
    git: https://github.com/larsakeekstrand/esp32-homekit-common.git
    path: components/net_provision
    version: v0.1.0
```

Required sdkconfig (NimBLE, BLE-only controller):

```
CONFIG_BT_ENABLED=y
CONFIG_BT_NIMBLE_ENABLED=y
CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y
CONFIG_DEVICE_IDENTITY_PREFIX="Cam"
```

## Provisioning a device

When unprovisioned, the device advertises over BLE as its identity name and
logs a ready-to-paste command. From a machine with BLE:

```bash
python $IDF_PATH/tools/esp_prov/esp_prov.py --transport ble \
  --service_name Cam-132C --sec_ver 1 --pop <pop> \
  --ssid <SSID> --passphrase <PASSWORD>
```

Design spec lives in esp32-homekit-cam:
`docs/superpowers/specs/2026-07-09-ble-provisioning-shared-modules-design.md`.
