// 枪械模拟器核心逻辑的 host 测试：击发规则、动作时序、排版计算、手势识别与混音器。
// 不依赖 SDK；规则与参考实现的 tools/test_sim.js 对齐，并补上三键手势与排队的断言。
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "gun_audio_mix.h"
#include "gun_layout.h"
#include "gun_model.h"
#include "gun_sfx.h"
#include "gun_tap.h"

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define EVENT_KINDS (GUN_EV_SFX_CHAMBER + 1)

typedef struct {
    uint32_t count[EVENT_KINDS];
    uint16_t slide_min;
    uint16_t slide_max;
    gun_status_t seen[GUN_STATUS_COUNT];
} trace_t;

static void trace_reset(trace_t *trace) {
    memset(trace, 0, sizeof(*trace));
    trace->slide_min = 256;
}

static void drain(gun_t *gun, trace_t *trace) {
    for (gun_event_t event; (event = gun_next_event(gun)) != GUN_EV_NONE;) {
        assert(event < EVENT_KINDS);
        trace->count[event]++;
    }
    trace->seen[gun_status(gun)] = 1;
}

static void run_step(gun_t *gun, trace_t *trace, uint16_t step_ms) {
    gun_advance(gun, step_ms);
    drain(gun, trace);
    if (gun->slide < trace->slide_min) trace->slide_min = gun->slide;
    if (gun->slide > trace->slide_max) trace->slide_max = gun->slide;
}

static void run(gun_t *gun, trace_t *trace, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 10) run_step(gun, trace, 10);
}

// 排队的击发请求要等到下一次推进才会起动手枪，所以至少先走一步。
static void run_until_idle(gun_t *gun, trace_t *trace) {
    uint32_t guard = 0;
    do {
        run_step(gun, trace, 10);
        guard += 10;
    } while (gun->phase != GUN_PHASE_IDLE && guard < 5000);
    assert(gun->phase == GUN_PHASE_IDLE);
}

static size_t live_particles(const gun_t *gun) {
    size_t count = 0;
    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) count += gun->casing[i].live;
    return count;
}

static size_t live_rounds(const gun_t *gun) {
    size_t count = 0;
    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) count += gun->casing[i].live && gun->casing[i].unfired;
    return count;
}

// 让枪进入"已上膛、弹匣 16 发"的常见起点。
static void chambered(gun_t *gun) {
    trace_t trace;
    trace_reset(&trace);
    assert(gun_request_rack(gun));
    run_until_idle(gun, &trace);
    assert(gun->chamber && gun->mag == GUN_MAG_CAPACITY - 1);
}

