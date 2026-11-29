#include "tarantula_input.h"

#include <stdio.h>
#include <string.h>

#define SETTINGS_ROW_COUNT 5u
#define TREASURE_PAGE_COUNT 4u
#define TREASURES_PER_PAGE 6u

static void set_toast(tarantula_ui_state_t *ui, const char *msg)
{
    snprintf(ui->toast_msg, sizeof(ui->toast_msg), "%s", msg ? msg : "");
    ui->toast_ms = msg && msg[0] ? 2200u : 0u;
}

void tarantula_ui_state_init(tarantula_ui_state_t *ui, const tarantula_world_t *w)
{
    if (!ui) return;
    memset(ui, 0, sizeof(*ui));
    if (w && w->first_boot_done) {
        ui->page = PAGE_HOME_IDLE;
        ui->starter_idx = w->active_slot < TARANTULA_SLOT_COUNT ? w->active_slot : 0u;
    } else {
        ui->page = PAGE_STARTER_SELECT;
        ui->starter_idx = 1u;
    }
}

static ui_effect_t handle_starter_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    if (key == KEY_IN_UP_CLICK) {
        ui->starter_idx = (uint8_t)((ui->starter_idx + TARANTULA_SLOT_COUNT - 1u) % TARANTULA_SLOT_COUNT);
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_DOWN_CLICK) {
        ui->starter_idx = (uint8_t)((ui->starter_idx + 1u) % TARANTULA_SLOT_COUNT);
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_OK_CLICK || key == KEY_IN_OK_LONG) {
        tarantula_hatch_slot(w, ui->starter_idx);
        ui->page = PAGE_HOME_IDLE;
        return UI_EFFECT_SAVE_NOW;
    }
    return UI_EFFECT_NONE;
}

static bool is_active_cinematic(const spider_slot_t *s)
{
    return s->activity == ACT_FEED_HUNT || s->activity == ACT_FEED_EAT ||
           s->activity == ACT_MOLT_PREP_NEST || s->activity == ACT_MOLT_ON_BACK ||
           s->activity == ACT_MOLT_REVEAL;
}

static ui_effect_t handle_home_interact(tarantula_ui_state_t *ui, tarantula_world_t *w)
{
    spider_slot_t *s = &w->slots[w->active_slot];
    if (s->activity == ACT_TRAVEL_RETURN_WAIT) {
        if (tarantula_claim_travel_return(w, w->active_slot, &ui->last_report)) {
            ui->page = PAGE_TRAVEL_REPORT;
            return UI_EFFECT_SFX_RETURN;
        }
    }
    if (s->activity == ACT_TRAVEL_AWAY) {
        int next = tarantula_find_next_home_slot(w, w->active_slot);
        if (next >= 0) {
            w->active_slot = (uint8_t)next;
            return UI_EFFECT_SFX_CLICK;
        }
        set_toast(ui, "三只都去森林远行啦");
        return UI_EFFECT_SFX_CLICK;
    }
    tarantula_interact_slot(w, w->active_slot);
    return UI_EFFECT_SFX_CLICK;
}

static ui_effect_t handle_home_idle_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    spider_slot_t *s = &w->slots[w->active_slot];

    /* UP short press: interact directly with the spider (or claim postcard / hatch egg) */
    if (key == KEY_IN_UP_CLICK || key == KEY_IN_OK_CLICK) {
        return handle_home_interact(ui, w);
    }

    /* DOWN short press: open bottom floating HUD (UP/DOWN then select medallions) */
    if (key == KEY_IN_DOWN_CLICK) {
        if (is_active_cinematic(s)) {
            return UI_EFFECT_NONE;
        }
        ui->page = PAGE_FLOATING_HUD;
        ui->sub_tray = SUB_TRAY_NONE;
        ui->hud_idle_ms = 0;
        return UI_EFFECT_SFX_CLICK;
    }

    /* UP long press: quick-open 3-Spider Switch panel */
    if (key == KEY_IN_UP_LONG) {
        if (is_active_cinematic(s)) {
            return UI_EFFECT_NONE;
        }
        ui->codex_cursor = w->active_slot < TARANTULA_SLOT_COUNT ? w->active_slot : 0u;
        ui->page = PAGE_SPIDER_SWITCH;
        return UI_EFFECT_SFX_CLICK;
    }

    /* DOWN long press: quick-open Relics album */
    if (key == KEY_IN_DOWN_LONG) {
        if (is_active_cinematic(s)) {
            return UI_EFFECT_NONE;
        }
        ui->page = PAGE_RELICS;
        return UI_EFFECT_SFX_CLICK;
    }

    /* OK long press: open Journal Status & Settings */
    if (key == KEY_IN_OK_LONG) {
        if (is_active_cinematic(s)) {
            return UI_EFFECT_NONE;
        }
        ui->page = PAGE_JOURNAL_STATUS;
        return UI_EFFECT_SFX_CLICK;
    }
    return UI_EFFECT_NONE;
}

