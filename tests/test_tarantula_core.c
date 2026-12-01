#include "tarantula_anim.h"
#include "tarantula_input.h"
#include "tarantula_state.h"
#include "tarantula_wifi_list.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void test_starter_assignment_and_hatch(void)
{
    tarantula_world_t w;
    tarantula_world_init(&w, 0x12345678u);

    uint8_t seen = 0;
    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        assert(w.slots[i].stage == STAGE_EGG);
        assert(w.slots[i].revealed == 0);
        assert(w.slots[i].species < SPIDER_SPECIES_COUNT);
        seen |= (uint8_t)(1u << w.slots[i].species);
    }
    assert(seen == 0x0Fu);
    assert(w.slots[3].species == SPIDER_SPECIES_JUMPING);

    /* Tarantula slots (0..2) hatch as sling with 0/3 molts */
    assert(tarantula_hatch_slot(&w, 1u));
    assert(w.first_boot_done == 1u);
    assert(w.active_slot == 1u);
    assert(w.slots[1].stage == STAGE_SLING);
    assert(w.slots[1].molt_count == 0u);
    assert(w.slots[1].molt_progress == 0u);
    /* Re-hatching already hatched slot returns false */
    assert(!tarantula_hatch_slot(&w, 1u));

    /* Slot 3 (Black Velvet Jumping Spider) hatches directly as adult */
    assert(tarantula_hatch_slot(&w, 3u));
    assert(w.slots[3].stage == STAGE_ADULT);
    assert(w.slots[3].revealed == 1u);
    assert(w.slots[3].molt_count == 3u);
    assert(w.slots[3].molt_progress == 100u);
    assert((w.codex_ever_mask & (1u << SPIDER_SPECIES_JUMPING)) != 0u);
    assert(!tarantula_can_molt_now(&w.slots[3]));
}

static void drive_one_molt_cycle(tarantula_world_t *w, uint8_t slot)
{
    assert(w->slots[slot].activity == ACT_MOLT_PREP_NEST);
    tarantula_step_anim_ms(w, 2600u);
    assert(w->slots[slot].activity == ACT_MOLT_ON_BACK);
    tarantula_step_anim_ms(w, 3400u);
    assert(w->slots[slot].activity == ACT_MOLT_REVEAL);
    tarantula_step_anim_ms(w, 3400u);
    assert(w->slots[slot].activity == ACT_IDLE);
}