static void test_rules(void) {
    gun_t gun;
    trace_t trace;

    puts("[1] 开局弹匣满、膛空：单击只能是空击发");
    gun_init(&gun, 12345);
    assert(gun.mag == GUN_MAG_CAPACITY && !gun.chamber && !gun.locked);
    assert(!gun_animating(&gun));
    assert(gun_status(&gun) == GUN_STATUS_UNCHAMBERED);
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 500);
    assert(trace.count[GUN_EV_SFX_DRY_FIRE] == 1);
    assert(trace.count[GUN_EV_SFX_SHOT] == 0);
    assert(gun.mag == 17 && !gun.chamber && gun.shots == 0);
    assert(live_particles(&gun) == 0);
    assert(trace.seen[GUN_STATUS_DRY]);
    assert(gun_status(&gun) == GUN_STATUS_UNCHAMBERED);

    puts("[2] 拉套筒上膛：复进从弹匣推一发，膛空时不该抛壳");
    trace_reset(&trace);
    assert(gun_request_rack(&gun));
    assert(gun_status(&gun) == GUN_STATUS_RACKING);
    run_until_idle(&gun, &trace);
    assert(gun.chamber && gun.mag == 16 && gun.shots == 0);
    assert(gun.slide == 0 && !gun.locked);
    assert(trace.count[GUN_EV_SFX_RACK_BACK] == 1 && trace.count[GUN_EV_SFX_RACK_FWD] == 1);
    assert(trace.slide_max == 256);
    assert(live_particles(&gun) == 0);
    assert(gun_status(&gun) == GUN_STATUS_READY);

    puts("[3] 击发：枪声 + 抛壳 + 自动循环上膛");
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run_step(&gun, &trace, 10);
    assert(trace.count[GUN_EV_SFX_SHOT] == 1);
    assert(gun.flash_ms > 0 && gun.recoil > 0 && gun_animating(&gun));
    assert(live_particles(&gun) == 1 && live_rounds(&gun) == 0);
    run_until_idle(&gun, &trace);
    assert(gun.mag == 15 && gun.chamber && gun.shots == 1);
    assert(trace.seen[GUN_STATUS_FIRING]);
    run(&gun, &trace, 500);
    assert(gun_status(&gun) == GUN_STATUS_READY);

    puts("[4] 打空：最后一发后套筒必须挂在后方");
    for (int i = 0; i < 15; i++) {
        gun_request_shots(&gun, 1, false);
        run_until_idle(&gun, &trace);
    }
    assert(gun.mag == 0 && gun.chamber && gun.shots == 16);
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run_until_idle(&gun, &trace);
    assert(gun.mag == 0 && !gun.chamber && gun.locked);
    assert(gun.shots == 17);
    assert(trace.count[GUN_EV_SFX_SHOT] == 1 && trace.count[GUN_EV_SFX_LOCKBACK] == 1);
    assert(gun.slide == 236);
    assert(gun_status(&gun) == GUN_STATUS_LOCKED);
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 500);
    assert(trace.count[GUN_EV_SFX_SHOT] == 0 && trace.count[GUN_EV_SFX_DRY_FIRE] == 1);
    assert(!gun.chamber && gun.shots == 17);

    puts("[5] 空仓时拉套筒：不能假装上膛，松手仍被挂机杆接住");
    trace_reset(&trace);
    assert(gun_request_rack(&gun));
    run_until_idle(&gun, &trace);
    assert(gun.locked && !gun.chamber && gun.slide == 236);
    assert(trace.count[GUN_EV_SFX_RACK_BACK] == 1);
    assert(trace.count[GUN_EV_SFX_RACK_FWD] == 0);
    assert(trace.count[GUN_EV_SFX_LOCKBACK] == 1);

    puts("[6] 换弹：退匣期间枪里没弹，插匣后自动释放套筒上膛");
    trace_reset(&trace);
    assert(gun_request_reload(&gun));
    run(&gun, &trace, 300);
    assert(gun.phase == GUN_PHASE_RELOAD && gun.mag == 0);
    assert(gun_status(&gun) == GUN_STATUS_RELOADING);
    gun_request_shots(&gun, 3, true);
    assert(gun_request_rack(&gun) == false);
    assert(gun.pending == 0 && gun.queued == GUN_QUEUE_NONE);
    assert(gun_request_reload(&gun) == false);
    run_until_idle(&gun, &trace);
    assert(gun.mag == 16 && gun.chamber && !gun.locked && gun.slide == 0);
    assert(trace.count[GUN_EV_SFX_MAG_RELEASE] == 1 && trace.count[GUN_EV_SFX_MAG_DROP] == 1);
    assert(trace.count[GUN_EV_SFX_MAG_IN] == 1 && trace.count[GUN_EV_SFX_CHAMBER] == 1);
    assert(trace.count[GUN_EV_SFX_SHOT] == 0 && gun.shots == 17);
    assert(gun_status(&gun) == GUN_STATUS_READY);

    puts("[7] 双击三连发：第一下 1 发，第二下补 2 发，合计恰好 3 发");
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 220);
    gun_request_shots(&gun, 2, true);
    run(&gun, &trace, 260);
    assert(trace.seen[GUN_STATUS_BURST]);
    run_until_idle(&gun, &trace);
    run(&gun, &trace, 600);
    assert(gun.shots == 20 && gun.mag == 13 && gun.pending == 0);
    assert(trace.count[GUN_EV_SFX_SHOT] == 3 && trace.count[GUN_EV_SFX_DRY_FIRE] == 0);

    puts("[8] 弹不够时连发在挂机处中断：不能接着打出一串空击发");
    while (gun.mag > 1 || !gun.chamber) {
        gun_request_shots(&gun, 1, false);
        run_until_idle(&gun, &trace);
    }
    assert(gun.mag == 1 && gun.chamber);
    const uint32_t before = gun.shots;
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    gun_request_shots(&gun, 2, true);
    run(&gun, &trace, 1500);
    assert(gun.shots == before + 2 && gun.locked && gun.pending == 0);
    assert(trace.count[GUN_EV_SFX_SHOT] == 2 && trace.count[GUN_EV_SFX_DRY_FIRE] == 0);
    assert(trace.count[GUN_EV_SFX_LOCKBACK] == 1);

    puts("[9] 已上膛时再拉套筒：退出一发实弹，再推下一发上膛");
    gun_init(&gun, 777);
    chambered(&gun);
    trace_reset(&trace);
    assert(gun_request_rack(&gun));
    run(&gun, &trace, 130);
    assert(!gun.chamber && live_rounds(&gun) == 1);
    run_until_idle(&gun, &trace);
    assert(gun.chamber && gun.mag == 15 && gun.shots == 0);
    assert(trace.count[GUN_EV_SFX_RACK_FWD] == 1);

    puts("[10] 击发循环中的拉栓 / 换弹请求排队到循环结束，不丢也不抢位");
    gun_init(&gun, 99);
    chambered(&gun);
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 20);
    assert(gun.phase == GUN_PHASE_FIRE);
    assert(gun_request_rack(&gun));
    assert(gun.queued == GUN_QUEUE_RACK);
    run_until_idle(&gun, &trace);
    assert(gun.mag == 14 && gun.chamber && gun.shots == 1);
    assert(trace.count[GUN_EV_SFX_RACK_BACK] == 1);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 20);
    assert(gun_request_reload(&gun));
    run_until_idle(&gun, &trace);
    // 新弹匣是满的，膛里那一发原样保留。
    assert(gun.mag == GUN_MAG_CAPACITY && gun.chamber && gun.shots == 2 && !gun.locked);
    assert(trace.count[GUN_EV_SFX_MAG_IN] == 1 && trace.count[GUN_EV_SFX_CHAMBER] == 0);

    puts("[11] 拉栓中途的换弹请求排在拉栓之后；膛里已有的弹不因换弹丢失");
    gun_init(&gun, 4242);
    assert(gun_request_rack(&gun));
    run(&gun, &trace, 50);
    assert(gun_request_reload(&gun) && gun.queued == GUN_QUEUE_RELOAD);
    run(&gun, &trace, 300);
    assert(gun.phase == GUN_PHASE_RELOAD);
    run_until_idle(&gun, &trace);
    // 拉栓已推一发上膛；随后换上的满弹匣不再释放套筒，膛内那一发保留。
    assert(gun.mag == GUN_MAG_CAPACITY && gun.chamber && !gun.locked && gun.slide == 0);
    assert(gun_status(&gun) == GUN_STATUS_READY);
    assert(trace.count[GUN_EV_SFX_CHAMBER] == 0);
}

