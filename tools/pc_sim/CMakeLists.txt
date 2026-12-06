# PC simulator for the Glock 17 gun simulator. It compiles the firmware's own model, view,
# fonts, sprites and mixer against the LVGL sources with a host compiler (MinGW-w64), so
# the window shows the same logic and pixels as the device. Launch it with
# tools/run_pc_sim.ps1, which locates cmake, ninja and gcc.
cmake_minimum_required(VERSION 3.20)
project(gun_pc_sim LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# LVGL is a managed component: it only exists after the ESP-IDF component manager has run.
set(LVGL_DIR "${REPO_ROOT}/managed_components/lvgl__lvgl")
if(NOT EXISTS "${LVGL_DIR}/lvgl.h")
    message(FATAL_ERROR
        "LVGL sources were not found at ${LVGL_DIR}. Build the firmware once first "
        "(./tools/validate.sh --firmware) so the component manager downloads them.")
endif()

file(GLOB_RECURSE LVGL_SRCS CONFIGURE_DEPENDS "${LVGL_DIR}/src/*.c")
set_source_files_properties(${LVGL_SRCS} PROPERTIES COMPILE_OPTIONS "-w")

add_executable(gun_sim WIN32
    sim_main.c
    "${REPO_ROOT}/main/gun_model.c"
    "${REPO_ROOT}/main/gun_view.c"
    "${REPO_ROOT}/main/gun_audio_mix.c"
    "${REPO_ROOT}/main/gun_assets_geom.c"
    "${REPO_ROOT}/main/gun_assets_sprites.c"
    "${REPO_ROOT}/main/gun_assets_sfx.c"
    "${REPO_ROOT}/assets/fonts/gun_font_14.c"
    "${REPO_ROOT}/assets/fonts/gun_font_18.c"
    "${REPO_ROOT}/components/bsp/src/bsp_display_rounding.c"
    ${LVGL_SRCS}
)

target_include_directories(gun_sim PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${LVGL_DIR}"
    "${REPO_ROOT}/main"
    "${REPO_ROOT}/components/bsp/src"
)

target_compile_definitions(gun_sim PRIVATE
    LV_KCONFIG_IGNORE
    LV_CONF_INCLUDE_SIMPLE
    WINVER=0x0601
    _WIN32_WINNT=0x0601
    NOMINMAX
)

if(MINGW OR CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(gun_sim PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter
        -Wno-missing-field-initializers)
    # Static runtime and the GUI subsystem: one self-contained gun_sim.exe with no console.
    target_link_options(gun_sim PRIVATE -static -mwindows)
endif()

target_link_libraries(gun_sim PRIVATE gdi32 user32 winmm shell32)