static void test_36_eat_show_combinations_and_molt_reveal(void)
{
    tarantula_world_t w;
    tarantula_world_init(&w, 0xCAFEBABEu);
    tarantula_hatch_slot(&w, 0u);

    uint16_t combo_mask[TARANTULA_FEEDER_COUNT] = { 0 };
    for (int f = 0; f < TARANTULA_FEEDER_COUNT; ++f) {
        for (int round = 0; round < 64; ++round) {
            w.slots[0].activity = ACT_IDLE;
            w.slots[0].molt_progress = 0;
            w.slots[0].personality = (uint8_t)(round % 4);
            assert(tarantula_feed_slot(&w, 0u, (feeder_type_t)f));
            assert(w.slots[0].activity == ACT_FEED_HUNT);
            assert(w.slots[0].hunt_variant < 3u);
            assert(w.slots[0].eat_variant < 3u);
            uint8_t idx = (uint8_t)(w.slots[0].hunt_variant * 3u + w.slots[0].eat_variant);
            combo_mask[f] |= (uint16_t)(1u << idx);
            w.slots[0].feed_count++;
        }
        assert(combo_mask[f] == 0x01FFu);
    }

    /* Reset to freshly hatched sling (0/3 molts) and verify full 3-molt progression */
    w.slots[0].stage = STAGE_SLING;
    w.slots[0].molt_count = 0u;
    w.slots[0].revealed = 0u;
    w.slots[0].activity = ACT_IDLE;

    /* Molt 1: NO auto-molt on feed/mist/idle; manual long-press OK on Status page works regardless of hunger/humidity */
    tarantula_ui_state_t ui_m;
    tarantula_ui_state_init(&ui_m, &w);
    ui_m.page = PAGE_JOURNAL_STATUS;

    w.slots[0].hunger = 15u;
    w.slots[0].humidity = 20u;
    w.slots[0].molt_progress = 0u;
    assert(tarantula_feed_slot(&w, 0u, FEEDER_MEALWORM));
    tarantula_step_anim_ms(&w, 2600u);
    assert(w.slots[0].activity == ACT_FEED_EAT);
    tarantula_step_anim_ms(&w, 3400u);
    assert(w.slots[0].activity == ACT_IDLE);

    /* Mist and idle ticks never auto-molt */
    assert(tarantula_mist_slot(&w, 0u));
    assert(w.slots[0].activity == ACT_MIST);
    tarantula_step_anim_ms(&w, 2200u);
    assert(w.slots[0].activity == ACT_IDLE);
    tarantula_tick_1s(&w, 0);
    assert(w.slots[0].activity == ACT_IDLE);

    /* Even with low hunger/humidity/0 molt_progress, spider can molt anytime on Status page */
    w.slots[0].hunger = 10u;
    w.slots[0].humidity = 15u;
    w.slots[0].molt_progress = 0u;
    assert(tarantula_can_molt_now(&w.slots[0]));

    /* Short press OK on PAGE_JOURNAL_STATUS returns home safely without triggering molt */
    ui_m.page = PAGE_JOURNAL_STATUS;
    assert(tarantula_ui_handle_key(&ui_m, &w, KEY_IN_OK_CLICK, 0) == UI_EFFECT_SAVE_NOW);
    assert(ui_m.page == PAGE_HOME_IDLE);
    assert(w.slots[0].activity == ACT_IDLE);

    /* Long press OK on PAGE_JOURNAL_STATUS triggers Molt 1 immediately regardless of hunger/humidity */
    ui_m.page = PAGE_JOURNAL_STATUS;
    ui_effect_t meff = tarantula_ui_handle_key(&ui_m, &w, KEY_IN_OK_LONG, 0);
    assert(meff == UI_EFFECT_SFX_MOLT);
    assert(ui_m.page == PAGE_HOME_IDLE);
    drive_one_molt_cycle(&w, 0u);
    assert(w.slots[0].molt_count == 1u);
    assert(w.slots[0].stage == STAGE_SLING);
    assert(w.slots[0].revealed == 0u);
    assert(w.slots[0].molt_progress == 0u);

    /* Molt 2 -> Juvenile (2/3 molts) via long-press OK on Status page (zero gates) */
    w.slots[0].hunger = 0u;
    w.slots[0].humidity = 0u;
    w.slots[0].molt_progress = 0u;
    w.slots[0].activity = ACT_IDLE;
    ui_m.page = PAGE_JOURNAL_STATUS;
    assert(tarantula_ui_handle_key(&ui_m, &w, KEY_IN_OK_LONG, 0) == UI_EFFECT_SFX_MOLT);
    drive_one_molt_cycle(&w, 0u);
    assert(w.slots[0].molt_count == 2u);
    assert(w.slots[0].stage == STAGE_JUVENILE);
    assert(w.slots[0].revealed == 0u);

    /* Molt 3 -> Adult + Species Reveal (3/3 molts) via long-press OK on Status page */
    w.slots[0].hunger = 0u;
    w.slots[0].humidity = 0u;
    w.slots[0].molt_progress = 0u;
    w.slots[0].activity = ACT_IDLE;
    ui_m.page = PAGE_JOURNAL_STATUS;
    assert(tarantula_ui_handle_key(&ui_m, &w, KEY_IN_OK_LONG, 0) == UI_EFFECT_SFX_MOLT);
    drive_one_molt_cycle(&w, 0u);
    assert(w.slots[0].stage == STAGE_ADULT);
    assert(w.slots[0].molt_count == 3u);
    assert(w.slots[0].revealed == 1u);
    assert(w.slots[0].molt_progress == 100u);
    assert((w.codex_ever_mask & (1u << w.slots[0].species)) != 0u);

    /* Adult spiders NEVER molt again */
    assert(!tarantula_can_molt_now(&w.slots[0]));
    assert(!tarantula_trigger_molt(&w, 0u));
    assert(tarantula_feed_slot(&w, 0u, FEEDER_MEALWORM));
    tarantula_step_anim_ms(&w, 2600u);
    tarantula_step_anim_ms(&w, 3400u);
    assert(w.slots[0].activity == ACT_IDLE);
    assert(w.slots[0].molt_count == 3u);
}

static void test_travel_multi_slot_poweroff_and_collectibles(void)
{
    tarantula_world_t w;
    tarantula_world_init(&w, 0x88776655u);
    tarantula_hatch_slot(&w, 0u);
    tarantula_hatch_slot(&w, 1u);

    /* Cannot depart when too hungry */
    w.slots[0].hunger = 20u;
    assert(!tarantula_depart_travel(&w, 0u, TRAVEL_DUR_5M, 0));

    w.slots[0].hunger = 80u;
    assert(tarantula_depart_travel(&w, 0u, TRAVEL_DUR_15M, 0));
    assert(w.slots[0].travel_total_sec == 900u);
    tarantula_step_anim_ms(&w, 2500u);
    assert(w.slots[0].activity == ACT_TRAVEL_AWAY);

    /* Switch to another spider while slot 0 is away */
    int other = tarantula_find_next_home_slot(&w, 0u);
    assert(other == 1);

    /* Power-off without SNTP keeps elapsed and sets resumed_poweroff flag */
    for (int s = 0; s < 15; ++s) {
        tarantula_tick_1s(&w, 0);
    }
    assert(w.slots[0].travel_elapsed_sec == 15u);
    tarantula_reconcile_poweroff(&w, false, 0);
    assert(w.slots[0].resumed_poweroff == 1u);
    assert(w.slots[0].travel_elapsed_sec == 15u);

    /* When SNTP later syncs, it backfills depart_unix_ts cleanly */
    tarantula_on_sntp_synced(&w, 1764000000LL, 11u, 14u, 25u);
    assert(w.minute == 25u);
    assert(w.slots[0].depart_unix_ts == 1764000000LL - 15LL);
    assert(tarantula_get_season(&w) == SEASON_AUTUMN);
    assert(tarantula_get_day_phase(&w) == DAY_NOON);

    /* Advance past max 20-minute travel window */
    tarantula_on_sntp_synced(&w, 1764000000LL + 1300LL, 12u, 22u, 45u);
    assert(w.slots[0].activity == ACT_TRAVEL_RETURN_WAIT);
    assert(tarantula_get_season(&w) == SEASON_WINTER);
    assert(tarantula_get_day_phase(&w) == DAY_NIGHT);
    assert(tarantula_is_frost_only(&w));

    travel_return_report_t rep;
    assert(tarantula_claim_travel_return(&w, 0u, &rep));
    assert(rep.resumed_after_poweroff == 1u);
    assert(rep.is_new_treasure == 1u);
    assert(rep.treasure_id < TARANTULA_TREASURE_COUNT);
    assert(tarantula_owned_treasure_count(&w) == 1u);
    assert(w.slots[0].ornament_id == (int8_t)rep.treasure_id);

    /* Selectable Pomodoro durations: exact 5 / 10 / 15 / 20 minutes */
    static const uint32_t expected_secs[TRAVEL_DUR_COUNT] = { 300u, 600u, 900u, 1200u };
    for (int k = 0; k < TRAVEL_DUR_COUNT; ++k) {
        w.slots[1].activity = ACT_IDLE;
        w.slots[1].hunger = 90u;
        assert(tarantula_depart_travel(&w, 1u, (travel_pack_t)k, 1764000500LL));
        assert(w.slots[1].travel_total_sec == expected_secs[k]);
    }
}

