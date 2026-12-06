#!/usr/bin/env python3
"""Generate the gun simulator's panel assets from the sources under assets/.

Sprites
    assets/images/gun/source/*.png are 480 px layered renders of the CC0 Glock 17
    model produced with a software rasterizer: the frame and inner core at rest,
    the slide in 17 stroke positions and the magazine in 6 drop positions. All
    of them share one camera, so they are resampled on one common grid, cropped to
    their alpha bounding boxes and written as LVGL RGB565A8 arrays. The muzzle,
    ejection-port and magazine anchors and every frame's origin are measured from
    the alpha masks instead of being typed in by eye.

Sounds
    ``--import-sfx DIR`` converts the 44.1 kHz WAV effects in DIR to the 16 kHz
    16-bit mono PCM used by the BSP audio path and stores them in
    assets/music/gun/. The committed WAV files are then emitted as int16 arrays.

Run from the repository root:

    python tools/gen_gun_assets.py
    python tools/gen_gun_assets.py --import-sfx <reference>/assets/audio
"""

from __future__ import annotations

import argparse
import sys
import wave
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
IMG_DIR = ROOT / "assets" / "images" / "gun"
SRC_DIR = IMG_DIR / "source"
GEN_DIR = IMG_DIR / "generated"
SFX_DIR = ROOT / "assets" / "music" / "gun"
MAIN_DIR = ROOT / "main"

SRC_SIZE = 480            # side of the reference renders, px
OUT_SIZE = 218            # common resampled grid: a 172 px pistol on the 240 px panel,
                          # leaving room for the slide's rear overtravel and the muzzle flash
SCALE = OUT_SIZE / SRC_SIZE
GUN_LENGTH_MM = 202.0     # Glock 17 length; panel px per mm derive from it

SLIDE_FRAMES = 17
MAG_FRAMES = 6
# Static parts in draw order; the slide covers the core whenever it is forward.
STATIC_PARTS = (("core", "core.png"), ("frame", "frame.png"))

FLASH_PIVOT_X = 5          # x of the muzzle inside a flash sprite, px

SFX_RATE = 16000
# `trigger` and `ui` from the reference pack have no control in this application.
SOUNDS = (
    "shot", "rack_back", "rack_fwd", "dry_fire", "lockback",
    "mag_release", "mag_drop", "mag_in", "chamber",
)


def log(message: str) -> None:
    print(message)


def load_rgba(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGBA")).astype(np.float32)


def mask_of(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGBA"))[..., 3] > 8


def resample_common(rgba: np.ndarray) -> np.ndarray:
    """Lanczos-resample a 480 px layer onto the shared output grid without edge fringes."""
    # Keyed pixels carry the magenta background under alpha 0; premultiplying keeps
    # that colour from bleeding into the anti-aliased edge during resampling.
    pm = rgba.copy()
    pm[..., :3] *= rgba[..., 3:4] / 255.0
    image = Image.fromarray(np.clip(np.round(pm), 0, 255).astype(np.uint8), "RGBA")
    small = np.asarray(image.resize((OUT_SIZE, OUT_SIZE), Image.Resampling.LANCZOS)).astype(np.float32)
    alpha = small[..., 3:4]
    small[..., :3] = np.where(alpha > 0.5, small[..., :3] * 255.0 / np.maximum(alpha, 1e-6), 0.0)
    # Lanczos lobes leave faint alpha far from the edge; drop it so the sprite stays
    # hard-edged away from the one-pixel anti-aliased contour.
    small[..., 3] = np.where(small[..., 3] < 14.0, 0.0, small[..., 3])
    return np.clip(small, 0.0, 255.0)


def to_rgb565(rgba: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Return (RGB565 uint16 plane, A8 plane) of an RGBA float image."""
    r5 = np.clip(np.round(rgba[..., 0] * 31.0 / 255.0), 0, 31).astype(np.uint16)
    g6 = np.clip(np.round(rgba[..., 1] * 63.0 / 255.0), 0, 63).astype(np.uint16)
    b5 = np.clip(np.round(rgba[..., 2] * 31.0 / 255.0), 0, 31).astype(np.uint16)
    return (r5 << 11) | (g6 << 5) | b5, np.clip(np.round(rgba[..., 3]), 0, 255).astype(np.uint8)


def expand_rgb565(rgb565: np.ndarray, alpha: np.ndarray) -> np.ndarray:
    r = ((rgb565 >> 11) & 31) * 255 // 31
    g = ((rgb565 >> 5) & 63) * 255 // 63
    b = (rgb565 & 31) * 255 // 31
    return np.dstack([r, g, b, alpha]).astype(np.uint8)


def alpha_bbox(alpha: np.ndarray, margin: int = 1) -> tuple[int, int, int, int]:
    ys, xs = np.nonzero(alpha > 0)
    return (max(0, int(xs.min()) - margin), max(0, int(ys.min()) - margin),
            min(alpha.shape[1], int(xs.max()) + 1 + margin),
            min(alpha.shape[0], int(ys.max()) + 1 + margin))


# --------------------------------------------------------------------------- procedural sprites
def casing_sprite(length: int, diameter: int) -> Image.Image:
    """A 9x19 case lying horizontal, mouth at the left: brass body with a cylinder
    highlight, extractor-canal darkening and a wider rim at the right."""
    ss = 8
    w, h = length * ss, (diameter + 2) * ss
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    body_h = diameter * ss
    top = (h - body_h) / 2.0
    rim_w = max(1, round(length * 0.08)) * ss
    groove_w = max(1, round(length * 0.07)) * ss
    inside_body = (yy >= top) & (yy < top + body_h) & (xx < w - rim_w - groove_w)
    inside_groove = (yy >= top + ss * 0.5) & (yy < top + body_h - ss * 0.5) & \
        (xx >= w - rim_w - groove_w) & (xx < w - rim_w)
    inside_rim = (yy >= top - ss * 0.5) & (yy < top + body_h + ss * 0.5) & (xx >= w - rim_w)
    inside = inside_body | inside_groove | inside_rim
    t = (yy - top) / body_h
    # Cylinder highlight: bright band at 30 % height, dark towards the bottom.
    shade = 0.50 + 0.50 * np.cos(np.clip(t - 0.30, -1.0, 1.0) * np.pi * 0.92)
    rgb = np.array([201.0, 168.0, 82.0], np.float32)[None, None, :] * shade[..., None]
    rgb[inside_groove] *= 0.45
    rgb[inside_rim] = np.minimum(255.0, rgb[inside_rim] * 1.10)
    rgb[xx < ss] *= 0.40                                    # case mouth
    rgb[(xx >= ss) & (xx < 2 * ss) & (t < 0.25)] = 255.0    # glint along the top edge
    rgba = np.dstack([np.clip(rgb, 0, 255), inside.astype(np.float32) * 255.0])
    big = Image.fromarray(rgba.astype(np.uint8), "RGBA")
    return big.resize((length, diameter + 2), Image.Resampling.LANCZOS)


def cartridge_sprite(full: bool) -> Image.Image:
    """A vertical 9x19 round for the ammunition strip: copper nose over a brass case.
    The empty variant is the dark silhouette of the same round."""
    ss = 8
    w, h = 7, 19
    yy, xx = np.mgrid[0:h * ss, 0:w * ss].astype(np.float32)
    cx = (w * ss - 1) / 2.0
    nose_h = 6 * ss
    body = (yy >= nose_h) & (yy < h * ss) & (np.abs(xx - cx) <= 2.6 * ss)
    nose = (yy < nose_h) & (((xx - cx) / (2.6 * ss)) ** 2 + ((yy - nose_h) / nose_h) ** 2 <= 1.0)
    rim = body & (yy >= h * ss - 1.2 * ss) & (np.abs(xx - cx) <= 3.2 * ss)
    inside = body | nose | rim
    shade = 0.72 + 0.38 * np.cos(np.clip((xx - cx) / (2.6 * ss) - 0.35, -1.0, 1.0) * np.pi * 0.5)
    rgb = np.zeros((*inside.shape, 3), np.float32)
    rgb[body] = np.array([201.0, 168.0, 82.0], np.float32) * shade[body][:, None]
    rgb[nose] = np.array([198.0, 120.0, 70.0], np.float32) * shade[nose][:, None]
    rgb[rim] = np.array([201.0, 168.0, 82.0], np.float32)
    if not full:
        edge = inside & ~(np.roll(inside, 1, 0) & np.roll(inside, -1, 0) &
                          np.roll(inside, 1, 1) & np.roll(inside, -1, 1))
        rgb[edge] = np.array([70.0, 78.0, 92.0], np.float32)
        rgb[inside & ~edge] = np.array([26.0, 30.0, 38.0], np.float32)
    pixels = np.dstack([np.clip(rgb, 0, 255), inside.astype(np.float32) * 255.0])
    return Image.fromarray(pixels.astype(np.uint8), "RGBA").resize((w, h), Image.Resampling.LANCZOS)


# Muzzle flash frames: (width, height, reach, spikes). The widest frame may reach
# GUN_SCREEN_W - GUN_ORIGIN_X px to the right of the muzzle, pivot included; the host
# tests assert that it does (tests/test_gun_core.c).
FLASH_SETS = (
    (48, 40, 1.00, [(-34, 26, 16, 0.80), (-16, 37, 15, 0.95), (0, 42, 13, 1.00), (16, 37, 15, 0.95),
                    (34, 26, 16, 0.80), (-84, 15, 22, 0.60), (84, 15, 22, 0.60),
                    (150, 9, 26, 0.35), (-150, 9, 26, 0.35)]),
    (40, 32, 0.80, [(-30, 26, 18, 0.80), (-12, 34, 16, 0.95), (6, 36, 15, 0.95), (28, 26, 16, 0.80),
                    (135, 9, 26, 0.40), (-135, 9, 26, 0.40)]),
    (28, 22, 0.60, [(-36, 22, 20, 0.70), (0, 34, 18, 0.85), (36, 22, 20, 0.70)]),
)

def flash_sprite(width: int, height: int, reach: float, spikes: list[tuple[float, float, float, float]]) -> np.ndarray:
    """Muzzle flash frame. The muzzle sits at the left-centre; spikes point forward.

    Each spike is (angle deg, length px, angular width deg, weight). Intensity is a
    Gaussian core plus one lobe per spike, mapped from transparent orange at the tips
    through yellow to a white-hot core, so it reads as additive light on the dark
    range background. Small-panel legibility beats physical falloff here: the gain is
    high on purpose, because a faint flash disappears on the ST7789 at low brightness.
    """
    cx, cy = float(FLASH_PIVOT_X), height / 2.0 - 0.5
    yy, xx = np.mgrid[0:height, 0:width].astype(np.float32)
    dx, dy = xx - cx, yy - cy
    dist = np.sqrt(dx * dx + dy * dy)
    ang = np.degrees(np.arctan2(dy, dx))
    inten = 1.6 * np.exp(-(dist / (reach * 0.22 + 1.5)) ** 2 * 1.6)
    for angle, length, spread, weight in spikes:
        delta = (ang - angle + 180.0) % 360.0 - 180.0
        lobe = np.exp(-(delta / spread) ** 2 * 2.0)
        lobe *= np.clip(1.0 - dist / (length * reach), 0.0, 1.0) ** 1.25
        inten += 1.6 * weight * lobe
    inten = np.clip(inten, 0.0, 1.0)
    red = np.full_like(inten, 255.0)
    green = 110.0 + 145.0 * inten ** 0.7
    blue = 20.0 + 235.0 * inten ** 2.4
    alpha = np.clip(inten * 2.0, 0.0, 1.0)
    alpha[inten < 0.02] = 0.0
    return np.dstack([red, green, blue, alpha * 255.0])


# --------------------------------------------------------------------------- emit helpers
class Sprite:
    def __init__(self, name: str, rgba: np.ndarray) -> None:
        self.name = name
        rgb565, alpha = to_rgb565(rgba)
        # LVGL stores RGB565A8 as a colour plane followed by an alpha plane whose
        # stride is half the colour stride; an even width keeps both unpadded.
        if alpha.shape[1] % 2:
            rgb565 = np.concatenate([rgb565, np.zeros((alpha.shape[0], 1), np.uint16)], axis=1)
            alpha = np.concatenate([alpha, np.zeros((alpha.shape[0], 1), np.uint8)], axis=1)
        self.width, self.height = alpha.shape[1], alpha.shape[0]
        self.rgb565, self.alpha = rgb565, alpha

    @property
    def data(self) -> bytes:
        return self.rgb565.astype("<u2").tobytes() + self.alpha.tobytes()

    @property
    def data_size(self) -> int:
        return self.width * self.height * 3

    def preview(self) -> Image.Image:
        return Image.fromarray(expand_rgb565(self.rgb565, self.alpha), "RGBA")


def emit_bytes(lines: list[str], data: bytes) -> None:
    for start in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{byte:02x}" for byte in data[start:start + 16]) + ",")


def image_dsc_lines(symbol: str, sprite: Sprite) -> list[str]:
    return [
        f"const lv_image_dsc_t {symbol} = {{",
        "    .header = {",
        "        .cf = LV_COLOR_FORMAT_RGB565A8,",
        "        .flags = 0,",
        f"        .w = {sprite.width},",
        f"        .h = {sprite.height},",
        f"        .stride = {sprite.width * 2},",
        "    },",
        f"    .data_size = {sprite.data_size},",
        f"    .data = {symbol}_map,",
        "};",
        "",
    ]


def emit_map(lines: list[str], sprite: Sprite) -> None:
    lines.append(f"static const uint8_t {sprite.name}_map[] __attribute__((aligned(4))) = {{")
    emit_bytes(lines, sprite.data)
    lines.extend(["};", ""])


def build_sprites() -> dict:
    static = {name: resample_common(load_rgba(SRC_DIR / file)) for name, file in STATIC_PARTS}
    slide = [resample_common(load_rgba(SRC_DIR / f"slide_{index:02d}.png")) for index in range(SLIDE_FRAMES)]
    mag = [resample_common(load_rgba(SRC_DIR / f"mag_{index:02d}.png")) for index in range(MAG_FRAMES)]

    whole = np.zeros((OUT_SIZE, OUT_SIZE), bool)
    for layer in (static["frame"], static["core"], slide[0], mag[0]):
        whole |= layer[..., 3] > 0
    gx0, gy0, gx1, gy1 = alpha_bbox(whole, margin=0)
    gun_w, gun_h = gx1 - gx0, gy1 - gy0

    sprites: dict[str, Sprite] = {}
    origins: dict[str, tuple[int, int]] = {}

    def crop(name: str, layer: np.ndarray) -> tuple[Sprite, tuple[int, int]]:
        x0, y0, x1, y1 = alpha_bbox(layer[..., 3], margin=1)
        sprite = Sprite(f"gun_img_{name}", layer[y0:y1, x0:x1])
        return sprite, (x0 - gx0, y0 - gy0)

    for name in ("core", "frame"):
        sprites[name], origins[name] = crop(name, static[name])
    for index, layer in enumerate(slide):
        key = f"slide_{index:02d}"
        sprites[key], origins[key] = crop(key, layer)
    for index, layer in enumerate(mag):
        key = f"mag_{index:02d}"
        sprites[key], origins[key] = crop(key, layer)

    # Anchors follow the reference renderer: the muzzle is the forward face of the
    # slide; the ejection port sits 30 % forward of the rear end and 26 % down the
    # slide; the magazine base is the centre of its lowest rows.
    sx, sy, sx1, sy1 = alpha_bbox(slide[0][..., 3], margin=0)
    muzzle_rows = np.nonzero((slide[0][..., 3] > 0)[:, sx1 - 1])[0]
    muzzle = (sx1 - gx0, int(round(float(muzzle_rows.mean()))) - gy0)
    eject = (int(round(sx + 0.30 * (sx1 - 1 - sx))) - gx0, int(round(sy + 0.26 * (sy1 - 1 - sy))) - gy0)
    mx, my, mx1, my1 = alpha_bbox(mag[0][..., 3], margin=0)
    mag_rows = np.nonzero((mag[0][..., 3] > 0)[my1 - 3:my1, mx:mx1].any(axis=0))[0]
    mag_base = (int(round(float(mag_rows.mean()))) + mx - gx0, my1 - gy0)

    geometry = {
        "w": gun_w, "h": gun_h, "px_per_mm_q8": round(gun_w / GUN_LENGTH_MM * 256),
        "muzzle_x": muzzle[0], "muzzle_y": muzzle[1],
        "eject_x": eject[0], "eject_y": eject[1],
        "mag_base_x": mag_base[0], "mag_base_y": mag_base[1],
        "core_x": origins["core"][0], "core_y": origins["core"][1],
        "frame_x": origins["frame"][0], "frame_y": origins["frame"][1],
        "slide_x": [origins[f"slide_{index:02d}"][0] for index in range(SLIDE_FRAMES)],
        "slide_y": [origins[f"slide_{index:02d}"][1] for index in range(SLIDE_FRAMES)],
        "mag_x": [origins[f"mag_{index:02d}"][0] for index in range(MAG_FRAMES)],
        "mag_y": [origins[f"mag_{index:02d}"][1] for index in range(MAG_FRAMES)],
        "flash_w": [width for width, _, _, _ in FLASH_SETS],
        "flash_h": [height for _, height, _, _ in FLASH_SETS],
        "flash_pivot_x": FLASH_PIVOT_X,
    }

    px_per_mm = gun_w / GUN_LENGTH_MM
    casing = casing_sprite(round(19.15 * px_per_mm), round(9.0 * px_per_mm))
    for index, angle in enumerate((0, 45, 90, 135)):
        rotated = casing.rotate(angle, resample=Image.Resampling.BICUBIC, expand=True)
        side = max(rotated.size)
        square = Image.new("RGBA", (side, side), (0, 0, 0, 0))
        square.paste(rotated, ((side - rotated.width) // 2, (side - rotated.height) // 2))
        sprites[f"casing_{index}"] = Sprite(f"gun_img_casing_{index}", np.asarray(square).astype(np.float32))
    sprites["round_full"] = Sprite("gun_img_round_full", np.asarray(cartridge_sprite(True)).astype(np.float32))
    sprites["round_empty"] = Sprite("gun_img_round_empty", np.asarray(cartridge_sprite(False)).astype(np.float32))

    for index, (width, height, reach, spikes) in enumerate(FLASH_SETS):
        sprites[f"flash_{index}"] = Sprite(f"gun_img_flash_{index}", flash_sprite(width, height, reach, spikes))

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    for sprite in sprites.values():
        sprite.preview().save(GEN_DIR / f"{sprite.name}.png")
    return {"sprites": sprites, "geometry": geometry, "casing_side": sprites["casing_0"].width}


def emit_sprites(built: dict) -> None:
    sprites, geometry = built["sprites"], built["geometry"]

    def list_line(values: list[int]) -> str:
        return ", ".join(str(value) for value in values)

    header = [
        "// Generated by tools/gen_gun_assets.py from assets/images/gun — do not edit by hand.",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        f"#define GUN_SLIDE_FRAMES {SLIDE_FRAMES}   // slide_00 = in battery, slide_16 = at full stroke",
        f"#define GUN_MAG_FRAMES {MAG_FRAMES}     // mag_00 = seated, mag_05 = just clear of the grip",
        f"#define GUN_CASING_SPRITE_SIDE {built['casing_side']}",
        "",
        "// Gun space: pixels on the 240 x 320 panel with the origin at the top-left of",
        "// the whole pistol in battery. The pistol is rendered from layered 3D frames,",
        "// so a moving part changes both its shape and its origin as it travels.",
        "typedef struct {",
        "    uint16_t w, h;              // whole pistol in battery",
        "    uint16_t px_per_mm_q8;",
        "    uint16_t muzzle_x, muzzle_y;",
        "    uint16_t eject_x, eject_y;  // ejection port, slide in battery",
        "    uint16_t mag_base_x, mag_base_y;",
        "    int16_t core_x, core_y;     // static sprite top-lefts",
        "    int16_t frame_x, frame_y;",
        f"    int16_t slide_x[GUN_SLIDE_FRAMES];",
        f"    int16_t slide_y[GUN_SLIDE_FRAMES];",
        f"    int16_t mag_x[GUN_MAG_FRAMES];",
        f"    int16_t mag_y[GUN_MAG_FRAMES];",
        "    uint16_t flash_w[3];        // muzzle flash frame sizes; the muzzle sits at flash_pivot_x",
        "    uint16_t flash_h[3];",
        "    uint16_t flash_pivot_x;",
        "} gun_geom_t;",
        "",
        "extern const gun_geom_t gun_geom;",
        "",
    ]
    (MAIN_DIR / "gun_assets.h").write_text("\n".join(header), encoding="utf-8", newline="\n")

    geom_lines = [
        "// Generated by tools/gen_gun_assets.py from assets/images/gun — do not edit by hand.",
        '#include "gun_assets.h"',
        "",
        "const gun_geom_t gun_geom = {",
    ]
    for key, value in geometry.items():
        if isinstance(value, list):
            geom_lines.append(f"    .{key} = {{{list_line(value)}}},")
        else:
            geom_lines.append(f"    .{key} = {value},")
    geom_lines.extend(["};", ""])
    # The geometry is plain data in its own translation unit so host tests can link
    # it without LVGL.
    (MAIN_DIR / "gun_assets_geom.c").write_text("\n".join(geom_lines), encoding="utf-8", newline="\n")

    lines = [
        "// Generated by tools/gen_gun_assets.py from assets/images/gun — do not edit by hand.",
        '#include "gun_assets.h"',
        '#include "gun_view.h"',
        "",
    ]
    for sprite in sprites.values():
        emit_map(lines, sprite)

    for name in ("core", "frame"):
        lines += image_dsc_lines(f"gun_img_{name}", sprites[name])
    for key in [f"slide_{index:02d}" for index in range(SLIDE_FRAMES)] + \
               [f"mag_{index:02d}" for index in range(MAG_FRAMES)] + \
               ["flash_0", "flash_1", "flash_2", "round_full", "round_empty"] + \
               [f"casing_{index}" for index in range(4)]:
        lines += image_dsc_lines(f"gun_img_{key}", sprites[key])
    lines += [
        f"const lv_image_dsc_t *const gun_img_slide[GUN_SLIDE_FRAMES] = {{",
        "    " + ", ".join(f"&gun_img_slide_{index:02d}" for index in range(SLIDE_FRAMES)) + ",",
        "};",
        "",
        f"const lv_image_dsc_t *const gun_img_mag[GUN_MAG_FRAMES] = {{",
        "    " + ", ".join(f"&gun_img_mag_{index:02d}" for index in range(MAG_FRAMES)) + ",",
        "};",
        "",
        "const lv_image_dsc_t *const gun_img_flash[3] = {",
        "    &gun_img_flash_0, &gun_img_flash_1, &gun_img_flash_2,",
        "};",
        "",
        "const lv_image_dsc_t *const gun_img_casing[4] = {",
        "    &gun_img_casing_0, &gun_img_casing_1, &gun_img_casing_2, &gun_img_casing_3,",
        "};",
        "",
    ]
    (MAIN_DIR / "gun_assets_sprites.c").write_text("\n".join(lines), encoding="utf-8", newline="\n")
    total = sum(sprite.data_size for sprite in sprites.values())
    log(f"  {len(sprites)} sprites, {total / 1024:.1f} KB RGB565A8")
    log(f"  pistol {geometry['w']}x{geometry['h']} px, {geometry['px_per_mm_q8'] / 256:.4f} px/mm, "
        f"muzzle {muzzle_text(geometry)}, eject ({geometry['eject_x']},{geometry['eject_y']}), "
        f"magazine base ({geometry['mag_base_x']},{geometry['mag_base_y']})")


def muzzle_text(geometry: dict) -> str:
    return f"({geometry['muzzle_x']},{geometry['muzzle_y']})"


# --------------------------------------------------------------------------- sounds
def import_sfx(source: Path) -> None:
    from scipy.signal import resample_poly

    SFX_DIR.mkdir(parents=True, exist_ok=True)
    for name in SOUNDS:
        with wave.open(str(source / f"{name}.wav")) as handle:
            if handle.getnchannels() != 1 or handle.getsampwidth() != 2:
                raise SystemExit(f"{name}.wav must be 16-bit mono")
            rate = handle.getframerate()
            pcm = np.frombuffer(handle.readframes(handle.getnframes()), "<i2").astype(np.float64) / 32768.0
        common = np.gcd(rate, SFX_RATE)
        audio = resample_poly(pcm - pcm.mean(), SFX_RATE // common, rate // common)
        # Short edge fades: a resampled transient otherwise starts or ends on a step
        # that clicks on the small speaker.
        fade_in, fade_out = SFX_RATE // 1000, SFX_RATE // 250
        audio[:fade_in] *= np.linspace(0.0, 1.0, fade_in)
        audio[-fade_out:] *= np.linspace(1.0, 0.0, fade_out)
        samples = (np.clip(audio, -1.0, 1.0) * 32767.0).round().astype("<i2")
        with wave.open(str(SFX_DIR / f"{name}.wav"), "wb") as handle:
            handle.setnchannels(1)
            handle.setsampwidth(2)
            handle.setframerate(SFX_RATE)
            handle.writeframes(samples.tobytes())
        log(f"  {name:<12s} {rate} Hz -> {SFX_RATE} Hz, {len(samples)} samples")


def emit_sfx() -> None:
    lines = [
        "// Generated by tools/gen_gun_assets.py from assets/music/gun — do not edit by hand.",
        "#include \"gun_assets_sfx.h\"",
        "",
    ]
    table, total = [], 0
    for name in SOUNDS:
        with wave.open(str(SFX_DIR / f"{name}.wav")) as handle:
            if (handle.getframerate(), handle.getnchannels(), handle.getsampwidth()) != (SFX_RATE, 1, 2):
                raise SystemExit(f"{name}.wav must be {SFX_RATE} Hz 16-bit mono; run --import-sfx")
            pcm = np.frombuffer(handle.readframes(handle.getnframes()), "<i2")
        total += len(pcm)
        lines.append(f"static const int16_t s_pcm_{name}[] __attribute__((aligned(4))) = {{")
        for start in range(0, len(pcm), 12):
            lines.append("    " + ", ".join(f"{int(value):6d}" for value in pcm[start:start + 12]) + ",")
        lines.extend(["};", ""])
        table.append(f"    [GUN_SFX_{name.upper()}] = {{ .pcm = s_pcm_{name}, .samples = {len(pcm)} }},")

    header = [
        "// Generated by tools/gen_gun_assets.py from assets/music/gun — do not edit by hand.",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "",
        f"#define GUN_SFX_RATE {SFX_RATE}",
        "",
        "typedef struct {",
        "    const int16_t *pcm;    // 16-bit mono little-endian, flash resident",
        "    uint32_t samples;",
        "} gun_sfx_t;",
        "",
        "typedef enum {",
    ]
    header += [f"    GUN_SFX_{name.upper()}," for name in SOUNDS]
    header += [
        "    GUN_SFX_COUNT",
        "} gun_sfx_id_t;",
        "",
        "extern const gun_sfx_t gun_sfx[GUN_SFX_COUNT];",
        "",
    ]
    lines += ["const gun_sfx_t gun_sfx[GUN_SFX_COUNT] = {", *table, "};", ""]
    (MAIN_DIR / "gun_assets_sfx.c").write_text("\n".join(lines), encoding="utf-8", newline="\n")
    (MAIN_DIR / "gun_assets_sfx.h").write_text("\n".join(header), encoding="utf-8", newline="\n")
    log(f"  {len(SOUNDS)} sounds, {total / 1024:.1f} KB PCM")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--import-sfx", type=Path, help="convert 44.1 kHz WAV effects from this directory")
    parser.add_argument("--sfx-only", action="store_true", help="skip the sprite stage")
    args = parser.parse_args()
    if not args.sfx_only:
        log("Sprites:")
        emit_sprites(build_sprites())
    if args.import_sfx:
        log("Sounds (import):")
        import_sfx(args.import_sfx)
    log("Sounds:")
    emit_sfx()
    return 0


if __name__ == "__main__":
    sys.exit(main())
