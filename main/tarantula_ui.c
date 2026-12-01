#include "tarantula_ui.h"
#include "tarantula_assets.h"
#include "tarantula_assets_sp3d.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

LV_FONT_DECLARE(tarantula_font_14);
LV_FONT_DECLARE(tarantula_font_18);

#define COL_INK       0x4A382Cu
#define COL_SOFT      0x806C5Cu
#define COL_PAPER     0xF8F2E6u
#define COL_KRAFT_HI  0xFFFCF6u
#define COL_BORDER    0xBCA68Eu
#define COL_SAGE      0x6C9E72u
#define COL_SAGE_BG   0xECF4E8u
#define COL_SAGE_TX   0x44704Au
#define COL_ACCENT    0xDA763Eu
#define COL_TRACK     0xE8DECEu

#define PARTICLE_COUNT 16
#define CLOUD_COUNT    3

static lv_obj_t *s_scr;
static lv_obj_t *s_bg_img;

/* Day/Night & 8-Weather botanical watercolor/colored-pencil sky sprites + mood layers */
static lv_obj_t *s_sky_band;
static lv_obj_t *s_celestial_img;
static lv_obj_t *s_clouds[CLOUD_COUNT];
static lv_obj_t *s_scene_tint;
static lv_obj_t *s_fog_top;
static lv_obj_t *s_fog_bot;
static lv_obj_t *s_lightning_veil;

static lv_obj_t *s_silk_mat;
static lv_obj_t *s_ornament_img;
static lv_obj_t *s_exuvia_img;
static lv_obj_t *s_egg_img;
static lv_obj_t *s_leaf_note_img;
static lv_obj_t *s_away_pill;
static lv_obj_t *s_away_lbl;

/* Ground shadow for airborne jumping-spider leaps + 1:1 true-3D sprite layers */
static lv_obj_t *s_jump_air_shadow;
static lv_obj_t *s_spider_prev_img;
static lv_obj_t *s_spider_a_img;
static lv_obj_t *s_spider_b_img;
static lv_obj_t *s_feeder_img;
static lv_obj_t *s_emote_img;
static lv_obj_t *s_reveal_ribbon;
static lv_obj_t *s_reveal_lbl;

/* Delicate sketchbook weather / frost / mist / sparkle particles */
static lv_obj_t *s_particles[PARTICLE_COUNT];
static float s_part_x[PARTICLE_COUNT];
static float s_part_y[PARTICLE_COUNT];

/* Top-left live time + weather + temperature pill */
static lv_obj_t *s_top_bar;
static lv_obj_t *s_top_lbl;

/* Top-right compact battery percentage + icon pill */
static lv_obj_t *s_bat_pill;
static lv_obj_t *s_bat_lbl;
static lv_obj_t *s_bat_body;
static lv_obj_t *s_bat_tip;
static lv_obj_t *s_bat_fill;

/* Toast pill */
static lv_obj_t *s_toast_box;
static lv_obj_t *s_toast_lbl;

/* Home-idle bottom triple frosted status pills (Hunger, Humidity & Mood) */
static lv_obj_t *s_home_stat_pill[3];
static lv_obj_t *s_home_stat_val[3];
static lv_obj_t *s_home_stat_bar[3];

