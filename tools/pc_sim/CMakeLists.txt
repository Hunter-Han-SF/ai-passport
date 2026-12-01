cmake_minimum_required(VERSION 3.20)
project(tarantula_pc_sim LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

file(GLOB_RECURSE LVGL_SRCS CONFIGURE_DEPENDS
    "${REPO_ROOT}/managed_components/lvgl__lvgl/src/*.c"
)

add_executable(tarantula_sim WIN32
    sim_main.c
    "${REPO_ROOT}/main/tarantula_state.c"
    "${REPO_ROOT}/main/tarantula_anim.c"
    "${REPO_ROOT}/main/tarantula_input.c"
    "${REPO_ROOT}/main/tarantula_ui.c"
    "${REPO_ROOT}/main/tarantula_assets_bg.c"
    "${REPO_ROOT}/main/tarantula_assets_sprites.c"
    "${REPO_ROOT}/main/tarantula_assets_sp3d.c"
    "${REPO_ROOT}/main/tarantula_assets_icons.c"
    "${REPO_ROOT}/assets/fonts/tarantula_font_14.c"
    "${REPO_ROOT}/assets/fonts/tarantula_font_18.c"
    "${REPO_ROOT}/components/bsp/src/bsp_display_rounding.c"
    ${LVGL_SRCS}
)

target_include_directories(tarantula_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${REPO_ROOT}/managed_components/lvgl__lvgl"
    "${REPO_ROOT}/main"
    "${REPO_ROOT}/components/bsp/src"
)

target_compile_definitions(tarantula_sim PRIVATE
    LV_KCONFIG_IGNORE
    LV_CONF_INCLUDE_SIMPLE
    _WIN32_WINNT=0x0601
    WINVER=0x0601
    UNICODE
    _UNICODE
)

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(tarantula_sim PRIVATE -O2 -Wall -Wno-unused-function)
    target_link_options(tarantula_sim PRIVATE -static -mwindows)
endif()

target_link_libraries(tarantula_sim PRIVATE
    user32
    gdi32
    winmm
    imm32
)
