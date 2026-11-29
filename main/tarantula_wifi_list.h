#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TARANTULA_WIFI_MAX        5u
#define TARANTULA_WIFI_LIST_MAGIC 0x57464C35u /* "WFL5" */

typedef struct {
    char ssid[33];
    char password[65];
} tarantula_wifi_cred_t;

typedef struct {
    uint32_t magic;
    uint8_t  count;          /* 0..TARANTULA_WIFI_MAX */
    uint8_t  reserved[3];
    tarantula_wifi_cred_t items[TARANTULA_WIFI_MAX]; /* index 0 = MRU */
} tarantula_wifi_list_t;

typedef struct {
    char   ssid[33];
    int8_t rssi;
} tarantula_scan_ap_t;

void tarantula_wifi_list_init(tarantula_wifi_list_t *list);
bool tarantula_wifi_list_validate(const tarantula_wifi_list_t *list);
bool tarantula_wifi_list_upsert(tarantula_wifi_list_t *list, const char *ssid, const char *password);
bool tarantula_wifi_list_remove(tarantula_wifi_list_t *list, const char *ssid);
bool tarantula_wifi_list_promote(tarantula_wifi_list_t *list, uint8_t idx);
int  tarantula_wifi_list_match_best(const tarantula_wifi_list_t *list,
                                    const tarantula_scan_ap_t *aps, size_t ap_count);
void tarantula_url_decode(const char *src, char *dst, size_t dst_size);

#ifdef __cplusplus
}
#endif
