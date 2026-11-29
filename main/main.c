/* 《毛足蛛 · 丝绒小窝》(Tarantula Velvet Den) —— 主入口、按键守卫、息屏省电与任务调度 */
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "key_guard.h"
#include "tarantula_anim.h"
#include "tarantula_input.h"
#include "tarantula_net.h"
#include "tarantula_sfx.h"
#include "tarantula_state.h"
#include "tarantula_storage.h"
#include "tarantula_ui.h"

#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include <time.h>

static const char *TAG = "tarantula_main";

#define INPUT_QUEUE_DEPTH   12
#define KEY_GUARD_MAX_US    (10LL * 1000 * 1000)
#define ANIM_TICK_MS        33u
#define SAVE_PERIOD_SEC     60u
#define NET_SYNC_PERIOD_SEC (30u * 60u)
#define DIM_DELAY_1MIN_MS   30000u
#define DIM_DELAY_3MIN_MS   60000u

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static tarantula_world_t s_world;
static tarantula_ui_state_t s_ui;
static spider_anim_ctx_t s_anim;

static QueueHandle_t s_input_queue;
static TaskHandle_t s_app_task;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

static uint32_t s_idle_ms;
static bool s_dimmed;
static bool s_panel_off;
static uint32_t s_sec_accum_ms;
static uint32_t s_save_sec;
static uint32_t s_net_sec;
static int s_cached_soc = -1;
static bool s_dirty_save;

static uint8_t target_brightness_pct(void)
{
    switch (s_world.brightness_level) {
    case 0:  return 30;
    case 2:  return 90;
    default: return 60;
    }
}

static uint32_t dim_delay_ms(void)
{
    switch (s_world.screen_timeout_mode) {
    case SCREEN_TIMEOUT_1MIN:   return DIM_DELAY_1MIN_MS;
    case SCREEN_TIMEOUT_3MIN:   return DIM_DELAY_3MIN_MS;
    case SCREEN_TIMEOUT_ALWAYS: return 0u;
    default:                    return DIM_DELAY_3MIN_MS;
    }
}

static uint32_t disoff_timeout_ms(void)
{
    switch (s_world.screen_timeout_mode) {
    case SCREEN_TIMEOUT_1MIN:   return 60000u;
    case SCREEN_TIMEOUT_3MIN:   return 180000u;
    case SCREEN_TIMEOUT_ALWAYS: return 0u;
    default:                    return 180000u;
    }
}

static void apply_screen_power(bool wake_now)
{
    if (wake_now) {
        s_idle_ms = 0;
        if (s_panel_off || s_ui.display_off) {
            s_panel_off = false;
            s_ui.display_off = false;
            tarantula_ui_set_paused(false);
            if (bsp_lvgl_lock(500)) {
                esp_lcd_panel_handle_t panel = bsp_display_panel();
                if (panel) esp_lcd_panel_disp_on_off(panel, true);
                lv_obj_t *scr = lv_screen_active();
                if (scr) lv_obj_invalidate(scr);
                bsp_lvgl_unlock();
            }
            tarantula_sfx_wake();
        }
        s_dimmed = false;
        bsp_display_backlight(target_brightness_pct());
        return;
    }

    uint32_t off_ms = disoff_timeout_ms();
    uint32_t dim_ms = dim_delay_ms();
    if (off_ms == 0u || s_ui.page == PAGE_BLUFI_SETUP) {
        if (s_dimmed) {
            s_dimmed = false;
            bsp_display_backlight(target_brightness_pct());
        }
        return;
    }

    if (!s_panel_off && s_idle_ms >= off_ms) {
        s_panel_off = true;
        s_ui.display_off = true;
        s_dimmed = false;
        tarantula_ui_set_paused(true);
        bsp_display_backlight(0);
        if (bsp_lvgl_lock(500)) {
            esp_lcd_panel_handle_t panel = bsp_display_panel();
            if (panel) esp_lcd_panel_disp_on_off(panel, false);
            bsp_lvgl_unlock();
        }
        tarantula_sfx_sleep();
    } else if (!s_panel_off && !s_dimmed && dim_ms > 0u && s_idle_ms >= dim_ms) {
        s_dimmed = true;
        uint8_t dim = target_brightness_pct() / 4u;
        bsp_display_backlight(dim < 8u ? 8u : dim);
    }
}

