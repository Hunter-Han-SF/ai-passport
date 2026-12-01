#include "tarantula_input.h"

#include <stdio.h>
#include <string.h>

#define SETTINGS_ROW_COUNT 5u
#define TREASURE_PAGE_COUNT 8u
#define TREASURES_PER_PAGE 6u

static void set_toast(tarantula_ui_state_t *ui, const char *msg)
{
    snprintf(ui->toast_msg, sizeof(ui->toast_msg), "%s", msg ? msg : "");
    ui->toast_ms = msg && msg[0] ? 2200u : 0u;
}

static void show_feeder_hint_toast(tarantula_ui_state_t *ui, feeder_type_t f, bool confirmed)
{
    snprintf(ui->toast_msg, sizeof(ui->toast_msg), "%s%s · 饱食+%u 心情+%u",
             confirmed ? "投喂" : "",
             tarantula_feeder_name(f),
             (unsigned)tarantula_feeder_hunger_gain(f),
             (unsigned)tarantula_feeder_mood_gain(f));
    ui->toast_ms = 2200u;
}

static void show_travel_hint_toast(tarantula_ui_state_t *ui, travel_pack_t pack)
{
    static const char *const k_hints[TRAVEL_DUR_COUNT] = {
        "5分钟 · 森林散步",
        "10分钟 · 林间寻奇",
        "15分钟 · 稀有掉率↑",
        "20分钟 · 传说掉率↑↑",
    };
    set_toast(ui, k_hints[(uint8_t)pack < TRAVEL_DUR_COUNT ? (uint8_t)pack : 0u]);
}

static ui_effect_t quick_switch_spider(tarantula_ui_state_t *ui, tarantula_world_t *w, int delta)
{
    uint8_t step = (delta < 0) ? (uint8_t)(TARANTULA_SLOT_COUNT - 1u) : 1u;
    uint8_t next = (uint8_t)((w->active_slot + step) % TARANTULA_SLOT_COUNT);
    w->active_slot = next;
    ui->codex_cursor = next;
    ui->sub_tray = SUB_TRAY_NONE;
    if (ui->page == PAGE_FLOATING_HUD || ui->page == PAGE_SPIDER_SWITCH) {
        ui->page = PAGE_HOME_IDLE;
    }

    const spider_slot_t *s = &w->slots[next];
    if (s->revealed) {
        snprintf(ui->toast_msg, sizeof(ui->toast_msg), "切换：%s",
                 tarantula_species_meta((spider_species_t)s->species)->name);
    } else if (s->stage == STAGE_EGG) {
        snprintf(ui->toast_msg, sizeof(ui->toast_msg), "切换：%s · 待破卵",
                 tarantula_habitat_name(next));
    } else {
        snprintf(ui->toast_msg, sizeof(ui->toast_msg), "切换：%s · %s",
                 tarantula_habitat_name(next), tarantula_stage_name(s));
    }
    ui->toast_ms = 1800u;
    return UI_EFFECT_SAVE_NOW;
}

ui_key_input_t tarantula_decode_btn_event(key_dbl_tracker_t *trk, uint8_t btn, uint8_t ev, uint32_t now_ms)
{
    if (!trk || btn >= 3u) return KEY_IN_OTHER;

    if (ev == 0u) { /* PRESS */
        if (trk->last_release_ms[btn] > 0u &&
            (uint32_t)(now_ms - trk->last_release_ms[btn]) <= 200u &&
            !trk->last_was_long[btn]) {
            trk->second_tap_active[btn] = 1u;
        } else {
            trk->second_tap_active[btn] = 0u;
        }
        trk->last_was_long[btn] = 0u;
        return KEY_IN_OTHER;
    }
    if (ev == 3u) { /* LONG */
        trk->last_was_long[btn] = 1u;
        trk->second_tap_active[btn] = 0u;
        trk->last_release_ms[btn] = 0u;
        if (btn == 0u) return KEY_IN_UP_LONG;
        if (btn == 1u) return KEY_IN_DOWN_LONG;
        return KEY_IN_OK_LONG;
    }
    if (ev == 1u) { /* CLICK */
        trk->second_tap_active[btn] = 0u;
        trk->last_release_ms[btn] = 0u;
        if (btn == 0u) return KEY_IN_UP_CLICK;
        if (btn == 1u) return KEY_IN_DOWN_CLICK;
        return KEY_IN_OK_CLICK;
    }
    if (ev == 2u) { /* DOUBLE */
        trk->second_tap_active[btn] = 0u;
        trk->last_release_ms[btn] = 0u;
        if (trk->swallow_hw_double_until_ms[btn] > 0u &&
            (int32_t)(trk->swallow_hw_double_until_ms[btn] - now_ms) > 0) {
            trk->swallow_hw_double_until_ms[btn] = 0u;
            return KEY_IN_OTHER;
        }
        if (btn == 0u) return KEY_IN_UP_DOUBLE;
        if (btn == 1u) return KEY_IN_DOWN_DOUBLE;
        return KEY_IN_OK_CLICK;
    }
    if (ev == 4u) { /* RELEASE */
        if (trk->second_tap_active[btn] && !trk->last_was_long[btn]) {
            trk->second_tap_active[btn] = 0u;
            trk->last_release_ms[btn] = 0u;
            uint32_t until = now_ms + 260u;
            trk->swallow_hw_double_until_ms[btn] = until ? until : 1u;
            if (btn == 0u) return KEY_IN_UP_DOUBLE;
            if (btn == 1u) return KEY_IN_DOWN_DOUBLE;
            return KEY_IN_OTHER;
        }
        if (!trk->last_was_long[btn]) {
            trk->last_release_ms[btn] = now_ms ? now_ms : 1u;
        }
        return KEY_IN_OTHER;
    }
    return KEY_IN_OTHER;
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
        set_toast(ui, "四只都去森林远行啦");
        return UI_EFFECT_SFX_CLICK;
    }
    if (s->stage == STAGE_EGG) {
        bool is_jump = (s->species == SPIDER_SPECIES_JUMPING);
        tarantula_hatch_slot(w, w->active_slot);
        set_toast(ui, is_jump ? "黑丝绒跳蛛蹦出来啦!" : "小毛足蛛破卵而出!");
        return UI_EFFECT_SAVE_NOW;
    }
    uint8_t old_mood = s->mood;
    bool was_busy = is_active_cinematic(s) || s->activity == ACT_TRAVEL_DEPART;
    tarantula_interact_slot(w, w->active_slot);
    uint8_t gain = (s->mood > old_mood) ? (uint8_t)(s->mood - old_mood) : 0u;
    if (was_busy) {
        if (gain > 0u) {
            snprintf(ui->toast_msg, sizeof(ui->toast_msg), "轻声陪伴 · 心情+%u", (unsigned)gain);
            ui->toast_ms = 1800u;
        } else {
            set_toast(ui, "专心忙碌 · 心情已满");
        }
    } else if (gain > 0u) {
        snprintf(ui->toast_msg, sizeof(ui->toast_msg), "开心互动 · 心情+%u", (unsigned)gain);
        ui->toast_ms = 1800u;
    } else {
        set_toast(ui, "超开心 · 心情100%");
    }
    return UI_EFFECT_SAVE_NOW;
}

