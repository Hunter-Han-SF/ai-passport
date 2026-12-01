#include "tarantula_anim.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BASE_X 120.0f
#define BASE_Y 170.0f
#define JUMP_BASE_X 120.0f
#define JUMP_BASE_Y 176.0f
#define BLEND_TRANSITION_MS 160u

static float lerpf(float a, float b, float t)
{
    return a + (b - a) * t;
}

static float smoothstep01(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static uint8_t to_opa(float t)
{
    if (t <= 0.0f) return 0u;
    if (t >= 1.0f) return 255u;
    return (uint8_t)(t * 255.0f + 0.5f);
}

static float stage_base_scale(uint8_t stage)
{
    switch (stage) {
    case STAGE_EGG:      return 0.70f;
    case STAGE_SLING:    return 0.96f;
    case STAGE_JUVENILE: return 0.94f;
    case STAGE_ADULT:    return 1.02f;
    default:             return 0.96f;
    }
}

/* Map a continuous 0..1 ping-pong wave across frames f0 <-> f1 <-> f2 */
static void set_pingpong3(spider_pose_t *out, uint8_t f0, uint8_t f1, uint8_t f2, float phase_rad)
{
    float w = 0.5f - 0.5f * cosf(phase_rad); /* 0..1..0 */
    float pos = w * 2.0f;                    /* 0..2 */
    if (pos < 1.0f) {
        out->anim_frame_a = f0;
        out->anim_frame_b = f1;
        out->anim_mix_opa = to_opa(pos);
    } else {
        out->anim_frame_a = f1;
        out->anim_frame_b = f2;
        out->anim_mix_opa = to_opa(pos - 1.0f);
    }
}

/* Crisp 6-frame 3D tetrapod gait stepping F3..F8 without ghost crossfade */
static void set_step_walk_frame(spider_pose_t *out, float walk_cycles)
{
    float c = fmodf(walk_cycles, 6.0f);
    if (c < 0.0f) c += 6.0f;
    uint8_t idx = (uint8_t)c;
    out->anim_frame_a = (uint8_t)(3u + (idx % 6u));
    out->anim_frame_b = out->anim_frame_a;
    out->anim_mix_opa = 0u;
}

/* Keep procedural 2.5D joint kinematics updated for host-test geometry invariants */
static void solve_legs_procedural(spider_pose_t *p, float walk_phase, float walk_amp,
                                  float curl_up, float groom_phase, float shy_factor)
{
    static const float base_angles[SPIDER_LEG_COUNT] = {
         0.52f,  0.14f, -0.26f, -0.72f,
         2.62f,  3.00f,  3.40f,  3.86f,
    };
    static const float len_f[SPIDER_LEG_COUNT] = { 18.0f, 19.0f, 18.5f, 21.0f, 18.0f, 19.0f, 18.5f, 21.0f };
    static const float len_t[SPIDER_LEG_COUNT] = { 21.0f, 22.0f, 21.5f, 24.5f, 21.0f, 22.0f, 21.5f, 24.5f };
    static const float gait_ofs[SPIDER_LEG_COUNT] = {
        0.0f, (float)M_PI, 0.0f, (float)M_PI,
        (float)M_PI, 0.0f, (float)M_PI, 0.0f,
    };

    float sc = p->scale;
    float cy = cosf(p->yaw_rad);
    float sy = sinf(p->yaw_rad);
    float coxa_r = 12.0f * sc;

    for (int i = 0; i < SPIDER_LEG_COUNT; ++i) {
        float ang = base_angles[i] + p->yaw_rad;
        float ca = cosf(ang);
        float sa = sinf(ang);

        float ceph_cx = p->body_x + (-sy) * 6.0f * sc;
        float ceph_cy = p->body_y + (cy) * 6.0f * sc - p->pitch * 6.0f;
        p->legs[i].coxa.x = ceph_cx + ca * coxa_r;
        p->legs[i].coxa.y = ceph_cy + sa * coxa_r * 0.72f;

        float g = sinf(walk_phase + gait_ofs[i]);
        float lift = (g > 0.0f) ? g * walk_amp : 0.0f;
        float stride = cosf(walk_phase + gait_ofs[i]) * walk_amp * 5.2f;

        float reach = (len_f[i] + len_t[i] * 0.72f) * sc;
        if (shy_factor > 0.0f) reach *= (1.0f - 0.36f * shy_factor);
        if (curl_up > 0.0f)    reach *= (1.0f - 0.35f * curl_up);

        float knee_r = len_f[i] * sc * (1.0f - 0.32f * shy_factor);
        float knee_up = 11.0f * sc + lift * 6.5f + curl_up * 22.0f;
        p->legs[i].knee.x = p->legs[i].coxa.x + ca * knee_r * 0.85f + (-sy) * stride * 0.4f;
        p->legs[i].knee.y = p->legs[i].coxa.y + sa * knee_r * 0.56f - knee_up;

        float tip_up = lift * 5.0f + curl_up * 36.0f;
        if (groom_phase > 0.0f && (i == 0 || i == 4)) {
            float g_side = (i == 0) ? sinf(groom_phase) : -sinf(groom_phase);
            if (g_side > 0.0f) {
                tip_up += g_side * 16.0f * sc;
                p->legs[i].knee.y -= g_side * 10.0f * sc;
            }
        }
        p->legs[i].tip.x = p->legs[i].coxa.x + ca * reach + (-sy) * stride;
        p->legs[i].tip.y = p->legs[i].coxa.y + sa * reach * 0.64f - tip_up;
        p->legs[i].lift = lift;
    }

    static const float palp_angles[SPIDER_PALP_COUNT] = { 1.12f, 2.02f };
    for (int j = 0; j < SPIDER_PALP_COUNT; ++j) {
        float ang = palp_angles[j] + p->yaw_rad;
        float ca = cosf(ang);
        float sa = sinf(ang);
        float ceph_cx = p->body_x + (-sy) * 8.0f * sc;
        float ceph_cy = p->body_y + (cy) * 8.0f * sc - p->pitch * 6.0f;
        float rub = (groom_phase > 0.0f) ? sinf(groom_phase + j * 1.8f) * 3.5f : 0.0f;

        p->palps[j].coxa.x = ceph_cx + ca * 9.0f * sc;
        p->palps[j].coxa.y = ceph_cy + sa * 7.0f * sc;
        p->palps[j].knee.x = p->palps[j].coxa.x + ca * 9.5f * sc + rub;
        p->palps[j].knee.y = p->palps[j].coxa.y + sa * 6.5f * sc - (4.0f + curl_up * 12.0f) * sc;
        p->palps[j].tip.x  = p->palps[j].coxa.x + ca * 17.5f * sc + rub * 1.3f;
        p->palps[j].tip.y  = p->palps[j].coxa.y + sa * 12.0f * sc - curl_up * 18.0f * sc;
        p->palps[j].lift   = 0.0f;
    }
}

/* Helper for a crisp jumping-spider hop segment: crouch -> parabolic 3D leap -> cushion settle */
static void eval_jump_hop(spider_pose_t *out, float u,
                          float x0, float x1, float base_y, float peak_h, float tilt_sign)
{
    if (u < 0.20f) {
        /* Spring-coil crouch (F15) */
        float p = smoothstep01(u / 0.20f);
        out->body_x = x0;
        out->body_y = base_y + 3.0f * p;
        out->air_height = 0.0f;
        out->yaw_rad = -0.06f * tilt_sign * p;
        out->squash_x = 1.0f + 0.11f * p;
        out->squash_y = 1.0f - 0.13f * p;
        out->anim_frame_a = 15u;
        out->anim_mix_opa = 0u;
    } else if (u < 0.68f) {
        /* Airborne unclipped 3D parabolic leap (F18..F21, ground shadow rendered separately) */
        float p = (u - 0.20f) / 0.48f;
        float arc = sinf(p * (float)M_PI);
        out->air_height = peak_h * arc;
        out->body_x = lerpf(x0, x1, smoothstep01(p));
        out->body_y = base_y - out->air_height;
        out->yaw_rad = tilt_sign * (0.20f * cosf(p * (float)M_PI));
        out->squash_x = 0.93f + 0.05f * (1.0f - arc);
        out->squash_y = 1.04f + 0.08f * arc;
        if (tilt_sign > 0.0f) {
            out->anim_frame_a = (p > 0.38f && p < 0.62f) ? 19u : 21u;
        } else {
            out->anim_frame_a = (p < 0.34f) ? 18u : ((p < 0.68f) ? 19u : 20u);
        }
        out->anim_mix_opa = 0u;
    } else if (u < 0.86f) {
        /* Soft touchdown cushion squash (F22) */
        float p = (u - 0.68f) / 0.18f;
        float sq = sinf(p * (float)M_PI);
        out->body_x = x1;
        out->body_y = base_y + 3.0f * sq;
        out->air_height = 0.0f;
        out->yaw_rad = 0.0f;
        out->squash_x = 1.0f + 0.10f * sq;
        out->squash_y = 1.0f - 0.11f * sq;
        out->anim_frame_a = 22u;
        out->anim_mix_opa = 0u;
    } else {
        /* Alert curious head-tilt pause on landing (F2/F3) */
        float p = (u - 0.86f) / 0.14f;
        float head = sinf(p * (float)M_PI);
        out->body_x = x1;
        out->body_y = base_y - 1.0f * head;
        out->air_height = 0.0f;
        out->yaw_rad = tilt_sign * 0.16f * head;
        out->squash_x = 1.0f;
        out->squash_y = 1.0f;
        out->anim_frame_a = (tilt_sign >= 0.0f) ? 3u : 2u;
        out->anim_mix_opa = 0u;
    }
}

/* 100% bespoke 28-frame 3D choreography for the Black Velvet Jumping Spider */
static void eval_jumping_pose(spider_anim_ctx_t *ctx, const spider_slot_t *slot, spider_pose_t *out)
{
    memset(out, 0, sizeof(*out));
    float t_sec = (float)ctx->total_ms * 0.001f;
    float act_t = (slot->activity_dur_ms > 0u)
                ? (float)slot->activity_ms / (float)slot->activity_dur_ms
                : 0.0f;
    if (act_t > 1.0f) act_t = 1.0f;

    out->body_x = JUMP_BASE_X;
    out->body_y = JUMP_BASE_Y;
    out->air_height = 0.0f;
    out->scale = 0.72f;
    out->squash_x = 1.0f;
    out->squash_y = 1.0f;
    out->anim_frame_a = 0u;
    out->anim_frame_b = 0u;
    out->anim_mix_opa = 0u;

    float walk_amp = 0.0f;
    float groom_phase = 0.0f;
    float shy_factor = 0.0f;

    switch (slot->activity) {
    case ACT_IDLE: {
        /* Signature curious jumping-spider head-tilts ("歪头杀", F2/F3) + fluffy breathing (F0/F1) */
        float cyc = fmodf(t_sec, 5.2f);
        if (cyc >= 1.4f && cyc < 2.25f) {
            float p = (cyc - 1.4f) / 0.85f;
            float env = sinf(p * (float)M_PI);
            out->body_y = JUMP_BASE_Y - 1.0f * env;
            out->yaw_rad = 0.19f * env;
            out->anim_frame_a = 2u;
        } else if (cyc >= 3.4f && cyc < 4.25f) {
            float p = (cyc - 3.4f) / 0.85f;
            float env = sinf(p * (float)M_PI);
            out->body_y = JUMP_BASE_Y - 1.0f * env;
            out->yaw_rad = -0.17f * env;
            out->anim_frame_a = 3u;
        } else {
            out->body_y = JUMP_BASE_Y + 0.6f * sinf(t_sec * 2.2f);
            set_pingpong3(out, 0u, 1u, 0u, t_sec * 2.2f);
        }
        break;
    }

    case ACT_INTERACT_WALK: {
        /* Three-stage springy parabolic 3D hop patrol across the mossy stone */
        if (act_t < 0.34f) {
            eval_jump_hop(out, act_t / 0.34f, JUMP_BASE_X, JUMP_BASE_X - 28.0f, JUMP_BASE_Y, 26.0f, -1.0f);
        } else if (act_t < 0.68f) {
            eval_jump_hop(out, (act_t - 0.34f) / 0.34f, JUMP_BASE_X - 28.0f, JUMP_BASE_X + 26.0f, JUMP_BASE_Y, 30.0f, 1.0f);
        } else {
            eval_jump_hop(out, (act_t - 0.68f) / 0.32f, JUMP_BASE_X + 26.0f, JUMP_BASE_X, JUMP_BASE_Y, 22.0f, -1.0f);
        }
        walk_amp = 1.0f;
        break;
    }

    case ACT_INTERACT_GROOM: {
        /* Peacock crab-wave mitten dance (F7 -> F8 -> F9) + cheerful finishing hop + heart */
        static const uint8_t k_wave_seq[4] = { 7u, 8u, 9u, 8u };
        if (act_t < 0.80f) {
            float p = act_t / 0.80f;
            int step = (int)(p * 10.0f);
            float wave = sinf(p * 10.0f * (float)M_PI);
            float bounce = fabsf(wave);
            out->anim_frame_a = k_wave_seq[step & 3];
            out->body_x = JUMP_BASE_X + 5.0f * sinf(p * 4.0f * (float)M_PI);
            out->body_y = JUMP_BASE_Y - 3.5f * bounce;
            out->yaw_rad = 0.16f * wave;
            out->squash_x = 0.97f;
            out->squash_y = 1.04f;
        } else {
            float p = (act_t - 0.80f) / 0.20f;
            float hop = sinf(p * (float)M_PI);
            out->anim_frame_a = 19u;
            out->air_height = 14.0f * hop;
            out->body_y = JUMP_BASE_Y - out->air_height;
            out->squash_x = 0.95f;
            out->squash_y = 1.08f;
        }
        out->emote = SPIDER_EMOTE_HEART;
        out->emote_opa = to_opa(sinf(act_t * (float)M_PI));
        out->emote_dx = -16.0f + 4.0f * sinf(act_t * 10.0f);
        out->emote_dy = -34.0f - 14.0f * act_t;
        groom_phase = act_t * 18.0f;
        break;
    }

    case ACT_INTERACT_THREAT: {
        /* Adorable double-mitten big-eye wiping ("双绒爪擦大眼睛", F4 -> F5 -> F6) */
        static const uint8_t k_wipe_seq[4] = { 4u, 5u, 6u, 5u };
        if (act_t < 0.84f) {
            float p = act_t / 0.84f;
            int step = (int)(p * 12.0f);
            out->anim_frame_a = k_wipe_seq[step & 3];
            out->body_y = JUMP_BASE_Y + 1.0f * sinf(p * 12.0f * (float)M_PI);
            out->yaw_rad = 0.10f * sinf(p * 6.0f * (float)M_PI);
        } else {
            out->anim_frame_a = 2u;
            out->body_y = JUMP_BASE_Y - 1.5f;
            out->yaw_rad = 0.16f;
        }
        out->emote = SPIDER_EMOTE_HEART;
        out->emote_opa = to_opa(sinf(act_t * (float)M_PI));
        out->emote_dx = 18.0f;
        out->emote_dy = -30.0f - 10.0f * act_t;
        groom_phase = act_t * 18.0f;
        break;
    }

    case ACT_INTERACT_BUTT_RUB: {
        /* 170-deg 3D turn-around coal-ball butt rubbing ("转身搓煤球屁股", F10..F14) */
        static const uint8_t k_rub_seq[4] = { 12u, 13u, 14u, 13u };
        if (act_t < 0.08f) {
            out->anim_frame_a = 10u;
            out->yaw_rad = 1.02f;
        } else if (act_t < 0.16f) {
            out->anim_frame_a = 11u;
            out->yaw_rad = 2.05f;
        } else if (act_t < 0.84f) {
            float p = (act_t - 0.16f) / 0.68f;
            int step = (int)(p * 14.0f);
            out->anim_frame_a = k_rub_seq[step & 3];
            out->body_x = JUMP_BASE_X + 2.5f * sinf(p * 14.0f * (float)M_PI);
            out->body_y = JUMP_BASE_Y + 1.0f;
            out->yaw_rad = 3.02f;
        } else if (act_t < 0.92f) {
            out->anim_frame_a = 11u;
            out->yaw_rad = 2.05f;
        } else {
            out->anim_frame_a = 10u;
            out->yaw_rad = 1.02f;
        }
        out->emote = SPIDER_EMOTE_HEART;
        out->emote_opa = (act_t > 0.18f && act_t < 0.82f)
                       ? to_opa(sinf(((act_t - 0.18f) / 0.64f) * (float)M_PI)) : 0u;
        out->emote_dx = -16.0f;
        out->emote_dy = -32.0f - 8.0f * act_t;
        groom_phase = act_t * 16.0f;
        break;
    }

    case ACT_INTERACT_SILK: {
        /* Playful jumping-spider pre-leap butt-wiggle (F16/F17) -> exuberant high zig-zag hops */
        if (act_t < 0.32f) {
            float p = act_t / 0.32f;
            int wag = (int)(p * 8.0f);
            out->anim_frame_a = (wag & 1) ? 17u : 16u;
            out->body_x = JUMP_BASE_X + 2.5f * sinf(p * 8.0f * (float)M_PI);
            out->body_y = JUMP_BASE_Y + 3.0f;
            out->squash_x = 1.06f;
            out->squash_y = 0.92f;
        } else if (act_t < 0.66f) {
            eval_jump_hop(out, (act_t - 0.32f) / 0.34f, JUMP_BASE_X, JUMP_BASE_X - 20.0f, JUMP_BASE_Y, 32.0f, -1.0f);
        } else {
            eval_jump_hop(out, (act_t - 0.66f) / 0.34f, JUMP_BASE_X - 20.0f, JUMP_BASE_X, JUMP_BASE_Y, 28.0f, 1.0f);
        }
        out->silk_spin_active = 0u;
        out->sparkle = sinf(act_t * (float)M_PI);
        walk_amp = 0.85f;
        break;
    }

    case ACT_INTERACT_SHY: {
        /* Quick startled hop back -> tiny round coal-ball (F23) -> curious peek-a-boo (F24) -> hop back */
        if (act_t < 0.20f) {
            float p = act_t / 0.20f;
            float arc = sinf(p * (float)M_PI);
            out->air_height = 14.0f * arc;
            out->body_x = lerpf(JUMP_BASE_X, JUMP_BASE_X + 16.0f, smoothstep01(p));
            out->body_y = lerpf(JUMP_BASE_Y, JUMP_BASE_Y - 4.0f, p) - out->air_height;
            out->anim_frame_a = (p < 0.65f) ? 21u : 23u;
            out->squash_x = lerpf(1.0f, 0.85f, p);
            out->squash_y = lerpf(1.0f, 0.83f, p);
            shy_factor = p;
        } else if (act_t < 0.62f) {
            out->body_x = JUMP_BASE_X + 16.0f + sinf(act_t * 46.0f) * 1.4f;
            out->body_y = JUMP_BASE_Y - 4.0f;
            out->anim_frame_a = 23u;
            out->squash_x = 0.84f;
            out->squash_y = 0.82f;
            out->yaw_rad = -0.10f;
            shy_factor = 1.0f;
        } else if (act_t < 0.84f) {
            /* Adorable curious peek-a-boo head tilt (F24) */
            float p = (act_t - 0.62f) / 0.22f;
            float peek = sinf(p * (float)M_PI);
            out->body_x = JUMP_BASE_X + 16.0f;
            out->body_y = JUMP_BASE_Y - 4.0f - 2.0f * peek;
            out->anim_frame_a = 24u;
            out->squash_x = lerpf(0.84f, 0.98f, p);
            out->squash_y = lerpf(0.82f, 1.02f, p);
            out->yaw_rad = 0.24f * peek;
            shy_factor = 1.0f - p;
        } else {
            float p = (act_t - 0.84f) / 0.16f;
            float arc = sinf(p * (float)M_PI);
            out->air_height = 12.0f * arc;
            out->body_x = lerpf(JUMP_BASE_X + 16.0f, JUMP_BASE_X, smoothstep01(p));
            out->body_y = lerpf(JUMP_BASE_Y - 4.0f, JUMP_BASE_Y, p) - out->air_height;
            out->anim_frame_a = (p < 0.80f) ? 18u : 22u;
        }
        out->emote = SPIDER_EMOTE_SHY;
        out->emote_opa = (act_t < 0.72f) ? to_opa(sinf((act_t / 0.72f) * (float)M_PI)) : 0u;
        out->emote_dx = 22.0f;
        out->emote_dy = -26.0f + 2.5f * sinf(act_t * 10.0f);
        break;
    }

    case ACT_MIST: {
        /* Curious upward gaze at dewdrops (F2/F3) -> playful mid-air fur-shake hop (F19/F21) */
        if (act_t < 0.42f) {
            float p = act_t / 0.42f;
            float gaze = sinf(p * (float)M_PI);
            out->body_y = JUMP_BASE_Y - 1.5f * gaze;
            out->yaw_rad = 0.18f * gaze;
            out->anim_frame_a = (p < 0.5f) ? 2u : 3u;
        } else if (act_t < 0.78f) {
            float p = (act_t - 0.42f) / 0.36f;
            float hop = sinf(p * (float)M_PI);
            float shake = sinf(p * (float)M_PI * 8.0f);
            out->air_height = 18.0f * hop;
            out->body_x = JUMP_BASE_X + 4.5f * shake;
            out->body_y = JUMP_BASE_Y - out->air_height;
            out->yaw_rad = 0.20f * shake;
            out->anim_frame_a = (hop > 0.30f) ? ((shake >= 0.0f) ? 19u : 21u) : 22u;
            out->squash_x = 0.96f;
            out->squash_y = 1.06f;
        } else {
            float p = (act_t - 0.78f) / 0.22f;
            float sq = sinf(p * (float)M_PI);
            out->body_y = JUMP_BASE_Y + 2.5f * sq;
            out->squash_x = 1.0f + 0.08f * sq;
            out->squash_y = 1.0f - 0.08f * sq;
            out->anim_frame_a = 22u;
        }
        out->emote = SPIDER_EMOTE_DEW;
        out->emote_opa = to_opa(sinf(act_t * (float)M_PI));
        out->emote_dx = 20.0f;
        out->emote_dy = -30.0f - 6.0f * act_t;
        break;
    }

    case ACT_FEED_HUNT: {
        /* Authentic jumping-spider hunt: low crouch (F15) -> butt-wiggle lock-on (F16/F17) -> explosive aerial pounce! */
        out->show_feeder = true;
        out->is_prey_ball = false;
        float hop = (slot->feeder == FEEDER_CRICKET || slot->feeder == FEEDER_FRUIT_FLY)
                  ? fabsf(sinf(act_t * 15.0f)) * 12.0f
                  : 2.5f * sinf(act_t * 12.0f);
        float fx_start = JUMP_BASE_X - 70.0f;
        float fx_end   = JUMP_BASE_X - 24.0f;
        if (act_t < 0.64f) {
            float p = act_t / 0.64f;
            out->feeder_x = lerpf(fx_start, fx_end, p);
            out->feeder_y = JUMP_BASE_Y + 22.0f - hop;
            if (p < 0.35f) {
                /* Alert head-tilt spot + crouch */
                out->body_x = lerpf(JUMP_BASE_X + 14.0f, JUMP_BASE_X + 6.0f, p / 0.35f);
                out->body_y = JUMP_BASE_Y + 2.0f;
                out->yaw_rad = 0.14f;
                out->anim_frame_a = 15u;
            } else {
                /* Classic jumping-spider pre-pounce butt wiggle (F16/F17) */
                int wag = (int)(p * 18.0f);
                out->body_x = JUMP_BASE_X + 6.0f;
                out->body_y = JUMP_BASE_Y + 4.0f;
                out->squash_x = 1.08f;
                out->squash_y = 0.90f;
                out->anim_frame_a = (wag & 1) ? 17u : 16u;
            }
        } else {
            /* Explosive 30px unclipped aerial pounce right onto the bug! */
            float p = (act_t - 0.64f) / 0.36f;
            float arc = sinf(p * (float)M_PI);
            out->air_height = 30.0f * arc;
            out->feeder_x = fx_end;
            out->feeder_y = JUMP_BASE_Y + 20.0f;
            out->body_x = lerpf(JUMP_BASE_X + 6.0f, JUMP_BASE_X - 18.0f, smoothstep01(p));
            out->body_y = JUMP_BASE_Y + 4.0f - out->air_height;
            out->yaw_rad = -0.22f * arc;
            out->squash_x = 0.94f;
            out->squash_y = 1.09f;
            out->anim_frame_a = (p < 0.30f) ? 18u : ((p < 0.65f) ? 19u : ((p < 0.85f) ? 20u : 22u));
        }
        out->feeder_wobble = sinf(t_sec * 18.0f) * 2.0f;
        break;
    }

    case ACT_FEED_EAT: {
        /* Hugs prey cutely in front mittens with joyful little munch bounces (F25..F27) */
        static const uint8_t k_munch_seq[4] = { 25u, 26u, 27u, 26u };
        out->show_feeder = (act_t < 0.88f);
        out->is_prey_ball = false;
        int munch = (int)(act_t * 10.0f);
        float bounce = fabsf(sinf(act_t * (float)M_PI * 7.0f));
        out->body_x = JUMP_BASE_X + 4.0f * sinf(act_t * (float)M_PI * 3.0f);
        out->body_y = JUMP_BASE_Y - 5.0f * bounce;
        out->yaw_rad = 0.12f * sinf(act_t * (float)M_PI * 5.0f);
        out->squash_y = 0.96f + 0.08f * bounce;
        out->anim_frame_a = k_munch_seq[munch & 3];
        out->feeder_x = out->body_x - 10.0f;
        out->feeder_y = out->body_y + 18.0f;
        groom_phase = act_t * 16.0f;
        break;
    }

    case ACT_TRAVEL_DEPART: {
        /* Energetic 3-hop farewell off to the right */
        float seg = act_t * 3.0f;
        int idx = (int)seg;
        if (idx > 2) idx = 2;
        float u = seg - (float)idx;
        float x0 = JUMP_BASE_X + (float)idx * 42.0f;
        eval_jump_hop(out, u, x0, x0 + 42.0f, JUMP_BASE_Y, 24.0f, 1.0f);
        walk_amp = 1.0f;
        break;
    }

    case ACT_TRAVEL_AWAY:
        out->hide_spider = true;
        break;

    case ACT_TRAVEL_RETURN_WAIT: {
        /* Eager welcome-home mitten waves (F7..F9) + mini-hops */
        static const uint8_t k_ret_seq[4] = { 7u, 8u, 9u, 8u };
        float hop = fabsf(sinf(t_sec * 4.2f));
        out->body_y = JUMP_BASE_Y - 6.0f * hop;
        out->yaw_rad = 0.14f * sinf(t_sec * 3.5f);
        out->anim_frame_a = k_ret_seq[((int)(t_sec * 6.0f)) & 3];
        out->sparkle = 0.55f + 0.45f * sinf(t_sec * 3.5f);
        break;
    }

    default:
        break;
    }

    solve_legs_procedural(out, ctx->walk_phase, walk_amp, 0.0f, groom_phase, shy_factor);
}

static void eval_target_pose(spider_anim_ctx_t *ctx, const spider_slot_t *slot, spider_pose_t *out)
{
    if (slot->species == SPIDER_SPECIES_JUMPING && slot->stage != STAGE_EGG) {
        eval_jumping_pose(ctx, slot, out);
        return;
    }
    memset(out, 0, sizeof(*out));
    float t_sec = (float)ctx->total_ms * 0.001f;
    float act_t = (slot->activity_dur_ms > 0u)
                ? (float)slot->activity_ms / (float)slot->activity_dur_ms
                : 0.0f;
    if (act_t > 1.0f) act_t = 1.0f;

    out->body_x = BASE_X;
    out->body_y = BASE_Y;
    out->scale = stage_base_scale(slot->stage) * (1.0f + 0.016f * sinf(t_sec * 1.75f));
    out->squash_x = 1.0f;
    out->squash_y = 1.0f;
    out->silk_radius = 12.0f + (float)slot->silk * 0.28f;
    out->exuvia_x = 160.0f;
    out->exuvia_y = 186.0f;

    set_pingpong3(out, 0u, 1u, 2u, t_sec * 1.75f);

    float walk_amp = 0.0f;
    float curl_up = 0.0f;
    float groom_phase = 0.0f;
    float shy_factor = 0.0f;

    switch (slot->activity) {
    case ACT_IDLE:
        /* Calm, serene stationary breathing baseline (zero transform fast path) */
        out->body_x = BASE_X + 1.5f * sinf(t_sec * 0.45f);
        out->body_y = BASE_Y + 1.2f * sinf(t_sec * 1.75f);
        out->yaw_rad = 0.0f;
        out->squash_x = 1.0f;
        out->squash_y = 1.0f;
        break;

    case ACT_MIST: {
        /* 3-stage cool-mist crouch sip (F21) -> rapid wet-fur shake (F4/F7) -> refreshed stretch (F1) */
        if (act_t < 0.32f) {
            float p = smoothstep01(act_t / 0.32f);
            out->body_x = BASE_X;
            out->body_y = BASE_Y + 4.0f * p;
            out->squash_x = 1.0f + 0.08f * p;
            out->squash_y = 1.0f - 0.11f * p;
            out->anim_frame_a = 21u;
            out->anim_mix_opa = 0u;
        } else if (act_t < 0.76f) {
            float sp = (act_t - 0.32f) / 0.44f;
            float shake = sinf(sp * (float)M_PI * 10.0f);
            out->body_x = BASE_X + 6.0f * shake;
            out->body_y = BASE_Y - 2.0f;
            out->yaw_rad = 0.22f * shake;
            out->squash_x = 1.03f;
            out->squash_y = 1.02f;
            out->anim_frame_a = (shake >= 0.0f) ? 4u : 7u;
            out->anim_mix_opa = 0u;
        } else {
            float p = (act_t - 0.76f) / 0.24f;
            float arch = sinf(p * (float)M_PI);
            out->body_x = BASE_X;
            out->body_y = BASE_Y - 3.0f * arch;
            out->squash_x = 1.0f - 0.03f * arch;
            out->squash_y = 1.0f + 0.07f * arch;
            out->anim_frame_a = 1u;
            out->anim_mix_opa = 0u;
        }
        out->emote = SPIDER_EMOTE_DEW;
        out->emote_opa = (act_t > 0.30f) ? to_opa(sinf(((act_t - 0.30f) / 0.70f) * (float)M_PI)) : 0u;
        out->emote_dx = 26.0f;
        out->emote_dy = -38.0f - 6.0f * act_t;
        groom_phase = act_t * 14.0f;
        break;
    }

    case ACT_INTERACT_GROOM: {
        /* True-3D alternating two-paw cheek-washing (F9 -> F10 -> F11) + floating coral heart */
        static const uint8_t k_groom_seq[4] = { 9u, 10u, 11u, 10u };
        if (act_t < 0.82f) {
            int step = (int)(act_t * 12.0f);
            float rub = sinf(act_t * 12.0f * (float)M_PI);
            out->anim_frame_a = k_groom_seq[step & 3];
            out->anim_mix_opa = 0u;
            out->yaw_rad = 0.13f * rub;
            out->body_y = BASE_Y + 2.0f - 2.0f * fabsf(rub);
            out->squash_x = 0.96f;
            out->squash_y = 1.05f;
        } else {
            float hp = (act_t - 0.82f) / 0.18f;
            out->anim_frame_a = 1u;
            out->anim_mix_opa = 0u;
            out->body_y = BASE_Y - 5.0f * sinf(hp * (float)M_PI);
            out->squash_x = 1.04f;
            out->squash_y = 1.04f;
        }
        out->emote = SPIDER_EMOTE_HEART;
        out->emote_opa = to_opa(sinf(act_t * (float)M_PI));
        out->emote_dx = -22.0f + 4.0f * sinf(act_t * 9.0f);
        out->emote_dy = -44.0f - 14.0f * act_t;
        groom_phase = act_t * 20.0f;
        out->pitch = 0.22f * sinf(act_t * (float)M_PI);
        break;
    }

    case ACT_INTERACT_BUTT_RUB: {
        /* True-3D 170-deg turn-around rump-rubbing ("转身翘臀搓屁股", F12..F16) */
        static const uint8_t k_rub_seq[4] = { 14u, 15u, 16u, 15u };
        if (act_t < 0.08f) {
            out->anim_frame_a = 12u;
            out->anim_mix_opa = 0u;
            out->yaw_rad = 1.12f;
        } else if (act_t < 0.16f) {
            out->anim_frame_a = 13u;
            out->anim_mix_opa = 0u;
            out->yaw_rad = 2.24f;
        } else if (act_t < 0.84f) {
            float p = (act_t - 0.16f) / 0.68f;
            int step = (int)(p * 14.0f);
            out->anim_frame_a = k_rub_seq[step & 3];
            out->anim_mix_opa = 0u;
            out->body_x = BASE_X + 2.5f * sinf(p * 14.0f * (float)M_PI);
            out->body_y = BASE_Y + 1.0f;
            out->yaw_rad = 3.35f;
        } else if (act_t < 0.92f) {
            out->anim_frame_a = 13u;
            out->anim_mix_opa = 0u;
            out->yaw_rad = 2.24f;
        } else {
            out->anim_frame_a = 12u;
            out->anim_mix_opa = 0u;
            out->yaw_rad = 1.12f;
        }
        out->emote = SPIDER_EMOTE_HEART;
        out->emote_opa = (act_t > 0.18f && act_t < 0.82f)
                       ? to_opa(sinf(((act_t - 0.18f) / 0.64f) * (float)M_PI)) : 0u;
        out->emote_dx = -20.0f;
        out->emote_dy = -42.0f - 10.0f * act_t;
        groom_phase = act_t * 16.0f;
        break;
    }

    case ACT_INTERACT_THREAT: {
        /* True-3D dramatic foreleg threat rear ("高举前足威慑", F21 -> F22 -> F23 -> F1) */
        if (act_t < 0.16f) {
            out->anim_frame_a = 21u;
            out->anim_mix_opa = 0u;
            out->body_y = BASE_Y + 3.0f;
            out->pitch = -0.18f;
        } else if (act_t < 0.72f) {
            float p = (act_t - 0.16f) / 0.56f;
            out->anim_frame_a = 22u;
            out->anim_mix_opa = 0u;
            out->body_x = BASE_X + 3.0f * sinf(p * 4.0f * (float)M_PI);
            out->body_y = BASE_Y - 5.0f * sinf(p * (float)M_PI);
            out->pitch = 0.55f;
        } else if (act_t < 0.88f) {
            float p = (act_t - 0.72f) / 0.16f;
            out->anim_frame_a = 23u;
            out->anim_mix_opa = 0u;
            out->body_x = BASE_X - 8.0f * sinf(p * (float)M_PI);
            out->body_y = BASE_Y + 2.0f;
            out->pitch = -0.16f;
        } else {
            out->anim_frame_a = 1u;
            out->anim_mix_opa = 0u;
        }
        walk_amp = 0.60f;
        break;
    }

    case ACT_INTERACT_SILK: {
        /* 360-degree circular silk-mat spin dance (F17 -> F18 -> F19 -> F20) + growing mat */
        float env = sinf(act_t * (float)M_PI);
        float ang = act_t * 2.0f * (float)M_PI;
        int step = (int)(act_t * 8.0f);
        out->body_x = BASE_X + 15.0f * env * cosf(ang);
        out->body_y = BASE_Y + 9.0f * env * sinf(ang);
        out->yaw_rad = 0.42f * env * sinf(ang);
        out->anim_frame_a = (uint8_t)(17u + (step & 3));
        out->anim_mix_opa = 0u;
        out->squash_x = 1.03f;
        out->squash_y = 0.97f + 0.05f * fabsf(sinf(act_t * 14.0f * (float)M_PI));
        out->silk_spin_active = 1u;
        out->silk_radius = 22.0f + 20.0f * act_t;
        walk_amp = 0.75f;
        break;
    }

    case ACT_INTERACT_WALK: {
        /* Wide left-then-right habitat patrol with crisp 6-frame 3D gait (F3..F8) */
        float dx_dt = -cosf(act_t * 2.0f * (float)M_PI);
        float bob = fabsf(sinf(act_t * 14.0f * (float)M_PI));
        out->body_x = BASE_X - 30.0f * sinf(act_t * 2.0f * (float)M_PI);
        out->body_y = BASE_Y - 7.0f * sinf(act_t * 4.0f * (float)M_PI) - 2.0f * bob;
        out->yaw_rad = 0.24f * dx_dt;
        out->squash_x = 1.02f;
        out->squash_y = 0.98f + 0.04f * bob;
        set_step_walk_frame(out, act_t * 18.0f);
        walk_amp = 1.0f;
        break;
    }

    case ACT_INTERACT_SHY:
        /* 3-stage startled step-back -> compact round 3D fuzzy ball (F24) + sweat drop -> timid peek out */
        if (act_t < 0.18f) {
            float p = act_t / 0.18f;
            float s = smoothstep01(p);
            out->body_x = lerpf(BASE_X, BASE_X + 12.0f, s);
            out->body_y = lerpf(BASE_Y, BASE_Y - 10.0f, s) - 5.0f * sinf(p * (float)M_PI);
            out->anim_frame_a = (p < 0.45f) ? 2u : 24u;
            out->anim_mix_opa = 0u;
            out->squash_x = lerpf(1.04f, 0.85f, p);
            out->squash_y = lerpf(1.06f, 0.80f, p);
            out->yaw_rad = -0.14f * p;
            shy_factor = s;
        } else if (act_t < 0.78f) {
            float tr = sinf(act_t * 48.0f) * 1.4f;
            out->body_x = BASE_X + 12.0f + tr;
            out->body_y = BASE_Y - 10.0f;
            out->anim_frame_a = 24u;
            out->anim_mix_opa = 0u;
            out->squash_x = 0.84f;
            out->squash_y = 0.79f;
            out->yaw_rad = -0.14f;
            shy_factor = 1.0f;
        } else {
            float p = smoothstep01((act_t - 0.78f) / 0.22f);
            out->body_x = lerpf(BASE_X + 12.0f, BASE_X, p);
            out->body_y = lerpf(BASE_Y - 10.0f, BASE_Y, p);
            out->anim_frame_a = (p < 0.55f) ? 24u : 0u;
            out->anim_mix_opa = 0u;
            out->squash_x = lerpf(0.84f, 1.0f, p);
            out->squash_y = lerpf(0.79f, 1.0f, p);
            out->yaw_rad = lerpf(-0.14f, 0.0f, p);
            shy_factor = 1.0f - p;
        }
        out->sparkle = 0.0f;
        out->emote = SPIDER_EMOTE_SHY;
        out->emote_opa = (act_t < 0.82f) ? to_opa(sinf((act_t / 0.82f) * (float)M_PI)) : 0u;
        out->emote_dx = 26.0f;
        out->emote_dy = -32.0f + 3.0f * sinf(act_t * 10.0f);
        out->pitch = -0.18f * shy_factor;
        break;

    case ACT_FEED_HUNT: {
        out->show_feeder = true;
        out->is_prey_ball = false;
        float hop = (slot->feeder == FEEDER_CRICKET || slot->feeder == FEEDER_FRUIT_FLY)
                  ? fabsf(sinf(act_t * 15.0f)) * 14.0f
                  : 3.0f * sinf(act_t * 12.0f);
        float fx_start = BASE_X - 72.0f;
        float fx_end   = BASE_X - 24.0f;
        if (act_t < 0.62f) {
            float p = act_t / 0.62f;
            out->feeder_x = lerpf(fx_start, fx_end, p);
            out->feeder_y = BASE_Y + 34.0f - hop;
            set_step_walk_frame(out, p * 14.0f);
            if (slot->hunt_variant == 1) {
                /* Variant 2: dramatic true-3D rear-up threat pose (F22) before pounce */
                float rear = fabsf(sinf(p * (float)M_PI * 2.0f));
                out->body_x = BASE_X + 6.0f * (1.0f - p);
                out->body_y = BASE_Y - 8.0f * rear;
                out->anim_frame_a = (rear > 0.40f) ? 22u : 1u;
                out->anim_mix_opa = 0u;
                out->yaw_rad = -0.10f * rear;
                out->squash_y = 1.0f + 0.10f * rear;
                out->pitch = 0.55f * rear;
            } else if (slot->hunt_variant == 2) {
                /* Variant 3: wide curving flanking arc */
                out->body_x = lerpf(BASE_X + 22.0f, BASE_X - 4.0f, p);
                out->body_y = BASE_Y - 12.0f * sinf(p * (float)M_PI);
                out->yaw_rad = -0.18f * sinf(p * (float)M_PI);
                walk_amp = 0.95f;
            } else {
                /* Variant 1: low creeping stalk (F21/walk) */
                out->body_x = lerpf(BASE_X + 18.0f, BASE_X - 6.0f, p);
                out->body_y = BASE_Y + 3.0f * sinf(p * (float)M_PI);
                if (p > 0.72f) out->anim_frame_a = 21u;
                out->squash_x = 1.05f;
                out->squash_y = 0.94f;
                walk_amp = 0.75f;
            }
        } else {
            float p = (act_t - 0.62f) / 0.38f;
            float s = smoothstep01(p);
            out->feeder_x = fx_end;
            out->feeder_y = BASE_Y + 28.0f;
            out->body_x = lerpf(BASE_X + 2.0f, BASE_X - 14.0f, s);
            out->body_y = BASE_Y + 8.0f - 14.0f * sinf(p * (float)M_PI);
            out->anim_frame_a = (p < 0.70f) ? 23u : 10u;
            out->anim_mix_opa = 0u;
            out->yaw_rad = 0.14f * sinf(p * (float)M_PI);
            out->squash_x = 1.08f;
            walk_amp = 1.15f;
        }
        out->feeder_wobble = sinf(t_sec * 18.0f) * 2.5f;
        break;
    }

    case ACT_FEED_EAT: {
        out->show_feeder = (act_t < 0.88f);
        out->is_prey_ball = true;
        int munch = (int)(act_t * 10.0f);
        if (slot->eat_variant == 0) {
            /* Variant 1 ("进食① 埋头大口啃"): 3 eager downward chomps into jiggling bolus -> satisfied head-tilt savor + heart */
            if (act_t < 0.64f) {
                float u = fmodf((act_t / 0.64f) * 3.0f, 1.0f);
                float bite = sinf(u * (float)M_PI);
                if (u < 0.48f) {
                    out->body_x = BASE_X - 4.0f * bite;
                    out->body_y = BASE_Y + 4.5f * bite;
                    out->yaw_rad = -0.07f * bite;
                    out->squash_x = 1.0f + 0.08f * bite;
                    out->squash_y = 1.0f - 0.10f * bite;
                    out->anim_frame_a = 21u; /* crouch chomp */
                } else {
                    float lift = sinf(((u - 0.48f) / 0.52f) * (float)M_PI);
                    out->body_x = BASE_X - 1.5f;
                    out->body_y = BASE_Y - 2.5f * lift;
                    out->yaw_rad = 0.06f * lift;
                    out->squash_x = 0.98f;
                    out->squash_y = 1.04f;
                    out->anim_frame_a = 10u; /* double-paw mouth hug */
                }
                out->anim_mix_opa = 0u;
                out->feeder_x = BASE_X - 18.0f;
                out->feeder_y = BASE_Y + 22.0f + 1.5f * bite;
                out->feeder_wobble = sinf(u * 2.0f * (float)M_PI) * 3.0f;
                groom_phase = act_t * 18.0f;
            } else {
                static const uint8_t k_savor_seq[4] = { 9u, 10u, 11u, 10u };
                float p = (act_t - 0.64f) / 0.36f;
                int sstep = (int)(p * 6.0f);
                float sway = sinf(p * 4.0f * (float)M_PI);
                out->body_x = BASE_X + 2.0f * sway;
                out->body_y = BASE_Y - 3.5f * sinf(p * (float)M_PI);
                out->yaw_rad = 0.15f * sway;
                out->squash_x = 0.99f;
                out->squash_y = 1.03f;
                out->anim_frame_a = k_savor_seq[sstep & 3];
                out->anim_mix_opa = 0u;
                out->feeder_x = BASE_X - 18.0f;
                out->feeder_y = BASE_Y + 22.0f;
                out->feeder_wobble = 0.0f;
                out->emote = SPIDER_EMOTE_HEART;
                out->emote_opa = to_opa(sinf(p * (float)M_PI));
                out->emote_dx = -20.0f + 3.0f * sway;
                out->emote_dy = -42.0f - 12.0f * p;
                groom_phase = act_t * 16.0f;
            }
        } else if (slot->eat_variant == 1) {
            /* Variant 2 ("进食② 垫高抱球"): bouncy happy tippy-tappy munch (F9..F11) */
            static const uint8_t k_munch_seq[4] = { 9u, 10u, 11u, 10u };
            float bounce = fabsf(sinf(act_t * (float)M_PI * 6.0f));
            out->body_y = BASE_Y - 1.0f - 6.0f * bounce;
            out->anim_frame_a = k_munch_seq[munch & 3];
            out->anim_mix_opa = 0u;
            out->squash_y = 0.97f + 0.08f * bounce;
            out->feeder_x = out->body_x - 16.0f;
            out->feeder_y = out->body_y + 24.0f;
            groom_phase = act_t * 16.0f;
        } else {
            /* Variant 3 ("进食③ 快乐跺脚舞"): authentic tarantula tiptoe happy dance carrying snack in jaws */
            if (act_t < 0.72f) {
                float sway = sinf(act_t * 6.0f * (float)M_PI);
                float hop = fabsf(cosf(act_t * 6.0f * (float)M_PI));
                out->body_x = BASE_X + 6.5f * sway;
                out->body_y = BASE_Y - 4.0f * hop;
                out->yaw_rad = 0.16f * sway;
                out->squash_x = 1.0f - 0.04f * hop;
                out->squash_y = 1.0f + 0.06f * hop;
                set_step_walk_frame(out, act_t * 20.0f);
                walk_amp = 0.85f;
            } else {
                float p = (act_t - 0.72f) / 0.28f;
                float hop = sinf(p * (float)M_PI);
                out->body_x = BASE_X;
                out->body_y = BASE_Y - 6.0f * hop;
                out->yaw_rad = 0.08f * sinf(p * 2.0f * (float)M_PI);
                out->squash_x = 0.96f;
                out->squash_y = 1.0f + 0.07f * hop;
                out->anim_frame_a = 10u; /* celebratory double-paw snack pat */
                out->anim_mix_opa = 0u;
                groom_phase = act_t * 18.0f;
            }
            /* Carry the white silk snack ball tucked right under its chelicerae as it dances */
            out->feeder_x = out->body_x - 15.0f - 6.0f * out->yaw_rad;
            out->feeder_y = out->body_y + 20.0f;
            out->feeder_wobble = sinf(t_sec * 16.0f) * 1.5f;
            if (act_t > 0.45f) {
                float ep = (act_t - 0.45f) / 0.55f;
                out->emote = SPIDER_EMOTE_HEART;
                out->emote_opa = to_opa(sinf(ep * (float)M_PI));
                out->emote_dx = 20.0f + 3.0f * sinf(ep * 6.0f);
                out->emote_dy = -40.0f - 12.0f * ep;
            }
        }
        break;
    }

    case ACT_MOLT_PREP_NEST: {
        int step = (int)(act_t * 10.0f);
        float ang = act_t * (float)M_PI * 4.0f;
        out->body_x = BASE_X + 10.0f * cosf(ang);
        out->body_y = BASE_Y + 6.0f * sinf(ang);
        out->yaw_rad = 0.30f * sinf(ang);
        out->anim_frame_a = (uint8_t)(17u + (step & 3));
        out->anim_mix_opa = 0u;
        out->silk_spin_active = 1u;
        out->silk_radius = 28.0f + 14.0f * act_t;
        walk_amp = 0.85f;
        break;
    }

    case ACT_MOLT_ON_BACK:
        /* True-3D 90-deg roll (F25) -> 180-deg upside-down rhythmic leg flex (F26 <-> F27) */
        out->use_molt_sprites = true;
        out->roll_back = smoothstep01(act_t < 0.18f ? act_t / 0.18f : 1.0f);
        curl_up = out->roll_back * (0.85f + 0.15f * sinf(act_t * 10.0f));
        out->silk_radius = 42.0f;
        out->body_x = BASE_X;
        out->body_y = BASE_Y - 2.0f + 1.5f * sinf(act_t * 8.0f);
        if (act_t < 0.18f) {
            out->anim_frame_a = 25u;
            out->anim_mix_opa = 0u;
        } else {
            int flex = (int)((act_t - 0.18f) * 10.0f);
            out->anim_frame_a = (flex & 1) ? 27u : 26u;
            out->anim_mix_opa = 0u;
        }
        break;

    case ACT_MOLT_REVEAL:
        /* Newly molted spider upper-left side-by-side with complete translucent exuvia */
        out->show_exuvia = true;
        out->body_x = 88.0f;
        out->body_y = 148.0f;
        out->exuvia_x = 160.0f;
        out->exuvia_y = 186.0f;
        out->scale = 0.94f + 0.04f * sinf(act_t * (float)M_PI);
        out->sparkle = sinf(act_t * (float)M_PI);
        out->silk_radius = 42.0f;
        set_pingpong3(out, 0u, 1u, 10u, act_t * (float)M_PI * 2.0f);
        groom_phase = act_t * 8.0f;
        break;

    case ACT_TRAVEL_DEPART:
        /* Item-free stroll off into the forest */
        out->bag_alpha = 0.0f;
        out->bag_bob = 0.0f;
        out->body_x = lerpf(BASE_X, 248.0f, smoothstep01(act_t));
        out->body_y = lerpf(BASE_Y, BASE_Y - 14.0f, act_t);
        out->yaw_rad = 0.18f;
        set_step_walk_frame(out, act_t * 18.0f);
        walk_amp = 1.05f;
        break;

    case ACT_TRAVEL_AWAY:
        out->hide_spider = true;
        out->silk_radius = 18.0f;
        break;

    case ACT_TRAVEL_RETURN_WAIT:
        out->bag_alpha = 0.0f;
        out->bag_bob = 0.0f;
        out->sparkle = 0.55f + 0.45f * sinf(t_sec * 3.5f);
        set_pingpong3(out, 0u, 1u, 10u, t_sec * 3.2f);
        groom_phase = t_sec * 4.0f;
        break;

    default:
        break;
    }

    solve_legs_procedural(out, ctx->walk_phase, walk_amp, curl_up, groom_phase, shy_factor);
}

void tarantula_anim_init(spider_anim_ctx_t *ctx, const spider_slot_t *slot)
{
    if (!ctx || !slot) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->last_activity = slot->activity;
    eval_target_pose(ctx, slot, &ctx->current);
    ctx->blend_from = ctx->current;
}

void tarantula_anim_step(spider_anim_ctx_t *ctx, const spider_slot_t *slot, uint32_t dt_ms)
{
    if (!ctx || !slot) return;
    ctx->total_ms += dt_ms;
    ctx->walk_phase += (float)dt_ms * 0.014f;

    if (slot->activity != ctx->last_activity) {
        ctx->blend_from = ctx->current;
        ctx->blend_ms = 0;
        ctx->blend_dur_ms = BLEND_TRANSITION_MS;
        ctx->last_activity = slot->activity;
    }

    spider_pose_t target;
    eval_target_pose(ctx, slot, &target);

    if (ctx->blend_dur_ms > 0u && ctx->blend_ms < ctx->blend_dur_ms && !target.hide_spider) {
        ctx->blend_ms += dt_ms;
        float t = smoothstep01((float)ctx->blend_ms / (float)ctx->blend_dur_ms);
        const spider_pose_t *a = &ctx->blend_from;

        ctx->current = target;
        ctx->current.body_x = lerpf(a->body_x, target.body_x, t);
        ctx->current.body_y = lerpf(a->body_y, target.body_y, t);
        ctx->current.air_height = lerpf(a->air_height, target.air_height, t);
        ctx->current.yaw_rad = lerpf(a->yaw_rad, target.yaw_rad, t);
        ctx->current.pitch = lerpf(a->pitch, target.pitch, t);
        ctx->current.roll_back = lerpf(a->roll_back, target.roll_back, t);
        ctx->current.scale = lerpf(a->scale, target.scale, t);
        ctx->current.squash_x = lerpf(a->squash_x, target.squash_x, t);
        ctx->current.squash_y = lerpf(a->squash_y, target.squash_y, t);
        ctx->current.silk_radius = lerpf(a->silk_radius, target.silk_radius, t);
        ctx->current.bag_alpha = lerpf(a->bag_alpha, target.bag_alpha, t);
        ctx->current.prev_frame = a->anim_frame_a;
        ctx->current.prev_molt_sprites = a->use_molt_sprites;
        ctx->current.transition_opa = (a->use_molt_sprites != target.use_molt_sprites)
                                    ? to_opa(1.0f - t) : 0u;

        for (int i = 0; i < SPIDER_LEG_COUNT; ++i) {
            ctx->current.legs[i].coxa.x = lerpf(a->legs[i].coxa.x, target.legs[i].coxa.x, t);
            ctx->current.legs[i].coxa.y = lerpf(a->legs[i].coxa.y, target.legs[i].coxa.y, t);
            ctx->current.legs[i].knee.x = lerpf(a->legs[i].knee.x, target.legs[i].knee.x, t);
            ctx->current.legs[i].knee.y = lerpf(a->legs[i].knee.y, target.legs[i].knee.y, t);
            ctx->current.legs[i].tip.x  = lerpf(a->legs[i].tip.x,  target.legs[i].tip.x,  t);
            ctx->current.legs[i].tip.y  = lerpf(a->legs[i].tip.y,  target.legs[i].tip.y,  t);
        }
        for (int j = 0; j < SPIDER_PALP_COUNT; ++j) {
            ctx->current.palps[j].coxa.x = lerpf(a->palps[j].coxa.x, target.palps[j].coxa.x, t);
            ctx->current.palps[j].coxa.y = lerpf(a->palps[j].coxa.y, target.palps[j].coxa.y, t);
            ctx->current.palps[j].knee.x = lerpf(a->palps[j].knee.x, target.palps[j].knee.x, t);
            ctx->current.palps[j].knee.y = lerpf(a->palps[j].knee.y, target.palps[j].knee.y, t);
            ctx->current.palps[j].tip.x  = lerpf(a->palps[j].tip.x,  target.palps[j].tip.x,  t);
            ctx->current.palps[j].tip.y  = lerpf(a->palps[j].tip.y,  target.palps[j].tip.y,  t);
        }
    } else {
        ctx->current = target;
        ctx->current.transition_opa = 0u;
        ctx->blend_dur_ms = 0u;
    }
}
