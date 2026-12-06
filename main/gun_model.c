// main/gun_model.c —— 手枪仿真状态机（纯逻辑，见 gun_model.h）。
#include "gun_model.h"

#include <stddef.h>

#include "gun_tap.h"

// ---- 时序（ms）----
// 击发循环沿用参考实现的节奏：套筒 45ms 后坐到底、60ms 复进，约 10 发/秒。
#define FIRE_BACK_MS          45
#define FIRE_SETTLE_MS        30    // 空仓：从极限回到挂机卡槽
#define FIRE_RETURN_MS        60    // 复进到位，下一发上膛
#define DRY_MS               220    // 空膛击发后扳机复位的最短间隔
#define RACK_PULL_MS         120
#define RACK_HOLD_MS         40
#define RACK_RETURN_MS       90
#define RACK_CATCH_MS        45     // 空仓时松手：走到卡槽被挂机杆接住
#define RELOAD_DROP_SOUND_MS  90
#define RELOAD_DROP_MS       260
#define RELOAD_FALL_MS       160
#define RELOAD_INSERT_MS     220
#define RELOAD_SEAT_MS       80     // 插到位后稍停，再释放套筒
#define RELOAD_RELEASE_MS    80

// 套筒位置（Q8 行程）。挂机卡槽略前于极限：拉到底再松手，套筒会往前走一小段再被接住。
#define SLIDE_LOCKED         236
#define SLIDE_FULL           256

// ---- 粒子（枪空间像素）----
#define CASING_GRAVITY        700   // 像素 / s^2
#define CASING_FLOOR_REST    35     // 落地反弹保留的速度百分比
#define CASING_ROLL_DECAY    98     // 贴地后每 10ms 保留的水平速度百分比
#define RECOIL_TAU_MS        55
// 后坐冲量峰值略高于满行程：平台层先推进一帧再重绘，10~20ms 后仍要是整 4px 的位移。
#define RECOIL_PEAK         360

#define MAG_UNIT            256     // mag_out 每走过一个 MAG_UNIT，相当于一帧间距
#define MAG_UNIT_Q8        (MAG_UNIT * (GUN_MAG_FRAMES - 1))   // 最后一帧的 Q8 位置

#define PX_TO_Q8(v) ((int32_t)(v) * 256)