static ui_key_input_t map_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (ev == BSP_BTN_LONG) {
        if (btn == BSP_BTN_UP) return KEY_IN_UP_LONG;
        if (btn == BSP_BTN_DOWN) return KEY_IN_DOWN_LONG;
        if (btn == BSP_BTN_OK) return KEY_IN_OK_LONG;
        return KEY_IN_OTHER;
    }
    if (ev != BSP_BTN_CLICK) return KEY_IN_OTHER;
    if (btn == BSP_BTN_UP) return KEY_IN_UP_CLICK;
    if (btn == BSP_BTN_DOWN) return KEY_IN_DOWN_CLICK;
    if (btn == BSP_BTN_OK) return KEY_IN_OK_CLICK;
    return KEY_IN_OTHER;
}

static void handle_effect(ui_effect_t eff)
{
    switch (eff) {
    case UI_EFFECT_SFX_CLICK:
        tarantula_sfx_play(SFX_CLICK);
        break;
    case UI_EFFECT_SFX_FEED:
        tarantula_sfx_play(SFX_FEED);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_MIST:
        tarantula_sfx_play(SFX_MIST);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_TRAVEL_GO:
        tarantula_sfx_play(SFX_TRAVEL_GO);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_RETURN:
        tarantula_sfx_play(SFX_RETURN);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_MOLT:
        tarantula_sfx_play(SFX_MOLT);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SAVE_NOW:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_sfx_set_enabled(s_world.sound_enabled != 0u);
        s_dirty_save = true;
        break;
    case UI_EFFECT_APPLY_BRIGHTNESS:
        tarantula_sfx_play(SFX_CLICK);
        apply_screen_power(true);
        s_dirty_save = true;
        break;
    case UI_EFFECT_NET_SYNC_NOW:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_net_request_sync();
        break;
    case UI_EFFECT_ENTER_BLUFI:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_net_enter_blufi();
        break;
    case UI_EFFECT_EXIT_BLUFI:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_net_exit_blufi();
        tarantula_net_request_sync();
        s_dirty_save = true;
        break;
    case UI_EFFECT_BLUFI_RECONNECT:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_net_blufi_reconnect();
        break;
    case UI_EFFECT_BLUFI_CLEAR_WIFI:
        tarantula_sfx_play(SFX_CLICK);
        tarantula_net_blufi_clear_wifi();
        break;
    default:
        break;
    }
}

