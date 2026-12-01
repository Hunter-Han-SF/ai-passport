#pragma once
#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SP3D_BANK_COUNT  8
#define SP3D_FRAME_COUNT 28

typedef enum {
    SP3D_BANK_SLING = 0,
    SP3D_BANK_JUV_PINKTOE,
    SP3D_BANK_JUV_REDKNEE,
    SP3D_BANK_JUV_GBB,
    SP3D_BANK_ADULT_PINKTOE,
    SP3D_BANK_ADULT_REDKNEE,
    SP3D_BANK_ADULT_GBB,
    SP3D_BANK_JUMPING,
} sp3d_bank_id_t;

typedef struct {
    const lv_image_dsc_t *dsc;
    int16_t ofs_x;
    int16_t ofs_y;
} sp3d_frame_t;

extern const sp3d_frame_t g_sp3d_banks[SP3D_BANK_COUNT][SP3D_FRAME_COUNT];

#ifdef __cplusplus
}
#endif
