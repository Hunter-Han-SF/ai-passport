#pragma once

#include "tarantula_anim.h"
#include "tarantula_input.h"
#include "tarantula_net.h"
#include "tarantula_state.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void tarantula_ui_create(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                         const spider_anim_ctx_t *anim);
void tarantula_ui_render(const tarantula_world_t *w, const tarantula_ui_state_t *ui,
                         const spider_anim_ctx_t *anim, const tarantula_net_status_t *net,
                         int battery_soc);
void tarantula_ui_set_paused(bool paused);

#ifdef __cplusplus
}
#endif
