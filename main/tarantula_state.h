#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TARANTULA_SLOT_COUNT            4
#define TARANTULA_FEEDER_COUNT          4
#define TARANTULA_TREASURE_COUNT        48
#define TARANTULA_TREASURE_COUNT_LEGACY 24
#define TARANTULA_DEST_COUNT            12
#define TARANTULA_WEATHER_COUNT         8
#define TARANTULA_SPECIES_ANY           0xFFu

typedef enum {
    SPIDER_SPECIES_PINKTOE = 0, // 安的列斯粉趾 (Caribena versicolor)
    SPIDER_SPECIES_REDKNEE,     // 墨西哥红膝 (Brachypelma hamorii)
    SPIDER_SPECIES_GBB,         // 绿瓶蓝 (Chromatopelma cyaneopubescens)
    SPIDER_SPECIES_JUMPING,     // 黑丝绒跳蛛 (Phidippus audax)
    SPIDER_SPECIES_COUNT,
} spider_species_t;

typedef enum {
    STAGE_EGG = 0,              // 神秘卵囊
    STAGE_SLING,                // 1蜕幼蛛
    STAGE_JUVENILE,             // 2蜕亚成体
    STAGE_ADULT,                // 3+蜕成体（已揭晓品种）
} spider_stage_t;

typedef enum {
    PERSONALITY_DOCILE = 0,     // 温顺
    PERSONALITY_GLUTTON,        // 贪吃
    PERSONALITY_CURIOUS,        // 好奇
    PERSONALITY_SHY,            // 害羞
} spider_personality_t;

typedef enum {
    FEEDER_FRUIT_FLY = 0,       // 果蝇
    FEEDER_DUBIA,               // 杜比亚
    FEEDER_MEALWORM,            // 面包虫
    FEEDER_CRICKET,             // 蟋蟀
} feeder_type_t;

typedef enum {
    TRAVEL_DUR_5M = 0,          // 5 分钟番茄远行 (300s)
    TRAVEL_DUR_10M,             // 10 分钟番茄远行 (600s)
    TRAVEL_DUR_15M,             // 15 分钟番茄远行 (900s)
    TRAVEL_DUR_20M,             // 20 分钟番茄远行 (1200s)
    TRAVEL_DUR_COUNT,
} travel_pack_t;

typedef enum {
    TREASURE_COMMON = 0,        // 普通 ★
    TREASURE_RARE,              // 稀有 ★★
    TREASURE_LEGENDARY,         // 传说 ★★★
} treasure_rarity_t;

typedef enum {
    ACT_IDLE = 0,
    ACT_FEED_HUNT,
    ACT_FEED_EAT,
    ACT_MIST,
    ACT_INTERACT_GROOM,
    ACT_INTERACT_SILK,
    ACT_INTERACT_WALK,
    ACT_INTERACT_SHY,
    ACT_INTERACT_BUTT_RUB,
    ACT_INTERACT_THREAT,
    ACT_MOLT_PREP_NEST,
    ACT_MOLT_ON_BACK,
    ACT_MOLT_REVEAL,
    ACT_TRAVEL_DEPART,
    ACT_TRAVEL_AWAY,
    ACT_TRAVEL_RETURN_WAIT,
} spider_activity_t;

typedef enum {
    WEATHER_CLEAR = 0,
    WEATHER_CLOUDY,
    WEATHER_FOG,
    WEATHER_WINDY,
    WEATHER_DRIZZLE,
    WEATHER_RAIN,
    WEATHER_THUNDER,
    WEATHER_SNOW,
} weather_kind_t;

typedef enum {
    DAY_DAWN = 0,
    DAY_NOON,
    DAY_DUSK,
    DAY_NIGHT,
} day_phase_t;

typedef enum {
    SEASON_SPRING = 0,
    SEASON_SUMMER,
    SEASON_AUTUMN,
    SEASON_WINTER,
} season_kind_t;

typedef enum {
    SCREEN_TIMEOUT_1MIN = 0,
    SCREEN_TIMEOUT_3MIN,
    SCREEN_TIMEOUT_ALWAYS,
} screen_timeout_mode_t;