static void test_nvs_dual_slot_crc32_recovery(void)
{
    tarantula_world_t w1, w2, loaded;
    tarantula_world_init(&w1, 111u);
    w1.save_seq = 10u;
    w1.owned_treasures_mask = 0x123u;

    tarantula_world_init(&w2, 222u);
    w2.save_seq = 11u;
    w2.owned_treasures_mask = 0x456u;

    tarantula_save_blob_t a, b;
    tarantula_save_encode(&w1, &a);
    tarantula_save_encode(&w2, &b);

    assert(tarantula_save_select_best(&a, true, &b, true, &loaded));
    assert(loaded.save_seq == 11u);
    assert(loaded.owned_treasures_mask == 0x456u);

    /* Corrupt newer slot B -> falls back to older valid slot A */
    b.world.owned_treasures_mask ^= 1u;
    assert(!tarantula_save_validate(&b));
    assert(tarantula_save_select_best(&a, true, &b, true, &loaded));
    assert(loaded.save_seq == 10u);
    assert(loaded.owned_treasures_mask == 0x123u);

    /* Both corrupt -> false */
    a.crc32 ^= 0xFFu;
    assert(!tarantula_save_select_best(&a, true, &b, true, &loaded));

    /* Backward-compatible v3 (3-slot) -> v4 (4-slot) migration preserves slots 0..2 and unlocks Adult Jumping Spider in slot 3 */
    tarantula_save_blob_v3_t v3;
    memset(&v3, 0, sizeof(v3));
    v3.magic = TARANTULA_SAVE_MAGIC;
    v3.version = TARANTULA_SAVE_VERSION_V3;
    v3.payload_size = (uint16_t)sizeof(tarantula_world_v3_t);
    v3.seq = 42u;
    v3.world.first_boot_done = 1u;
    v3.world.active_slot = 1u;
    v3.world.owned_treasures_mask = 0x55AAu;
    v3.world.slots[0].species = SPIDER_SPECIES_PINKTOE;
    v3.world.slots[0].stage = STAGE_ADULT;
    v3.world.slots[0].revealed = 1u;
    v3.world.slots[1].species = SPIDER_SPECIES_REDKNEE;
    v3.world.slots[1].stage = STAGE_SLING;
    v3.world.slots[2].species = SPIDER_SPECIES_GBB;
    v3.world.slots[2].stage = STAGE_EGG;
    v3.world.codex_ever_mask = (1u << SPIDER_SPECIES_PINKTOE);
    v3.crc32 = tarantula_crc32(&v3, offsetof(tarantula_save_blob_v3_t, crc32));

    tarantula_world_t mig;
    assert(tarantula_save_select_best_raw(&v3, sizeof(v3), NULL, 0u, &mig));
    assert(mig.save_seq == 42u);
    assert(mig.active_slot == 1u);
    assert(mig.owned_treasures_mask == 0x55AAu);
    assert(mig.slots[0].species == SPIDER_SPECIES_PINKTOE && mig.slots[0].stage == STAGE_ADULT);
    assert(mig.slots[1].species == SPIDER_SPECIES_REDKNEE && mig.slots[1].stage == STAGE_SLING);
    assert(mig.slots[3].species == SPIDER_SPECIES_JUMPING);
    assert(mig.slots[3].stage == STAGE_ADULT);
    assert(mig.slots[3].revealed == 1u);
    assert(tarantula_revealed_species_count(&mig) == 2u);

    /* Backward-compatible v4 (4-slot, 24-treasure) -> v5 (4-slot, 48-treasure) lossless migration */
    tarantula_save_blob_v4_t v4;
    memset(&v4, 0, sizeof(v4));
    v4.magic = TARANTULA_SAVE_MAGIC;
    v4.version = TARANTULA_SAVE_VERSION_V4;
    v4.payload_size = (uint16_t)sizeof(tarantula_world_v4_t);
    v4.seq = 77u;
    v4.world.first_boot_done = 1u;
    v4.world.active_slot = 3u;
    v4.world.owned_treasures_mask = 0x00ABCDEFu;
    v4.world.treasure_counts[0] = 3u;
    v4.world.treasure_counts[23] = 7u;
    v4.world.slots[3].species = SPIDER_SPECIES_JUMPING;
    v4.world.slots[3].stage = STAGE_ADULT;
    v4.world.slots[3].revealed = 1u;
    v4.world.slots[3].mood = 88u;
    v4.world.slots[3].ornament_id = 23;
    v4.crc32 = tarantula_crc32(&v4, offsetof(tarantula_save_blob_v4_t, crc32));

    tarantula_world_t mig4;
    assert(tarantula_save_select_best_raw(&v4, sizeof(v4), NULL, 0u, &mig4));
    assert(mig4.save_seq == 77u);
    assert(mig4.active_slot == 3u);
    assert(mig4.owned_treasures_mask == UINT64_C(0x00ABCDEF));
    assert(mig4.treasure_counts[0] == 3u && mig4.treasure_counts[23] == 7u);
    assert(mig4.treasure_counts[24] == 0u && mig4.treasure_counts[47] == 0u);
    assert(mig4.slots[3].mood == 88u && mig4.slots[3].ornament_id == 23);
}