static uint32_t rng_next(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void push_event(gun_t *gun, gun_event_t event) {
    // 平台层每帧都会把队列取空，正常不会满；真满了就丢最新的，绝不阻塞状态机。
    if (gun->ev_count >= GUN_EVENT_QUEUE) return;
    gun->ev[(gun->ev_head + gun->ev_count) % GUN_EVENT_QUEUE] = event;
    gun->ev_count++;
}

// 抛壳 / 退出实弹。弹壳被套筒顶出来，往右上方飞；实弹是套筒后退时被慢慢带出的，
// 几乎贴着枪身掉下去。
static void spawn_casing(gun_t *gun, bool unfired) {
    gun_casing_t *casing = &gun->casing[gun->casing_next % GUN_MAX_CASINGS];
    gun->casing_next++;
    const uint32_t r = rng_next(&gun->rng);

    casing->live = true;
    casing->unfired = unfired;
    casing->x = PX_TO_Q8(gun_geom.eject_x);
    casing->y = PX_TO_Q8(gun_geom.eject_y);
    casing->life_ms = GUN_CASING_LIFE_MS;
    if (unfired) {
        casing->vx = PX_TO_Q8(20 + (int32_t)(r % 30));
        casing->vy = -PX_TO_Q8(50 + (int32_t)((r >> 5) % 40));
        casing->spin = 0;
        casing->angle = 0;
        return;
    }
    casing->vx = PX_TO_Q8(70 + (int32_t)(r % 45));
    casing->vy = -PX_TO_Q8(120 + (int32_t)((r >> 6) % 60));
    casing->spin = (int16_t)(360 + ((r >> 12) % 540));
    if (r & 0x10000u) casing->spin = (int16_t)-casing->spin;
    casing->angle = (int16_t)((r >> 20) % 360);
}

static void start_fire(gun_t *gun) {
    gun->phase = GUN_PHASE_FIRE;
    gun->step = 0;
    gun->phase_ms = 0;
    gun->pending--;
    // 膛内的这发打出去了；下一发要等复进时才从弹匣推入。
    gun->chamber = false;
    gun->chamber_next = gun->mag > 0;
    gun->shots++;
    gun->recoil = RECOIL_PEAK;
    gun->flash_ms = GUN_FLASH_MS;
    gun->status_ms = GUN_STATUS_MS;
    gun->status_dry = false;
    push_event(gun, GUN_EV_SFX_SHOT);
    spawn_casing(gun, false);
}

static void start_dry(gun_t *gun) {
    gun->phase = GUN_PHASE_DRY;
    gun->step = 0;
    gun->phase_ms = 0;
    gun->pending--;
    gun->burst = false;
    gun->status_ms = GUN_STATUS_MS;
    gun->status_dry = true;
    push_event(gun, GUN_EV_SFX_DRY_FIRE);
}

static void start_rack(gun_t *gun) {
    gun->phase = GUN_PHASE_RACK;
    gun->step = 0;
    gun->phase_ms = 0;
    gun->rack_from = gun->slide;
    gun->burst = false;
    push_event(gun, GUN_EV_SFX_RACK_BACK);
}

static void start_reload(gun_t *gun) {
    gun->phase = GUN_PHASE_RELOAD;
    gun->step = 0;
    gun->phase_ms = 0;
    gun->pending = 0;
    gun->burst = false;
    gun->release_slide = false;
    push_event(gun, GUN_EV_SFX_MAG_RELEASE);
}

static void finish_phase(gun_t *gun) {
    gun->phase = GUN_PHASE_IDLE;
    gun->step = 0;
    gun->phase_ms = 0;
    if (gun->queued == GUN_QUEUE_RACK) {
        gun->queued = GUN_QUEUE_NONE;
        start_rack(gun);
    } else if (gun->queued == GUN_QUEUE_RELOAD) {
        gun->queued = GUN_QUEUE_NONE;
        start_reload(gun);
    }
}

// 当前子阶段的结束时刻（动作内的毫秒数）。IDLE 没有终点。
static uint16_t phase_end_ms(const gun_t *gun) {
    switch (gun->phase) {
    case GUN_PHASE_DRY:
        return DRY_MS;
    case GUN_PHASE_FIRE:
        if (gun->step == 0) return FIRE_BACK_MS;
        return FIRE_BACK_MS + (gun->chamber_next ? FIRE_RETURN_MS : FIRE_SETTLE_MS);
    case GUN_PHASE_RACK:
        if (gun->step == 0) return RACK_PULL_MS;
        if (gun->step == 1) return RACK_PULL_MS + RACK_HOLD_MS;
        return RACK_PULL_MS + RACK_HOLD_MS + (gun->rack_home ? RACK_RETURN_MS : RACK_CATCH_MS);
    case GUN_PHASE_RELOAD:
        switch (gun->step) {
        case 0: return RELOAD_DROP_SOUND_MS;
        case 1: return RELOAD_DROP_MS;
        case 2: return RELOAD_DROP_MS + RELOAD_FALL_MS;
        case 3: return RELOAD_DROP_MS + RELOAD_FALL_MS + RELOAD_INSERT_MS;
        default:
            return RELOAD_DROP_MS + RELOAD_FALL_MS + RELOAD_INSERT_MS + RELOAD_SEAT_MS +
                   (gun->release_slide ? RELOAD_RELEASE_MS : 0);
        }
    default:
        return 0xFFFF;
    }
}

// 走到当前子阶段的终点，推进到下一子阶段（或结束动作）。
static void step_phase(gun_t *gun) {
    switch (gun->phase) {
    case GUN_PHASE_DRY:
        finish_phase(gun);
        break;

    case GUN_PHASE_FIRE:
        if (gun->step == 0) {
            gun->step = 1;
            if (!gun->chamber_next) {
                // 最后一发打完：挂机杆接住套筒。连发到此为止，剩下的请求作废，
                // 不能在挂机之后接着打出一串空击发。
                gun->locked = true;
                gun->pending = 0;
                gun->burst = false;
                push_event(gun, GUN_EV_SFX_LOCKBACK);
            }
        } else {
            if (gun->chamber_next) {
                gun->mag--;
                gun->chamber = true;
            }
            finish_phase(gun);
        }
        break;

    case GUN_PHASE_RACK:
        if (gun->step == 0) {
            // 拉到底：膛里若已有弹，这一发被退出来（实弹，不是弹壳）。
            gun->step = 1;
            if (gun->chamber) {
                gun->chamber = false;
                spawn_casing(gun, true);
            }
        } else if (gun->step == 1) {
            gun->step = 2;
            gun->rack_home = gun->mag > 0;
            // 空匣时套筒走不远就被接住，没有复进到位的那一下撞击。
            if (gun->rack_home) push_event(gun, GUN_EV_SFX_RACK_FWD);
        } else {
            if (gun->rack_home) {
                // 复进从弹匣推一发上膛。膛里原本是空的，没有东西可抛。
                gun->mag--;
                gun->chamber = true;
                gun->locked = false;
            } else {
                gun->locked = true;
                push_event(gun, GUN_EV_SFX_LOCKBACK);
            }
            finish_phase(gun);
        }
        break;

    case GUN_PHASE_RELOAD:
        switch (gun->step) {
        case 0:
            gun->step = 1;
            push_event(gun, GUN_EV_SFX_MAG_DROP);
            break;
        case 1:
            // 旧弹匣脱离握把：从这一刻起枪里没有弹。
            gun->step = 2;
            gun->mag = 0;
            break;
        case 2:
            gun->step = 3;
            push_event(gun, GUN_EV_SFX_MAG_IN);
            break;
        case 3:
            gun->step = 4;
            gun->mag = GUN_MAG_CAPACITY;
            gun->release_slide = gun->locked;
            if (gun->release_slide) push_event(gun, GUN_EV_SFX_CHAMBER);
            break;
        default:
            if (gun->release_slide) {
                // 套筒复进时从新弹匣推一发上膛：弹匣里少一发，全枪仍是 17 发。
                gun->locked = false;
                gun->mag--;
                gun->chamber = true;
            }
            finish_phase(gun);
            break;
        }
        break;

    default:
        break;
    }
}

// elapsed_ms: 0..dur_ms 映射到 0..256 的两种缓动。
static uint16_t ease_out_256(uint16_t elapsed_ms, uint16_t dur_ms) {
    if (elapsed_ms >= dur_ms) return 256;
    const uint32_t k = ((uint32_t)elapsed_ms << 8) / dur_ms;
    return (uint16_t)(256u - (((256u - k) * (256u - k)) >> 8));   // 先快后慢
}

static uint16_t ease_in_256(uint16_t elapsed_ms, uint16_t dur_ms) {
    if (elapsed_ms >= dur_ms) return 256;
    const uint32_t k = ((uint32_t)elapsed_ms << 8) / dur_ms;
    return (uint16_t)((k * k) >> 8);                              // 先慢后快：复进簧加速撞到底
}

static void update_casings(gun_t *gun, uint16_t dt_ms) {
    // 粒子坐标是精灵中心：台面减去半个精灵高，弹壳才会"躺"在台面线上。
    const int32_t floor_y = PX_TO_Q8((int32_t)gun_geom.h + GUN_FLOOR_GAP_PX - GUN_CASING_SPRITE_SIDE / 2);
    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
        gun_casing_t *casing = &gun->casing[i];
        if (!casing->live) continue;
        casing->vy += CASING_GRAVITY * 256 / 1000 * dt_ms;
        casing->x += casing->vx * dt_ms / 1000;
        casing->y += casing->vy * dt_ms / 1000;
        if (casing->y >= floor_y && casing->vy > 0) {
            casing->y = floor_y;
            casing->vy = -casing->vy * CASING_FLOOR_REST / 100;
            casing->vx = casing->vx * 7 / 10;
            casing->spin = (int16_t)(casing->spin * 4 / 10);
            if (casing->vy > -PX_TO_Q8(12)) casing->vy = 0;
        }
        if (casing->y >= floor_y && casing->vy == 0) {
            // 贴地滚动：水平速度和旋转逐渐停住。
            casing->vx = casing->vx * CASING_ROLL_DECAY / 100;
            casing->spin = (int16_t)(casing->spin * 9 / 10);
        }
        casing->angle = (int16_t)((casing->angle + casing->spin * dt_ms / 1000 + 720) % 360);
        if (casing->life_ms > dt_ms) {
            casing->life_ms -= dt_ms;
        } else {
            casing->live = false;
        }
    }
}