static ui_effect_t handle_floating_hud_key(tarantula_ui_state_t *ui, tarantula_world_t *w,
                                           ui_key_input_t key, int64_t now_unix)
{
    ui->hud_idle_ms = 0;
    if (key == KEY_IN_OK_LONG) {
        ui->sub_tray = SUB_TRAY_NONE;
        ui->page = PAGE_HOME_IDLE;
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_UP_LONG || key == KEY_IN_DOWN_LONG) {
        if (ui->sub_tray != SUB_TRAY_NONE) {
            ui->sub_tray = SUB_TRAY_NONE;
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_UP_LONG) {
            ui->codex_cursor = w->active_slot < TARANTULA_SLOT_COUNT ? w->active_slot : 0u;
            ui->page = PAGE_SPIDER_SWITCH;
        } else {
            ui->page = PAGE_RELICS;
        }
        return UI_EFFECT_SFX_CLICK;
    }

    if (ui->sub_tray == SUB_TRAY_FEEDER) {
        if (key == KEY_IN_UP_CLICK) {
            ui->feeder_idx = (uint8_t)((ui->feeder_idx + TARANTULA_FEEDER_COUNT - 1u) % TARANTULA_FEEDER_COUNT);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            ui->feeder_idx = (uint8_t)((ui->feeder_idx + 1u) % TARANTULA_FEEDER_COUNT);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_OK_CLICK) {
            if (tarantula_feed_slot(w, w->active_slot, (feeder_type_t)ui->feeder_idx)) {
                ui->sub_tray = SUB_TRAY_NONE;
                ui->page = PAGE_HOME_IDLE;
                return UI_EFFECT_SFX_FEED;
            }
            set_toast(ui, "现在还不能投喂哦");
            return UI_EFFECT_SFX_CLICK;
        }
        return UI_EFFECT_NONE;
    }

    if (ui->sub_tray == SUB_TRAY_TRAVEL) {
        if (key == KEY_IN_UP_CLICK) {
            ui->pack_idx = (uint8_t)((ui->pack_idx + TRAVEL_DUR_COUNT - 1u) % TRAVEL_DUR_COUNT);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            ui->pack_idx = (uint8_t)((ui->pack_idx + 1u) % TRAVEL_DUR_COUNT);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_OK_CLICK) {
            if (tarantula_depart_travel(w, w->active_slot, (travel_pack_t)ui->pack_idx, now_unix)) {
                uint8_t mins = (uint8_t)((ui->pack_idx + 1u) * 5u);
                snprintf(ui->toast_msg, sizeof(ui->toast_msg), "番茄远行 %u 分钟开始", (unsigned)mins);
                ui->toast_ms = 2200u;
                ui->sub_tray = SUB_TRAY_NONE;
                ui->page = PAGE_HOME_IDLE;
                return UI_EFFECT_SFX_TRAVEL_GO;
            }
            set_toast(ui, "当前忙碌中，稍后再出发");
            return UI_EFFECT_SFX_CLICK;
        }
        return UI_EFFECT_NONE;
    }

    if (key == KEY_IN_UP_CLICK) {
        ui->medallion_idx = (uint8_t)((ui->medallion_idx + MEDALLION_COUNT - 1u) % MEDALLION_COUNT);
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_DOWN_CLICK) {
        ui->medallion_idx = (uint8_t)((ui->medallion_idx + 1u) % MEDALLION_COUNT);
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_OK_CLICK) {
        spider_slot_t *s = &w->slots[w->active_slot];
        switch ((medallion_id_t)ui->medallion_idx) {
        case MEDALLION_FEED:
            if (s->activity == ACT_TRAVEL_AWAY) {
                set_toast(ui, "蜘蛛正在旅行，先切去别窝");
                return UI_EFFECT_SFX_CLICK;
            }
            if (s->stage == STAGE_EGG) {
                tarantula_hatch_slot(w, w->active_slot);
                ui->page = PAGE_HOME_IDLE;
                return UI_EFFECT_SAVE_NOW;
            }
            ui->sub_tray = SUB_TRAY_FEEDER;
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_MIST:
            if (tarantula_mist_slot(w, w->active_slot)) {
                ui->page = PAGE_HOME_IDLE;
                return UI_EFFECT_SFX_MIST;
            }
            set_toast(ui, "出门远行中，回来再喷雾");
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_TRAVEL:
            if (s->activity == ACT_TRAVEL_RETURN_WAIT) {
                if (tarantula_claim_travel_return(w, w->active_slot, &ui->last_report)) {
                    ui->page = PAGE_TRAVEL_REPORT;
                    return UI_EFFECT_SFX_RETURN;
                }
            }
            if (s->activity == ACT_TRAVEL_AWAY) {
                set_toast(ui, "正在番茄远行倒计时中");
                return UI_EFFECT_SFX_CLICK;
            }
            if (s->stage == STAGE_EGG) {
                set_toast(ui, "先轻触卵囊孵化小蛛吧");
                return UI_EFFECT_SFX_CLICK;
            }
            if (s->hunger < 25) {
                set_toast(ui, "肚子有点饿，先喂点虫吧");
                return UI_EFFECT_SFX_CLICK;
            }
            ui->sub_tray = SUB_TRAY_TRAVEL;
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_HABITAT:
            ui->codex_cursor = w->active_slot < TARANTULA_SLOT_COUNT ? w->active_slot : 0u;
            ui->page = PAGE_SPIDER_SWITCH;
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_RELICS:
            ui->page = PAGE_RELICS;
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_JOURNAL:
            ui->page = PAGE_JOURNAL_STATUS;
            return UI_EFFECT_SFX_CLICK;
        }
    }
    return UI_EFFECT_NONE;
}

