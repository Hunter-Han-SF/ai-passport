idf_component_register(
    SRCS "main.c"
         "tarantula_state.c"
         "tarantula_anim.c"
         "tarantula_input.c"
         "tarantula_ui.c"
         "tarantula_sfx.c"
         "tarantula_storage.c"
         "tarantula_wifi_list.c"
         "tarantula_net.c"
         "tarantula_assets_bg.c"
         "tarantula_assets_sprites.c"
         "tarantula_assets_sp3d.c"
         "tarantula_assets_icons.c"
    INCLUDE_DIRS "."
    REQUIRES bsp esp_event esp_http_client esp_http_server esp_hw_support esp_lcd esp_netif esp_timer esp_wifi lwip nvs_flash
)

target_sources(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/tarantula_font_14.c"
    "${CMAKE_CURRENT_LIST_DIR}/../assets/fonts/tarantula_font_18.c"
)