static void test_48_relics_replayability_mood_and_dblclick(void)
{
    assert(TARANTULA_TREASURE_COUNT == 48);
    uint8_t c_cnt = 0, r_cnt = 0, l_cnt = 0;
    for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
        const treasure_meta_t *tm = tarantula_treasure_meta(i);
        assert(tm && tm->name && tm->name[0] != '\0');
        assert(tm->rarity_label && tm->rarity_label[0] != '\0');
        if (tm->rarity == TREASURE_COMMON) c_cnt++;
        else if (tm->rarity == TREASURE_RARE) r_cnt++;
        else if (tm->rarity == TREASURE_LEGENDARY) l_cnt++;
    }
    assert(c_cnt == 22u && r_cnt == 17u && l_cnt == 9u);

    /* 64-bit treasure mask handles high indices 32..47 cleanly */
    tarantula_world_t w;
    tarantula_world_init(&w, 0x20261201u);
    tarantula_hatch_slot(&w, 0u);
    w.owned_treasures_mask = UINT64_C(1) << 47;
    assert(tarantula_owned_treasure_count(&w) == 1u);
    assert(tarantula_set_ornament(&w, 0u, 47));
    assert(w.slots[0].ornament_id == 47);
    assert(!tarantula_set_ornament(&w, 0u, 46));
    w.owned_treasures_mask = UINT64_C(0x0000FFFFFFFFFFFF);
    assert(tarantula_owned_treasure_count(&w) == 48u);

    /* Pomodoro 20m trips yield significantly more Rare+Legendary drops than 5m trips */
    int hi_5m = 0, hi_20m = 0;
    for (int k = 0; k < 2; ++k) {
        tarantula_world_init(&w, 0x55AA1234u + (uint32_t)k);
        tarantula_hatch_slot(&w, 0u);
        for (int r = 0; r < 300; ++r) {
            w.slots[0].activity = ACT_IDLE;
            w.slots[0].hunger = 90u;
            assert(tarantula_depart_travel(&w, 0u, k == 0 ? TRAVEL_DUR_5M : TRAVEL_DUR_20M, 0));
            tarantula_step_anim_ms(&w, 2500u);
            w.slots[0].travel_elapsed_sec = w.slots[0].travel_total_sec;
            tarantula_tick_1s(&w, 0);
            travel_return_report_t rep;
            assert(tarantula_claim_travel_return(&w, 0u, &rep));
            if (rep.rarity >= TREASURE_RARE) {
                if (k == 0) hi_5m++;
                else hi_20m++;
            }
        }
    }
    assert(hi_20m > hi_5m + 50);

    /* Species affinity: Black Velvet Jumping Spider favors its fern biome relics (42..47) */
    tarantula_world_init(&w, 0x778899AAu);
    tarantula_hatch_slot(&w, 3u);
    int fern_hits = 0, canopy_hits = 0;
    for (int r = 0; r < 300; ++r) {
        w.slots[3].activity = ACT_IDLE;
        w.slots[3].hunger = 90u;
        assert(tarantula_depart_travel(&w, 3u, TRAVEL_DUR_15M, 0));
        tarantula_step_anim_ms(&w, 2500u);
        w.slots[3].travel_elapsed_sec = w.slots[3].travel_total_sec;
        tarantula_tick_1s(&w, 0);
        travel_return_report_t rep;
        assert(tarantula_claim_travel_return(&w, 3u, &rep));
        if (rep.treasure_id >= 42u && rep.treasure_id <= 47u) fern_hits++;
        if (rep.treasure_id >= 24u && rep.treasure_id <= 29u) canopy_hits++;
    }
    assert(fern_hits > canopy_hits * 2);

    /* Feeding, misting & interactive mood gains */
    tarantula_world_init(&w, 0x33445566u);
    tarantula_hatch_slot(&w, 0u);
    static const uint8_t exp_h[4] = { 18u, 28u, 24u, 26u };
    static const uint8_t exp_m[4] = {  8u, 10u,  9u, 15u };
    for (int f = 0; f < TARANTULA_FEEDER_COUNT; ++f) {
        assert(tarantula_feeder_hunger_gain((feeder_type_t)f) == exp_h[f]);
        assert(tarantula_feeder_mood_gain((feeder_type_t)f) == exp_m[f]);
        w.slots[0].activity = ACT_IDLE;
        w.slots[0].hunger = 40u;
        w.slots[0].mood = 40u;
        assert(tarantula_feed_slot(&w, 0u, (feeder_type_t)f));
        tarantula_step_anim_ms(&w, 2600u);
        tarantula_step_anim_ms(&w, 3400u);
        assert(w.slots[0].hunger == 40u + exp_h[f]);
        assert(w.slots[0].mood == 40u + exp_m[f]);
    }
    w.slots[0].humidity = 40u;
    w.slots[0].mood = 40u;
    assert(tarantula_mist_slot(&w, 0u));
    assert(w.slots[0].humidity == 62u);
    assert(w.slots[0].mood == 46u);

    w.slots[0].activity = ACT_IDLE;
    w.slots[0].mood = 50u;
    tarantula_ui_state_t ui;
    tarantula_ui_state_init(&ui, &w);
    ui_effect_t ieff = tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_CLICK, 0);
    assert(ieff == UI_EFFECT_SAVE_NOW);
    assert(w.slots[0].mood >= 56u && w.slots[0].mood <= 58u);
    assert(ui.toast_ms > 0u);

    /* Double-click UP / DOWN quick-switches previous / next spider across all 4 slots */
    w.active_slot = 0u;
    ui.page = PAGE_HOME_IDLE;
    assert(tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_DOUBLE, 0) == UI_EFFECT_SAVE_NOW);
    assert(w.active_slot == 3u);
    assert(tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_DOUBLE, 0) == UI_EFFECT_SAVE_NOW);
    assert(w.active_slot == 0u);
    assert(tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_DOUBLE, 0) == UI_EFFECT_SAVE_NOW);
    assert(w.active_slot == 1u);

    /* Also works from Floating HUD (returns home) & Status Journal (stays on Status) */
    ui.page = PAGE_FLOATING_HUD;
    assert(tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_DOUBLE, 0) == UI_EFFECT_SAVE_NOW);
    assert(w.active_slot == 2u && ui.page == PAGE_HOME_IDLE);
    ui.page = PAGE_JOURNAL_STATUS;
    assert(tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_DOUBLE, 0) == UI_EFFECT_SAVE_NOW);
    assert(w.active_slot == 1u && ui.page == PAGE_JOURNAL_STATUS);

    /* PAGE_RELICS wraps across all 8 pages (0..7) */
    ui.page = PAGE_RELICS;
    ui.treasure_page = 0u;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_LONG, 0);
    assert(ui.treasure_page == 7u);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_LONG, 0);
    assert(ui.treasure_page == 0u);

    /* ADC double-click decoder handles fast 2nd tap (swallowing duplicate hw DOUBLE) AND 220ms 2nd tap */
    key_dbl_tracker_t trk;
    memset(&trk, 0, sizeof(trk));
    /* Case 1: fast double-tap UP (0) where iot_button also emits BSP_BTN_DOUBLE 180ms later */
    assert(tarantula_decode_btn_event(&trk, 0u, 0u, 100u) == KEY_IN_OTHER);      /* PRESS 1 */
    assert(tarantula_decode_btn_event(&trk, 0u, 4u, 220u) == KEY_IN_OTHER);      /* RELEASE 1 */
    assert(tarantula_decode_btn_event(&trk, 0u, 0u, 320u) == KEY_IN_OTHER);      /* PRESS 2 (gap 100ms) */
    assert(tarantula_decode_btn_event(&trk, 0u, 4u, 440u) == KEY_IN_UP_DOUBLE);  /* RELEASE 2 -> instant DOUBLE */
    assert(tarantula_decode_btn_event(&trk, 0u, 2u, 620u) == KEY_IN_OTHER);      /* delayed hw DOUBLE swallowed */

    /* Case 2: 220ms held 2nd tap DOWN (1) where iot_button drops hw DOUBLE */
    assert(tarantula_decode_btn_event(&trk, 1u, 0u, 1000u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 1u, 4u, 1140u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 1u, 0u, 1260u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 1u, 4u, 1480u) == KEY_IN_DOWN_DOUBLE);

    /* Case 3: single click followed by 2nd-tap long press does NOT emit DOUBLE on release */
    assert(tarantula_decode_btn_event(&trk, 0u, 0u, 2000u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 0u, 4u, 2100u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 0u, 0u, 2200u) == KEY_IN_OTHER);
    assert(tarantula_decode_btn_event(&trk, 0u, 3u, 2700u) == KEY_IN_UP_LONG);
    assert(tarantula_decode_btn_event(&trk, 0u, 4u, 2850u) == KEY_IN_OTHER);
}

