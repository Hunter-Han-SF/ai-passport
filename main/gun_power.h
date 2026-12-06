// main/gun_power.h —— 空闲省电：先调暗背光，长时间不动进入 deep sleep。
//
// 这块板是电池供电的可穿戴设备，不能让屏幕亮着空等。三键共用的 GPIO0 同时是 deep
// sleep 的唤醒脚：任一键按下都会把芯片唤醒并重启应用（约半秒），按住的那颗键在
// 松手前被 main.c 的 key_guard 屏蔽，不会误触发动作。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// 无操作这么久后先把背光调到 GUN_DIM_BACKLIGHT_PCT，再过到 GUN_SLEEP_MS 进入 deep sleep。
#define GUN_DIM_MS             30000u
#define GUN_SLEEP_MS          120000u
#define GUN_DIM_BACKLIGHT_PCT     15u

// 创建休眠任务。失败时应用照常运行，只是不会自动休眠。
esp_err_t gun_power_start(void);

// 是否正在执行终端休眠流程。为 true 之后界面不再刷新，外设随时可能被挂起。
bool gun_power_sleeping(void);

// 请求进入 deep sleep。真正的流程在休眠任务里跑，不占主循环。
void gun_power_request_sleep(void);
