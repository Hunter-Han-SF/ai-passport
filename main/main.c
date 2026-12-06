// main/main.c —— Glock 17 解压枪械模拟器：启动、按键分发、主循环与空闲省电。
//
// 三键的动作都在"按下"沿触发，不等抬起：
//   上键   拉枪栓：套筒后拉再复进。膛空时从弹匣推一发上膛；已上膛时退出一发实弹。
//   下键   换弹匣：退匣、插入满弹匣；空仓挂机时自动释放套筒上膛。
//   确认键 单击击发；双击是三连发 —— 第一下照常击发 1 发，第二下按下后紧接补 2 发。
//          这样单击不必等双击判定窗口（本板按键上报本身就有 40ms 延迟）。
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "gun_audio.h"
#include "gun_model.h"
#include "gun_power.h"
#include "gun_sfx.h"
#include "gun_tap.h"
#include "gun_view.h"
#include "key_guard.h"

static const char *TAG = "gun";

#define INPUT_QUEUE_DEPTH     12
#define KEY_GUARD_MAX_US      (10LL * 1000 * 1000)
#define APP_TICK_MS           20      // 动画期间的循环周期，与 LVGL 刷新周期一致
#define APP_IDLE_TICK_MS      1000    // 静止时的循环周期：只需维护电量与休眠计时
#define APP_TASK_STACK_BYTES  5120
#define BATTERY_POLL_MS       5000
#define BATTERY_INIT_DELAY_MS 800     // 先出画面，再去碰电量计（首次可能要等几秒）
#define GUN_BACKLIGHT_PCT     100

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static gun_t s_gun;
static gun_tap_tracker_t s_tap;
static QueueHandle_t s_input_queue;
static TaskHandle_t s_app_task;
static volatile bool s_input_ready;
static key_guard_t s_key_guard;

static bool s_dimmed;              // 背光已调暗，下一下按键先恢复亮度
static bool s_sleep_requested;     // 本次空闲已经请求过休眠
static uint32_t s_idle_ms;
static uint32_t s_battery_timer_ms;
static int s_battery_pct = -1;     // -1 = 读数不可用
static bool s_battery_ready;
static bool s_view_dirty = true;   // 需要刷新界面

// ---- 渲染耗时统计（只打日志，不参与逻辑）----
// "流畅"要靠上板量出来：LVGL 每画完一帧留一个样本，主循环在每个动作结束后汇总到串口。
// 样本环由 LVGL 任务写、应用任务读，写指针最后更新，读到它时样本已经就绪。
#define RENDER_SAMPLES      96    // 最长的动作（换弹）约 40 帧
#define RENDER_SLOW_MS      20u   // 超过一个动画周期的帧记作掉帧
#define RENDER_SETTLE_MS    80u   // 动作结束后再等一会儿，把收尾那一帧也算进来

static uint16_t s_render_ms[RENDER_SAMPLES];
static volatile uint8_t s_render_head;
static uint32_t s_render_start_us;
static bool s_stats_open;          // 正在采集一个动作
static uint8_t s_stats_from;
static bool s_stats_pending;       // 动作已结束，等收尾帧画完再汇总
static uint32_t s_stats_close_ms;

static void on_display_event(lv_event_t *event) {
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_RENDER_START) {
        s_render_start_us = (uint32_t)esp_timer_get_time();
    } else if (code == LV_EVENT_RENDER_READY) {
        const uint32_t spent_ms = ((uint32_t)esp_timer_get_time() - s_render_start_us) / 1000u;
        s_render_ms[s_render_head] = (uint16_t)(spent_ms > 999u ? 999u : spent_ms);
        s_render_head = (uint8_t)((s_render_head + 1u) % RENDER_SAMPLES);
    }
}

static void stats_summarize(void) {
    unsigned frames = 0, total_ms = 0, worst_ms = 0, slow = 0;
    uint8_t index = s_stats_from;
    while (index != s_render_head && frames < RENDER_SAMPLES) {
        const uint16_t spent = s_render_ms[index];
        index = (uint8_t)((index + 1u) % RENDER_SAMPLES);
        frames++;
        total_ms += spent;
        if (spent > worst_ms) worst_ms = spent;
        if (spent > RENDER_SLOW_MS) slow++;
    }
    if (frames == 0) {
        ESP_LOGI(TAG, "本次动作没有触发重绘");
        return;
    }
    ESP_LOGI(TAG, "动作渲染 %u 帧：最慢 %u ms，平均 %u ms，超过 %u ms 的 %u 帧",
             frames, worst_ms, total_ms / frames, RENDER_SLOW_MS, slow);
}