static void test_anim_blending_and_input_flow(void)
{
    tarantula_world_t w;
    tarantula_world_init(&w, 777u);
    tarantula_hatch_slot(&w, 0u);

    spider_anim_ctx_t anim;
    tarantula_anim_init(&anim, &w.slots[0]);
    w.slots[0].activity = ACT_MOLT_ON_BACK;
    w.slots[0].activity_dur_ms = 3400u;
    tarantula_anim_step(&anim, &w.slots[0], 33u);
    assert(anim.blend_dur_ms > 0u);
    for (int f = 0; f < 30; ++f) {
        w.slots[0].activity_ms += 33u;
        tarantula_anim_step(&anim, &w.slots[0], 33u);
    }
    for (int i = 0; i < SPIDER_LEG_COUNT; ++i) {
        assert(!isnan(anim.current.legs[i].tip.x));
        assert(!isnan(anim.current.legs[i].tip.y));
        assert(anim.current.legs[i].tip.x > 20.0f && anim.current.legs[i].tip.x < 220.0f);
        assert(anim.current.legs[i].tip.y > 40.0f && anim.current.legs[i].tip.y < 300.0f);
    }

    /* Verify all 8 core spider 3D actions produce distinct poses, valid 28-frame indices, and bounded leg tips */
    static const struct {
        uint8_t act;
        uint32_t dur;
        uint32_t sample_ms;
    } k_act_checks[8] = {
        { ACT_IDLE,              0u,    600u  },
        { ACT_INTERACT_WALK,     3200u, 800u  },
        { ACT_INTERACT_GROOM,    2800u, 1100u },
        { ACT_INTERACT_SILK,     3200u, 1600u },
        { ACT_INTERACT_SHY,      2600u, 1100u },
        { ACT_MIST,              2200u, 1150u },
        { ACT_INTERACT_BUTT_RUB, 3600u, 1800u },
        { ACT_INTERACT_THREAT,   2800u, 1100u },
    };
    for (int c = 0; c < 8; ++c) {
        w.slots[0].activity = k_act_checks[c].act;
        w.slots[0].activity_dur_ms = k_act_checks[c].dur;
        w.slots[0].activity_ms = k_act_checks[c].sample_ms;
        tarantula_anim_init(&anim, &w.slots[0]);
        tarantula_anim_step(&anim, &w.slots[0], 33u);
        assert(!isnan(anim.current.yaw_rad));
        assert(!isnan(anim.current.squash_x) && anim.current.squash_x > 0.5f);
        assert(!isnan(anim.current.squash_y) && anim.current.squash_y > 0.5f);
        assert(anim.current.anim_frame_a < 28u);
        for (int i = 0; i < SPIDER_LEG_COUNT; ++i) {
            assert(!isnan(anim.current.legs[i].tip.x));
            assert(!isnan(anim.current.legs[i].tip.y));
            assert(anim.current.legs[i].tip.x > 20.0f && anim.current.legs[i].tip.x < 220.0f);
            assert(anim.current.legs[i].tip.y > 40.0f && anim.current.legs[i].tip.y < 300.0f);
        }
        if (k_act_checks[c].act == ACT_INTERACT_WALK) {
            assert(fabsf(anim.current.body_x - 120.0f) > 15.0f);
            assert(anim.current.anim_frame_a >= 3u && anim.current.anim_frame_a <= 8u);
            /* Walk turns cleanly during horizontal stride */
            w.slots[0].activity_ms = 200u;
            tarantula_anim_init(&anim, &w.slots[0]);
            assert(fabsf(anim.current.yaw_rad) > 0.05f);
        } else if (k_act_checks[c].act == ACT_INTERACT_GROOM) {
            assert(anim.current.anim_frame_a >= 9u && anim.current.anim_frame_a <= 11u);
            assert(anim.current.emote == SPIDER_EMOTE_HEART);
        } else if (k_act_checks[c].act == ACT_INTERACT_SILK) {
            assert(anim.current.anim_frame_a >= 17u && anim.current.anim_frame_a <= 20u);
            assert(anim.current.silk_spin_active == 1u);
        } else if (k_act_checks[c].act == ACT_INTERACT_SHY) {
            assert(anim.current.anim_frame_a == 24u);
            assert(anim.current.squash_x < 0.90f && anim.current.squash_y < 0.86f);
            assert(anim.current.emote == SPIDER_EMOTE_SHY);
        } else if (k_act_checks[c].act == ACT_MIST) {
            assert(anim.current.emote == SPIDER_EMOTE_DEW);
        } else if (k_act_checks[c].act == ACT_INTERACT_BUTT_RUB) {
            assert(anim.current.anim_frame_a >= 14u && anim.current.anim_frame_a <= 16u);
            assert(anim.current.emote == SPIDER_EMOTE_HEART);
        } else if (k_act_checks[c].act == ACT_INTERACT_THREAT) {
            assert(anim.current.anim_frame_a == 22u);
        }
    }

    /* Verify all 3 tarantula ACT_FEED_EAT variants are distinct, non-spinning, and bounded */
    for (uint8_t ev = 0u; ev < 3u; ++ev) {
        w.slots[0].activity = ACT_FEED_EAT;
        w.slots[0].activity_dur_ms = 3400u;
        w.slots[0].eat_variant = ev;
        w.slots[0].activity_ms = (ev == 0u) ? 400u : 1000u;
        tarantula_anim_init(&anim, &w.slots[0]);
        tarantula_anim_step(&anim, &w.slots[0], 33u);
        assert(anim.current.anim_frame_a < 28u);
        assert(anim.current.show_feeder);
        assert(anim.current.is_prey_ball);
        assert(anim.current.silk_spin_active == 0u);
        if (ev == 0u) {
            assert(anim.current.anim_frame_a == 21u || anim.current.anim_frame_a == 10u);
            w.slots[0].activity_ms = 2700u;
            tarantula_anim_init(&anim, &w.slots[0]);
            assert(anim.current.emote == SPIDER_EMOTE_HEART);
        } else if (ev == 2u) {
            assert(anim.current.anim_frame_a >= 3u && anim.current.anim_frame_a <= 8u);
            w.slots[0].activity_ms = 2600u;
            tarantula_anim_init(&anim, &w.slots[0]);
            assert(anim.current.anim_frame_a == 10u);
            assert(anim.current.emote == SPIDER_EMOTE_HEART);
        }
        for (int i = 0; i < SPIDER_LEG_COUNT; ++i) {
            assert(anim.current.legs[i].tip.x > 20.0f && anim.current.legs[i].tip.x < 220.0f);
            assert(anim.current.legs[i].tip.y > 40.0f && anim.current.legs[i].tip.y < 300.0f);
        }
    }

    /* Verify bespoke 28-frame Black Velvet Jumping Spider 3D animations */
    tarantula_hatch_slot(&w, 3u);
    assert(w.slots[3].species == SPIDER_SPECIES_JUMPING);
    /* Mid-air hop in ACT_INTERACT_WALK rises cleanly off the moss stone with air_height > 0 */
    w.slots[3].activity = ACT_INTERACT_WALK;
    w.slots[3].activity_dur_ms = 3200u;
    w.slots[3].activity_ms = 490u; /* ~0.153 -> mid-air peak of Hop 1 (u ≈ 0.45) */
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a >= 18u && anim.current.anim_frame_a <= 21u);
    assert(anim.current.air_height > 15.0f && anim.current.body_y < 156.0f);
    /* Peacock mitten wave in ACT_INTERACT_GROOM */
    w.slots[3].activity = ACT_INTERACT_GROOM;
    w.slots[3].activity_dur_ms = 2800u;
    w.slots[3].activity_ms = 900u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a >= 7u && anim.current.anim_frame_a <= 9u);
    assert(anim.current.emote == SPIDER_EMOTE_HEART);
    /* Double-mitten eye wipe in ACT_INTERACT_THREAT */
    w.slots[3].activity = ACT_INTERACT_THREAT;
    w.slots[3].activity_dur_ms = 2800u;
    w.slots[3].activity_ms = 1000u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a >= 4u && anim.current.anim_frame_a <= 6u);
    /* 170-deg coal-ball butt rub in ACT_INTERACT_BUTT_RUB */
    w.slots[3].activity = ACT_INTERACT_BUTT_RUB;
    w.slots[3].activity_dur_ms = 3600u;
    w.slots[3].activity_ms = 1800u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a >= 12u && anim.current.anim_frame_a <= 14u);
    /* Pre-leap butt-wiggle in ACT_INTERACT_SILK with NO tarantula silk carpet */
    w.slots[3].activity = ACT_INTERACT_SILK;
    w.slots[3].activity_dur_ms = 3200u;
    w.slots[3].activity_ms = 500u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a == 16u || anim.current.anim_frame_a == 17u);
    assert(anim.current.silk_spin_active == 0u);
    /* Shy coal-ball tuck in ACT_INTERACT_SHY */
    w.slots[3].activity = ACT_INTERACT_SHY;
    w.slots[3].activity_dur_ms = 2600u;
    w.slots[3].activity_ms = 1100u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a == 23u);
    assert(anim.current.emote == SPIDER_EMOTE_SHY);
    /* Pre-pounce wiggle & aerial pounce in ACT_FEED_HUNT */
    w.slots[3].activity = ACT_FEED_HUNT;
    w.slots[3].activity_dur_ms = 2600u;
    w.slots[3].activity_ms = 1300u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a == 16u || anim.current.anim_frame_a == 17u);
    w.slots[3].activity_ms = 2130u;
    tarantula_anim_init(&anim, &w.slots[3]);
    assert(anim.current.anim_frame_a >= 18u && anim.current.anim_frame_a <= 20u);
    assert(anim.current.air_height > 15.0f && anim.current.body_y < 156.0f);

    /* Input flow & wake swallow */
    tarantula_world_init(&w, 999u);
    tarantula_ui_state_t ui;
    tarantula_ui_state_init(&ui, &w);
    assert(ui.page == PAGE_STARTER_SELECT);

    ui.display_off = true;
    ui_effect_t eff = tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 0);
    assert(!ui.display_off);
    assert(eff == UI_EFFECT_APPLY_BRIGHTNESS);
    assert(ui.page == PAGE_STARTER_SELECT);

    /* Hatch on P1 -> P2 */
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 0);
    assert(ui.page == PAGE_HOME_IDLE);
    assert(w.first_boot_done == 1u);

    /* UP short press on P2 interacts directly with spider (does NOT open HUD) */
    w.slots[w.active_slot].activity = ACT_IDLE;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_CLICK, 0);
    assert(ui.page == PAGE_HOME_IDLE);
    assert(w.slots[w.active_slot].activity == ACT_INTERACT_GROOM ||
           w.slots[w.active_slot].activity == ACT_INTERACT_SILK ||
           w.slots[w.active_slot].activity == ACT_INTERACT_WALK ||
           w.slots[w.active_slot].activity == ACT_INTERACT_SHY ||
           w.slots[w.active_slot].activity == ACT_INTERACT_BUTT_RUB ||
           w.slots[w.active_slot].activity == ACT_INTERACT_THREAT);

    /* DOWN short press opens P3 floating HUD, 4s auto-hide returns to P2 */
    w.slots[w.active_slot].activity = ACT_IDLE;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 0);
    assert(ui.page == PAGE_FLOATING_HUD);
    tarantula_ui_tick_ms(&ui, &w, 4100u);
    assert(ui.page == PAGE_HOME_IDLE);

    /* UP long press on P2 quick-opens 3-Spider Switch; DOWN long press quick-opens Relics & flips page */
    tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_LONG, 0);
    assert(ui.page == PAGE_SPIDER_SWITCH);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_LONG, 0);
    assert(ui.page == PAGE_HOME_IDLE);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_LONG, 0);
    assert(ui.page == PAGE_RELICS);
    assert(ui.treasure_page == 0u);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_LONG, 0);
    assert(ui.treasure_page == 1u);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_UP_LONG, 0);
    assert(ui.treasure_page == 0u);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_LONG, 0);
    assert(ui.page == PAGE_HOME_IDLE);

    /* P3 -> Travel medallion opens 5/10/15/20m Pomodoro tray -> select 10m -> depart */
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 0);
    ui.medallion_idx = MEDALLION_TRAVEL;
    eff = tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 1764000000LL);
    assert(eff == UI_EFFECT_SFX_CLICK);
    assert(ui.sub_tray == SUB_TRAY_TRAVEL);
    assert(ui.pack_idx == TRAVEL_DUR_5M);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 1764000000LL);
    assert(ui.pack_idx == TRAVEL_DUR_10M);
    eff = tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 1764000000LL);
    assert(eff == UI_EFFECT_SFX_TRAVEL_GO);
    assert(ui.page == PAGE_HOME_IDLE);
    assert(w.slots[w.active_slot].activity == ACT_TRAVEL_DEPART);
    assert(w.slots[w.active_slot].travel_total_sec == 600u);

    /* P3 -> Dedicated Relics medallion opens standalone PAGE_RELICS */
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 0);
    ui.medallion_idx = MEDALLION_RELICS;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 0);
    assert(ui.page == PAGE_RELICS);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_LONG, 0);
    assert(ui.page == PAGE_HOME_IDLE);

    /* P3 -> 4th Habitat medallion opens visual 3-Spider Switch panel & hatches egg on OK */
    w.slots[w.active_slot].activity = ACT_IDLE;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 0);
    ui.medallion_idx = MEDALLION_HABITAT;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 0);
    assert(ui.page == PAGE_SPIDER_SWITCH);
    uint8_t orig_slot = w.active_slot;
    tarantula_ui_handle_key(&ui, &w, KEY_IN_DOWN_CLICK, 0);
    assert(w.active_slot == (orig_slot + 1u) % TARANTULA_SLOT_COUNT);
    assert(w.slots[w.active_slot].stage == STAGE_EGG);
    tarantula_ui_handle_key(&ui, &w, KEY_IN_OK_CLICK, 0);
    assert(ui.page == PAGE_HOME_IDLE);
    assert(w.slots[w.active_slot].stage == STAGE_SLING);
    assert(w.slots[w.active_slot].molt_count == 0u);
}

