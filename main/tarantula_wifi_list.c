#include "tarantula_wifi_list.h"

#include <string.h>

static void copy_bounded(char *dst, size_t dst_size, const char *src)
{
    if (!dst || dst_size == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strnlen(src, dst_size - 1u);
    memcpy(dst, src, len);
    dst[len] = '\0';
}

void tarantula_wifi_list_init(tarantula_wifi_list_t *list)
{
    if (!list) return;
    memset(list, 0, sizeof(*list));
    list->magic = TARANTULA_WIFI_LIST_MAGIC;
}

bool tarantula_wifi_list_validate(const tarantula_wifi_list_t *list)
{
    if (!list) return false;
    if (list->magic != TARANTULA_WIFI_LIST_MAGIC) return false;
    if (list->count > TARANTULA_WIFI_MAX) return false;
    for (uint8_t i = 0; i < list->count; ++i) {
        if (list->items[i].ssid[0] == '\0') return false;
        if (list->items[i].ssid[32] != '\0') return false;
        if (list->items[i].password[64] != '\0') return false;
    }
    return true;
}

bool tarantula_wifi_list_upsert(tarantula_wifi_list_t *list, const char *ssid, const char *password)
{
    if (!list || !ssid || ssid[0] == '\0') return false;
    if (!tarantula_wifi_list_validate(list)) {
        tarantula_wifi_list_init(list);
    }

    tarantula_wifi_cred_t entry;
    memset(&entry, 0, sizeof(entry));
    copy_bounded(entry.ssid, sizeof(entry.ssid), ssid);
    copy_bounded(entry.password, sizeof(entry.password), password ? password : "");

    /* Check if SSID already exists */
    int found = -1;
    for (uint8_t i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ssid, entry.ssid) == 0) {
            found = (int)i;
            break;
        }
    }

    if (found >= 0) {
        for (int i = found; i > 0; --i) {
            list->items[i] = list->items[i - 1];
        }
        list->items[0] = entry;
        return true;
    }

    uint8_t new_count = (list->count < TARANTULA_WIFI_MAX) ? (uint8_t)(list->count + 1u) : TARANTULA_WIFI_MAX;
    for (int i = (int)new_count - 1; i > 0; --i) {
        list->items[i] = list->items[i - 1];
    }
    list->items[0] = entry;
    list->count = new_count;
    return true;
}

bool tarantula_wifi_list_remove(tarantula_wifi_list_t *list, const char *ssid)
{
    if (!list || !ssid || ssid[0] == '\0' || !tarantula_wifi_list_validate(list)) return false;
    for (uint8_t i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].ssid, ssid) == 0) {
            for (uint8_t j = i; j + 1u < list->count; ++j) {
                list->items[j] = list->items[j + 1u];
            }
            list->count--;
            memset(&list->items[list->count], 0, sizeof(list->items[0]));
            return true;
        }
    }
    return false;
}

bool tarantula_wifi_list_promote(tarantula_wifi_list_t *list, uint8_t idx)
{
    if (!list || !tarantula_wifi_list_validate(list) || idx >= list->count) return false;
    if (idx == 0u) return true;
    tarantula_wifi_cred_t chosen = list->items[idx];
    for (uint8_t i = idx; i > 0u; --i) {
        list->items[i] = list->items[i - 1u];
    }
    list->items[0] = chosen;
    return true;
}

int tarantula_wifi_list_match_best(const tarantula_wifi_list_t *list,
                                   const tarantula_scan_ap_t *aps, size_t ap_count)
{
    if (!list || !aps || ap_count == 0u || !tarantula_wifi_list_validate(list)) return -1;
    int best_idx = -1;
    int best_rssi = -128;

    for (uint8_t i = 0; i < list->count; ++i) {
        for (size_t k = 0; k < ap_count; ++k) {
            if (aps[k].ssid[0] == '\0') continue;
            if (strcmp(list->items[i].ssid, aps[k].ssid) == 0) {
                if (best_idx < 0 || (int)aps[k].rssi > best_rssi) {
                    best_idx = (int)i;
                    best_rssi = (int)aps[k].rssi;
                }
            }
        }
    }
    return best_idx;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void tarantula_url_decode(const char *src, char *dst, size_t dst_size)
{
    if (!dst || dst_size == 0u) return;
    dst[0] = '\0';
    if (!src) return;

    size_t out = 0u;
    for (size_t i = 0u; src[i] != '\0' && out + 1u < dst_size; ++i) {
        if (src[i] == '+') {
            dst[out++] = ' ';
        } else if (src[i] == '%' && src[i + 1u] != '\0' && src[i + 2u] != '\0') {
            int hi = hex_nibble(src[i + 1u]);
            int lo = hex_nibble(src[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                dst[out++] = (char)((hi << 4) | lo);
                i += 2u;
            } else {
                dst[out++] = src[i];
            }
        } else {
            dst[out++] = src[i];
        }
    }
    dst[out] = '\0';
}