// 同一串操作用不同步长推进，终点和事件必须一致：手感不能取决于调度抖动。
static void test_step_independence(void) {
    static const uint16_t steps[] = {5, 10, 17, 33, 50};
    uint32_t reference_counts[EVENT_KINDS];

    for (size_t s = 0; s < COUNT_OF(steps); s++) {
        gun_t gun;
        trace_t trace;
        const uint16_t step = steps[s];
        trace_reset(&trace);
        gun_init(&gun, 2026);
        assert(gun_request_rack(&gun));
        for (uint32_t elapsed = 0; elapsed < 400; elapsed += step) run_step(&gun, &trace, step);
        gun_request_shots(&gun, 1, false);
        for (uint32_t elapsed = 0; elapsed < 200; elapsed += step) run_step(&gun, &trace, step);
        gun_request_shots(&gun, 2, true);
        for (uint32_t elapsed = 0; elapsed < 600; elapsed += step) run_step(&gun, &trace, step);
        assert(gun_request_reload(&gun));
        for (uint32_t elapsed = 0; elapsed < 1100; elapsed += step) run_step(&gun, &trace, step);
        assert(gun.shots == 3 && gun.mag == GUN_MAG_CAPACITY && gun.chamber && !gun.locked && gun.slide == 0);
        if (s == 0) {
            memcpy(reference_counts, trace.count, sizeof(trace.count));
        } else {
            assert(memcmp(reference_counts, trace.count, sizeof(trace.count)) == 0);
        }
    }
}