/* P1 Starter Select overlay (V8 circular silk-web medallions over moss cushions) */
static lv_obj_t *s_p1_layer;
static lv_obj_t *s_p1_pads[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p1_rings[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p1_eggs[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p1_titles[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p1_subs[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p1_dots[TARANTULA_SLOT_COUNT];

/* P3 Floating HUD (6 medallions + 4-feeder arc + 4-duration Pomodoro travel arc) */
static lv_obj_t *s_hud_layer;
static lv_obj_t *s_med_circles[MEDALLION_COUNT];
static lv_obj_t *s_med_icons[MEDALLION_COUNT];
static lv_obj_t *s_feed_bubbles[TARANTULA_FEEDER_COUNT];
static lv_obj_t *s_feed_icons[TARANTULA_FEEDER_COUNT];
static lv_obj_t *s_travel_bubbles[TRAVEL_DUR_COUNT];
static lv_obj_t *s_travel_lbls[TRAVEL_DUR_COUNT];
static lv_obj_t *s_sub_pointer;

/* P6..P9 Journal Card */
static lv_obj_t *s_journal_card;
static lv_obj_t *s_journal_dots[8];
static lv_obj_t *s_journal_title;
static lv_obj_t *s_journal_badge;
static lv_obj_t *s_journal_badge_lbl;

/* P6 Status widgets (3x2 grid: Hunger, Humidity, Mood, Silk, Growth, Personality) */
static lv_obj_t *s_p6_group;
static lv_obj_t *s_p6_stat_val[6];
static lv_obj_t *s_p6_stat_bar[6];
static lv_obj_t *s_p6_footer_box;
static lv_obj_t *s_p6_footer_lbl;

/* P7 Codex widgets (with 48x48 colored-pencil spider portraits) */
static lv_obj_t *s_p7_group;
static lv_obj_t *s_p7_cards[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p7_portraits[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p7_qbadges[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p7_name[TARANTULA_SLOT_COUNT];
static lv_obj_t *s_p7_sub[TARANTULA_SLOT_COUNT];

/* P8 Treasures widgets */
static lv_obj_t *s_p8_group;
static lv_obj_t *s_p8_cells[6];
static lv_obj_t *s_p8_icons[6];
static lv_obj_t *s_p8_names[6];
static lv_obj_t *s_p8_marks[6];

/* P9 Settings widgets */
static lv_obj_t *s_p9_group;
static lv_obj_t *s_p9_rows[5];
static lv_obj_t *s_p9_keys[5];
static lv_obj_t *s_p9_vals[5];

/* Travel Return Postcard */
static lv_obj_t *s_report_card;
static lv_obj_t *s_rep_dest;
static lv_obj_t *s_rep_story;
static lv_obj_t *s_rep_icon;
static lv_obj_t *s_rep_item;
static lv_obj_t *s_rep_rarity;

/* BLUFI Provisioning Card */
static lv_obj_t *s_blufi_card;
static lv_obj_t *s_blufi_state;
static lv_obj_t *s_blufi_detail;

static bool s_paused;
static uint8_t s_last_bg_idx = 0xFF;
static uint8_t s_last_slot = 0xFF;
static uint8_t s_last_page = 0xFF;
static float s_pan_x;
static float s_stage_y_ofs;
static float s_hud_slide_y;
static float s_card_slide_y;

static const lv_image_dsc_t *s_last_sp_prev;
static const lv_image_dsc_t *s_last_sp_a;
static const lv_image_dsc_t *s_last_sp_b;
static const lv_image_dsc_t *s_last_orn_src;
static const lv_image_dsc_t *s_last_feeder_src;
static const lv_image_dsc_t *s_last_emote_src;
static const lv_image_dsc_t *s_last_rep_src;
static const lv_image_dsc_t *s_last_cel_src;
static const lv_image_dsc_t *s_last_cloud_src[CLOUD_COUNT];
static const lv_image_dsc_t *s_last_p7_src[TARANTULA_SLOT_COUNT];
static const lv_image_dsc_t *s_last_p8_icons[6];

static void set_img_src_cached(lv_obj_t *img, const lv_image_dsc_t *src,
                               const lv_image_dsc_t **cache)
{
    if (*cache != src) {
        lv_image_set_src(img, src);
        *cache = src;
    }
}

static sp3d_bank_id_t sp3d_bank_for_slot(const spider_slot_t *s)
{
    if (s->species == SPIDER_SPECIES_JUMPING) {
        return SP3D_BANK_JUMPING;
    }
    bool show_adult = (s->stage >= STAGE_ADULT) || s->revealed ||
                      (s->activity == ACT_MOLT_REVEAL && s->molt_count >= 2u);
    if (show_adult) {
        if (s->species == SPIDER_SPECIES_PINKTOE) return SP3D_BANK_ADULT_PINKTOE;
        if (s->species == SPIDER_SPECIES_REDKNEE) return SP3D_BANK_ADULT_REDKNEE;
        return SP3D_BANK_ADULT_GBB;
    }
    bool show_juv = (s->stage == STAGE_JUVENILE) ||
                    (s->activity == ACT_MOLT_REVEAL && s->molt_count == 1u);
    if (show_juv) {
        if (s->species == SPIDER_SPECIES_PINKTOE) return SP3D_BANK_JUV_PINKTOE;
        if (s->species == SPIDER_SPECIES_REDKNEE) return SP3D_BANK_JUV_REDKNEE;
        return SP3D_BANK_JUV_GBB;
    }
    return SP3D_BANK_SLING;
}

static const sp3d_frame_t *sp3d_frame_for_slot(const spider_slot_t *s, uint8_t idx)
{
    sp3d_bank_id_t bank = sp3d_bank_for_slot(s);
    uint8_t f = (uint8_t)(idx % SP3D_FRAME_COUNT);
    return &g_sp3d_banks[bank][f];
}

static const lv_image_dsc_t *codex_portrait(uint8_t species)
{
    if (species == SPIDER_SPECIES_PINKTOE) return &asset_codex_pinktoe;
    if (species == SPIDER_SPECIES_REDKNEE) return &asset_codex_redknee;
    if (species == SPIDER_SPECIES_JUMPING) return &asset_codex_jumping;
    return &asset_codex_gbb;
}

static lv_obj_t *make_clean_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    return o;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *txt, const lv_font_t *font, uint32_t col)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
    lv_label_set_text(l, txt);
    return l;
}

static void set_visible(lv_obj_t *o, bool vis)
{
    if (!o) return;
    if (vis) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static const lv_image_dsc_t *bg_for_state(const tarantula_world_t *w, const tarantula_ui_state_t *ui)
{
    if (ui->page == PAGE_STARTER_SELECT) return &asset_bg_starter;
    switch (w->active_slot) {
    case 0:  return &asset_bg_canopy;
    case 1:  return &asset_bg_burrow;
    case 2:  return &asset_bg_silkvalley;
    default: return &asset_bg_fern;
    }
}

static const lv_image_dsc_t *feeder_icon(uint8_t feeder)
{
    switch (feeder) {
    case FEEDER_FRUIT_FLY: return &asset_ic_fly;
    case FEEDER_DUBIA:     return &asset_ic_dubia;
    case FEEDER_MEALWORM:  return &asset_ic_mealworm;
    default:               return &asset_ic_cricket;
    }
}

static const lv_image_dsc_t *treasure_icon(uint8_t tid)
{
    static const lv_image_dsc_t *const k_icons[TARANTULA_TREASURE_COUNT] = {
        &asset_ic_tr_00, &asset_ic_tr_01, &asset_ic_tr_02, &asset_ic_tr_03,
        &asset_ic_tr_04, &asset_ic_tr_05, &asset_ic_tr_06, &asset_ic_tr_07,
        &asset_ic_tr_08, &asset_ic_tr_09, &asset_ic_tr_10, &asset_ic_tr_11,
        &asset_ic_tr_12, &asset_ic_tr_13, &asset_ic_tr_14, &asset_ic_tr_15,
        &asset_ic_tr_16, &asset_ic_tr_17, &asset_ic_tr_18, &asset_ic_tr_19,
        &asset_ic_tr_20, &asset_ic_tr_21, &asset_ic_tr_22, &asset_ic_tr_23,
        &asset_ic_tr_24, &asset_ic_tr_25, &asset_ic_tr_26, &asset_ic_tr_27,
        &asset_ic_tr_28, &asset_ic_tr_29, &asset_ic_tr_30, &asset_ic_tr_31,
        &asset_ic_tr_32, &asset_ic_tr_33, &asset_ic_tr_34, &asset_ic_tr_35,
        &asset_ic_tr_36, &asset_ic_tr_37, &asset_ic_tr_38, &asset_ic_tr_39,
        &asset_ic_tr_40, &asset_ic_tr_41, &asset_ic_tr_42, &asset_ic_tr_43,
        &asset_ic_tr_44, &asset_ic_tr_45, &asset_ic_tr_46, &asset_ic_tr_47,
    };
    return k_icons[tid % TARANTULA_TREASURE_COUNT];
}

static void create_p1_layer(lv_obj_t *parent)
{
    s_p1_layer = make_clean_box(parent, 0, 0, 240, 320);

    lv_obj_t *t1 = make_label(s_p1_layer, "林间四处栖位", &tarantula_font_18, COL_INK);
    lv_obj_align(t1, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_t *t2 = make_label(s_p1_layer, "四枚丝绒卵囊 · 含可爱黑跳蛛", &tarantula_font_14, COL_SOFT);
    lv_obj_align(t2, LV_ALIGN_TOP_MID, 0, 56);

    static const char *const spot_names[TARANTULA_SLOT_COUNT] = {
        "树冠苔枝", "暖沙树洞", "枯藤丝谷", "露珠蕨叶",
    };
    static const char *const spot_subs[TARANTULA_SLOT_COUNT]  = {
        "一号·？？？", "二号·？？？", "三号·？？？", "四号·黑跳蛛",
    };
    static const uint32_t pad_cols[TARANTULA_SLOT_COUNT] = {
        0x8EB282u, 0xCEAA80u, 0xAEA0BEu, 0x7EB48Eu,
    };
    static const int cx_pos[TARANTULA_SLOT_COUNT] = { 66, 174, 66, 174 };
    static const int cy_pos[TARANTULA_SLOT_COUNT] = { 104, 104, 200, 200 };

    for (int i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        s_p1_pads[i] = make_clean_box(s_p1_layer, cx_pos[i] - 20, cy_pos[i] + 24, 40, 6);
        lv_obj_set_style_radius(s_p1_pads[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_p1_pads[i], lv_color_hex(pad_cols[i]), 0);
        lv_obj_set_style_bg_opa(s_p1_pads[i], LV_OPA_30, 0);

        s_p1_rings[i] = make_clean_box(s_p1_layer, cx_pos[i] - 26, cy_pos[i] - 26, 52, 52);
        lv_obj_set_style_radius(s_p1_rings[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_p1_rings[i], lv_color_hex(0xFAF5EAu), 0);
        lv_obj_set_style_bg_opa(s_p1_rings[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_p1_rings[i], 2, 0);
        lv_obj_set_style_border_color(s_p1_rings[i], lv_color_hex(COL_BORDER), 0);

        s_p1_eggs[i] = lv_image_create(s_p1_rings[i]);
        lv_image_set_src(s_p1_eggs[i], &asset_sp_egg_sac);
        lv_image_set_scale(s_p1_eggs[i], 188);
        lv_obj_center(s_p1_eggs[i]);

        /* Soft cream backing behind bottom row labels so text stays crisp over moss art */
        if (i >= 2) {
            lv_obj_t *lbl_bg = make_clean_box(s_p1_layer, cx_pos[i] - 42, cy_pos[i] + 30, 84, 34);
            lv_obj_set_style_radius(lbl_bg, 8, 0);
            lv_obj_set_style_bg_color(lbl_bg, lv_color_hex(0xFAF5E8u), 0);
            lv_obj_set_style_bg_opa(lbl_bg, LV_OPA_80, 0);
        }

        s_p1_titles[i] = make_label(s_p1_layer, spot_names[i], &tarantula_font_14, COL_INK);
        lv_obj_set_width(s_p1_titles[i], 84);
        lv_obj_set_style_text_align(s_p1_titles[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_p1_titles[i], cx_pos[i] - 42, cy_pos[i] + 32);

        s_p1_subs[i] = make_label(s_p1_layer, spot_subs[i], &tarantula_font_14, COL_SOFT);
        lv_obj_set_width(s_p1_subs[i], 84);
        lv_obj_set_style_text_align(s_p1_subs[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_p1_subs[i], cx_pos[i] - 42, cy_pos[i] + 48);

        s_p1_dots[i] = make_clean_box(s_p1_layer, 94 + i * 16, 288, 7, 7);
        lv_obj_set_style_radius(s_p1_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_p1_dots[i], LV_OPA_COVER, 0);
    }
}

static void create_hud_layer(lv_obj_t *parent)
{
    s_hud_layer = make_clean_box(parent, 0, 0, 240, 320);

    static const lv_image_dsc_t *const med_srcs[MEDALLION_COUNT] = {
        &asset_ic_feed, &asset_ic_mist, &asset_ic_travel,
        &asset_ic_habitat, &asset_ic_relics, &asset_ic_journal,
    };
    static const int med_cx[MEDALLION_COUNT] = { 23, 62, 100, 139, 178, 217 };
    for (int i = 0; i < MEDALLION_COUNT; ++i) {
        s_med_circles[i] = make_clean_box(s_hud_layer, med_cx[i] - 16, 266, 32, 32);
        lv_obj_set_style_radius(s_med_circles[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_med_circles[i], lv_color_hex(COL_KRAFT_HI), 0);
        lv_obj_set_style_bg_opa(s_med_circles[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_med_circles[i], 1, 0);
        lv_obj_set_style_border_color(s_med_circles[i], lv_color_hex(COL_BORDER), 0);

        s_med_icons[i] = lv_image_create(s_med_circles[i]);
        lv_image_set_src(s_med_icons[i], med_srcs[i]);
        lv_obj_center(s_med_icons[i]);
    }

    static const int feed_pos[TARANTULA_FEEDER_COUNT][2] = {
        { 22, 242 }, { 52, 228 }, { 84, 226 }, { 114, 236 },
    };
    for (int i = 0; i < TARANTULA_FEEDER_COUNT; ++i) {
        s_feed_bubbles[i] = make_clean_box(s_hud_layer, feed_pos[i][0] - 15, feed_pos[i][1] - 15, 30, 30);
        lv_obj_set_style_radius(s_feed_bubbles[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_feed_bubbles[i], lv_color_hex(COL_KRAFT_HI), 0);
        lv_obj_set_style_bg_opa(s_feed_bubbles[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_feed_bubbles[i], 1, 0);
        lv_obj_set_style_border_color(s_feed_bubbles[i], lv_color_hex(COL_BORDER), 0);

        s_feed_icons[i] = lv_image_create(s_feed_bubbles[i]);
        lv_image_set_src(s_feed_icons[i], feeder_icon((uint8_t)i));
        lv_obj_center(s_feed_icons[i]);
    }

    static const int travel_pos[TRAVEL_DUR_COUNT][2] = {
        { 34, 238 }, { 82, 224 }, { 132, 224 }, { 180, 238 },
    };
    static const char *const travel_tags[TRAVEL_DUR_COUNT] = { "5分", "10分", "15分", "20分" };
    for (int i = 0; i < TRAVEL_DUR_COUNT; ++i) {
        s_travel_bubbles[i] = make_clean_box(s_hud_layer, travel_pos[i][0] - 21, travel_pos[i][1] - 12, 42, 24);
        lv_obj_set_style_radius(s_travel_bubbles[i], 12, 0);
        lv_obj_set_style_bg_color(s_travel_bubbles[i], lv_color_hex(COL_KRAFT_HI), 0);
        lv_obj_set_style_bg_opa(s_travel_bubbles[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_travel_bubbles[i], 1, 0);
        lv_obj_set_style_border_color(s_travel_bubbles[i], lv_color_hex(COL_BORDER), 0);

        s_travel_lbls[i] = make_label(s_travel_bubbles[i], travel_tags[i], &tarantula_font_14, COL_INK);
        lv_obj_center(s_travel_lbls[i]);
    }

    s_sub_pointer = make_clean_box(s_hud_layer, 20, 256, 6, 6);
    lv_obj_set_style_radius(s_sub_pointer, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_sub_pointer, lv_color_hex(COL_ACCENT), 0);
    lv_obj_set_style_bg_opa(s_sub_pointer, LV_OPA_COVER, 0);
}

static void create_journal_card(lv_obj_t *parent)
{
    s_journal_card = make_clean_box(parent, 14, 152, 212, 154);
    lv_obj_set_style_radius(s_journal_card, 16, 0);
    lv_obj_set_style_bg_color(s_journal_card, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_journal_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_journal_card, 2, 0);
    lv_obj_set_style_border_color(s_journal_card, lv_color_hex(COL_BORDER), 0);

    for (int i = 0; i < 8; ++i) {
        s_journal_dots[i] = make_clean_box(s_journal_card, 72 + i * 9, 7, 5, 5);
        lv_obj_set_style_radius(s_journal_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_journal_dots[i], LV_OPA_COVER, 0);
    }

    s_journal_title = make_label(s_journal_card, "", &tarantula_font_14, COL_INK);
    lv_obj_set_pos(s_journal_title, 12, 18);
    lv_obj_set_width(s_journal_title, 120);
    lv_label_set_long_mode(s_journal_title, LV_LABEL_LONG_CLIP);

    s_journal_badge = make_clean_box(s_journal_card, 136, 16, 64, 18);
    lv_obj_set_style_radius(s_journal_badge, 9, 0);
    lv_obj_set_style_bg_color(s_journal_badge, lv_color_hex(COL_SAGE_BG), 0);
    lv_obj_set_style_bg_opa(s_journal_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_journal_badge, 1, 0);
    lv_obj_set_style_border_color(s_journal_badge, lv_color_hex(COL_SAGE), 0);
    s_journal_badge_lbl = make_label(s_journal_badge, "", &tarantula_font_14, COL_SAGE_TX);
    lv_obj_center(s_journal_badge_lbl);

    /* P6 Status Group (3x2 grid: Hunger, Humidity, Mood, Silk, Growth, Personality) */
    s_p6_group = make_clean_box(s_journal_card, 0, 38, 212, 112);
    static const char *const stat_names[6] = { "饱食", "湿度", "心情", "丝毯", "成长", "性格" };
    static const uint32_t stat_cols[6] = {
        COL_ACCENT, 0x5CA8A6u, 0xE47890u, 0x867AB8u, 0xD67282u, COL_SAGE
    };
    for (int i = 0; i < 6; ++i) {
        int sx = (i % 2 == 0) ? 12 : 110;
        int sy = (i / 2) * 26;
        lv_obj_t *n = make_label(s_p6_group, stat_names[i], &tarantula_font_14, COL_SOFT);
        lv_obj_set_pos(n, sx, sy);

        s_p6_stat_val[i] = make_label(s_p6_group, "0%", &tarantula_font_14, COL_INK);
        lv_obj_set_width(s_p6_stat_val[i], 50);
        lv_obj_set_style_text_align(s_p6_stat_val[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(s_p6_stat_val[i], sx + 38, sy);

        lv_obj_t *track = make_clean_box(s_p6_group, sx, sy + 16, 88, 5);
        lv_obj_set_style_radius(track, 2, 0);
        lv_obj_set_style_bg_color(track, lv_color_hex(COL_TRACK), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);

        s_p6_stat_bar[i] = make_clean_box(track, 0, 0, 44, 5);
        lv_obj_set_style_radius(s_p6_stat_bar[i], 2, 0);
        lv_obj_set_style_bg_color(s_p6_stat_bar[i], lv_color_hex(stat_cols[i]), 0);
        lv_obj_set_style_bg_opa(s_p6_stat_bar[i], LV_OPA_COVER, 0);
    }
    s_p6_footer_box = make_clean_box(s_p6_group, 10, 80, 192, 24);
    lv_obj_set_style_radius(s_p6_footer_box, 10, 0);
    lv_obj_set_style_bg_color(s_p6_footer_box, lv_color_hex(COL_SAGE_BG), 0);
    lv_obj_set_style_bg_opa(s_p6_footer_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_p6_footer_box, 1, 0);
    lv_obj_set_style_border_color(s_p6_footer_box, lv_color_hex(COL_SAGE), 0);
    s_p6_footer_lbl = make_label(s_p6_footer_box, "", &tarantula_font_14, COL_SAGE_TX);
    lv_obj_center(s_p6_footer_lbl);

    /* 4-Spider Switch & Codex Group (4 compact cards side by side) */
    s_p7_group = make_clean_box(s_journal_card, 0, 38, 212, 112);
    for (int i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        s_p7_cards[i] = make_clean_box(s_p7_group, 8 + i * 49, 4, 46, 98);
        lv_obj_set_style_radius(s_p7_cards[i], 9, 0);
        lv_obj_set_style_bg_color(s_p7_cards[i], lv_color_hex(0xF8F3E8u), 0);
        lv_obj_set_style_bg_opa(s_p7_cards[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_p7_cards[i], 1, 0);
        lv_obj_set_style_border_color(s_p7_cards[i], lv_color_hex(COL_BORDER), 0);

        s_p7_portraits[i] = lv_image_create(s_p7_cards[i]);
        lv_image_set_src(s_p7_portraits[i], &asset_codex_sling);
        lv_image_set_scale(s_p7_portraits[i], 208);
        lv_obj_align(s_p7_portraits[i], LV_ALIGN_TOP_MID, 0, 4);

        s_p7_qbadges[i] = make_clean_box(s_p7_cards[i], 6, 10, 34, 34);
        lv_obj_add_flag(s_p7_qbadges[i], LV_OBJ_FLAG_HIDDEN);

        s_p7_name[i] = make_label(s_p7_cards[i], "", &tarantula_font_14, COL_INK);
        lv_obj_align(s_p7_name[i], LV_ALIGN_BOTTOM_MID, 0, -20);
        s_p7_sub[i] = make_label(s_p7_cards[i], "", &tarantula_font_14, COL_SAGE_TX);
        lv_obj_align(s_p7_sub[i], LV_ALIGN_BOTTOM_MID, 0, -4);
    }

    /* P8 Treasures Group (2x3 grid = 6 items per page) */
    s_p8_group = make_clean_box(s_journal_card, 0, 38, 212, 112);
    for (int i = 0; i < 6; ++i) {
        int col = i % 3;
        int row = i / 3;
        s_p8_cells[i] = make_clean_box(s_p8_group, 10 + col * 65, 2 + row * 52, 60, 48);
        lv_obj_set_style_radius(s_p8_cells[i], 8, 0);
        lv_obj_set_style_bg_color(s_p8_cells[i], lv_color_hex(0xF8F3E8u), 0);
        lv_obj_set_style_bg_opa(s_p8_cells[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_p8_cells[i], 1, 0);
        lv_obj_set_style_border_color(s_p8_cells[i], lv_color_hex(COL_BORDER), 0);

        s_p8_icons[i] = lv_image_create(s_p8_cells[i]);
        lv_image_set_src(s_p8_icons[i], &asset_ic_tr_00);
        lv_image_set_scale(s_p8_icons[i], 192);
        lv_obj_align(s_p8_icons[i], LV_ALIGN_TOP_MID, 0, -2);

        s_p8_names[i] = make_label(s_p8_cells[i], "", &tarantula_font_14, COL_INK);
        lv_obj_align(s_p8_names[i], LV_ALIGN_BOTTOM_MID, 0, -2);

        s_p8_marks[i] = make_label(s_p8_cells[i], "", &tarantula_font_14, COL_ACCENT);
        lv_obj_set_pos(s_p8_marks[i], 44, 1);
    }

    /* P9 Settings Group */
    s_p9_group = make_clean_box(s_journal_card, 0, 36, 212, 114);
    for (int i = 0; i < 5; ++i) {
        s_p9_rows[i] = make_clean_box(s_p9_group, 10, 2 + i * 21, 192, 19);
        lv_obj_set_style_radius(s_p9_rows[i], 6, 0);
        lv_obj_set_style_bg_color(s_p9_rows[i], lv_color_hex(0xFAF6EEu), 0);
        lv_obj_set_style_bg_opa(s_p9_rows[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_p9_rows[i], 1, 0);
        lv_obj_set_style_border_color(s_p9_rows[i], lv_color_hex(COL_BORDER), 0);

        s_p9_keys[i] = make_label(s_p9_rows[i], "", &tarantula_font_14, COL_INK);
        lv_obj_align(s_p9_keys[i], LV_ALIGN_LEFT_MID, 6, 0);
        s_p9_vals[i] = make_label(s_p9_rows[i], "", &tarantula_font_14, COL_SOFT);
        lv_obj_align(s_p9_vals[i], LV_ALIGN_RIGHT_MID, -6, 0);
    }
}

static void create_report_and_blufi_cards(lv_obj_t *parent)
{
    s_report_card = make_clean_box(parent, 18, 60, 204, 208);
    lv_obj_set_style_radius(s_report_card, 16, 0);
    lv_obj_set_style_bg_color(s_report_card, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_report_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_report_card, 2, 0);
    lv_obj_set_style_border_color(s_report_card, lv_color_hex(COL_ACCENT), 0);

    lv_obj_t *rh = make_label(s_report_card, "远行归途见闻", &tarantula_font_18, COL_INK);
    lv_obj_align(rh, LV_ALIGN_TOP_MID, 0, 12);

    s_rep_dest = make_label(s_report_card, "", &tarantula_font_14, COL_SAGE_TX);
    lv_obj_align(s_rep_dest, LV_ALIGN_TOP_MID, 0, 38);

    s_rep_story = make_label(s_report_card, "", &tarantula_font_14, COL_INK);
    lv_obj_set_width(s_rep_story, 176);
    lv_obj_set_style_text_align(s_rep_story, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_rep_story, LV_ALIGN_TOP_MID, 0, 60);

    lv_obj_t *loot_box = make_clean_box(s_report_card, 16, 126, 172, 46);
    lv_obj_set_style_radius(loot_box, 10, 0);
    lv_obj_set_style_bg_color(loot_box, lv_color_hex(COL_SAGE_BG), 0);
    lv_obj_set_style_bg_opa(loot_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(loot_box, 1, 0);
    lv_obj_set_style_border_color(loot_box, lv_color_hex(COL_SAGE), 0);

    s_rep_icon = lv_image_create(loot_box);
    lv_obj_align(s_rep_icon, LV_ALIGN_LEFT_MID, 8, 0);
    s_rep_item = make_label(loot_box, "", &tarantula_font_14, COL_INK);
    lv_obj_set_pos(s_rep_item, 48, 6);
    s_rep_rarity = make_label(loot_box, "", &tarantula_font_14, COL_ACCENT);
    lv_obj_set_pos(s_rep_rarity, 48, 25);

    lv_obj_t *foot = make_label(s_report_card, "轻按确认收进遗物珍藏", &tarantula_font_14, COL_SOFT);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -10);

    s_blufi_card = make_clean_box(parent, 18, 66, 204, 188);
    lv_obj_set_style_radius(s_blufi_card, 16, 0);
    lv_obj_set_style_bg_color(s_blufi_card, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_blufi_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_blufi_card, 2, 0);
    lv_obj_set_style_border_color(s_blufi_card, lv_color_hex(COL_BORDER), 0);

    lv_obj_t *bh = make_label(s_blufi_card, "Wi-Fi 热点配网", &tarantula_font_18, COL_INK);
    lv_obj_align(bh, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_t *bname = make_label(s_blufi_card, "手机连热点：Tarantula-Nest", &tarantula_font_14, COL_SAGE_TX);
    lv_obj_align(bname, LV_ALIGN_TOP_MID, 0, 42);
    lv_obj_t *badv = make_label(s_blufi_card, "网页配网：192.168.4.1", &tarantula_font_14, COL_SOFT);
    lv_obj_align(badv, LV_ALIGN_TOP_MID, 0, 62);

    s_blufi_state = make_label(s_blufi_card, "", &tarantula_font_14, COL_INK);
    lv_obj_set_width(s_blufi_state, 180);
    lv_obj_set_style_text_align(s_blufi_state, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_blufi_state, LV_ALIGN_TOP_MID, 0, 92);

    s_blufi_detail = make_label(s_blufi_card, "", &tarantula_font_14, COL_SOFT);
    lv_obj_set_width(s_blufi_detail, 180);
    lv_obj_set_style_text_align(s_blufi_detail, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_blufi_detail, LV_ALIGN_BOTTOM_MID, 0, -14);
}

void tarantula_ui_create(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                         const spider_anim_ctx_t *anim)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(s_scr, 0, 0);
    lv_obj_set_style_pad_all(s_scr, 0, 0);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(COL_PAPER), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);

    s_bg_img = lv_image_create(s_scr);
    lv_obj_set_pos(s_bg_img, 0, 0);
    lv_image_set_src(s_bg_img, bg_for_state(w, ui));

    /* Sky gradient band + Sun/Moon + drifting clouds (behind spider & habitat props) */
    s_sky_band = make_clean_box(s_scr, 0, 0, 240, 158);
    lv_obj_set_style_bg_grad_dir(s_sky_band, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(s_sky_band, 0, 0);
    lv_obj_set_style_bg_grad_stop(s_sky_band, 255, 0);
    lv_obj_set_style_bg_grad_opa(s_sky_band, LV_OPA_TRANSP, 0);

    s_celestial_img = lv_image_create(s_scr);
    lv_image_set_src(s_celestial_img, &asset_sky_sun_day);
    lv_obj_set_pos(s_celestial_img, 156, 22);

    for (int i = 0; i < CLOUD_COUNT; ++i) {
        s_clouds[i] = lv_image_create(s_scr);
        lv_image_set_src(s_clouds[i], (i == 1) ? &asset_sky_cloud_soft : &asset_sky_cloud_light);
        lv_obj_set_pos(s_clouds[i], 12 + i * 74, 34 + i * 12);
    }

    s_silk_mat = lv_image_create(s_scr);
    lv_image_set_src(s_silk_mat, &asset_sp_silk_mat);
    lv_image_set_pivot(s_silk_mat, asset_sp_silk_mat.header.w / 2, asset_sp_silk_mat.header.h / 2);
    lv_image_set_antialias(s_silk_mat, true);

    s_ornament_img = lv_image_create(s_scr);
    lv_obj_set_pos(s_ornament_img, 182, 212);

    s_exuvia_img = lv_image_create(s_scr);
    lv_image_set_src(s_exuvia_img, &asset_sp_exuvia);

    s_egg_img = lv_image_create(s_scr);
    lv_image_set_src(s_egg_img, &asset_sp_egg_sac);

    s_leaf_note_img = lv_image_create(s_scr);
    lv_image_set_src(s_leaf_note_img, &asset_sp_leaf_note);
    s_away_pill = make_clean_box(s_scr, 54, 218, 132, 24);
    lv_obj_set_style_radius(s_away_pill, 12, 0);
    lv_obj_set_style_bg_color(s_away_pill, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_away_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_away_pill, 1, 0);
    lv_obj_set_style_border_color(s_away_pill, lv_color_hex(COL_ACCENT), 0);
    s_away_lbl = make_label(s_away_pill, "", &tarantula_font_14, COL_INK);
    lv_obj_center(s_away_lbl);

    /* Soft moss-plane shadow under airborne jumping-spider leaps */
    s_jump_air_shadow = make_clean_box(s_scr, 98, 182, 44, 13);
    lv_obj_set_style_radius(s_jump_air_shadow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_jump_air_shadow, lv_color_hex(0x4E3A2Au), 0);
    lv_obj_set_style_bg_opa(s_jump_air_shadow, LV_OPA_30, 0);
    set_visible(s_jump_air_shadow, false);

    /* Three layered 1:1 native true-3D spider sprites (zero 2D scale/rotation) */
    s_spider_prev_img = lv_image_create(s_scr);
    s_spider_a_img = lv_image_create(s_scr);
    s_spider_b_img = lv_image_create(s_scr);

    s_feeder_img = lv_image_create(s_scr);
    lv_image_set_src(s_feeder_img, &asset_ic_dubia);

    s_emote_img = lv_image_create(s_scr);
    lv_image_set_src(s_emote_img, &asset_sp_emote_heart);
    set_visible(s_emote_img, false);

    s_reveal_ribbon = make_clean_box(s_scr, 26, 272, 188, 24);
    lv_obj_set_style_radius(s_reveal_ribbon, 12, 0);
    lv_obj_set_style_bg_color(s_reveal_ribbon, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_reveal_ribbon, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_reveal_ribbon, 1, 0);
    lv_obj_set_style_border_color(s_reveal_ribbon, lv_color_hex(COL_BORDER), 0);
    s_reveal_lbl = make_label(s_reveal_ribbon, "", &tarantula_font_14, COL_INK);
    lv_obj_center(s_reveal_lbl);

    /* Foreground day/night mood veil, feathered gradient mist & thunder lightning flash (below HUD/cards) */
    s_scene_tint = make_clean_box(s_scr, 0, 0, 240, 320);
    s_fog_top = make_clean_box(s_scr, 0, 0, 240, 128);
    lv_obj_set_style_bg_grad_dir(s_fog_top, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(s_fog_top, LV_OPA_50, 0);
    lv_obj_set_style_bg_grad_opa(s_fog_top, LV_OPA_TRANSP, 0);
    s_fog_bot = make_clean_box(s_scr, 0, 176, 240, 144);
    lv_obj_set_style_bg_grad_dir(s_fog_bot, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(s_fog_bot, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_grad_opa(s_fog_bot, LV_OPA_60, 0);
    s_lightning_veil = make_clean_box(s_scr, 0, 0, 240, 320);
    lv_obj_set_style_bg_color(s_lightning_veil, lv_color_hex(0xEEF5FFu), 0);

    for (int i = 0; i < PARTICLE_COUNT; ++i) {
        s_part_x[i] = 16.0f + (float)((i * 29) % 208);
        s_part_y[i] = 28.0f + (float)((i * 43) % 230);
        s_particles[i] = make_clean_box(s_scr, (int)s_part_x[i], (int)s_part_y[i], 2, 2);
        lv_obj_set_style_radius(s_particles[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFFFFFu), 0);
        lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_60, 0);
    }

    /* Top-left compact time + weather + temperature pill */
    s_top_bar = make_clean_box(s_scr, 16, 11, 136, 20);
    lv_obj_set_style_radius(s_top_bar, 10, 0);
    lv_obj_set_style_bg_color(s_top_bar, lv_color_hex(0xFAF5E8u), 0);
    lv_obj_set_style_bg_opa(s_top_bar, LV_OPA_80, 0);
    lv_obj_set_style_border_width(s_top_bar, 1, 0);
    lv_obj_set_style_border_color(s_top_bar, lv_color_hex(0xDFD3C0u), 0);
    s_top_lbl = make_label(s_top_bar, "", &tarantula_font_14, COL_INK);
    lv_obj_center(s_top_lbl);

    /* Top-right numeric battery percentage + centered icon pill */
    s_bat_pill = make_clean_box(s_scr, 156, 11, 68, 20);
    lv_obj_set_style_radius(s_bat_pill, 10, 0);
    lv_obj_set_style_bg_color(s_bat_pill, lv_color_hex(0xFAF5E8u), 0);
    lv_obj_set_style_bg_opa(s_bat_pill, LV_OPA_80, 0);
    lv_obj_set_style_border_width(s_bat_pill, 1, 0);
    lv_obj_set_style_border_color(s_bat_pill, lv_color_hex(0xDFD3C0u), 0);
    s_bat_lbl = make_label(s_bat_pill, "--", &tarantula_font_14, COL_INK);
    lv_obj_set_width(s_bat_lbl, 36);
    lv_obj_set_style_text_align(s_bat_lbl, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(s_bat_lbl, LV_ALIGN_LEFT_MID, 3, 0);

    s_bat_body = make_clean_box(s_bat_pill, 43, 4, 17, 10);
    lv_obj_set_style_radius(s_bat_body, 3, 0);
    lv_obj_set_style_bg_color(s_bat_body, lv_color_hex(0xFAF5E8u), 0);
    lv_obj_set_style_bg_opa(s_bat_body, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_bat_body, 1, 0);
    lv_obj_set_style_border_color(s_bat_body, lv_color_hex(0x7C6A5Au), 0);
    s_bat_tip = make_clean_box(s_bat_pill, 60, 7, 2, 4);
    lv_obj_set_style_radius(s_bat_tip, 1, 0);
    lv_obj_set_style_bg_color(s_bat_tip, lv_color_hex(0x7C6A5Au), 0);
    lv_obj_set_style_bg_opa(s_bat_tip, LV_OPA_90, 0);
    /* Inner box of 17x10 with 1px border is 15x8 -> (1,1,w,6) gives exact 1px margin all around */
    s_bat_fill = make_clean_box(s_bat_body, 1, 1, 13, 6);
    lv_obj_set_style_radius(s_bat_fill, 1, 0);
    lv_obj_set_style_bg_color(s_bat_fill, lv_color_hex(0x6CAE76u), 0);
    lv_obj_set_style_bg_opa(s_bat_fill, LV_OPA_COVER, 0);

    /* Home-idle bottom triple frosted pills: Hunger, Humidity & Mood */
    static const char *const home_stat_names[3] = { "饱食", "湿度", "心情" };
    static const uint32_t home_stat_cols[3] = { COL_ACCENT, 0x5CA8A6u, 0xE47890u };
    static const int home_stat_x[3] = { 12, 86, 160 };
    for (int i = 0; i < 3; ++i) {
        s_home_stat_pill[i] = make_clean_box(s_scr, home_stat_x[i], 278, 68, 26);
        lv_obj_set_style_radius(s_home_stat_pill[i], 10, 0);
        lv_obj_set_style_bg_color(s_home_stat_pill[i], lv_color_hex(0xFAF5E8u), 0);
        lv_obj_set_style_bg_opa(s_home_stat_pill[i], LV_OPA_90, 0);
        lv_obj_set_style_border_width(s_home_stat_pill[i], 1, 0);
        lv_obj_set_style_border_color(s_home_stat_pill[i], lv_color_hex(0xDFD3C0u), 0);

        lv_obj_t *nlbl = make_label(s_home_stat_pill[i], home_stat_names[i], &tarantula_font_14, COL_SOFT);
        lv_obj_set_pos(nlbl, 5, 1);

        s_home_stat_val[i] = make_label(s_home_stat_pill[i], "0%", &tarantula_font_14, COL_INK);
        lv_obj_set_width(s_home_stat_val[i], 33);
        lv_obj_set_style_text_align(s_home_stat_val[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(s_home_stat_val[i], 30, 1);

        lv_obj_t *htrack = make_clean_box(s_home_stat_pill[i], 6, 18, 56, 4);
        lv_obj_set_style_radius(htrack, 2, 0);
        lv_obj_set_style_bg_color(htrack, lv_color_hex(COL_TRACK), 0);
        lv_obj_set_style_bg_opa(htrack, LV_OPA_COVER, 0);

        s_home_stat_bar[i] = make_clean_box(htrack, 0, 0, 28, 4);
        lv_obj_set_style_radius(s_home_stat_bar[i], 2, 0);
        lv_obj_set_style_bg_color(s_home_stat_bar[i], lv_color_hex(home_stat_cols[i]), 0);
        lv_obj_set_style_bg_opa(s_home_stat_bar[i], LV_OPA_COVER, 0);
    }

    create_p1_layer(s_scr);
    create_hud_layer(s_scr);
    create_journal_card(s_scr);
    create_report_and_blufi_cards(s_scr);

    s_toast_box = make_clean_box(s_scr, 22, 36, 196, 24);
    lv_obj_set_style_radius(s_toast_box, 12, 0);
    lv_obj_set_style_bg_color(s_toast_box, lv_color_hex(COL_KRAFT_HI), 0);
    lv_obj_set_style_bg_opa(s_toast_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_toast_box, 1, 0);
    lv_obj_set_style_border_color(s_toast_box, lv_color_hex(COL_ACCENT), 0);
    s_toast_lbl = make_label(s_toast_box, "", &tarantula_font_14, COL_INK);
    lv_obj_center(s_toast_lbl);

    lv_screen_load(s_scr);
    tarantula_ui_render(w, ui, anim, NULL, -1);
}

void tarantula_ui_set_paused(bool paused)
{
    s_paused = paused;
}

static void render_atmosphere(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                              const spider_anim_ctx_t *anim)
{
    bool is_starter = (ui->page == PAGE_STARTER_SELECT);
    weather_kind_t wk = (w->weather < TARANTULA_WEATHER_COUNT)
                      ? (weather_kind_t)w->weather : WEATHER_CLEAR;
    day_phase_t phase = tarantula_get_day_phase(w);
    float t_sec = (float)anim->total_ms * 0.001f;

    /* 1. Upper sky gradient band */
    uint32_t sky_col = COL_PAPER;
    lv_opa_t sky_opa = LV_OPA_TRANSP;
    if (!is_starter) {
        if (wk == WEATHER_THUNDER) {
            sky_col = (phase == DAY_NIGHT) ? 0x1A243Cu : 0x5A6A82u;
            sky_opa = LV_OPA_50;
        } else if (phase == DAY_NIGHT) {
            sky_col = 0x1E2F5Au;
            sky_opa = LV_OPA_50;
        } else if (phase == DAY_DAWN) {
            sky_col = 0xF5BCA8u;
            sky_opa = LV_OPA_40;
        } else if (phase == DAY_DUSK) {
            sky_col = (wk == WEATHER_RAIN || wk == WEATHER_DRIZZLE) ? 0x9C868Eu : 0xEA9A5Eu;
            sky_opa = LV_OPA_40;
        } else if (wk == WEATHER_RAIN || wk == WEATHER_DRIZZLE) {
            sky_col = 0x8CA2B6u;
            sky_opa = LV_OPA_30;
        } else if (wk == WEATHER_CLOUDY) {
            sky_col = 0xB8C2CCu;
            sky_opa = LV_OPA_20;
        } else if (wk == WEATHER_CLEAR) {
            sky_col = 0xFFF3CCu;
            sky_opa = LV_OPA_20;
        }
    }
    set_visible(s_sky_band, sky_opa > LV_OPA_TRANSP);
    if (sky_opa > LV_OPA_TRANSP) {
        lv_obj_set_style_bg_color(s_sky_band, lv_color_hex(sky_col), 0);
        lv_obj_set_style_bg_grad_color(s_sky_band, lv_color_hex(sky_col), 0);
        lv_obj_set_style_bg_opa(s_sky_band, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_main_opa(s_sky_band, sky_opa, 0);
        lv_obj_set_style_bg_grad_opa(s_sky_band, LV_OPA_TRANSP, 0);
    }

    /* 2. Hand-painted watercolor & colored-pencil Sun / Crescent Moon (Clear & Windy only) */
    bool show_celestial = !is_starter && (wk == WEATHER_CLEAR || wk == WEATHER_WINDY);
    set_visible(s_celestial_img, show_celestial);
    if (show_celestial) {
        const lv_image_dsc_t *csrc = &asset_sky_sun_day;
        int cx = 186, cy = 62;
        lv_opa_t copa = LV_OPA_90;
        if (phase == DAY_DAWN) {
            csrc = &asset_sky_sun_dawn;
            cx = 50; cy = 64;
        } else if (phase == DAY_NOON) {
            csrc = &asset_sky_sun_day;
            cx = 188; cy = 60;
            copa = LV_OPA_80;
        } else if (phase == DAY_DUSK) {
            csrc = &asset_sky_sun_dusk;
            cx = 184; cy = 64;
        } else {
            csrc = &asset_sky_moon;
            cx = 188; cy = 60;
            copa = LV_OPA_COVER;
        }
        set_img_src_cached(s_celestial_img, csrc, &s_last_cel_src);
        lv_obj_set_pos(s_celestial_img, cx - (int)(csrc->header.w / 2), cy - (int)(csrc->header.h / 2));
        lv_obj_set_style_image_opa(s_celestial_img, copa, 0);
    }

    /* 3. Hand-painted watercolor & colored-pencil billowing clouds (Cloudy / Rainy / Snowy) */
    bool show_clouds = !is_starter &&
                       (wk == WEATHER_CLOUDY || wk == WEATHER_DRIZZLE ||
                        wk == WEATHER_RAIN || wk == WEATHER_THUNDER || wk == WEATHER_SNOW);
    bool storm_style = (wk == WEATHER_RAIN || wk == WEATHER_THUNDER);
    lv_opa_t cl_opa = (wk == WEATHER_THUNDER) ? LV_OPA_90
                    : (wk == WEATHER_RAIN) ? LV_OPA_80
                    : (phase == DAY_NIGHT) ? LV_OPA_70 : LV_OPA_90;
    for (int i = 0; i < CLOUD_COUNT; ++i) {
        set_visible(s_clouds[i], show_clouds);
        if (show_clouds) {
            const lv_image_dsc_t *clsrc = storm_style ? &asset_sky_cloud_storm
                                        : ((i == 1) ? &asset_sky_cloud_soft : &asset_sky_cloud_light);
            set_img_src_cached(s_clouds[i], clsrc, &s_last_cloud_src[i]);
            float speed = (wk == WEATHER_THUNDER) ? 8.0f : (3.6f + (float)i * 1.1f);
            int span = 330;
            int x = ((int)(t_sec * speed + (float)(i * 112)) % span) - 88;
            int y = 34 + (i % 2) * 18 + (i == 2 ? 8 : 0);
            lv_obj_set_pos(s_clouds[i], x, y);
            lv_obj_set_style_image_opa(s_clouds[i], cl_opa, 0);
        }
    }

    /* 4. Full-scene foreground day/night & weather mood tint (preserves crisp colored-pencil ink) */
    uint32_t tint_col = COL_PAPER;
    lv_opa_t tint_opa = LV_OPA_TRANSP;
    if (!is_starter) {
        if (wk == WEATHER_THUNDER) {
            tint_col = (phase == DAY_NIGHT) ? 0x182442u : 0x42546Cu;
            tint_opa = (phase == DAY_NIGHT) ? LV_OPA_40 : LV_OPA_20;
        } else if (phase == DAY_NIGHT) {
            tint_col = (wk == WEATHER_FOG) ? 0x4E607Cu : 0x1A2A50u;
            tint_opa = (wk == WEATHER_RAIN) ? LV_OPA_40 : LV_OPA_30;
        } else if (phase == DAY_DUSK) {
            tint_col = (wk == WEATHER_FOG) ? 0xE8D2BEu : 0xDE8842u;
            tint_opa = (wk == WEATHER_FOG) ? LV_OPA_30 : LV_OPA_20;
        } else if (phase == DAY_DAWN) {
            tint_col = (wk == WEATHER_FOG) ? 0xF2E2DCu : 0xF2B2A0u;
            tint_opa = (wk == WEATHER_FOG) ? LV_OPA_30 : LV_OPA_10;
        } else {
            if (wk == WEATHER_FOG) {
                tint_col = 0xF4F2ECu;
                tint_opa = LV_OPA_20;
            } else if (wk == WEATHER_RAIN) {
                tint_col = 0x526C84u;
                tint_opa = LV_OPA_10;
            } else if (wk == WEATHER_CLOUDY) {
                tint_col = 0x8C98A6u;
                tint_opa = LV_OPA_10;
            }
        }
    }
    set_visible(s_scene_tint, tint_opa > LV_OPA_TRANSP);
    if (tint_opa > LV_OPA_TRANSP) {
        lv_obj_set_style_bg_color(s_scene_tint, lv_color_hex(tint_col), 0);
        lv_obj_set_style_bg_opa(s_scene_tint, tint_opa, 0);
    }

    /* 5. Softly feathered vertical-gradient morning/evening mist (WEATHER_FOG only) */
    bool show_fog = !is_starter && (wk == WEATHER_FOG);
    set_visible(s_fog_top, show_fog);
    set_visible(s_fog_bot, show_fog);
    if (show_fog) {
        uint32_t fcol = (phase == DAY_NIGHT) ? 0xAEBED6u : 0xFAF8F2u;
        lv_obj_set_style_bg_color(s_fog_top, lv_color_hex(fcol), 0);
        lv_obj_set_style_bg_grad_color(s_fog_top, lv_color_hex(fcol), 0);
        lv_obj_set_style_bg_opa(s_fog_top, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_fog_bot, lv_color_hex(fcol), 0);
        lv_obj_set_style_bg_grad_color(s_fog_bot, lv_color_hex(fcol), 0);
        lv_obj_set_style_bg_opa(s_fog_bot, LV_OPA_COVER, 0);
    }

    /* 6. Periodic gentle lightning double-flash (WEATHER_THUNDER only) */
    bool flash_on = false;
    lv_opa_t flash_opa = LV_OPA_TRANSP;
    if (!is_starter && wk == WEATHER_THUNDER) {
        uint32_t cyc = anim->total_ms % 4600u;
        if (cyc >= 100u && cyc <= 190u) {
            flash_on = true;
            flash_opa = LV_OPA_50;
        } else if (cyc >= 250u && cyc <= 325u) {
            flash_on = true;
            flash_opa = LV_OPA_30;
        }
    }
    set_visible(s_lightning_veil, flash_on);
    if (flash_on) {
        lv_obj_set_style_bg_opa(s_lightning_veil, flash_opa, 0);
    }
}

static void render_particles(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                             const spider_slot_t *s, const spider_anim_ctx_t *anim, int stage_y)
{
    bool is_starter = (ui->page == PAGE_STARTER_SELECT);
    weather_kind_t wk = (w->weather < TARANTULA_WEATHER_COUNT)
                      ? (weather_kind_t)w->weather : WEATHER_CLEAR;
    day_phase_t phase = tarantula_get_day_phase(w);
    float t_sec = (float)anim->total_ms * 0.001f;

    bool show_mist = !is_starter && (s->activity == ACT_MIST);
    bool show_silk_spin = !is_starter && (anim->current.silk_spin_active != 0u);
    bool show_walk_steps = !is_starter && (s->activity == ACT_INTERACT_WALK);
    bool show_spark = !is_starter && ((anim->current.sparkle > 0.1f) || (s->activity == ACT_TRAVEL_RETURN_WAIT));
    bool show_rain = !is_starter && (wk == WEATHER_DRIZZLE || wk == WEATHER_RAIN || wk == WEATHER_THUNDER);
    bool show_snow = !is_starter && (wk == WEATHER_SNOW);
    bool show_wind = !is_starter && (wk == WEATHER_WINDY);
    bool show_fog = !is_starter && (wk == WEATHER_FOG);
    bool show_fireflies = !is_starter && (phase == DAY_NIGHT) &&
                          (wk == WEATHER_CLEAR || wk == WEATHER_CLOUDY);
    bool show_sun_motes = !is_starter && (phase != DAY_NIGHT) && (wk == WEATHER_CLEAR);
    bool show_frost = !is_starter && tarantula_is_frost_only(w) && !show_fireflies;
    bool any = show_mist || show_silk_spin || show_walk_steps || show_spark || show_rain ||
               show_snow || show_wind || show_fog || show_fireflies || show_sun_motes || show_frost;

    float mist_t = (s->activity_dur_ms > 0u) ? ((float)s->activity_ms / (float)s->activity_dur_ms) : 0.0f;

    for (int i = 0; i < PARTICLE_COUNT; ++i) {
        if (!any) {
            set_visible(s_particles[i], false);
            continue;
        }
        set_visible(s_particles[i], true);
        if (show_mist) {
            if (mist_t < 0.34f) {
                /* Stage A: cool-blue fine mist droplets drifting down onto spider */
                s_part_y[i] += 2.8f;
                if (s_part_y[i] > 214.0f || s_part_y[i] < 46.0f) {
                    s_part_y[i] = 48.0f + (float)((i * 19) % 44);
                    s_part_x[i] = 56.0f + (float)((i * 17 + (int)(anim->total_ms / 12)) % 128);
                }
                lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0x7EC4DCu), 0);
                lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_80, 0);
                lv_obj_set_size(s_particles[i], 2, 4);
                lv_obj_set_pos(s_particles[i], (int)s_part_x[i], (int)s_part_y[i] + stage_y);
            } else {
                /* Stage B/C: vigorous radial water-droplet spray flung off wet fur */
                float sp = (mist_t - 0.34f) / 0.66f;
                float cyc = fmodf(sp * 2.6f + (float)i * 0.17f, 1.0f);
                float ang = ((float)i / (float)PARTICLE_COUNT) * 2.0f * (float)M_PI;
                float dist = 24.0f + cyc * 58.0f;
                int dx = (int)(cosf(ang) * dist * 1.15f);
                int dy = (int)(sinf(ang) * dist * 0.68f - 18.0f * cyc + 34.0f * cyc * cyc);
                uint32_t dcol = (i % 3 == 0) ? 0xE8FCFFu : 0x76D4ECu;
                int opa = (int)(235.0f * (1.0f - cyc * 0.72f));
                int sz = (i % 3 == 0) ? 3 : 2;
                lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(dcol), 0);
                lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)opa, 0);
                lv_obj_set_size(s_particles[i], sz, sz);
                lv_obj_set_pos(s_particles[i], (int)anim->current.body_x + dx,
                               (int)anim->current.body_y - 4 + dy + stage_y);
            }
        } else if (show_silk_spin) {
            /* Pearlescent ivory-white silk beads/threads trailing off rear spinnerets onto mat */
            if (i >= 12) {
                set_visible(s_particles[i], false);
                continue;
            }
            float phase = t_sec * 3.8f + (float)i * 0.52f;
            float ring_r = 22.0f + (float)(i % 4) * 9.0f;
            int sx = (i < 4)
                   ? (int)(anim->current.body_x + 18.0f + (float)i * 5.0f * cosf(phase))
                   : (int)(120.0f + cosf(phase * 0.65f + (float)i * 0.78f) * ring_r);
            int sy = (i < 4)
                   ? (int)(anim->current.body_y - 12.0f + (float)i * 6.0f)
                   : (int)(178.0f + sinf(phase * 0.65f + (float)i * 0.78f) * (ring_r * 0.52f));
            uint32_t scol = (i % 2 == 0) ? 0xFFFDF6u : 0xEAE0CEu;
            int opa = 150 + (int)(95.0f * (0.5f + 0.5f * sinf(phase * 1.6f)));
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(scol), 0);
            lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)opa, 0);
            lv_obj_set_size(s_particles[i], (i % 3 == 0) ? 4 : 3, (i % 3 == 0) ? 2 : 3);
            lv_obj_set_pos(s_particles[i], sx, sy + stage_y);
        } else if (show_walk_steps) {
            /* Subtle warm bark/moss paw-step dust motes kicking up near spider's tarsi */
            if (i >= 6) {
                set_visible(s_particles[i], false);
                continue;
            }
            float cyc = fmodf(t_sec * 2.8f + (float)i * 0.27f, 1.0f);
            int side = (i % 2 == 0) ? -1 : 1;
            int wx = (int)anim->current.body_x + side * (16 + i * 5) - (int)(cyc * 10.0f * side);
            int wy = (int)anim->current.body_y + 26 + (i % 3) * 4 - (int)(cyc * 8.0f);
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xCEB490u), 0);
            lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)(165.0f * (1.0f - cyc)), 0);
            lv_obj_set_size(s_particles[i], (i % 2 == 0) ? 3 : 2, 2);
            lv_obj_set_pos(s_particles[i], wx, wy + stage_y);
        } else if (show_spark) {
            static const int sp_dx[PARTICLE_COUNT] = { -42, -24, -6, 14, 34, 48, -32, -12, 8, 28, 42, -18, 2, 22, -38, 18 };
            static const int sp_dy[PARTICLE_COUNT] = { -58, -74, -66, -80, -56, -42, -36, -50, -34, -72, -60, -84, -46, -64, -28, -38 };
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xE8C27Au), 0);
            int tw = 110 + (int)(110.0f * (0.5f + 0.5f * sinf(t_sec * 5.0f + (float)i * 1.1f)));
            lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)tw, 0);
            int sz = (i % 3 == 0) ? 3 : 2;
            lv_obj_set_size(s_particles[i], sz, sz);
            lv_obj_set_pos(s_particles[i], (int)anim->current.body_x + sp_dx[i],
                           (int)anim->current.body_y + sp_dy[i] + stage_y);
        } else if (show_rain) {
            /* Drizzle / Rain / Thunder with distinct drop size, density, and velocity */
            if (wk == WEATHER_DRIZZLE && i >= 10) {
                set_visible(s_particles[i], false);
                continue;
            }
            float vy = (wk == WEATHER_THUNDER) ? 5.6f : (wk == WEATHER_RAIN ? 4.3f : 2.5f);
            float vx = (wk == WEATHER_THUNDER) ? -1.4f : (wk == WEATHER_RAIN ? -0.9f : -0.35f);
            s_part_y[i] += vy;
            s_part_x[i] += vx;
            if (s_part_y[i] > 286.0f || s_part_x[i] < 6.0f) {
                s_part_y[i] = 28.0f + (float)((i * 13) % 24);
                s_part_x[i] = (float)(16 + ((i * 37 + (int)(anim->total_ms / 11)) % 216));
            }
            uint32_t rcol = (phase == DAY_NIGHT) ? 0xA8C4DCu
                          : (wk == WEATHER_THUNDER ? 0x587892u : 0x7696AEu);
            lv_opa_t ropa = (wk == WEATHER_THUNDER) ? LV_OPA_70
                          : (wk == WEATHER_RAIN ? LV_OPA_60 : LV_OPA_50);
            int rw = (wk == WEATHER_DRIZZLE) ? 1 : 2;
            int rh = (wk == WEATHER_THUNDER) ? 10 : (wk == WEATHER_RAIN ? 8 : 5);
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(rcol), 0);
            lv_obj_set_style_bg_opa(s_particles[i], ropa, 0);
            lv_obj_set_size(s_particles[i], rw, rh);
            lv_obj_set_pos(s_particles[i], (int)s_part_x[i], (int)s_part_y[i]);
        } else if (show_snow) {
            float vy = 0.85f + (float)(i % 3) * 0.28f;
            s_part_y[i] += vy;
            s_part_x[i] += sinf(t_sec * 1.6f + (float)i * 0.9f) * 0.55f;
            if (s_part_y[i] > 284.0f) {
                s_part_y[i] = 26.0f;
                s_part_x[i] = (float)(16 + ((i * 41 + (int)(anim->total_ms / 17)) % 208));
            }
            int sz = (i % 4 == 0) ? 4 : ((i % 2 == 0) ? 3 : 2);
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFFFFFu), 0);
            lv_obj_set_style_bg_opa(s_particles[i], (i % 3 == 0) ? LV_OPA_90 : LV_OPA_70, 0);
            lv_obj_set_size(s_particles[i], sz, sz);
            lv_obj_set_pos(s_particles[i], (int)s_part_x[i], (int)s_part_y[i]);
        } else if (show_wind) {
            /* Woodland leaves & dandelion fluff swept diagonally by gentle forest breeze */
            if (i >= 12) {
                set_visible(s_particles[i], false);
                continue;
            }
            float vx = 2.1f + (float)(i % 3) * 0.65f;
            float vy = 0.45f + sinf(t_sec * 2.8f + (float)i * 1.2f) * 0.75f;
            s_part_x[i] += vx;
            s_part_y[i] += vy;
            if (s_part_x[i] > 236.0f || s_part_y[i] > 278.0f || s_part_y[i] < 26.0f) {
                s_part_x[i] = 6.0f + (float)((i * 7) % 18);
                s_part_y[i] = 44.0f + (float)((i * 31 + (int)(anim->total_ms / 23)) % 200);
            }
            static const uint32_t leaf_cols[3] = { 0x6F9E5Cu, 0xD48C4Cu, 0xFFF8E8u };
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(leaf_cols[i % 3]), 0);
            lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_80, 0);
            lv_obj_set_size(s_particles[i], (i % 3 == 2) ? 3 : 6, (i % 3 == 2) ? 3 : 3);
            lv_obj_set_pos(s_particles[i], (int)s_part_x[i], (int)s_part_y[i]);
        } else if (show_fog) {
            if (i >= 10) {
                set_visible(s_particles[i], false);
                continue;
            }
            s_part_x[i] += 0.35f;
            if (s_part_x[i] > 232.0f) s_part_x[i] = 10.0f;
            int fy = 60 + (i * 22) % 190 + (int)(sinf(t_sec * 0.8f + (float)i) * 5.0f);
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFFFFFu), 0);
            lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_40, 0);
            lv_obj_set_size(s_particles[i], 3, 3);
            lv_obj_set_pos(s_particles[i], (int)s_part_x[i], fy);
        } else if (show_fireflies) {
            /* Nighttime: 4 quiet top-sky twinkling stars + warm glowing dancing fireflies */
            if (i < 5) {
                static const int st_x[5] = { 34, 72, 118, 152, 214 };
                static const int st_y[5] = { 42, 58, 40, 62, 74 };
                int op = 90 + (int)(130.0f * (0.5f + 0.5f * sinf(t_sec * 2.2f + (float)i * 1.7f)));
                lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFF6D6u), 0);
                lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)op, 0);
                lv_obj_set_size(s_particles[i], 2, 2);
                lv_obj_set_pos(s_particles[i], st_x[i], st_y[i]);
            } else if (i < 15) {
                int k = i - 5;
                float cx = 32.0f + (float)((k * 43) % 176);
                float cy = 88.0f + (float)((k * 37) % 166);
                int fx = (int)(cx + sinf(t_sec * (0.65f + (float)(k % 3) * 0.18f) + (float)k * 1.3f) * 16.0f);
                int fy = (int)(cy + cosf(t_sec * (0.85f + (float)(k % 2) * 0.22f) + (float)k * 0.9f) * 12.0f) + stage_y;
                float pulse = 0.5f + 0.5f * sinf(t_sec * (1.8f + (float)(k % 3) * 0.5f) + (float)k * 2.1f);
                int op = 65 + (int)(185.0f * pulse);
                lv_obj_set_style_bg_color(s_particles[i],
                    lv_color_hex((k % 3 == 0) ? 0xD8FA8Eu : 0xFFEA7Au), 0);
                lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)op, 0);
                int sz = (pulse > 0.55f) ? 4 : 3;
                lv_obj_set_size(s_particles[i], sz, sz);
                lv_obj_set_pos(s_particles[i], fx, fy);
            } else {
                set_visible(s_particles[i], false);
            }
        } else if (show_sun_motes) {
            /* Clear dawn/day/dusk: warm floating sunlit dust sparkles (+ winter frost edge specks) */
            if (show_frost && i < 6) {
                lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFFFFFu), 0);
                lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_70, 0);
                lv_obj_set_size(s_particles[i], 2, 2);
                int fx = (i < 4) ? (28 + i * 54) : ((i == 4) ? 14 : 224);
                int fy = (i < 4) ? (38 + (i % 2) * 10) : (84 + (i - 4) * 52);
                lv_obj_set_pos(s_particles[i], fx, fy);
            } else if (i < 12) {
                int k = i;
                float bx = 28.0f + (float)((k * 53) % 184);
                float by = 52.0f + (float)((k * 37) % 190);
                int mx = (int)(bx + sinf(t_sec * 0.6f + (float)k) * 10.0f);
                int my = (int)(by + cosf(t_sec * 0.5f + (float)k * 1.4f) * 8.0f);
                int op = 65 + (int)(120.0f * (0.5f + 0.5f * sinf(t_sec * 1.7f + (float)k * 1.2f)));
                uint32_t scol = (phase == DAY_DUSK) ? 0xFFD08Au
                              : (phase == DAY_DAWN) ? 0xFFD8C4u : 0xFFF2BEu;
                lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(scol), 0);
                lv_obj_set_style_bg_opa(s_particles[i], (lv_opa_t)op, 0);
                int sz = (k % 3 == 0) ? 3 : 2;
                lv_obj_set_size(s_particles[i], sz, sz);
                lv_obj_set_pos(s_particles[i], mx, my);
            } else {
                set_visible(s_particles[i], false);
            }
        } else if (show_frost) {
            if (i >= 8) {
                set_visible(s_particles[i], false);
                continue;
            }
            lv_obj_set_style_bg_color(s_particles[i], lv_color_hex(0xFFFFFFu), 0);
            lv_obj_set_style_bg_opa(s_particles[i], LV_OPA_70, 0);
            lv_obj_set_size(s_particles[i], 2, 2);
            int fx = (i < 6) ? (22 + i * 36) : ((i % 2 == 0) ? 14 : 224);
            int fy = (i < 6) ? (38 + (i % 3) * 11) : (72 + (i - 6) * 44);
            lv_obj_set_pos(s_particles[i], fx, fy);
        } else {
            set_visible(s_particles[i], false);
        }
    }
}

