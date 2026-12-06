// main/gun_layout.h —— 240x320 面板上的排版常量。
//
// 纯数值，不含任何 SDK 类型：gun_view.c 按它摆放对象，tests/test_gun_core.c 用同一组
// 数值加上生成的 gun_assets.h 断言"枪、后坐、枪口焰都落在视口内"。凡是能由几何数据
// 推出来的量（比如台面线）不要写死在这里。
#pragma once

#define GUN_SCREEN_W          240
#define GUN_SCREEN_H          320

// 配色：靶场暗色底 + 黄铜色强调。
#define GUN_COLOR_BG          0x0E1118
#define GUN_COLOR_PANEL       0x171C26
#define GUN_COLOR_LINE        0x2A3242
#define GUN_COLOR_TEXT        0xC5CEDA
#define GUN_COLOR_TEXT_DIM    0x7C8798
#define GUN_COLOR_AMBER       0xF0B03C
#define GUN_COLOR_AMBER_HI    0xFFD166
#define GUN_COLOR_ALERT       0xFF8A5C

// 顶栏：型号在左，电量在右。
#define GUN_TITLE_X            12
#define GUN_TITLE_Y             6
#define GUN_BATTERY_BODY_X     168   // 电池图标外框（18 x 10）
#define GUN_BATTERY_BODY_Y      9
#define GUN_BATTERY_BODY_W     18
#define GUN_BATTERY_BODY_H     10
#define GUN_BATTERY_TIP_X      186   // 正极小凸起（2 x 4）
#define GUN_BATTERY_TIP_Y      12
#define GUN_BATTERY_TEXT_X     192   // 百分比文字右对齐到屏幕右缘内 12px
#define GUN_BATTERY_TEXT_W     36
#define GUN_BATTERY_TEXT_Y      5

// 弹药条：左边一格是膛内，右边 17 格是弹匣。
#define GUN_STRIP_Y             30
#define GUN_STRIP_CHAMBER_X     14
#define GUN_STRIP_DIVIDER_X     25
#define GUN_STRIP_MAG_X         34
#define GUN_STRIP_PITCH         11

// 弹药条下面的一行数字。
#define GUN_AMMO_TEXT_X         12
#define GUN_AMMO_TEXT_Y         51
#define GUN_SHOTS_TEXT_W        100
#define GUN_SHOTS_TEXT_X        128   // 右对齐到 228
#define GUN_SHOTS_TEXT_Y        55

// 枪械视口：一个会裁剪子对象的容器，弹壳、枪口焰都出不了这个框。
#define GUN_VIEW_Y              70
#define GUN_VIEW_H             166
#define GUN_ORIGIN_X            24   // 枪空间原点在视口内的位置
#define GUN_ORIGIN_Y            24   // 留给套筒后坐、往上飞的弹壳和竖向的枪口焰
#define GUN_FLOOR_X1            14   // "台面"线：弹壳在这条线上弹跳
#define GUN_FLOOR_X2            226
// 台面线的纵坐标 = GUN_ORIGIN_Y + gun_geom.h + GUN_FLOOR_GAP_PX，与弹壳的落点同源。

// 状态面板与底部提示条。
#define GUN_PANEL_X             12
#define GUN_PANEL_Y            242
#define GUN_PANEL_W            216
#define GUN_PANEL_H             48
#define GUN_PANEL_HEAD_Y         4   // 面板内坐标
#define GUN_PANEL_SUB_Y         26
#define GUN_HINT_Y             297
