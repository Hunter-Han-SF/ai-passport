#ifndef LV_CONF_H
#define LV_CONF_H 1
/* PC simulator: the visual options of the firmware's sdkconfig.defaults, without any OS or
 * display driver. The simulator renders into a plain RGB565 buffer and blits it itself. */
#define LV_COLOR_DEPTH            16
#define LV_USE_STDLIB_MALLOC      LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING      LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF     LV_STDLIB_CLIB
#define LV_DEF_REFR_PERIOD        20    /* CONFIG_LV_DEF_REFR_PERIOD */
#define LV_USE_OS                 LV_OS_NONE
#define LV_TXT_ENC                LV_TXT_ENC_UTF8
#define LV_USE_FONT_PLACEHOLDER   1
#define LV_FONT_MONTSERRAT_14     1
#define LV_FONT_MONTSERRAT_20     1
#define LV_DRAW_SW_DRAW_UNIT_CNT  1
#define LV_USE_LOG                0
#define LV_USE_THORVG_INTERNAL    0
#define LV_BUILD_EXAMPLES         0
#define LV_BUILD_DEMOS            0
#endif /* LV_CONF_H */