static ui_effect_t handle_spider_switch_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    if (key == KEY_IN_OK_LONG || key == KEY_IN_UP_LONG || key == KEY_IN_DOWN_LONG) {
        ui->page = PAGE_HOME_IDLE;
        return UI_EFFECT_SAVE_NOW;
    }
    if (key == KEY_IN_UP_CLICK) {
        ui->codex_cursor = (uint8_t)((ui->codex_cursor + TARANTULA_SLOT_COUNT - 1u) % TARANTULA_SLOT_COUNT);
        w->active_slot = ui->codex_cursor;
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_DOWN_CLICK) {
        ui->codex_cursor = (uint8_t)((ui->codex_cursor + 1u) % TARANTULA_SLOT_COUNT);
        w->active_slot = ui->codex_cursor;
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_OK_CLICK) {
        w->active_slot = ui->codex_cursor;
        spider_slot_t *sel = &w->slots[ui->codex_cursor];
        if (sel->stage == STAGE_EGG) {
            tarantula_hatch_slot(w, ui->codex_cursor);
            ui->page = PAGE_HOME_IDLE;
            set_toast(ui, "小毛足蛛破卵而出!");
            return UI_EFFECT_SAVE_NOW;
        }
        if (sel->activity == ACT_TRAVEL_RETURN_WAIT) {
            if (tarantula_claim_travel_return(w, ui->codex_cursor, &ui->last_report)) {
                ui->page = PAGE_TRAVEL_REPORT;
                return UI_EFFECT_SFX_RETURN;
            }
        }
        ui->page = PAGE_HOME_IDLE;
        return UI_EFFECT_SAVE_NOW;
    }
    return UI_EFFECT_NONE;
}