// 事件时刻：枪声在第 0 帧，挂机声在后坐到底的 45ms，复进上膛在 105ms。
static void test_timing(void) {
    gun_t gun;
    trace_t trace;
    trace_reset(&trace);
    gun_init(&gun, 5);
    chambered(&gun);
    while (gun.mag > 0) {
        gun_request_shots(&gun, 1, false);
        run_until_idle(&gun, &trace);
    }
    assert(gun.mag == 0 && gun.chamber && !gun.locked);
    trace_reset(&trace);
    gun_request_shots(&gun, 1, false);
    // 1ms：枪声已经响起，套筒开始后坐，膛已空。
    run_step(&gun, &trace, 1);
    assert(trace.count[GUN_EV_SFX_SHOT] == 1 && trace.count[GUN_EV_SFX_LOCKBACK] == 0);
    assert(gun.slide > 0 && !gun.chamber);
    run(&gun, &trace, 40);
    assert(trace.count[GUN_EV_SFX_LOCKBACK] == 0);   // 41ms：还没到后坐极限
    run(&gun, &trace, 10);
    assert(trace.count[GUN_EV_SFX_LOCKBACK] == 1 && gun.locked);   // 51ms：挂机
    assert(gun.slide >= 236);
    run_until_idle(&gun, &trace);
    assert(gun.slide == 236);

    // 上膛发生在复进终点，不是击发瞬间。
    gun_init(&gun, 6);
    chambered(&gun);
    gun_request_shots(&gun, 1, false);
    run(&gun, &trace, 100);
    assert(gun.mag == 16 && !gun.chamber);
    run_until_idle(&gun, &trace);
    assert(gun.mag == 15 && gun.chamber);
}

static void test_view_frame(void) {
    gun_t gun;
    gun_frame_t frame;
    trace_t trace;

    puts("[12] 排版计算：帧序号不越界，后坐 / 枪口焰 / 弹匣落点符合几何");
    gun_init(&gun, 31337);
    memset(&frame, 0, sizeof(frame));
    gun_view_frame(&gun, &frame);
    assert(frame.slide.frame == 0 && frame.slide.x == gun_geom.slide_x[0] && frame.slide.y == gun_geom.slide_y[0]);
    assert(frame.mag.visible && frame.mag.frame == 0 && frame.rig_dx == 0 && frame.rig_dy == 0);
    assert(!frame.flash.visible);
    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) assert(!frame.casing[i].visible);

    int seen_flash[3] = {0, 0, 0};
    int went_up = 0;
    int16_t min_rig_dx = 0;
    int16_t min_slide_x = 0;
    const int16_t floor_center = (int16_t)(gun_geom.h + GUN_FLOOR_GAP_PX - GUN_CASING_SPRITE_SIDE / 2);
    trace_reset(&trace);
    chambered(&gun);
    gun_request_shots(&gun, 1, false);
    for (uint32_t t = 0; t < 600; t += 5) {
        gun_advance(&gun, 5);
        drain(&gun, &trace);
        gun_view_frame(&gun, &frame);
        assert(frame.slide.frame < GUN_SLIDE_FRAMES - 1);
        assert(frame.slide.x <= gun_geom.slide_x[0] && frame.slide.x >= gun_geom.slide_x[GUN_SLIDE_FRAMES - 1]);
        if (frame.slide.x < min_slide_x) min_slide_x = frame.slide.x;
        if (frame.flash.visible) {
            assert(frame.flash.frame < 3);
            assert(frame.flash.x == gun_geom.muzzle_x - gun_geom.flash_pivot_x);
            assert(frame.flash.y + (int16_t)gun_geom.flash_h[frame.flash.frame] / 2 == gun_geom.muzzle_y);
            seen_flash[frame.flash.frame]++;
        }
        if (frame.rig_dx < min_rig_dx) min_rig_dx = frame.rig_dx;
        assert(frame.rig_dx >= -5 && frame.rig_dx <= 0 && frame.rig_dy >= -4 && frame.rig_dy <= 0);
        // 弹壳从抛壳窗出发先向上升，且永远不会穿过台面。
        for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
            if (!frame.casing[i].visible) continue;
            assert(frame.casing[i].frame < 4);
            assert(frame.casing[i].y <= floor_center + 1);
            if (frame.casing[i].y < gun_geom.eject_y) went_up = 1;
        }
    }
    assert(seen_flash[0] && seen_flash[1] && seen_flash[2]);
    assert(min_rig_dx <= -4);   // 第一帧就是最大位移，之后逐像素回落
    // 套筒走满后坐行程：最靠后的落点至少比闭锁位靠后 15px。
    assert(min_slide_x <= gun_geom.slide_x[0] - 15);
    assert(went_up && live_particles(&gun) == 1);

    // 弹壳寿命到了就消失，画面回到静止。
    for (uint32_t t = 0; t < 2000; t += 10) {
        gun_advance(&gun, 10);
        drain(&gun, &trace);
        gun_view_frame(&gun, &frame);
        for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
            if (frame.casing[i].visible) assert(frame.casing[i].y <= floor_center + 1);
        }
    }
    assert(!gun_animating(&gun) && live_particles(&gun) == 0);

    // 换弹：弹匣沿握把方向下落，出画后隐藏，再插回原位。
    gun_request_reload(&gun);
    int seen_hidden = 0;
    int16_t lowest = 0;
    for (uint32_t t = 0; t < 1200; t += 10) {
        gun_advance(&gun, 10);
        drain(&gun, &trace);
        gun_view_frame(&gun, &frame);
        if (frame.mag.visible) {
            assert(frame.mag.frame < GUN_MAG_FRAMES);
            if (frame.mag.y > lowest) lowest = frame.mag.y;
        } else {
            seen_hidden = 1;
        }
    }
    assert(seen_hidden);
    assert(lowest > gun_geom.mag_y[GUN_MAG_FRAMES - 1]);
    gun_view_frame(&gun, &frame);
    assert(frame.mag.visible && frame.mag.frame == 0 && frame.mag.x == gun_geom.mag_x[0]);
}

