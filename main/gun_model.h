// main/gun_model.h —— 手枪仿真：弹药、套筒、弹匣的状态机，以及驱动画面的表现量。
//
// 纯逻辑，不依赖 ESP-IDF / LVGL：时间由调用方以 dt_ms 推进，坐标是 240x320 面板上的
// 像素（"枪空间"：原点在闭锁态整枪包围盒左上角，见 gun_assets.h）。这样击发规则、
// 动画时序和排版计算都能在 host 上逐条断言（tests/test_gun_core.c）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "gun_assets.h"
#include "gun_tap.h"

// Glock 17 弹匣容量。
#define GUN_MAG_CAPACITY 17

// 枪空间下的常量。
#define GUN_FLOOR_GAP_PX     6      // "台面"在整枪包围盒下缘以下多少像素，弹壳在这里弹跳
#define GUN_FLASH_MS        54      // 枪口焰总时长（3 帧 x 18ms）
#define GUN_FLASH_FRAME_MS  18
#define GUN_STATUS_MS      420      // "击发 / 三连发 / 空膛" 这类瞬时状态停留时间
#define GUN_CASING_LIFE_MS 1600

#define GUN_MAX_CASINGS     8
#define GUN_EVENT_QUEUE     8
#define GUN_MAX_PENDING      6     // 最多排队的击发请求数
#define GUN_MAX_STEP_MS     50     // gun_advance() 单次推进的上限

// 平台层每帧取走的事件：音效交给音频任务，抛壳/实弹在这里生成粒子。
typedef enum {
    GUN_EV_NONE = 0,
    GUN_EV_SFX_SHOT,
    GUN_EV_SFX_RACK_BACK,
    GUN_EV_SFX_RACK_FWD,
    GUN_EV_SFX_DRY_FIRE,
    GUN_EV_SFX_LOCKBACK,
    GUN_EV_SFX_MAG_RELEASE,
    GUN_EV_SFX_MAG_DROP,
    GUN_EV_SFX_MAG_IN,
    GUN_EV_SFX_CHAMBER,
} gun_event_t;

typedef enum {
    GUN_PHASE_IDLE = 0,
    GUN_PHASE_FIRE,      // 击发后的套筒往复
    GUN_PHASE_DRY,       // 空膛击发后的扳机复位间隔
    GUN_PHASE_RACK,      // 拉套筒：后拉 -> 短停 -> 复进
    GUN_PHASE_RELOAD,    // 换弹：退匣 -> 自由下落 -> 插匣 -> （挂机时）释放套筒
} gun_phase_t;

// 动作进行期间收到的请求：拉栓和换弹排队到当前动作结束，后到的覆盖先到的。
typedef enum {
    GUN_QUEUE_NONE = 0,
    GUN_QUEUE_RACK,
    GUN_QUEUE_RELOAD,
} gun_queued_t;

// 状态栏文案，由 gun_view 映射成面板上的字符串。
typedef enum {
    GUN_STATUS_READY = 0,     // 已上膛
    GUN_STATUS_UNCHAMBERED,   // 有弹但未上膛
    GUN_STATUS_FIRING,        // 击发
    GUN_STATUS_BURST,         // 三连发
    GUN_STATUS_DRY,           // 空膛击发
    GUN_STATUS_EMPTY,         // 弹匣已空、套筒未挂机
    GUN_STATUS_LOCKED,        // 空仓挂机
    GUN_STATUS_RACKING,       // 拉枪栓
    GUN_STATUS_RELOADING,     // 换弹
    GUN_STATUS_COUNT,
} gun_status_t;

// 一枚在空中的弹壳或实弹。位置和速度都是 Q8 定点，角度为度。
typedef struct {
    bool live;
    bool unfired;        // 拉套筒退出的实弹（不是弹壳）
    int32_t x, y;        // 枪空间，Q8 像素
    int32_t vx, vy;      // Q8 像素/秒
    int16_t spin;        // 度/秒
    int16_t angle;       // 0..359
    uint16_t life_ms;
} gun_casing_t;

