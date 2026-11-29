#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SFX_CLICK = 0,
    SFX_FEED,
    SFX_MIST,
    SFX_TRAVEL_GO,
    SFX_RETURN,
    SFX_MOLT,
} tarantula_sfx_kind_t;

esp_err_t tarantula_sfx_init(void);
void tarantula_sfx_set_enabled(bool enabled);
void tarantula_sfx_play(tarantula_sfx_kind_t kind);
void tarantula_sfx_sleep(void);
void tarantula_sfx_wake(void);

#ifdef __cplusplus
}
#endif
