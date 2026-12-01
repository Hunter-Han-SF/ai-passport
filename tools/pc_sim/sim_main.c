/* Windows 1:1 Desktop Simulator for 《毛足蛛 · 丝绒小窝》(Tarantula Velvet Den) */
#include <windows.h>
#include <mmsystem.h>
#include <imm.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lvgl.h"
#include "src/drivers/windows/lv_windows_display.h"

#include "bsp_display_rounding.h"
#include "tarantula_anim.h"
#include "tarantula_input.h"
#include "tarantula_net.h"
#include "tarantula_sfx.h"
#include "tarantula_state.h"
#include "tarantula_ui.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SIM_LCD_W           240
#define SIM_LCD_H           320
#define SIM_LCD_RADIUS      30
#define SIM_ZOOM_PCT        200
#define SIM_OK_LONG_MS      500u
#define SIM_SFX_SAMPLE_RATE 16000u
#define SIM_SFX_MAX_SAMPLES (SIM_SFX_SAMPLE_RATE * 2u)

#define IDC_BTN_UP          101
#define IDC_BTN_OK_CLICK    102
#define IDC_BTN_OK_LONG     103
#define IDC_BTN_DOWN        104
#define IDC_BTN_UP_LONG     105
#define IDC_BTN_DOWN_LONG   106
#define IDC_BTN_UP_DBL      107
#define IDC_BTN_DOWN_DBL    108

#define IDC_DBG_FF_1M       201
#define IDC_DBG_FF_10M      202
#define IDC_DBG_RETURN_NOW  203
#define IDC_DBG_UNLOCK_TR   204
#define IDC_DBG_WEATHER     205
#define IDC_DBG_BEZEL       206
#define IDC_DBG_SLEEP       207
#define IDC_DBG_RESET       208
#define IDC_DBG_DAYPHASE    209

#define IDC_FORM_SLING      310
#define IDC_FORM_JUV        311
#define IDC_FORM_PINKTOE    312
#define IDC_FORM_REDKNEE    313
#define IDC_FORM_GBB        314
#define IDC_FORM_JUMPING    315

#define IDC_ACT_IDLE        401
#define IDC_ACT_WALK        402
#define IDC_ACT_GROOM       403
#define IDC_ACT_SILK        404
#define IDC_ACT_SHY         405
#define IDC_ACT_MIST        406
#define IDC_ACT_BUTT_RUB    407
#define IDC_ACT_THREAT      408
#define IDC_ACT_HUNT_0      409
#define IDC_ACT_HUNT_1      410
#define IDC_ACT_HUNT_2      411
#define IDC_ACT_EAT_0       412
#define IDC_ACT_EAT_1       413
#define IDC_ACT_EAT_2       414
#define IDC_ACT_MOLT_FULL   415
#define IDC_ACT_MOLT_PREP   416
#define IDC_ACT_MOLT_BACK   417
#define IDC_ACT_MOLT_REV    418
#define IDC_ACT_TR_DEPART   419
#define IDC_ACT_TR_AWAY     420
#define IDC_ACT_TR_RETURN   421

#define IDC_INFO_TEXT       501

typedef struct {
    uint16_t freq_hz;
    uint16_t dur_ms;
    uint16_t gap_ms;
} sim_note_t;

static tarantula_world_t s_world;
static tarantula_ui_state_t s_ui;
static spider_anim_ctx_t s_anim;
static tarantula_net_status_t s_net_status;

static HWND s_hwnd_lvgl;
static HWND s_hwnd_panel;
static HWND s_hwnd_info;
static HFONT s_ui_font;

static bool s_bezel_enabled = true;
static bool s_smoke_test = false;
static bool s_dirty_save = false;
static int64_t s_ff_offset_sec = 0;

static wchar_t s_save_a_path[MAX_PATH];
static wchar_t s_save_b_path[MAX_PATH];

#pragma pack(push, 1)
typedef struct {
    char     riff[4];
    uint32_t file_size;
    char     wave[4];
    char     fmt[4];
    uint32_t fmt_size;
    uint16_t audio_fmt;
    uint16_t channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    char     data[4];
    uint32_t data_size;
    int16_t  samples[SIM_SFX_MAX_SAMPLES];
} sim_wav_buf_t;
#pragma pack(pop)

static sim_wav_buf_t s_wav_buf;

static int64_t sim_now_unix(void)
{
    return (int64_t)time(NULL) + s_ff_offset_sec;
}

static void sim_set_ascii_toast(const char *msg)
{
    snprintf(s_ui.toast_msg, sizeof(s_ui.toast_msg), "%s", msg ? msg : "");
    s_ui.toast_ms = (msg && msg[0]) ? 1800u : 0u;
}

