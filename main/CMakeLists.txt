idf_component_register(
    SRCS "main.c"
         "gun_model.c"
         "gun_audio_mix.c"
         "gun_assets_geom.c"
         "gun_assets_sprites.c"
         "gun_assets_sfx.c"
         "gun_view.c"
         "gun_audio.c"
         "gun_power.c"
         "demo_navigation.c"
         "ui_pixel.c"
         "ui_pixel_math.c"
         "demo_display.c"
         "demo_button.c"
         "demo_audio.c"
         "demo_battery.c"
         "demo_radio.c"
         "demo_wifi.c"
         "demo_ble.c"
         "demo_low_power.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt esp_event esp_hw_support esp_netif esp_system esp_timer esp_wifi heap nvs_flash
)

# Subsets of Noto Sans SC holding only the glyphs the UI shows. Regenerate with
# tools/gen_gun_font.py whenever a display string changes.
target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gun_font_14.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/gun_font_18.c"
)