static void test_tap(void) {
    gun_tap_tracker_t tracker = {0};

    puts("[13] 手势：按下即单击，窗口内同键再按是双击，别的键打断窗口");
    assert(gun_tap_press(&tracker, 2, 1000) == GUN_TAP_SINGLE);
    assert(gun_tap_press(&tracker, 2, 1290) == GUN_TAP_DOUBLE);
    assert(!tracker.armed);
    assert(gun_tap_press(&tracker, 2, 1310) == GUN_TAP_SINGLE);   // 双击后紧接的第三下是新单击
    assert(gun_tap_press(&tracker, 2, 1600) == GUN_TAP_DOUBLE);   // 恰好 290ms 仍算双击
    assert(gun_tap_press(&tracker, 2, 1901) == GUN_TAP_SINGLE);   // 双击后的窗口重新计时
    assert(gun_tap_press(&tracker, 2, 2201) == GUN_TAP_DOUBLE);
    assert(gun_tap_press(&tracker, 2, 2502) == GUN_TAP_SINGLE);   // 301ms 超出窗口
    assert(gun_tap_press(&tracker, 2, 2802) == GUN_TAP_DOUBLE);
    assert(gun_tap_press(&tracker, 0, 2900) == GUN_TAP_SINGLE);   // 换键：新窗口
    assert(gun_tap_press(&tracker, 2, 2990) == GUN_TAP_SINGLE);   // 上键打断了 OK 的窗口
    assert(gun_tap_press(&tracker, 2, 3200) == GUN_TAP_DOUBLE);
    // 32 位毫秒计数回绕不影响比较。
    assert(gun_tap_press(&tracker, 2, 0xFFFFFFF0u) == GUN_TAP_SINGLE);
    assert(gun_tap_press(&tracker, 2, 0xFFFFFFF0u + 200u) == GUN_TAP_DOUBLE);
}