static ui_effect_t handle_home_idle_key(tarantula_ui_state_t *ui, tarantula_world_t *w, ui_key_input_t key)
{
    spider_slot_t *s = &w->slots[w->active_slot];

    /* Double-click UP / DOWN: quick-switch previous / next spider slot */
    if (key == KEY_IN_UP_DOUBLE) {
        return quick_switch_spider(ui, w, -1);
    }
    if (key == KEY_IN_DOWN_DOUBLE) {
        return quick_switch_spider(ui, w, +1);
    }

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
    if (key == KEY_IN_UP_DOUBLE) {
        return quick_switch_spider(ui, w, -1);
    }
    if (key == KEY_IN_DOWN_DOUBLE) {
        return quick_switch_spider(ui, w, +1);
    }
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
            show_feeder_hint_toast(ui, (feeder_type_t)ui->feeder_idx, false);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            ui->feeder_idx = (uint8_t)((ui->feeder_idx + 1u) % TARANTULA_FEEDER_COUNT);
            show_feeder_hint_toast(ui, (feeder_type_t)ui->feeder_idx, false);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_OK_CLICK) {
            if (tarantula_feed_slot(w, w->active_slot, (feeder_type_t)ui->feeder_idx)) {
                show_feeder_hint_toast(ui, (feeder_type_t)ui->feeder_idx, true);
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
            show_travel_hint_toast(ui, (travel_pack_t)ui->pack_idx);
            return UI_EFFECT_SFX_CLICK;
        }
        if (key == KEY_IN_DOWN_CLICK) {
            ui->pack_idx = (uint8_t)((ui->pack_idx + 1u) % TRAVEL_DUR_COUNT);
            show_travel_hint_toast(ui, (travel_pack_t)ui->pack_idx);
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
            show_feeder_hint_toast(ui, (feeder_type_t)ui->feeder_idx, false);
            return UI_EFFECT_SFX_CLICK;

        case MEDALLION_MIST:
            if (tarantula_mist_slot(w, w->active_slot)) {
                set_toast(ui, "水雾滋润 · 湿度+22 心情+6");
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
            show_travel_hint_toast(ui, (travel_pack_t)ui->pack_idx);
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
    if (key == KEY_IN_UP_DOUBLE) {
        return quick_switch_spider(ui, w, -1);
    }
    if (key == KEY_IN_DOWN_DOUBLE) {
        return quick_switch_spider(ui, w, +1);
    }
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
            bool is_jump = (sel->species == SPIDER_SPECIES_JUMPING);
            tarantula_hatch_slot(w, ui->codex_cursor);
            ui->page = PAGE_HOME_IDLE;
            set_toast(ui, is_jump ? "黑丝绒跳蛛蹦出来啦!" : "小毛足蛛破卵而出!");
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
    if (key == KEY_IN_UP_DOUBLE) {
        return quick_switch_spider(ui, w, -1);
    }
    if (key == KEY_IN_DOWN_DOUBLE) {
        return quick_switch_spider(ui, w, +1);
    }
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
        if ((w->owned_treasures_mask & (UINT64_C(1) << tid)) == 0u) {
            set_toast(ui, "尚未收集到这件森林奇物");
        } else if (w->slots[w->active_slot].ornament_id == (int8_t)tid) {
            tarantula_set_ornament(w, w->active_slot, -1);
            snprintf(ui->toast_msg, sizeof(ui->toast_msg), "已收起：%s",
                     tarantula_treasure_meta(tid)->name);
            ui->toast_ms = 2000u;
            return UI_EFFECT_SAVE_NOW;
        } else {
            const treasure_meta_t *tm = tarantula_treasure_meta(tid);
            tarantula_set_ornament(w, w->active_slot, (int8_t)tid);
            snprintf(ui->toast_msg, sizeof(ui->toast_msg), "已摆放：%s (%s)",
                     tm->name, tm->rarity_label);
            ui->toast_ms = 2200u;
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
        if (key == KEY_IN_UP_DOUBLE) {
            return quick_switch_spider(ui, w, -1);
        }
        if (key == KEY_IN_DOWN_DOUBLE) {
            return quick_switch_spider(ui, w, +1);
        }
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