static void app_task(void *arg)
{
    (void)arg;
    input_event_t ev;
    uint32_t last_tick_ms = (uint32_t)(esp_timer_get_time() / 1000LL);

    for (;;) {
        bool got_key = (xQueueReceive(s_input_queue, &ev, pdMS_TO_TICKS(ANIM_TICK_MS)) == pdTRUE);
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        uint32_t dt_ms = now_ms - last_tick_ms;
        if (dt_ms > 250u) dt_ms = ANIM_TICK_MS;
        last_tick_ms = now_ms;

        time_t unix_now = 0;
        time(&unix_now);
        int64_t now_unix = (unix_now > 1700000000LL) ? (int64_t)unix_now : 0;

        if (got_key) {
            ui_key_input_t kin = map_key(ev.btn, ev.event);
            if (kin != KEY_IN_OTHER) {
                bool was_off = s_panel_off || s_ui.display_off;
                ui_effect_t eff = tarantula_ui_handle_key(&s_ui, &s_world, kin, now_unix);
                apply_screen_power(true);
                if (!was_off) {
                    handle_effect(eff);
                }
            } else if ((s_panel_off || s_ui.display_off) && ev.event == BSP_BTN_DOUBLE) {
                apply_screen_power(true);
            }
        } else {
            s_idle_ms += dt_ms;
            apply_screen_power(false);
        }

        uint8_t prev_act = s_world.slots[s_world.active_slot].activity;
        tarantula_step_anim_ms(&s_world, dt_ms);
        uint8_t cur_act = s_world.slots[s_world.active_slot].activity;
        if (prev_act != cur_act) {
            if (cur_act == ACT_MOLT_REVEAL) {
                tarantula_sfx_play(SFX_MOLT);
            }
            if (cur_act == ACT_IDLE || cur_act == ACT_TRAVEL_AWAY) {
                s_dirty_save = true;
            }
        }

        tarantula_ui_tick_ms(&s_ui, &s_world, dt_ms);
        if (!s_ui.display_off && !s_dimmed) {
            tarantula_anim_step(&s_anim, &s_world.slots[s_world.active_slot], dt_ms);
        }

        bool need_dim_refresh = false;
        s_sec_accum_ms += dt_ms;
        if (s_sec_accum_ms >= 1000u) {
            s_sec_accum_ms -= 1000u;
            uint8_t old_active_act = s_world.slots[s_world.active_slot].activity;
            uint8_t old_min = s_world.minute;
            tarantula_tick_1s(&s_world, now_unix);
            if (old_active_act != ACT_TRAVEL_RETURN_WAIT &&
                s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_RETURN_WAIT) {
                /* Auto-wake display and chime when Pomodoro travel countdown finishes */
                apply_screen_power(true);
                tarantula_sfx_play(SFX_RETURN);
                s_dirty_save = true;
            }
            if (s_dimmed && !s_ui.display_off) {
                if (s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_AWAY ||
                    s_world.minute != old_min) {
                    need_dim_refresh = true;
                }
            }

            if ((s_save_sec % 10u) == 0u) {
                s_cached_soc = bsp_battery_soc();
            }
            s_save_sec++;
            if (s_dirty_save || s_save_sec >= SAVE_PERIOD_SEC) {
                s_dirty_save = false;
                s_save_sec = 0u;
                tarantula_storage_save(&s_world);
            }

            s_net_sec++;
            if (s_net_sec >= NET_SYNC_PERIOD_SEC) {
                s_net_sec = 0u;
                tarantula_net_request_sync();
            }
        }

        tarantula_net_status_t net_st;
        tarantula_net_get_status(&net_st);
        if (net_st.pending_apply) {
            if (net_st.synced_unix > 1700000000LL) {
                tarantula_on_sntp_synced(&s_world, net_st.synced_unix,
                                         net_st.synced_month, net_st.synced_hour, net_st.synced_minute);
            }
            if (net_st.weather_ok) {
                s_world.weather = net_st.synced_weather;
                s_world.temperature_c = net_st.synced_temp_c;
                s_world.weather_synced = 1u;
            }
            tarantula_net_clear_pending_apply();
            s_dirty_save = true;
            need_dim_refresh = true;
        }

        if (!s_ui.display_off && (!s_dimmed || need_dim_refresh) && bsp_lvgl_lock(120)) {
            tarantula_ui_render(&s_world, &s_ui, &s_anim, &net_st, s_cached_soc);
            bsp_lvgl_unlock();
        }
    }
}

/* Preserved key-wake contract: key_guard_consume MUST run before !s_input_ready */
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "唤醒键已松手，按键恢复响应");
        }
        return;
    }
    if (!s_input_ready || !s_input_queue) return;
    const input_event_t input = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &input, 0);
}

void app_main(void)
{
    ESP_LOGI(TAG, "《毛足蛛 · 丝绒小窝》启动");
    const uint32_t wake_causes = esp_sleep_get_wakeup_causes();
    if (wake_causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
    }

    bsp_i2c_init();
    tarantula_storage_init();

    if (!tarantula_storage_load(&s_world)) {
        tarantula_world_init(&s_world, esp_random());
        tarantula_storage_save(&s_world);
    } else {
        time_t now_t = 0;
        time(&now_t);
        tarantula_reconcile_poweroff(&s_world, now_t > 1700000000LL, (int64_t)now_t);
    }

    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "显示/LVGL 初始化失败 (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    bsp_display_backlight(target_brightness_pct());

    bsp_battery_init();
    s_cached_soc = bsp_battery_soc();
    tarantula_sfx_init();
    tarantula_sfx_set_enabled(s_world.sound_enabled != 0u);

    tarantula_ui_state_init(&s_ui, &s_world);
    tarantula_anim_init(&s_anim, &s_world.slots[s_world.active_slot]);

    if (bsp_lvgl_lock(1000)) {
        tarantula_ui_create(&s_world, &s_ui, &s_anim);
        bsp_lvgl_unlock();
    }

    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (s_input_queue && bsp_button_init(on_key, NULL) == ESP_OK) {
        if (s_key_guard.armed) {
            key_guard_sync_released(&s_key_guard, bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN);
        }
        s_input_ready = true;
    } else {
        ESP_LOGE(TAG, "按键初始化失败");
    }

    tarantula_net_init();
    /* Trigger one initial short SNTP+weather sync if Wi-Fi credentials were saved */
    tarantula_net_request_sync();

    ESP_LOGI(TAG, "Free heap=%lu, largest block=%lu",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    xTaskCreate(app_task, "tarantula_app", 5120, NULL, 5, &s_app_task);
}
