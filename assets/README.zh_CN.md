<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# 资源目录（Assets）

本目录集中存放可复用的资源（字库、图片、音乐、电池参数等），按资源类型分子目录管理。每个资源放在其类型对应的子目录，并记录放置路径、命名方式、集成方式与来源/许可。二进制资源（字体、图片、音频）不属于纯 markdown 文档，请勿与文档混放。涉及版权/授权的资源需注明来源与许可。

## 字库（fonts）

可复用的字库文件与生成的字库源码放在 `fonts/`。

- 命名要能反映字族、字重、字级与格式。
- 记录来源、许可、字符范围、转换命令与目标放置路径。
- 添加字库前评估 Flash 与内部 RAM 影响；ESP32-C3 无 PSRAM。
- 不提交许可不允许分发的字库。

Glock 17 枪械模拟器内嵌两份生成的字库子集。

| 文件 | 字符范围与格式 | 用途与来源 |
| --- | --- | --- |
| [`fonts/gun_font_14.c`](fonts/gun_font_14.c)、[`fonts/gun_font_18.c`](fonts/gun_font_18.c) | LVGL `fmt_txt` 点阵，4 bpp，14 px 与 18 px，各 120 个码位：ASCII `0x20`-`0x7E`，加上状态面板与底部提示实际显示的 25 个非 ASCII 字符 | 模拟器的界面文字（`main/gun_view.c`），由 `main/CMakeLists.txt` 编入 `main` 组件。用 `python tools/gen_gun_font.py` 从思源黑体 Noto Sans SC 的 Regular 字重生成（SIL Open Font License 1.1，© 2014-2021 Adobe）。码位清单扫描自 `main/` 下的字符串字面量，改动界面文案后需要重新运行生成脚本。 |

## 图片（images）

可复用的源图与生成的显示资产放在 `images/`。

| 文件 | 尺寸与格式 | 用途与来源 |
| --- | --- | --- |
| [`images/home.jpg`](images/home.jpg) | 3840 × 2160，JPEG | 嵌入中英文项目 README 的产品主图，突出 AI Passport 产品形象与开放、人人可创作的理念。 |
| [`images/readme-hardware-specs.png`](images/readme-hardware-specs.png) | 2172 × 724，PNG RGBA | 保留为可选技术参考图，不再用于首页主视觉。于 2026-09-17 使用内置图像生成工具为本仓库生成；已根据文档中的硬件能力契约核对图中的六项标签与参数。 |
| [`images/logo-wordmark.png`](images/logo-wordmark.png) | 1648 × 336，PNG RGBA | 从仓库原始 `images/logo.png` 中精确裁切并去除背景的黑色字标；用于中英文项目 README 的浅色主题。 |
| [`images/logo-wordmark-dark.png`](images/logo-wordmark-dark.png) | 1648 × 336，PNG RGBA | 提取字标的白色版本；README 使用 `<picture>` 在 GitHub 深色主题下显示。 |
| [`images/gun/source/manifest.json`](images/gun/source/manifest.json) 及同目录的 25 张 PNG | 480 × 480，PNG RGBA | CC0（公有领域）Glock 17 模型 `glock_ct.glb`（来自 Poly Pizza）的分层软件渲染：静止的底把与内腔、套筒 17 个行程位置、弹匣 6 个下落位置，以及相机与锚点清单。从本次移植所依据的参考模拟器原样复制。 |
| [`images/gun/generated/`](images/gun/generated/) | PNG RGBA 预览图，最大 172 × 116 px | 供审阅的预览图，对应 `python tools/gen_gun_assets.py` 输出到 `main/gun_assets_sprites.c` 的 34 张 RGB565A8 精灵（348 KB，直接从 flash 读取）：上方源图经 Lanczos 重采样到统一的 218 px 网格并按 alpha 包围盒裁切，另加程序化生成的枪口焰、弹壳与子弹精灵。固件直接链接这些数组，不读取这里的 PNG。 |
| [`images/gun/preview.png`](images/gun/preview.png) | 984 × 320，PNG RGB | 嵌入中英文根 README 的界面预览：模拟器的四张离板 LVGL 渲染图（未上膛、击发、三连发、空仓挂机），不是实机照片。 |

- 使用描述性命名，并记录尺寸、像素格式、转换步骤与目标路径。
- 优先采用适合 240 × 320 RGB565 显示的格式，并纳入 Flash 与内部 RAM 考量。
- 许可允许时保留可编辑源文件，并记录来源与许可。
- 图片中不得包含设备二维码秘密、凭证或个人数据。

## 音乐与音效（music）

可复用的音乐与音效源码放在 `music/`。

- 记录来源、许可、采样率、位深、声道、转换命令与目标路径。
- 与当前 BSP 音频路径匹配时优先采用 16 kHz、16 位单声道 PCM。
- 嵌入音频前评估 Flash 与内部 RAM 成本；长录音应流式或分块。
- 无再分发许可不提交媒体文件。

模拟器在 `music/gun/` 下的 9 个音效是合成的 PCM，不是录音：`shot`、`rack_back`、`rack_fwd`、`dry_fire`、`lockback`、`mag_release`、`mag_drop`、`mag_in`、`chamber`。参考项目的 `tools/gensfx.py` 以固定种子在 44.1 kHz 下生成；`python tools/gen_gun_assets.py --import-sfx <参考项目>/assets/audio` 把它们重采样为 16 kHz、16 位单声道 WAV（合计 27.5 KB），并在同一次运行中以内嵌 `int16` 数组的形式写入 `main/gun_assets_sfx.c`。

## 电池参数（battery）

[`battery/wanli-500mah-profile2-xil40x-20261020.txt`](battery/wanli-500mah-profile2-xil40x-20261020.txt)
保存万锂新能源 500 mAh 电芯的 CW2017 参数（profile2、XIL40X、2026-10-20）。
该文件是项目提供的 `喜梨_智能工卡_万锂新能源500mAh_profile2_XIL40X_20261020.txt`
的原样副本，按维护者要求保留用于本次固件更新；原文件没有附带单独的许可说明。

格式为 80 行两位十六进制数字，每行一个字节，按寄存器顺序排列。
BSP 在 `components/bsp/src/bsp_battery.c` 中嵌入这 80 字节，主机检查会验证
源文件及数组内容完全一致。文本文件 SHA-256：
`7ea96eba4634f4495a37c25ffacd54c1deaa0693b162c892d671a2ba68460919`。
解码后 80 字节 SHA-256：
`fa7365671093ef449c5bdcfb4adb279e3d275f888109f50b6b2f21e9b96220d5`。
这是电量计参数，不是充电配置，也不能通用于所有 500 mAh 电芯；详见
[硬件指南](../docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.zh_CN.md#9-cw2017-电池计)。
