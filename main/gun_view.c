// main/gun_view.c —— 枪械模拟器界面：靶场暗色 HUD + 分层精灵枪械。
//
// 枪身是四个零件各一张 RGB565A8 图片（叠放顺序 内腔 -> 弹匣 -> 底把 -> 套筒），
// 直接从 flash 映射读取，不占内部 RAM。每帧只按 gun_view_frame() 算出的落点移动 /
// 换图，LVGL 自己只重绘旧位置与新位置的并集。
#include "gun_assets.h"
#include "gun_layout.h"
#include "gun_view.h"

#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(gun_font_14);
LV_FONT_DECLARE(gun_font_18);

#define GUN_HINT_TEXT "▲ 拉枪栓      ▼ 换弹      OK 击发"

typedef struct {
    const char *headline;
    const char *subline;
    uint32_t color;
} gun_status_text_t;

static const gun_status_text_t STATUS_TEXT[GUN_STATUS_COUNT] = {
    [GUN_STATUS_READY]       = { "已上膛", "OK 击发 · 双击三连发", GUN_COLOR_AMBER },
    [GUN_STATUS_UNCHAMBERED] = { "未上膛", "按 ▲ 拉枪栓上膛", GUN_COLOR_TEXT },
    [GUN_STATUS_FIRING]      = { "击发", "双击 OK 可三连发", GUN_COLOR_AMBER_HI },
    [GUN_STATUS_BURST]       = { "三连发", "", GUN_COLOR_AMBER_HI },
    [GUN_STATUS_DRY]         = { "空膛", "按 ▲ 拉枪栓上膛", GUN_COLOR_ALERT },
    [GUN_STATUS_EMPTY]       = { "弹匣已空", "按 ▼ 换弹匣", GUN_COLOR_ALERT },
    [GUN_STATUS_LOCKED]      = { "空仓挂机", "按 ▼ 换弹匣", GUN_COLOR_ALERT },
    [GUN_STATUS_RACKING]     = { "拉枪栓", "", GUN_COLOR_TEXT },
    [GUN_STATUS_RELOADING]   = { "换弹中", "", GUN_COLOR_TEXT },
};

typedef struct {
    int16_t x, y;
    uint8_t frame;
    bool visible;
    bool unfired;
} casing_cache_t;

// 上一帧已经套到对象上的值，用来跳过没有变化的 lv_* 调用。
typedef struct {
    bool valid;
    int16_t rig_x, rig_y;
    uint8_t slide_frame;
    int16_t slide_x, slide_y;
    uint8_t mag_frame;
    int16_t mag_x, mag_y;
    bool mag_visible;
    uint8_t flash_frame;
    int16_t flash_x, flash_y;
    bool flash_visible;
    casing_cache_t casing[GUN_MAX_CASINGS];
    bool rounds[GUN_MAG_CAPACITY + 1];
    int ammo_text;
    uint32_t shots;
    gun_status_t status;
    int battery;
} view_cache_t;

static view_cache_t s_cache;
static lv_obj_t *s_rig;
static lv_obj_t *s_slide;
static lv_obj_t *s_mag;
static lv_obj_t *s_flash;
static lv_obj_t *s_casing[GUN_MAX_CASINGS];
static lv_obj_t *s_round[GUN_MAG_CAPACITY + 1];   // [0] = 膛内，[1..17] = 弹匣
static lv_obj_t *s_ammo_label;
static lv_obj_t *s_shots_label;
static lv_obj_t *s_status_label;
static lv_obj_t *s_sub_label;
static lv_obj_t *s_battery_body;
static lv_obj_t *s_battery_tip;
static lv_obj_t *s_battery_fill;
static lv_obj_t *s_battery_label;

static lv_obj_t *make_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    return obj;
}

// 透明容器：只用来分组 / 裁剪，自己不画任何东西。
static lv_obj_t *make_layer(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *layer = make_box(parent, x, y, w, h, 0x000000);
    lv_obj_set_style_bg_opa(layer, LV_OPA_TRANSP, 0);
    return layer;
}

static lv_obj_t *make_image(lv_obj_t *parent, const lv_image_dsc_t *source, int x, int y)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, source);
    lv_obj_set_pos(image, x, y);
    return image;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

// 横向铺满 width 的一行文字，由 text_align 决定居中还是靠右。
static lv_obj_t *make_line(lv_obj_t *parent, int x, int y, int width, const lv_font_t *font,
                           uint32_t color, lv_text_align_t align)
{
    lv_obj_t *label = make_label(parent, "", font, color);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, align, 0);
    lv_obj_set_pos(label, x, y);
    return label;
}