typedef struct {
    uint8_t species;            // spider_species_t
    uint8_t stage;              // spider_stage_t
    uint8_t personality;        // spider_personality_t
    uint8_t molt_count;         // 0=egg, 1=sling, 2=juvenile, 3+=adult
    uint8_t revealed;           // 1 once adult molt reveals true species
    uint8_t hunger;             // 0..100
    uint8_t humidity;           // 0..100
    uint8_t silk;               // 0..100
    uint8_t molt_progress;      // 0..100
    uint8_t mood;               // 0..100
    int8_t  ornament_id;        // -1 none, else 0..47 displayed treasure
    uint8_t activity;           // spider_activity_t
    uint8_t feeder;             // feeder_type_t
    uint8_t hunt_variant;       // 0..2
    uint8_t eat_variant;        // 0..2
    uint8_t travel_pack;        // travel_pack_t
    uint8_t pending_dest;       // 0..11
    uint8_t pending_note;       // 0..2
    uint8_t pending_treasure;   // 0..47
    uint8_t resumed_poweroff;   // 1 if travel paused across power-off
    uint32_t activity_ms;       // elapsed in current animation activity
    uint32_t activity_dur_ms;   // duration of current activity (0=indefinite)
    uint32_t travel_total_sec;
    uint32_t travel_elapsed_sec;
    int64_t  depart_unix_ts;    // 0 if departed without SNTP
    uint32_t trip_count;
    uint32_t auto_idle_sec;
    uint32_t feed_count;
} spider_slot_t;

typedef struct {
    uint8_t active_slot;
    uint8_t first_boot_done;
    uint8_t screen_timeout_mode; // screen_timeout_mode_t
    uint8_t brightness_level;    // 0=30%, 1=60%, 2=90%
    uint8_t sound_enabled;       // 0=off, 1=soft
    uint8_t weather;             // weather_kind_t
    int8_t  temperature_c;
    uint8_t weather_synced;
    uint8_t time_synced;
    uint8_t month;               // 1..12
    uint8_t hour;                // 0..23
    uint8_t minute;              // 0..59
    uint8_t sec_in_min;          // 0..59
    uint8_t codex_ever_mask;     // bitmask of species ever revealed
    uint64_t owned_treasures_mask;
    uint16_t treasure_counts[TARANTULA_TREASURE_COUNT];
    uint32_t rng_state;
    uint32_t save_seq;
    spider_slot_t slots[TARANTULA_SLOT_COUNT];
} tarantula_world_t;

typedef struct {
    uint8_t dest_id;
    uint8_t treasure_id;
    uint8_t rarity;
    uint8_t is_new_treasure;
    uint8_t resumed_after_poweroff;
    uint8_t note_variant;
} travel_return_report_t;

typedef struct {
    const char *name;
    const char *habitat_name;
    const char *scientific_name;
    uint32_t leg_rgb;
    uint32_t carapace_rgb;
    uint32_t abdomen_rgb;
    uint32_t accent_rgb;
} species_meta_t;

typedef struct {
    const char *name;
    const char *rarity_label;
    uint8_t rarity;
    uint8_t favored_species;    // 0..3 spider_species_t, 0xFF general forest
    uint32_t tint_rgb;
} treasure_meta_t;

#define TARANTULA_SAVE_MAGIC      0x54524E38UL /* "TRN8" */
#define TARANTULA_SAVE_VERSION    5u
#define TARANTULA_SAVE_VERSION_V4 4u
#define TARANTULA_SAVE_VERSION_V3 3u

typedef struct {
    uint8_t active_slot;
    uint8_t first_boot_done;
    uint8_t screen_timeout_mode;
    uint8_t brightness_level;
    uint8_t sound_enabled;
    uint8_t weather;
    int8_t  temperature_c;
    uint8_t weather_synced;
    uint8_t time_synced;
    uint8_t month;
    uint8_t hour;
    uint8_t minute;
    uint8_t sec_in_min;
    uint8_t codex_ever_mask;
    uint32_t owned_treasures_mask;
    uint16_t treasure_counts[TARANTULA_TREASURE_COUNT_LEGACY];
    uint32_t rng_state;
    uint32_t save_seq;
    spider_slot_t slots[3];
} tarantula_world_v3_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_size;
    uint32_t seq;
    tarantula_world_v3_t world;
    uint32_t crc32;
} tarantula_save_blob_v3_t;

