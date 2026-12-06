// main/gun_sfx.h —— 模型事件到音效的分发，以及每种音效的增益与整机音量。
//
// 固件的音频任务（gun_audio.c）和 PC 模拟器共用这一份，两边听到的响度比例一致。
// 纯头文件、不依赖 SDK；tests/test_gun_core.c 断言每个事件都有对应的音效。
#pragma once

#include <stdint.h>

#include "gun_assets_sfx.h"
#include "gun_model.h"

// 整机音量（百分比）。固件交给 codec，PC 模拟器在软件里乘上去。
#define GUN_AUDIO_VOLUME_PCT  75u

// 每种音效进混音器时的复音增益（Q8，256 = 原样输出）。枪声留一点余量，与挂机 / 上膛声
// 叠加时才不会削顶；挂机声本身很脆，再压低一些免得盖过下一发的枪声。
#define GUN_SFX_GAIN_DEFAULT  192u
#define GUN_SFX_GAIN_SHOT     214u
#define GUN_SFX_GAIN_LOCKBACK 176u

static inline uint16_t gun_sfx_gain_q8(gun_sfx_id_t id) {
    switch (id) {
    case GUN_SFX_SHOT: return GUN_SFX_GAIN_SHOT;
    case GUN_SFX_LOCKBACK: return GUN_SFX_GAIN_LOCKBACK;
    default: return GUN_SFX_GAIN_DEFAULT;
    }
}

// 把模型事件翻译成音效；没有音效的事件返回 GUN_SFX_COUNT。
static inline gun_sfx_id_t gun_sfx_for_event(gun_event_t event) {
    switch (event) {
    case GUN_EV_SFX_SHOT:        return GUN_SFX_SHOT;
    case GUN_EV_SFX_RACK_BACK:   return GUN_SFX_RACK_BACK;
    case GUN_EV_SFX_RACK_FWD:    return GUN_SFX_RACK_FWD;
    case GUN_EV_SFX_DRY_FIRE:    return GUN_SFX_DRY_FIRE;
    case GUN_EV_SFX_LOCKBACK:    return GUN_SFX_LOCKBACK;
    case GUN_EV_SFX_MAG_RELEASE: return GUN_SFX_MAG_RELEASE;
    case GUN_EV_SFX_MAG_DROP:    return GUN_SFX_MAG_DROP;
    case GUN_EV_SFX_MAG_IN:      return GUN_SFX_MAG_IN;
    case GUN_EV_SFX_CHAMBER:     return GUN_SFX_CHAMBER;
    default:                     return GUN_SFX_COUNT;
    }
}