static void set_visible(lv_obj_t *obj, bool visible)
{
    if (visible) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

// "台面"线在视口内的纵坐标。与模型里弹壳的落点（gun_model.c）共用同一个公式，
// 重新生成不同比例的素材后两者不会分家；host 测试断言这一点。
static int gun_floor_y(void)
{
    return GUN_ORIGIN_Y + (int)gun_geom.h + GUN_FLOOR_GAP_PX;
}

void gun_view_create(void)
{
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(GUN_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(screen, 0, 0);
    lv_obj_set_style_radius(screen, 0, 0);
    lv_obj_set_style_pad_all(screen, 0, 0);

    // 顶栏：型号 + 电量（右上角是仓库约定的电量位置）。
    lv_obj_t *title = make_label(screen, "GLOCK 17", &lv_font_montserrat_14, GUN_COLOR_TEXT);
    lv_obj_set_pos(title, GUN_TITLE_X, GUN_TITLE_Y);
    s_battery_body = make_box(screen, GUN_BATTERY_BODY_X, GUN_BATTERY_BODY_Y,
                              GUN_BATTERY_BODY_W, GUN_BATTERY_BODY_H, GUN_COLOR_BG);
    lv_obj_set_style_radius(s_battery_body, 2, 0);
    lv_obj_set_style_border_width(s_battery_body, 1, 0);
    lv_obj_set_style_border_color(s_battery_body, lv_color_hex(GUN_COLOR_TEXT_DIM), 0);
    s_battery_fill = make_box(s_battery_body, 2, 2, 1, GUN_BATTERY_BODY_H - 4, GUN_COLOR_TEXT);
    s_battery_tip = make_box(screen, GUN_BATTERY_TIP_X, GUN_BATTERY_TIP_Y, 2, 4, GUN_COLOR_TEXT_DIM);
    s_battery_label = make_line(screen, GUN_BATTERY_TEXT_X, GUN_BATTERY_TEXT_Y, GUN_BATTERY_TEXT_W,
                                &lv_font_montserrat_14, GUN_COLOR_TEXT_DIM, LV_TEXT_ALIGN_RIGHT);

    // 弹药条：膛内一格 + 分隔线 + 弹匣 17 格。
    s_round[0] = make_image(screen, &gun_img_round_empty, GUN_STRIP_CHAMBER_X, GUN_STRIP_Y);
    make_box(screen, GUN_STRIP_DIVIDER_X, GUN_STRIP_Y, 1, 19, GUN_COLOR_LINE);
    for (int i = 0; i < GUN_MAG_CAPACITY; i++) {
        s_round[i + 1] = make_image(screen, &gun_img_round_empty, GUN_STRIP_MAG_X + i * GUN_STRIP_PITCH,
                                    GUN_STRIP_Y);
    }
    s_ammo_label = make_label(screen, "", &lv_font_montserrat_20, GUN_COLOR_AMBER);
    lv_obj_set_pos(s_ammo_label, GUN_AMMO_TEXT_X, GUN_AMMO_TEXT_Y);
    s_shots_label = make_line(screen, GUN_SHOTS_TEXT_X, GUN_SHOTS_TEXT_Y, GUN_SHOTS_TEXT_W,
                              &lv_font_montserrat_14, GUN_COLOR_TEXT_DIM, LV_TEXT_ALIGN_RIGHT);

    // 枪械视口：裁剪容器，套筒后坐、弹壳和枪口焰都出不了这个框。
    lv_obj_t *view = make_layer(screen, 0, GUN_VIEW_Y, GUN_SCREEN_W, GUN_VIEW_H);
    make_box(view, GUN_FLOOR_X1, gun_floor_y(), GUN_FLOOR_X2 - GUN_FLOOR_X1, 1, GUN_COLOR_LINE);

    // 后坐时整体位移的"枪架"：四个零件都挂在它下面，移动一个容器就等于移动整枪。
    s_rig = make_layer(view, 0, 0, GUN_SCREEN_W, GUN_VIEW_H);
    make_image(s_rig, &gun_img_core, GUN_ORIGIN_X + gun_geom.core_x, GUN_ORIGIN_Y + gun_geom.core_y);
    // 弹匣退出来、再插回去都要经过台面线以下。把它装进一个到台面线为止的裁剪容器，
    // 看起来就是从桌沿后面抽走、再推回来，而不是穿过"桌面"。
    lv_obj_t *mag_clip = make_layer(s_rig, 0, 0, GUN_SCREEN_W, gun_floor_y());
    s_mag = make_image(mag_clip, gun_img_mag[0], GUN_ORIGIN_X + gun_geom.mag_x[0],
                       GUN_ORIGIN_Y + gun_geom.mag_y[0]);
    make_image(s_rig, &gun_img_frame, GUN_ORIGIN_X + gun_geom.frame_x, GUN_ORIGIN_Y + gun_geom.frame_y);
    s_slide = make_image(s_rig, gun_img_slide[0], GUN_ORIGIN_X + gun_geom.slide_x[0],
                         GUN_ORIGIN_Y + gun_geom.slide_y[0]);

    // 枪口焰跟着枪口走；弹壳一旦出膛就固定在世界坐标里，不随后坐抖动。
    s_flash = make_image(view, gun_img_flash[0], 0, 0);
    for (int i = 0; i < GUN_MAX_CASINGS; i++) s_casing[i] = make_image(view, gun_img_casing[0], 0, 0);

    // 状态面板与底部提示。
    lv_obj_t *panel = make_box(screen, GUN_PANEL_X, GUN_PANEL_Y, GUN_PANEL_W, GUN_PANEL_H, GUN_COLOR_PANEL);
    lv_obj_set_style_radius(panel, 10, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(GUN_COLOR_LINE), 0);
    s_status_label = make_line(panel, 0, GUN_PANEL_HEAD_Y, GUN_PANEL_W, &gun_font_18,
                               GUN_COLOR_TEXT, LV_TEXT_ALIGN_CENTER);
    s_sub_label = make_line(panel, 0, GUN_PANEL_SUB_Y, GUN_PANEL_W, &gun_font_14,
                            GUN_COLOR_TEXT_DIM, LV_TEXT_ALIGN_CENTER);
    lv_label_set_text(make_line(screen, 0, GUN_HINT_Y, GUN_SCREEN_W, &gun_font_14,
                                GUN_COLOR_TEXT_DIM, LV_TEXT_ALIGN_CENTER), GUN_HINT_TEXT);

    lv_screen_load(screen);

    // 第一次 update 全量套用。
    memset(&s_cache, 0, sizeof(s_cache));
    s_cache.valid = false;
}

static void update_casing(int index, const gun_part_pos_t *part, bool unfired)
{
    casing_cache_t *cached = &s_cache.casing[index];
    lv_obj_t *image = s_casing[index];
    const bool visible = part->visible;

    if (s_cache.valid && cached->visible == visible && !visible) return;
    if (visible) {
        // 落点是精灵中心：减去半个精灵宽高得到左上角。实弹用竖直的子弹图，不旋转。
        const int half_w = unfired ? (int)gun_img_round_full.header.w / 2 : GUN_CASING_SPRITE_SIDE / 2;
        const int half_h = unfired ? (int)gun_img_round_full.header.h / 2 : GUN_CASING_SPRITE_SIDE / 2;
        const int x = GUN_ORIGIN_X + part->x - half_w;
        const int y = GUN_ORIGIN_Y + part->y - half_h;
        const uint8_t frame = unfired ? 0 : part->frame;
        if (!s_cache.valid || cached->x != x || cached->y != y) {
            lv_obj_set_pos(image, x, y);
            cached->x = (int16_t)x;
            cached->y = (int16_t)y;
        }
        if (!s_cache.valid || cached->frame != frame || cached->unfired != unfired) {
            lv_image_set_src(image, unfired ? &gun_img_round_full : gun_img_casing[frame]);
            cached->frame = frame;
            cached->unfired = unfired;
        }
    }
    if (!s_cache.valid || cached->visible != visible) set_visible(image, visible);
    cached->visible = visible;
}

void gun_view_update(const gun_t *gun, int battery_pct)
{
    gun_frame_t frame;
    gun_view_frame(gun, &frame);
    const bool fresh = !s_cache.valid;

    // 枪架（后坐位移）、套筒、弹匣。
    if (fresh || s_cache.rig_x != frame.rig_dx || s_cache.rig_y != frame.rig_dy) {
        lv_obj_set_pos(s_rig, frame.rig_dx, frame.rig_dy);
        s_cache.rig_x = frame.rig_dx;
        s_cache.rig_y = frame.rig_dy;
    }
    if (fresh || s_cache.slide_frame != frame.slide.frame || s_cache.slide_x != frame.slide.x ||
        s_cache.slide_y != frame.slide.y) {
        lv_obj_set_pos(s_slide, GUN_ORIGIN_X + frame.slide.x, GUN_ORIGIN_Y + frame.slide.y);
        lv_image_set_src(s_slide, gun_img_slide[frame.slide.frame]);
        s_cache.slide_frame = frame.slide.frame;
        s_cache.slide_x = frame.slide.x;
        s_cache.slide_y = frame.slide.y;
    }
    if (fresh || s_cache.mag_frame != frame.mag.frame || s_cache.mag_x != frame.mag.x ||
        s_cache.mag_y != frame.mag.y) {
        lv_obj_set_pos(s_mag, GUN_ORIGIN_X + frame.mag.x, GUN_ORIGIN_Y + frame.mag.y);
        lv_image_set_src(s_mag, gun_img_mag[frame.mag.frame]);
        s_cache.mag_frame = frame.mag.frame;
        s_cache.mag_x = frame.mag.x;
        s_cache.mag_y = frame.mag.y;
    }
    if (fresh || s_cache.mag_visible != frame.mag.visible) {
        set_visible(s_mag, frame.mag.visible);
        s_cache.mag_visible = frame.mag.visible;
    }

    // 枪口焰：枪口在枪架上，所以要叠上后坐位移。
    if (frame.flash.visible) {
        const int x = GUN_ORIGIN_X + frame.flash.x + frame.rig_dx;
        const int y = GUN_ORIGIN_Y + frame.flash.y + frame.rig_dy;
        if (fresh || s_cache.flash_frame != frame.flash.frame || s_cache.flash_x != x ||
            s_cache.flash_y != y) {
            lv_obj_set_pos(s_flash, x, y);
            lv_image_set_src(s_flash, gun_img_flash[frame.flash.frame]);
            s_cache.flash_frame = frame.flash.frame;
            s_cache.flash_x = (int16_t)x;
            s_cache.flash_y = (int16_t)y;
        }
    }
    if (fresh || s_cache.flash_visible != frame.flash.visible) {
        set_visible(s_flash, frame.flash.visible);
        s_cache.flash_visible = frame.flash.visible;
    }

    for (int i = 0; i < GUN_MAX_CASINGS; i++) {
        update_casing(i, &frame.casing[i], frame.casing_unfired[i]);
    }

    // 弹药条：[0] 膛内，[1..17] 是弹匣里的弹，打掉的从右往左消失。
    for (int i = 0; i <= GUN_MAG_CAPACITY; i++) {
        const bool loaded = i == 0 ? gun->chamber : i <= gun->mag;
        if (fresh || s_cache.rounds[i] != loaded) {
            lv_image_set_src(s_round[i], loaded ? &gun_img_round_full : &gun_img_round_empty);
            s_cache.rounds[i] = loaded;
        }
    }
    // 数字一行的缓存值：弹匣数 x 2 + 是否上膛。
    const int ammo_text = gun->mag * 2 + (gun->chamber ? 1 : 0);
    if (fresh || s_cache.ammo_text != ammo_text) {
        lv_label_set_text_fmt(s_ammo_label, "%u%s", gun->mag, gun->chamber ? "+1" : "+0");
        s_cache.ammo_text = ammo_text;
    }
    if (fresh || s_cache.shots != gun->shots) {
        lv_label_set_text_fmt(s_shots_label, "SHOT %03lu", (unsigned long)gun->shots);
        s_cache.shots = gun->shots;
    }

    // 状态面板。
    const gun_status_t status = gun_status(gun);
    if (fresh || s_cache.status != status) {
        const gun_status_text_t *text = &STATUS_TEXT[status];
        lv_label_set_text(s_status_label, text->headline);
        lv_obj_set_style_text_color(s_status_label, lv_color_hex(text->color), 0);
        lv_label_set_text(s_sub_label, text->subline);
        s_cache.status = status;
    }

    // 电量：读数不可用时整块隐藏，而不是画一个假的数字。
    if (fresh || s_cache.battery != battery_pct) {
        const bool show = battery_pct >= 0;
        const int level = show && battery_pct <= 100 ? battery_pct : 0;
        lv_obj_set_width(s_battery_fill, (GUN_BATTERY_BODY_W - 4) * level / 100);
        if (show) lv_label_set_text_fmt(s_battery_label, "%d%%", battery_pct);
        set_visible(s_battery_body, show);
        set_visible(s_battery_tip, show);
        set_visible(s_battery_label, show);
        s_cache.battery = battery_pct;
    }
    s_cache.valid = true;
}
