#pragma once

#include "tarantula_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HUD_AUTO_HIDE_MS   4000u
#define MEDALLION_COUNT    6

typedef enum {
    PAGE_STARTER_SELECT = 0, // P1: 首次开局选卵
    PAGE_HOME_IDLE,          // P2: 平时纯净生态页（UI隐藏）
    PAGE_FLOATING_HUD,       // P3: 悬浮 6 圆章 + 弧形二级饵料气泡
    PAGE_SPIDER_SWITCH,      // 四蛛栖位切换与图鉴（第4圆章直达）
    PAGE_RELICS,             // 专属遗物珍藏册 (48件, 8子页，第5圆章直达)
    PAGE_JOURNAL_STATUS,     // 手账① · 个体状态与蜕皮条件
    PAGE_JOURNAL_SETTINGS,   // 手账② · 气候与省电设置
    PAGE_TRAVEL_REPORT,      // 归途见闻明信片弹窗
    PAGE_BLUFI_SETUP,        // BLUFI 蓝牙配网页
} ui_page_t;

typedef enum {
    SUB_TRAY_NONE = 0,
    SUB_TRAY_FEEDER,         // 4 种活虫弧形气泡
    SUB_TRAY_TRAVEL,         // 4 档番茄倒计时 (5/10/15/20 分钟)
} hud_sub_tray_t;

typedef enum {
    MEDALLION_FEED = 0,
    MEDALLION_MIST,
    MEDALLION_TRAVEL,
    MEDALLION_HABITAT,
    MEDALLION_RELICS,
    MEDALLION_JOURNAL,
} medallion_id_t;

typedef enum {
    KEY_IN_UP_CLICK = 0,
    KEY_IN_DOWN_CLICK,
    KEY_IN_OK_CLICK,
    KEY_IN_UP_DOUBLE,
    KEY_IN_DOWN_DOUBLE,
    KEY_IN_UP_LONG,
    KEY_IN_DOWN_LONG,
    KEY_IN_OK_LONG,
    KEY_IN_OTHER,
} ui_key_input_t;

typedef struct {
    uint32_t last_release_ms[3];
    uint32_t swallow_hw_double_until_ms[3];
    uint8_t  second_tap_active[3];
    uint8_t  last_was_long[3];
} key_dbl_tracker_t;

typedef enum {
    UI_EFFECT_NONE = 0,
    UI_EFFECT_SAVE_NOW,
    UI_EFFECT_SFX_CLICK,
    UI_EFFECT_SFX_FEED,
    UI_EFFECT_SFX_MIST,
    UI_EFFECT_SFX_TRAVEL_GO,
    UI_EFFECT_SFX_RETURN,
    UI_EFFECT_SFX_MOLT,
    UI_EFFECT_NET_SYNC_NOW,
    UI_EFFECT_ENTER_BLUFI,
    UI_EFFECT_EXIT_BLUFI,
    UI_EFFECT_BLUFI_RECONNECT,
    UI_EFFECT_BLUFI_CLEAR_WIFI,
    UI_EFFECT_APPLY_BRIGHTNESS,
} ui_effect_t;

typedef struct {
    ui_page_t page;
    bool display_off;
    uint8_t starter_idx;         // 0..2 on P1
    uint8_t medallion_idx;       // 0..4 on P3
    hud_sub_tray_t sub_tray;
    uint8_t feeder_idx;          // 0..3
    uint8_t pack_idx;            // 0..2
    uint32_t hud_idle_ms;
    uint8_t codex_cursor;        // 0..3 on P7
    uint8_t treasure_page;       // 0..7 (6 items per page)
    uint8_t treasure_cursor;     // 0..5 inside treasure_page
    uint8_t settings_cursor;     // 0..4 on P9
    uint8_t show_pose_preview;   // toggled on P6 OK
    uint8_t prev_active_act;     // tracks feed-end transition for molt hint toast
    travel_return_report_t last_report;
    char toast_msg[64];
    uint32_t toast_ms;
} tarantula_ui_state_t;

void tarantula_ui_state_init(tarantula_ui_state_t *ui, const tarantula_world_t *w);
/* btn: 0=UP, 1=DOWN, 2=OK; ev: 0=PRESS, 1=CLICK, 2=DOUBLE, 3=LONG, 4=RELEASE */
ui_key_input_t tarantula_decode_btn_event(key_dbl_tracker_t *trk, uint8_t btn, uint8_t ev, uint32_t now_ms);
ui_effect_t tarantula_ui_handle_key(tarantula_ui_state_t *ui, tarantula_world_t *w,
                                    ui_key_input_t key, int64_t now_unix);
void tarantula_ui_tick_ms(tarantula_ui_state_t *ui, const tarantula_world_t *w, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif
