#include "tarantula_sfx.h"
#include "bsp_audio.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <math.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *TAG = "tarantula_sfx";

#define SFX_SAMPLE_RATE 16000
#define SFX_CHUNK_SAMPLES 512
#define SFX_VOLUME_CAP 65

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
    uint16_t gap_ms;
} tone_note_t;

static QueueHandle_t s_sfx_queue;
static TaskHandle_t s_sfx_task;
static volatile bool s_enabled = true;
static volatile bool s_asleep;
static bool s_audio_ready;

static void write_tone(uint16_t freq_hz, uint16_t dur_ms)
{
    if (!s_audio_ready || s_asleep || !s_enabled || freq_hz == 0) {
        if (dur_ms > 0) vTaskDelay(pdMS_TO_TICKS(dur_ms));
        return;
    }

    static int16_t buf[SFX_CHUNK_SAMPLES];
    uint32_t total = ((uint32_t)SFX_SAMPLE_RATE * dur_ms) / 1000u;
    uint32_t attack = total / 6u + 1u;
    uint32_t release = total / 2u + 1u;
    float phase = 0.0f;
    float step = 2.0f * (float)M_PI * (float)freq_hz / (float)SFX_SAMPLE_RATE;

    uint32_t pos = 0;
    while (pos < total) {
        uint32_t n = total - pos;
        if (n > SFX_CHUNK_SAMPLES) n = SFX_CHUNK_SAMPLES;
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t idx = pos + i;
            float env = 1.0f;
            if (idx < attack) {
                env = (float)idx / (float)attack;
            } else if (idx + release > total) {
                env = (float)(total - idx) / (float)release;
            }
            /* Warm sine + gentle 2nd harmonic, well below full-scale */
            float s = sinf(phase) * 0.82f + sinf(phase * 2.0f) * 0.14f;
            buf[i] = (int16_t)(s * env * 6200.0f);
            phase += step;
            if (phase >= 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
        }
        bsp_audio_write(buf, n * sizeof(int16_t));
        pos += n;
    }
}

static void play_phrase(tarantula_sfx_kind_t kind)
{
    static const tone_note_t click_notes[]  = { { 540, 38, 0 } };
    static const tone_note_t feed_notes[]   = { { 523, 70, 20 }, { 659, 80, 20 }, { 784, 110, 0 } };
    static const tone_note_t mist_notes[]   = { { 740, 65, 25 }, { 988, 95, 0 } };
    static const tone_note_t travel_notes[] = { { 440, 85, 25 }, { 554, 85, 25 }, { 659, 130, 0 } };
    static const tone_note_t return_notes[] = { { 523, 80, 20 }, { 659, 80, 20 }, { 784, 85, 20 }, { 1046, 160, 0 } };
    static const tone_note_t molt_notes[]   = { { 392, 95, 25 }, { 523, 95, 25 }, { 659, 100, 25 }, { 784, 180, 0 } };

    const tone_note_t *seq = click_notes;
    size_t count = 1;
    switch (kind) {
    case SFX_CLICK:     seq = click_notes;  count = 1; break;
    case SFX_FEED:      seq = feed_notes;   count = 3; break;
    case SFX_MIST:      seq = mist_notes;   count = 2; break;
    case SFX_TRAVEL_GO: seq = travel_notes; count = 3; break;
    case SFX_RETURN:    seq = return_notes; count = 4; break;
    case SFX_MOLT:      seq = molt_notes;   count = 4; break;
    }
    for (size_t i = 0; i < count; ++i) {
        write_tone(seq[i].freq_hz, seq[i].dur_ms);
        if (seq[i].gap_ms > 0) vTaskDelay(pdMS_TO_TICKS(seq[i].gap_ms));
    }
}

static void sfx_task(void *arg)
{
    (void)arg;
    uint8_t kind_u8 = 0;
    for (;;) {
        if (xQueueReceive(s_sfx_queue, &kind_u8, portMAX_DELAY) == pdTRUE) {
            if (!s_asleep && s_enabled && s_audio_ready) {
                play_phrase((tarantula_sfx_kind_t)kind_u8);
            }
        }
    }
}

esp_err_t tarantula_sfx_init(void)
{
    esp_err_t err = bsp_audio_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "音频初始化失败(%s)，静音继续", esp_err_to_name(err));
        s_audio_ready = false;
        return err;
    }
    err = bsp_audio_set_format(SFX_SAMPLE_RATE, 16, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "音频采样格式设置失败: %s", esp_err_to_name(err));
        s_audio_ready = false;
        return err;
    }
    bsp_audio_set_volume(SFX_VOLUME_CAP);
    s_audio_ready = true;

    s_sfx_queue = xQueueCreate(4, sizeof(uint8_t));
    if (!s_sfx_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(sfx_task, "tarantula_sfx", 3072, NULL, 6, &s_sfx_task) != pdPASS) {
        vQueueDelete(s_sfx_queue);
        s_sfx_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void tarantula_sfx_set_enabled(bool enabled)
{
    s_enabled = enabled;
}

void tarantula_sfx_play(tarantula_sfx_kind_t kind)
{
    if (!s_enabled || s_asleep || !s_audio_ready || !s_sfx_queue) return;
    uint8_t k = (uint8_t)kind;
    (void)xQueueSend(s_sfx_queue, &k, 0);
}

void tarantula_sfx_sleep(void)
{
    s_asleep = true;
    if (s_audio_ready) {
        bsp_audio_sleep();
    }
}

void tarantula_sfx_wake(void)
{
    if (s_audio_ready && s_asleep) {
        bsp_audio_wake();
        bsp_audio_set_volume(SFX_VOLUME_CAP);
    }
    s_asleep = false;
}