// 由动作进度推出套筒位置与弹匣退出量。
static void derive_pose(gun_t *gun) {
    const uint16_t t = gun->phase_ms;
    uint16_t slide = gun->locked ? SLIDE_LOCKED : 0;
    uint16_t mag_out = 0;

    switch (gun->phase) {
    case GUN_PHASE_FIRE:
        if (gun->step == 0) {
            slide = ease_out_256(t, FIRE_BACK_MS);
        } else if (gun->chamber_next) {
            slide = 256 - ease_in_256(t - FIRE_BACK_MS, FIRE_RETURN_MS);
        } else {
            slide = (uint16_t)(SLIDE_FULL - (SLIDE_FULL - SLIDE_LOCKED) * (t - FIRE_BACK_MS) / FIRE_SETTLE_MS);
        }
        break;

    case GUN_PHASE_RACK:
        if (gun->step == 0) {
            slide = (uint16_t)(gun->rack_from +
                               (SLIDE_FULL - gun->rack_from) * ease_out_256(t, RACK_PULL_MS) / 256);
        } else if (gun->step == 1) {
            slide = SLIDE_FULL;
        } else if (gun->rack_home) {
            slide = 256 - ease_in_256(t - RACK_PULL_MS - RACK_HOLD_MS, RACK_RETURN_MS);
        } else {
            slide = (uint16_t)(SLIDE_FULL - (SLIDE_FULL - SLIDE_LOCKED) *
                               (t - RACK_PULL_MS - RACK_HOLD_MS) / RACK_CATCH_MS);
        }
        break;

    case GUN_PHASE_RELOAD:
        if (gun->step <= 1) {
            mag_out = (uint16_t)(MAG_UNIT * ease_in_256(t, RELOAD_DROP_MS) / 256);
        } else if (gun->step == 2) {
            mag_out = (uint16_t)(MAG_UNIT + (uint32_t)MAG_UNIT * (t - RELOAD_DROP_MS) / RELOAD_FALL_MS);
        } else if (gun->step == 3) {
            mag_out = (uint16_t)(2 * MAG_UNIT -
                                 MAG_UNIT * ease_out_256(t - RELOAD_DROP_MS - RELOAD_FALL_MS, RELOAD_INSERT_MS) / 256);
        }
        if (gun->step == 4 && gun->release_slide) {
            slide = (uint16_t)(SLIDE_LOCKED - SLIDE_LOCKED *
                               ease_in_256(t - RELOAD_DROP_MS - RELOAD_FALL_MS - RELOAD_INSERT_MS - RELOAD_SEAT_MS,
                                           RELOAD_RELEASE_MS) / 256);
        } else {
            slide = gun->locked ? SLIDE_LOCKED : 0;
        }
        break;

    default:
        break;
    }
    gun->slide = slide;
    gun->mag_out = mag_out;
}

