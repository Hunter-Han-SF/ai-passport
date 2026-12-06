// main/gun_tap.h —— 三键的单击 / 双击识别（纯逻辑，便于 host 测试）。
//
// 为什么不用 button 组件的 CLICK / DOUBLE 事件：本板三键共用一路 ADC，BSP 的按键锁
// 让按下晚约 40ms、抬起晚约 120ms 上报，组件量到的按压时长比实际多约 80ms。组件判定
// 双击要求第二下按住不足 180ms —— 也就是实际必须 < 100ms，稍慢一点就连单击事件都不会发。
// 这里只看"按下"边沿（不受按住时长影响），并用"按下到按下"的间隔做窗口。
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 两次按下间隔不超过这个值算双击。按键锁要求两次按压之间至少隔约 130ms，所以有意的
// 双击落在 200~300ms；窗口再宽就会把正常节奏的单击误判成双击。
#define GUN_DOUBLE_TAP_MS 300u

typedef enum {
    GUN_TAP_SINGLE = 0,   // 第一下：按单击处理，同时打开双击窗口
    GUN_TAP_DOUBLE,       // 窗口内同一键再次按下
} gun_tap_kind_t;

// 三个物理键。固件把 bsp_btn_t 映射过来，PC 模拟器映射键盘；键到动作的规则在
// gun_handle_press()（gun_model.c），两边共用一份。
typedef enum {
    GUN_KEY_UP = 0,       // 拉枪栓
    GUN_KEY_DOWN,         // 换弹匣
    GUN_KEY_OK,           // 击发
} gun_key_t;

typedef struct {
    bool armed;           // 有待决的双击窗口
    uint8_t key;          // 窗口属于哪个键
    uint32_t pressed_ms;  // 上一次按下的时刻
} gun_tap_tracker_t;

// 每次按键"按下"调用一次。别的键按下会关掉未决窗口，所以"上键紧接着 OK"不算双击。
static inline gun_tap_kind_t gun_tap_press(gun_tap_tracker_t *tracker, uint8_t key, uint32_t now_ms) {
    const bool double_tap = tracker->armed && tracker->key == key &&
                            (uint32_t)(now_ms - tracker->pressed_ms) <= GUN_DOUBLE_TAP_MS;
    tracker->armed = !double_tap;
    tracker->key = key;
    tracker->pressed_ms = now_ms;
    return double_tap ? GUN_TAP_DOUBLE : GUN_TAP_SINGLE;
}
