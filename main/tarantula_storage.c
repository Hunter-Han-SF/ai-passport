#include "tarantula_storage.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "tarantula_nvs";
static const char *NVS_NS = "tarantula";
static const char *KEY_SLOT_A = "save_a";
static const char *KEY_SLOT_B = "save_b";
static const char *KEY_WIFI_LIST = "wf_list";
static const char *KEY_WIFI_SSID = "wf_ssid";
static const char *KEY_WIFI_PASS = "wf_pass";

static bool s_nvs_ready;

esp_err_t tarantula_storage_init(void)
{
    if (s_nvs_ready) return ESP_OK;
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS 初始化失败: %s（未擦除分区）", esp_err_to_name(err));
        return err;
    }
    s_nvs_ready = true;
    return ESP_OK;
}

static size_t read_blob_raw(nvs_handle_t h, const char *key, void *out, size_t max_len)
{
    size_t len = max_len;
    esp_err_t err = nvs_get_blob(h, key, out, &len);
    return (err == ESP_OK) ? len : 0u;
}

bool tarantula_storage_load(tarantula_world_t *out_world)
{
    if (!out_world || tarantula_storage_init() != ESP_OK) return false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return false;

    uint8_t *a = calloc(1, sizeof(tarantula_save_blob_t));
    uint8_t *b = calloc(1, sizeof(tarantula_save_blob_t));
    bool ok = false;
    if (a && b) {
        size_t len_a = read_blob_raw(h, KEY_SLOT_A, a, sizeof(tarantula_save_blob_t));
        size_t len_b = read_blob_raw(h, KEY_SLOT_B, b, sizeof(tarantula_save_blob_t));
        ok = tarantula_save_select_best_raw(a, len_a, b, len_b, out_world);
    }
    free(a);
    free(b);
    nvs_close(h);
    return ok;
}

esp_err_t tarantula_storage_save(tarantula_world_t *world)
{
    if (!world) return ESP_ERR_INVALID_ARG;
    esp_err_t err = tarantula_storage_init();
    if (err != ESP_OK) return err;

    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    tarantula_save_blob_t *blob = calloc(1, sizeof(tarantula_save_blob_t));
    if (!blob) {
        nvs_close(h);
        return ESP_ERR_NO_MEM;
    }

    world->save_seq++;
    tarantula_save_encode(world, blob);
    const char *target_key = (world->save_seq & 1u) ? KEY_SLOT_A : KEY_SLOT_B;

    err = nvs_set_blob(h, target_key, blob, sizeof(*blob));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    free(blob);
    nvs_close(h);
    return err;
}

esp_err_t tarantula_storage_load_wifi_list(tarantula_wifi_list_t *out_list)
{
    if (!out_list) return ESP_ERR_INVALID_ARG;
    tarantula_wifi_list_init(out_list);
    esp_err_t err = tarantula_storage_init();
    if (err != ESP_OK) return err;

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return ESP_OK;

    size_t len = sizeof(*out_list);
    if (nvs_get_blob(h, KEY_WIFI_LIST, out_list, &len) == ESP_OK &&
        len == sizeof(*out_list) && tarantula_wifi_list_validate(out_list)) {
        nvs_close(h);
        return ESP_OK;
    }

    /* Transparent migration from legacy single-SSID keys if present */
    tarantula_wifi_list_init(out_list);
    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    size_t sl = sizeof(ssid);
    if (nvs_get_str(h, KEY_WIFI_SSID, ssid, &sl) == ESP_OK && ssid[0] != '\0') {
        size_t pl = sizeof(pass);
        if (nvs_get_str(h, KEY_WIFI_PASS, pass, &pl) != ESP_OK) pass[0] = '\0';
        tarantula_wifi_list_upsert(out_list, ssid, pass);
    }
    memset(pass, 0, sizeof(pass));
    nvs_close(h);
    return ESP_OK;
}

esp_err_t tarantula_storage_save_wifi_list(const tarantula_wifi_list_t *list)
{
    if (!list || !tarantula_wifi_list_validate(list)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = tarantula_storage_init();
    if (err != ESP_OK) return err;

    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_blob(h, KEY_WIFI_LIST, list, sizeof(*list));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t tarantula_storage_save_wifi(const char *ssid, const char *password)
{
    if (!ssid || !ssid[0]) return ESP_ERR_INVALID_ARG;
    tarantula_wifi_list_t list;
    esp_err_t err = tarantula_storage_load_wifi_list(&list);
    if (err != ESP_OK) return err;
    tarantula_wifi_list_upsert(&list, ssid, password ? password : "");
    err = tarantula_storage_save_wifi_list(&list);
    memset(&list, 0, sizeof(list));
    return err;
}

bool tarantula_storage_load_wifi(char *out_ssid, size_t ssid_len,
                                 char *out_password, size_t pass_len)
{
    if (!out_ssid || ssid_len == 0) return false;
    out_ssid[0] = '\0';
    if (out_password && pass_len > 0) out_password[0] = '\0';

    tarantula_wifi_list_t list;
    if (tarantula_storage_load_wifi_list(&list) != ESP_OK || list.count == 0u) {
        memset(&list, 0, sizeof(list));
        return false;
    }

    size_t sl = strnlen(list.items[0].ssid, ssid_len - 1u);
    memcpy(out_ssid, list.items[0].ssid, sl);
    out_ssid[sl] = '\0';
    if (out_password && pass_len > 0) {
        size_t pl = strnlen(list.items[0].password, pass_len - 1u);
        memcpy(out_password, list.items[0].password, pl);
        out_password[pl] = '\0';
    }
    memset(&list, 0, sizeof(list));
    return out_ssid[0] != '\0';
}

esp_err_t tarantula_storage_clear_wifi(void)
{
    esp_err_t err = tarantula_storage_init();
    if (err != ESP_OK) return err;
    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_erase_key(h, KEY_WIFI_LIST);
    nvs_erase_key(h, KEY_WIFI_SSID);
    nvs_erase_key(h, KEY_WIFI_PASS);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}