static bool casings_flying(const gun_t *gun) {
    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
        if (gun->casing[i].live) return true;
    }
    return false;
}

static int16_t lerp_part(int16_t from, int16_t to, uint8_t frac) {
    return (int16_t)(from + (int32_t)(to - from) * frac / 256);
}

void gun_init(gun_t *gun, uint32_t seed) {
    for (size_t i = 0; i < sizeof(*gun); i++) ((uint8_t *)gun)[i] = 0;
    // 开局弹匣满、膛空：第一下扳机只能是空击发，要先拉枪栓。
    gun->mag = GUN_MAG_CAPACITY;
    gun->rng = seed ? seed : 0x9E3779B9u;
}

void gun_request_shots(gun_t *gun, uint8_t count, bool burst) {
    if (gun->phase == GUN_PHASE_RACK || gun->phase == GUN_PHASE_RELOAD) return;
    if (count > GUN_MAX_PENDING) count = GUN_MAX_PENDING;
    if (gun->pending > GUN_MAX_PENDING - count) gun->pending = GUN_MAX_PENDING;
    else gun->pending += count;
    if (burst) gun->burst = true;
}

bool gun_request_rack(gun_t *gun) {
    if (gun->phase == GUN_PHASE_RELOAD || gun->phase == GUN_PHASE_RACK) return false;
    if (gun->phase == GUN_PHASE_IDLE) {
        start_rack(gun);
    } else {
        // 击发循环只有约 100ms：等它走完再拉，避免在套筒运动中途抢位置。
        gun->pending = 0;
        gun->queued = GUN_QUEUE_RACK;
    }
    return true;
}

bool gun_request_reload(gun_t *gun) {
    if (gun->phase == GUN_PHASE_RELOAD) return false;
    if (gun->phase == GUN_PHASE_IDLE) {
        start_reload(gun);
    } else {
        // 排队的击发请求作废：换弹匣时不能还憋着几发没打。
        gun->pending = 0;
        gun->queued = GUN_QUEUE_RELOAD;
    }
    return true;
}

