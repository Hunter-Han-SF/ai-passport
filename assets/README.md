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

The Glock 17 simulator embeds two generated subsets.

| File | Coverage and format | Use and source |
| --- | --- | --- |
| [`fonts/gun_font_14.c`](fonts/gun_font_14.c), [`fonts/gun_font_18.c`](fonts/gun_font_18.c) | LVGL `fmt_txt` bitmaps, 4 bpp, 14 px and 18 px, 120 code points each: ASCII `0x20`-`0x7E` plus the 25 non-ASCII characters shown by the status panel and the hint line | Simulator UI text in `main/gun_view.c`, compiled into the `main` component by `main/CMakeLists.txt`. Generated with `python tools/gen_gun_font.py` from Noto Sans SC, Regular weight (SIL Open Font License 1.1, © 2014-2021 Adobe). The code-point list is scanned from the string literals under `main/`, so re-run the generator whenever a display string changes. |

## Images

Store reusable source images and generated display assets in `images/`.

| File | Dimensions and format | Use and source |
| --- | --- | --- |
| [`images/home.jpg`](images/home.jpg) | 3840 × 2160, JPEG | Product hero image embedded in both project README files to foreground AI Passport and its open, maker-oriented identity. |
| [`images/readme-hardware-specs.png`](images/readme-hardware-specs.png) | 2172 × 724, PNG RGBA | Optional technical infographic retained as a reference asset; it is no longer used as the homepage hero. Generated for this repository with the built-in image generation tool on 2026-09-17; the six labels and values were checked against the documented hardware contract. |
| [`images/logo-wordmark.png`](images/logo-wordmark.png) | 1648 × 336, PNG RGBA | Transparent black wordmark extracted from the repository's original `images/logo.png`; embedded in both project README files for light backgrounds. |
| [`images/logo-wordmark-dark.png`](images/logo-wordmark-dark.png) | 1648 × 336, PNG RGBA | White version of the extracted wordmark, used by the README `<picture>` element when GitHub is in dark mode. |
| [`images/gun/source/manifest.json`](images/gun/source/manifest.json) and the 25 PNGs beside it | 480 × 480, PNG RGBA | Layered software renders of the CC0 (public domain) Glock 17 model `glock_ct.glb` from Poly Pizza: the frame and the inner core at rest, the slide in 17 stroke positions and the magazine in 6 drop positions, plus the camera and anchor manifest. Copied unchanged from the reference simulator this application was ported from. |
| [`images/gun/generated/`](images/gun/generated/) | PNG RGBA previews, up to 172 × 116 px | Review previews of the 34 RGB565A8 sprites that `python tools/gen_gun_assets.py` emits to `main/gun_assets_sprites.c` (348 KB, read from flash): the sources above resampled with Lanczos onto one common 218 px grid and cropped to their alpha bounding boxes, plus procedural muzzle-flash, casing and ammunition-round sprites. The firmware links the arrays directly and never reads these PNGs. |
| [`images/gun/preview.png`](images/gun/preview.png) | 984 × 320, PNG RGB | UI preview embedded in both root README files: four off-device LVGL renders of the simulator (unchambered, firing, burst, locked back). It is not a photograph of the device. |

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

The simulator's nine effects in `music/gun/` are synthesized PCM, not recordings: `shot`, `rack_back`, `rack_fwd`, `dry_fire`, `lockback`, `mag_release`, `mag_drop`, `mag_in` and `chamber`. The reference project's `tools/gensfx.py` produced them at 44.1 kHz with a fixed seed; `python tools/gen_gun_assets.py --import-sfx <reference>/assets/audio` resamples them to 16 kHz, 16-bit mono WAV (27.5 KB in total) and the same run embeds them as `int16` arrays in `main/gun_assets_sfx.c`.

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
