// main/gun_audio_mix.h —— 软件混音器：让枪声尾音与挂机 / 上膛 / 换弹声自然重叠。
//
// ES8311 只有一条 PCM 流，而参考实现用的是 WebAudio 多路复音。这里用 4 路定长复音把
// flash 里的 16-bit 单声道采样按采样相加后限幅，纯逻辑，host 上可逐采样断言。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GUN_MIX_VOICES     4
#define GUN_MIX_CHUNK      240     // 音频任务每次产出并推给 I2S 的采样数（15ms @16kHz）
#define GUN_MIX_FADE       32      // 新复音的淡入采样数（2ms），压掉切换瞬间的爆音

typedef struct {
    const int16_t *pcm;
    uint32_t samples;
    uint32_t pos;          // 已混到的采样位置；>= samples 表示结束
    uint16_t fade_in;      // 剩余的淡入采样数
    uint16_t gain_q8;      // 256 = 原样输出
} gun_mix_voice_t;

typedef struct {
    gun_mix_voice_t voice[GUN_MIX_VOICES];
} gun_mixer_t;

static inline void gun_mixer_init(gun_mixer_t *mixer) {
    for (size_t i = 0; i < GUN_MIX_VOICES; i++) mixer->voice[i].samples = 0;
}

// 起播一段采样。有空闲复音就用它；都忙时抢占进度最大的那一路（最接近结束，截断最不刺耳）。
void gun_mixer_play(gun_mixer_t *mixer, const int16_t *pcm, uint32_t samples, uint16_t gain_q8);

// 把当前所有复音混进 out[0..samples)，缓冲区总是被完整写满（没有复音时是静音）。
void gun_mixer_mix(gun_mixer_t *mixer, int16_t *out, int samples);

static inline bool gun_mixer_active(const gun_mixer_t *mixer) {
    for (size_t i = 0; i < GUN_MIX_VOICES; i++) {
        if (mixer->voice[i].pos < mixer->voice[i].samples) return true;
    }
    return false;
}
