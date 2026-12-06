// tools/pc_sim/sim_main.c —— 枪械模拟器的 PC 端模拟器（开发辅助，不进固件）。
//
// 直接编译固件的 gun_model.c / gun_view.c、字库、精灵和混音器：窗口里看到的就是固件的
// 逻辑与画面。按键映射（gun_handle_press）、每轮步长（gun_step_ms）和事件到音效的分发
// （gun_sfx.h）与固件主循环是同一份代码。只有三样是 PC 上的替身：
//   屏幕  Win32 窗口，240x320 最近邻整数放大；R30 圆角用 BSP 同一份几何裁切，四周留"外壳"。
//   按键  键盘 ↑ / ↓ / Enter（或空格）。按住不重复触发，和实体键一样只看按下沿。
//   声音  同一组采样、同一个混音器，经 waveOut 播放。
// 它不能代替上板：帧率、SPI 刷屏耗时、codec 延迟、按键锁的 40ms 延迟、调暗与休眠都
// 不在这里。
//
// 用法：
//   gun_sim.exe                     打开窗口
//   gun_sim.exe --mute              只看画面不出声
//   gun_sim.exe --selftest DIR      不显示窗口：注入按键走一遍流程并截帧到 DIR，再跑一段
//                                   真实的主循环；结果写在 DIR\selftest.log，退出码非 0 即失败
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"

#include "bsp_display_rounding.h"
#include "gun_audio_mix.h"
#include "gun_model.h"
#include "gun_sfx.h"
#include "gun_view.h"

#define SIM_LCD_W           240
#define SIM_LCD_H           320
#define SIM_RADIUS          30      // 屏幕圆角，与 BSP 的全局圆角一致
#define SIM_BEZEL_PX        11      // 面板四周的"外壳"边框（按面板像素计）
#define SIM_TICK_MS         20u     // 动画周期，与固件主循环一致
#define SIM_BATTERY_PCT     87      // PC 上没有电量计，显示一个固定读数
#define SIM_KEY_QUEUE       16u

#define SIM_AUDIO_BUFFERS   4u
#define SIM_AUDIO_INFLIGHT  3u      // 同时挂在声卡上的缓冲数：约 45ms 提前量

#define WINDOW_CLASS        L"gun_pc_sim"
#define SELFTEST_SEED       0x12345678u

// MinGW-w64 的 winuser.h 没有这个小键盘回车。
#ifndef VK_NUMPADENTER
#define VK_NUMPADENTER 0x0E3
#endif

// --------------------------------------------------------------------------- 应用状态
static gun_t s_gun;
static gun_tap_tracker_t s_tap;
static bool s_view_dirty = true;
static bool s_frame_rendered;               // 自上次贴图以来 LVGL 是否画过新的一帧
static unsigned s_flush_count;              // LVGL 交出的帧数（自检用）
static unsigned s_play_count[GUN_SFX_COUNT];   // 自检用：每种音效起播了几次
static uint32_t s_last_tick_ms;

// 按键队列：窗口过程只入队，模型只在主循环里推进（与固件的输入队列同一个结构）。
static uint8_t s_keys[SIM_KEY_QUEUE];
static unsigned s_key_head;
static unsigned s_key_count;

// --------------------------------------------------------------------------- 窗口与位图
static HINSTANCE s_instance;
static HWND s_window;
static int s_scale = 2;
static HDC s_screen_dc;                     // 选中的 DIB 就是 LVGL 的帧缓冲
static HBITMAP s_screen_bitmap;
static HGDIOBJ s_old_bitmap;
static void *s_frame_bits;
static int s_client_w;
static int s_client_h;
static HRGN s_panel_region;
static HBRUSH s_bezel_brush;

// --------------------------------------------------------------------------- 声音
static gun_mixer_t s_mixer;                 // 只在音频线程里混音
static CRITICAL_SECTION s_mixer_lock;       // 主线程起播与音频线程混音互斥
static HWAVEOUT s_wave_out;
static WAVEHDR s_wave_header[SIM_AUDIO_BUFFERS];
static int16_t s_wave_samples[SIM_AUDIO_BUFFERS][GUN_MIX_CHUNK];
static volatile LONG s_wave_inflight;
static volatile LONG s_wave_written;
static volatile LONG s_mute_output;         // 自检的软件静音：不碰设备 / 应用音量
static volatile LONG s_audio_ready;
static volatile LONG s_audio_quit;
static HANDLE s_wave_done;
static HANDLE s_audio_thread;

