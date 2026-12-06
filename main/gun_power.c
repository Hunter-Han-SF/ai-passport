// main/gun_power.c —— 空闲省电（见 gun_power.h）。
//
// deep sleep 的收尾顺序沿用基线 demo_low_power.c 已上板验证过的那一条：
//   停音频 -> 按键交回数字输入 -> 武装 GPIO0 唤醒 -> 电量计 -> ES8311 -> I2S -> I2C
//   -> 拿住 LVGL 锁停刷屏 -> LCD 休眠 -> esp_deep_sleep_start()
#include "gun_power.h"

#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "gun_audio.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "gun_power";

#define POWER_COMMAND_SLEEP 1u
#define POWER_STACK_BYTES  3072

static TaskHandle_t s_task;
static volatile bool s_sleeping;

static void log_step(const char *step, esp_err_t error) {
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "deep sleep 继续：%s 失败: %s", step, esp_err_to_name(error));
    }
}

// 终端流程：除了"按键被按住"这一种可以回退的情况，其余失败都只能重启，
// 因为 I2S / I2C 引脚一旦交出就无法在本次运行中恢复。
static void enter_deep_sleep(void) {
    // GPIO0 同时是唤醒脚。按键被按住时低电平唤醒条件在入睡瞬间就成立，设备会立刻
    // 醒回来 —— 先趁按键还能读电压的时候拒绝入睡。
    const int mv = bsp_button_read_mv();
    if (mv >= 0 && mv < BSP_BTN_MV_RELEASED_MIN) {
        ESP_LOGW(TAG, "按键被按住(%d mV)，拒绝入睡", mv);
        s_sleeping = false;
        return;
    }

    // s_sleeping 置位后主循环不再发起任何 BSP 调用；先让正在进行的电量读取
    // （一次 I2C 事务，几毫秒）收尾，再开始动外设。
    vTaskDelay(pdMS_TO_TICKS(30));

    // 必须先停掉所有 PCM 写入，才能挂起 codec。
    gun_audio_stop();

    int level = 0;
    esp_err_t err = bsp_button_prepare_deep_sleep(&level);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "按键交回失败，重启恢复外设: %s", esp_err_to_name(err));
        esp_restart();
    }
    if (level != 1) {
        // 上面已按电压挡过一次，这里再被按住就是读电压与交回之间的竞态。
        ESP_LOGW(TAG, "入睡前按键仍被按住，这次 deep sleep 可能立即返回");
    }
    // 任一键都把该脚拉低，故按低电平武装。第一个参数是位掩码，不是引脚号。
    log_step("GPIO wake arm",
             esp_deep_sleep_enable_gpio_wakeup(1ULL << BSP_BTN_GPIO, ESP_GPIO_WAKEUP_GPIO_LOW));

    // CW2017 与 ES8311 共用 I2C，必须先完成电量计的写入 / 回读。
    log_step("CW2017 suspend", bsp_battery_sleep());
    log_step("ES8311 suspend", bsp_audio_sleep());
    log_step("I2S pin release", bsp_audio_prepare_deep_sleep());
    log_step("shared I2C pin release", bsp_i2c_prepare_deep_sleep());

    // 加锁等当前刷屏完成，并阻止 LVGL 在 LCD 关闭后再刷屏。
    if (!bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "deep sleep 前无法停止 LVGL 刷屏，重启恢复外设");
        esp_restart();
    }
    log_step("ST7789 suspend", bsp_display_prepare_deep_sleep());

    ESP_LOGI(TAG, "空闲 %us，进入 deep sleep；按任意键唤醒", (unsigned)(GUN_SLEEP_MS / 1000u));
    esp_deep_sleep_start();
    // 从 deep-sleep 准备接口返回后总线已不可在本次运行中恢复。
    ESP_LOGE(TAG, "esp_deep_sleep_start 意外返回，重启恢复外设");
    esp_restart();
}

static void power_task(void *arg) {
    (void)arg;
    uint32_t command = 0;
    for (;;) {
        if (xTaskNotifyWait(0, UINT32_MAX, &command, portMAX_DELAY) != pdTRUE) continue;
        if (command == POWER_COMMAND_SLEEP) enter_deep_sleep();
    }
}

esp_err_t gun_power_start(void) {
    if (s_task) return ESP_OK;
    if (xTaskCreate(power_task, "gun_power", POWER_STACK_BYTES, NULL, 4, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "休眠任务创建失败，设备将保持常亮");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool gun_power_sleeping(void) {
    return s_sleeping;
}

void gun_power_request_sleep(void) {
    if (!s_task || s_sleeping) return;
    s_sleeping = true;
    xTaskNotify(s_task, POWER_COMMAND_SLEEP, eSetValueWithOverwrite);
}