static ui_effect_t handle_relics_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    if (key == KEY_IN_OK_LONG) {
        ui->page = PAGE_HOME_IDLE;
        return UI_EFFECT_SAVE_NOW;
    }
    if (key == KEY_IN_UP_LONG) {
        ui->treasure_page = (uint8_t)((ui->treasure_page + TREASURE_PAGE_COUNT - 1u) % TREASURE_PAGE_COUNT);
        ui->treasure_cursor = 0u;
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_DOWN_LONG) {
        ui->treasure_page = (uint8_t)((ui->treasure_page + 1u) % TREASURE_PAGE_COUNT);
        ui->treasure_cursor = 0u;
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_UP_CLICK) {
        if (ui->treasure_cursor > 0u) {
            ui->treasure_cursor--;
        } else {
            ui->treasure_page = (uint8_t)((ui->treasure_page + TREASURE_PAGE_COUNT - 1u) % TREASURE_PAGE_COUNT);
            ui->treasure_cursor = TREASURES_PER_PAGE - 1u;
        }
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_DOWN_CLICK) {
        if (ui->treasure_cursor + 1u < TREASURES_PER_PAGE) {
            ui->treasure_cursor++;
        } else {
            ui->treasure_page = (uint8_t)((ui->treasure_page + 1u) % TREASURE_PAGE_COUNT);
            ui->treasure_cursor = 0u;
        }
        return UI_EFFECT_SFX_CLICK;
    }
    if (key == KEY_IN_OK_CLICK) {
        uint8_t tid = (uint8_t)(ui->treasure_page * TREASURES_PER_PAGE + ui->treasure_cursor);
        if ((w->owned_treasures_mask & (1u << tid)) == 0u) {
            set_toast(ui, "尚未收集到这件森林奇物");
        } else if (w->slots[w->active_slot].ornament_id == (int8_t)tid) {
            tarantula_set_ornament(w, w->active_slot, -1);
            set_toast(ui, "已收起该栖位摆件");
            return UI_EFFECT_SAVE_NOW;
        } else {
            tarantula_set_ornament(w, w->active_slot, (int8_t)tid);
            set_toast(ui, "已摆放到当前栖位树皮");
            return UI_EFFECT_SAVE_NOW;
        }
        return UI_EFFECT_SFX_CLICK;
    }
    return UI_EFFECT_NONE;
}

static ui_effect_t handle_journal_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    if (key == KEY_IN_UP_LONG || key == KEY_IN_DOWN_LONG) {
        if (ui->page == PAGE_JOURNAL_STATUS) {
            ui->page = PAGE_JOURNAL_SETTINGS;
            ui->settings_cursor = 0u;
        } else {
            ui->page = PAGE_JOURNAL_STATUS;
        }
        return UI_EFFECT_SFX_CLICK;
    }

    switch (ui->page) {
    case PAGE_JOURNAL_STATUS:
        if (key == KEY_IN_UP_CLICK) {
            ui->page = PAGE_JOURNAL_SETTINGS;
            ui->settings_cursor = SETTINGS_ROW_COUNT - 1u;
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            ui->page = PAGE_JOURNAL_SETTINGS;
            ui->settings_cursor = 0u;
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_OK_CLICK) {
            ui->page = PAGE_HOME_IDLE;
            return UI_EFFECT_SAVE_NOW;
        }
        if (key == KEY_IN_OK_LONG) {
            spider_slot_t *s = &w->slots[w->active_slot];
            if (s->stage == STAGE_EGG) {
                tarantula_hatch_slot(w, w->active_slot);
                ui->page = PAGE_HOME_IDLE;
                set_toast(ui, "小毛足蛛破卵而出!");
                return UI_EFFECT_SAVE_NOW;
            }
            if (s->stage >= STAGE_ADULT) {
                ui->page = PAGE_HOME_IDLE;
                return UI_EFFECT_SAVE_NOW;
            }
            if (tarantula_trigger_molt(w, w->active_slot)) {
                ui->page = PAGE_HOME_IDLE;
                set_toast(ui, "开始铺丝蜕皮!");
                return UI_EFFECT_SFX_MOLT;
            }
            set_toast(ui, "当前忙碌中，稍后再蜕皮");
            return UI_EFFECT_SFX_CLICK;
        }
        break;

    case PAGE_JOURNAL_SETTINGS:
        if (key == KEY_IN_OK_LONG) {
            ui->page = PAGE_HOME_IDLE;
            return UI_EFFECT_SAVE_NOW;
        }
        if (key == KEY_IN_UP_CLICK) {
            if (ui->settings_cursor > 0u) {
                ui->settings_cursor--;
            } else {
                ui->page = PAGE_JOURNAL_STATUS;
            }
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            if (ui->settings_cursor + 1u < SETTINGS_ROW_COUNT) {
                ui->settings_cursor++;
            } else {
                ui->page = PAGE_JOURNAL_STATUS;
            }
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_OK_CLICK) {
            switch (ui->settings_cursor) {
            case 0:
                return UI_EFFECT_NET_SYNC_NOW;
            case 1:
                ui->page = PAGE_BLUFI_SETUP;
                return UI_EFFECT_ENTER_BLUFI;
            case 2:
                w->screen_timeout_mode = (uint8_t)((w->screen_timeout_mode + 1u) % 3u);
                return UI_EFFECT_SAVE_NOW;
            case 3:
                w->brightness_level = (uint8_t)((w->brightness_level + 1u) % 3u);
                return UI_EFFECT_APPLY_BRIGHTNESS;
            case 4:
                w->sound_enabled = (uint8_t)!w->sound_enabled;
                return UI_EFFECT_SAVE_NOW;
            }
        }
        break;

    default:
        break;
    }
    return UI_EFFECT_NONE;
}