static void test_mixer(void) {
    gun_mixer_t mixer;
    int16_t out[64];
    int16_t ramp[40];
    int16_t flat[64];

    for (int i = 0; i < 40; i++) ramp[i] = (int16_t)(i * 100);
    for (int i = 0; i < 64; i++) flat[i] = 30000;

    puts("[14] 混音器：单路原样输出、多路叠加限幅、满员抢占、静音收尾");
    gun_mixer_init(&mixer);
    assert(!gun_mixer_active(&mixer));
    gun_mixer_mix(&mixer, out, 16);
    for (int i = 0; i < 16; i++) assert(out[i] == 0);

    gun_mixer_play(&mixer, ramp, 40, 256);
    assert(gun_mixer_active(&mixer));
    gun_mixer_mix(&mixer, out, 40);
    // 前 GUN_MIX_FADE 个采样落在淡入段，之后原样输出。
    for (int i = GUN_MIX_FADE; i < 40; i++) assert(out[i] == ramp[i]);
    for (int i = 1; i < GUN_MIX_FADE; i++) assert(out[i] > out[i - 1]);
    assert(!gun_mixer_active(&mixer));

    // 两路同时起播：叠加后限幅在 int16 范围内。
    gun_mixer_play(&mixer, flat, 8, 256);
    gun_mixer_play(&mixer, flat, 8, 256);
    gun_mixer_mix(&mixer, out, 8);
    assert(out[0] == 0);   // 两路都在淡入的第 0 个采样
    for (int i = 1; i < 8; i++) assert(out[i] > 0 && out[i] <= INT16_MAX);

    // 增益 128 即减半；淡入结束后精确等于一半。
    gun_mixer_play(&mixer, flat, COUNT_OF(flat), 128);
    gun_mixer_mix(&mixer, out, COUNT_OF(flat));
    assert(out[39] == 15000);

    // 四路都忙时再起播：抢占进度最大的那一路，其余三路不受影响。
    gun_mixer_init(&mixer);
    gun_mixer_play(&mixer, flat, 32, 256);          // voice[0]
    gun_mixer_mix(&mixer, out, 30);                 // voice[0] 播到 30/32
    for (int i = 1; i < GUN_MIX_VOICES; i++) gun_mixer_play(&mixer, flat, 32, 256);
    gun_mixer_play(&mixer, ramp, 40, 256);
    assert(mixer.voice[0].samples == 40 && mixer.voice[0].pos == 0);
    for (int i = 1; i < GUN_MIX_VOICES; i++) assert(mixer.voice[i].samples == 32 && mixer.voice[i].pos == 0);

    // 分块混音跨块连续：分两次各 20 个采样与一次 40 个采样结果相同。
    gun_mixer_init(&mixer);
    int16_t whole[40];
    int16_t split[40];
    gun_mixer_play(&mixer, ramp, 40, 256);
    gun_mixer_mix(&mixer, whole, 40);
    gun_mixer_play(&mixer, ramp, 40, 256);
    gun_mixer_mix(&mixer, split, 20);
    gun_mixer_mix(&mixer, split + 20, 20);
    assert(memcmp(whole, split, sizeof(whole)) == 0);
}

// 排版常量（gun_layout.h）必须装得下生成的几何（gun_assets.h）和模型的运动范围。
// 重新生成不同比例的素材、或者改了视口位置之后，这一组会先于上板发现问题。
static void test_layout(void) {
    gun_t gun;
    gun_frame_t frame;
    trace_t trace;

    puts("[15] 排版契约：枪、后坐、套筒超行程、枪口焰都落在视口内，台面线与弹壳落点重合");
    int16_t min_slide_x = 0, min_slide_y = 0;
    for (size_t i = 0; i < GUN_SLIDE_FRAMES; i++) {
        if (gun_geom.slide_x[i] < min_slide_x) min_slide_x = gun_geom.slide_x[i];
        if (gun_geom.slide_y[i] < min_slide_y) min_slide_y = gun_geom.slide_y[i];
    }

    // 后坐位移的上限取自模型本身：打一发，记录枪架最远退到哪。
    trace_reset(&trace);
    gun_init(&gun, 7u);
    (void)gun_request_rack(&gun);
    run_until_idle(&gun, &trace);
    (void)gun_request_shots(&gun, 1, false);
    int16_t min_rig_dx = 0;
    int16_t min_flash_top = INT16_MAX;
    do {
        gun_advance(&gun, 5);
        drain(&gun, &trace);
        gun_view_frame(&gun, &frame);
        if (frame.rig_dx < min_rig_dx) min_rig_dx = frame.rig_dx;
        if (frame.flash.visible) {
            const int16_t top = (int16_t)(frame.flash.y + frame.rig_dy);
            if (top < min_flash_top) min_flash_top = top;
        }
    } while (gun_animating(&gun) || frame.flash.visible);

    // 套筒最后面的落点叠加最大后坐仍在视口左缘之内。
    assert(GUN_ORIGIN_X + min_slide_x + min_rig_dx >= 0);
    // 最宽的枪口焰（不计后坐）不超出屏幕右缘；后坐只会把它往左带。
    uint16_t flash_w = 0, flash_h = 0;
    for (size_t i = 0; i < 3; i++) {
        if (gun_geom.flash_w[i] > flash_w) flash_w = gun_geom.flash_w[i];
        if (gun_geom.flash_h[i] > flash_h) flash_h = gun_geom.flash_h[i];
    }
    assert(GUN_ORIGIN_X + gun_geom.muzzle_x - gun_geom.flash_pivot_x + (int)flash_w <= GUN_SCREEN_W);
    // 枪口焰上下都不出视口（枪口焰可到屏幕右缘，但视口与屏幕同宽）。
    assert(GUN_ORIGIN_Y + min_flash_top >= 0);
    assert(GUN_ORIGIN_Y + gun_geom.muzzle_y + (int)flash_h / 2 <= GUN_VIEW_H);
    assert(GUN_ORIGIN_Y + min_slide_y >= 0);

    // 整枪在视口内；台面线在枪下方、视口之内，弹壳躺在台面上时也不出视口。
    assert(GUN_ORIGIN_Y + (int)gun_geom.h < GUN_VIEW_H);
    const int floor_y = GUN_ORIGIN_Y + (int)gun_geom.h + GUN_FLOOR_GAP_PX;
    assert(floor_y > GUN_ORIGIN_Y + (int)gun_geom.mag_base_y);
    assert(floor_y < GUN_VIEW_H);
    assert(floor_y + GUN_CASING_SPRITE_SIDE / 2 <= GUN_VIEW_H);

    // 弹壳落点与台面线同源：躺在地上的弹壳，精灵底边正好压在台面线上
    // （模型给的是精灵中心，中心 = 线 - 半个精灵高）。
    (void)gun_request_shots(&gun, 1, false);
    int resting = 0;
    for (uint32_t t = 0; t < 2000; t += 5) {
        gun_advance(&gun, 5);
        drain(&gun, &trace);
        gun_view_frame(&gun, &frame);
        for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
            if (frame.casing[i].visible &&
                GUN_ORIGIN_Y + frame.casing[i].y + GUN_CASING_SPRITE_SIDE / 2 == floor_y) {
                resting = 1;
            }
        }
    }
    assert(resting);

    // 下方的面板和提示条不与视口重叠，也不出屏幕。
    assert(GUN_VIEW_Y + GUN_VIEW_H <= GUN_PANEL_Y);
    assert(GUN_PANEL_X >= 0 && GUN_PANEL_X + GUN_PANEL_W <= GUN_SCREEN_W);
    assert(GUN_PANEL_Y + GUN_PANEL_H <= GUN_HINT_Y);
    assert(GUN_HINT_Y < GUN_SCREEN_H);
    assert(GUN_BATTERY_TEXT_X + GUN_BATTERY_TEXT_W <= GUN_SCREEN_W);
    assert(GUN_STRIP_MAG_X + (GUN_MAG_CAPACITY - 1) * GUN_STRIP_PITCH + 7 <= GUN_SCREEN_W);
}