static void render_spider_scene(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                                const spider_anim_ctx_t *anim)
{
    uint8_t bg_idx = (ui->page == PAGE_STARTER_SELECT) ? 99u : w->active_slot;
    if (bg_idx != s_last_bg_idx) {
        lv_image_set_src(s_bg_img, bg_for_state(w, ui));
        s_last_bg_idx = bg_idx;
    }

    const spider_slot_t *s = &w->slots[w->active_slot];
    bool hide_scene_actors = (ui->page == PAGE_STARTER_SELECT);
    const spider_pose_t *p = &anim->current;

    int stage_y = (int)s_stage_y_ofs;
    int px_shift = (int)s_pan_x;

    if (ui->page == PAGE_STARTER_SELECT) {
        lv_obj_set_pos(s_bg_img, 0, 0);
    } else {
        int bg_x = -24 + px_shift / 2;
        if (bg_x < -48) bg_x = -48;
        if (bg_x > 0) bg_x = 0;
        lv_obj_set_pos(s_bg_img, bg_x, stage_y);
    }

    /* Plush white colored-pencil silk carpet (tarantulas only — jumping spiders do not weave floor carpets) */
    bool show_silk = !hide_scene_actors &&
                     (s->species != SPIDER_SPECIES_JUMPING) &&
                     (s->activity == ACT_MOLT_PREP_NEST || s->activity == ACT_MOLT_ON_BACK ||
                      s->activity == ACT_MOLT_REVEAL || s->activity == ACT_INTERACT_SILK ||
                      s->activity == ACT_FEED_EAT || s->silk >= 65u);
    set_visible(s_silk_mat, show_silk);
    if (show_silk) {
        bool weaving = (s->activity == ACT_INTERACT_SILK || s->activity == ACT_MOLT_PREP_NEST);
        int silk_opa = (s->activity == ACT_MOLT_PREP_NEST || s->activity == ACT_MOLT_ON_BACK ||
                        s->activity == ACT_MOLT_REVEAL) ? LV_OPA_COVER
                     : (s->activity == ACT_INTERACT_SILK ? LV_OPA_90 : LV_OPA_70);
        uint32_t mat_scale = 256u;
        if (weaving) {
            float frac = (p->silk_radius - 12.0f) / 30.0f;
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            mat_scale = (uint32_t)(172.0f + frac * 104.0f);
        }
        lv_image_set_scale(s_silk_mat, mat_scale);
        lv_obj_set_style_image_opa(s_silk_mat, (lv_opa_t)silk_opa, 0);
        lv_obj_set_pos(s_silk_mat, 120 - (int)(asset_sp_silk_mat.header.w / 2) + px_shift,
                       178 - (int)(asset_sp_silk_mat.header.h / 2) + stage_y);
    }

    bool show_orn = !hide_scene_actors && s->ornament_id >= 0 && s->ornament_id < TARANTULA_TREASURE_COUNT;
    set_visible(s_ornament_img, show_orn);
    if (show_orn) {
        set_img_src_cached(s_ornament_img, treasure_icon((uint8_t)s->ornament_id), &s_last_orn_src);
        lv_obj_set_pos(s_ornament_img, 184 + px_shift, 206 + stage_y);
    }

    set_visible(s_exuvia_img, !hide_scene_actors && p->show_exuvia);
    if (!hide_scene_actors && p->show_exuvia) {
        lv_obj_set_pos(s_exuvia_img,
                       (int)p->exuvia_x - (int)(asset_sp_exuvia.header.w / 2) + px_shift,
                       (int)p->exuvia_y - (int)(asset_sp_exuvia.header.h / 2) + stage_y);
    }

    bool is_egg = !hide_scene_actors && (s->stage == STAGE_EGG);
    bool is_away = !hide_scene_actors && (s->activity == ACT_TRAVEL_AWAY);
    set_visible(s_egg_img, is_egg);
    if (is_egg) {
        lv_obj_set_pos(s_egg_img, 120 - (int)(asset_sp_egg_sac.header.w / 2) + px_shift,
                       168 - (int)(asset_sp_egg_sac.header.h / 2) + stage_y);
    }

    set_visible(s_leaf_note_img, is_away);
    set_visible(s_away_pill, is_away && stage_y > -16);
    if (is_away) {
        lv_obj_set_pos(s_leaf_note_img, 120 - (int)(asset_sp_leaf_note.header.w / 2) + px_shift,
                       168 - (int)(asset_sp_leaf_note.header.h / 2) + stage_y);
        lv_obj_set_pos(s_away_pill, 54 + px_shift, 218);
        uint32_t rem = (s->travel_total_sec > s->travel_elapsed_sec)
                     ? (s->travel_total_sec - s->travel_elapsed_sec) : 0u;
        lv_label_set_text_fmt(s_away_lbl, "专注远行 %02lu:%02lu",
                              (unsigned long)(rem / 60u), (unsigned long)(rem % 60u));
    }

    /* True-3D colored-pencil spider sprites rendered 1:1 natively (zero 2D scaling or rotation) */
    bool draw_spider = !hide_scene_actors && !is_egg && !p->hide_spider;
    bool show_jump_sh = draw_spider && (s->species == SPIDER_SPECIES_JUMPING) && (p->air_height > 2.0f);
    set_visible(s_jump_air_shadow, show_jump_sh);
    if (show_jump_sh) {
        float hf = p->air_height / 36.0f;
        if (hf > 1.0f) hf = 1.0f;
        int sw = (int)(44.0f * (1.0f - 0.36f * hf));
        int sh = (int)(13.0f * (1.0f - 0.34f * hf));
        int sopa = (int)(76.0f * (1.0f - 0.50f * hf));
        int gx = (int)lrintf(p->body_x) + px_shift;
        int gy = (int)lrintf(p->body_y + p->air_height) + 12 + stage_y;
        lv_obj_set_size(s_jump_air_shadow, sw, sh);
        lv_obj_set_pos(s_jump_air_shadow, gx - sw / 2, gy - sh / 2);
        lv_obj_set_style_bg_opa(s_jump_air_shadow, (lv_opa_t)sopa, 0);
    }

    const sp3d_frame_t *fa = draw_spider ? sp3d_frame_for_slot(s, p->anim_frame_a) : NULL;
    const sp3d_frame_t *fb = draw_spider ? sp3d_frame_for_slot(s, p->anim_frame_b) : NULL;
    bool show_b = draw_spider && (p->anim_mix_opa > 8u) && (fa != fb);

    set_visible(s_spider_a_img, draw_spider);
    set_visible(s_spider_b_img, show_b);
    set_visible(s_spider_prev_img, draw_spider && p->transition_opa > 8u);

    if (draw_spider) {
        int bx = (int)lrintf(p->body_x) + px_shift;
        int by = (int)lrintf(p->body_y) + stage_y;
        uint8_t in_alpha = (uint8_t)(255u - p->transition_opa);

        if (p->transition_opa > 8u) {
            const sp3d_frame_t *fp = sp3d_frame_for_slot(s, p->prev_frame);
            set_img_src_cached(s_spider_prev_img, fp->dsc, &s_last_sp_prev);
            lv_obj_set_pos(s_spider_prev_img, bx + fp->ofs_x, by + fp->ofs_y);
            lv_obj_set_style_image_opa(s_spider_prev_img, (lv_opa_t)p->transition_opa, 0);
        }

        set_img_src_cached(s_spider_a_img, fa->dsc, &s_last_sp_a);
        lv_obj_set_pos(s_spider_a_img, bx + fa->ofs_x, by + fa->ofs_y);
        lv_obj_set_style_image_opa(s_spider_a_img, (lv_opa_t)in_alpha, 0);

        if (show_b) {
            set_img_src_cached(s_spider_b_img, fb->dsc, &s_last_sp_b);
            lv_obj_set_pos(s_spider_b_img, bx + fb->ofs_x, by + fb->ofs_y);
            uint8_t mix_eff = (uint8_t)(((uint32_t)p->anim_mix_opa * (uint32_t)in_alpha) / 255u);
            lv_obj_set_style_image_opa(s_spider_b_img, (lv_opa_t)mix_eff, 0);
        }
    }

    bool show_f = !hide_scene_actors && p->show_feeder;
    set_visible(s_feeder_img, show_f);
    if (show_f) {
        const lv_image_dsc_t *fsrc = p->is_prey_ball ? &asset_sp_prey_ball : feeder_icon(s->feeder);
        set_img_src_cached(s_feeder_img, fsrc, &s_last_feeder_src);
        lv_obj_set_pos(s_feeder_img,
                       (int)(p->feeder_x + p->feeder_wobble) - (int)(fsrc->header.w / 2) + px_shift,
                       (int)p->feeder_y - (int)(fsrc->header.h / 2) + stage_y);
    }

    /* Hand-drawn floating action emote (Groom heart / Shy sweat-drop / Mist dew sparkle) */
    bool show_emote = !hide_scene_actors && !is_egg && !p->hide_spider &&
                      (p->emote != SPIDER_EMOTE_NONE) && (p->emote_opa > 8u);
    set_visible(s_emote_img, show_emote);
    if (show_emote) {
        const lv_image_dsc_t *esrc = &asset_sp_emote_heart;
        if (p->emote == SPIDER_EMOTE_SHY) esrc = &asset_sp_emote_shy;
        else if (p->emote == SPIDER_EMOTE_DEW) esrc = &asset_sp_emote_dew;
        set_img_src_cached(s_emote_img, esrc, &s_last_emote_src);
        lv_obj_set_pos(s_emote_img,
                       (int)(p->body_x + p->emote_dx) - (int)(esrc->header.w / 2) + px_shift,
                       (int)(p->body_y + p->emote_dy) - (int)(esrc->header.h / 2) + stage_y);
        lv_obj_set_style_image_opa(s_emote_img, (lv_opa_t)p->emote_opa, 0);
    }

    bool show_rev = !hide_scene_actors && (s->activity == ACT_MOLT_REVEAL) && (ui->page == PAGE_HOME_IDLE);
    set_visible(s_reveal_ribbon, show_rev);
    if (show_rev) {
        const species_meta_t *meta = tarantula_species_meta((spider_species_t)s->species);
        if (s->molt_count >= 2u || s->revealed) {
            lv_label_set_text_fmt(s_reveal_lbl, "%s · 第3蜕成年", meta->name);
        } else if (s->molt_count == 1u) {
            lv_label_set_text(s_reveal_lbl, "亚成体 · 第 2/3 蜕");
        } else {
            lv_label_set_text(s_reveal_lbl, "幼蛛成长 · 第 1/3 蜕");
        }
    }

    render_atmosphere(w, ui, anim);
    render_particles(w, ui, s, anim, stage_y);
}

