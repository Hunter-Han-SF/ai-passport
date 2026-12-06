// main/gun_view.h —— 枪械模拟器的 LVGL 界面。
#pragma once

#include "gun_model.h"
#include "lvgl.h"

// 生成的精灵描述符（gun_assets_sprites.c）。
extern const lv_image_dsc_t *const gun_img_slide[GUN_SLIDE_FRAMES];
extern const lv_image_dsc_t *const gun_img_mag[GUN_MAG_FRAMES];
extern const lv_image_dsc_t *const gun_img_flash[3];
extern const lv_image_dsc_t *const gun_img_casing[4];
extern const lv_image_dsc_t gun_img_core;
extern const lv_image_dsc_t gun_img_frame;
extern const lv_image_dsc_t gun_img_round_full;
extern const lv_image_dsc_t gun_img_round_empty;

// 在 LVGL 锁内调用：创建并载入应用自己的屏幕。
void gun_view_create(void);

// 在 LVGL 锁内调用：把当前状态套到对象上。只碰相对上一帧有变化的对象 —— 静止时
// LVGL 没有任何重绘，动画时也只重绘套筒 / 弹匣 / 枪口焰 / 弹壳盖住的那一小块。
// battery_pct 为 -1 表示电量读数不可用，电量区整体隐藏。
void gun_view_update(const gun_t *gun, int battery_pct);
