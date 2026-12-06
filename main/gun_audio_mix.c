// main/gun_audio_mix.c —— 软件混音器（纯逻辑，见 gun_audio_mix.h）。
#include "gun_audio_mix.h"

void gun_mixer_play(gun_mixer_t *mixer, const int16_t *pcm, uint32_t samples, uint16_t gain_q8) {
    gun_mix_voice_t *choice = &mixer->voice[0];
    for (size_t i = 0; i < GUN_MIX_VOICES; i++) {
        gun_mix_voice_t *voice = &mixer->voice[i];
        if (voice->pos >= voice->samples) {
            choice = voice;
            break;
        }
        // 没有空位：比较"已播放比例"，用 32x32 位乘法避免浮点。
        const uint64_t done = (uint64_t)voice->pos * choice->samples;
        const uint64_t best = (uint64_t)choice->pos * voice->samples;
        if (done > best) choice = voice;
    }
    choice->pcm = pcm;
    choice->samples = samples;
    choice->pos = 0;
    choice->fade_in = GUN_MIX_FADE;
    choice->gain_q8 = gain_q8;
}

static int16_t clamp16(int32_t value) {
    if (value > INT16_MAX) return INT16_MAX;
    if (value < INT16_MIN) return INT16_MIN;
    return (int16_t)value;
}

void gun_mixer_mix(gun_mixer_t *mixer, int16_t *out, int samples) {
    for (int i = 0; i < samples; i++) out[i] = 0;
    for (size_t v = 0; v < GUN_MIX_VOICES; v++) {
        gun_mix_voice_t *voice = &mixer->voice[v];
        if (voice->pos >= voice->samples) continue;
        uint32_t remaining = voice->samples - voice->pos;
        if (remaining > (uint32_t)samples) remaining = (uint32_t)samples;
        for (uint32_t j = 0; j < remaining; j++) {
            int32_t sample = voice->pcm[voice->pos + j];
            if (voice->gain_q8 != 256) sample = sample * voice->gain_q8 / 256;
            if (voice->fade_in > 0) {
                // 线性淡入：fade_in 从 GUN_MIX_FADE 倒数到 0，增益随之从 0 升到 1。
                sample = sample * (GUN_MIX_FADE - voice->fade_in) / GUN_MIX_FADE;
                voice->fade_in--;
            }
            out[j] = clamp16((int32_t)out[j] + sample);
        }
        voice->pos += remaining;
    }
}