// 动作进行期间持续采集；动作一结束就开始下一个动作的采集区间。
static void stats_track(bool acting, uint32_t now) {
    if (acting) {
        if (!s_stats_open) {
            s_stats_open = true;
            s_stats_pending = false;
            s_stats_from = s_render_head;
        }
        return;
    }
    if (s_stats_open) {
        s_stats_open = false;
        s_stats_pending = true;
        s_stats_close_ms = now + RENDER_SETTLE_MS;
    }
    if (s_stats_pending && (int32_t)(now - s_stats_close_ms) >= 0) {
        s_stats_pending = false;
        stats_summarize();
    }
}

static uint32_t now_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void note_input(void) {
    s_idle_ms = 0;
    s_sleep_requested = false;
    if (s_dimmed && !gun_power_sleeping()) {
        s_dimmed = false;
        bsp_display_backlight(GUN_BACKLIGHT_PCT);
    }
}

static void handle_input(const input_event_t *input) {
    if (input->event != BSP_BTN_PRESS) return;

    gun_key_t key;
    switch (input->btn) {
    case BSP_BTN_UP:   key = GUN_KEY_UP; break;
    case BSP_BTN_DOWN: key = GUN_KEY_DOWN; break;
    case BSP_BTN_OK:   key = GUN_KEY_OK; break;
    default: return;
    }
    // 手势识别和"哪个键做什么"都在 gun_handle_press() 里，与 PC 模拟器共用一份。
    (void)gun_handle_press(&s_gun, &s_tap, key, now_ms());
}

static void poll_battery(uint32_t dt_ms) {
    if (gun_power_sleeping()) return;
    s_battery_timer_ms += dt_ms;
    if (!s_battery_ready) {
        // 电量计是软依赖：芯片不应答时界面隐藏电量区，其余功能照常。
        if (s_battery_timer_ms < BATTERY_INIT_DELAY_MS) return;
        s_battery_timer_ms = 0;
        s_battery_ready = bsp_battery_init() == ESP_OK;
        if (!s_battery_ready) ESP_LOGW(TAG, "电量计不可用，界面不显示电量");
        return;
    }
    if (s_battery_timer_ms < BATTERY_POLL_MS) return;
    s_battery_timer_ms = 0;
    const int soc = bsp_battery_soc();
    if (soc != s_battery_pct) {
        s_battery_pct = soc;
        s_view_dirty = true;
    }
}

static void app_task(void *arg) {
    (void)arg;
    input_event_t input;
    uint32_t last_ms = now_ms();

    for (;;) {
        const bool animating = gun_animating(&s_gun) && !gun_power_sleeping();
        const TickType_t timeout = pdMS_TO_TICKS(animating ? APP_TICK_MS : APP_IDLE_TICK_MS);
        bool got_input = xQueueReceive(s_input_queue, &input, timeout) == pdTRUE;
        const uint32_t now = now_ms();
        const uint32_t real_dt = now - last_ms;
        last_ms = now;

        // 一次把队列里积压的按键都处理掉，连击时不会一帧只响应一下。
        bool had_input = false;
        while (got_input) {
            note_input();
            handle_input(&input);
            had_input = true;
            got_input = xQueueReceive(s_input_queue, &input, 0) == pdTRUE;
        }

        // 模型时间只在画面变化时流逝，规则（含"按键那一轮只推进 1ms"）在
        // gun_step_ms 里，有主机测试盯着：空闲等待不能算进动作的第一帧。
        const bool was_animating = gun_animating(&s_gun);
        s_view_dirty = s_view_dirty || had_input || was_animating;
        const uint16_t dt = gun_step_ms(&s_gun, had_input, real_dt);

        gun_advance(&s_gun, dt);
        for (gun_event_t event; (event = gun_next_event(&s_gun)) != GUN_EV_NONE;) {
            const gun_sfx_id_t sfx = gun_sfx_for_event(event);
            if (sfx != GUN_SFX_COUNT) gun_audio_play(sfx);
        }

        if (gun_animating(&s_gun)) s_idle_ms = 0;
        else s_idle_ms += real_dt;

        stats_track(s_gun.phase != GUN_PHASE_IDLE, now);

        if (!gun_power_sleeping()) {
            if (!s_dimmed && s_idle_ms >= GUN_DIM_MS) {
                s_dimmed = true;
                bsp_display_backlight(GUN_DIM_BACKLIGHT_PCT);
            }
            if (s_idle_ms >= GUN_SLEEP_MS && !s_sleep_requested) {
                s_sleep_requested = true;
                gun_power_request_sleep();
            }
            poll_battery(real_dt);
        }

        // 只有真的有变化才进 LVGL：静止时这里一次都不进来，LVGL 任务空转。
        if (s_view_dirty && !gun_power_sleeping() && bsp_lvgl_lock(250)) {
            gun_view_update(&s_gun, s_battery_pct);
            s_view_dirty = false;
            bsp_lvgl_unlock();
        }
    }
}

