#pragma once

#include "tarantula_state.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_BLUFI_OFF = 0,
    NET_BLUFI_STARTING,
    NET_BLUFI_ADVERTISING,
    NET_BLUFI_BLE_CONNECTED,
    NET_BLUFI_WIFI_CONNECTING,
    NET_BLUFI_WIFI_CONNECTED,
    NET_BLUFI_FAILED,
} net_blufi_state_t;

typedef struct {
    bool sync_in_progress;
    bool has_saved_wifi;
    uint8_t saved_wifi_count;
    net_blufi_state_t blufi_state;
    char status_text[96];
    char ssid[33];
    char ip[16];
    bool pending_apply;
    int64_t synced_unix;
    uint8_t synced_month;
    uint8_t synced_hour;
    uint8_t synced_minute;
    bool weather_ok;
    uint8_t synced_weather;
    int8_t synced_temp_c;
} tarantula_net_status_t;

esp_err_t tarantula_net_init(void);
void tarantula_net_request_sync(void);
void tarantula_net_enter_blufi(void);
void tarantula_net_exit_blufi(void);
void tarantula_net_blufi_reconnect(void);
void tarantula_net_blufi_clear_wifi(void);
void tarantula_net_get_status(tarantula_net_status_t *out);
void tarantula_net_clear_pending_apply(void);

#ifdef __cplusplus
}
#endif