void gun_advance(gun_t *gun, uint16_t dt_ms) {
    // 1) 动作状态机：每次刚好推进到下一个子阶段终点，事件时刻不依赖调用方的步长。
    uint16_t remaining = dt_ms;
    while (remaining > 0) {
        if (gun->phase == GUN_PHASE_IDLE) {
            if (gun->pending == 0) break;
            if (gun->chamber) start_fire(gun);
            else start_dry(gun);
        }
        const uint16_t until_end = (uint16_t)(phase_end_ms(gun) - gun->phase_ms);
        if (until_end > remaining) {
            gun->phase_ms = (uint16_t)(gun->phase_ms + remaining);
            break;
        }
        gun->phase_ms = phase_end_ms(gun);
        remaining -= until_end;
        step_phase(gun);
    }

    // 2) 连续量：后坐衰减、枪口焰、瞬时状态。
    // 后坐按约 55ms 时间常数指数衰减；不足 2 就归零，免得画面为最后一个像素反复重绘。
    if (gun->recoil >= 2) gun->recoil = (uint16_t)((uint32_t)gun->recoil * RECOIL_TAU_MS / (RECOIL_TAU_MS + dt_ms));
    else gun->recoil = 0;
    if (gun->flash_ms > dt_ms) gun->flash_ms = (uint16_t)(gun->flash_ms - dt_ms);
    else gun->flash_ms = 0;
    if (gun->status_ms > dt_ms) gun->status_ms = (uint16_t)(gun->status_ms - dt_ms);
    else gun->status_ms = 0;

    update_casings(gun, dt_ms);
    derive_pose(gun);
}

gun_event_t gun_next_event(gun_t *gun) {
    if (gun->ev_count == 0) return GUN_EV_NONE;
    const gun_event_t event = gun->ev[gun->ev_head];
    gun->ev_head = (uint8_t)((gun->ev_head + 1) % GUN_EVENT_QUEUE);
    gun->ev_count--;
    return event;
}

bool gun_animating(const gun_t *gun) {
    // 瞬时状态文案（击发 / 三连发 / 空膛）到期后会变，所以它也算"画面仍在变化"：
    // 否则空膛击发没有弹壳，动作一停界面就不再刷新，提示会一直停在"空膛"。
    return gun->phase != GUN_PHASE_IDLE || gun->recoil > 0 || gun->flash_ms > 0 ||
           gun->status_ms > 0 || casings_flying(gun);
}

uint16_t gun_step_ms(const gun_t *gun, bool had_input, uint32_t elapsed_ms) {
    if (gun_animating(gun)) return elapsed_ms > GUN_MAX_STEP_MS ? GUN_MAX_STEP_MS : (uint16_t)elapsed_ms;
    return had_input ? 1u : 0u;
}

bool gun_handle_press(gun_t *gun, gun_tap_tracker_t *tap, gun_key_t key, uint32_t now_ms) {
    const gun_tap_kind_t kind = gun_tap_press(tap, (uint8_t)key, now_ms);
    switch (key) {
    case GUN_KEY_OK:
        // 双击的第二下补 2 发：加上第一下的 1 发正好是三连发。
        gun_request_shots(gun, kind == GUN_TAP_DOUBLE ? 2 : 1, kind == GUN_TAP_DOUBLE);
        return true;
    case GUN_KEY_UP:
        // 连按两下只拉一次：第二下落进双击窗口，不当成新的动作。
        return kind == GUN_TAP_SINGLE && gun_request_rack(gun);
    case GUN_KEY_DOWN:
        return kind == GUN_TAP_SINGLE && gun_request_reload(gun);
    default:
        return false;
    }
}

gun_status_t gun_status(const gun_t *gun) {
    if (gun->phase == GUN_PHASE_RELOAD) return GUN_STATUS_RELOADING;
    if (gun->phase == GUN_PHASE_RACK) return GUN_STATUS_RACKING;
    if (gun->status_ms > 0) {
        if (gun->status_dry) return GUN_STATUS_DRY;
        // 挂机是比"击发"更该马上看到的状态：最后一发打完直接提示换弹。
        if (gun->locked) return GUN_STATUS_LOCKED;
        if (gun->burst) return GUN_STATUS_BURST;
        return GUN_STATUS_FIRING;
    }
    if (gun->locked) return GUN_STATUS_LOCKED;
    if (gun->chamber) return GUN_STATUS_READY;
    if (gun->mag > 0) return GUN_STATUS_UNCHAMBERED;
    return GUN_STATUS_EMPTY;
}

