#pragma once

#include "tarantula_state.h"
#include "tarantula_wifi_list.h"
#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t tarantula_storage_init(void);
bool tarantula_storage_load(tarantula_world_t *out_world);
esp_err_t tarantula_storage_save(tarantula_world_t *world);

esp_err_t tarantula_storage_load_wifi_list(tarantula_wifi_list_t *out_list);
esp_err_t tarantula_storage_save_wifi_list(const tarantula_wifi_list_t *list);
esp_err_t tarantula_storage_save_wifi(const char *ssid, const char *password);
bool tarantula_storage_load_wifi(char *out_ssid, size_t ssid_len,
                                 char *out_password, size_t pass_len);
esp_err_t tarantula_storage_clear_wifi(void);

#ifdef __cplusplus
}
#endif