typedef struct {
    // 弹药
    uint8_t mag;             // 弹匣内余弹
    bool chamber;            // 膛内有弹
    bool locked;             // 空仓挂机：套筒停在后方卡槽
    // 当前动作
    gun_phase_t phase;
    uint8_t step;            // 动作内的子阶段
    uint16_t phase_ms;       // 当前动作已进行的时间
    gun_queued_t queued;
    uint8_t pending;         // 已请求、尚未击发的发数
    bool burst;              // 本次连发由双击触发
    bool chamber_next;       // 击发后复进时能否从弹匣推下一发
    bool rack_home;          // 松手套筒后能否复进到位
    bool release_slide;      // 换弹到位后是否需要释放挂机的套筒
    uint16_t rack_from;      // 开始拉栓时的套筒位置
    // 表现量（Q8 行程：0 = 闭锁 / 到位，256 = 拉到底 / 刚脱离握把）
    uint16_t slide;
    uint16_t mag_out;        // >256 表示弹匣脱离握把后继续下落
    uint16_t recoil;         // 后坐冲量，随时间衰减
    uint16_t flash_ms;       // 枪口焰剩余时间，0 = 无
    uint16_t status_ms;      // 瞬时状态剩余时间
    bool status_dry;         // 瞬时状态是空膛击发
    uint32_t shots;          // 累计击发
    // 粒子与随机源（xorshift32，保证 host 测试可复现）
    uint32_t rng;
    uint8_t casing_next;
    gun_casing_t casing[GUN_MAX_CASINGS];
    // 事件队列
    uint8_t ev_head;
    uint8_t ev_count;
    gun_event_t ev[GUN_EVENT_QUEUE];
} gun_t;

// 一帧画面里各精灵在枪空间中的落点，由 gun_view 原样套到 LVGL 对象上。
typedef struct {
    int16_t x, y;
    uint8_t frame;
    bool visible;
} gun_part_pos_t;

typedef struct {
    int16_t rig_dx, rig_dy;              // 后坐位移，叠加到四个零件上
    gun_part_pos_t slide;
    gun_part_pos_t mag;
    gun_part_pos_t flash;
    gun_part_pos_t casing[GUN_MAX_CASINGS];
    bool casing_unfired[GUN_MAX_CASINGS];
} gun_frame_t;

void gun_init(gun_t *gun, uint32_t seed);

// 击发请求：count = 1 是单击；双击时第二下请求 2。拉栓 / 换弹进行中忽略。
void gun_request_shots(gun_t *gun, uint8_t count, bool burst);
// 拉套筒；换弹进行中忽略，击发循环中排队到循环结束。返回是否被接受。
bool gun_request_rack(gun_t *gun);
// 换弹匣（退匣并插入满弹匣，挂机时自动释放套筒）；换弹进行中忽略。
bool gun_request_reload(gun_t *gun);

// 一个键"按下"时调用：先做单击 / 双击识别，再把动作请求交给模型。
//   上键 拉枪栓，下键 换弹匣，确认键 击发（双击 = 再补 2 发，凑成三连发）。
// 固件主循环与 PC 模拟器共用这一份规则。返回 true 表示这次按下被当成了一个动作请求
// （模型仍可能因为正在换弹而忽略它）。只在按下沿调用，抬起沿不经过这里。
bool gun_handle_press(gun_t *gun, gun_tap_tracker_t *tap, gun_key_t key, uint32_t now_ms);

// 推进 dt_ms（单次不要超过 GUN_MAX_STEP_MS），更新状态、表现量和粒子。
void gun_advance(gun_t *gun, uint16_t dt_ms);

// 平台层这一轮循环该给模型推进多少毫秒：画面在变就按真实流逝时间（封顶
// GUN_MAX_STEP_MS）；静止时为 0，但刚收到按键的那一轮推进 1ms，让动作起步。
// 空闲等待的时间绝不计入动作的第一帧 —— 否则单击击发一上来就走到 50ms，
// 后坐被跳过、54ms 的枪口焰一帧都不剩。had_input 表示这一轮处理过按键。
uint16_t gun_step_ms(const gun_t *gun, bool had_input, uint32_t elapsed_ms);

// 取出下一个事件；没有则返回 GUN_EV_NONE。
gun_event_t gun_next_event(gun_t *gun);

// 画面是否仍在变化（平台层据此决定要不要重绘，以及能否进入休眠）。
bool gun_animating(const gun_t *gun);

gun_status_t gun_status(const gun_t *gun);

// 由当前状态算出一帧的精灵落点。函数是纯函数，可反复调用。
void gun_view_frame(const gun_t *gun, gun_frame_t *frame);
