idf_component_register(
    SRCS "net_provision.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES device_identity esp_wifi esp_event esp_netif)