static void test_multi_wifi_list_and_url_decode(void)
{
    tarantula_wifi_list_t list;
    tarantula_wifi_list_init(&list);
    assert(tarantula_wifi_list_validate(&list));
    assert(list.count == 0u);

    /* Add 5 networks (Home + Office + 3 others), dedup update, and 6th evicts oldest */
    assert(tarantula_wifi_list_upsert(&list, "Home_2.4G", "homepass"));
    assert(tarantula_wifi_list_upsert(&list, "Office_2.4G", "offpass"));
    assert(tarantula_wifi_list_upsert(&list, "Phone_AP", "phonepass"));
    assert(tarantula_wifi_list_upsert(&list, "Cafe_WiFi", ""));
    assert(tarantula_wifi_list_upsert(&list, "Lab_WiFi", "labpass"));
    assert(list.count == 5u);
    assert(strcmp(list.items[0].ssid, "Lab_WiFi") == 0);

    /* Updating Home moves it to MRU slot 0 without duplicating */
    assert(tarantula_wifi_list_upsert(&list, "Home_2.4G", "newhome"));
    assert(list.count == 5u);
    assert(strcmp(list.items[0].ssid, "Home_2.4G") == 0);
    assert(strcmp(list.items[0].password, "newhome") == 0);

    /* 6th distinct SSID evicts oldest (Office_2.4G was at index 4) */
    assert(tarantula_wifi_list_upsert(&list, "Studio_2.4G", "studpass"));
    assert(list.count == 5u);
    assert(strcmp(list.items[0].ssid, "Studio_2.4G") == 0);

    /* Best RSSI match picks strongest available saved Wi-Fi */
    tarantula_scan_ap_t scan[3] = {
        { "Unknown_AP", -35 },
        { "Cafe_WiFi",  -72 },
        { "Home_2.4G",  -52 },
    };
    int best = tarantula_wifi_list_match_best(&list, scan, 3u);
    assert(best >= 0 && strcmp(list.items[best].ssid, "Home_2.4G") == 0);

    assert(tarantula_wifi_list_promote(&list, (uint8_t)best));
    assert(strcmp(list.items[0].ssid, "Home_2.4G") == 0);

    assert(tarantula_wifi_list_remove(&list, "Cafe_WiFi"));
    assert(list.count == 4u);
    assert(!tarantula_wifi_list_remove(&list, "NonExistent"));

    char dec[64];
    tarantula_url_decode("My+Office%20Wi-Fi%262.4G", dec, sizeof(dec));
    assert(strcmp(dec, "My Office Wi-Fi&2.4G") == 0);
}

int main(void)
{
    test_starter_assignment_and_hatch();
    test_36_eat_show_combinations_and_molt_reveal();
    test_travel_multi_slot_poweroff_and_collectibles();
    test_nvs_dual_slot_crc32_recovery();
    test_48_relics_replayability_mood_and_dblclick();
    test_anim_blending_and_input_flow();
    test_multi_wifi_list_and_url_decode();
    printf("test_tarantula_core: PASS\n");
    return 0;
}