// 平台层每轮推进多少毫秒。空闲时循环可能在队列上等了一秒，这段时间不能算进
// 动作的第一帧：回归"单击击发一上来就走到 50ms、枪口焰一帧不剩"的 bug。
static void test_step_selection(void) {
    gun_t gun;
    gun_frame_t frame;
    trace_t trace;

    puts("[16] 步长选择：空闲等待不计入动作首帧，按键那一轮推进 1ms，枪口焰第一帧就在");
    trace_reset(&trace);
    gun_init(&gun, 11u);
    assert(gun_step_ms(&gun, false, 1000) == 0);      // 静止：不推进
    assert(gun_step_ms(&gun, true, 1000) == 1);       // 刚收到按键：起步
    assert(gun_step_ms(&gun, true, 0) == 1);

    // 模拟平台循环：已上膛的枪静止一秒后来了一下单击。
    (void)gun_request_rack(&gun);
    run_until_idle(&gun, &trace);
    run(&gun, &trace, 600);                            // 等瞬时状态与后坐全部结束
    assert(!gun_animating(&gun));
    (void)gun_request_shots(&gun, 1, false);
    gun_advance(&gun, gun_step_ms(&gun, true, 1000));
    drain(&gun, &trace);
    assert(trace.count[GUN_EV_SFX_SHOT] == 1);         // 枪声在按键那一轮就发出
    gun_view_frame(&gun, &frame);
    assert(frame.flash.visible && frame.flash.frame == 0);   // 第一帧是最大的枪口焰
    assert(frame.slide.frame == 0 && frame.rig_dx < -3);     // 套筒还没走，后坐已到位

    // 之后按真实流逝时间推进，长时间被阻塞时封顶。
    assert(gun_step_ms(&gun, false, 20) == 20);
    assert(gun_step_ms(&gun, false, 900) == GUN_MAX_STEP_MS);

    // 瞬时状态期间画面仍在变：空膛击发没有弹壳，状态文案也要等到期后刷新。
    gun_init(&gun, 12u);
    (void)gun_request_shots(&gun, 1, false);
    run_until_idle(&gun, &trace);
    assert(gun_animating(&gun) && gun_status(&gun) == GUN_STATUS_DRY);
    run(&gun, &trace, GUN_STATUS_MS + 60);
    assert(!gun_animating(&gun) && gun_status(&gun) == GUN_STATUS_UNCHAMBERED);
    assert(gun_step_ms(&gun, false, 1000) == 0);
}