void tarantula_ui_render(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                         const spider_anim_ctx_t *anim, const tarantula_net_status_t *net,
                         int battery_soc)
{
    if (s_paused || !w || !ui || !anim || !s_scr) return;

    if (s_last_slot != 0xFF && w->active_slot != s_last_slot) {
        int dir = ((w->active_slot + TARANTULA_SLOT_COUNT - s_last_slot) % TARANTULA_SLOT_COUNT == 1) ? 1 : -1;
        s_pan_x = (float)(dir * 42);
    }
    s_last_slot = w->active_slot;
    s_pan_x *= 0.72f;
    if (fabsf(s_pan_x) < 0.8f) s_pan_x = 0.0f;

    bool in_switch = (ui->page == PAGE_SPIDER_SWITCH);
    bool in_relics = (ui->page == PAGE_RELICS);
    bool in_journal = (ui->page == PAGE_JOURNAL_STATUS || ui->page == PAGE_JOURNAL_SETTINGS);
    bool card_open = in_switch || in_relics || in_journal ||
                     (ui->page == PAGE_TRAVEL_REPORT) || (ui->page == PAGE_BLUFI_SETUP);
    float target_stage_y = card_open ? -52.0f : 0.0f;
    s_stage_y_ofs += (target_stage_y - s_stage_y_ofs) * 0.28f;
    if (fabsf(target_stage_y - s_stage_y_ofs) < 0.6f) s_stage_y_ofs = target_stage_y;

    if ((uint8_t)ui->page != s_last_page) {
        if (ui->page == PAGE_FLOATING_HUD) s_hud_slide_y = 18.0f;
        bool was_card = (s_last_page == PAGE_SPIDER_SWITCH) || (s_last_page == PAGE_RELICS) ||
                        (s_last_page == PAGE_JOURNAL_STATUS) || (s_last_page == PAGE_JOURNAL_SETTINGS) ||
                        (s_last_page == PAGE_TRAVEL_REPORT);
        if (card_open && !was_card) s_card_slide_y = 40.0f;
        s_last_page = (uint8_t)ui->page;
    }
    s_hud_slide_y *= 0.68f;
    if (s_hud_slide_y < 0.6f) s_hud_slide_y = 0.0f;
    s_card_slide_y *= 0.70f;
    if (s_card_slide_y < 0.6f) s_card_slide_y = 0.0f;

    render_spider_scene(w, ui, anim);

    /* Top-left live time, weather & temperature pill */
    lv_label_set_text_fmt(s_top_lbl, "%02u:%02u · %s %d℃",
                          (unsigned)w->hour, (unsigned)w->minute,
                          tarantula_weather_name((weather_kind_t)w->weather),
                          (int)w->temperature_c);

    /* Battery top-right: numeric % + smoothly scaled, vertically centered fill bar */
    if (battery_soc >= 0 && battery_soc <= 100) {
        lv_label_set_text_fmt(s_bat_lbl, "%d%%", battery_soc);
        set_visible(s_bat_fill, battery_soc > 0);
        int fw = (13 * battery_soc + 50) / 100;
        if (fw < 2) fw = 2;
        if (fw > 13) fw = 13;
        lv_obj_set_width(s_bat_fill, fw);
        uint32_t bcol = (battery_soc <= 20) ? 0xD46B4Eu
                      : (battery_soc <= 40) ? 0xD9A44Cu : 0x6CAE76u;
        lv_obj_set_style_bg_color(s_bat_fill, lv_color_hex(bcol), 0);
    } else {
        lv_label_set_text(s_bat_lbl, "--");
        set_visible(s_bat_fill, false);
    }

    /* Home-idle bottom triple frosted status pills (Hunger, Humidity & Mood) */
    const spider_slot_t *active_s = &w->slots[w->active_slot];
    bool show_home_stats = (ui->page == PAGE_HOME_IDLE) &&
                           (active_s->stage != STAGE_EGG) &&
                           (active_s->activity != ACT_MOLT_REVEAL);
    for (int i = 0; i < 3; ++i) {
        set_visible(s_home_stat_pill[i], show_home_stats);
        if (show_home_stats) {
            uint8_t val = (i == 0) ? active_s->hunger
                        : ((i == 1) ? active_s->humidity : active_s->mood);
            uint32_t col = (i == 0)
                         ? ((val < 30u) ? 0xD45A4Au : COL_ACCENT)
                         : ((i == 1) ? ((val < 35u) ? 0xD69A42u : 0x5CA8A6u)
                                     : ((val < 40u) ? 0xB87C8Au : 0xE47890u));
            lv_label_set_text_fmt(s_home_stat_val[i], "%u%%", (unsigned)val);
            int bw = (56 * (int)val + 50) / 100;
            if (val > 0u && bw < 3) bw = 3;
            if (bw > 56) bw = 56;
            set_visible(s_home_stat_bar[i], val > 0u);
            lv_obj_set_width(s_home_stat_bar[i], bw);
            lv_obj_set_style_bg_color(s_home_stat_bar[i], lv_color_hex(col), 0);
        }
    }

    /* P1 Starter Select (2x2 circular silk egg medallions) */
    set_visible(s_p1_layer, ui->page == PAGE_STARTER_SELECT);
    if (ui->page == PAGE_STARTER_SELECT) {
        static const int cx_pos[TARANTULA_SLOT_COUNT] = { 66, 174, 66, 174 };
        static const int cy_pos[TARANTULA_SLOT_COUNT] = { 104, 104, 200, 200 };
        for (int i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
            bool act = (i == ui->starter_idx);
            int d = act ? 58 : 50;
            lv_obj_set_size(s_p1_rings[i], d, d);
            lv_obj_set_pos(s_p1_rings[i], cx_pos[i] - d / 2, cy_pos[i] - d / 2);
            lv_obj_set_style_border_color(s_p1_rings[i], lv_color_hex(act ? COL_ACCENT : 0xE6DAC8u), 0);
            lv_obj_set_style_border_width(s_p1_rings[i], act ? 3 : 1, 0);
            lv_obj_center(s_p1_eggs[i]);
            lv_obj_set_style_text_color(s_p1_titles[i], lv_color_hex(act ? COL_ACCENT : COL_INK), 0);
            lv_obj_set_style_bg_color(s_p1_dots[i], lv_color_hex(act ? COL_ACCENT : COL_BORDER), 0);
        }
    }

    /* P3 Floating HUD (6 medallions: Feed, Mist, Travel, Habitat, Relics, Journal) */
    set_visible(s_hud_layer, ui->page == PAGE_FLOATING_HUD);
    if (ui->page == PAGE_FLOATING_HUD) {
        lv_obj_set_y(s_hud_layer, (int)s_hud_slide_y);
        static const int med_cx[MEDALLION_COUNT] = { 23, 62, 100, 139, 178, 217 };
        for (int i = 0; i < MEDALLION_COUNT; ++i) {
            bool act = (i == ui->medallion_idx);
            int d = act ? 36 : 32;
            lv_obj_set_size(s_med_circles[i], d, d);
            lv_obj_set_pos(s_med_circles[i], med_cx[i] - d / 2, 282 - d / 2);
            lv_obj_set_style_border_color(s_med_circles[i], lv_color_hex(act ? COL_ACCENT : COL_BORDER), 0);
            lv_obj_set_style_border_width(s_med_circles[i], act ? 2 : 1, 0);
            lv_obj_set_style_bg_opa(s_med_circles[i], act ? LV_OPA_COVER : LV_OPA_90, 0);
            lv_obj_center(s_med_icons[i]);
        }
        set_visible(s_sub_pointer, ui->sub_tray != SUB_TRAY_NONE);
        if (ui->sub_tray == SUB_TRAY_FEEDER) {
            lv_obj_set_pos(s_sub_pointer, 20, 256);
        } else if (ui->sub_tray == SUB_TRAY_TRAVEL) {
            lv_obj_set_pos(s_sub_pointer, 97, 256);
        }
        for (int i = 0; i < TARANTULA_FEEDER_COUNT; ++i) {
            set_visible(s_feed_bubbles[i], ui->sub_tray == SUB_TRAY_FEEDER);
            if (ui->sub_tray == SUB_TRAY_FEEDER) {
                bool sel = (i == ui->feeder_idx);
                lv_obj_set_style_border_color(s_feed_bubbles[i], lv_color_hex(sel ? COL_ACCENT : COL_BORDER), 0);
                lv_obj_set_style_border_width(s_feed_bubbles[i], sel ? 2 : 1, 0);
            }
        }
        for (int i = 0; i < TRAVEL_DUR_COUNT; ++i) {
            set_visible(s_travel_bubbles[i], ui->sub_tray == SUB_TRAY_TRAVEL);
            if (ui->sub_tray == SUB_TRAY_TRAVEL) {
                bool sel = (i == ui->pack_idx);
                lv_obj_set_style_border_color(s_travel_bubbles[i], lv_color_hex(sel ? COL_ACCENT : COL_BORDER), 0);
                lv_obj_set_style_border_width(s_travel_bubbles[i], sel ? 2 : 1, 0);
                lv_obj_set_style_text_color(s_travel_lbls[i], lv_color_hex(sel ? COL_ACCENT : COL_INK), 0);
            }
        }
    }

    /* Standalone 4-Spider Switch Card, Relics Card (8 subpages), & Journal Card (2 tabs) */
    set_visible(s_journal_card, in_switch || in_relics || in_journal);
    if (in_switch || in_relics || in_journal) {
        lv_obj_set_y(s_journal_card, 152 + (int)s_card_slide_y);
        int dot_cnt = in_switch ? 0 : (in_relics ? 8 : 2);
        int dot_step = in_relics ? 9 : 12;
        int dot_x0 = (dot_cnt > 0) ? ((212 - (dot_cnt - 1) * dot_step - 5) / 2) : 96;
        int active_dot = in_relics ? (int)ui->treasure_page
                                   : ((ui->page == PAGE_JOURNAL_SETTINGS) ? 1 : 0);
        for (int i = 0; i < 8; ++i) {
            bool show_dot = (i < dot_cnt);
            set_visible(s_journal_dots[i], show_dot);
            if (show_dot) {
                lv_obj_set_pos(s_journal_dots[i], dot_x0 + i * dot_step, 7);
                lv_obj_set_style_bg_color(s_journal_dots[i],
                    lv_color_hex(i == active_dot ? COL_ACCENT : 0xD0C4B4u), 0);
            }
        }
        set_visible(s_p6_group, ui->page == PAGE_JOURNAL_STATUS);
        set_visible(s_p7_group, in_switch);
        set_visible(s_p8_group, in_relics);
        set_visible(s_p9_group, ui->page == PAGE_JOURNAL_SETTINGS);

        const spider_slot_t *s = &w->slots[w->active_slot];
        if (ui->page == PAGE_JOURNAL_STATUS) {
            if (s->revealed) {
                lv_label_set_text(s_journal_title, tarantula_species_meta((spider_species_t)s->species)->name);
            } else {
                lv_label_set_text_fmt(s_journal_title, "%s · 幼蛛", tarantula_habitat_name(w->active_slot));
            }
            if (s->stage >= STAGE_ADULT) {
                lv_label_set_text(s_journal_badge_lbl, "已成年");
            } else {
                lv_label_set_text_fmt(s_journal_badge_lbl, "蜕皮 %u/3", (unsigned)s->molt_count);
            }
            uint8_t grow_pct = (s->stage >= STAGE_ADULT) ? 100u : s->molt_progress;
            uint8_t vals[6] = {
                s->hunger,
                s->humidity,
                s->mood,
                s->silk,
                grow_pct,
                100u,
            };
            for (int i = 0; i < 6; ++i) {
                if (i == 4) {
                    if (s->stage >= STAGE_ADULT) {
                        lv_label_set_text(s_p6_stat_val[i], "已满");
                    } else {
                        lv_label_set_text_fmt(s_p6_stat_val[i], "%u%%", (unsigned)grow_pct);
                    }
                } else if (i == 5) {
                    lv_label_set_text(s_p6_stat_val[i],
                        tarantula_personality_name((spider_personality_t)s->personality));
                } else {
                    lv_label_set_text_fmt(s_p6_stat_val[i], "%u%%", (unsigned)vals[i]);
                }
                lv_obj_set_width(s_p6_stat_bar[i], (88 * vals[i]) / 100);
            }
            bool can_molt = tarantula_can_molt_now(s);
            bool highlight_btn = can_molt || (s->stage == STAGE_EGG);
            lv_obj_set_style_border_width(s_p6_footer_box, highlight_btn ? 2 : 1, 0);
            lv_obj_set_style_border_color(s_p6_footer_box,
                lv_color_hex(highlight_btn ? COL_ACCENT : COL_SAGE), 0);
            lv_obj_set_style_bg_color(s_p6_footer_box,
                lv_color_hex(highlight_btn ? 0xFFE8D4u : COL_SAGE_BG), 0);
            lv_obj_set_style_text_color(s_p6_footer_lbl,
                lv_color_hex(highlight_btn ? COL_ACCENT : COL_SAGE_TX), 0);
            if (s->stage == STAGE_EGG) {
                lv_label_set_text(s_p6_footer_lbl, "▶ 长按确认 · 破卵孵化");
            } else if (s->stage >= STAGE_ADULT) {
                lv_label_set_text(s_p6_footer_lbl, "已成年定型 · 短按返回");
            } else if (can_molt) {
                lv_label_set_text(s_p6_footer_lbl, "▶ 长按确认蜕皮 · 短按返回");
            } else {
                lv_label_set_text(s_p6_footer_lbl, "远行忙碌中 · 短按返回");
            }
        } else if (in_switch) {
            static const char *const nest_short[TARANTULA_SLOT_COUNT] = { "树冠窝", "树洞窝", "丝谷窝", "蕨叶窝" };
            lv_label_set_text(s_journal_title, "四蛛栖位切换");
            lv_label_set_text_fmt(s_journal_badge_lbl, "成体 %u/%u",
                                  (unsigned)tarantula_revealed_species_count(w),
                                  (unsigned)TARANTULA_SLOT_COUNT);
            for (int i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
                const spider_slot_t *sl = &w->slots[i];
                bool sel = (i == ui->codex_cursor);
                lv_obj_set_style_border_color(s_p7_cards[i],
                    lv_color_hex(sel ? COL_ACCENT : (sl->revealed ? COL_SAGE : COL_BORDER)), 0);
                lv_obj_set_style_border_width(s_p7_cards[i], sel ? 2 : 1, 0);
                set_visible(s_p7_portraits[i], true);
                set_visible(s_p7_qbadges[i], false);

                const lv_image_dsc_t *psrc = &asset_codex_sling;
                if (sl->stage == STAGE_EGG) {
                    psrc = &asset_codex_egg;
                } else if (sl->revealed) {
                    psrc = codex_portrait(sl->species);
                }
                set_img_src_cached(s_p7_portraits[i], psrc, &s_last_p7_src[i]);
                lv_obj_set_style_image_opa(s_p7_portraits[i],
                    (sl->activity == ACT_TRAVEL_AWAY) ? LV_OPA_60 : LV_OPA_COVER, 0);

                if (sl->revealed) {
                    const char *short_nm = (sl->species == SPIDER_SPECIES_PINKTOE) ? "粉趾"
                                         : (sl->species == SPIDER_SPECIES_REDKNEE) ? "红膝"
                                         : (sl->species == SPIDER_SPECIES_JUMPING) ? "黑跳蛛" : "绿瓶蓝";
                    lv_label_set_text(s_p7_name[i], short_nm);
                } else {
                    lv_label_set_text(s_p7_name[i], nest_short[i]);
                }

                if (sl->stage == STAGE_EGG) {
                    lv_label_set_text(s_p7_sub[i], "待破卵");
                    lv_obj_set_style_text_color(s_p7_sub[i], lv_color_hex(COL_ACCENT), 0);
                } else if (sl->activity == ACT_TRAVEL_AWAY) {
                    lv_label_set_text(s_p7_sub[i], "远行中");
                    lv_obj_set_style_text_color(s_p7_sub[i], lv_color_hex(COL_SOFT), 0);
                } else if (sl->activity == ACT_TRAVEL_RETURN_WAIT) {
                    lv_label_set_text(s_p7_sub[i], "归来啦");
                    lv_obj_set_style_text_color(s_p7_sub[i], lv_color_hex(COL_ACCENT), 0);
                } else if (sl->stage >= STAGE_ADULT) {
                    lv_label_set_text(s_p7_sub[i], "已成年");
                    lv_obj_set_style_text_color(s_p7_sub[i], lv_color_hex(COL_SAGE_TX), 0);
                } else {
                    lv_label_set_text_fmt(s_p7_sub[i], "%u/3蜕", (unsigned)sl->molt_count);
                    lv_obj_set_style_text_color(s_p7_sub[i], lv_color_hex(COL_SAGE_TX), 0);
                }
            }
        } else if (in_relics) {
            lv_label_set_text_fmt(s_journal_title, "遗物珍藏 %u/%u",
                                  (unsigned)tarantula_owned_treasure_count(w),
                                  (unsigned)TARANTULA_TREASURE_COUNT);
            lv_label_set_text_fmt(s_journal_badge_lbl, "%u/8页", (unsigned)(ui->treasure_page + 1u));
            for (int i = 0; i < 6; ++i) {
                uint8_t tid = (uint8_t)(ui->treasure_page * 6u + (uint8_t)i);
                bool owned = (w->owned_treasures_mask & (UINT64_C(1) << tid)) != 0u;
                bool placed = (s->ornament_id == (int8_t)tid);
                bool sel = (i == ui->treasure_cursor);
                lv_obj_set_style_border_color(s_p8_cells[i], lv_color_hex(sel ? COL_ACCENT : (owned ? COL_SAGE : COL_BORDER)), 0);
                lv_obj_set_style_border_width(s_p8_cells[i], sel ? 2 : 1, 0);
                set_img_src_cached(s_p8_icons[i], treasure_icon(tid), &s_last_p8_icons[i]);
                lv_obj_set_style_image_opa(s_p8_icons[i], owned ? LV_OPA_COVER : LV_OPA_30, 0);
                lv_label_set_text(s_p8_names[i], owned ? tarantula_treasure_meta(tid)->name : "？？？");
                lv_label_set_text(s_p8_marks[i], placed ? "摆" : "");
            }
        } else if (ui->page == PAGE_JOURNAL_SETTINGS) {
            lv_label_set_text(s_journal_title, "气候与省电设置");
            lv_label_set_text_fmt(s_journal_badge_lbl, "%s %d℃",
                                  tarantula_weather_name((weather_kind_t)w->weather),
                                  (int)w->temperature_c);
            static const char *const keys[5] = { "Wi-Fi校时", "热点配网", "息屏省电", "屏幕亮度", "温和音效" };
            static const char *const tout_txt[3] = { "1 分钟", "3 分钟", "常亮" };
            static const char *const bri_txt[3] = { "30%", "60%", "90%" };
            for (int i = 0; i < 5; ++i) {
                bool sel = (i == ui->settings_cursor);
                lv_obj_set_style_border_color(s_p9_rows[i], lv_color_hex(sel ? COL_ACCENT : COL_BORDER), 0);
                lv_obj_set_style_bg_color(s_p9_rows[i], lv_color_hex(sel ? 0xF4EADC : 0xFAF6EE), 0);
                lv_label_set_text(s_p9_keys[i], keys[i]);
                if (i == 0) {
                    if (net && net->sync_in_progress) lv_label_set_text(s_p9_vals[i], "校时中...");
                    else if (w->time_synced) lv_label_set_text_fmt(s_p9_vals[i], "已同步 · %s", tarantula_weather_name((weather_kind_t)w->weather));
                    else lv_label_set_text(s_p9_vals[i], (net && net->has_saved_wifi) ? "立即校时" : "待配网");
                } else if (i == 1) {
                    if (net && net->saved_wifi_count > 0u) {
                        lv_label_set_text_fmt(s_p9_vals[i], "已存%u/5组", (unsigned)net->saved_wifi_count);
                    } else if (net && net->has_saved_wifi) {
                        lv_label_set_text(s_p9_vals[i], "管理Wi-Fi");
                    } else {
                        lv_label_set_text(s_p9_vals[i], "开启热点");
                    }
                } else if (i == 2) {
                    lv_label_set_text(s_p9_vals[i], tout_txt[w->screen_timeout_mode % 3u]);
                } else if (i == 3) {
                    lv_label_set_text(s_p9_vals[i], bri_txt[w->brightness_level % 3u]);
                } else {
                    lv_label_set_text(s_p9_vals[i], w->sound_enabled ? "柔和开启" : "关闭");
                }
            }
        }
    }

    /* Travel Return Postcard */
    set_visible(s_report_card, ui->page == PAGE_TRAVEL_REPORT);
    if (ui->page == PAGE_TRAVEL_REPORT) {
        lv_obj_set_y(s_report_card, 60 + (int)s_card_slide_y);
        const travel_return_report_t *rep = &ui->last_report;
        const treasure_meta_t *tm = tarantula_treasure_meta(rep->treasure_id);
        lv_label_set_text_fmt(s_rep_dest, "地点：%s", tarantula_destination_name(rep->dest_id));
        if (rep->resumed_after_poweroff) {
            lv_label_set_text_fmt(s_rep_story, "半路躲在树洞里歇了好一阵，%s",
                                  tarantula_travel_note(rep->dest_id, rep->note_variant));
        } else {
            lv_label_set_text(s_rep_story, tarantula_travel_note(rep->dest_id, rep->note_variant));
        }
        set_img_src_cached(s_rep_icon, treasure_icon(rep->treasure_id), &s_last_rep_src);
        lv_label_set_text_fmt(s_rep_item, "%s%s", tm->name, rep->is_new_treasure ? " [新]" : "");
        lv_label_set_text(s_rep_rarity, tm->rarity_label);
    }

    /* SoftAP Hotspot Setup Card */
    set_visible(s_blufi_card, ui->page == PAGE_BLUFI_SETUP);
    if (ui->page == PAGE_BLUFI_SETUP && net) {
        lv_label_set_text(s_blufi_state, net->status_text[0] ? net->status_text : "热点已开启");
        if (net->ip[0]) {
            lv_label_set_text_fmt(s_blufi_detail, "已连:%s (%u/5组) 长按确定退出",
                                  net->ssid, (unsigned)net->saved_wifi_count);
        } else if (net->saved_wifi_count > 0u) {
            lv_label_set_text_fmt(s_blufi_detail, "已存%u/5组 · 下键清空 · 长按退出",
                                  (unsigned)net->saved_wifi_count);
        } else {
            lv_label_set_text(s_blufi_detail, "支持存5组Wi-Fi · 长按确定退出");
        }
    }

    /* Transient Toast */
    set_visible(s_toast_box, ui->toast_ms > 0u && ui->toast_msg[0] != '\0');
    if (ui->toast_ms > 0u && ui->toast_msg[0] != '\0') {
        lv_label_set_text(s_toast_lbl, ui->toast_msg);
    }
}
