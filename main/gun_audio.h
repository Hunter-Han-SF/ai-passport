// main/gun_audio.h —— 音频任务：把软件混音器的输出推给 ES8311。
#pragma once

#include "esp_err.h"
#include "gun_assets_sfx.h"

// 初始化 codec（16 kHz / 16 bit / 单声道）并启动音频任务。失败时应用静音继续，
// gun_audio_play() 变成空操作；修正故障后可重试。
esp_err_t gun_audio_start(void);

// 入队一段音效。非阻塞，可在任何任务调用；音频未就绪或队列满时丢弃这一声。
void gun_audio_play(gun_sfx_id_t id);

// 协作式停止：等音频任务确认不再写 PCM 之后才返回，返回后才能调 bsp_audio_sleep()。
// 任务没有在限时内停下时重启设备：带着一个可能还在推流的任务去挂起 codec 并不安全。
void gun_audio_stop(void);