static uint32_t clock_ms(void) {
    static LARGE_INTEGER frequency, started;
    if (frequency.QuadPart == 0) {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&started);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint32_t)((now.QuadPart - started.QuadPart) * 1000 / frequency.QuadPart);
}

static void queue_key(int key) {
    if (s_key_count >= SIM_KEY_QUEUE) return;
    s_keys[(s_key_head + s_key_count) % SIM_KEY_QUEUE] = (uint8_t)key;
    s_key_count++;
}

static int key_for_virtual(int virtual_key) {
    switch (virtual_key) {
    case VK_UP: return GUN_KEY_UP;
    case VK_DOWN: return GUN_KEY_DOWN;
    case VK_RETURN:
    case VK_NUMPADENTER:
    case VK_SPACE: return GUN_KEY_OK;
    default: return -1;
    }
}

// 面板可见区：逐行取 BSP 的圆角行跨度，与实机刷屏时的遮罩是同一个形状。
static HRGN build_panel_region(int origin_x, int origin_y) {
    const size_t bytes = sizeof(RGNDATAHEADER) + SIM_LCD_H * sizeof(RECT);
    RGNDATA *data = calloc(1, bytes);
    if (!data) return NULL;
    data->rdh.dwSize = sizeof(RGNDATAHEADER);
    data->rdh.iType = RDH_RECTANGLES;
    data->rdh.nCount = SIM_LCD_H;
    data->rdh.nRgnSize = SIM_LCD_H * sizeof(RECT);
    data->rdh.rcBound.left = origin_x;
    data->rdh.rcBound.top = origin_y;
    data->rdh.rcBound.right = origin_x + SIM_LCD_W * s_scale;
    data->rdh.rcBound.bottom = origin_y + SIM_LCD_H * s_scale;
    RECT *rects = (RECT *)data->Buffer;
    for (int y = 0; y < SIM_LCD_H; y++) {
        int32_t x1 = 0, x2 = -1;
        (void)bsp_display_rounded_row_span(y, SIM_LCD_W, SIM_LCD_H, SIM_RADIUS, &x1, &x2);
        rects[y].left = origin_x + x1 * s_scale;
        rects[y].top = origin_y + y * s_scale;
        rects[y].right = origin_x + (x2 + 1) * s_scale;
        rects[y].bottom = origin_y + (y + 1) * s_scale;
    }
    HRGN region = ExtCreateRegion(NULL, (DWORD)bytes, data);
    free(data);
    return region;
}

// RGB565（小端）帧缓冲，行序自上而下，与 LVGL 的 native 布局一致。
static void screen_create(void) {
    struct {
        BITMAPINFOHEADER header;
        DWORD masks[3];
    } info;
    memset(&info, 0, sizeof(info));
    info.header.biSize = sizeof(BITMAPINFOHEADER);
    info.header.biWidth = SIM_LCD_W;
    info.header.biHeight = -SIM_LCD_H;
    info.header.biPlanes = 1;
    info.header.biBitCount = 16;
    info.header.biCompression = BI_BITFIELDS;
    info.header.biSizeImage = SIM_LCD_W * SIM_LCD_H * 2;
    info.masks[0] = 0xF800;
    info.masks[1] = 0x07E0;
    info.masks[2] = 0x001F;

    HDC reference = CreateCompatibleDC(NULL);
    s_screen_bitmap = CreateDIBSection(reference, (BITMAPINFO *)&info, DIB_RGB_COLORS,
                                       &s_frame_bits, NULL, 0);
    s_screen_dc = CreateCompatibleDC(NULL);
    s_old_bitmap = SelectObject(s_screen_dc, s_screen_bitmap);
    DeleteDC(reference);
}