typedef struct {
    uint8_t active_slot;
    uint8_t first_boot_done;
    uint8_t screen_timeout_mode;
    uint8_t brightness_level;
    uint8_t sound_enabled;
    uint8_t weather;
    int8_t  temperature_c;
    uint8_t weather_synced;
    uint8_t time_synced;
    uint8_t month;
    uint8_t hour;
    uint8_t minute;
    uint8_t sec_in_min;
    uint8_t codex_ever_mask;
    uint32_t owned_treasures_mask;
    uint16_t treasure_counts[TARANTULA_TREASURE_COUNT_LEGACY];
    uint32_t rng_state;
    uint32_t save_seq;
    spider_slot_t slots[TARANTULA_SLOT_COUNT];
} tarantula_world_v4_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_size;
    uint32_t seq;
    tarantula_world_v4_t world;
    uint32_t crc32;
} tarantula_save_blob_v4_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_size;
    uint32_t seq;
    tarantula_world_t world;
    uint32_t crc32;
} tarantula_save_blob_t;

void tarantula_world_init(tarantula_world_t *w, uint32_t seed);
uint32_t tarantula_rng_next(tarantula_world_t *w);
uint32_t tarantula_rng_range(tarantula_world_t *w, uint32_t lo, uint32_t hi_inclusive);

bool tarantula_hatch_slot(tarantula_world_t *w, uint8_t slot_idx);
bool tarantula_feed_slot(tarantula_world_t *w, uint8_t slot_idx, feeder_type_t feeder);
bool tarantula_mist_slot(tarantula_world_t *w, uint8_t slot_idx);
bool tarantula_interact_slot(tarantula_world_t *w, uint8_t slot_idx);
bool tarantula_can_molt_now(const spider_slot_t *s);
bool tarantula_trigger_molt(tarantula_world_t *w, uint8_t slot_idx);
bool tarantula_depart_travel(tarantula_world_t *w, uint8_t slot_idx, travel_pack_t pack, int64_t now_unix);
uint32_t tarantula_travel_duration_sec(travel_pack_t dur_opt);
bool tarantula_claim_travel_return(tarantula_world_t *w, uint8_t slot_idx, travel_return_report_t *out_report);
bool tarantula_set_ornament(tarantula_world_t *w, uint8_t slot_idx, int8_t treasure_id);
int  tarantula_find_next_home_slot(const tarantula_world_t *w, uint8_t from_slot);

void tarantula_step_anim_ms(tarantula_world_t *w, uint32_t dt_ms);
void tarantula_tick_1s(tarantula_world_t *w, int64_t now_unix);
void tarantula_reconcile_poweroff(tarantula_world_t *w, bool has_valid_time, int64_t now_unix);
void tarantula_on_sntp_synced(tarantula_world_t *w, int64_t now_unix, uint8_t month, uint8_t hour, uint8_t minute);

day_phase_t tarantula_get_day_phase(const tarantula_world_t *w);
season_kind_t tarantula_get_season(const tarantula_world_t *w);
bool tarantula_is_frost_only(const tarantula_world_t *w);

const species_meta_t *tarantula_species_meta(spider_species_t sp);
const char *tarantula_habitat_name(uint8_t slot_idx);
const char *tarantula_stage_name(const spider_slot_t *slot);
const char *tarantula_personality_name(spider_personality_t p);
const char *tarantula_feeder_name(feeder_type_t f);
uint8_t tarantula_feeder_hunger_gain(feeder_type_t f);
uint8_t tarantula_feeder_mood_gain(feeder_type_t f);
const char *tarantula_pack_name(travel_pack_t p);
const treasure_meta_t *tarantula_treasure_meta(uint8_t treasure_id);
const char *tarantula_destination_name(uint8_t dest_id);
const char *tarantula_travel_note(uint8_t dest_id, uint8_t note_variant);
const char *tarantula_weather_name(weather_kind_t wk);
uint8_t tarantula_owned_treasure_count(const tarantula_world_t *w);
uint8_t tarantula_revealed_species_count(const tarantula_world_t *w);

uint32_t tarantula_crc32(const void *data, size_t len);
void tarantula_save_encode(const tarantula_world_t *w, tarantula_save_blob_t *out_blob);
bool tarantula_save_validate(const tarantula_save_blob_t *blob);
bool tarantula_save_decode_any(const void *raw, size_t raw_len,
                               tarantula_world_t *out_world, uint32_t *out_seq);
bool tarantula_save_select_best(const tarantula_save_blob_t *a, bool a_valid_read,
                                const tarantula_save_blob_t *b, bool b_valid_read,
                                tarantula_world_t *out_world);
bool tarantula_save_select_best_raw(const void *a_raw, size_t a_len,
                                    const void *b_raw, size_t b_len,
                                    tarantula_world_t *out_world);

#ifdef __cplusplus
}
#endif