// 按键映射（gun_handle_press）：固件主循环和 PC 模拟器共用，这里把"哪个键做什么"钉死。
static void test_key_mapping(void) {
    gun_t gun;
    gun_tap_tracker_t tap;
    trace_t trace;
    uint32_t now;

    puts("[17] 按键映射：上键拉栓、下键换弹、OK 击发，双击 OK 三发，连按上/下只执行一次");
    memset(&tap, 0, sizeof(tap));
    trace_reset(&trace);
    gun_init(&gun, 5u);

    // 上键：拉栓上膛。窗口内再按一下不算第二次（拉栓 250ms 后早已回到静止）。
    now = 1000;
    assert(gun_handle_press(&gun, &tap, GUN_KEY_UP, now));
    run_until_idle(&gun, &trace);
    now += 300;
    assert(gun.chamber && gun.mag == 16);
    assert(!gun_handle_press(&gun, &tap, GUN_KEY_UP, now));
    assert(gun.phase == GUN_PHASE_IDLE);
    run(&gun, &trace, 400);
    now += 400;
    assert(trace.count[GUN_EV_SFX_RACK_BACK] == 1 && trace.count[GUN_EV_SFX_RACK_FWD] == 1);

    // OK 双击：第一下打 1 发，窗口内的第二下再补 2 发。
    assert(gun_handle_press(&gun, &tap, GUN_KEY_OK, now));
    run(&gun, &trace, 100);
    now += 100;
    assert(gun.shots == 1);
    assert(gun_handle_press(&gun, &tap, GUN_KEY_OK, now));
    run(&gun, &trace, 800);
    now += 800;
    assert(gun.shots == 3 && gun.mag == 13 && gun.chamber);
    assert(trace.count[GUN_EV_SFX_SHOT] == 3);
    assert(trace.seen[GUN_STATUS_BURST]);

    // 下键：换弹匣，膛内那一发保留，得到 17+1。换弹进行中按 OK 被忽略，换完也不会补打。
    assert(gun_handle_press(&gun, &tap, GUN_KEY_DOWN, now));
    assert(gun.phase == GUN_PHASE_RELOAD);
    now += 100;
    assert(gun_handle_press(&gun, &tap, GUN_KEY_OK, now));
    run_until_idle(&gun, &trace);
    now += 800;
    assert(gun.mag == 17 && gun.chamber && gun.shots == 3);
    assert(gun_status(&gun) == GUN_STATUS_READY);

    // 未上膛时按 OK：空膛击发。
    trace_reset(&trace);
    gun_init(&gun, 6u);
    now += 1000;
    assert(gun_handle_press(&gun, &tap, GUN_KEY_OK, now));
    run(&gun, &trace, 300);
    assert(trace.count[GUN_EV_SFX_DRY_FIRE] == 1 && trace.count[GUN_EV_SFX_SHOT] == 0);

    // 每个音效事件都有自己的音效（一一对应），增益都是合法的 Q8 值。
    for (int event = GUN_EV_SFX_SHOT; event <= GUN_EV_SFX_CHAMBER; event++) {
        const gun_sfx_id_t sfx = gun_sfx_for_event((gun_event_t)event);
        assert(sfx >= 0 && sfx < GUN_SFX_COUNT);
        assert(gun_sfx_gain_q8(sfx) > 0 && gun_sfx_gain_q8(sfx) <= 256);
        for (int other = GUN_EV_SFX_SHOT; other < event; other++) {
            assert(gun_sfx_for_event((gun_event_t)other) != sfx);
        }
    }
    assert(gun_sfx_for_event(GUN_EV_NONE) == GUN_SFX_COUNT);
    assert(GUN_AUDIO_VOLUME_PCT <= 100);
}

int main(void) {
    test_rules();
    test_step_independence();
    test_timing();
    test_view_frame();
    test_tap();
    test_mixer();
    test_layout();
    test_step_selection();
    test_key_mapping();
    puts("gun core: all assertions passed");
    return 0;
}
