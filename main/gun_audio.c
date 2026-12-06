// main/gun_audio.c —— 音频任务（见 gun_audio.h）。
#include "gun_audio.h"

#include "bsp_audio.h"
#include "gun_audio_mix.h"
#include "gun_sfx.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "gun_audio";

#define AUDIO_QUEUE_DEPTH      12
#define AUDIO_STOP_ID          0xFFu
#define AUDIO_STOP_TIMEOUT_MS  2000
#define AUDIO_CHUNK_BYTES      (GUN_MIX_CHUNK * sizeof(int16_t))

// 只让 I2S 的 DMA 领先这么多个样本（30ms @16kHz）。BSP 的 I2S 有 6 x 240 帧描述符
// （90ms）：如果一直阻塞着写，DMA 会被填满，之后触发的任何声音都得排在后面播出，
// 连发时第二、三发的枪声会比枪口焰晚约 80ms。按估算的积压量主动等一等，把管线
// 缩短到目标水位；一旦发现断流就把水位翻倍，最坏退回"填满 DMA"的保守模式。
#define AUDIO_LEAD_TARGET      480
#define AUDIO_LEAD_MAX         1440

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static SemaphoreHandle_t s_stopped;
static volatile bool s_ready;
static volatile uint32_t s_lead_target = AUDIO_LEAD_TARGET;

static void enqueue_play(gun_mixer_t *mixer, uint8_t id) {
    if (id >= GUN_SFX_COUNT) return;
    gun_mixer_play(mixer, gun_sfx[id].pcm, gun_sfx[id].samples, gun_sfx_gain_q8((gun_sfx_id_t)id));
}

// 持续混音直到所有复音结束。返回 true 表示收到了停止命令。
static bool feed(gun_mixer_t *mixer) {
    static int16_t chunk[GUN_MIX_CHUNK];
    uint8_t command = 0;
    int32_t queued = 0;                       // 估算已写进 I2S、尚未播出的帧数
    const int64_t started = esp_timer_get_time();

    while (gun_mixer_active(mixer)) {
        while (xQueueReceive(s_queue, &command, 0) == pdTRUE) {
            if (command == AUDIO_STOP_ID) return true;
            enqueue_play(mixer, command);
        }
        const int32_t played = (int32_t)((esp_timer_get_time() - started) * GUN_SFX_RATE / 1000000);
        const int32_t lead = queued - played;
        if (lead < 0 && s_lead_target < AUDIO_LEAD_MAX) {
            // 水位见底：调度来晚了，立刻抬高水位，宁可多一点延迟也不要爆音。
            s_lead_target = s_lead_target * 2 > AUDIO_LEAD_MAX ? AUDIO_LEAD_MAX : s_lead_target * 2;
            ESP_LOGW(TAG, "音频推流断流，DMA 水位提高到 %lu 帧", (unsigned long)s_lead_target);
        }
        const int32_t wait = lead - (int32_t)s_lead_target;
        if (wait > 0) vTaskDelay(pdMS_TO_TICKS((uint32_t)wait * 1000 / GUN_SFX_RATE));
        gun_mixer_mix(mixer, chunk, GUN_MIX_CHUNK);
        if (bsp_audio_write(chunk, AUDIO_CHUNK_BYTES) != ESP_OK) {
            ESP_LOGW(TAG, "PCM 写入失败，丢弃当前混音");
            gun_mixer_init(mixer);
            return false;
        }
        queued += GUN_MIX_CHUNK;
    }
    return false;
}

static void audio_task(void *arg) {
    (void)arg;
    static gun_mixer_t mixer;
    uint8_t command = 0;

    gun_mixer_init(&mixer);
    for (;;) {
        if (xQueueReceive(s_queue, &command, portMAX_DELAY) != pdTRUE) continue;
        if (command == AUDIO_STOP_ID) break;
        enqueue_play(&mixer, command);
        if (feed(&mixer)) break;
    }
    // 生命周期持有者收到确认后才删除本任务；确认之后不再碰任何共享状态。
    // 留在挂起态，这样停止超时后的重试不会通知到失效的句柄。
    xSemaphoreGive(s_stopped);
    for (;;) vTaskSuspend(NULL);
}

esp_err_t gun_audio_start(void) {
    if (s_task) return ESP_OK;
    s_ready = false;
    s_lead_target = AUDIO_LEAD_TARGET;

    esp_err_t err = bsp_audio_init();
    if (err == ESP_OK) err = bsp_audio_set_format(GUN_SFX_RATE, 16, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "音频初始化失败(%s)，静音运行", esp_err_to_name(err));
        return err;
    }
    bsp_audio_set_volume(GUN_AUDIO_VOLUME_PCT);

    if (!s_queue) s_queue = xQueueCreate(AUDIO_QUEUE_DEPTH, sizeof(uint8_t));
    if (!s_stopped) s_stopped = xSemaphoreCreateBinary();
    if (!s_queue || !s_stopped) {
        ESP_LOGE(TAG, "音频队列 / 信号量创建失败");
        return ESP_ERR_NO_MEM;
    }
    // 优先级高于 LVGL 任务：渲染再忙也不能饿死 PCM 供给。
    if (xTaskCreate(audio_task, "gun_audio", 4096, NULL, 6, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "音频任务创建失败");
        return ESP_ERR_NO_MEM;
    }
    s_ready = true;
    return ESP_OK;
}

void gun_audio_play(gun_sfx_id_t id) {
    if (!s_ready || !s_queue || (unsigned)id >= GUN_SFX_COUNT) return;
    const uint8_t command = (uint8_t)id;
    (void)xQueueSend(s_queue, &command, 0);
}

void gun_audio_stop(void) {
    s_ready = false;
    TaskHandle_t task = s_task;
    if (!task) return;

    // 先清空积压的播放命令：队列满了的话停止命令会被丢弃，只能等到超时重启。
    (void)xQueueReset(s_queue);
    const uint8_t command = AUDIO_STOP_ID;
    (void)xQueueSend(s_queue, &command, 0);
    if (!s_stopped || xSemaphoreTake(s_stopped, pdMS_TO_TICKS(AUDIO_STOP_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGE(TAG, "音频任务停止超时，重启恢复外设");
        esp_restart();
    }
    vTaskDelete(task);
    s_task = NULL;
    vQueueDelete(s_queue);
    s_queue = NULL;
    vSemaphoreDelete(s_stopped);
    s_stopped = NULL;
}
