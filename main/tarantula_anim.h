#pragma once

#include "tarantula_state.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPIDER_LEG_COUNT  8
#define SPIDER_PALP_COUNT 2

typedef enum {
    SPIDER_EMOTE_NONE = 0,
    SPIDER_EMOTE_HEART,   // Grooming happy heart + sparkle
    SPIDER_EMOTE_SHY,     // Shy sweat-drop + rosy blush
    SPIDER_EMOTE_DEW,     // Mist refreshed dewdrop sparkle
} spider_emote_t;

typedef struct {
    float x;
    float y;
} anim_pt_t;

typedef struct {
    anim_pt_t coxa;
    anim_pt_t knee;
    anim_pt_t tip;
    float lift;         // 0=grounded, >0 lifted off bark
} spider_leg_pose_t;

typedef struct {
    float body_x;       // center in 240x320 screen coordinates
    float body_y;
    float air_height;   // >0 height above ground during jumping spider leaps
    float yaw_rad;      // 0=neutral, +clockwise tilt/turn, -counter-clockwise
    float pitch;        // body tilt / rearing
    float roll_back;    // 0=upright, 1=upside down molting
    float scale;        // stage & breathing scale
    float squash_x;     // 1.0=normal width, anisotropic squash/stretch X
    float squash_y;     // 1.0=normal height, anisotropic squash/stretch Y
    float silk_radius;  // 0..42px silk mat radius
    float bag_alpha;    // 0..1 backpack visibility
    float bag_bob;      // vertical bounce while walking with pack
    float sparkle;      // 0..1 molt/return glow intensity
    uint8_t emote;      // spider_emote_t floating action emote
    uint8_t emote_opa;  // 0..255 emote alpha
    float emote_dx;     // emote offset from body_x
    float emote_dy;     // emote offset from body_y
    uint8_t silk_spin_active; // 1 when emitting trailing spinneret silk strands
    bool  hide_spider;  // true when away on travel
    bool  show_exuvia;  // true on molt reveal frame
    float exuvia_x;
    float exuvia_y;
    bool  show_feeder;
    bool  is_prey_ball; // true during ACT_FEED_EAT (white silk bolus)
    float feeder_x;
    float feeder_y;
    float feeder_wobble;
    uint8_t anim_frame_a;     // primary colored-pencil sprite frame index
    uint8_t anim_frame_b;     // secondary frame blended on top for 60fps smoothness
    uint8_t anim_mix_opa;     // 0..255 blend alpha of anim_frame_b over anim_frame_a
    bool    use_molt_sprites; // true when upside-down molting sprite bank is active
    uint8_t prev_frame;       // outgoing state frame during 420ms transition
    bool    prev_molt_sprites;
    uint8_t transition_opa;   // 0..255 residual alpha of outgoing state sprite
    spider_leg_pose_t legs[SPIDER_LEG_COUNT];
    spider_leg_pose_t palps[SPIDER_PALP_COUNT];
} spider_pose_t;

typedef struct {
    uint8_t last_activity;
    uint32_t total_ms;
    uint32_t blend_ms;
    uint32_t blend_dur_ms;
    spider_pose_t blend_from;
    spider_pose_t current;
    float walk_phase;
    float target_x;
    float target_y;
} spider_anim_ctx_t;

void tarantula_anim_init(spider_anim_ctx_t *ctx, const spider_slot_t *slot);
void tarantula_anim_step(spider_anim_ctx_t *ctx, const spider_slot_t *slot, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif
