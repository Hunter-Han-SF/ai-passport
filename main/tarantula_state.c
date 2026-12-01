#include "tarantula_state.h"

#include <string.h>

#define HUNT_DURATION_MS        2600u
#define EAT_DURATION_MS         3400u
#define MIST_DURATION_MS        2200u
#define INTERACT_DURATION_MS    2400u
#define MOLT_NEST_DURATION_MS   2600u
#define MOLT_BACK_DURATION_MS   3400u
#define MOLT_REVEAL_DURATION_MS 3400u
#define TRAVEL_DEPART_MS        2400u
#define AUTO_TRAVEL_IDLE_SEC    180u

static uint8_t clamp_u8(int v, int lo, int hi)
{
    if (v < lo) return (uint8_t)lo;
    if (v > hi) return (uint8_t)hi;
    return (uint8_t)v;
}

uint32_t tarantula_rng_next(tarantula_world_t *w)
{
    uint32_t x = w->rng_state;
    if (x == 0u) x = 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    w->rng_state = x;
    return x;
}

uint32_t tarantula_rng_range(tarantula_world_t *w, uint32_t lo, uint32_t hi_inclusive)
{
    if (hi_inclusive <= lo) return lo;
    uint32_t span = hi_inclusive - lo + 1u;
    return lo + (tarantula_rng_next(w) % span);
}

static const species_meta_t s_species_meta[SPIDER_SPECIES_COUNT] = {
    [SPIDER_SPECIES_PINKTOE] = {
        .name = "安的列斯粉趾",
        .habitat_name = "树冠苔枝",
        .scientific_name = "Caribena versicolor",
        .leg_rgb = 0x6E84A8u,
        .carapace_rgb = 0x4A968Au,
        .abdomen_rgb = 0x9D6E96u,
        .accent_rgb = 0xEA8FA2u,
    },
    [SPIDER_SPECIES_REDKNEE] = {
        .name = "墨西哥红膝",
        .habitat_name = "暖沙树洞",
        .scientific_name = "Brachypelma hamorii",
        .leg_rgb = 0x483830u,
        .carapace_rgb = 0x3D2E27u,
        .abdomen_rgb = 0x4E3C33u,
        .accent_rgb = 0xE66F36u,
    },
    [SPIDER_SPECIES_GBB] = {
        .name = "绿瓶蓝",
        .habitat_name = "枯藤丝谷",
        .scientific_name = "Chromatopelma cyaneopubescens",
        .leg_rgb = 0x2F5FA8u,
        .carapace_rgb = 0x2F8B7Eu,
        .abdomen_rgb = 0xDC6B24u,
        .accent_rgb = 0x52C4B0u,
    },
    [SPIDER_SPECIES_JUMPING] = {
        .name = "黑丝绒跳蛛",
        .habitat_name = "露珠蕨叶",
        .scientific_name = "Phidippus audax",
        .leg_rgb = 0x26262Au,
        .carapace_rgb = 0x1E1F24u,
        .abdomen_rgb = 0x1A1B20u,
        .accent_rgb = 0x4EC498u,
    },
};

static const char *const s_habitat_names[TARANTULA_SLOT_COUNT] = {
    "树冠苔枝",
    "暖沙树洞",
    "枯藤丝谷",
    "露珠蕨叶",
};

static const char *const s_personality_names[4] = {
    "温顺",
    "贪吃",
    "好奇",
    "害羞",
};

static const char *const s_feeder_names[TARANTULA_FEEDER_COUNT] = {
    "果蝇",
    "杜比亚",
    "面包虫",
    "蟋蟀",
};

static const char *const s_pack_names[TRAVEL_DUR_COUNT] = {
    "5分钟",
    "10分钟",
    "15分钟",
    "20分钟",
};

static const uint8_t s_feeder_hunger_gain[TARANTULA_FEEDER_COUNT] = { 18, 28, 24, 26 };
static const uint8_t s_feeder_molt_gain[TARANTULA_FEEDER_COUNT]   = { 25, 34, 40, 34 };
static const uint8_t s_feeder_mood_gain[TARANTULA_FEEDER_COUNT]   = {  8, 10,  9, 15 };

static const treasure_meta_t s_treasures[TARANTULA_TREASURE_COUNT] = {
    /* Classic Woodland Chapter 1 (0..23): preserved IDs for lossless save compatibility */
    /* Common (0..9) */
    { "露珠琥珀",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0xE8B954u },
    { "松针书签",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x6BA368u },
    { "干苔小帽",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x88AF6Au },
    { "橡果铃铛",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0xB67D4Bu },
    { "萤光菌片",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x7AD9B8u },
    { "白桦树皮卷", "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0xDFCFAEu },
    { "风铃草籽",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x9888CCu },
    { "溪流鹅卵石", "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x92A2A8u },
    { "薄荷干叶",   "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0x6DC098u },
    { "月光蛛丝球", "★ 普通",   TREASURE_COMMON,    TARANTULA_SPECIES_ANY,  0xECE8E2u },
    /* Rare (10..18) */
    { "银杏金扇",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xF0C042u },
    { "琉璃蝉蜕",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0x7CC8D4u },
    { "红枫蜡印",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xD95944u },
    { "紫晶碎石",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xA86ED6u },
    { "星屑松果",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xA4764Cu },
    { "蜂蜡微章",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xE4A83Cu },
    { "蓝羽微翎",   "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0x5C98DCu },
    { "古藤年轮片", "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0x946E4Au },
    { "珍珠贝壳扣", "★★ 稀有",  TREASURE_RARE,      TARANTULA_SPECIES_ANY,  0xE8D8CCu },
    /* Legendary (19..23) */
    { "秘境晨曦泪", "★★★ 传说", TREASURE_LEGENDARY, TARANTULA_SPECIES_ANY,  0xF7D774u },
    { "翡翠甲虫壳", "★★★ 传说", TREASURE_LEGENDARY, TARANTULA_SPECIES_ANY,  0x38B884u },
    { "千年树心珀", "★★★ 传说", TREASURE_LEGENDARY, TARANTULA_SPECIES_ANY,  0xE67E30u },
    { "彩虹丝绒茧", "★★★ 传说", TREASURE_LEGENDARY, TARANTULA_SPECIES_ANY,  0xE882B4u },
    { "星夜怀表盖", "★★★ 传说", TREASURE_LEGENDARY, TARANTULA_SPECIES_ANY,  0x6B84C8u },

    /* Page 5 (24..29): Canopy Rainforest — Pinktoe favored */
    { "凤梨花萼",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_PINKTOE, 0xE87A96u },
    { "气生兰根",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_PINKTOE, 0x8CC47Eu },
    { "雨林藤环",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_PINKTOE, 0x6EA468u },
    { "紫霞蝶翼",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_PINKTOE, 0xB47EE0u },
    { "树蛙露杯",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_PINKTOE, 0x5EC8A8u },
    { "绯羽冠冕",   "★★★ 传说", TREASURE_LEGENDARY, SPIDER_SPECIES_PINKTOE, 0xF284A8u },

    /* Page 6 (30..35): Warm Burrow — Redknee favored */
    { "红陶砂砾",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_REDKNEE, 0xD47848u },
    { "仙人掌刺",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_REDKNEE, 0x8EB462u },
    { "枯木树瘤",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_REDKNEE, 0x9E7248u },
    { "曜石碎片",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_REDKNEE, 0x585E78u },
    { "金沙蜥鳞",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_REDKNEE, 0xE89A3Cu },
    { "烈阳图腾币", "★★★ 传说", TREASURE_LEGENDARY, SPIDER_SPECIES_REDKNEE, 0xF2A838u },

    /* Page 7 (36..41): Dry Vine Silk Valley — GBB favored */
    { "蓝蓟干花",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_GBB,     0x5A88D6u },
    { "荆棘丝梭",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_GBB,     0xA68662u },
    { "风化螺壳",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_GBB,     0xD8C6ACu },
    { "青金石粒",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_GBB,     0x386EC8u },
    { "琥珀丝坠",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_GBB,     0xE27A2Eu },
    { "孔雀蓝晶簇", "★★★ 传说", TREASURE_LEGENDARY, SPIDER_SPECIES_GBB,     0x34B8B0u },

    /* Page 8 (42..47): Sunlit Dewy Fern — Black Velvet Jumping Spider favored */
    { "四叶酢浆",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_JUMPING, 0x68B86Cu },
    { "蒲公英伞",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_JUMPING, 0xEEEAE0u },
    { "野莓干果",   "★ 普通",   TREASURE_COMMON,    SPIDER_SPECIES_JUMPING, 0xD45264u },
    { "瓢虫红壳",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_JUMPING, 0xE04E44u },
    { "朝露棱镜",   "★★ 稀有",  TREASURE_RARE,      SPIDER_SPECIES_JUMPING, 0x84D2ECu },
    { "森之精灵铃", "★★★ 传说", TREASURE_LEGENDARY, SPIDER_SPECIES_JUMPING, 0xF4D068u },
};

static const char *const s_dest_names[TARANTULA_DEST_COUNT] = {
    "雾凇苔溪",
    "琥珀松林",
    "月光菌谷",
    "暖风沙丘",
    "晨露蕨桥",
    "古橡树冠",
    "萤火幽涧",
    "风铃花坡",
    "红叶岩隙",
    "白桦丝桥",
    "秘泉石阶",
    "星尘竹径",
};

static const char *const s_travel_notes[TARANTULA_DEST_COUNT][3] = {
    { "踩着湿润苔藓听见冰晶融化。", "在溪畔鹅卵石缝里晒了会儿背。", "帮迷路的小甲虫指了回家的方向。" },
    { "松脂香飘得很远，顺着树皮慢悠悠溜达。", "在一朵落下的松果旁打了个小盹。", "把八只绒爪伸进松针毯里踩软绵绵。" },
    { "蓝色萤菌把小路照得亮晶晶的。", "绕着蘑菇伞转了三圈留下丝线记号。", "发现了一块特别光滑的苔石。" },
    { "沙砾暖洋洋的，趴着搓了半天前足。", "迎着暖风把沙丘顶当成了滑梯。", "遇见两只躲在阴影里的沙甲。" },
    { "蕨叶上的露珠比我的眼睛还圆。", "拉了一条细丝荡过两片大蕨叶。", "风一吹整座叶桥轻轻晃悠着。" },
    { "爬上高高的树冠看见整片林海。", "老树皮的裂纹里藏着好多有趣气味。", "坐在树杈上晃着触肢看了会儿云。" },
    { "夜晚的萤火虫绕着我跳起圆圈舞。", "静静听着山涧水流声梳洗绒毛。", "捡到一点带着微光的森林小礼物。" },
    { "蓝色风铃花被山风吹得叮当轻响。", "在一朵倒垂的花铃里躲了阵微风。", "花瓣落下时差点盖住我的小脑袋。" },
    { "红叶铺了厚厚一层，走起来沙沙响。", "顺着暖和的岩缝钻进去探险。", "在红叶堆里滚成一团又弹了起来。" },
    { "沿着银白树干搭了一小段丝绒便桥。", "白桦皮卷起来像个现成的小帐篷。", "对着风里飘来的蒲公英伸爪接住。" },
    { "泉水边的雾气让湿度刚刚好。", "青苔石阶一级一级很好爬。", "看见水面上漂着几片嫩绿小叶。" },
    { "星光漏过竹叶洒在地面像碎银。", "竹节上干爽又凉快，特别舒服。", "带回了路上最喜欢的一件小宝贝！" },
};

static const char *const s_weather_names[TARANTULA_WEATHER_COUNT] = {
    "晴", "多云", "雾", "微风", "细雨", "阵雨", "雷雨", "降雪",
};

static void slot_reset_egg(tarantula_world_t *w, uint8_t idx, uint8_t species)
{
    spider_slot_t *s = &w->slots[idx];
    memset(s, 0, sizeof(*s));
    s->species = species;
    s->stage = STAGE_EGG;
    s->personality = (uint8_t)(tarantula_rng_next(w) % 4u);
    s->molt_count = 0;
    s->revealed = 0;
    s->hunger = 72;
    s->humidity = 68;
    s->silk = 30;
    s->molt_progress = 0;
    s->mood = 78;
    s->ornament_id = -1;
    s->activity = ACT_IDLE;
}

static void slot_init_jumping_adult(tarantula_world_t *w, uint8_t idx)
{
    spider_slot_t *s = &w->slots[idx];
    memset(s, 0, sizeof(*s));
    s->species = SPIDER_SPECIES_JUMPING;
    s->stage = STAGE_ADULT;
    s->personality = PERSONALITY_CURIOUS;
    s->molt_count = 3u;
    s->revealed = 1u;
    s->hunger = 82u;
    s->humidity = 78u;
    s->silk = 45u;
    s->molt_progress = 100u;
    s->mood = 92u;
    s->ornament_id = -1;
    s->activity = ACT_IDLE;
    w->codex_ever_mask |= (uint8_t)(1u << SPIDER_SPECIES_JUMPING);
}

void tarantula_world_init(tarantula_world_t *w, uint32_t seed)
{
    memset(w, 0, sizeof(*w));
    w->rng_state = seed ? seed : 0x20261128u;
    w->active_slot = 0;
    w->first_boot_done = 0;
    w->screen_timeout_mode = SCREEN_TIMEOUT_3MIN;
    w->brightness_level = 1; /* 60% */
    w->sound_enabled = 1;
    w->weather = WEATHER_CLEAR;
    w->temperature_c = 18;
    w->month = 11;
    w->hour = 10;
    w->minute = 30;
    w->sec_in_min = 0;

    uint8_t order[3] = {
        SPIDER_SPECIES_PINKTOE,
        SPIDER_SPECIES_REDKNEE,
        SPIDER_SPECIES_GBB,
    };
    for (int i = 2; i > 0; --i) {
        uint32_t j = tarantula_rng_next(w) % (uint32_t)(i + 1);
        uint8_t tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }
    for (uint8_t i = 0; i < 3u; ++i) {
        slot_reset_egg(w, i, order[i]);
    }
    /* Slot 3 (Dewy Fern) is fixed to the Black Velvet Jumping Spider (adult directly on hatch) */
    slot_reset_egg(w, 3u, SPIDER_SPECIES_JUMPING);
}

bool tarantula_hatch_slot(tarantula_world_t *w, uint8_t slot_idx)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    w->active_slot = slot_idx;
    w->first_boot_done = 1;
    if (s->stage != STAGE_EGG) return false;
    if (s->species == SPIDER_SPECIES_JUMPING) {
        /* Black Velvet Jumping Spider hatches directly as an adorable adult */
        s->stage = STAGE_ADULT;
        s->molt_count = 3u;
        s->revealed = 1u;
        s->molt_progress = 100u;
        s->hunger = 82u;
        s->humidity = 78u;
        s->silk = 42u;
        s->mood = 92u;
        w->codex_ever_mask |= (uint8_t)(1u << SPIDER_SPECIES_JUMPING);
    } else {
        s->stage = STAGE_SLING;
        s->molt_count = 0; /* 0/3 molts completed; 3 molts from sling -> adult */
        s->hunger = 76;
        s->humidity = 72;
        s->silk = 36;
        s->mood = 86;
        s->molt_progress = 0;
    }
    s->activity = ACT_INTERACT_WALK;
    s->activity_ms = 0;
    s->activity_dur_ms = INTERACT_DURATION_MS;
    return true;
}

static bool slot_is_busy_for_action(const spider_slot_t *s)
{
    return s->activity == ACT_FEED_HUNT ||
           s->activity == ACT_FEED_EAT ||
           s->activity == ACT_MOLT_PREP_NEST ||
           s->activity == ACT_MOLT_ON_BACK ||
           s->activity == ACT_MOLT_REVEAL ||
           s->activity == ACT_TRAVEL_DEPART ||
           s->activity == ACT_TRAVEL_AWAY ||
           s->activity == ACT_TRAVEL_RETURN_WAIT;
}

bool tarantula_feed_slot(tarantula_world_t *w, uint8_t slot_idx, feeder_type_t feeder)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT || feeder >= TARANTULA_FEEDER_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->stage == STAGE_EGG || slot_is_busy_for_action(s)) return false;

    uint32_t r = tarantula_rng_next(w);
    s->feeder = (uint8_t)feeder;
    s->hunt_variant = (uint8_t)((r + s->personality) % 3u);
    s->eat_variant = (uint8_t)(((r >> 4) + s->feed_count) % 3u);
    s->activity = ACT_FEED_HUNT;
    s->activity_ms = 0;
    s->activity_dur_ms = HUNT_DURATION_MS;
    s->auto_idle_sec = 0;
    return true;
}

bool tarantula_mist_slot(tarantula_world_t *w, uint8_t slot_idx)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->activity == ACT_TRAVEL_AWAY || s->activity == ACT_TRAVEL_DEPART) return false;
    s->humidity = clamp_u8((int)s->humidity + 22, 0, 100);
    s->mood = clamp_u8((int)s->mood + 6, 0, 100);
    s->auto_idle_sec = 0;
    if (s->stage != STAGE_EGG && !slot_is_busy_for_action(s)) {
        s->activity = ACT_MIST;
        s->activity_ms = 0;
        s->activity_dur_ms = MIST_DURATION_MS;
    }
    return true;
}

bool tarantula_interact_slot(tarantula_world_t *w, uint8_t slot_idx)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->stage == STAGE_EGG) return tarantula_hatch_slot(w, slot_idx);
    if (s->activity == ACT_TRAVEL_AWAY || s->activity == ACT_TRAVEL_RETURN_WAIT) return false;

    s->auto_idle_sec = 0;
    if (slot_is_busy_for_action(s)) {
        /* Gentle petting during eating/molting increases mood without interrupting animation */
        s->mood = clamp_u8((int)s->mood + 5, 0, 100);
        return true;
    }

    static const uint8_t act_table[4][6] = {
        [PERSONALITY_DOCILE]  = { ACT_INTERACT_GROOM, ACT_INTERACT_BUTT_RUB, ACT_INTERACT_SILK,
                                  ACT_INTERACT_WALK,  ACT_INTERACT_GROOM,    ACT_INTERACT_BUTT_RUB },
        [PERSONALITY_GLUTTON] = { ACT_INTERACT_WALK,  ACT_INTERACT_THREAT,   ACT_INTERACT_GROOM,
                                  ACT_INTERACT_BUTT_RUB, ACT_INTERACT_SILK,  ACT_INTERACT_WALK },
        [PERSONALITY_CURIOUS] = { ACT_INTERACT_WALK,  ACT_INTERACT_BUTT_RUB, ACT_INTERACT_THREAT,
                                  ACT_INTERACT_SILK,  ACT_INTERACT_GROOM,    ACT_INTERACT_WALK },
        [PERSONALITY_SHY]     = { ACT_INTERACT_SHY,   ACT_INTERACT_BUTT_RUB, ACT_INTERACT_GROOM,
                                  ACT_INTERACT_SILK,  ACT_INTERACT_THREAT,   ACT_INTERACT_SHY },
    };
    uint32_t pick = tarantula_rng_next(w) % 6u;
    s->activity = act_table[s->personality % 4u][pick];
    s->activity_ms = 0;
    int mood_gain = 6;
    switch (s->activity) {
    case ACT_INTERACT_WALK:     s->activity_dur_ms = 3200u; mood_gain = 6; break;
    case ACT_INTERACT_GROOM:    s->activity_dur_ms = 2800u; mood_gain = 8; break;
    case ACT_INTERACT_SILK:     s->activity_dur_ms = 3200u; mood_gain = 7; break;
    case ACT_INTERACT_SHY:      s->activity_dur_ms = 2600u; mood_gain = 6; break;
    case ACT_INTERACT_BUTT_RUB: s->activity_dur_ms = 3600u; mood_gain = 8; break;
    case ACT_INTERACT_THREAT:   s->activity_dur_ms = 2800u; mood_gain = 6; break;
    default:                    s->activity_dur_ms = INTERACT_DURATION_MS; break;
    }
    s->mood = clamp_u8((int)s->mood + mood_gain, 0, 100);
    if (s->activity == ACT_INTERACT_SILK) {
        s->silk = clamp_u8((int)s->silk + 10, 0, 100);
    }
    return true;
}

bool tarantula_can_molt_now(const spider_slot_t *s)
{
    return s != NULL &&
           s->stage != STAGE_EGG &&
           s->stage < STAGE_ADULT &&
           !slot_is_busy_for_action(s);
}

bool tarantula_trigger_molt(tarantula_world_t *w, uint8_t slot_idx)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->stage == STAGE_EGG || s->stage >= STAGE_ADULT || slot_is_busy_for_action(s)) return false;
    s->activity = ACT_MOLT_PREP_NEST;
    s->activity_ms = 0;
    s->activity_dur_ms = MOLT_NEST_DURATION_MS;
    return true;
}

uint32_t tarantula_travel_duration_sec(travel_pack_t dur_opt)
{
    static const uint32_t k_durs[TRAVEL_DUR_COUNT] = { 300u, 600u, 900u, 1200u };
    return k_durs[(uint8_t)dur_opt < TRAVEL_DUR_COUNT ? (uint8_t)dur_opt : 0u];
}

static uint8_t draw_weighted_treasure(tarantula_world_t *w, const uint16_t weights[TARANTULA_TREASURE_COUNT])
{
    uint32_t total = 0u;
    for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
        total += weights[i];
    }
    if (total == 0u) return 0u;
    uint32_t pick = tarantula_rng_next(w) % total;
    uint32_t acc = 0u;
    for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
        acc += weights[i];
        if (pick < acc) return i;
    }
    return 0u;
}

static uint8_t pick_travel_treasure(tarantula_world_t *w, uint8_t species, travel_pack_t pack, uint32_t trip_count)
{
    static const uint8_t k_leg_pct[TRAVEL_DUR_COUNT]  = {  6u, 12u, 20u, 30u };
    static const uint8_t k_rare_pct[TRAVEL_DUR_COUNT] = { 26u, 36u, 44u, 48u };
    uint8_t p_idx = ((uint8_t)pack < TRAVEL_DUR_COUNT) ? (uint8_t)pack : 0u;
    uint32_t roll = tarantula_rng_next(w) % 100u;

    uint8_t target_rarity = TREASURE_COMMON;
    if (roll < k_leg_pct[p_idx]) {
        target_rarity = TREASURE_LEGENDARY;
    } else if (roll < (uint32_t)k_leg_pct[p_idx] + (uint32_t)k_rare_pct[p_idx]) {
        target_rarity = TREASURE_RARE;
    }

    uint16_t weights[TARANTULA_TREASURE_COUNT];
    uint16_t unowned_weights[TARANTULA_TREASURE_COUNT];
    uint32_t unowned_total = 0u;
    for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
        if (s_treasures[i].rarity == target_rarity) {
            uint16_t wt = (s_treasures[i].favored_species == species) ? 4u : 1u;
            weights[i] = wt;
            if ((w->owned_treasures_mask & (UINT64_C(1) << i)) == 0u) {
                unowned_weights[i] = wt;
                unowned_total += wt;
            } else {
                unowned_weights[i] = 0u;
            }
        } else {
            weights[i] = 0u;
            unowned_weights[i] = 0u;
        }
    }

    /* Every 5th trip guarantees an unowned relic inside the rolled rarity tier if any remains */
    if (((trip_count + 1u) % 5u) == 0u && unowned_total > 0u) {
        return draw_weighted_treasure(w, unowned_weights);
    }

    /* Otherwise favor unowned treasures across up to 4 weighted draws */
    uint8_t last = 0u;
    for (int attempt = 0; attempt < 4; ++attempt) {
        last = draw_weighted_treasure(w, weights);
        if ((w->owned_treasures_mask & (UINT64_C(1) << last)) == 0u) {
            return last;
        }
    }
    return last;
}

static void prepare_pending_loot(tarantula_world_t *w, spider_slot_t *s)
{
    s->pending_dest = (uint8_t)(tarantula_rng_next(w) % TARANTULA_DEST_COUNT);
    s->pending_note = (uint8_t)(tarantula_rng_next(w) % 3u);
    s->pending_treasure = pick_travel_treasure(w, s->species, (travel_pack_t)s->travel_pack, s->trip_count);
}

bool tarantula_depart_travel(tarantula_world_t *w, uint8_t slot_idx, travel_pack_t pack, int64_t now_unix)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT || pack >= TRAVEL_DUR_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->stage == STAGE_EGG || slot_is_busy_for_action(s)) return false;
    if (s->hunger < 25) return false;

    s->hunger = clamp_u8((int)s->hunger - 10, 0, 100);
    s->travel_pack = (uint8_t)pack;
    s->travel_total_sec = tarantula_travel_duration_sec(pack);
    s->travel_elapsed_sec = 0;
    s->depart_unix_ts = now_unix > 1700000000LL ? now_unix : 0;
    s->resumed_poweroff = 0;
    s->auto_idle_sec = 0;
    s->activity = ACT_TRAVEL_DEPART;
    s->activity_ms = 0;
    s->activity_dur_ms = TRAVEL_DEPART_MS;
    return true;
}

bool tarantula_claim_travel_return(tarantula_world_t *w, uint8_t slot_idx, travel_return_report_t *out_report)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    spider_slot_t *s = &w->slots[slot_idx];
    if (s->activity != ACT_TRAVEL_RETURN_WAIT) return false;

    uint8_t tid = s->pending_treasure < TARANTULA_TREASURE_COUNT ? s->pending_treasure : 0;
    bool is_new = (w->owned_treasures_mask & (UINT64_C(1) << tid)) == 0u;
    w->owned_treasures_mask |= (UINT64_C(1) << tid);
    if (w->treasure_counts[tid] < 9999u) {
        w->treasure_counts[tid]++;
    }
    s->trip_count++;
    if (s->ornament_id < 0) {
        s->ornament_id = (int8_t)tid;
    }
    s->mood = clamp_u8((int)s->mood + (is_new ? 22 : 16), 0, 100);
    s->activity = ACT_IDLE;
    s->activity_ms = 0;
    s->activity_dur_ms = 0;

    if (out_report) {
        out_report->dest_id = s->pending_dest;
        out_report->treasure_id = tid;
        out_report->rarity = s_treasures[tid].rarity;
        out_report->is_new_treasure = is_new ? 1u : 0u;
        out_report->resumed_after_poweroff = s->resumed_poweroff;
        out_report->note_variant = s->pending_note;
    }
    s->resumed_poweroff = 0;
    return true;
}

bool tarantula_set_ornament(tarantula_world_t *w, uint8_t slot_idx, int8_t treasure_id)
{
    if (!w || slot_idx >= TARANTULA_SLOT_COUNT) return false;
    if (treasure_id < 0) {
        w->slots[slot_idx].ornament_id = -1;
        return true;
    }
    if (treasure_id >= TARANTULA_TREASURE_COUNT) return false;
    if ((w->owned_treasures_mask & (UINT64_C(1) << (uint8_t)treasure_id)) == 0u) return false;
    w->slots[slot_idx].ornament_id = treasure_id;
    return true;
}

int tarantula_find_next_home_slot(const tarantula_world_t *w, uint8_t from_slot)
{
    if (!w) return -1;
    for (uint8_t offset = 1; offset <= TARANTULA_SLOT_COUNT; ++offset) {
        uint8_t idx = (uint8_t)((from_slot + offset) % TARANTULA_SLOT_COUNT);
        if (w->slots[idx].activity != ACT_TRAVEL_AWAY &&
            w->slots[idx].activity != ACT_TRAVEL_DEPART) {
            return (int)idx;
        }
    }
    return -1;
}

static void settle_feeding(tarantula_world_t *w, spider_slot_t *s)
{
    uint8_t f = s->feeder < TARANTULA_FEEDER_COUNT ? s->feeder : 0;

    s->hunger = clamp_u8((int)s->hunger + s_feeder_hunger_gain[f], 0, 100);
    if (s->stage < STAGE_ADULT) {
        s->molt_progress = clamp_u8((int)s->molt_progress + s_feeder_molt_gain[f], 0, 100);
    } else {
        s->molt_progress = 100u;
    }
    s->mood = clamp_u8((int)s->mood + s_feeder_mood_gain[f], 0, 100);
    s->silk = clamp_u8((int)s->silk + (s->eat_variant == 0 ? 14 : 8), 0, 100);
    s->feed_count++;

    /* Molting is triggered manually via the Status page button (no auto-molt) */
    (void)w;
    s->activity = ACT_IDLE;
    s->activity_ms = 0;
    s->activity_dur_ms = 0;
}

static void complete_molt(tarantula_world_t *w, spider_slot_t *s)
{
    if (s->molt_count < 3u) {
        s->molt_count++;
    }
    if (s->molt_count >= 3u) {
        s->molt_count = 3u;
        s->stage = STAGE_ADULT;
        s->revealed = 1u;
        s->molt_progress = 100u;
        w->codex_ever_mask |= (uint8_t)(1u << (s->species % SPIDER_SPECIES_COUNT));
    } else if (s->molt_count == 2u) {
        s->stage = STAGE_JUVENILE;
        s->molt_progress = 0u;
    } else {
        s->stage = STAGE_SLING;
        s->molt_progress = 0u;
    }
    s->silk = clamp_u8((int)s->silk + 12, 0, 100);
    s->mood = clamp_u8((int)s->mood + 20, 0, 100);
    s->activity = ACT_IDLE;
    s->activity_ms = 0;
    s->activity_dur_ms = 0;
}

void tarantula_step_anim_ms(tarantula_world_t *w, uint32_t dt_ms)
{
    if (!w) return;
    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        spider_slot_t *s = &w->slots[i];
        s->activity_ms += dt_ms;
        if (s->activity_dur_ms == 0u || s->activity_ms < s->activity_dur_ms) {
            continue;
        }
        switch (s->activity) {
        case ACT_FEED_HUNT:
            s->activity = ACT_FEED_EAT;
            s->activity_ms = 0;
            s->activity_dur_ms = EAT_DURATION_MS;
            break;
        case ACT_FEED_EAT:
            settle_feeding(w, s);
            break;
        case ACT_MOLT_PREP_NEST:
            s->activity = ACT_MOLT_ON_BACK;
            s->activity_ms = 0;
            s->activity_dur_ms = MOLT_BACK_DURATION_MS;
            break;
        case ACT_MOLT_ON_BACK:
            s->activity = ACT_MOLT_REVEAL;
            s->activity_ms = 0;
            s->activity_dur_ms = MOLT_REVEAL_DURATION_MS;
            break;
        case ACT_MOLT_REVEAL:
            complete_molt(w, s);
            break;
        case ACT_TRAVEL_DEPART:
            s->activity = ACT_TRAVEL_AWAY;
            s->activity_ms = 0;
            s->activity_dur_ms = 0;
            break;
        case ACT_MIST:
            s->activity = ACT_IDLE;
            s->activity_ms = 0;
            s->activity_dur_ms = 0;
            break;
        case ACT_INTERACT_GROOM:
        case ACT_INTERACT_SILK:
        case ACT_INTERACT_WALK:
        case ACT_INTERACT_SHY:
        case ACT_INTERACT_BUTT_RUB:
        case ACT_INTERACT_THREAT:
            s->activity = ACT_IDLE;
            s->activity_ms = 0;
            s->activity_dur_ms = 0;
            break;
        default:
            break;
        }
    }
}

static void finish_travel_if_due(tarantula_world_t *w, spider_slot_t *s)
{
    if (s->activity != ACT_TRAVEL_AWAY) return;
    if (s->travel_elapsed_sec >= s->travel_total_sec) {
        prepare_pending_loot(w, s);
        s->activity = ACT_TRAVEL_RETURN_WAIT;
        s->activity_ms = 0;
        s->activity_dur_ms = 0;
    }
}

void tarantula_tick_1s(tarantula_world_t *w, int64_t now_unix)
{
    if (!w) return;
    w->sec_in_min++;
    if (w->sec_in_min >= 60u) {
        w->sec_in_min = 0u;
        w->minute++;
        if (w->minute >= 60u) {
            w->minute = 0u;
            w->hour = (uint8_t)((w->hour + 1u) % 24u);
        }
    }
    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        spider_slot_t *s = &w->slots[i];
        if (s->stage == STAGE_EGG) continue;

        if (s->activity == ACT_TRAVEL_AWAY) {
            if (s->travel_elapsed_sec < s->travel_total_sec) {
                s->travel_elapsed_sec++;
            }
            finish_travel_if_due(w, s);
            continue;
        }

        if (s->activity == ACT_IDLE) {
            s->auto_idle_sec++;
            /* Gentle stat decay every ~45s so care feels relaxed and cozy */
            if ((s->auto_idle_sec % 45u) == 0u) {
                if (s->hunger > 10u) s->hunger--;
                if (s->humidity > 15u) s->humidity--;
                if (s->mood > 25u && s->hunger < 30u) s->mood--;
            }
            /* Autonomous stroll when well-fed, happy, and idle long enough */
            if (s->auto_idle_sec >= AUTO_TRAVEL_IDLE_SEC &&
                s->hunger >= 80u && s->mood >= 80u &&
                (tarantula_rng_next(w) % 60u) == 0u) {
                travel_pack_t opt = (travel_pack_t)(tarantula_rng_next(w) % TRAVEL_DUR_COUNT);
                tarantula_depart_travel(w, i, opt, now_unix);
            } else if (s->auto_idle_sec >= 30u && (s->auto_idle_sec % 30u) == 0u) {
                /* Gentle spontaneous 3D desk-companion showcase without resetting idle timer */
                static const uint8_t k_auto_acts[4] = {
                    ACT_INTERACT_GROOM, ACT_INTERACT_BUTT_RUB, ACT_INTERACT_WALK, ACT_INTERACT_SILK
                };
                uint8_t next_act = k_auto_acts[tarantula_rng_next(w) % 4u];
                s->activity = next_act;
                s->activity_ms = 0;
                s->activity_dur_ms = (next_act == ACT_INTERACT_BUTT_RUB) ? 3600u
                                   : (next_act == ACT_INTERACT_GROOM) ? 2800u : 3200u;
            }
        }
    }
}

void tarantula_reconcile_poweroff(tarantula_world_t *w, bool has_valid_time, int64_t now_unix)
{
    if (!w) return;
    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        spider_slot_t *s = &w->slots[i];
        if (s->activity == ACT_TRAVEL_DEPART) {
            s->activity = ACT_TRAVEL_AWAY;
            s->activity_ms = 0;
            s->activity_dur_ms = 0;
        }
        if (s->activity != ACT_TRAVEL_AWAY) continue;

        if (has_valid_time && s->depart_unix_ts > 1700000000LL && now_unix > s->depart_unix_ts) {
            uint64_t diff = (uint64_t)(now_unix - s->depart_unix_ts);
            if (diff > s->travel_total_sec) diff = s->travel_total_sec;
            if ((uint32_t)diff > s->travel_elapsed_sec) {
                s->travel_elapsed_sec = (uint32_t)diff;
            }
            finish_travel_if_due(w, s);
        } else {
            s->resumed_poweroff = 1u;
        }
    }
}

void tarantula_on_sntp_synced(tarantula_world_t *w, int64_t now_unix, uint8_t month, uint8_t hour, uint8_t minute)
{
    if (!w) return;
    if (month >= 1u && month <= 12u) w->month = month;
    if (hour <= 23u) w->hour = hour;
    if (minute <= 59u) w->minute = minute;
    w->sec_in_min = 0u;
    w->time_synced = 1u;

    for (uint8_t i = 0; i < TARANTULA_SLOT_COUNT; ++i) {
        spider_slot_t *s = &w->slots[i];
        if (s->activity != ACT_TRAVEL_AWAY) continue;
        if (s->depart_unix_ts > 1700000000LL && now_unix > s->depart_unix_ts) {
            uint64_t diff = (uint64_t)(now_unix - s->depart_unix_ts);
            if (diff > s->travel_total_sec) diff = s->travel_total_sec;
            if ((uint32_t)diff > s->travel_elapsed_sec) {
                s->travel_elapsed_sec = (uint32_t)diff;
            }
            finish_travel_if_due(w, s);
        } else if (now_unix > 1700000000LL && s->depart_unix_ts == 0) {
            s->depart_unix_ts = now_unix - (int64_t)s->travel_elapsed_sec;
        }
    }
}

day_phase_t tarantula_get_day_phase(const tarantula_world_t *w)
{
    uint8_t h = w ? w->hour : 10u;
    if (h >= 5u && h <= 7u) return DAY_DAWN;
    if (h >= 8u && h <= 16u) return DAY_NOON;
    if (h >= 17u && h <= 19u) return DAY_DUSK;
    return DAY_NIGHT;
}

season_kind_t tarantula_get_season(const tarantula_world_t *w)
{
    uint8_t m = w ? w->month : 11u;
    if (m >= 3u && m <= 5u) return SEASON_SPRING;
    if (m >= 6u && m <= 8u) return SEASON_SUMMER;
    if (m >= 9u && m <= 11u) return SEASON_AUTUMN;
    return SEASON_WINTER;
}

bool tarantula_is_frost_only(const tarantula_world_t *w)
{
    return tarantula_get_season(w) == SEASON_WINTER &&
           w != NULL && w->weather != WEATHER_SNOW;
}

const species_meta_t *tarantula_species_meta(spider_species_t sp)
{
    return &s_species_meta[(uint8_t)sp < SPIDER_SPECIES_COUNT ? (uint8_t)sp : 0u];
}

const char *tarantula_habitat_name(uint8_t slot_idx)
{
    return s_habitat_names[slot_idx < TARANTULA_SLOT_COUNT ? slot_idx : 0u];
}

const char *tarantula_stage_name(const spider_slot_t *slot)
{
    if (!slot) return "卵囊";
    switch (slot->stage) {
    case STAGE_EGG:      return "卵囊";
    case STAGE_SLING:    return (slot->molt_count == 0u) ? "初生幼蛛" : "1蜕幼蛛";
    case STAGE_JUVENILE: return "2蜕亚成";
    case STAGE_ADULT:    return "成体";
    default:             return "幼蛛";
    }
}

const char *tarantula_personality_name(spider_personality_t p)
{
    return s_personality_names[(uint8_t)p < 4u ? (uint8_t)p : 0u];
}

const char *tarantula_feeder_name(feeder_type_t f)
{
    return s_feeder_names[(uint8_t)f < TARANTULA_FEEDER_COUNT ? (uint8_t)f : 0u];
}

uint8_t tarantula_feeder_hunger_gain(feeder_type_t f)
{
    return s_feeder_hunger_gain[(uint8_t)f < TARANTULA_FEEDER_COUNT ? (uint8_t)f : 0u];
}

uint8_t tarantula_feeder_mood_gain(feeder_type_t f)
{
    return s_feeder_mood_gain[(uint8_t)f < TARANTULA_FEEDER_COUNT ? (uint8_t)f : 0u];
}

const char *tarantula_pack_name(travel_pack_t p)
{
    return s_pack_names[(uint8_t)p < TRAVEL_DUR_COUNT ? (uint8_t)p : 0u];
}

const treasure_meta_t *tarantula_treasure_meta(uint8_t treasure_id)
{
    return &s_treasures[treasure_id < TARANTULA_TREASURE_COUNT ? treasure_id : 0u];
}

const char *tarantula_destination_name(uint8_t dest_id)
{
    return s_dest_names[dest_id < TARANTULA_DEST_COUNT ? dest_id : 0u];
}

const char *tarantula_travel_note(uint8_t dest_id, uint8_t note_variant)
{
    return s_travel_notes[dest_id < TARANTULA_DEST_COUNT ? dest_id : 0u]
                         [note_variant < 3u ? note_variant : 0u];
}

const char *tarantula_weather_name(weather_kind_t wk)
{
    return s_weather_names[(uint8_t)wk < TARANTULA_WEATHER_COUNT ? (uint8_t)wk : 0u];
}

uint8_t tarantula_owned_treasure_count(const tarantula_world_t *w)
{
    if (!w) return 0u;
    uint8_t cnt = 0u;
    for (uint8_t i = 0; i < TARANTULA_TREASURE_COUNT; ++i) {
        if (w->owned_treasures_mask & (UINT64_C(1) << i)) cnt++;
    }
    return cnt;
}

uint8_t tarantula_revealed_species_count(const tarantula_world_t *w)
{
    if (!w) return 0u;
    uint8_t cnt = 0u;
    for (uint8_t i = 0; i < SPIDER_SPECIES_COUNT; ++i) {
        if (w->codex_ever_mask & (1u << i)) cnt++;
    }
    return cnt;
}

uint32_t tarantula_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void tarantula_save_encode(const tarantula_world_t *w, tarantula_save_blob_t *out_blob)
{
    if (!w || !out_blob) return;
    memset(out_blob, 0, sizeof(*out_blob));
    out_blob->magic = TARANTULA_SAVE_MAGIC;
    out_blob->version = TARANTULA_SAVE_VERSION;
    out_blob->payload_size = (uint16_t)sizeof(tarantula_world_t);
    out_blob->seq = w->save_seq;
    out_blob->world = *w;
    out_blob->crc32 = tarantula_crc32(out_blob, offsetof(tarantula_save_blob_t, crc32));
}

bool tarantula_save_validate(const tarantula_save_blob_t *blob)
{
    if (!blob) return false;
    if (blob->magic != TARANTULA_SAVE_MAGIC ||
        blob->version != TARANTULA_SAVE_VERSION ||
        blob->payload_size != (uint16_t)sizeof(tarantula_world_t)) {
        return false;
    }
    uint32_t expected = tarantula_crc32(blob, offsetof(tarantula_save_blob_t, crc32));
    return expected == blob->crc32;
}

bool tarantula_save_decode_any(const void *raw, size_t raw_len,
                               tarantula_world_t *out_world, uint32_t *out_seq)
{
    if (!raw) return false;
    if (raw_len == sizeof(tarantula_save_blob_t)) {
        tarantula_save_blob_t v5;
        memcpy(&v5, raw, sizeof(v5));
        if (!tarantula_save_validate(&v5)) return false;
        if (out_world) {
            *out_world = v5.world;
            out_world->save_seq = v5.seq;
            if (out_world->active_slot >= TARANTULA_SLOT_COUNT) {
                out_world->active_slot = 0u;
            }
        }
        if (out_seq) *out_seq = v5.seq;
        return true;
    }
    if (raw_len == sizeof(tarantula_save_blob_v4_t)) {
        tarantula_save_blob_v4_t v4;
        memcpy(&v4, raw, sizeof(v4));
        if (v4.magic != TARANTULA_SAVE_MAGIC ||
            v4.version != TARANTULA_SAVE_VERSION_V4 ||
            v4.payload_size != (uint16_t)sizeof(tarantula_world_v4_t)) {
            return false;
        }
        uint32_t expected = tarantula_crc32(&v4, offsetof(tarantula_save_blob_v4_t, crc32));
        if (expected != v4.crc32) return false;
        if (out_world) {
            memset(out_world, 0, sizeof(*out_world));
            out_world->active_slot = (v4.world.active_slot < TARANTULA_SLOT_COUNT) ? v4.world.active_slot : 0u;
            out_world->first_boot_done = v4.world.first_boot_done;
            out_world->screen_timeout_mode = v4.world.screen_timeout_mode;
            out_world->brightness_level = v4.world.brightness_level;
            out_world->sound_enabled = v4.world.sound_enabled;
            out_world->weather = v4.world.weather;
            out_world->temperature_c = v4.world.temperature_c;
            out_world->weather_synced = v4.world.weather_synced;
            out_world->time_synced = v4.world.time_synced;
            out_world->month = v4.world.month;
            out_world->hour = v4.world.hour;
            out_world->minute = v4.world.minute;
            out_world->sec_in_min = v4.world.sec_in_min;
            out_world->codex_ever_mask = v4.world.codex_ever_mask;
            out_world->owned_treasures_mask = (uint64_t)v4.world.owned_treasures_mask;
            memcpy(out_world->treasure_counts, v4.world.treasure_counts, sizeof(v4.world.treasure_counts));
            out_world->rng_state = v4.world.rng_state;
            out_world->save_seq = v4.seq;
            memcpy(out_world->slots, v4.world.slots, sizeof(v4.world.slots));
        }
        if (out_seq) *out_seq = v4.seq;
        return true;
    }
    if (raw_len == sizeof(tarantula_save_blob_v3_t)) {
        tarantula_save_blob_v3_t v3;
        memcpy(&v3, raw, sizeof(v3));
        if (v3.magic != TARANTULA_SAVE_MAGIC ||
            v3.version != TARANTULA_SAVE_VERSION_V3 ||
            v3.payload_size != (uint16_t)sizeof(tarantula_world_v3_t)) {
            return false;
        }
        uint32_t expected = tarantula_crc32(&v3, offsetof(tarantula_save_blob_v3_t, crc32));
        if (expected != v3.crc32) return false;
        if (out_world) {
            memset(out_world, 0, sizeof(*out_world));
            out_world->active_slot = (v3.world.active_slot < 3u) ? v3.world.active_slot : 0u;
            out_world->first_boot_done = v3.world.first_boot_done;
            out_world->screen_timeout_mode = v3.world.screen_timeout_mode;
            out_world->brightness_level = v3.world.brightness_level;
            out_world->sound_enabled = v3.world.sound_enabled;
            out_world->weather = v3.world.weather;
            out_world->temperature_c = v3.world.temperature_c;
            out_world->weather_synced = v3.world.weather_synced;
            out_world->time_synced = v3.world.time_synced;
            out_world->month = v3.world.month;
            out_world->hour = v3.world.hour;
            out_world->minute = v3.world.minute;
            out_world->sec_in_min = v3.world.sec_in_min;
            out_world->codex_ever_mask = v3.world.codex_ever_mask;
            out_world->owned_treasures_mask = (uint64_t)v3.world.owned_treasures_mask;
            memcpy(out_world->treasure_counts, v3.world.treasure_counts, sizeof(v3.world.treasure_counts));
            out_world->rng_state = v3.world.rng_state;
            out_world->save_seq = v3.seq;
            memcpy(out_world->slots, v3.world.slots, sizeof(v3.world.slots));
            /* Migrate slot 3 seamlessly as an already-adult Black Velvet Jumping Spider */
            slot_init_jumping_adult(out_world, 3u);
        }
        if (out_seq) *out_seq = v3.seq;
        return true;
    }
    return false;
}

bool tarantula_save_select_best(const tarantula_save_blob_t *a, bool a_valid_read,
                                const tarantula_save_blob_t *b, bool b_valid_read,
                                tarantula_world_t *out_world)
{
    bool ok_a = a_valid_read && tarantula_save_validate(a);
    bool ok_b = b_valid_read && tarantula_save_validate(b);
    if (!ok_a && !ok_b) return false;

    const tarantula_save_blob_t *chosen = ok_a ? a : b;
    if (ok_a && ok_b) {
        chosen = (b->seq > a->seq) ? b : a;
    }
    if (out_world) {
        *out_world = chosen->world;
        out_world->save_seq = chosen->seq;
    }
    return true;
}

bool tarantula_save_select_best_raw(const void *a_raw, size_t a_len,
                                    const void *b_raw, size_t b_len,
                                    tarantula_world_t *out_world)
{
    tarantula_world_t wa, wb;
    uint32_t seq_a = 0u, seq_b = 0u;
    bool ok_a = (a_raw && a_len > 0u) && tarantula_save_decode_any(a_raw, a_len, &wa, &seq_a);
    bool ok_b = (b_raw && b_len > 0u) && tarantula_save_decode_any(b_raw, b_len, &wb, &seq_b);
    if (!ok_a && !ok_b) return false;
    if (out_world) {
        if (ok_a && ok_b) {
            *out_world = (seq_b > seq_a) ? wb : wa;
        } else {
            *out_world = ok_a ? wa : wb;
        }
    }
    return true;
}