void gun_view_frame(const gun_t *gun, gun_frame_t *frame) {
    // 后坐：枪口朝右，所以枪身向左、向上跳。幅度取整到像素，衰减过程中只有几档。
    frame->rig_dx = -(int16_t)(gun->recoil * 4 / 256);
    frame->rig_dy = -(int16_t)(gun->recoil * 3 / 256);

    // 套筒：按行程在相邻两帧之间线性插值，约 1.4px 的帧间距走起来仍是逐像素平滑。
    {
        const uint32_t position = (uint32_t)gun->slide * (GUN_SLIDE_FRAMES - 1);
        uint8_t index = (uint8_t)(position >> 8);
        uint8_t frac = (uint8_t)(position & 0xFF);
        if (index > GUN_SLIDE_FRAMES - 2) {
            index = GUN_SLIDE_FRAMES - 2;
            frac = 255;
        }
        frame->slide.visible = true;
        frame->slide.frame = index;
        frame->slide.x = lerp_part(gun_geom.slide_x[index], gun_geom.slide_x[index + 1], frac);
        frame->slide.y = lerp_part(gun_geom.slide_y[index], gun_geom.slide_y[index + 1], frac);
    }

    // 弹匣：0..256 走完 6 帧；256..512 是最后一帧沿末段方向继续下落；出画后隐藏。
    frame->mag.visible = gun->mag_out < 2 * MAG_UNIT - 12;
    if (frame->mag.visible) {
        uint32_t position = (uint32_t)gun->mag_out * (GUN_MAG_FRAMES - 1);
        uint8_t index = (uint8_t)(position >> 8);
        uint8_t frac = (uint8_t)(position & 0xFF);
        if (index > GUN_MAG_FRAMES - 2) {
            index = GUN_MAG_FRAMES - 2;
            frac = 255;
        }
        const int16_t step_x = (int16_t)(gun_geom.mag_x[index + 1] - gun_geom.mag_x[index]);
        const int16_t step_y = (int16_t)(gun_geom.mag_y[index + 1] - gun_geom.mag_y[index]);
        int16_t x = lerp_part(gun_geom.mag_x[index], gun_geom.mag_x[index + 1], frac);
        int16_t y = lerp_part(gun_geom.mag_y[index], gun_geom.mag_y[index + 1], frac);
        if (position > MAG_UNIT_Q8) {
            const uint32_t extra = position - MAG_UNIT_Q8;   // Q8 个"帧间距"
            x = (int16_t)(x + step_x * (int32_t)extra / 256);
            y = (int16_t)(y + step_y * (int32_t)extra / 256);
        }
        frame->mag.frame = position > MAG_UNIT_Q8 ? (uint8_t)(GUN_MAG_FRAMES - 1) : index;
        frame->mag.x = x;
        frame->mag.y = y;
    } else {
        frame->mag.frame = GUN_MAG_FRAMES - 1;
        frame->mag.x = 0;
        frame->mag.y = 0;
    }

    // 枪口焰：枪口在每帧精灵的 (flash_pivot_x, 高度/2) 处。
    if (gun->flash_ms > 0) {
        uint8_t index = (uint8_t)((GUN_FLASH_MS - gun->flash_ms) / GUN_FLASH_FRAME_MS);
        if (index > 2) index = 2;
        frame->flash.visible = true;
        frame->flash.frame = index;
        frame->flash.x = (int16_t)(gun_geom.muzzle_x - gun_geom.flash_pivot_x);
        frame->flash.y = (int16_t)(gun_geom.muzzle_y - gun_geom.flash_h[index] / 2);
    } else {
        frame->flash.visible = false;
        frame->flash.frame = 0;
        frame->flash.x = 0;
        frame->flash.y = 0;
    }

    for (size_t i = 0; i < GUN_MAX_CASINGS; i++) {
        const gun_casing_t *casing = &gun->casing[i];
        gun_part_pos_t *out = &frame->casing[i];
        out->visible = casing->live;
        frame->casing_unfired[i] = casing->unfired;
        if (!casing->live) continue;
        out->x = (int16_t)((casing->x + 128) >> 8);
        out->y = (int16_t)((casing->y + 128) >> 8);
        // 实弹用竖直的子弹精灵，不旋转。
        out->frame = casing->unfired ? 0 : (uint8_t)(((unsigned)casing->angle + 45) / 90 % 4);
    }
}