// 把面板贴到目标 DC：先铺外壳色，再按圆角区域裁剪后整数倍最近邻放大。
static void paint_screen(HDC target) {
    RECT all = { 0, 0, s_client_w, s_client_h };
    FillRect(target, &all, s_bezel_brush);
    if (!s_panel_region || !s_screen_dc) return;
    const int origin_x = (s_client_w - SIM_LCD_W * s_scale) / 2;
    const int origin_y = (s_client_h - SIM_LCD_H * s_scale) / 2;
    SelectClipRgn(target, s_panel_region);
    SetStretchBltMode(target, COLORONCOLOR);
    StretchBlt(target, origin_x, origin_y, SIM_LCD_W * s_scale, SIM_LCD_H * s_scale,
               s_screen_dc, 0, 0, SIM_LCD_W, SIM_LCD_H, SRCCOPY);
    SelectClipRgn(target, NULL);
}

static void present(void) {
    if (!s_window) return;
    HDC dc = GetDC(s_window);
    if (dc) {
        paint_screen(dc);
        ReleaseDC(s_window, dc);
    }
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_KEYDOWN: {
        const int key = key_for_virtual((int)wparam);
        if (key >= 0) {
            // 系统的按键重复（lParam 第 30 位）不触发：实体键按住也只算一次按下。
            if (!(lparam & (1L << 30))) queue_key(key);
            return 0;
        }
        if ((int)wparam == VK_ESCAPE) DestroyWindow(window);
        return 0;
    }
    case WM_KEYUP:
        return key_for_virtual((int)wparam) >= 0 ? 0 : DefWindowProcW(window, message, wparam, lparam);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        paint_screen(dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINTCLIENT:
        paint_screen((HDC)wparam);
        return 0;
    case WM_DESTROY:
        // 自检的第二阶段会主动关窗让主循环退出；句柄在这里清掉，之后不能再销毁一次。
        s_window = NULL;
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

// 96dpi 下放大 2 倍；高 DPI 屏按比例取整，始终保持最近邻的整数倍放大。
static int pick_scale(void) {
    SetProcessDPIAware();
    HDC screen = GetDC(NULL);
    const int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(NULL, screen);
    return (dpi * 2 + 48) / 96;
}

static void window_create(bool visible) {
    WNDCLASSW cls;
    memset(&cls, 0, sizeof(cls));
    cls.style = CS_OWNDC;
    cls.lpfnWndProc = window_proc;
    cls.hInstance = s_instance;
    cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    cls.lpszClassName = WINDOW_CLASS;
    RegisterClassW(&cls);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const int bezel = SIM_BEZEL_PX * s_scale;
    RECT rect = { 0, 0, SIM_LCD_W * s_scale + 2 * bezel, SIM_LCD_H * s_scale + 2 * bezel };
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    s_window = CreateWindowExW(0, WINDOW_CLASS,
        L"Glock 17 解压枪械模拟器 · PC 模拟器      "
        L"↑ 拉枪栓      ↓ 换弹匣      Enter / 空格 击发（双击三连发）      Esc 退出",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top, NULL, NULL, s_instance, NULL);
    if (!s_window) return;

    RECT client;
    GetClientRect(s_window, &client);
    s_client_w = client.right;
    s_client_h = client.bottom;
    s_bezel_brush = CreateSolidBrush(RGB(0x2B, 0x2F, 0x36));
    s_panel_region = build_panel_region((s_client_w - SIM_LCD_W * s_scale) / 2,
                                        (s_client_h - SIM_LCD_H * s_scale) / 2);
    if (visible) ShowWindow(s_window, SW_SHOW);
}

// 取出并分发窗口消息；窗口被关闭时返回 false。
static bool pump_messages(void) {
    MSG message;
    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) return false;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

// --------------------------------------------------------------------------- 声音
static void CALLBACK wave_out_done(HWAVEOUT handle, UINT message, DWORD_PTR instance,
                                   DWORD_PTR header_ptr, DWORD_PTR param2) {
    (void)handle;
    (void)instance;
    (void)header_ptr;
    (void)param2;
    if (message == WOM_DONE) {
        InterlockedDecrement(&s_wave_inflight);
        SetEvent(s_wave_done);
    }
}

// 混一块 15ms。没有声音时是静音：流一直在跑，新音效不用等设备启动。
static void audio_fill(unsigned index) {
    EnterCriticalSection(&s_mixer_lock);
    gun_mixer_mix(&s_mixer, s_wave_samples[index], GUN_MIX_CHUNK);
    LeaveCriticalSection(&s_mixer_lock);
    if (InterlockedCompareExchange(&s_mute_output, 0, 0)) {
        memset(s_wave_samples[index], 0, sizeof(s_wave_samples[index]));
        return;
    }
    // 整机音量与固件给 codec 的百分比一致。
    for (int i = 0; i < GUN_MIX_CHUNK; i++) {
        s_wave_samples[index][i] =
            (int16_t)(s_wave_samples[index][i] * GUN_AUDIO_VOLUME_PCT / 100);
    }
}

static DWORD WINAPI audio_thread(LPVOID argument) {
    (void)argument;
    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = GUN_SFX_RATE;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = GUN_SFX_RATE * 2;

    if (waveOutOpen(&s_wave_out, WAVE_MAPPER, &format, (DWORD_PTR)wave_out_done, 0,
                    CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
        s_wave_out = NULL;
        return 0;
    }
    InterlockedExchange(&s_audio_ready, 1);

    // 轮转使用 SIM_AUDIO_BUFFERS 块缓冲。同一时刻最多挂 SIM_AUDIO_INFLIGHT 块在声卡上
    // （约 45ms），所以下一块轮到的缓冲一定已经播完；再多挂，新触发的声音就得排队。
    unsigned next = 0;
    while (!s_audio_quit) {
        while (!s_audio_quit &&
               (unsigned)InterlockedCompareExchange(&s_wave_inflight, 0, 0) < SIM_AUDIO_INFLIGHT) {
            WAVEHDR *header = &s_wave_header[next];
            if (header->dwFlags & WHDR_PREPARED) {
                waveOutUnprepareHeader(s_wave_out, header, sizeof(*header));
            }
            audio_fill(next);
            memset(header, 0, sizeof(*header));
            header->lpData = (LPSTR)s_wave_samples[next];
            header->dwBufferLength = sizeof(s_wave_samples[next]);
            if (waveOutPrepareHeader(s_wave_out, header, sizeof(*header)) != MMSYSERR_NOERROR ||
                waveOutWrite(s_wave_out, header, sizeof(*header)) != MMSYSERR_NOERROR) {
                break;      // 设备暂时不接受：等一会儿再试，不忙等
            }
            InterlockedIncrement(&s_wave_inflight);
            InterlockedIncrement(&s_wave_written);
            next = (next + 1) % SIM_AUDIO_BUFFERS;
        }
        WaitForSingleObject(s_wave_done, 50);
        ResetEvent(s_wave_done);
    }

    waveOutReset(s_wave_out);
    for (unsigned i = 0; i < SIM_AUDIO_BUFFERS; i++) {
        if (s_wave_header[i].dwFlags & WHDR_PREPARED) {
            waveOutUnprepareHeader(s_wave_out, &s_wave_header[i], sizeof(WAVEHDR));
        }
    }
    waveOutClose(s_wave_out);
    s_wave_out = NULL;
    return 0;
}

static void sim_audio_start(void) {
    gun_mixer_init(&s_mixer);
    InitializeCriticalSection(&s_mixer_lock);
    s_wave_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!s_wave_done) return;
    s_audio_thread = CreateThread(NULL, 0, audio_thread, NULL, 0, NULL);
}

static void sim_audio_stop(void) {
    InterlockedExchange(&s_audio_quit, 1);
    if (s_wave_done) SetEvent(s_wave_done);
    if (s_audio_thread) {
        WaitForSingleObject(s_audio_thread, 2000);
        CloseHandle(s_audio_thread);
        s_audio_thread = NULL;
    }
    if (s_wave_done) {
        CloseHandle(s_wave_done);
        s_wave_done = NULL;
    }
    DeleteCriticalSection(&s_mixer_lock);
}

static void sim_audio_play(gun_sfx_id_t id) {
    s_play_count[id]++;
    if (!InterlockedCompareExchange(&s_audio_ready, 0, 0)) return;
    EnterCriticalSection(&s_mixer_lock);
    gun_mixer_play(&s_mixer, gun_sfx[id].pcm, gun_sfx[id].samples, gun_sfx_gain_q8(id));
    LeaveCriticalSection(&s_mixer_lock);
}

// --------------------------------------------------------------------------- 主循环
// 自检第二阶段的"剧本"：按真实时间表把按键放进队列，最后一项关窗让主循环退出。
typedef struct {
    uint32_t at_ms;
    int virtual_key;      // 0 = 结束
} script_step_t;

static const script_step_t SCRIPT[] = {
    { 200, VK_UP },        // 拉栓上膛
    { 900, VK_RETURN },    // 击发
    { 1050, VK_RETURN },   // 150ms 后再按一下：双击，补 2 发
    { 2600, 0 },
};
static bool s_script_active;
static unsigned s_script_step;
static uint32_t s_script_started_ms;
static uint32_t s_max_tick_gap_ms;          // 动画期间相邻两轮的最大间隔（ms）

static void script_tick(void) {
    const uint32_t elapsed = clock_ms() - s_script_started_ms;
    while (s_script_step < sizeof(SCRIPT) / sizeof(SCRIPT[0]) && elapsed >= SCRIPT[s_script_step].at_ms) {
        const int key = SCRIPT[s_script_step].virtual_key;
        s_script_step++;
        if (key == 0) {
            DestroyWindow(s_window);
            return;
        }
        queue_key(key_for_virtual(key));
    }
}

// 与固件主循环同一条规则：先处理积压的按键，再由 gun_step_ms 决定这一轮推进多久。
// now_ms 既是步长的基准，也是双击窗口用的时刻。
static void app_tick(uint32_t now_ms) {
    if (gun_animating(&s_gun) && now_ms - s_last_tick_ms > s_max_tick_gap_ms) {
        s_max_tick_gap_ms = now_ms - s_last_tick_ms;
    }
    bool had_input = false;
    while (s_key_count > 0) {
        const uint8_t key = s_keys[s_key_head];
        s_key_head = (s_key_head + 1) % SIM_KEY_QUEUE;
        s_key_count--;
        had_input = true;
        (void)gun_handle_press(&s_gun, &s_tap, (gun_key_t)key, now_ms);
    }
    s_view_dirty = s_view_dirty || had_input || gun_animating(&s_gun);
    gun_advance(&s_gun, gun_step_ms(&s_gun, had_input, now_ms - s_last_tick_ms));
    s_last_tick_ms = now_ms;
    for (gun_event_t event; (event = gun_next_event(&s_gun)) != GUN_EV_NONE;) {
        const gun_sfx_id_t sfx = gun_sfx_for_event(event);
        if (sfx != GUN_SFX_COUNT) sim_audio_play(sfx);
    }
    if (s_view_dirty) {
        gun_view_update(&s_gun, SIM_BATTERY_PCT);
        s_view_dirty = false;
    }
}

static void flush_done(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
    LV_UNUSED(area);
    LV_UNUSED(pixels);
    s_frame_rendered = true;
    s_flush_count++;
    lv_display_flush_ready(display);
}

static void lvgl_setup(uint32_t seed) {
    lv_init();
    lv_tick_set_cb(clock_ms);
    lv_display_t *display = lv_display_create(SIM_LCD_W, SIM_LCD_H);
    lv_display_set_flush_cb(display, flush_done);
    lv_display_set_buffers(display, s_frame_bits, NULL, SIM_LCD_W * SIM_LCD_H * 2,
                           LV_DISPLAY_RENDER_MODE_DIRECT);

    gun_init(&s_gun, seed);
    memset(&s_tap, 0, sizeof(s_tap));
    gun_view_create();
}

static int run_window(void) {
    for (;;) {
        if (s_script_active) script_tick();
        if (!pump_messages()) return 0;
        const uint32_t now = clock_ms();
        if (gun_animating(&s_gun) && now - s_last_tick_ms < SIM_TICK_MS - 1u) {
            // 还没到下一个动画周期：小睡 1ms，有消息立刻醒。
            MsgWaitForMultipleObjectsEx(0, NULL, 1, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        app_tick(now);
        // 只有 LVGL 真的画了新的一帧才贴图；动画期间主循环每毫秒都会转一圈。
        s_frame_rendered = false;
        lv_timer_handler();
        if (s_frame_rendered) present();
        // 静止时与固件一样阻塞到有输入为止，不空转。
        if (!gun_animating(&s_gun)) WaitMessage();
    }
}

// --------------------------------------------------------------------------- 自检
// 不显示窗口。按键通过 PostMessage 走真实的窗口过程和按键队列，时间由合成时钟推进，
// 所以流程可复现；每个关键状态截一帧（与窗口 WM_PAINT 用同一个贴图函数）。GUI 子系统的
// 程序不一定能把文字打到终端，所以结果写进 DIR\selftest.log，退出码 0 表示通过。
static unsigned s_failures;
static uint32_t s_fake_clock_ms;
static FILE *s_log;

// 原始帧缓冲的 FNV-1a：帧与帧之间它有没有变，能直接看出 LVGL 有没有重绘。
static uint32_t frame_checksum(void) {
    const uint8_t *bytes = (const uint8_t *)s_frame_bits;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < (size_t)SIM_LCD_W * SIM_LCD_H * 2u; i++) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

static void selftest_log(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    if (s_log) {
        va_start(arguments, format);
        vfprintf(s_log, format, arguments);
        va_end(arguments);
        fflush(s_log);
    }
}

#define CHECK(condition) do { \
        if (!(condition)) { \
            selftest_log("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            s_failures++; \
        } \
    } while (0)

static void selftest_post(int virtual_key) {
    PostMessageW(s_window, WM_KEYDOWN, (WPARAM)virtual_key, 0);
    PostMessageW(s_window, WM_KEYUP, (WPARAM)virtual_key, 0);
}

// 以动画周期为步长推进（最后不足一步的余量也走一轮），与窗口模式的节奏一致。
static void selftest_run(uint32_t ms) {
    while (ms) {
        const uint32_t step = ms > SIM_TICK_MS ? SIM_TICK_MS : ms;
        ms -= step;
        s_fake_clock_ms += step;
        (void)pump_messages();
        app_tick(s_fake_clock_ms);
    }
}

// 第二阶段：走真实的窗口主循环（lv_timer_handler 刷新、贴图、空闲时阻塞、音频线程），
// 按键按真实时间表注入。窗口依然不显示，声卡音量设为 0：既不弹窗也不出声。
static void selftest_live(void) {
    timeBeginPeriod(1);
    sim_audio_start();
    // 没有声卡的机器上音频是可选项：打不开就跳过音频相关的检查。
    for (int i = 0; i < 100 && !InterlockedCompareExchange(&s_audio_ready, 0, 0); i++) Sleep(10);
    const bool audio = InterlockedCompareExchange(&s_audio_ready, 0, 0) != 0;
    // 软件静音，绝不调用 waveOutSetVolume：Windows 的音量合成器按应用记住音量级别，
    // 之前把自检进程的音量置 0，同一个 exe 之后的正常启动也被跟着静音了。
    InterlockedExchange(&s_mute_output, 1);

    const unsigned flushes_before = s_flush_count;
    // 从一把全新的枪开始，这一阶段的期望值不依赖第一阶段留下的状态。
    gun_init(&s_gun, SELFTEST_SEED ^ 0xA5A5A5A5u);
    memset(&s_tap, 0, sizeof(s_tap));
    s_view_dirty = true;
    s_max_tick_gap_ms = 0;
    s_script_active = true;
    s_script_step = 0;
    s_script_started_ms = clock_ms();
    s_last_tick_ms = s_script_started_ms;
    SetTimer(s_window, 1, 20, NULL);         // 空闲时让 WaitMessage 每 20ms 醒一次
    run_window();
    s_script_active = false;

    selftest_log("live loop: %u frames, longest animation tick gap %u ms, audio %s\n",
                 s_flush_count - flushes_before, s_max_tick_gap_ms,
                 audio ? "streaming at zero volume" : "device unavailable");
    CHECK(s_gun.shots == 3 && s_gun.mag == 13 && s_gun.chamber);
    CHECK(s_flush_count >= flushes_before + 5);
    if (audio) CHECK(s_wave_written >= 20);

    sim_audio_stop();
    timeEndPeriod(1);
}

// 先同步重绘再截图：窗口模式靠 lv_timer_handler() 刷新，自检不能依赖定时器。
static void selftest_capture(const char *directory, const char *name) {
    lv_refr_now(NULL);
    selftest_log("capture %-22s frame %08x  flushes %3u  status %d  %u+%d  shots %lu\n",
                 name, frame_checksum(), s_flush_count, (int)gun_status(&s_gun),
                 (unsigned)s_gun.mag, (int)s_gun.chamber, (unsigned long)s_gun.shots);
    struct {
        BITMAPINFOHEADER header;
        DWORD masks[3];
    } info;
    memset(&info, 0, sizeof(info));
    info.header.biSize = sizeof(BITMAPINFOHEADER);
    info.header.biWidth = s_client_w;
    info.header.biHeight = -s_client_h;
    info.header.biPlanes = 1;
    info.header.biBitCount = 32;
    info.header.biCompression = BI_BITFIELDS;
    info.header.biSizeImage = (DWORD)s_client_w * (DWORD)s_client_h * 4u;
    info.masks[0] = 0x00FF0000;
    info.masks[1] = 0x0000FF00;
    info.masks[2] = 0x000000FF;

    HDC reference = CreateCompatibleDC(NULL);
    void *bits = NULL;
    HBITMAP bitmap = CreateDIBSection(reference, (BITMAPINFO *)&info, DIB_RGB_COLORS, &bits, NULL, 0);
    DeleteDC(reference);
    if (!bitmap || !bits) return;
    HDC dc = CreateCompatibleDC(NULL);
    HGDIOBJ old = SelectObject(dc, bitmap);
    paint_screen(dc);
    GdiFlush();

    char path[1024];
    snprintf(path, sizeof(path), "%s\\%s.bmp", directory, name);
    FILE *file = fopen(path, "wb");
    if (file) {
        const DWORD header_bytes = (DWORD)sizeof(info);
        const DWORD pixels_bytes = info.header.biSizeImage;
        BITMAPFILEHEADER file_header;
        memset(&file_header, 0, sizeof(file_header));
        file_header.bfType = 0x4D42;
        file_header.bfOffBits = sizeof(BITMAPFILEHEADER) + header_bytes;
        file_header.bfSize = file_header.bfOffBits + pixels_bytes;
        fwrite(&file_header, 1, sizeof(file_header), file);
        fwrite(&info, 1, header_bytes, file);
        fwrite(bits, 1, pixels_bytes, file);
        fclose(file);
    }

    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(bitmap);
}

static int run_selftest(const char *dump_dir) {
    char log_path[1024];
    snprintf(log_path, sizeof(log_path), "%s\\selftest.log", dump_dir);
    s_log = fopen(log_path, "w");

    s_fake_clock_ms = 1000;
    s_last_tick_ms = s_fake_clock_ms;
    app_tick(s_fake_clock_ms);
    selftest_capture(dump_dir, "01_fresh");
    CHECK(gun_status(&s_gun) == GUN_STATUS_UNCHAMBERED);

    // 上键：拉栓上膛；拉到一半和复位后各截一帧。
    selftest_post(VK_UP);
    selftest_run(SIM_TICK_MS);
    CHECK(gun_status(&s_gun) == GUN_STATUS_RACKING);
    selftest_run(140);
    selftest_capture(dump_dir, "02_racking");
    selftest_run(120);
    // 拉栓已结束（250ms），但距第一次按下还不到 300ms：窗口内的第二下不能当成新的拉栓。
    selftest_post(VK_UP);
    selftest_run(400);
    CHECK(s_gun.chamber && s_gun.mag == 16 && s_gun.slide == 0);
    CHECK(s_play_count[GUN_SFX_RACK_BACK] == 1 && s_play_count[GUN_SFX_RACK_FWD] == 1);
    selftest_capture(dump_dir, "03_ready");

    // OK 单击：按键后的第一帧就要是最大的枪口焰（固件修过"首帧跳过 50ms"的 bug）。
    selftest_post(VK_RETURN);
    selftest_run(SIM_TICK_MS - 1u);
    selftest_capture(dump_dir, "04_shot_first_frame");
    CHECK(s_gun.shots == 1 && s_gun.flash_ms > 0);
    // 距第一下 200ms 的第二下：双击，再补 2 发。
    selftest_run(180);
    selftest_post(VK_RETURN);
    selftest_run(40);
    selftest_capture(dump_dir, "05_burst");
    selftest_run(2000);
    CHECK(s_gun.shots == 3 && s_gun.mag == 13 && s_gun.chamber);
    CHECK(s_play_count[GUN_SFX_SHOT] == 3);

    // 一直打到空仓挂机。
    unsigned guard = 0;
    while (gun_status(&s_gun) != GUN_STATUS_LOCKED && guard++ < 40) {
        selftest_run(400);              // 距上一次按下超过双击窗口，每次都算单击
        selftest_post(VK_RETURN);
        selftest_run(200);
    }
    selftest_run(2000);
    CHECK(gun_status(&s_gun) == GUN_STATUS_LOCKED);
    CHECK(s_gun.mag == 0 && !s_gun.chamber && s_gun.shots == 17);
    CHECK(s_play_count[GUN_SFX_LOCKBACK] == 1);
    selftest_capture(dump_dir, "06_locked");

    // 下键：换弹匣，挂机的套筒被释放上膛。
    selftest_post(VK_DOWN);
    selftest_run(330);
    selftest_capture(dump_dir, "07_reload");
    CHECK(gun_status(&s_gun) == GUN_STATUS_RELOADING);
    selftest_run(600);
    CHECK(s_gun.mag == 16 && s_gun.chamber && !s_gun.locked);
    CHECK(gun_status(&s_gun) == GUN_STATUS_READY);
    CHECK(s_play_count[GUN_SFX_MAG_IN] == 1 && s_play_count[GUN_SFX_CHAMBER] == 1);
    selftest_capture(dump_dir, "08_reloaded");

    selftest_live();

    selftest_log("gun pc sim self-test: %s (%u failure%s), frames in %s\n",
                 s_failures ? "FAIL" : "PASS", s_failures, s_failures == 1 ? "" : "s", dump_dir);
    if (s_log) fclose(s_log);
    return s_failures ? 1 : 0;
}

// --------------------------------------------------------------------------- 入口
// 本程序是 GUI 子系统：从终端启动时把输出接回父控制台，双击启动时没有控制台，静默。
static void attach_console(void) {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
    }
}

// MinGW-w64 把入口声明成 ANSI 签名；命令行统一用宽字符 API 解析，不依赖这个参数。
int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command_line, int show) {
    (void)previous;
    (void)command_line;
    (void)show;
    s_instance = instance;

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool selftest = false;
    bool mute = false;
    char dump_dir[1024] = ".";
    if (argv) {
        for (int i = 1; i < argc; i++) {
            if (wcscmp(argv[i], L"--selftest") == 0) {
                selftest = true;
                if (i + 1 < argc) {
                    WideCharToMultiByte(CP_ACP, 0, argv[i + 1], -1, dump_dir, sizeof(dump_dir) - 1,
                                        NULL, NULL);
                }
            } else if (wcscmp(argv[i], L"--mute") == 0) {
                mute = true;
            }
        }
        LocalFree(argv);
    }
    if (selftest) attach_console();

    s_scale = selftest ? 2 : pick_scale();
    if (selftest) {
        screen_create();
        lvgl_setup(SELFTEST_SEED);
        window_create(false);
        const int result = run_selftest(dump_dir);
        if (s_window) DestroyWindow(s_window);
        return result;
    }

    screen_create();
    lvgl_setup(clock_ms() ^ (uint32_t)GetTickCount());
    window_create(true);
    if (!s_window) {
        attach_console();
        puts("gun pc sim: window creation failed");
        return 1;
    }

    timeBeginPeriod(1);              // 动画周期 20ms，需要 1ms 的定时精度
    if (!mute) sim_audio_start();    // --mute：只看画面不出声（音频任务不启动，起播调用变成空操作）
    s_last_tick_ms = clock_ms();
    run_window();
    sim_audio_stop();
    timeEndPeriod(1);
    if (s_window) DestroyWindow(s_window);
    return 0;
}