static void sim_play_sfx(tarantula_sfx_kind_t kind)
{
    if (s_smoke_test || !s_world.sound_enabled || s_ui.display_off) return;

    static const sim_note_t click_notes[]  = { { 540, 38, 0 } };
    static const sim_note_t feed_notes[]   = { { 523, 70, 20 }, { 659, 80, 20 }, { 784, 110, 0 } };
    static const sim_note_t mist_notes[]   = { { 740, 65, 25 }, { 988, 95, 0 } };
    static const sim_note_t travel_notes[] = { { 440, 85, 25 }, { 554, 85, 25 }, { 659, 130, 0 } };
    static const sim_note_t return_notes[] = { { 523, 80, 20 }, { 659, 80, 20 }, { 784, 85, 20 }, { 1046, 160, 0 } };
    static const sim_note_t molt_notes[]   = { { 392, 95, 25 }, { 523, 95, 25 }, { 659, 100, 25 }, { 784, 180, 0 } };

    const sim_note_t *seq = click_notes;
    size_t count = 1;
    switch (kind) {
    case SFX_CLICK:     seq = click_notes;  count = 1; break;
    case SFX_FEED:      seq = feed_notes;   count = 3; break;
    case SFX_MIST:      seq = mist_notes;   count = 2; break;
    case SFX_TRAVEL_GO: seq = travel_notes; count = 3; break;
    case SFX_RETURN:    seq = return_notes; count = 4; break;
    case SFX_MOLT:      seq = molt_notes;   count = 4; break;
    }

    PlaySoundA(NULL, NULL, 0);

    uint32_t out_idx = 0;
    for (size_t n = 0; n < count; ++n) {
        uint32_t total = (SIM_SFX_SAMPLE_RATE * seq[n].dur_ms) / 1000u;
        uint32_t attack = total / 6u + 1u;
        uint32_t release = total / 2u + 1u;
        float phase = 0.0f;
        float step = 2.0f * (float)M_PI * (float)seq[n].freq_hz / (float)SIM_SFX_SAMPLE_RATE;

        for (uint32_t i = 0; i < total && out_idx < SIM_SFX_MAX_SAMPLES; ++i) {
            float env = 1.0f;
            if (i < attack) {
                env = (float)i / (float)attack;
            } else if (i + release > total) {
                env = (float)(total - i) / (float)release;
            }
            float s = sinf(phase) * 0.82f + sinf(phase * 2.0f) * 0.14f;
            s_wav_buf.samples[out_idx++] = (int16_t)(s * env * 6200.0f);
            phase += step;
            if (phase >= 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;
        }
        uint32_t gap = (SIM_SFX_SAMPLE_RATE * seq[n].gap_ms) / 1000u;
        for (uint32_t g = 0; g < gap && out_idx < SIM_SFX_MAX_SAMPLES; ++g) {
            s_wav_buf.samples[out_idx++] = 0;
        }
    }

    uint32_t data_bytes = out_idx * (uint32_t)sizeof(int16_t);
    memcpy(s_wav_buf.riff, "RIFF", 4);
    s_wav_buf.file_size = 36u + data_bytes;
    memcpy(s_wav_buf.wave, "WAVE", 4);
    memcpy(s_wav_buf.fmt, "fmt ", 4);
    s_wav_buf.fmt_size = 16u;
    s_wav_buf.audio_fmt = 1u;
    s_wav_buf.channels = 1u;
    s_wav_buf.sample_rate = SIM_SFX_SAMPLE_RATE;
    s_wav_buf.byte_rate = SIM_SFX_SAMPLE_RATE * sizeof(int16_t);
    s_wav_buf.block_align = sizeof(int16_t);
    s_wav_buf.bits_per_sample = 16u;
    memcpy(s_wav_buf.data, "data", 4);
    s_wav_buf.data_size = data_bytes;

    PlaySoundA((LPCSTR)&s_wav_buf, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static void init_save_paths(void)
{
    wchar_t exe_path[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        wcscpy(s_save_a_path, L"tarantula_save_a.bin");
        wcscpy(s_save_b_path, L"tarantula_save_b.bin");
        return;
    }
    wchar_t *slash = wcsrchr(exe_path, L'\\');
    if (slash) *(slash + 1) = L'\0';
    _snwprintf(s_save_a_path, MAX_PATH, L"%starantula_save_a.bin", exe_path);
    _snwprintf(s_save_b_path, MAX_PATH, L"%starantula_save_b.bin", exe_path);
}

static size_t read_blob_raw(const wchar_t *path, void *buf, size_t max_len)
{
    FILE *f = _wfopen(path, L"rb");
    if (!f) return 0u;
    size_t n = fread(buf, 1, max_len, f);
    fclose(f);
    return n;
}

static void sim_storage_save(void)
{
    if (s_smoke_test) return;
    s_world.save_seq++;
    tarantula_save_blob_t blob;
    tarantula_save_encode(&s_world, &blob);
    const wchar_t *target = (s_world.save_seq & 1u) ? s_save_a_path : s_save_b_path;
    FILE *f = _wfopen(target, L"wb");
    if (f) {
        fwrite(&blob, 1, sizeof(blob), f);
        fclose(f);
    }
}

static bool sim_storage_load(void)
{
    uint8_t a[sizeof(tarantula_save_blob_t)];
    uint8_t b[sizeof(tarantula_save_blob_t)];
    size_t la = read_blob_raw(s_save_a_path, a, sizeof(a));
    size_t lb = read_blob_raw(s_save_b_path, b, sizeof(b));
    return tarantula_save_select_best_raw(a, la, b, lb, &s_world);
}

static void sim_invalidate_screen(void)
{
    lv_lock();
    lv_obj_t *scr = lv_screen_active();
    if (scr) lv_obj_invalidate(scr);
    lv_unlock();
}

static void sim_sync_time_from_host(void)
{
    time_t now_t = (time_t)sim_now_unix();
    struct tm *lt = localtime(&now_t);
    uint8_t mon = lt ? (uint8_t)(lt->tm_mon + 1) : 6u;
    uint8_t hr = lt ? (uint8_t)lt->tm_hour : 12u;
    uint8_t min = lt ? (uint8_t)lt->tm_min : 0u;
    tarantula_on_sntp_synced(&s_world, sim_now_unix(), mon, hr, min);
    s_world.weather_synced = 1u;
    s_net_status.has_saved_wifi = true;
    s_net_status.saved_wifi_count = 2u;
    snprintf(s_net_status.ssid, sizeof(s_net_status.ssid), "PC-Sim");
    snprintf(s_net_status.ip, sizeof(s_net_status.ip), "127.0.0.1");
    s_net_status.weather_ok = true;
    s_net_status.synced_weather = s_world.weather;
    s_net_status.synced_temp_c = s_world.temperature_c;
    s_net_status.synced_minute = min;
}

static void sim_handle_effect(ui_effect_t eff)
{
    switch (eff) {
    case UI_EFFECT_SFX_CLICK:
        sim_play_sfx(SFX_CLICK);
        break;
    case UI_EFFECT_SFX_FEED:
        sim_play_sfx(SFX_FEED);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_MIST:
        sim_play_sfx(SFX_MIST);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_TRAVEL_GO:
        sim_play_sfx(SFX_TRAVEL_GO);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_RETURN:
        sim_play_sfx(SFX_RETURN);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SFX_MOLT:
        sim_play_sfx(SFX_MOLT);
        s_dirty_save = true;
        break;
    case UI_EFFECT_SAVE_NOW:
    case UI_EFFECT_APPLY_BRIGHTNESS:
        sim_play_sfx(SFX_CLICK);
        s_dirty_save = true;
        break;
    case UI_EFFECT_NET_SYNC_NOW:
        sim_play_sfx(SFX_CLICK);
        sim_sync_time_from_host();
        sim_set_ascii_toast("SYNC OK");
        s_dirty_save = true;
        break;
    case UI_EFFECT_ENTER_BLUFI:
        sim_play_sfx(SFX_CLICK);
        s_net_status.blufi_state = NET_BLUFI_ADVERTISING;
        snprintf(s_net_status.status_text, sizeof(s_net_status.status_text), "热点 Tarantula-Nest 已开启");
        break;
    case UI_EFFECT_EXIT_BLUFI:
        sim_play_sfx(SFX_CLICK);
        s_net_status.blufi_state = NET_BLUFI_OFF;
        s_dirty_save = true;
        break;
    case UI_EFFECT_BLUFI_RECONNECT:
        sim_play_sfx(SFX_CLICK);
        s_net_status.blufi_state = NET_BLUFI_WIFI_CONNECTED;
        sim_sync_time_from_host();
        break;
    case UI_EFFECT_BLUFI_CLEAR_WIFI:
        sim_play_sfx(SFX_CLICK);
        s_net_status.has_saved_wifi = false;
        s_net_status.ssid[0] = '\0';
        s_net_status.ip[0] = '\0';
        s_net_status.blufi_state = NET_BLUFI_ADVERTISING;
        snprintf(s_net_status.status_text, sizeof(s_net_status.status_text), "BLUFI 就绪");
        break;
    default:
        break;
    }
}

static void sim_dispatch_key(ui_key_input_t kin)
{
    bool was_off = s_ui.display_off;
    ui_effect_t eff = tarantula_ui_handle_key(&s_ui, &s_world, kin, sim_now_unix());
    if (was_off) {
        s_ui.display_off = false;
        lv_lock();
        tarantula_ui_set_paused(false);
        lv_unlock();
        sim_invalidate_screen();
        return;
    }
    sim_handle_effect(eff);
}

static void sim_fast_forward(uint32_t seconds)
{
    uint8_t prev_act = s_world.slots[s_world.active_slot].activity;
    for (uint32_t i = 0; i < seconds; ++i) {
        s_ff_offset_sec++;
        tarantula_tick_1s(&s_world, sim_now_unix());
    }
    if (prev_act != ACT_TRAVEL_RETURN_WAIT &&
        s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_RETURN_WAIT) {
        sim_play_sfx(SFX_RETURN);
    }
    s_dirty_save = true;
}

static void sync_codex_mask(void)
{
    uint8_t mask = 0u;
    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        if (s_world.slots[i].revealed) {
            mask |= (uint8_t)(1u << (s_world.slots[i].species % SPIDER_SPECIES_COUNT));
        }
    }
    s_world.codex_ever_mask = mask;
}

static void sim_set_form(int cmd)
{
    if (cmd == IDC_FORM_JUMPING) {
        s_world.active_slot = 3u;
    } else if (s_world.active_slot == 3u) {
        s_world.active_slot = 0u;
    }
    spider_slot_t *s = &s_world.slots[s_world.active_slot];
    if (s->stage == STAGE_EGG) {
        tarantula_hatch_slot(&s_world, s_world.active_slot);
    }
    s_ui.page = PAGE_HOME_IDLE;
    s_ui.sub_tray = SUB_TRAY_NONE;
    if (s->activity == ACT_TRAVEL_AWAY) {
        s->activity = ACT_IDLE;
        s->activity_ms = 0;
        s->activity_dur_ms = 0;
    }
    if (cmd == IDC_FORM_SLING) {
        if (s->species == SPIDER_SPECIES_JUMPING) s->species = SPIDER_SPECIES_PINKTOE;
        s->stage = STAGE_SLING;
        s->molt_count = 0;
        s->molt_progress = 35;
        s->revealed = 0;
        sim_set_ascii_toast("FORM: SLING");
    } else if (cmd == IDC_FORM_JUV) {
        if (s->species == SPIDER_SPECIES_JUMPING) s->species = SPIDER_SPECIES_PINKTOE;
        s->stage = STAGE_JUVENILE;
        s->molt_count = 2;
        s->molt_progress = 65;
        s->revealed = 0;
        sim_set_ascii_toast("FORM: JUVENILE");
    } else if (cmd == IDC_FORM_PINKTOE) {
        s->species = SPIDER_SPECIES_PINKTOE;
        s->stage = STAGE_ADULT;
        s->molt_count = 3;
        s->molt_progress = 100;
        s->revealed = 1;
        sim_set_ascii_toast("FORM: PINKTOE");
    } else if (cmd == IDC_FORM_REDKNEE) {
        s->species = SPIDER_SPECIES_REDKNEE;
        s->stage = STAGE_ADULT;
        s->molt_count = 3;
        s->molt_progress = 100;
        s->revealed = 1;
        sim_set_ascii_toast("FORM: REDKNEE");
    } else if (cmd == IDC_FORM_GBB) {
        s->species = SPIDER_SPECIES_GBB;
        s->stage = STAGE_ADULT;
        s->molt_count = 3;
        s->molt_progress = 100;
        s->revealed = 1;
        sim_set_ascii_toast("FORM: GBB");
    } else if (cmd == IDC_FORM_JUMPING) {
        s->species = SPIDER_SPECIES_JUMPING;
        s->stage = STAGE_ADULT;
        s->molt_count = 3;
        s->molt_progress = 100;
        s->revealed = 1;
        sim_set_ascii_toast("FORM: JUMPING");
    }
    tarantula_anim_init(&s_anim, s);
    sync_codex_mask();
    sim_play_sfx(SFX_CLICK);
    s_dirty_save = true;
}

static void sim_preview_action(int cmd)
{
    spider_slot_t *s = &s_world.slots[s_world.active_slot];
    if (s->stage == STAGE_EGG) {
        tarantula_hatch_slot(&s_world, s_world.active_slot);
    }
    s_ui.page = PAGE_HOME_IDLE;
    s_ui.sub_tray = SUB_TRAY_NONE;

    switch (cmd) {
    case IDC_ACT_IDLE:
        s->activity = ACT_IDLE;
        s->activity_ms = 0;
        s->activity_dur_ms = 0;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_WALK:
        s->activity = ACT_INTERACT_WALK;
        s->activity_ms = 0;
        s->activity_dur_ms = 3200u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_GROOM:
        s->activity = ACT_INTERACT_GROOM;
        s->activity_ms = 0;
        s->activity_dur_ms = 2800u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_SILK:
        s->activity = ACT_INTERACT_SILK;
        s->activity_ms = 0;
        s->activity_dur_ms = 3200u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_SHY:
        s->activity = ACT_INTERACT_SHY;
        s->activity_ms = 0;
        s->activity_dur_ms = 2600u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_MIST:
        s->activity = ACT_MIST;
        s->activity_ms = 0;
        s->activity_dur_ms = 2400u;
        sim_play_sfx(SFX_MIST);
        break;
    case IDC_ACT_BUTT_RUB:
        s->activity = ACT_INTERACT_BUTT_RUB;
        s->activity_ms = 0;
        s->activity_dur_ms = 3600u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_THREAT:
        s->activity = ACT_INTERACT_THREAT;
        s->activity_ms = 0;
        s->activity_dur_ms = 2800u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_HUNT_0:
    case IDC_ACT_HUNT_1:
    case IDC_ACT_HUNT_2:
        s->activity = ACT_FEED_HUNT;
        s->activity_ms = 0;
        s->activity_dur_ms = 3200u;
        s->hunt_variant = (uint8_t)(cmd - IDC_ACT_HUNT_0);
        s->feeder = FEEDER_DUBIA;
        sim_play_sfx(SFX_FEED);
        break;
    case IDC_ACT_EAT_0:
    case IDC_ACT_EAT_1:
    case IDC_ACT_EAT_2:
        s->activity = ACT_FEED_EAT;
        s->activity_ms = 0;
        s->activity_dur_ms = 3800u;
        s->eat_variant = (uint8_t)(cmd - IDC_ACT_EAT_0);
        sim_play_sfx(SFX_FEED);
        break;
    case IDC_ACT_MOLT_FULL:
        if (s->stage >= STAGE_ADULT) {
            /* Debugger preview: replay the 3rd molt transition into adult */
            s->stage = STAGE_JUVENILE;
            s->molt_count = 2u;
        }
        s->activity = ACT_IDLE;
        s->molt_progress = 100u;
        s->hunger = 85u;
        s->humidity = 75u;
        tarantula_trigger_molt(&s_world, s_world.active_slot);
        sim_play_sfx(SFX_MOLT);
        break;
    case IDC_ACT_MOLT_PREP:
        s->activity = ACT_MOLT_PREP_NEST;
        s->activity_ms = 0;
        s->activity_dur_ms = 3600u;
        sim_play_sfx(SFX_CLICK);
        break;
    case IDC_ACT_MOLT_BACK:
        s->activity = ACT_MOLT_ON_BACK;
        s->activity_ms = 0;
        s->activity_dur_ms = 3800u;
        sim_play_sfx(SFX_MOLT);
        break;
    case IDC_ACT_MOLT_REV:
        s->activity = ACT_MOLT_REVEAL;
        s->activity_ms = 0;
        s->activity_dur_ms = 3800u;
        sim_play_sfx(SFX_MOLT);
        break;
    case IDC_ACT_TR_DEPART:
        s->activity = ACT_IDLE;
        tarantula_depart_travel(&s_world, s_world.active_slot, TRAVEL_DUR_15M, sim_now_unix());
        sim_play_sfx(SFX_TRAVEL_GO);
        break;
    case IDC_ACT_TR_AWAY:
        s->activity = ACT_IDLE;
        tarantula_depart_travel(&s_world, s_world.active_slot, TRAVEL_DUR_15M, sim_now_unix());
        s->activity = ACT_TRAVEL_AWAY;
        s->activity_ms = 0;
        s->activity_dur_ms = 0;
        sim_play_sfx(SFX_TRAVEL_GO);
        break;
    case IDC_ACT_TR_RETURN:
        s->activity = ACT_IDLE;
        tarantula_depart_travel(&s_world, s_world.active_slot, TRAVEL_DUR_5M, sim_now_unix());
        s->activity = ACT_TRAVEL_AWAY;
        s->travel_elapsed_sec = s->travel_total_sec;
        tarantula_tick_1s(&s_world, sim_now_unix() + 1);
        sim_play_sfx(SFX_RETURN);
        break;
    default:
        break;
    }
    s_dirty_save = true;
}

static void sim_debug_action(int cmd)
{
    switch (cmd) {
    case IDC_DBG_FF_1M:
        sim_fast_forward(60u);
        sim_set_ascii_toast("+1m");
        break;
    case IDC_DBG_FF_10M:
        sim_fast_forward(600u);
        sim_set_ascii_toast("+10m");
        break;
    case IDC_DBG_RETURN_NOW: {
        int target = -1;
        if (s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_AWAY) {
            target = (int)s_world.active_slot;
        } else {
            for (int i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
                if (s_world.slots[i].activity == ACT_TRAVEL_AWAY) {
                    target = i;
                    break;
                }
            }
        }
        if (target >= 0) {
            s_world.active_slot = (uint8_t)target;
            spider_slot_t *s = &s_world.slots[target];
            uint32_t rem = (s->travel_total_sec > s->travel_elapsed_sec)
                           ? (s->travel_total_sec - s->travel_elapsed_sec + 1u)
                           : 1u;
            sim_fast_forward(rem);
            s_ui.page = PAGE_HOME_IDLE;
            s_ui.sub_tray = SUB_TRAY_NONE;
            sim_play_sfx(SFX_RETURN);
            sim_set_ascii_toast("RETURN!");
        } else {
            sim_set_ascii_toast("NO TRIP");
        }
        break;
    }
    case IDC_DBG_UNLOCK_TR: {
        uint8_t tid = 0;
        bool found = false;
        for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
            if ((s_world.owned_treasures_mask & (UINT64_C(1) << i)) == 0u) {
                tid = i;
                found = true;
                break;
            }
        }
        if (!found) {
            tid = (uint8_t)(tarantula_rng_next(&s_world) % TARANTULA_TREASURE_COUNT);
        }
        s_world.owned_treasures_mask |= (UINT64_C(1) << tid);
        s_world.treasure_counts[tid]++;
        snprintf(s_ui.toast_msg, sizeof(s_ui.toast_msg), "%s",
                 tarantula_treasure_meta(tid)->name);
        s_ui.toast_ms = 2200u;
        sim_play_sfx(SFX_RETURN);
        s_dirty_save = true;
        break;
    }
    case IDC_DBG_WEATHER: {
        static const int8_t k_temps[TARANTULA_WEATHER_COUNT] = { 23, 20, 15, 19, 17, 16, 18, 0 };
        s_world.weather = (uint8_t)((s_world.weather + 1u) % TARANTULA_WEATHER_COUNT);
        s_world.weather_synced = 1u;
        s_world.temperature_c = k_temps[s_world.weather];
        sim_play_sfx(SFX_CLICK);
        snprintf(s_ui.toast_msg, sizeof(s_ui.toast_msg), "%s %d℃",
                 tarantula_weather_name((weather_kind_t)s_world.weather), (int)s_world.temperature_c);
        s_ui.toast_ms = 1600u;
        s_dirty_save = true;
        break;
    }
    case IDC_DBG_DAYPHASE: {
        day_phase_t ph = tarantula_get_day_phase(&s_world);
        static const uint8_t next_hr[4] = { 12u, 18u, 22u, 6u };
        static const char *const ph_tags[4] = { "NOON", "DUSK", "NIGHT", "DAWN" };
        s_world.hour = next_hr[(uint8_t)ph % 4u];
        s_world.minute = 15u;
        s_world.time_synced = 1u;
        sim_play_sfx(SFX_CLICK);
        snprintf(s_ui.toast_msg, sizeof(s_ui.toast_msg), "%s %02u:15",
                 ph_tags[(uint8_t)ph % 4u], (unsigned)s_world.hour);
        s_ui.toast_ms = 1600u;
        s_dirty_save = true;
        break;
    }
    case IDC_DBG_BEZEL:
        s_bezel_enabled = !s_bezel_enabled;
        sim_invalidate_screen();
        sim_play_sfx(SFX_CLICK);
        sim_set_ascii_toast(s_bezel_enabled ? "BEZEL ON" : "BEZEL OFF");
        break;
    case IDC_DBG_SLEEP:
        s_ui.display_off = !s_ui.display_off;
        lv_lock();
        tarantula_ui_set_paused(s_ui.display_off);
        lv_unlock();
        sim_invalidate_screen();
        sim_play_sfx(SFX_CLICK);
        if (!s_ui.display_off) sim_set_ascii_toast("WAKE");
        break;
    case IDC_DBG_RESET:
        tarantula_world_init(&s_world, (uint32_t)(GetTickCount() ^ 0xA55A1234u));
        sim_sync_time_from_host();
        tarantula_ui_state_init(&s_ui, &s_world);
        tarantula_anim_init(&s_anim, &s_world.slots[s_world.active_slot]);
        s_dirty_save = true;
        sim_storage_save();
        sim_play_sfx(SFX_CLICK);
        sim_set_ascii_toast("RESET");
        break;
    default:
        break;
    }
}

static void flush_start_cb(lv_event_t *e)
{
    lv_display_t *disp = lv_event_get_target(e);
    if (!disp || !lv_display_flush_is_last(disp)) return;

    lv_draw_buf_t *draw_buf = lv_display_get_buf_active(disp);
    if (!draw_buf || !draw_buf->data ||
        draw_buf->header.w != SIM_LCD_W || draw_buf->header.h != SIM_LCD_H ||
        lv_display_get_color_format(disp) != LV_COLOR_FORMAT_RGB565) {
        return;
    }

    if (s_ui.display_off) {
        for (int32_t y = 0; y < SIM_LCD_H; ++y) {
            uint16_t *row = (uint16_t *)(draw_buf->data + (size_t)y * draw_buf->header.stride);
            for (int32_t x = 0; x < SIM_LCD_W; ++x) {
                row[x] = 0x0841u;
            }
        }
        return;
    }

    if (!s_bezel_enabled) return;

    for (int32_t y = 0; y < SIM_LCD_H; ++y) {
        int32_t x1 = 0, x2 = SIM_LCD_W - 1;
        uint16_t *row = (uint16_t *)(draw_buf->data + (size_t)y * draw_buf->header.stride);
        if (!bsp_display_rounded_row_span(y, SIM_LCD_W, SIM_LCD_H, SIM_LCD_RADIUS, &x1, &x2)) {
            for (int32_t x = 0; x < SIM_LCD_W; ++x) row[x] = 0x1082u;
            continue;
        }
        for (int32_t x = 0; x < x1; ++x) row[x] = 0x1082u;
        for (int32_t x = x2 + 1; x < SIM_LCD_W; ++x) row[x] = 0x1082u;
    }
}

static const char *page_name(ui_page_t p)
{
    switch (p) {
    case PAGE_STARTER_SELECT:    return "P1 开局选卵";
    case PAGE_HOME_IDLE:         return "P2 纯净生态";
    case PAGE_FLOATING_HUD:      return "P3 悬浮6圆章";
    case PAGE_SPIDER_SWITCH:     return "三蛛栖位切换";
    case PAGE_RELICS:            return "遗物珍藏";
    case PAGE_JOURNAL_STATUS:    return "手账①·状态";
    case PAGE_JOURNAL_SETTINGS:  return "手账②·设置";
    case PAGE_TRAVEL_REPORT:     return "归途明信片";
    case PAGE_BLUFI_SETUP:       return "BLUFI配网";
    default:                     return "未知";
    }
}

static const char *act_name(uint8_t act)
{
    switch (act) {
    case ACT_IDLE:               return "栖息";
    case ACT_FEED_HUNT:          return "捕猎";
    case ACT_FEED_EAT:           return "进食";
    case ACT_MIST:               return "喷雾";
    case ACT_INTERACT_GROOM:     return "理毛";
    case ACT_INTERACT_SILK:      return "铺丝";
    case ACT_INTERACT_WALK:      return "漫步";
    case ACT_INTERACT_SHY:       return "害羞缩爪";
    case ACT_INTERACT_BUTT_RUB:  return "转身搓屁股";
    case ACT_INTERACT_THREAT:    return "威慑/擦眼";
    case ACT_MOLT_PREP_NEST:     return "铺蜕皮丝床";
    case ACT_MOLT_ON_BACK:       return "翻肚蜕皮中";
    case ACT_MOLT_REVEAL:        return "成体揭晓";
    case ACT_TRAVEL_DEPART:      return "无包出发";
    case ACT_TRAVEL_AWAY:        return "外出远行";
    case ACT_TRAVEL_RETURN_WAIT: return "待拆明信片";
    default:                     return "?";
    }
}

static void update_panel_info(void)
{
    if (!s_hwnd_info) return;

    const spider_pose_t *p = &s_anim.current;
    const spider_slot_t *cur = &s_world.slots[s_world.active_slot];
    char utf8[1400];
    int pos = snprintf(
        utf8, sizeof(utf8),
        "页面: %s | 遗物: %u/%u | 图鉴: %u/4\r\n"
        "时间: %02u:%02u | 天气: %s %d°C | 遮罩: %s%s\r\n"
        "动作: %s | 3D帧:F%u | 腾空:%.0fpx | 1:1真3D\r\n"
        "----------------------------------------------------\r\n",
        page_name(s_ui.page),
        (unsigned)tarantula_owned_treasure_count(&s_world),
        (unsigned)TARANTULA_TREASURE_COUNT,
        (unsigned)tarantula_revealed_species_count(&s_world),
        (unsigned)s_world.hour,
        (unsigned)s_world.minute,
        tarantula_weather_name((weather_kind_t)s_world.weather),
        (int)s_world.temperature_c,
        s_bezel_enabled ? "R30开" : "关",
        s_ui.display_off ? " [息屏]" : "",
        act_name(cur->activity),
        (unsigned)p->anim_frame_a,
        (double)p->air_height);

    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT && pos < (int)sizeof(utf8) - 120; ++i) {
        const spider_slot_t *s = &s_world.slots[i];
        const species_meta_t *sm = tarantula_species_meta((spider_species_t)s->species);
        char extra[48] = "";
        if (s->activity == ACT_TRAVEL_AWAY) {
            uint32_t rem = (s->travel_total_sec > s->travel_elapsed_sec)
                           ? (s->travel_total_sec - s->travel_elapsed_sec)
                           : 0u;
            snprintf(extra, sizeof(extra), " 剩%02lu:%02lu",
                     (unsigned long)(rem / 60u), (unsigned long)(rem % 60u));
        }
        pos += snprintf(
            utf8 + pos, sizeof(utf8) - (size_t)pos,
            "%s[%u] %s | %s (%s/%u/3蜕) | 饱%u 湿%u 心%u 蜕%u%% | %s%s\r\n",
            (i == s_world.active_slot) ? "▶ " : "  ",
            (unsigned)(i + 1u),
            tarantula_habitat_name(i),
            sm->name,
            tarantula_stage_name(s),
            (unsigned)s->molt_count,
            (unsigned)s->hunger,
            (unsigned)s->humidity,
            (unsigned)s->mood,
            (unsigned)s->molt_progress,
            act_name(s->activity),
            extra);
    }

    wchar_t wbuf[1400];
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wbuf, (int)(sizeof(wbuf) / sizeof(wbuf[0])));
    SetWindowTextW(s_hwnd_info, wbuf);
}