ui_effect_t tarantula_ui_handle_key(tarantula_ui_state_t *ui, tarantula_world_t *w,
                                    ui_key_input_t key, int64_t now_unix)
{
    if (!ui || !w || key == KEY_IN_OTHER) return UI_EFFECT_NONE;

    if (ui->display_off) {
        ui->display_off = false;
        return UI_EFFECT_APPLY_BRIGHTNESS;
    }

    switch (ui->page) {
    case PAGE_STARTER_SELECT:
        return handle_starter_key(ui, w, key);
    case PAGE_HOME_IDLE:
        return handle_home_idle_key(ui, w, key);
    case PAGE_FLOATING_HUD:
        return handle_floating_hud_key(ui, w, key, now_unix);
    case PAGE_SPIDER_SWITCH:
        return handle_spider_switch_key(ui, w, key);
    case PAGE_RELICS:
        return handle_relics_key(ui, w, key);
    case PAGE_JOURNAL_STATUS:
    case PAGE_JOURNAL_SETTINGS:
        return handle_journal_key(ui, w, key);
    case PAGE_TRAVEL_REPORT:
        if (key == KEY_IN_OK_CLICK || key == KEY_IN_OK_LONG) {
            ui->page = PAGE_HOME_IDLE;
            return UI_EFFECT_SAVE_NOW;
        }
        return UI_EFFECT_NONE;
    case PAGE_BLUFI_SETUP:
        if (key == KEY_IN_OK_LONG) {
            ui->page = PAGE_JOURNAL_SETTINGS;
            return UI_EFFECT_EXIT_BLUFI;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            return UI_EFFECT_BLUFI_CLEAR_WIFI;
        }
        if (key == KEY_IN_OK_CLICK) {
            return UI_EFFECT_BLUFI_RECONNECT;
        }
        return UI_EFFECT_NONE;
    }
    return UI_EFFECT_NONE;
}

void tarantula_ui_tick_ms(tarantula_ui_state_t *ui, const tarantula_world_t *w, uint32_t dt_ms)
{
    if (!ui) return;
    if (ui->toast_ms > 0u) {
        ui->toast_ms = (ui->toast_ms > dt_ms) ? (ui->toast_ms - dt_ms) : 0u;
        if (ui->toast_ms == 0u) {
            ui->toast_msg[0] = '\0';
        }
    }
    if (ui->page == PAGE_FLOATING_HUD && !ui->display_off) {
        ui->hud_idle_ms += dt_ms;
        if (ui->hud_idle_ms >= HUD_AUTO_HIDE_MS) {
            ui->hud_idle_ms = 0u;
            ui->sub_tray = SUB_TRAY_NONE;
            ui->page = PAGE_HOME_IDLE;
        }
    }
    if (w && w->active_slot < TARANTULA_SLOT_COUNT) {
        ui->prev_active_act = w->slots[w->active_slot].activity;
    }
}