static esp_err_t input_dispatch_init(void) {
    s_input_queue = xQueueCreate(INPUT_QUEUE_DEPTH, sizeof(input_event_t));
    if (!s_input_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(app_task, "gun_app", APP_TASK_STACK_BYTES, NULL, 5, &s_app_task) != pdPASS) {
        vQueueDelete(s_input_queue);
        s_input_queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

// button callbacks run on the shared esp_timer task; enqueue only and return immediately.
static void on_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user) {
    (void)user;
    // 按键唤醒时那颗键在整个启动期间还按着：先挡住它的动作，直到松手（见 key_guard.h）。
    // 守卫要在就绪检查之前消费：一次抬起可能恰好在输入分发就绪之前到达，丢掉它守卫会一直拦下去。
    const bool was_armed = s_key_guard.armed;
    if (key_guard_consume(&s_key_guard, ev == BSP_BTN_RELEASE, esp_timer_get_time())) {
        if (was_armed && !s_key_guard.armed) {
            ESP_LOGI(TAG, "唤醒键已松手,按键恢复响应");
        }
        return;
    }
    if (!s_input_ready || !s_input_queue) return;
    const input_event_t input = { .btn = btn, .event = ev };
    (void)xQueueSend(s_input_queue, &input, 0);
}

void app_main(void) {
    ESP_LOGI(TAG, "Glock 17 解压枪械模拟器 启动");
    if (esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        key_guard_arm(&s_key_guard, esp_timer_get_time(), KEY_GUARD_MAX_US);
        ESP_LOGI(TAG, "按键唤醒:先屏蔽按键动作,直到那颗键松手");
    }

    bsp_i2c_init();
    bsp_i2c_scan();

    // 屏幕是这个应用的全部，失败就没有可降级的界面。
    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "显示/LVGL 初始化失败。检查 SPI 接线(MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    bsp_display_backlight(GUN_BACKLIGHT_PCT);

    gun_init(&s_gun, esp_random());
    if (gun_audio_start() != ESP_OK) ESP_LOGW(TAG, "音频不可用，静音运行");
    if (gun_power_start() != ESP_OK) ESP_LOGW(TAG, "自动休眠不可用");

    if (bsp_lvgl_lock(1000)) {
        lv_display_add_event_cb(lv_display_get_default(), on_display_event,
                                LV_EVENT_RENDER_START | LV_EVENT_RENDER_READY, NULL);
        gun_view_create();
        gun_view_update(&s_gun, s_battery_pct);
        bsp_lvgl_unlock();
    } else {
        ESP_LOGE(TAG, "LVGL 加锁失败，无法创建界面");
        return;
    }
    s_view_dirty = false;

    const esp_err_t input_err = input_dispatch_init();
    const esp_err_t button_err = input_err == ESP_OK ? bsp_button_init(on_key, NULL) : ESP_ERR_INVALID_STATE;
    if (input_err != ESP_OK || button_err != ESP_OK) {
        ESP_LOGE(TAG, "按键初始化失败(input=%s button=%s)",
                 esp_err_to_name(input_err), esp_err_to_name(button_err));
    } else if (s_key_guard.armed) {
        // 唤醒键在按键驱动启动前就已松手时组件不会产生 release 事件，按真实电压同步一次。
        key_guard_sync_released(&s_key_guard, bsp_button_read_mv() >= BSP_BTN_MV_RELEASED_MIN);
        if (!s_key_guard.armed) ESP_LOGI(TAG, "唤醒键在按键驱动启动前已松手,提前撤防");
    }
    s_input_ready = input_err == ESP_OK && button_err == ESP_OK;

    ESP_LOGI(TAG, "就绪:Button=%d heap=%lu largest=%lu", s_input_ready,
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}