static LRESULT CALLBACK panel_wnd_proc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg) {
    case WM_COMMAND:
        if (HIWORD(wParam) == BN_CLICKED) {
            int id = (int)LOWORD(wParam);
            if (id == IDC_BTN_UP) sim_dispatch_key(KEY_IN_UP_CLICK);
            else if (id == IDC_BTN_DOWN) sim_dispatch_key(KEY_IN_DOWN_CLICK);
            else if (id == IDC_BTN_UP_DBL) sim_dispatch_key(KEY_IN_UP_DOUBLE);
            else if (id == IDC_BTN_DOWN_DBL) sim_dispatch_key(KEY_IN_DOWN_DOUBLE);
            else if (id == IDC_BTN_UP_LONG) sim_dispatch_key(KEY_IN_UP_LONG);
            else if (id == IDC_BTN_DOWN_LONG) sim_dispatch_key(KEY_IN_DOWN_LONG);
            else if (id == IDC_BTN_OK_CLICK) sim_dispatch_key(KEY_IN_OK_CLICK);
            else if (id == IDC_BTN_OK_LONG) sim_dispatch_key(KEY_IN_OK_LONG);
            else if (id >= IDC_DBG_FF_1M && id <= IDC_DBG_DAYPHASE) sim_debug_action(id);
            else if (id >= IDC_FORM_SLING && id <= IDC_FORM_JUMPING) sim_set_form(id);
            else if (id >= IDC_ACT_IDLE && id <= IDC_ACT_TR_RETURN) sim_preview_action(id);
            update_panel_info();
            SetFocus(hWnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        exit(0);
    default:
        break;
    }
    return DefWindowProcW(hWnd, uMsg, wParam, lParam);
}

static void add_ctrl(HWND parent, const wchar_t *cls, const wchar_t *text,
                     DWORD style, int x, int y, int w, int h, int id)
{
    HWND hw = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                              x, y, w, h, parent, (HMENU)(intptr_t)id, NULL, NULL);
    if (s_ui_font) SendMessageW(hw, WM_SETFONT, (WPARAM)s_ui_font, TRUE);
    if (id == IDC_INFO_TEXT) s_hwnd_info = hw;
}

