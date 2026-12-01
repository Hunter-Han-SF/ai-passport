<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Assets

This directory stores reusable fonts, images, music, sound effects, and battery profiles, organized by asset type.

Keep each asset in the matching subdirectory and document its destination, naming, integration method, and source/license. Do not mix binary assets with Markdown documentation.

## Fonts

Store reusable font files and generated font sources in `fonts/`.

- Use descriptive names that include the family, weight, size, and format when relevant.
- Document the source, license, character range, conversion command, and expected destination.
- Check Flash and internal-RAM impact before adding a font; the ESP32-C3 has no PSRAM.
- Do not commit fonts whose license does not permit redistribution.

| File | Metrics and format | Source, license, and generation |
| --- | --- | --- |
| `fonts/tarantula_font_14.c` | 12 px raster (`line_height = 16`), 705 glyphs, PLAIN 4 bpp, 44.7 KB Flash | Generated via `python tools/gen_tarantula_fonts.py` from Noto Sans CJK SC Regular (SIL Open Font License 1.1); covers ASCII `0x20-0x7E` plus all non-ASCII strings scanned from `main/` (`FORMAT0_TINY` + `SPARSE_TINY`). |
| `fonts/tarantula_font_18.c` | 16 px raster (`line_height = 20`), 705 glyphs, PLAIN 4 bpp, 77.3 KB Flash | Generated via `python tools/gen_tarantula_fonts.py` from Noto Sans CJK SC Regular (SIL Open Font License 1.1); covers ASCII `0x20-0x7E` plus all non-ASCII strings scanned from `main/` (`FORMAT0_TINY` + `SPARSE_TINY`). |

## Images

Store reusable source images and generated display assets in `images/`.

| File | Dimensions and format | Use and source |
| --- | --- | --- |
| [`images/home.jpg`](images/home.jpg) | 3840 × 2160, JPEG | Product hero image embedded in both project README files to foreground AI Passport and its open, maker-oriented identity. |
| [`images/readme-hardware-specs.png`](images/readme-hardware-specs.png) | 2172 × 724, PNG RGBA | Optional technical infographic retained as a reference asset; it is no longer used as the homepage hero. Generated for this repository with the built-in image generation tool on 2026-09-17; the six labels and values were checked against the documented hardware contract. |
| [`images/logo-wordmark.png`](images/logo-wordmark.png) | 1648 × 336, PNG RGBA | Transparent black wordmark extracted from the repository's original `images/logo.png`; embedded in both project README files for light backgrounds. |
| [`images/logo-wordmark-dark.png`](images/logo-wordmark-dark.png) | 1648 × 336, PNG RGBA | White version of the extracted wordmark, used by the README `<picture>` element when GitHub is in dark mode. |
| `images/tarantula/*.png` | 15 PNG masters (896 × 1200 habitats, 1024 × 1024 isolated spiders/molt, 1200 × 896 collectibles, extracted exuvia/egg/prey props) | Hand-drawn colored-pencil master artwork generated with the built-in image generation tool for the Tarantula Velvet Den application; converted by `python tools/gen_tarantula_assets.py` into `main/tarantula_assets_{bg,sprites,icons}.c` (`RGB565` habitats and `RGB565A8` props, sky sprites, codex portraits, and icons). |
| `main/tarantula_assets_sp3d.c` | 8 morphology banks × 28 tight-cropped `RGB565A8` frames (~4.30 MB Flash, 0 extra SRAM) | Baked by `python tools/gen_sp3d_assets.py` (`build_tarantula_pencil_rig` / `render_tarantula_pencil_3d` colored-pencil 3D skeletal IK rig for the 7 tarantula banks matching the hand-drawn colored-pencil masters, and `build_jumping_spider_rig_v4` / `render_spider_3d_v4` unchanged for the Black Velvet Jumping Spider bank). Frames are drawn 1:1 natively without 2D bitmap scaling or rotation. |
| `images/tarantula/rig_<species>.json` | Optional experimental 2D cut-out rig in illustration pixels (body polygons, limb centrelines with joint radii, z order) | Retained for `tools/gen_cutout_assets.py`; not used by the active `tools/gen_sp3d_assets.py` firmware bake. |

- Use descriptive names and document dimensions, pixel format, conversion steps, and destination.
- Prefer formats suitable for the 240 × 320 RGB565 display and account for Flash and internal RAM.
- Preserve editable sources where licensing permits, and record the source and license.
- Never commit device QR secrets, credentials, or personal data in images.

## Music and sound effects

Store reusable music and sound-effect sources in `music/`.

- Document the source, license, sample rate, bit depth, channels, conversion command, and destination.
- Prefer 16 kHz, 16-bit mono PCM when it matches the current BSP audio path.
- Check Flash and internal-RAM cost before embedding audio; stream or chunk long recordings.
- Do not commit media without redistribution permission.

## Battery profiles

[`battery/wanli-500mah-profile2-xil40x-20261020.txt`](battery/wanli-500mah-profile2-xil40x-20261020.txt)
contains the supplied CW2017 profile for the Wanli New Energy 500 mAh cell
(profile2, XIL40X, 2026-10-20). It is an unchanged copy of the project-supplied
file, retained at the maintainer's request for this firmware update. Its
original filename is recorded in the paired Chinese document. No separate
license was included in the supplied file.

The format is 80 lines of two hexadecimal digits, one byte per line in register
order. The BSP embeds those bytes in `components/bsp/src/bsp_battery.c`; the
host gate checks the source file and initializer for an exact match. Text-file
SHA-256: `7ea96eba4634f4495a37c25ffacd54c1deaa0693b162c892d671a2ba68460919`.
Decoded 80-byte SHA-256:
`fa7365671093ef449c5bdcfb4adb279e3d275f888109f50b6b2f21e9b96220d5`.
This is a fuel-gauge profile, not a charging configuration or a generic profile
for every 500 mAh cell; see the [hardware guide](../docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md#9-cw2017-fuel-gauge).