static void create_control_panel(void)
{
    WNDCLASSEXW wc = { 0 };
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = panel_wnd_proc;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TarantulaSimPanel";
    RegisterClassExW(&wc);

    s_ui_font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                            L"Microsoft YaHei UI");

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 468, 822 };
    AdjustWindowRectEx(&rc, style, FALSE, 0);

    s_hwnd_panel = CreateWindowExW(
        0, L"TarantulaSimPanel", L"毛足蛛模拟器 · 全动作动画调试与遥控台",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, NULL, NULL);

    int y = 8;
    add_ctrl(s_hwnd_panel, L"STATIC",
             L"【实体三键遥控】(↑↓双击快切蛛[Q/E] · 短按互动/菜单 · 长按切窝/遗物/手账)",
             SS_LEFT, 12, y, 444, 18, 0);
    y += 22;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"▲ 上键短按 (↑/W)", BS_PUSHBUTTON, 12, y, 144, 28, IDC_BTN_UP);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"▼ 下键短按 (↓/S)", BS_PUSHBUTTON, 162, y, 144, 28, IDC_BTN_DOWN);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"● 确认短按", BS_PUSHBUTTON, 312, y, 144, 28, IDC_BTN_OK_CLICK);
    y += 32;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"⏫ 上键长按(四蛛)", BS_PUSHBUTTON, 12, y, 144, 26, IDC_BTN_UP_LONG);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"⏬ 下键长按(遗物)", BS_PUSHBUTTON, 162, y, 144, 26, IDC_BTN_DOWN_LONG);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"◉ 确认长按(手账)", BS_PUSHBUTTON, 312, y, 144, 26, IDC_BTN_OK_LONG);
    y += 30;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"▲▲ 上键双击 · 上一只蜘蛛 [Q]", BS_PUSHBUTTON, 12, y, 219, 26, IDC_BTN_UP_DBL);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"▼▼ 下键双击 · 下一只蜘蛛 [E]", BS_PUSHBUTTON, 237, y, 219, 26, IDC_BTN_DOWN_DBL);

    y += 36;
    add_ctrl(s_hwnd_panel, L"STATIC",
             L"【切换外观形态】(8套真3D模型：幼蛛 / 亚成体 / 三大成体 / 黑跳蛛)",
             SS_LEFT, 12, y, 444, 18, 0);
    y += 22;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"幼蛛", BS_PUSHBUTTON, 12, y, 68, 26, IDC_FORM_SLING);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"亚成体", BS_PUSHBUTTON, 85, y, 70, 26, IDC_FORM_JUV);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"粉趾成体", BS_PUSHBUTTON, 160, y, 72, 26, IDC_FORM_PINKTOE);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"红膝成体", BS_PUSHBUTTON, 237, y, 72, 26, IDC_FORM_REDKNEE);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"绿瓶蓝", BS_PUSHBUTTON, 314, y, 68, 26, IDC_FORM_GBB);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"黑跳蛛", BS_PUSHBUTTON, 387, y, 69, 26, IDC_FORM_JUMPING);

    y += 34;
    add_ctrl(s_hwnd_panel, L"STATIC",
             L"【全部蜘蛛真3D动作预览】(共 21 项，含转身搓屁股/高举威慑/擦大眼)",
             SS_LEFT, 12, y, 444, 18, 0);
    y += 22;

    static const struct { int id; const wchar_t *label; } k_acts[21] = {
        { IDC_ACT_IDLE,      L"栖息呼吸" },
        { IDC_ACT_WALK,      L"漫步/跳跃巡视" },
        { IDC_ACT_GROOM,     L"理毛/求偶挥舞" },
        { IDC_ACT_BUTT_RUB,  L"★转身搓屁股" },
        { IDC_ACT_THREAT,    L"★高举威慑/擦眼" },
        { IDC_ACT_SILK,      L"360°铺丝/扭屁股" },
        { IDC_ACT_SHY,       L"害羞缩球" },
        { IDC_ACT_MIST,      L"喷雾轻颤" },
        { IDC_ACT_HUNT_0,    L"捕猎① 潜行扑咬" },
        { IDC_ACT_HUNT_1,    L"捕猎② 仰身威慑" },
        { IDC_ACT_HUNT_2,    L"捕猎③ 侧翼拦截" },
        { IDC_ACT_EAT_0,     L"进食① 埋头大口啃" },
        { IDC_ACT_EAT_1,     L"进食② 垫高抱球" },
        { IDC_ACT_EAT_2,     L"进食③ 快乐跺脚舞" },
        { IDC_ACT_MOLT_FULL, L"蜕皮·全流程连播" },
        { IDC_ACT_MOLT_PREP, L"蜕皮① 铺厚丝床" },
        { IDC_ACT_MOLT_BACK, L"蜕皮② 3D翻肚" },
        { IDC_ACT_MOLT_REV,  L"蜕皮③ 新旧揭晓" },
        { IDC_ACT_TR_DEPART, L"旅行·无包出发" },
        { IDC_ACT_TR_AWAY,   L"旅行·空窝留信" },
        { IDC_ACT_TR_RETURN, L"旅行·归来待拆" },
    };
    for (int i = 0; i < 21; ++i) {
        int col = i % 3;
        int row = i / 3;
        int bx = 12 + col * 150;
        int by = y + row * 30;
        add_ctrl(s_hwnd_panel, L"BUTTON", k_acts[i].label, BS_PUSHBUTTON,
                 bx, by, 144, 26, k_acts[i].id);
    }

    y += 7 * 30 + 6;
    add_ctrl(s_hwnd_panel, L"STATIC",
             L"【环境与快捷工具】(键盘数字键 1 ~ 9 直接触发)",
             SS_LEFT, 12, y, 444, 18, 0);
    y += 22;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[1] 快进+1分", BS_PUSHBUTTON, 12, y, 106, 26, IDC_DBG_FF_1M);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[2] 快进+10分", BS_PUSHBUTTON, 124, y, 106, 26, IDC_DBG_FF_10M);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[3] 旅行秒回", BS_PUSHBUTTON, 236, y, 106, 26, IDC_DBG_RETURN_NOW);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[4] 解锁1遗物", BS_PUSHBUTTON, 348, y, 108, 26, IDC_DBG_UNLOCK_TR);
    y += 30;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[5] 切换8种天气", BS_PUSHBUTTON, 12, y, 106, 26, IDC_DBG_WEATHER);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[6] 圆角遮罩", BS_PUSHBUTTON, 124, y, 106, 26, IDC_DBG_BEZEL);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[7] 息屏/唤醒", BS_PUSHBUTTON, 236, y, 106, 26, IDC_DBG_SLEEP);
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[8] 重置新档", BS_PUSHBUTTON, 348, y, 108, 26, IDC_DBG_RESET);
    y += 30;
    add_ctrl(s_hwnd_panel, L"BUTTON", L"[9] 切换昼夜时段 (黎明粉光 / 白昼 / 黄昏暖橘 / 夜晚蓝月萤火虫)",
             BS_PUSHBUTTON, 12, y, 444, 26, IDC_DBG_DAYPHASE);

    y += 34;
    add_ctrl(s_hwnd_panel, L"STATIC", L"", SS_LEFT | WS_BORDER, 12, y, 444, 174, IDC_INFO_TEXT);

    if (s_hwnd_lvgl) {
        RECT lv_rc, pan_rc;
        GetWindowRect(s_hwnd_lvgl, &lv_rc);
        GetWindowRect(s_hwnd_panel, &pan_rc);
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int lv_w = lv_rc.right - lv_rc.left;
        int lv_h = lv_rc.bottom - lv_rc.top;
        int pan_w = pan_rc.right - pan_rc.left;
        int total_w = lv_w + 18 + pan_w;
        int start_x = (sw - total_w) / 2;
        if (start_x < 20) start_x = 20;
        int start_y = (sh - (pan_rc.bottom - pan_rc.top)) / 2;
        if (start_y < 16) start_y = 16;
        SetWindowPos(s_hwnd_lvgl, NULL, start_x, start_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(s_hwnd_panel, NULL, start_x + lv_w + 18, start_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        (void)lv_h;
    }

    ShowWindow(s_hwnd_panel, SW_SHOW);
    UpdateWindow(s_hwnd_panel);
}

static bool key_edge(int vk, bool *prev_state)
{
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool edge = down && !(*prev_state);
    *prev_state = down;
    return edge;
}

static bool cursor_in_lvgl_client(void)
{
    if (!s_hwnd_lvgl) return false;
    POINT pt;
    RECT rc;
    if (!GetCursorPos(&pt) || !GetClientRect(s_hwnd_lvgl, &rc)) return false;
    ScreenToClient(s_hwnd_lvgl, &pt);
    return PtInRect(&rc, pt) != 0;
}

static void poll_hold_key(bool pressed, DWORD now_ms, bool *active, bool *long_fired,
                          DWORD *down_ms, ui_key_input_t click_k, ui_key_input_t long_k)
{
    if (pressed && !(*active)) {
        *active = true;
        *long_fired = false;
        *down_ms = now_ms;
    } else if (pressed && *active) {
        if (!(*long_fired) && (now_ms - *down_ms >= SIM_OK_LONG_MS)) {
            *long_fired = true;
            sim_dispatch_key(long_k);
        }
    } else if (!pressed && *active) {
        *active = false;
        if (!(*long_fired)) {
            sim_dispatch_key(click_k);
        }
    }
}

static void poll_hold_or_dbl_key(bool pressed, DWORD now_ms, bool *active, bool *long_fired,
                                 DWORD *down_ms, bool *pending_click, DWORD *release_ms,
                                 ui_key_input_t click_k, ui_key_input_t dbl_k, ui_key_input_t long_k)
{
    if (*pending_click && !pressed && (now_ms - *release_ms >= 220u)) {
        *pending_click = false;
        sim_dispatch_key(click_k);
    }
    if (pressed && !(*active)) {
        *active = true;
        *long_fired = false;
        *down_ms = now_ms;
    } else if (pressed && *active) {
        if (!(*long_fired) && (now_ms - *down_ms >= SIM_OK_LONG_MS)) {
            *long_fired = true;
            *pending_click = false;
            sim_dispatch_key(long_k);
        }
    } else if (!pressed && *active) {
        *active = false;
        if (!(*long_fired)) {
            if (*pending_click && (now_ms - *release_ms <= 260u)) {
                *pending_click = false;
                sim_dispatch_key(dbl_k);
            } else {
                *pending_click = true;
                *release_ms = now_ms;
            }
        }
    }
}

static void poll_keyboard_and_mouse(DWORD now_ms)
{
    static bool p_esc, p_back, p_rbtn, p_q, p_e;
    static bool p_num[9];
    static bool up_active = false, up_long_fired = false, up_pending = false;
    static DWORD up_down_ms = 0, up_rel_ms = 0;
    static bool down_active = false, down_long_fired = false, down_pending = false;
    static DWORD down_down_ms = 0, down_rel_ms = 0;
    static bool ok_active = false, ok_long_fired = false;
    static DWORD ok_down_ms = 0;

    HWND fg = GetForegroundWindow();
    if (fg != s_hwnd_lvgl && fg != s_hwnd_panel) {
        up_active = false;
        up_pending = false;
        down_active = false;
        down_pending = false;
        ok_active = false;
        return;
    }

    bool up_pressed = ((GetAsyncKeyState(VK_UP) & 0x8000) != 0) ||
                      ((GetAsyncKeyState(VK_LEFT) & 0x8000) != 0) ||
                      ((GetAsyncKeyState('W') & 0x8000) != 0);
    bool down_pressed = ((GetAsyncKeyState(VK_DOWN) & 0x8000) != 0) ||
                        ((GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0) ||
                        ((GetAsyncKeyState('S') & 0x8000) != 0);
    poll_hold_or_dbl_key(up_pressed, now_ms, &up_active, &up_long_fired, &up_down_ms,
                         &up_pending, &up_rel_ms, KEY_IN_UP_CLICK, KEY_IN_UP_DOUBLE, KEY_IN_UP_LONG);
    poll_hold_or_dbl_key(down_pressed, now_ms, &down_active, &down_long_fired, &down_down_ms,
                         &down_pending, &down_rel_ms, KEY_IN_DOWN_CLICK, KEY_IN_DOWN_DOUBLE, KEY_IN_DOWN_LONG);

    if (key_edge('Q', &p_q)) {
        sim_dispatch_key(KEY_IN_UP_DOUBLE);
    }
    if (key_edge('E', &p_e)) {
        sim_dispatch_key(KEY_IN_DOWN_DOUBLE);
    }

    if (key_edge(VK_ESCAPE, &p_esc) || key_edge(VK_BACK, &p_back)) {
        sim_dispatch_key(KEY_IN_OK_LONG);
    }
    if (key_edge(VK_RBUTTON, &p_rbtn) && cursor_in_lvgl_client()) {
        sim_dispatch_key(KEY_IN_OK_LONG);
    }

    for (int i = 0; i < 9; ++i) {
        bool down = ((GetAsyncKeyState('1' + i) & 0x8000) != 0) ||
                    ((GetAsyncKeyState(VK_NUMPAD1 + i) & 0x8000) != 0);
        if (down && !p_num[i]) {
            sim_debug_action(IDC_DBG_FF_1M + i);
        }
        p_num[i] = down;
    }

    bool space_or_enter = ((GetAsyncKeyState(VK_SPACE) & 0x8000) != 0) ||
                          ((GetAsyncKeyState(VK_RETURN) & 0x8000) != 0);
    bool lbtn_now = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    bool ok_pressed = space_or_enter || (lbtn_now && (ok_active || cursor_in_lvgl_client()));
    poll_hold_key(ok_pressed, now_ms, &ok_active, &ok_long_fired, &ok_down_ms,
                  KEY_IN_OK_CLICK, KEY_IN_OK_LONG);
}

static void save_fb_bmp(lv_display_t *disp, const char *path)
{
    lv_lock();
    lv_draw_buf_t *buf = lv_display_get_buf_active(disp);
    if (!buf || !buf->data || buf->header.w != SIM_LCD_W || buf->header.h != SIM_LCD_H) {
        lv_unlock();
        return;
    }
    uint8_t header[54] = { 0 };
    uint32_t row_bytes = SIM_LCD_W * 3u;
    uint32_t img_bytes = row_bytes * SIM_LCD_H;
    uint32_t file_size = 54u + img_bytes;
    header[0] = 'B'; header[1] = 'M';
    memcpy(header + 2, &file_size, 4);
    uint32_t off = 54u;
    memcpy(header + 10, &off, 4);
    uint32_t dib = 40u;
    memcpy(header + 14, &dib, 4);
    int32_t w = SIM_LCD_W, h = -SIM_LCD_H;
    memcpy(header + 18, &w, 4);
    memcpy(header + 22, &h, 4);
    uint16_t planes = 1u, bpp = 24u;
    memcpy(header + 26, &planes, 2);
    memcpy(header + 28, &bpp, 2);
    memcpy(header + 34, &img_bytes, 4);

    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(header, 1, sizeof(header), f);
        uint8_t row_bgr[SIM_LCD_W * 3];
        for (int y = 0; y < SIM_LCD_H; ++y) {
            const uint16_t *src = (const uint16_t *)(buf->data + (size_t)y * buf->header.stride);
            for (int x = 0; x < SIM_LCD_W; ++x) {
                uint16_t v = src[x];
                uint8_t r = (uint8_t)(((v >> 11) & 0x1Fu) * 255u / 31u);
                uint8_t g = (uint8_t)(((v >> 5) & 0x3Fu) * 255u / 63u);
                uint8_t b = (uint8_t)((v & 0x1Fu) * 255u / 31u);
                row_bgr[x * 3 + 0] = b;
                row_bgr[x * 3 + 1] = g;
                row_bgr[x * 3 + 2] = r;
            }
            fwrite(row_bgr, 1, sizeof(row_bgr), f);
        }
        fclose(f);
    }
    lv_unlock();
}

static void pump_and_dump(lv_display_t *disp, const char *dir, const char *name, int frames)
{
    for (int i = 0; i < frames; ++i) {
        tarantula_step_anim_ms(&s_world, 33u);
        tarantula_ui_tick_ms(&s_ui, &s_world, 33u);
        tarantula_anim_step(&s_anim, &s_world.slots[s_world.active_slot], 33u);
        lv_lock();
        tarantula_ui_render(&s_world, &s_ui, &s_anim, &s_net_status, 92);
        lv_unlock();
        lv_timer_handler();
        Sleep(12);
    }
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\%s", dir, name);
    save_fb_bmp(disp, path);
}

static void run_dump_screens(lv_display_t *disp, const char *dir)
{
    CreateDirectoryA(dir, NULL);

    /* 01: P1 Starter Select */
    tarantula_world_init(&s_world, 0x11223344u);
    s_world.hour = 14u;
    s_world.minute = 35u;
    s_world.weather = WEATHER_CLEAR;
    s_world.temperature_c = 22;
    s_world.slots[0].species = SPIDER_SPECIES_PINKTOE;
    s_world.slots[1].species = SPIDER_SPECIES_REDKNEE;
    s_world.slots[2].species = SPIDER_SPECIES_GBB;
    tarantula_ui_state_init(&s_ui, &s_world);
    tarantula_anim_init(&s_anim, &s_world.slots[1]);
    pump_and_dump(disp, dir, "01_p1_starter.bmp", 8);

    /* 02: P2 Sling on Canopy */
    tarantula_hatch_slot(&s_world, 0);
    s_world.active_slot = 0;
    s_ui.page = PAGE_HOME_IDLE;
    tarantula_anim_init(&s_anim, &s_world.slots[0]);
    pump_and_dump(disp, dir, "02_p2_sling_canopy.bmp", 10);

    /* 03: P2 Adult Redknee on Burrow + Ornament */
    tarantula_hatch_slot(&s_world, 1);
    s_world.slots[1].stage = STAGE_ADULT;
    s_world.slots[1].molt_count = 3;
    s_world.slots[1].revealed = 1;
    s_world.slots[1].ornament_id = 14; /* pinecone */
    s_world.owned_treasures_mask = UINT64_C(0x0000FFFFFFFFFFFF);
    s_world.active_slot = 1;
    tarantula_anim_init(&s_anim, &s_world.slots[1]);
    pump_and_dump(disp, dir, "03_p2_redknee_burrow.bmp", 14);

    /* 04: P3 Floating HUD + Pomodoro Travel Duration Arc (5/10/15/20m) on Adult Pinktoe */
    s_world.slots[0].stage = STAGE_ADULT;
    s_world.slots[0].molt_count = 3;
    s_world.slots[0].revealed = 1;
    s_world.active_slot = 0;
    s_ui.page = PAGE_FLOATING_HUD;
    s_ui.medallion_idx = MEDALLION_TRAVEL;
    s_ui.sub_tray = SUB_TRAY_TRAVEL;
    s_ui.pack_idx = TRAVEL_DUR_15M;
    tarantula_anim_init(&s_anim, &s_world.slots[0]);
    pump_and_dump(disp, dir, "04_p3_pinktoe_hud.bmp", 16);

    /* 05: P4 Eating Silk Ball (Redknee) */
    s_world.active_slot = 1;
    s_ui.page = PAGE_HOME_IDLE;
    s_ui.sub_tray = SUB_TRAY_NONE;
    s_world.slots[1].activity = ACT_FEED_EAT;
    s_world.slots[1].activity_ms = 600u;
    s_world.slots[1].activity_dur_ms = 3400u;
    s_world.slots[1].eat_variant = 1;
    tarantula_anim_init(&s_anim, &s_world.slots[1]);
    pump_and_dump(disp, dir, "05_p4_redknee_eating.bmp", 12);

    /* 06: P5b Upside-down Molting (GBB) */
    tarantula_hatch_slot(&s_world, 2);
    s_world.slots[2].stage = STAGE_ADULT;
    s_world.slots[2].molt_count = 2;
    s_world.slots[2].revealed = 1;
    s_world.slots[2].activity = ACT_MOLT_ON_BACK;
    s_world.slots[2].activity_ms = 1200u;
    s_world.slots[2].activity_dur_ms = 3400u;
    s_world.active_slot = 2;
    tarantula_anim_init(&s_anim, &s_world.slots[2]);
    pump_and_dump(disp, dir, "06_p5b_gbb_molt_back.bmp", 14);

    /* 07: P5c Molt Reveal + Exuvia (GBB) */
    s_world.slots[2].activity = ACT_MOLT_REVEAL;
    s_world.slots[2].activity_ms = 1200u;
    s_world.slots[2].activity_dur_ms = 3400u;
    tarantula_anim_init(&s_anim, &s_world.slots[2]);
    pump_and_dump(disp, dir, "07_p5c_gbb_reveal.bmp", 14);

    /* 08: Journal Status (molt ready showing prominent manual molt button!) */
    s_world.slots[2].activity = ACT_IDLE;
    s_world.slots[2].stage = STAGE_SLING;
    s_world.slots[2].molt_count = 1;
    s_world.slots[2].molt_progress = 100;
    s_world.slots[2].humidity = 72;
    s_world.slots[2].revealed = 0;
    s_ui.page = PAGE_JOURNAL_STATUS;
    tarantula_anim_init(&s_anim, &s_world.slots[2]);
    pump_and_dump(disp, dir, "08_p6_journal_status.bmp", 18);

    /* 09: Dedicated 4-Spider Switch Panel (Pinktoe adult + Redknee 1/3 sling + Unhatched egg + Adult Black Jumping Spider) */
    s_world.slots[0].stage = STAGE_ADULT;
    s_world.slots[0].molt_count = 3;
    s_world.slots[0].revealed = 1;
    s_world.slots[1].stage = STAGE_SLING;
    s_world.slots[1].molt_count = 1;
    s_world.slots[1].revealed = 0;
    s_world.slots[2].stage = STAGE_EGG;
    s_world.slots[2].molt_count = 0;
    s_world.slots[2].revealed = 0;
    tarantula_hatch_slot(&s_world, 3);
    s_world.codex_ever_mask = (1u << SPIDER_SPECIES_PINKTOE) | (1u << SPIDER_SPECIES_JUMPING);
    s_world.active_slot = 3;
    s_ui.page = PAGE_SPIDER_SWITCH;
    s_ui.codex_cursor = 3;
    tarantula_anim_init(&s_anim, &s_world.slots[3]);
    pump_and_dump(disp, dir, "09_p7_journal_codex.bmp", 14);

    /* 10: Dedicated Relics Page (page 5 showing new Pinktoe canopy biome relics 24..29 + 8 page dots) */
    s_ui.page = PAGE_RELICS;
    s_ui.treasure_page = 4;
    s_ui.treasure_cursor = 5;
    pump_and_dump(disp, dir, "10_p8_journal_treasures.bmp", 10);

    /* 10b: Page 8 showing Jumping Spider fern biome relics 42..47 */
    s_ui.treasure_page = 7;
    s_ui.treasure_cursor = 5;
    pump_and_dump(disp, dir, "10b_p8_treasures_p8.bmp", 8);

    /* 11: Home Idle — Cute Black Velvet Jumping Spider on Dewy Fern Habitat + Option A bottom bar */
    s_world.active_slot = 3;
    s_world.slots[3].activity = ACT_IDLE;
    s_ui.page = PAGE_HOME_IDLE;
    tarantula_anim_init(&s_anim, &s_world.slots[3]);
    pump_and_dump(disp, dir, "11_p2_jumping_fern.bmp", 14);

    /* 12: Journal Status — Adult Black Velvet Jumping Spider (zero title overlap) */
    s_ui.page = PAGE_JOURNAL_STATUS;
    pump_and_dump(disp, dir, "12_p6_jumping_status.bmp", 14);
}

static void run_dump_weather(lv_display_t *disp, const char *dir)
{
    CreateDirectoryA(dir, NULL);
    tarantula_world_init(&s_world, 0x20261129u);
    s_world.slots[0].species = SPIDER_SPECIES_PINKTOE;
    tarantula_hatch_slot(&s_world, 0);
    s_world.slots[0].stage = STAGE_ADULT;
    s_world.slots[0].molt_count = 3;
    s_world.slots[0].revealed = 1;
    s_world.active_slot = 0;
    s_ui.page = PAGE_HOME_IDLE;
    tarantula_anim_init(&s_anim, &s_world.slots[0]);

    static const struct {
        const char *file;
        uint8_t hour;
        uint8_t weather;
        int8_t temp_c;
        uint32_t anim_ms;
    } k_cases[8] = {
        { "w01_dawn_clear.bmp",     6,  WEATHER_CLEAR,   16,  900u },
        { "w02_noon_clear.bmp",     12, WEATHER_CLEAR,   24, 1200u },
        { "w03_dusk_windy.bmp",     18, WEATHER_WINDY,   19, 1500u },
        { "w04_night_firefly.bmp",  22, WEATHER_CLEAR,   14, 1800u },
        { "w05_noon_cloudy.bmp",    13, WEATHER_CLOUDY,  20, 2100u },
        { "w06_noon_fog.bmp",       9,  WEATHER_FOG,     15, 2400u },
        { "w07_dusk_thunder.bmp",   18, WEATHER_THUNDER, 18,  140u }, /* lightning peak! */
        { "w08_night_snow.bmp",     23, WEATHER_SNOW,    0,  2700u },
    };
    for (int i = 0; i < 8; ++i) {
        s_world.hour = k_cases[i].hour;
        s_world.minute = 15u;
        s_world.weather = k_cases[i].weather;
        s_world.temperature_c = k_cases[i].temp_c;
        s_anim.total_ms = k_cases[i].anim_ms;
        pump_and_dump(disp, dir, k_cases[i].file, 14);
    }
}

static void run_dump_actions(lv_display_t *disp, const char *dir)
{
    CreateDirectoryA(dir, NULL);
    tarantula_world_init(&s_world, 0x20261129u);
    s_world.hour = 12u;
    s_world.minute = 15u;
    s_world.weather = WEATHER_CLEAR;
    s_world.temperature_c = 22;
    s_world.slots[0].species = SPIDER_SPECIES_PINKTOE;
    tarantula_hatch_slot(&s_world, 0);
    s_world.slots[0].stage = STAGE_ADULT;
    s_world.slots[0].molt_count = 3;
    s_world.slots[0].revealed = 1;
    s_world.slots[0].silk = 40;
    s_world.active_slot = 0;
    s_ui.page = PAGE_HOME_IDLE;
    tarantula_anim_init(&s_anim, &s_world.slots[0]);

    static const struct {
        const char *file;
        uint8_t activity;
        uint32_t dur_ms;
        uint32_t target_ms;
    } k_acts[8] = {
        { "a01_idle.bmp",     ACT_IDLE,              0u,    600u  },
        { "a02_walk.bmp",     ACT_INTERACT_WALK,     3200u, 800u  },
        { "a03_groom.bmp",    ACT_INTERACT_GROOM,    2800u, 1100u },
        { "a04_silk.bmp",     ACT_INTERACT_SILK,     3200u, 1800u },
        { "a05_shy.bmp",      ACT_INTERACT_SHY,      2600u, 1100u },
        { "a06_mist.bmp",     ACT_MIST,              2200u, 1150u },
        { "a07_butt_rub.bmp", ACT_INTERACT_BUTT_RUB, 3600u, 1800u },
        { "a08_threat.bmp",   ACT_INTERACT_THREAT,   2800u, 1100u },
    };

    for (int i = 0; i < 8; ++i) {
        spider_slot_t *s = &s_world.slots[0];
        s->activity = k_acts[i].activity;
        s->activity_dur_ms = k_acts[i].dur_ms;
        s->activity_ms = (k_acts[i].target_ms > 200u) ? (k_acts[i].target_ms - 198u) : 0u;
        s_anim.last_activity = s->activity;
        s_anim.blend_dur_ms = 0u;
        s_anim.total_ms = 1200u + (uint32_t)i * 400u;
        pump_and_dump(disp, dir, k_acts[i].file, 6);
    }

    /* Also dump 8 bespoke Black Velvet Jumping Spider 3D action poses */
    tarantula_hatch_slot(&s_world, 3);
    s_world.active_slot = 3;
    s_ui.page = PAGE_HOME_IDLE;
    tarantula_anim_init(&s_anim, &s_world.slots[3]);
    static const struct {
        const char *file;
        uint8_t activity;
        uint32_t dur_ms;
        uint32_t target_ms;
        uint32_t total_ms;
    } k_jacts[8] = {
        { "j01_idle_tilt.bmp", ACT_IDLE,              0u,    0u,    1800u },
        { "j02_hop_air.bmp",   ACT_INTERACT_WALK,     3200u, 490u,  1200u },
        { "j03_wave.bmp",      ACT_INTERACT_GROOM,    2800u, 900u,  1200u },
        { "j04_wiggle.bmp",    ACT_INTERACT_SILK,     3200u, 520u,  1200u },
        { "j05_shy_ball.bmp",  ACT_INTERACT_SHY,      2600u, 1100u, 1200u },
        { "j06_pounce.bmp",    ACT_FEED_HUNT,         2600u, 2120u, 1200u },
        { "j07_eye_wipe.bmp",  ACT_INTERACT_THREAT,   2800u, 1000u, 1200u },
        { "j08_butt_rub.bmp",  ACT_INTERACT_BUTT_RUB, 3600u, 1800u, 1200u },
    };
    for (int i = 0; i < 8; ++i) {
        spider_slot_t *s = &s_world.slots[3];
        s->activity = k_jacts[i].activity;
        s->activity_dur_ms = k_jacts[i].dur_ms;
        s->activity_ms = (k_jacts[i].target_ms > 200u) ? (k_jacts[i].target_ms - 198u) : 0u;
        s->feeder = FEEDER_CRICKET;
        s_anim.last_activity = s->activity;
        s_anim.blend_dur_ms = 0u;
        s_anim.total_ms = k_jacts[i].total_ms;
        pump_and_dump(disp, dir, k_jacts[i].file, 6);
    }
}

static void run_smoke_test(void)
{
    sim_dispatch_key(KEY_IN_DOWN_CLICK);
    sim_dispatch_key(KEY_IN_OK_CLICK);
    sim_dispatch_key(KEY_IN_UP_CLICK);
    sim_preview_action(IDC_ACT_MOLT_FULL);
    sim_debug_action(IDC_DBG_UNLOCK_TR);
    sim_dispatch_key(KEY_IN_OK_LONG);
    sim_dispatch_key(KEY_IN_DOWN_CLICK);
    sim_dispatch_key(KEY_IN_DOWN_CLICK);

    for (int i = 0; i < 20; ++i) {
        tarantula_step_anim_ms(&s_world, 33u);
        tarantula_ui_tick_ms(&s_ui, &s_world, 33u);
        tarantula_anim_step(&s_anim, &s_world.slots[s_world.active_slot], 33u);
        lv_lock();
        tarantula_ui_render(&s_world, &s_ui, &s_anim, &s_net_status, 92);
        lv_unlock();
        lv_timer_handler();
        Sleep(10);
    }
}

int main(int argc, char **argv)
{
    const char *dump_dir = NULL;
    const char *weather_dir = NULL;
    const char *actions_dir = NULL;
    if (argc > 1 && strcmp(argv[1], "--smoke-test") == 0) {
        s_smoke_test = true;
    } else if (argc > 2 && strcmp(argv[1], "--dump-screens") == 0) {
        s_smoke_test = true;
        dump_dir = argv[2];
    } else if (argc > 2 && strcmp(argv[1], "--dump-weather") == 0) {
        s_smoke_test = true;
        weather_dir = argv[2];
    } else if (argc > 2 && strcmp(argv[1], "--dump-actions") == 0) {
        s_smoke_test = true;
        actions_dir = argv[2];
    }

    init_save_paths();
    if (!s_smoke_test && sim_storage_load()) {
        tarantula_reconcile_poweroff(&s_world, true, sim_now_unix());
    } else {
        tarantula_world_init(&s_world, (uint32_t)(GetTickCount() ^ 0x4D4F4C54u));
        sim_sync_time_from_host();
        if (!s_smoke_test) sim_storage_save();
    }

    tarantula_ui_state_init(&s_ui, &s_world);
    tarantula_anim_init(&s_anim, &s_world.slots[s_world.active_slot]);

    lv_init();
    lv_display_t *disp = lv_windows_create_display(
        L"毛足蛛 · 丝绒小窝 (240x320 · 2x)",
        SIM_LCD_W, SIM_LCD_H, SIM_ZOOM_PCT, true, true);
    if (!disp) return 1;

    lv_timer_handler();
    s_hwnd_lvgl = lv_windows_get_display_window_handle(disp);
    if (s_hwnd_lvgl) {
        ImmAssociateContext(s_hwnd_lvgl, NULL);
    }

    lv_lock();
    lv_display_add_event_cb(disp, flush_start_cb, LV_EVENT_FLUSH_START, NULL);
    tarantula_ui_create(&s_world, &s_ui, &s_anim);
    tarantula_ui_render(&s_world, &s_ui, &s_anim, &s_net_status, 92);
    lv_unlock();

    if (dump_dir) {
        run_dump_screens(disp, dump_dir);
        return 0;
    }
    if (weather_dir) {
        run_dump_weather(disp, weather_dir);
        return 0;
    }
    if (actions_dir) {
        run_dump_actions(disp, actions_dir);
        return 0;
    }
    if (s_smoke_test) {
        run_smoke_test();
        return 0;
    }

    create_control_panel();
    update_panel_info();

    DWORD last_ms = GetTickCount();
    uint32_t sec_accum_ms = 0;
    uint32_t panel_accum_ms = 0;
    uint32_t save_sec = 0;
    uint8_t last_anim_slot = s_world.active_slot;

    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (!IsWindow(s_hwnd_lvgl) || !IsWindow(s_hwnd_panel)) {
            break;
        }

        DWORD now_ms = GetTickCount();
        uint32_t dt_ms = (uint32_t)(now_ms - last_ms);
        if (dt_ms > 200u) dt_ms = 16u;
        last_ms = now_ms;

        poll_keyboard_and_mouse(now_ms);

        if (s_world.active_slot != last_anim_slot) {
            uint32_t keep_ms = s_anim.total_ms;
            tarantula_anim_init(&s_anim, &s_world.slots[s_world.active_slot]);
            s_anim.total_ms = keep_ms;
            last_anim_slot = s_world.active_slot;
        }

        uint8_t prev_act = s_world.slots[s_world.active_slot].activity;
        tarantula_step_anim_ms(&s_world, dt_ms);
        if (prev_act != s_world.slots[s_world.active_slot].activity) {
            if (s_world.slots[s_world.active_slot].activity == ACT_MOLT_REVEAL) {
                sim_play_sfx(SFX_MOLT);
            }
            if (s_world.slots[s_world.active_slot].activity == ACT_IDLE ||
                s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_AWAY) {
                s_dirty_save = true;
            }
        }

        tarantula_ui_tick_ms(&s_ui, &s_world, dt_ms);
        if (!s_ui.display_off) {
            tarantula_anim_step(&s_anim, &s_world.slots[s_world.active_slot], dt_ms);
        }

        sec_accum_ms += dt_ms;
        if (sec_accum_ms >= 1000u) {
            sec_accum_ms -= 1000u;
            uint8_t old_act = s_world.slots[s_world.active_slot].activity;
            tarantula_tick_1s(&s_world, sim_now_unix());
            if (old_act != ACT_TRAVEL_RETURN_WAIT &&
                s_world.slots[s_world.active_slot].activity == ACT_TRAVEL_RETURN_WAIT) {
                sim_play_sfx(SFX_RETURN);
                s_dirty_save = true;
            }
            save_sec++;
            if (s_dirty_save || save_sec >= 30u) {
                s_dirty_save = false;
                save_sec = 0;
                sim_storage_save();
            }
        }

        panel_accum_ms += dt_ms;
        if (panel_accum_ms >= 250u) {
            panel_accum_ms = 0;
            update_panel_info();
        }

        if (!s_ui.display_off) {
            lv_lock();
            tarantula_ui_render(&s_world, &s_ui, &s_anim, &s_net_status, 92);
            lv_unlock();
        }

        lv_timer_handler();
        Sleep(16);
    }

    return 0;
}
