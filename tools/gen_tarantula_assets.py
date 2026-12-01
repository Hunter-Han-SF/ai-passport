#!/usr/bin/env python3
"""Generate V8 colored-pencil Flash .rodata C assets (RGB565 & RGB565A8) for Tarantula Velvet Den."""

from __future__ import annotations

from collections import deque
import math
import random
from pathlib import Path
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SRC_DIR = ROOT / "assets" / "images" / "tarantula"
OUT_H = ROOT / "main" / "tarantula_assets.h"
OUT_BG_C = ROOT / "main" / "tarantula_assets_bg.c"
OUT_SP_C = ROOT / "main" / "tarantula_assets_sprites.c"
OUT_IC_C = ROOT / "main" / "tarantula_assets_icons.c"

SZ = 512
OUTLINE_W = 22
C_INK = (74, 54, 42, 255)
TARGET_PAPER = np.array([248.0, 242.0, 230.0], dtype=np.float32)

SPIDER_POSE_COUNT = 28
MOLT_POSE_COUNT = 3


# ============================================================================
# 1. Color & Alpha Matting Helpers (Halo-Free Colored-Pencil Extraction)
# ============================================================================
def normalize_paper_bg(im: Image.Image, target_w: int, target_h: int) -> Image.Image:
    """Harmonize sketchbook paper corners toward #F8F2E6 and resize cleanly."""
    rgb = np.array(im.convert("RGB"), dtype=np.float32)
    h, w, _ = rgb.shape
    patch = np.concatenate([
        rgb[:24, :24].reshape(-1, 3),
        rgb[:24, w - 24:].reshape(-1, 3),
        rgb[h - 24:, :24].reshape(-1, 3),
        rgb[h - 24:, w - 24:].reshape(-1, 3),
    ], axis=0)
    corner_med = np.median(patch, axis=0)
    # Gentle white-point shift so paper matches #F8F2E6 without distorting dark bark tones
    scale = np.clip(TARGET_PAPER / np.maximum(corner_med, 180.0), 0.94, 1.06)
    rgb = np.clip(rgb * scale, 0.0, 255.0)
    norm_im = Image.fromarray(rgb.astype(np.uint8), "RGB")

    # Center-crop/pad to target aspect ratio without squashing proportions
    src_ratio = w / h
    dst_ratio = target_w / target_h
    if dst_ratio > src_ratio:
        # Target is wider (e.g. 288x320 parallax): extend left/right with matching paper tone
        scaled_h = target_h
        scaled_w = int(round(scaled_h * src_ratio))
        resized = norm_im.resize((scaled_w, scaled_h), Image.Resampling.LANCZOS)
        canvas = Image.new("RGB", (target_w, target_h), tuple(int(c) for c in TARGET_PAPER))
        x_off = (target_w - scaled_w) // 2
        canvas.paste(resized, (x_off, 0))
        # Feather vertical seam softly across 10px
        carr = np.array(canvas, dtype=np.float32)
        if x_off > 0:
            for k in range(10):
                t = k / 10.0
                if x_off + k < target_w:
                    carr[:, x_off + k] = TARGET_PAPER * (1.0 - t) + carr[:, x_off + k] * t
                rx = x_off + scaled_w - 1 - k
                if 0 <= rx < target_w:
                    carr[:, rx] = TARGET_PAPER * (1.0 - t) + carr[:, rx] * t
        return Image.fromarray(np.clip(carr, 0, 255).astype(np.uint8), "RGB")
    else:
        return norm_im.resize((target_w, target_h), Image.Resampling.LANCZOS)


def extract_on_white(im: Image.Image, pad_frac: float = 0.11,
                     t_low: float = 9.0, t_high: float = 34.0,
                     pocket_thresh: float = 16.0, crop: bool = True) -> Image.Image:
    """Halo-free alpha matting + RGB color decontamination from solid white background.

    With crop=False the full-size canvas is returned, so source pixel coordinates stay valid
    (used by the cut-out rig baker, which records its rig in illustration coordinates).
    """
    rgb = np.array(im.convert("RGB"), dtype=np.float32)
    h, w, _ = rgb.shape
    border = np.concatenate([
        rgb[:12, :].reshape(-1, 3),
        rgb[h - 12:, :].reshape(-1, 3),
        rgb[:, :12].reshape(-1, 3),
        rgb[:, w - 12:].reshape(-1, 3),
    ], axis=0)
    bg = np.median(border, axis=0)
    dist = np.sqrt(np.mean((rgb - bg) ** 2, axis=2))

    # Flood-fill connected background from all 4 image borders
    is_bg_cand = dist < t_high
    bg_mask = np.zeros((h, w), dtype=bool)
    q = deque()
    for x in range(w):
        if is_bg_cand[0, x]:
            bg_mask[0, x] = True; q.append((0, x))
        if is_bg_cand[h - 1, x]:
            bg_mask[h - 1, x] = True; q.append((h - 1, x))
    for y in range(h):
        if is_bg_cand[y, 0] and not bg_mask[y, 0]:
            bg_mask[y, 0] = True; q.append((y, 0))
        if is_bg_cand[y, w - 1] and not bg_mask[y, w - 1]:
            bg_mask[y, w - 1] = True; q.append((y, w - 1))
    while q:
        cy, cx = q.popleft()
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            ny, nx = cy + dy, cx + dx
            if 0 <= ny < h and 0 <= nx < w and not bg_mask[ny, nx] and is_bg_cand[ny, nx]:
                bg_mask[ny, nx] = True
                q.append((ny, nx))

    # Also clear large enclosed near-white gaps trapped between adjacent legs (> 0.08% area)
    min_pocket = max(60, int(w * h * 0.0008))
    pocket_cand = (~bg_mask) & (dist < pocket_thresh)
    pvis = np.zeros((h, w), dtype=bool)
    for y in range(h):
        for x in range(w):
            if pocket_cand[y, x] and not pvis[y, x]:
                comp = []
                pq = deque([(y, x)])
                pvis[y, x] = True
                while pq:
                    py, px = pq.popleft()
                    comp.append((py, px))
                    for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                        ny, nx = py + dy, px + dx
                        if 0 <= ny < h and 0 <= nx < w and pocket_cand[ny, nx] and not pvis[ny, nx]:
                            pvis[ny, nx] = True
                            pq.append((ny, nx))
                if len(comp) >= min_pocket:
                    for py, px in comp:
                        bg_mask[py, px] = True

    # Soft edge band: dilate bg_mask by 3px so fuzzy hair boundary gets smooth fractional alpha
    bg_dil = np.array(Image.fromarray((bg_mask.astype(np.uint8) * 255), "L").filter(ImageFilter.MaxFilter(7))) > 128
    alpha = np.ones((h, w), dtype=np.float32)
    alpha[bg_mask] = 0.0
    edge = bg_dil & (~bg_mask)
    edge_a = np.clip((dist[edge] - t_low) / max(1.0, (t_high - t_low)), 0.0, 1.0)
    alpha[edge] = edge_a
    # Also softly ramp pixels inside bg_mask that have faint hair tint (> t_low)
    hair_in_bg = bg_mask & (dist > t_low * 1.15)
    alpha[hair_in_bg] = np.clip((dist[hair_in_bg] - t_low * 1.15) / max(1.0, (t_high - t_low)), 0.0, 0.85)

    # Color decontamination: remove white paper spill from semi-transparent edge hairs
    a_safe = np.maximum(alpha[..., None], 0.18)
    decon = np.where(
        (alpha[..., None] > 0.01) & (alpha[..., None] < 0.99),
        (rgb - (1.0 - alpha[..., None]) * bg[None, None, :]) / a_safe,
        rgb,
    )
    decon = np.clip(decon, 0.0, 255.0)
    rgba = np.dstack([decon.astype(np.uint8), np.clip(alpha * 255.0, 0, 255).astype(np.uint8)])
    out = Image.fromarray(rgba, "RGBA")
    if not crop:
        return out

    # Tight auto-crop with requested margin for limb deformation
    bbox = out.getchannel("A").point(lambda v: 255 if v > 18 else 0).getbbox()
    if not bbox:
        return out
    x0, y0, x1, y1 = bbox
    cw, ch = x1 - x0, y1 - y0
    side = int(round(max(cw, ch) * (1.0 + pad_frac * 2.0)))
    sq = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    sq.paste(out.crop(bbox), ((side - cw) // 2, (side - ch) // 2))
    return sq


def premultiply_rgba(im: Image.Image) -> Image.Image:
    arr = np.array(im.convert("RGBA"), dtype=np.float32)
    a = arr[..., 3:4] / 255.0
    arr[..., :3] *= a
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")


def unpremultiply_rgba(im: Image.Image) -> Image.Image:
    arr = np.array(im.convert("RGBA"), dtype=np.float32)
    a = arr[..., 3:4] / 255.0
    mask = a > 0.02
    arr[..., :3] = np.where(mask, arr[..., :3] / np.maximum(a, 0.02), 0.0)
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")


def resize_clean_rgba(im: Image.Image, size: tuple[int, int]) -> Image.Image:
    """Premultiplied LANCZOS resize to prevent dark/white fringe bleed."""
    return unpremultiply_rgba(premultiply_rgba(im).resize(size, Image.Resampling.LANCZOS))


# ============================================================================
# 2. Anatomical 2D Mesh Deformation Baker (Smooth Fuzzy Colored-Pencil Frames)
# ============================================================================
def smoothstep(edge0: float, edge1: float, x: float) -> float:
    t = max(0.0, min(1.0, (x - edge0) / max(1e-6, edge1 - edge0)))
    return t * t * (3.0 - 2.0 * t)


def mesh_warp_rgba(im_512: Image.Image, disp_fn, grid_n: int = 14) -> Image.Image:
    """Warp a 512x512 RGBA sprite smoothly using PIL.Image.Transform.MESH."""
    w, h = im_512.size
    pre = premultiply_rgba(im_512)
    xs = [int(round(i * w / grid_n)) for i in range(grid_n + 1)]
    ys = [int(round(j * h / grid_n)) for j in range(grid_n + 1)]

    def src_pt(px: int, py: int) -> tuple[float, float]:
        u = (px / w) * 2.0 - 1.0
        v = (py / h) * 2.0 - 1.0
        dx, dy = disp_fn(u, v)
        return (px - dx * (w * 0.5), py - dy * (h * 0.5))

    mesh = []
    for j in range(grid_n):
        for i in range(grid_n):
            x0, x1 = xs[i], xs[i + 1]
            y0, y1 = ys[j], ys[j + 1]
            nw = src_pt(x0, y0)
            sw = src_pt(x0, y1)
            se = src_pt(x1, y1)
            ne = src_pt(x1, y0)
            mesh.append(((x0, y0, x1, y1), (nw[0], nw[1], sw[0], sw[1], se[0], se[1], ne[0], ne[1])))

    warped = pre.transform((w, h), Image.Transform.MESH, mesh, Image.Resampling.BICUBIC)
    return unpremultiply_rgba(warped)


def build_spider_12_frames(master_rgba: Image.Image, target_w: int, target_h: int) -> list[Image.Image]:
    """Bake 12 distinct anatomical colored-pencil frames from one isolated master."""
    base = resize_clean_rgba(master_rgba, (512, 512))
    frames: list[Image.Image] = []

    # Spider geometry in normalized [-1, 1] coords:
    # Carapace center around (-0.08, +0.04), face/chelicerae around (-0.15, +0.16),
    # abdomen centered around (+0.26, -0.26) with spinneret tip near (+0.42, -0.38),
    # 8 walking legs radiate outward for r > 0.22 around (-0.08, +0.04).
    cx, cy = -0.08, 0.04

    def with_edge_guard(fn):
        def wrapped(u: float, v: float):
            guard = 1.0 - smoothstep(0.84, 0.98, max(abs(u), abs(v)))
            dx, dy = fn(u, v)
            return dx * guard, dy * guard
        return wrapped

    def make_breath_fn(amp: float, palp_nod: float):
        def fn(u: float, v: float):
            au, av = u - 0.26, v + 0.26
            ar = math.hypot(au, av)
            aw = math.exp(-(ar * ar) / 0.16)
            dx = au * amp * aw
            dy = av * amp * aw - 0.012 * amp * aw
            pr = math.hypot(u + 0.16, v - 0.18)
            pw = math.exp(-(pr * pr) / 0.10)
            dy += palp_nod * pw
            return dx, dy
        return with_edge_guard(fn)

    def make_walk_fn(phase: float):
        def fn(u: float, v: float):
            rx, ry = u - cx, v - cy
            r = math.hypot(rx, ry)
            theta = math.atan2(ry, rx)
            leg_w = smoothstep(0.22, 0.68, r) * (1.0 - 0.30 * smoothstep(0.84, 1.05, r))
            abd_mask = 1.0 - math.exp(-((u - 0.26) ** 2 + (v + 0.26) ** 2) / 0.12)
            w_eff = leg_w * abd_mask
            # Bold 4-lobe alternating tetrapod leg stepping wave
            d_theta = 0.215 * math.sin(4.0 * theta + phase) * w_eff
            d_rad = 0.105 * math.cos(4.0 * theta + phase) * w_eff
            nx = (r + d_rad) * math.cos(theta + d_theta) - rx
            ny = (r + d_rad) * math.sin(theta + d_theta) - ry
            # Lively abdomen figure-8 counter-sway
            sway_w = math.exp(-((u - 0.24) ** 2 + (v + 0.24) ** 2) / 0.20)
            nx += 0.052 * math.sin(phase) * sway_w
            ny += 0.032 * math.cos(phase * 2.0) * sway_w
            return nx, ny
        return with_edge_guard(fn)

    def fn_groom_left(u: float, v: float):
        # Left foreleg + left pedipalp curl boldly inward & upward to scrub cheek/mouthparts
        w_l = math.exp(-(((u + 0.36) ** 2) / 0.11 + ((v - 0.24) ** 2) / 0.12))
        w_r = math.exp(-(((u - 0.10) ** 2) / 0.11 + ((v - 0.44) ** 2) / 0.11))
        w_abd = math.exp(-((u - 0.26) ** 2 + (v + 0.26) ** 2) / 0.18)
        # Keep face/eyes near (-0.15, +0.10) calm and crisp
        eye_keep = 1.0 - 0.85 * math.exp(-((u + 0.14) ** 2 + (v - 0.08) ** 2) / 0.025)
        dx = (0.20 * w_l + 0.05 * w_r) * eye_keep
        dy = (-0.17 * w_l + 0.05 * w_r) * eye_keep + 0.035 * w_abd
        return dx, dy

    def fn_groom_right(u: float, v: float):
        # Right/bottom foreleg + right pedipalp curl boldly inward & upward to scrub mouthparts
        w_l = math.exp(-(((u + 0.36) ** 2) / 0.11 + ((v - 0.24) ** 2) / 0.12))
        w_r = math.exp(-(((u - 0.10) ** 2) / 0.11 + ((v - 0.44) ** 2) / 0.11))
        w_abd = math.exp(-((u - 0.26) ** 2 + (v + 0.26) ** 2) / 0.18)
        eye_keep = 1.0 - 0.85 * math.exp(-((u + 0.14) ** 2 + (v - 0.08) ** 2) / 0.025)
        dx = (-0.18 * w_r - 0.06 * w_l) * eye_keep
        dy = (-0.21 * w_r + 0.04 * w_l) * eye_keep - 0.040 * w_abd
        return dx, dy

    def fn_shy_curl(u: float, v: float):
        # All 8 legs pull boldly inward around carapace & front legs shield cheeks
        rx, ry = u - cx, v - cy
        r = math.hypot(rx, ry)
        abd_mask = 1.0 - 0.65 * math.exp(-((u - 0.26) ** 2 + (v + 0.26) ** 2) / 0.11)
        leg_w = smoothstep(0.22, 0.72, r) * abd_mask
        front_shield = smoothstep(0.0, 0.55, -u * 0.45 + v * 0.85) * leg_w
        dx = -rx * 0.30 * leg_w
        dy = -ry * 0.28 * leg_w - 0.08 * front_shield
        return dx, dy

    def fn_silk_wag_left(u: float, v: float):
        # Rear plump abdomen & spinnerets swing boldly upper-left while front legs anchor
        abd_w = math.exp(-(((u - 0.28) ** 2) / 0.14 + ((v + 0.28) ** 2) / 0.14))
        dx = -0.17 * abd_w
        dy = -0.11 * abd_w
        return dx, dy

    def fn_silk_wag_right(u: float, v: float):
        # Rear plump abdomen & spinnerets swing boldly lower-right
        abd_w = math.exp(-(((u - 0.28) ** 2) / 0.14 + ((v + 0.28) ** 2) / 0.14))
        dx = 0.14 * abd_w
        dy = 0.17 * abd_w
        return dx, dy

    warp_specs = [
        make_breath_fn(0.000, 0.000),              # F0: neutral resting
        make_breath_fn(0.055, 0.025),              # F1: gentle inhale
        make_breath_fn(0.105, -0.035),             # F2: deep breath + palp dip
        make_walk_fn(0.0),                         # F3: bold walk phase 0
        make_walk_fn(math.pi * 0.5),               # F4: bold walk phase 90
        make_walk_fn(math.pi),                     # F5: bold walk phase 180
        make_walk_fn(math.pi * 1.5),               # F6: bold walk phase 270
        with_edge_guard(fn_groom_left),            # F7: left paw cheek-wash / pounce reach
        with_edge_guard(fn_groom_right),           # F8: right paw cheek-wash / happy munch
        with_edge_guard(fn_shy_curl),              # F9: deep shy ball tuck
        with_edge_guard(fn_silk_wag_left),         # F10: spinneret abdomen swing upper-left
        with_edge_guard(fn_silk_wag_right),        # F11: spinneret abdomen swing lower-right
    ]

    for fn in warp_specs:
        w_im = mesh_warp_rgba(base, fn, grid_n=14)
        frames.append(resize_clean_rgba(w_im, (target_w, target_h)))
    return frames


def build_jumping_12_frames(master_rgba: Image.Image, target_w: int, target_h: int) -> list[Image.Image]:
    """Bake 12 bespoke jumping-spider frames with strict eye-lock & cute mitten/hop anatomy."""
    base = resize_clean_rgba(master_rgba, (512, 512))
    frames: list[Image.Image] = []

    def with_edge_guard(fn):
        def wrapped(u: float, v: float):
            guard = 1.0 - smoothstep(0.84, 0.98, max(abs(u), abs(v)))
            dx, dy = fn(u, v)
            return dx * guard, dy * guard
        return wrapped

    def face_lock(u: float, v: float) -> float:
        # Protect starry eyes, emerald chelicerae & rosy cheeks near (-0.10, -0.04)
        d2 = ((u + 0.10) / 0.34) ** 2 + ((v + 0.04) / 0.25) ** 2
        return 1.0 - 0.94 * math.exp(-d2)

    def abd_weight(u: float, v: float) -> float:
        d2 = ((u - 0.34) / 0.34) ** 2 + ((v + 0.22) / 0.32) ** 2
        return math.exp(-d2) * face_lock(u, v)

    def legs_weight(u: float, v: float) -> float:
        w_left = math.exp(-(((u + 0.56) / 0.28) ** 2 + ((v - 0.30) / 0.36) ** 2))
        w_right = math.exp(-(((u - 0.44) / 0.34) ** 2 + ((v - 0.32) / 0.38) ** 2))
        return min(1.0, w_left + w_right) * face_lock(u, v)

    def mitten_left(u: float, v: float) -> float:
        return math.exp(-(((u + 0.24) / 0.18) ** 2 + ((v - 0.26) / 0.20) ** 2)) * face_lock(u, v)

    def mitten_right(u: float, v: float) -> float:
        return math.exp(-(((u + 0.00) / 0.18) ** 2 + ((v - 0.28) / 0.20) ** 2)) * face_lock(u, v)

    def fn_neutral(u: float, v: float):
        return 0.0, 0.0

    def fn_breath(u: float, v: float):
        aw = abd_weight(u, v)
        mw = min(1.0, mitten_left(u, v) + mitten_right(u, v))
        return (u - 0.34) * 0.06 * aw, (v + 0.22) * 0.06 * aw - 0.04 * mw

    def fn_curious_perk(u: float, v: float):
        # Whole cute head perches slightly taller, abdomen tucks softly
        head = math.exp(-(((u + 0.10) / 0.42) ** 2 + ((v + 0.04) / 0.34) ** 2))
        aw = abd_weight(u, v)
        return -0.02 * head, -0.055 * head + 0.045 * aw

    def fn_crouch(u: float, v: float):
        # Pre-jump spring coil: legs brace outward/down, body compresses low
        lw = legs_weight(u, v)
        aw = abd_weight(u, v)
        dx = (0.11 if u > -0.05 else -0.11) * lw
        dy = 0.07 * lw + 0.09 * aw
        return dx, dy

    def fn_air_leap(u: float, v: float):
        # Airborne pounce: front mittens & left forelegs reach forward-up, rear legs trail down-back
        ml = mitten_left(u, v)
        mr = mitten_right(u, v)
        front_l = math.exp(-(((u + 0.56) / 0.26) ** 2 + ((v - 0.22) / 0.32) ** 2)) * face_lock(u, v)
        rear_r = math.exp(-(((u - 0.48) / 0.32) ** 2 + ((v - 0.34) / 0.36) ** 2)) * face_lock(u, v)
        dx = -0.12 * front_l - 0.08 * (ml + mr) + 0.14 * rear_r
        dy = -0.15 * front_l - 0.12 * (ml + mr) + 0.12 * rear_r
        return dx, dy

    def fn_land_cushion(u: float, v: float):
        # Soft chubby touchdown squash with splayed legs
        lw = legs_weight(u, v)
        aw = abd_weight(u, v)
        dx = (0.14 if u > -0.05 else -0.14) * lw + 0.05 * aw
        dy = 0.06 * lw + 0.07 * aw
        return dx, dy

    def fn_scurry_step(u: float, v: float):
        w_l = math.exp(-(((u + 0.56) / 0.28) ** 2 + ((v - 0.30) / 0.36) ** 2)) * face_lock(u, v)
        w_r = math.exp(-(((u - 0.44) / 0.34) ** 2 + ((v - 0.32) / 0.38) ** 2)) * face_lock(u, v)
        return -0.05 * w_l + 0.05 * w_r, -0.10 * w_l + 0.06 * w_r

    def fn_wave_left(u: float, v: float):
        # Cute left mitten + left foreleg wave up enthusiastically!
        ml = mitten_left(u, v)
        fl = math.exp(-(((u + 0.52) / 0.24) ** 2 + ((v - 0.24) / 0.28) ** 2)) * face_lock(u, v)
        return 0.06 * ml - 0.06 * fl, -0.16 * ml - 0.18 * fl

    def fn_wave_right(u: float, v: float):
        # Cute right mitten + right foreleg wave up enthusiastically!
        mr = mitten_right(u, v)
        fr = math.exp(-(((u - 0.34) / 0.24) ** 2 + ((v - 0.28) / 0.28) ** 2)) * face_lock(u, v)
        return -0.06 * mr + 0.04 * fr, -0.16 * mr - 0.17 * fr

    def fn_shy_coalball(u: float, v: float):
        # Pull short legs neatly inward & tuck mittens up toward cheeks
        lw = legs_weight(u, v)
        mw = min(1.0, mitten_left(u, v) + mitten_right(u, v))
        dx = (-0.22 * (u + 0.05)) * lw
        dy = (-0.18 * (v - 0.06)) * lw - 0.09 * mw
        return dx, dy

    def fn_wiggle_left(u: float, v: float):
        # Classic jumping-spider pre-pounce butt wiggle left while eyes lock steady
        aw = abd_weight(u, v)
        return -0.16 * aw, -0.09 * aw

    def fn_wiggle_right(u: float, v: float):
        # Classic jumping-spider pre-pounce butt wiggle right while eyes lock steady
        aw = abd_weight(u, v)
        return 0.14 * aw, 0.12 * aw

    warp_specs = [
        fn_neutral,                     # F0: crisp neutral
        with_edge_guard(fn_breath),     # F1: fluffy breath
        with_edge_guard(fn_curious_perk),  # F2: curious alert perk
        with_edge_guard(fn_crouch),     # F3: pre-jump crouch
        with_edge_guard(fn_air_leap),   # F4: airborne pounce leap
        with_edge_guard(fn_land_cushion),  # F5: landing cushion bounce
        with_edge_guard(fn_scurry_step),   # F6: quick scurry step
        with_edge_guard(fn_wave_left),  # F7: left mitten wave
        with_edge_guard(fn_wave_right), # F8: right mitten wave
        with_edge_guard(fn_shy_coalball),  # F9: shy coal-ball tuck
        with_edge_guard(fn_wiggle_left),   # F10: pre-pounce butt wiggle left
        with_edge_guard(fn_wiggle_right),  # F11: pre-pounce butt wiggle right
    ]

    for fn in warp_specs:
        w_im = mesh_warp_rgba(base, fn, grid_n=14)
        frames.append(resize_clean_rgba(w_im, (target_w, target_h)))
    return frames


def tint_molt_species(base_gbb_molt: Image.Image, species: str) -> Image.Image:
    """Create species-accurate colored-pencil upside-down molt sprite from GBB master."""
    if species == "gbb":
        return base_gbb_molt.copy()

    arr = np.array(base_gbb_molt.convert("RGBA"), dtype=np.float32)
    r, g, b, a = arr[..., 0], arr[..., 1], arr[..., 2], arr[..., 3]
    lum = 0.299 * r + 0.587 * g + 0.114 * b

    # Segment GBB molt regions by color: cobalt-blue legs, orange abdomen, teal carapace
    is_blue_leg = (b > r + 18) & (b > g + 6)
    is_orange_abd = (r > b + 36) & (r > g + 10)
    is_teal_cap = (g > r + 8) & (b > r + 8) & (~is_blue_leg)

    out_r, out_g, out_b = r.copy(), g.copy(), b.copy()

    if species == "sling":
        # Warm fluffy taupe-brown sling fur across legs, carapace & abdomen
        out_r = np.where(is_blue_leg, lum * 1.06 + 18, out_r)
        out_g = np.where(is_blue_leg, lum * 0.96 + 12, out_g)
        out_b = np.where(is_blue_leg, lum * 0.84 + 6, out_b)
        out_r = np.where(is_orange_abd, lum * 0.92 + 12, out_r)
        out_g = np.where(is_orange_abd, lum * 0.80 + 8, out_g)
        out_b = np.where(is_orange_abd, lum * 0.68 + 6, out_b)
        out_r = np.where(is_teal_cap, lum * 0.95 + 14, out_r)
        out_g = np.where(is_teal_cap, lum * 0.86 + 10, out_g)
        out_b = np.where(is_teal_cap, lum * 0.74 + 6, out_b)
    elif species == "pinktoe":
        # Iridescent lavender-periwinkle legs + soft pink tips + violet-plum abdomen
        h, w = r.shape
        yy, _ = np.mgrid[0:h, 0:w]
        is_tip = is_blue_leg & (yy < h * 0.34)
        out_r = np.where(is_blue_leg, np.minimum(255, r * 0.85 + 78), out_r)
        out_g = np.where(is_blue_leg, np.minimum(255, g * 0.92 + 48), out_g)
        out_b = np.where(is_blue_leg, np.minimum(255, b * 0.92 + 45), out_b)
        out_r = np.where(is_tip, np.minimum(255, lum * 0.7 + 148), out_r)
        out_g = np.where(is_tip, np.minimum(255, lum * 0.55 + 92), out_g)
        out_b = np.where(is_tip, np.minimum(255, lum * 0.6 + 108), out_b)
        out_r = np.where(is_orange_abd, lum * 0.88 + 38, out_r)
        out_g = np.where(is_orange_abd, lum * 0.62 + 22, out_g)
        out_b = np.where(is_orange_abd, lum * 0.86 + 44, out_b)
    elif species == "redknee":
        # Espresso-chocolate fuzzy legs with vibrant orange-coral knee band + dark velvety abdomen
        h, w = r.shape
        yy, _ = np.mgrid[0:h, 0:w]
        is_knee_band = is_blue_leg & (yy > h * 0.34) & (yy < h * 0.48)
        out_r = np.where(is_blue_leg, lum * 0.74 + 14, out_r)
        out_g = np.where(is_blue_leg, lum * 0.56 + 8, out_g)
        out_b = np.where(is_blue_leg, lum * 0.44 + 6, out_b)
        out_r = np.where(is_knee_band, np.minimum(255, lum * 1.05 + 120), out_r)
        out_g = np.where(is_knee_band, np.minimum(255, lum * 0.55 + 42), out_g)
        out_b = np.where(is_knee_band, np.minimum(255, lum * 0.25 + 12), out_b)
        out_r = np.where(is_orange_abd, lum * 0.58 + 14, out_r)
        out_g = np.where(is_orange_abd, lum * 0.45 + 8, out_g)
        out_b = np.where(is_orange_abd, lum * 0.36 + 6, out_b)
        out_r = np.where(is_teal_cap, lum * 0.68 + 18, out_r)
        out_g = np.where(is_teal_cap, lum * 0.54 + 12, out_g)
        out_b = np.where(is_teal_cap, lum * 0.42 + 8, out_b)

    res = np.dstack([
        np.clip(out_r, 0, 255).astype(np.uint8),
        np.clip(out_g, 0, 255).astype(np.uint8),
        np.clip(out_b, 0, 255).astype(np.uint8),
        a.astype(np.uint8),
    ])
    return Image.fromarray(res, "RGBA")


def build_molt_3_frames(molt_rgba: Image.Image, target_w: int, target_h: int) -> list[Image.Image]:
    """Bake 3 rhythmic leg-flexing frames for upside-down molting."""
    base = resize_clean_rgba(molt_rgba, (512, 512))
    frames: list[Image.Image] = []
    for k, amp in enumerate((0.0, 0.095, -0.080)):
        def fn(u: float, v: float, a=amp):
            # Upward legs live in upper half (v < 0.05)
            leg_zone = smoothstep(0.12, -0.65, v)
            wave = math.sin(u * 6.0 + a * 18.0)
            dx = a * 0.85 * wave * leg_zone - a * 0.45 * u * leg_zone
            dy = a * 0.95 * leg_zone * (0.6 + 0.4 * math.cos(u * 5.0))
            return dx, dy
        w_im = mesh_warp_rgba(base, fn, grid_n=12)
        frames.append(resize_clean_rgba(w_im, (target_w, target_h)))
    return frames


# ============================================================================
# 3. Hand-Crafted Silk Carpet, Props & V8 Unified Sticker Icons
# ============================================================================
def new_canvas(w=SZ, h=SZ):
    return Image.new("RGBA", (w, h), (0, 0, 0, 0))


def new_mask(w=SZ, h=SZ):
    return Image.new("L", (w, h), 0)


def dilate_alpha(alpha: Image.Image, radius: int) -> Image.Image:
    out = alpha.copy()
    rings = [radius] + ([radius // 2] if radius > 10 else [])
    for r in rings:
        steps = max(24, int(2 * math.pi * r / 3))
        for i in range(steps):
            ang = 2 * math.pi * i / steps
            dx = int(round(math.cos(ang) * r))
            dy = int(round(math.sin(ang) * r))
            shifted = ImageChops.offset(alpha, dx, dy)
            if dx > 0:
                ImageDraw.Draw(shifted).rectangle([0, 0, dx - 1, alpha.height - 1], fill=0)
            elif dx < 0:
                ImageDraw.Draw(shifted).rectangle([alpha.width + dx, 0, alpha.width - 1, alpha.height - 1], fill=0)
            if dy > 0:
                ImageDraw.Draw(shifted).rectangle([0, 0, alpha.width - 1, dy - 1], fill=0)
            elif dy < 0:
                ImageDraw.Draw(shifted).rectangle([0, alpha.height + dy, alpha.width - 1, alpha.height - 1], fill=0)
            out = ImageChops.lighter(out, shifted)
    return out.point(lambda p: 255 if p > 80 else int(p * 3.1))


def add_outline(fill_im: Image.Image, width: int = OUTLINE_W, color=C_INK) -> Image.Image:
    alpha = fill_im.getchannel("A")
    dil = dilate_alpha(alpha, width)
    solid = Image.new("RGBA", fill_im.size, (*color[:3], 255))
    solid.putalpha(dil)
    return Image.alpha_composite(solid, fill_im)


def capsule(d: ImageDraw.ImageDraw, p1, p2, radius: float, fill):
    x1, y1 = p1
    x2, y2 = p2
    d.line([(x1, y1), (x2, y2)], fill=fill, width=max(1, int(round(radius * 2))))
    d.ellipse([x1 - radius, y1 - radius, x1 + radius, y1 + radius], fill=fill)
    d.ellipse([x2 - radius, y2 - radius, x2 + radius, y2 + radius], fill=fill)


def poly_capsule(d: ImageDraw.ImageDraw, pts, radius: float, fill):
    for i in range(len(pts) - 1):
        capsule(d, pts[i], pts[i + 1], radius, fill)


def paint_3tone(canvas: Image.Image, mask: Image.Image, base_col, shadow_col,
                shadow_shift=(0, 22), hl_box=None, hl_alpha=120):
    layer = new_canvas(canvas.width, canvas.height)
    base_img = Image.new("RGBA", canvas.size, (*base_col[:3], base_col[3] if len(base_col) == 4 else 255))
    layer.paste(base_img, (0, 0), mask)
    bbox = mask.getbbox()
    if bbox and shadow_col is not None:
        sx, sy = shadow_shift
        up_mask = ImageChops.offset(mask, -sx, -sy)
        if sy > 0:
            ImageDraw.Draw(up_mask).rectangle([0, mask.height - sy, mask.width - 1, mask.height - 1], fill=0)
        if sx > 0:
            ImageDraw.Draw(up_mask).rectangle([mask.width - sx, 0, mask.width - 1, mask.height - 1], fill=0)
        sh_mask = ImageChops.darker(ImageChops.subtract(mask, up_mask), mask)
        sh_img = Image.new("RGBA", canvas.size, (*shadow_col[:3], shadow_col[3] if len(shadow_col) == 4 else 255))
        sh_layer = new_canvas(canvas.width, canvas.height)
        sh_layer.paste(sh_img, (0, 0), sh_mask)
        layer = Image.alpha_composite(layer, sh_layer)
    if bbox and hl_alpha > 0:
        x0, y0, x1, y1 = bbox
        bw, bh = x1 - x0, y1 - y0
        if hl_box is None:
            hl_box = [x0 + bw * 0.14, y0 + bh * 0.12, x0 + bw * 0.56, y0 + bh * 0.42]
        hm = new_mask(canvas.width, canvas.height)
        ImageDraw.Draw(hm).ellipse(hl_box, fill=hl_alpha)
        hm = ImageChops.darker(hm, mask)
        hl_solid = Image.new("RGBA", canvas.size, (255, 252, 240, 255))
        hl_solid.putalpha(hm)
        layer = Image.alpha_composite(layer, hl_solid)
    return Image.alpha_composite(canvas, layer)


def ell_3tone(canvas: Image.Image, box, base_col, shadow_col, shadow_shift=(8, 20), hl_box=None, hl_alpha=120):
    m = new_mask(canvas.width, canvas.height)
    ImageDraw.Draw(m).ellipse(box, fill=255)
    return paint_3tone(canvas, m, base_col, shadow_col, shadow_shift, hl_box, hl_alpha)


def paper_grain_alpha(im: Image.Image, seed: int = 108, max_alpha: int = 11) -> Image.Image:
    rng = random.Random(seed)
    w, h = im.size
    gw, gh = max(1, w // 2), max(1, h // 2)
    grain = Image.new("RGBA", (gw, gh), (0, 0, 0, 0))
    px = grain.load()
    for y in range(gh):
        for x in range(gw):
            v = rng.randint(0, 255)
            if v > 165:
                px[x, y] = (255, 250, 238, rng.randint(4, max_alpha))
            elif v < 90:
                px[x, y] = (74, 54, 42, rng.randint(4, max_alpha))
    grain = grain.resize((w, h), Image.Resampling.BILINEAR)
    grain.putalpha(ImageChops.multiply(grain.getchannel("A"), im.getchannel("A")))
    return Image.alpha_composite(im, grain)


def build_plush_silk_mat(target_w=172, target_h=116) -> Image.Image:
    """Painterly feathery colored-pencil white silk nest carpet with soft fibrous wisps."""
    w, h = 512, 346
    rng = random.Random(884)
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # Soft warm-grey silk under-cushion
    for k in range(28):
        ang = rng.uniform(0, 2 * math.pi)
        rx = rng.uniform(95, 198)
        ry = rng.uniform(52, 118)
        ox = w * 0.5 + math.cos(ang) * rng.uniform(0, 44)
        oy = h * 0.5 + math.sin(ang) * rng.uniform(0, 26)
        col = (242, 238, 232, rng.randint(24, 52))
        d.ellipse([ox - rx, oy - ry, ox + rx, oy + ry], fill=col)
    im = im.filter(ImageFilter.GaussianBlur(7.0))

    # Crisp interwoven silk pencil strands
    strands = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(strands)
    for _ in range(130):
        a0 = rng.uniform(0, 2 * math.pi)
        a1 = a0 + rng.uniform(0.6, 2.3)
        rx0, ry0 = rng.uniform(60, 212), rng.uniform(38, 126)
        rx1, ry1 = rng.uniform(55, 205), rng.uniform(35, 122)
        p0 = (w * 0.5 + math.cos(a0) * rx0, h * 0.5 + math.sin(a0) * ry0)
        p1 = (w * 0.5 + math.cos(a1) * rx1, h * 0.5 + math.sin(a1) * ry1)
        shade = rng.choice([(255, 254, 250, 145), (248, 245, 240, 120), (218, 212, 204, 95)])
        sd.line([p0, p1], fill=shade, width=rng.randint(2, 4))
    # Bright plush inner cloud
    inner = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(inner).ellipse([88, 66, w - 88, h - 66], fill=(252, 250, 246, 175))
    inner = inner.filter(ImageFilter.GaussianBlur(12.0))
    out = Image.alpha_composite(Image.alpha_composite(im, inner), strands)
    return resize_clean_rgba(out, (target_w, target_h))


def _draw_star4(d: ImageDraw.ImageDraw, cx: float, cy: float, r: float, fill):
    pts = []
    for i in range(8):
        ang = i * math.pi * 0.25
        rad = r if (i % 2 == 0) else (r * 0.34)
        pts.append((cx + math.cos(ang) * rad, cy + math.sin(ang) * rad))
    d.polygon(pts, fill=fill)


def build_emote_heart(target_px=28) -> Image.Image:
    """Warm hand-drawn colored-pencil coral-pink heart + golden sparkle."""
    fill = new_canvas()
    m = new_mask()
    md = ImageDraw.Draw(m)
    md.ellipse([88, 126, 266, 304], fill=255)
    md.ellipse([226, 126, 404, 304], fill=255)
    md.polygon([(98, 240), (394, 240), (246, 428)], fill=255)
    fill = paint_3tone(fill, m, (242, 132, 142), (214, 96, 108),
                       shadow_shift=(14, 26), hl_box=[118, 152, 214, 230], hl_alpha=150)
    # Tiny warm gold 4-point star sparkle in upper-right
    d = ImageDraw.Draw(fill)
    _draw_star4(d, 412, 106, 56, (250, 214, 114, 255))
    _draw_star4(d, 412, 106, 28, (255, 250, 224, 255))
    out = paper_grain_alpha(add_outline(fill, 20, C_INK), seed=511)
    return resize_clean_rgba(out, (target_px, target_px))


def build_emote_shy(target_px=28) -> Image.Image:
    """Cute sky-blue teardrop sweat bead + two tiny rosy blush strokes."""
    fill = new_canvas()
    m = new_mask()
    md = ImageDraw.Draw(m)
    md.ellipse([110, 204, 314, 418], fill=255)
    md.polygon([(212, 74), (118, 278), (306, 278)], fill=255)
    fill = paint_3tone(fill, m, (136, 202, 236), (92, 162, 206),
                       shadow_shift=(14, 24), hl_box=[146, 222, 206, 294], hl_alpha=175)
    d = ImageDraw.Draw(fill)
    d.ellipse([156, 238, 198, 286], fill=(242, 252, 255, 220))
    # Two tiny diagonal rosy-pink blush strokes beside the sweat drop
    capsule(d, (346, 296), (384, 222), 18, (240, 144, 154, 255))
    capsule(d, (406, 326), (442, 252), 18, (240, 144, 154, 255))
    out = paper_grain_alpha(add_outline(fill, 20, C_INK), seed=512)
    return resize_clean_rgba(out, (target_px, target_px))


def build_emote_dew(target_px=28) -> Image.Image:
    """Refreshing crystal aqua dewdrop + twin cheerful star sparkles."""
    fill = new_canvas()
    m = new_mask()
    md = ImageDraw.Draw(m)
    md.ellipse([126, 212, 344, 434], fill=255)
    md.polygon([(235, 86), (136, 286), (334, 286)], fill=255)
    fill = paint_3tone(fill, m, (116, 208, 226), (74, 168, 192),
                       shadow_shift=(14, 26), hl_box=[164, 236, 230, 310], hl_alpha=185)
    d = ImageDraw.Draw(fill)
    d.ellipse([176, 248, 218, 298], fill=(240, 253, 255, 235))
    _draw_star4(d, 398, 134, 54, (254, 232, 146, 255))
    _draw_star4(d, 108, 154, 40, (254, 238, 174, 255))
    out = paper_grain_alpha(add_outline(fill, 20, C_INK), seed=513)
    return resize_clean_rgba(out, (target_px, target_px))


def build_backpack(target_w=38, target_h=36) -> Image.Image:
    fill = new_canvas()
    m = new_mask()
    ImageDraw.Draw(m).rounded_rectangle([104, 136, 408, 408], radius=96, fill=255)
    fill = paint_3tone(fill, m, (124, 182, 128), (84, 138, 90), shadow_shift=(12, 24), hl_alpha=120)
    d = ImageDraw.Draw(fill)
    d.polygon([(204, 146), (172, 74), (244, 126)], fill=(142, 196, 142, 255))
    d.polygon([(308, 146), (340, 74), (268, 126)], fill=(104, 160, 108, 255))
    capsule(d, (124, 266), (388, 266), 14, (222, 166, 92, 255))
    capsule(d, (256, 174), (256, 384), 12, (222, 166, 92, 255))
    out = paper_grain_alpha(add_outline(fill, 22), seed=206)
    return resize_clean_rgba(out, (target_w, target_h))


def build_leaf_note(target_w=68, target_h=50) -> Image.Image:
    fill = new_canvas()
    c1, c2 = new_mask(), new_mask()
    ImageDraw.Draw(c1).ellipse([88, 96, 444, 424], fill=255)
    ImageDraw.Draw(c2).ellipse([68, 126, 424, 454], fill=255)
    m = ImageChops.darker(c1, c2)
    fill = paint_3tone(fill, m, (142, 194, 136), (96, 148, 96), shadow_shift=(12, 20), hl_alpha=110)
    d = ImageDraw.Draw(fill)
    d.rounded_rectangle([176, 206, 344, 332], radius=16, fill=(252, 246, 232, 255),
                        outline=(146, 120, 96, 255), width=8)
    for ly in (244, 274, 302):
        capsule(d, (202, ly), (318, ly), 5, (128, 104, 86, 210))
    out = paper_grain_alpha(add_outline(fill, 18), seed=207)
    return resize_clean_rgba(out, (target_w, target_h))


def _finalize_v8_icon(im_512: Image.Image, seed: int) -> Image.Image:
    return paper_grain_alpha(im_512, seed=seed, max_alpha=11)


def build_fruit_fly() -> Image.Image:
    fill = new_canvas()
    d = ImageDraw.Draw(fill)
    leg_col = (118, 84, 56, 255)
    for p1, p2 in [((214, 210), (144, 174)), ((298, 210), (368, 174)),
                   ((208, 258), (132, 260)), ((304, 258), (380, 260)),
                   ((214, 306), (146, 356)), ((298, 306), (366, 356))]:
        capsule(d, p1, p2, 13, leg_col)
    ab_box = [194, 248, 318, 412]
    fill = ell_3tone(fill, ab_box, (236, 172, 74), (188, 122, 44), shadow_shift=(10, 24), hl_alpha=110)
    ab_m = new_mask()
    ImageDraw.Draw(ab_m).ellipse(ab_box, fill=255)
    bands = new_canvas()
    bd = ImageDraw.Draw(bands)
    bd.rectangle([180, 312, 332, 338], fill=(104, 66, 44, 245))
    bd.rectangle([180, 360, 332, 386], fill=(104, 66, 44, 245))
    bands.putalpha(ImageChops.darker(bands.getchannel("A"), ab_m))
    fill = Image.alpha_composite(fill, bands)
    fill = ell_3tone(fill, [202, 174, 310, 282], (244, 192, 96), (204, 144, 56), shadow_shift=(8, 18), hl_alpha=125)
    fill = ell_3tone(fill, [212, 120, 300, 196], (224, 168, 84), (182, 124, 52), shadow_shift=(6, 14), hl_alpha=80)
    for ex0, ex1 in [(178, 250), (262, 334)]:
        fill = ell_3tone(fill, [ex0, 108, ex1, 184], (236, 68, 52), (182, 38, 30),
                         shadow_shift=(6, 16), hl_box=[ex0 + 12, 120, ex0 + 36, 144], hl_alpha=225)
    wings_layer = new_canvas()
    for side in (-1, 1):
        w_one = ell_3tone(new_canvas(), [212, 140, 300, 356], (208, 238, 255, 222),
                          (150, 198, 228, 228), shadow_shift=(8, 22), hl_box=[226, 162, 266, 256], hl_alpha=175)
        capsule(ImageDraw.Draw(w_one), (256, 174), (256, 314), 4, (130, 174, 206, 180))
        rot = w_one.rotate(side * 30, resample=Image.Resampling.BICUBIC, center=(256, 152))
        shifted = new_canvas()
        shifted.alpha_composite(rot, (side * 34, 58))
        wings_layer = Image.alpha_composite(wings_layer, shifted)
    wing_alpha = wings_layer.getchannel("A")
    wing_rim = ImageChops.subtract(dilate_alpha(wing_alpha, 8), wing_alpha)
    rim_img = Image.new("RGBA", (SZ, SZ), (98, 124, 144, 230))
    rim_img.putalpha(wing_rim)
    body_plus_wings = Image.alpha_composite(Image.alpha_composite(fill, rim_img), wings_layer)
    tilted = body_plus_wings.rotate(-20, resample=Image.Resampling.BICUBIC, center=(256, 256))
    return _finalize_v8_icon(add_outline(tilted, OUTLINE_W), seed=101)


def build_dubia() -> Image.Image:
    fill = new_canvas()
    d = ImageDraw.Draw(fill)
    leg_col = (112, 62, 38, 255)
    for pts in [[(180, 196), (118, 172)], [(332, 196), (394, 172)],
                [(154, 266), (92, 274)], [(358, 266), (420, 274)],
                [(166, 344), (114, 396)], [(346, 344), (398, 396)]]:
        capsule(d, pts[0], pts[1], 16, leg_col)
    poly_capsule(d, [(224, 130), (190, 96), (150, 84)], 9, (118, 72, 46, 255))
    poly_capsule(d, [(288, 130), (322, 96), (362, 84)], 9, (118, 72, 46, 255))
    body_box = [146, 184, 366, 434]
    fill = ell_3tone(fill, body_box, (186, 98, 54), (134, 62, 32), shadow_shift=(10, 32),
                     hl_box=[184, 214, 286, 322], hl_alpha=155)
    body_m = new_mask()
    ImageDraw.Draw(body_m).ellipse(body_box, fill=255)
    segs = new_canvas()
    sd = ImageDraw.Draw(segs)
    for y in (270, 322, 372):
        sd.arc([140, y - 34, 372, y + 36], 18, 162, fill=(108, 52, 28, 215), width=11)
        sd.arc([148, y - 26, 364, y + 44], 24, 156, fill=(228, 154, 96, 150), width=5)
    segs.putalpha(ImageChops.darker(segs.getchannel("A"), body_m))
    fill = Image.alpha_composite(fill, segs)
    fill = ell_3tone(fill, [166, 114, 346, 224], (124, 64, 38), (82, 40, 24), shadow_shift=(8, 20),
                     hl_box=[198, 128, 286, 174], hl_alpha=125)
    ImageDraw.Draw(fill).arc([168, 168, 344, 232], 14, 166, fill=(246, 214, 166, 235), width=12)
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=102)


def build_mealworm(scale=1.0, offset=(0, 0), with_outline=True) -> Image.Image:
    segs = [(346, 304, 44), (350, 224, 52), (304, 156, 56),
            (226, 146, 58), (162, 204, 56), (156, 288, 54), (206, 356, 50)]
    fill = new_canvas()
    for idx, (cx, cy, r) in enumerate(segs):
        cx = 256 + (cx - 256) * scale + offset[0]
        cy = 256 + (cy - 256) * scale + offset[1]
        r = r * scale
        box = [cx - r, cy - r, cx + r, cy + r]
        if idx == len(segs) - 1:
            fill = ell_3tone(fill, box, (132, 80, 42), (82, 46, 24), shadow_shift=(8, 16),
                             hl_box=[cx - r * 0.55, cy - r * 0.58, cx + r * 0.15, cy - r * 0.02], hl_alpha=145)
        else:
            c_base = (248, 204, 86) if idx % 2 == 0 else (238, 184, 64)
            c_shad = (198, 134, 36) if idx % 2 == 0 else (182, 114, 28)
            fill = ell_3tone(fill, box, c_base, c_shad, shadow_shift=(8, 18),
                             hl_box=[cx - r * 0.56, cy - r * 0.60, cx + r * 0.22, cy + r * 0.04], hl_alpha=175)
        if idx < len(segs) - 1:
            ImageDraw.Draw(fill).arc(box, 20, 150, fill=(138, 86, 30, 145), width=max(2, int(7 * scale)))
    if not with_outline:
        return fill
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=103)


def build_cricket() -> Image.Image:
    fill = new_canvas()
    d = ImageDraw.Draw(fill)
    leg_dk = (112, 116, 58, 255)
    leg_lt = (164, 174, 88, 255)
    poly_capsule(d, [(174, 232), (126, 174), (82, 136)], 10, (98, 102, 52, 255))
    poly_capsule(d, [(196, 224), (168, 152), (144, 104)], 9, (98, 102, 52, 255))
    poly_capsule(d, [(196, 304), (170, 356), (144, 386)], 13, leg_dk)
    poly_capsule(d, [(244, 310), (236, 364), (218, 390)], 13, leg_dk)
    fill = ell_3tone(fill, [224, 240, 412, 336], (164, 174, 88), (118, 128, 60), shadow_shift=(8, 24), hl_alpha=125)
    fill = ell_3tone(fill, [176, 224, 274, 326], (182, 192, 102), (132, 142, 68), shadow_shift=(8, 20), hl_alpha=135)
    fill = ell_3tone(fill, [118, 212, 210, 314], (172, 182, 96), (122, 132, 64), shadow_shift=(8, 20), hl_alpha=120)
    fill = ell_3tone(fill, [146, 232, 188, 274], (58, 44, 34), (34, 24, 18), shadow_shift=(4, 8),
                     hl_box=[154, 238, 170, 254], hl_alpha=230)
    d = ImageDraw.Draw(fill)
    poly_capsule(d, [(256, 286), (342, 158)], 24, leg_lt)
    poly_capsule(d, [(342, 158), (402, 348), (434, 378)], 15, leg_dk)
    capsule(d, (268, 272), (334, 174), 8, (220, 230, 148, 190))
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=104)


def build_medallion_feed() -> Image.Image:
    fill = new_canvas()
    fill = ell_3tone(fill, [78, 276, 434, 418], (190, 140, 88), (138, 92, 52), shadow_shift=(10, 24),
                     hl_box=[114, 294, 270, 350], hl_alpha=110)
    fill = ell_3tone(fill, [112, 298, 400, 392], (148, 102, 58), (112, 74, 40), shadow_shift=(6, 14), hl_alpha=55)
    worm = build_mealworm(scale=0.66, offset=(2, -52), with_outline=False)
    fill = Image.alpha_composite(fill, add_outline(worm, 16, color=C_INK))
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=105)


def build_medallion_mist() -> Image.Image:
    fill = new_canvas()
    lm = new_mask()
    ImageDraw.Draw(lm).ellipse([104, 82, 412, 436], fill=255)
    fill = paint_3tone(fill, lm, (124, 182, 114), (82, 134, 78), shadow_shift=(14, 28),
                       hl_box=[146, 112, 286, 226], hl_alpha=105)
    ImageDraw.Draw(fill).line([(178, 398), (336, 128)], fill=(76, 124, 72, 200), width=14)
    for cx, cy, s in [(208, 246, 1.0), (316, 304, 0.62)]:
        dm = new_mask()
        dd = ImageDraw.Draw(dm)
        r = int(78 * s)
        dd.ellipse([cx - r, cy - r * 0.45, cx + r, cy + r * 1.45], fill=255)
        dd.polygon([(cx, cy - r * 1.55), (cx - r * 0.96, cy + r * 0.35), (cx + r * 0.96, cy + r * 0.35)], fill=255)
        drop = paint_3tone(new_canvas(), dm, (124, 214, 244), (66, 158, 206), shadow_shift=(8, 22),
                           hl_box=[cx - r * 0.52, cy - r * 0.32, cx - r * 0.04, cy + r * 0.42], hl_alpha=235)
        fill = Image.alpha_composite(fill, add_outline(drop, int(14 * s) + 6, color=C_INK))
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=106)


def build_medallion_travel() -> Image.Image:
    """Forest trail signpost with a sage leaf (item-free wandering stroll)."""
    fill = new_canvas()
    # Sturdy warm oak trail post
    pm = new_mask()
    ImageDraw.Draw(pm).rounded_rectangle([232, 114, 280, 424], radius=16, fill=255)
    fill = paint_3tone(fill, pm, (176, 128, 82), (126, 86, 52), shadow_shift=(10, 16), hl_alpha=85)
    # Right-pointing upper woodland trail arrow board
    am1 = new_mask()
    ImageDraw.Draw(am1).polygon([(136, 146), (346, 146), (408, 192), (346, 238), (136, 238)], fill=255)
    fill = paint_3tone(fill, am1, (226, 184, 124), (176, 132, 78), shadow_shift=(8, 20), hl_alpha=125)
    # Left-pointing lower woodland trail board
    am2 = new_mask()
    ImageDraw.Draw(am2).polygon([(366, 254), (164, 254), (108, 294), (164, 334), (366, 334)], fill=255)
    fill = paint_3tone(fill, am2, (206, 160, 102), (154, 112, 66), shadow_shift=(8, 18), hl_alpha=105)
    # Fresh sprouting sage leaf on top of signpost
    lm = new_mask()
    ImageDraw.Draw(lm).ellipse([246, 72, 344, 148], fill=255)
    fill = paint_3tone(fill, lm, (124, 186, 116), (78, 136, 76), shadow_shift=(8, 14), hl_alpha=135)
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=109)


def build_medallion_relics() -> Image.Image:
    """Warm oak forest curio chest slightly open with glowing amber relic gem."""
    fill = new_canvas()
    # Chest base body
    bm = new_mask()
    ImageDraw.Draw(bm).rounded_rectangle([98, 224, 414, 404], radius=34, fill=255)
    fill = paint_3tone(fill, bm, (186, 132, 80), (132, 86, 48), shadow_shift=(10, 26), hl_alpha=95)
    # Arched wooden lid tilted slightly open
    lm = new_mask()
    ImageDraw.Draw(lm).rounded_rectangle([94, 124, 418, 232], radius=52, fill=255)
    fill = paint_3tone(fill, lm, (210, 156, 98), (156, 106, 60), shadow_shift=(10, 22), hl_alpha=130)
    # Warm brass bands across chest
    d = ImageDraw.Draw(fill)
    capsule(d, (162, 136), (162, 394), 13, (230, 184, 86, 255))
    capsule(d, (350, 136), (350, 394), 13, (230, 184, 86, 255))
    capsule(d, (106, 228), (406, 228), 11, (102, 64, 36, 240))
    # Glowing amber-crystal relic clasp in the center
    fill = ell_3tone(fill, [212, 190, 300, 278], (248, 206, 84), (206, 136, 36),
                     shadow_shift=(6, 14), hl_box=[226, 202, 264, 236], hl_alpha=235)
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=110)


def build_medallion_habitat() -> Image.Image:
    """Three-spider / three-terrarium cluster icon for intuitive 3-spider switching."""
    fill = new_canvas()
    # Three distinct colored mini habitat-spider badges arranged in a clear triangle
    # Top: sage canopy (Pinktoe), Bottom-left: terracotta burrow (Redknee), Bottom-right: azure silk-valley (GBB)
    badges = [
        (256, 154, 86, (124, 186, 120), (80, 138, 82),  (164, 146, 214)),
        (158, 326, 86, (226, 144, 84),  (176, 96, 46),  (92, 66, 52)),
        (354, 326, 86, (98, 152, 216),  (62, 108, 168), (228, 132, 62)),
    ]
    d = ImageDraw.Draw(fill)
    # Soft connecting triangle ring behind the 3 badges
    d.ellipse([136, 148, 376, 388], outline=(182, 152, 118, 230), width=20)
    for cx, cy, r, c_hi, c_lo, sp_col in badges:
        badge = ell_3tone(new_canvas(), [cx - r, cy - r, cx + r, cy + r], c_hi, c_lo,
                          shadow_shift=(8, 16), hl_box=[cx - r * 0.55, cy - r * 0.62, cx + r * 0.25, cy - r * 0.05],
                          hl_alpha=125)
        bd = ImageDraw.Draw(badge)
        # Tiny adorable 8-leg spider silhouette inside each nest badge
        for side in (-1, 1):
            for dy in (-22, -6, 10, 24):
                capsule(bd, (cx + side * 12, cy + dy * 0.45), (cx + side * 44, cy + dy), 7, (74, 54, 42, 240))
        bd.ellipse([cx - 24, cy - 22, cx + 24, cy + 24], fill=(*sp_col, 255), outline=C_INK, width=7)
        bd.ellipse([cx - 10, cy + 1, cx - 2, cy + 9], fill=(255, 250, 242, 255))
        bd.ellipse([cx + 2, cy + 1, cx + 10, cy + 9], fill=(255, 250, 242, 255))
        fill = Image.alpha_composite(fill, add_outline(badge, 14, color=C_INK))
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=107)


def build_medallion_journal() -> Image.Image:
    fill = new_canvas()
    bm = new_mask()
    ImageDraw.Draw(bm).rounded_rectangle([126, 98, 396, 404], radius=38, fill=255)
    fill = paint_3tone(fill, bm, (226, 194, 144), (176, 138, 92), shadow_shift=(10, 26),
                       hl_box=[204, 126, 366, 264], hl_alpha=135)
    sm = new_mask()
    ImageDraw.Draw(sm).rounded_rectangle([126, 98, 198, 404], radius=24, fill=255)
    fill = paint_3tone(fill, sm, (164, 114, 72), (118, 78, 46), shadow_shift=(8, 18), hl_alpha=75)
    d = ImageDraw.Draw(fill)
    d.line([(204, 108), (204, 396)], fill=(96, 66, 44, 225), width=10)
    d.polygon([(292, 378), (344, 378), (344, 444), (318, 422), (292, 444)], fill=(112, 168, 114, 255))
    return _finalize_v8_icon(add_outline(fill, OUTLINE_W), seed=108)


def slice_treasures_sheet_2(sheet_im: Image.Image, target_px: int = 34) -> list[Image.Image]:
    """Slice 4x3 AI-illustrated treasures_sheet_2.png into 12 halo-free botanical icons."""
    w, h = sheet_im.size
    cw, ch = w / 4.0, h / 3.0
    icons: list[Image.Image] = []
    for row in range(3):
        for col in range(4):
            x0 = int(round(col * cw))
            y0 = int(round(row * ch))
            x1 = int(round((col + 1) * cw))
            y1 = int(round((row + 1) * ch))
            cell = sheet_im.crop((x0, y0, x1, y1))
            iso = extract_on_white(cell, pad_frac=0.06, t_low=10.0, t_high=36.0, pocket_thresh=14.0)
            icons.append(resize_clean_rgba(iso, (target_px, target_px)))
    return icons


def build_common_treasure_icon(idx: int, target_px: int = 34) -> Image.Image:
    """Painterly V8 colored-pencil icons for common treasures 0..11."""
    fill = new_canvas()
    d = ImageDraw.Draw(fill)
    if idx == 0:  # 露珠琥珀
        m = new_mask()
        dd = ImageDraw.Draw(m)
        dd.ellipse([136, 174, 376, 424], fill=255)
        dd.polygon([(256, 86), (144, 286), (368, 286)], fill=255)
        fill = paint_3tone(fill, m, (242, 192, 78), (194, 128, 34), shadow_shift=(10, 26),
                           hl_box=[182, 204, 252, 296], hl_alpha=210)
    elif idx == 1:  # 松针书签
        for ang, col in [(-24, (96, 158, 92, 255)), (0, (118, 178, 108, 255)), (24, (86, 144, 84, 255))]:
            rad = math.radians(ang)
            capsule(d, (256, 396), (256 + math.sin(rad) * 260, 396 - math.cos(rad) * 280), 16, col)
        capsule(d, (198, 336), (314, 336), 18, (224, 152, 82, 255))
    elif idx == 2:  # 干苔小帽
        fill = ell_3tone(fill, [104, 154, 408, 368], (138, 182, 112), (92, 134, 74), shadow_shift=(12, 24), hl_alpha=120)
        fill = ell_3tone(fill, [132, 294, 380, 386], (108, 148, 86), (76, 108, 62), shadow_shift=(6, 14), hl_alpha=60)
    elif idx == 3:  # 橡果铃铛
        fill = ell_3tone(fill, [152, 198, 360, 412], (196, 134, 76), (142, 88, 44), shadow_shift=(10, 24), hl_alpha=150)
        fill = ell_3tone(fill, [126, 128, 386, 252], (136, 92, 58), (92, 58, 36), shadow_shift=(8, 18), hl_alpha=95)
        capsule(ImageDraw.Draw(fill), (256, 134), (274, 82), 14, (108, 72, 46, 255))
    elif idx == 4:  # 萤光菌片
        fill = ell_3tone(fill, [212, 256, 300, 408], (238, 232, 212), (192, 182, 158), shadow_shift=(10, 18), hl_alpha=110)
        fill = ell_3tone(fill, [106, 134, 406, 302], (116, 224, 192), (66, 168, 144), shadow_shift=(10, 24), hl_alpha=195)
    elif idx == 5:  # 白桦树皮卷
        m = new_mask()
        ImageDraw.Draw(m).rounded_rectangle([122, 136, 390, 394], radius=58, fill=255)
        fill = paint_3tone(fill, m, (242, 232, 212), (196, 180, 154), shadow_shift=(12, 22), hl_alpha=120)
        bd = ImageDraw.Draw(fill)
        for y, x0, x1 in [(194, 166, 286), (254, 214, 344), (318, 156, 274)]:
            capsule(bd, (x0, y), (x1, y), 7, (118, 96, 78, 220))
    elif idx == 6:  # 风铃草籽
        fill = ell_3tone(fill, [138, 136, 374, 394], (158, 140, 218), (108, 92, 168), shadow_shift=(12, 24), hl_alpha=165)
        capsule(ImageDraw.Draw(fill), (256, 140), (242, 86), 12, (112, 158, 102, 255))
    elif idx == 7:  # 溪流鹅卵石
        fill = ell_3tone(fill, [104, 162, 408, 374], (158, 178, 186), (108, 128, 138), shadow_shift=(12, 26), hl_alpha=165)
        capsule(ImageDraw.Draw(fill), (168, 254), (336, 274), 8, (226, 236, 240, 165))
    elif idx == 8:  # 薄荷干叶
        c1, c2 = new_mask(), new_mask()
        ImageDraw.Draw(c1).ellipse([108, 96, 426, 404], fill=255)
        ImageDraw.Draw(c2).ellipse([86, 124, 404, 432], fill=255)
        fill = paint_3tone(fill, ImageChops.darker(c1, c2), (112, 198, 152), (68, 146, 106), shadow_shift=(12, 22), hl_alpha=135)
        ImageDraw.Draw(fill).line([(146, 366), (366, 146)], fill=(214, 244, 224, 210), width=10)
    elif idx == 9:  # 月光蛛丝球
        fill = ell_3tone(fill, [120, 120, 392, 392], (244, 240, 234), (198, 192, 184), shadow_shift=(12, 24), hl_alpha=215)
        bd = ImageDraw.Draw(fill)
        for ang in (-30, 15, 60):
            bd.arc([136, 136, 376, 376], ang, ang + 150, fill=(176, 168, 158, 175), width=8)
    elif idx == 10:  # 银杏金扇
        m = new_mask()
        ImageDraw.Draw(m).pieslice([92, 102, 420, 430], 208, 332, fill=255)
        fill = paint_3tone(fill, m, (246, 198, 72), (196, 142, 36), shadow_shift=(10, 22), hl_alpha=155)
        capsule(ImageDraw.Draw(fill), (256, 276), (256, 412), 12, (166, 122, 46, 255))
    else:  # 11 琉璃蝉蜕
        fill = ell_3tone(fill, [168, 134, 344, 398], (138, 212, 224), (82, 156, 172), shadow_shift=(10, 24), hl_alpha=195)
        fill = ell_3tone(fill, [186, 108, 326, 214], (164, 228, 238), (98, 174, 188), shadow_shift=(6, 14), hl_alpha=175)
    out = _finalize_v8_icon(add_outline(fill, 20), seed=300 + idx)
    return resize_clean_rgba(out, (target_px, target_px))


def build_expansion_treasure_icon(idx: int, target_px: int = 34) -> Image.Image:
    """Hand-crafted V8 colored-pencil icons for habitat expansion relics 24..47."""
    fill = new_canvas()
    d = ImageDraw.Draw(fill)
    if idx == 24:  # 凤梨花萼 (bromeliad crimson-pink rosette + sage center)
        for deg in (-60, -20, 20, 60, 140, -140):
            rad = math.radians(deg)
            tip = (256 + math.sin(rad) * 160, 272 - math.cos(rad) * 160)
            pm = new_mask()
            perp = (-math.cos(rad) * 44, -math.sin(rad) * 44)
            mid = (256 + math.sin(rad) * 84, 272 - math.cos(rad) * 84)
            ImageDraw.Draw(pm).polygon([
                (256, 296),
                (mid[0] + perp[0], mid[1] + perp[1]),
                tip,
                (mid[0] - perp[0], mid[1] - perp[1]),
            ], fill=255)
            fill = paint_3tone(fill, pm, (238, 126, 154), (178, 72, 104), shadow_shift=(8, 16), hl_alpha=140)
        fill = ell_3tone(fill, [198, 226, 314, 326], (142, 194, 118), (88, 140, 74), shadow_shift=(6, 12), hl_alpha=135)
    elif idx == 25:  # 气生兰根 (curling silvery-green orchid aerial roots + tiny blossom bud)
        poly_capsule(d, [(256, 148), (192, 232), (168, 324), (210, 396)], 18, (144, 188, 134, 255))
        poly_capsule(d, [(256, 152), (318, 240), (344, 336), (298, 404)], 16, (124, 172, 118, 255))
        poly_capsule(d, [(256, 158), (242, 266), (266, 366)], 15, (164, 206, 152, 255))
        fill = ell_3tone(fill, [194, 96, 318, 198], (236, 164, 204), (176, 102, 152), shadow_shift=(8, 16), hl_alpha=165)
    elif idx == 26:  # 雨林藤环 (mossy rainforest liana wreath + leaf)
        m = new_mask()
        md = ImageDraw.Draw(m)
        md.ellipse([104, 108, 408, 412], fill=255)
        md.ellipse([172, 176, 340, 344], fill=0)
        fill = paint_3tone(fill, m, (126, 178, 108), (78, 126, 68), shadow_shift=(10, 22), hl_alpha=125)
        fill = ell_3tone(fill, [296, 86, 402, 176], (152, 206, 120), (96, 148, 78), shadow_shift=(6, 12), hl_alpha=140)
    elif idx == 27:  # 紫霞蝶翼 (iridescent violet-lavender butterfly wing)
        wm = new_mask()
        ImageDraw.Draw(wm).polygon([(142, 346), (124, 144), (272, 102), (398, 186), (376, 316), (244, 386)], fill=255)
        fill = paint_3tone(fill, wm, (186, 134, 232), (114, 72, 168), shadow_shift=(10, 22), hl_alpha=185)
        bd = ImageDraw.Draw(fill)
        bd.ellipse([282, 176, 336, 230], fill=(246, 224, 255, 220))
        bd.ellipse([236, 268, 276, 308], fill=(246, 224, 255, 200))
    elif idx == 28:  # 树蛙露杯 (curled emerald leaf cup + cyan dewdrop)
        lm = new_mask()
        ImageDraw.Draw(lm).pieslice([98, 152, 414, 418], 10, 170, fill=255)
        fill = paint_3tone(fill, lm, (108, 188, 138), (64, 136, 94), shadow_shift=(10, 20), hl_alpha=130)
        fill = ell_3tone(fill, [186, 126, 326, 274], (124, 226, 244), (62, 168, 202), shadow_shift=(8, 18),
                         hl_box=[210, 148, 258, 194], hl_alpha=235)
    elif idx == 29:  # 绯羽冠冕 (3-plume rose-coral feather crown + gold band)
        for dx, dy, c_hi, c_lo in [(-82, 26, (242, 136, 166), (186, 78, 114)),
                                   (0, -18, (252, 168, 188), (204, 96, 130)),
                                   (82, 26, (242, 136, 166), (186, 78, 114))]:
            fill = ell_3tone(fill, [202 + dx, 112 + dy, 310 + dx, 336 + dy], c_hi, c_lo, shadow_shift=(8, 16), hl_alpha=155)
        bm = new_mask()
        ImageDraw.Draw(bm).rounded_rectangle([122, 294, 390, 386], radius=28, fill=255)
        fill = paint_3tone(fill, bm, (248, 208, 92), (194, 142, 42), shadow_shift=(8, 18), hl_alpha=185)
    elif idx == 30:  # 红陶砂砾 (layered terracotta canyon stone)
        pm = new_mask()
        ImageDraw.Draw(pm).polygon([(112, 312), (146, 174), (274, 122), (394, 198), (376, 354), (218, 396)], fill=255)
        fill = paint_3tone(fill, pm, (218, 124, 78), (156, 76, 44), shadow_shift=(10, 22), hl_alpha=135)
        bd = ImageDraw.Draw(fill)
        capsule(bd, (152, 248), (354, 224), 10, (242, 176, 122, 185))
        capsule(bd, (164, 312), (344, 294), 9, (132, 62, 38, 170))
    elif idx == 31:  # 仙人掌刺 (ribbed cactus pad + golden spines)
        fill = ell_3tone(fill, [144, 112, 368, 404], (142, 188, 98), (88, 136, 58), shadow_shift=(10, 24), hl_alpha=140)
        bd = ImageDraw.Draw(fill)
        for sx, sy, ex, ey in [(164, 188, 114, 152), (156, 278, 102, 272), (348, 188, 398, 152),
                               (356, 278, 410, 272), (256, 126, 256, 76)]:
            capsule(bd, (sx, sy), (ex, ey), 9, (242, 218, 146, 255))
        bd.line([(256, 140), (256, 382)], fill=(78, 122, 52, 165), width=10)
    elif idx == 32:  # 枯木树瘤 (swirled warm desert ironwood burl knot)
        fill = ell_3tone(fill, [110, 146, 402, 382], (176, 128, 82), (118, 78, 46), shadow_shift=(12, 24), hl_alpha=125)
        bd = ImageDraw.Draw(fill)
        bd.arc([164, 192, 348, 336], 15, 315, fill=(92, 58, 34, 200), width=14)
        bd.arc([204, 224, 308, 304], 40, 320, fill=(214, 168, 116, 190), width=10)
    elif idx == 33:  # 曜石碎片 (faceted dark smoky-indigo obsidian shard)
        pm = new_mask()
        ImageDraw.Draw(pm).polygon([(256, 86), (386, 254), (318, 414), (176, 388), (132, 232)], fill=255)
        fill = paint_3tone(fill, pm, (98, 104, 138), (44, 48, 72), shadow_shift=(10, 24),
                           hl_box=[200, 134, 272, 242], hl_alpha=215)
        ImageDraw.Draw(fill).line([(256, 98), (242, 388)], fill=(184, 198, 236, 180), width=10)
    elif idx == 34:  # 金沙蜥鳞 (burnished amber-gold desert scale shield)
        sm = new_mask()
        ImageDraw.Draw(sm).polygon([(256, 96), (392, 186), (356, 356), (256, 416), (156, 356), (120, 186)], fill=255)
        fill = paint_3tone(fill, sm, (238, 166, 70), (176, 104, 34), shadow_shift=(10, 22), hl_alpha=175)
        bd = ImageDraw.Draw(fill)
        for ry in (198, 266, 332):
            bd.arc([158, ry - 48, 354, ry + 34], 20, 160, fill=(138, 76, 24, 195), width=10)
    elif idx == 35:  # 烈阳图腾币 (golden sun medallion with stamped sun-ray disc)
        fill = ell_3tone(fill, [104, 104, 408, 408], (250, 194, 68), (194, 126, 28), shadow_shift=(10, 22), hl_alpha=195)
        bd = ImageDraw.Draw(fill)
        bd.ellipse([142, 142, 370, 370], outline=(162, 98, 22, 210), width=10)
        for k in range(8):
            ang = k * math.pi / 4.0
            capsule(bd, (256 + math.cos(ang) * 56, 256 + math.sin(ang) * 56),
                    (256 + math.cos(ang) * 96, 256 + math.sin(ang) * 96), 9, (255, 236, 152, 235))
        fill = ell_3tone(fill, [202, 202, 310, 310], (255, 226, 118), (218, 150, 42), shadow_shift=(5, 10), hl_alpha=215)
    elif idx == 36:  # 蓝蓟干花 (spiky cobalt-blue thistle flower head + stem)
        capsule(d, (256, 276), (256, 414), 14, (112, 144, 98, 255))
        for deg in (-68, -34, 0, 34, 68):
            rad = math.radians(deg)
            capsule(d, (256, 224), (256 + math.sin(rad) * 142, 224 - math.cos(rad) * 142), 18, (88, 138, 220, 255))
        fill = ell_3tone(fill, [170, 170, 342, 314], (104, 154, 230), (56, 98, 174), shadow_shift=(8, 18), hl_alpha=165)
    elif idx == 37:  # 荆棘丝梭 (slender dry-thorn spindle wrapped in pearlescent white silk)
        capsule(d, (112, 382), (400, 130), 16, (148, 110, 74, 255))
        fill = ell_3tone(fill, [164, 168, 348, 344], (244, 240, 232), (194, 186, 174), shadow_shift=(10, 20), hl_alpha=205)
        bd = ImageDraw.Draw(fill)
        for off in (-26, 0, 26):
            capsule(bd, (192 + off, 212 + off), (318 + off, 296 + off), 7, (176, 166, 154, 175))
    elif idx == 38:  # 风化螺壳 (spiral cream-sandstone snail shell)
        fill = ell_3tone(fill, [106, 126, 406, 396], (232, 214, 186), (176, 152, 122), shadow_shift=(12, 24), hl_alpha=155)
        bd = ImageDraw.Draw(fill)
        bd.arc([148, 162, 364, 362], 0, 310, fill=(134, 108, 82, 215), width=14)
        bd.arc([196, 204, 316, 318], 20, 320, fill=(134, 108, 82, 215), width=12)
    elif idx == 39:  # 青金石粒 (deep ultramarine lapis lazuli nugget + gold pyrite flecks)
        lm = new_mask()
        ImageDraw.Draw(lm).polygon([(118, 286), (168, 136), (314, 114), (402, 224), (356, 378), (198, 398)], fill=255)
        fill = paint_3tone(fill, lm, (72, 126, 224), (34, 68, 156), shadow_shift=(10, 24), hl_alpha=195)
        bd = ImageDraw.Draw(fill)
        for gx, gy, gr in [(208, 212, 13), (298, 188, 10), (264, 298, 12), (326, 274, 9)]:
            bd.ellipse([gx - gr, gy - gr, gx + gr, gy + gr], fill=(246, 206, 92, 235))
    elif idx == 40:  # 琥珀丝坠 (orange-amber teardrop pendant on silk loop)
        bd = ImageDraw.Draw(fill)
        bd.ellipse([214, 88, 298, 172], outline=(238, 232, 222, 245), width=14)
        tm = new_mask()
        td = ImageDraw.Draw(tm)
        td.ellipse([156, 214, 356, 412], fill=255)
        td.polygon([(256, 138), (162, 304), (350, 304)], fill=255)
        fill = paint_3tone(fill, tm, (242, 142, 54), (186, 82, 24), shadow_shift=(10, 22),
                           hl_box=[196, 238, 250, 314], hl_alpha=225)
    elif idx == 41:  # 孔雀蓝晶簇 (radiating teal-cyan crystal cluster prisms)
        for pts, c_hi, c_lo in [
            ([(164, 374), (104, 198), (156, 158), (226, 358)], (78, 206, 198), (36, 136, 138)),
            ([(286, 374), (344, 182), (402, 212), (342, 386)], (66, 192, 196), (32, 124, 134)),
            ([(206, 388), (218, 118), (266, 92), (312, 144), (304, 388)], (104, 228, 218), (44, 152, 154)),
        ]:
            cm = new_mask()
            ImageDraw.Draw(cm).polygon(pts, fill=255)
            fill = paint_3tone(fill, cm, c_hi, c_lo, shadow_shift=(8, 18), hl_alpha=205)
        fill = ell_3tone(fill, [146, 344, 366, 414], (124, 116, 110), (82, 74, 70), shadow_shift=(6, 12), hl_alpha=85)
    elif idx == 42:  # 四叶酢浆 (4 heart-shaped emerald clover leaflets + stem)
        capsule(d, (256, 266), (274, 414), 13, (88, 152, 82, 255))
        for cx, cy in [(184, 184), (328, 184), (184, 304), (328, 304)]:
            fill = ell_3tone(fill, [cx - 72, cy - 68, cx + 72, cy + 68], (116, 198, 112), (68, 144, 72),
                             shadow_shift=(8, 16), hl_alpha=145)
    elif idx == 43:  # 蒲公英伞 (fluffy ivory dandelion seed parachute)
        capsule(d, (256, 218), (256, 398), 11, (166, 144, 112, 255))
        fill = ell_3tone(fill, [224, 344, 288, 414], (176, 134, 86), (124, 86, 52), shadow_shift=(6, 12), hl_alpha=125)
        bd = ImageDraw.Draw(fill)
        for deg in (-70, -45, -20, 0, 20, 45, 70):
            rad = math.radians(deg)
            capsule(bd, (256, 224), (256 + math.sin(rad) * 144, 224 - math.cos(rad) * 132), 11, (246, 242, 232, 255))
        fill = ell_3tone(fill, [136, 98, 376, 226], (252, 248, 240), (218, 210, 196), shadow_shift=(8, 16), hl_alpha=215)
    elif idx == 44:  # 野莓干果 (ruby-red woodland berry cluster + green calyx)
        for cx, cy in [(208, 244), (304, 244), (186, 314), (256, 336), (326, 314), (256, 266)]:
            fill = ell_3tone(fill, [cx - 56, cy - 56, cx + 56, cy + 56], (228, 86, 108), (156, 44, 66),
                             shadow_shift=(6, 14), hl_alpha=185)
        for dx in (-58, 0, 58):
            fill = ell_3tone(fill, [218 + dx, 128, 294 + dx, 210], (118, 182, 98), (72, 128, 62),
                             shadow_shift=(6, 12), hl_alpha=135)
    elif idx == 45:  # 瓢虫红壳 (glossy scarlet ladybug shell with dark spots)
        fill = ell_3tone(fill, [118, 118, 394, 404], (234, 82, 68), (168, 42, 36), shadow_shift=(10, 24), hl_alpha=195)
        fill = ell_3tone(fill, [176, 96, 336, 194], (64, 54, 52), (36, 30, 28), shadow_shift=(6, 12), hl_alpha=145)
        bd = ImageDraw.Draw(fill)
        bd.line([(256, 188), (256, 398)], fill=(48, 38, 36, 235), width=12)
        for sx, sy in [(188, 248), (324, 248), (196, 332), (316, 332)]:
            bd.ellipse([sx - 24, sy - 24, sx + 24, sy + 24], fill=(48, 38, 36, 235))
    elif idx == 46:  # 朝露棱镜 (hexagonal sky-blue dew prism drop)
        pm = new_mask()
        ImageDraw.Draw(pm).polygon([(256, 86), (382, 178), (382, 334), (256, 426), (130, 334), (130, 178)], fill=255)
        fill = paint_3tone(fill, pm, (146, 224, 248), (74, 162, 206), shadow_shift=(10, 22),
                           hl_box=[176, 148, 256, 266], hl_alpha=235)
        bd = ImageDraw.Draw(fill)
        bd.polygon([(256, 134), (336, 256), (256, 378), (176, 256)], outline=(244, 252, 255, 200), width=10)
    else:  # 47 森之精灵铃 (golden fairy bellflower on curved green stem)
        poly_capsule(d, [(172, 404), (166, 236), (224, 128), (306, 152)], 15, (104, 168, 96, 255))
        bm = new_mask()
        ImageDraw.Draw(bm).polygon([(234, 212), (376, 212), (404, 344), (206, 344)], fill=255)
        ImageDraw.Draw(bm).ellipse([226, 158, 384, 294], fill=255)
        fill = paint_3tone(fill, bm, (252, 216, 108), (206, 154, 48), shadow_shift=(10, 20), hl_alpha=215)
        fill = ell_3tone(fill, [274, 326, 336, 388], (255, 242, 168), (222, 174, 66), shadow_shift=(4, 8), hl_alpha=225)
    out = _finalize_v8_icon(add_outline(fill, 20), seed=500 + idx)
    return resize_clean_rgba(out, (target_px, target_px))


# ============================================================================
# 3b. Hand-Crafted Watercolor & Colored-Pencil Botanical Sky Sprites
# ============================================================================
def _fbm_2d(h: int, w: int, octaves: tuple[tuple[int, float], ...], seed: int) -> np.ndarray:
    """Smooth multi-octave 2D value noise for organic watercolor edges & paper tooth."""
    rng = np.random.default_rng(seed)
    acc = np.zeros((h, w), dtype=np.float32)
    w_sum = 0.0
    for grid_n, amp in octaves:
        gh = max(2, int(round(grid_n * h / max(h, w))))
        gw = max(2, int(round(grid_n * w / max(h, w))))
        coarse = rng.random((gh, gw), dtype=np.float32)
        im_n = Image.fromarray((coarse * 255.0).astype(np.uint8), "L").resize(
            (w, h), Image.Resampling.BICUBIC
        )
        acc += (np.array(im_n, dtype=np.float32) / 255.0) * amp
        w_sum += amp
    return acc / max(1e-6, w_sum)


def _pencil_hatch_2d(h: int, w: int, angle_deg: float, seed: int) -> np.ndarray:
    """Fine directional colored-pencil stroke texture matching storybook paper tooth."""
    rng = np.random.default_rng(seed)
    # Build stretched fiber noise then rotate to stroke angle
    pad = int(math.hypot(h, w)) + 4
    strip = rng.normal(0.5, 0.22, size=(max(8, pad // 6), pad)).astype(np.float32)
    strip = np.clip(strip, 0.0, 1.0)
    im = Image.fromarray((strip * 255.0).astype(np.uint8), "L").resize(
        (pad, pad), Image.Resampling.BILINEAR
    )
    rot = im.rotate(angle_deg, resample=Image.Resampling.BICUBIC)
    x0 = (pad - w) // 2
    y0 = (pad - h) // 2
    crop = np.array(rot.crop((x0, y0, x0 + w, y0 + h)), dtype=np.float32) / 255.0
    tooth = _fbm_2d(h, w, ((36, 0.6), (84, 0.4)), seed + 99)
    return np.clip(crop * 0.65 + tooth * 0.35, 0.0, 1.0)


def build_sky_sun(core_hi: tuple[int, int, int], core_rim: tuple[int, int, int],
                  halo_col: tuple[int, int, int], ray_col: tuple[int, int, int],
                  outline_col: tuple[int, int, int], target_px: int = 68,
                  seed: int = 401) -> Image.Image:
    """Painterly watercolor + colored-pencil botanical sun with seamless Gaussian bloom & hand-sketched rays."""
    s = 320
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    cx = cy = s * 0.5
    dx = (xx - cx) / (s * 0.5)
    dy = (yy - cy) / (s * 0.5)
    r = np.hypot(dx, dy)
    ang = np.arctan2(dy, dx)

    fbm = _fbm_2d(s, s, ((5, 0.45), (11, 0.30), (24, 0.17), (52, 0.08)), seed)
    tooth = _pencil_hatch_2d(s, s, -28.0, seed + 17)

    # 1. Seamless Gaussian wet-on-wet watercolor glow (dissolves cleanly to 0 with zero outer ring)
    r_wob = r + (fbm - 0.5) * 0.08
    halo_raw = np.exp(-((r_wob / 0.46) ** 2)) * 0.42 * (0.88 + 0.24 * fbm)
    halo_a = np.clip((halo_raw - 0.03) / 0.97, 0.0, 1.0)

    # 2. Delicate hand-sketched tapering botanical sun rays (alternating long/short with breathing gap)
    ray_a = np.zeros((s, s), dtype=np.float32)
    n_rays = 12
    for k in range(n_rays):
        theta = (2.0 * math.pi * k) / n_rays + 0.14
        ca, sa = math.cos(theta), math.sin(theta)
        along = dx * ca + dy * sa
        perp = np.abs(-dx * sa + dy * ca)
        r_start = 0.455
        r_end = 0.84 if (k % 2 == 0) else 0.72
        t_len = np.clip((along - r_start) / max(1e-4, r_end - r_start), 0.0, 1.0)
        # Elegant hand-drawn brush stroke: swells gently near base, tapers to fine pencil tip
        sin_term = np.maximum(0.0, np.sin(t_len * math.pi))
        half_w = (0.044 if (k % 2 == 0) else 0.034) * (1.0 - 0.88 * t_len) * (sin_term ** 0.35)
        in_span = (along >= r_start) & (along <= r_end)
        stroke = np.where(in_span, np.clip((half_w - perp) / 0.018, 0.0, 1.0), 0.0)
        ray_a = np.maximum(ray_a, stroke * (0.72 + 0.28 * tooth))

    # 3. Hand-drawn colored-pencil sun disc with subtle organic contour wobble
    r_disc = r + (fbm - 0.5) * 0.028
    disc_a = np.clip((0.375 - r_disc) / 0.036, 0.0, 1.0)
    hl_r = np.hypot(dx + 0.10, dy + 0.10)
    t_core = np.clip(hl_r / 0.46, 0.0, 1.0)
    c_hi = np.array(core_hi, dtype=np.float32)
    c_rm = np.array(core_rim, dtype=np.float32)
    c_hl = np.array(halo_col, dtype=np.float32)
    c_ry = np.array(ray_col, dtype=np.float32)
    c_ol = np.array(outline_col, dtype=np.float32)

    disc_rgb = c_hi[None, None, :] * (1.0 - t_core[..., None]) + c_rm[None, None, :] * t_core[..., None]
    disc_rgb *= (0.94 + 0.12 * tooth[..., None])
    rim_band = np.exp(-((r_disc - 0.355) / 0.022) ** 2) * (0.48 + 0.52 * tooth)
    disc_rgb = disc_rgb * (1.0 - rim_band[..., None] * 0.52) + c_ol[None, None, :] * (rim_band[..., None] * 0.52)

    # Composite layers cleanly
    out_rgb = c_hl[None, None, :] * (0.94 + 0.12 * fbm[..., None])
    out_a = halo_a.copy()

    # Over: delicate tapered colored-pencil rays
    ray_rgb = c_ry[None, None, :] * (0.92 + 0.16 * tooth[..., None])
    src_a = ray_a * 0.82
    new_a = src_a + out_a * (1.0 - src_a)
    out_rgb = np.where(
        new_a[..., None] > 1e-4,
        (ray_rgb * src_a[..., None] + out_rgb * out_a[..., None] * (1.0 - src_a[..., None]))
        / np.maximum(new_a[..., None], 1e-4),
        out_rgb,
    )
    out_a = new_a

    # Over: sun disc
    src_a = disc_a * (0.94 + 0.06 * tooth)
    new_a = src_a + out_a * (1.0 - src_a)
    out_rgb = np.where(
        new_a[..., None] > 1e-4,
        (disc_rgb * src_a[..., None] + out_rgb * out_a[..., None] * (1.0 - src_a[..., None]))
        / np.maximum(new_a[..., None], 1e-4),
        out_rgb,
    )
    out_a = np.clip(new_a, 0.0, 1.0)

    rgba = np.dstack([np.clip(out_rgb, 0, 255).astype(np.uint8),
                      np.clip(out_a * 255.0, 0, 255).astype(np.uint8)])
    return Image.fromarray(rgba, "RGBA").resize((target_px, target_px), Image.Resampling.LANCZOS)


def build_sky_moon(target_px: int = 62, seed: int = 411) -> Image.Image:
    """Hand-drawn botanical colored-pencil crescent moon with seamless watercolor glow & tiny stars."""
    s = 320
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    cx = cy = s * 0.5
    dx = (xx - cx) / (s * 0.5)
    dy = (yy - cy) / (s * 0.5)
    r = np.hypot(dx, dy)

    fbm = _fbm_2d(s, s, ((5, 0.45), (12, 0.30), (26, 0.17), (56, 0.08)), seed)
    tooth = _pencil_hatch_2d(s, s, -32.0, seed + 23)

    # 1. Seamless Gaussian silver-blue watercolor glow behind crescent (zero outer ring!)
    r_wob = r + (fbm - 0.5) * 0.08
    halo_raw = np.exp(-((r_wob / 0.44) ** 2)) * 0.36
    halo_a = np.clip((halo_raw - 0.025) / 0.975, 0.0, 1.0)
    halo_rgb = np.array([186.0, 210.0, 244.0], dtype=np.float32)[None, None, :] * (0.95 + 0.10 * fbm[..., None])

    # 2. True crescent moon mask (outer circle minus offset inner circle, with subtle hand-drawn wobble)
    r_out = np.hypot(dx + 0.04, dy - 0.02) + (fbm - 0.5) * 0.020
    r_in = np.hypot(dx - 0.22, dy + 0.11) + (fbm - 0.5) * 0.020
    m_out = np.clip((0.46 - r_out) / 0.030, 0.0, 1.0)
    m_cut = np.clip((r_in - 0.37) / 0.030, 0.0, 1.0)
    crescent_a = m_out * m_cut

    t_sh = np.clip((0.52 - r_in) / 0.24, 0.0, 1.0)
    c_ivory = np.array([255.0, 250.0, 228.0], dtype=np.float32)
    c_gold = np.array([232.0, 204.0, 146.0], dtype=np.float32)
    c_ink = np.array([154.0, 132.0, 98.0], dtype=np.float32)
    moon_rgb = c_ivory[None, None, :] * (1.0 - t_sh[..., None] * 0.70) + c_gold[None, None, :] * (t_sh[..., None] * 0.70)
    crater = np.clip((fbm - 0.56) * 2.4, 0.0, 1.0) * 0.13
    moon_rgb *= (0.94 + 0.12 * tooth[..., None] - crater[..., None])

    edge_out = np.exp(-((r_out - 0.445) / 0.020) ** 2) * m_cut
    edge_in = np.exp(-((r_in - 0.385) / 0.020) ** 2) * m_out
    contour = np.clip(edge_out + edge_in, 0.0, 1.0) * (0.45 + 0.45 * tooth)
    moon_rgb = moon_rgb * (1.0 - contour[..., None] * 0.55) + c_ink[None, None, :] * (contour[..., None] * 0.55)

    out_a = halo_a.copy()
    out_rgb = halo_rgb.copy()
    new_a = crescent_a + out_a * (1.0 - crescent_a)
    out_rgb = np.where(
        new_a[..., None] > 1e-4,
        (moon_rgb * crescent_a[..., None] + out_rgb * out_a[..., None] * (1.0 - crescent_a[..., None]))
        / np.maximum(new_a[..., None], 1e-4),
        out_rgb,
    )
    out_a = new_a

    # 3. Three tiny hand-drawn 4-point star sparkles nestled near crescent
    star_col = np.array([255.0, 249.0, 218.0], dtype=np.float32)
    for sx, sy, sr, sa in [(0.34, -0.34, 0.14, 0.95), (0.50, -0.02, 0.10, 0.82), (-0.42, 0.36, 0.09, 0.78)]:
        sdx = np.abs(dx - sx)
        sdy = np.abs(dy - sy)
        star_d = (sdx ** 0.58 + sdy ** 0.58) / (sr ** 0.58)
        st_a = np.clip((1.0 - star_d) * 2.2, 0.0, 1.0) * sa
        na = st_a + out_a * (1.0 - st_a)
        out_rgb = np.where(
            na[..., None] > 1e-4,
            (star_col[None, None, :] * st_a[..., None] + out_rgb * out_a[..., None] * (1.0 - st_a[..., None]))
            / np.maximum(na[..., None], 1e-4),
            out_rgb,
        )
        out_a = na

    rgba = np.dstack([np.clip(out_rgb, 0, 255).astype(np.uint8),
                      np.clip(out_a * 255.0, 0, 255).astype(np.uint8)])
    return Image.fromarray(rgba, "RGBA").resize((target_px, target_px), Image.Resampling.LANCZOS)


def build_sky_cloud(target_w: int, target_h: int,
                    top_col: tuple[int, int, int],
                    mid_col: tuple[int, int, int],
                    belly_col: tuple[int, int, int],
                    ink_col: tuple[int, int, int],
                    puffs: list[tuple[float, float, float, float]],
                    seed: int = 421, max_opa: float = 0.90) -> Image.Image:
    """Seamless fluffy watercolor & colored-pencil cumulus cloud (unified smooth-max field, zero internal seams)."""
    del ink_col  # Avoid hard outlines or internal dividing lines inside soft clouds
    h, w = 240, 440
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = (xx / w) * 2.0 - 1.0  # -1..1
    v = (yy / h) * 2.0 - 1.0  # -1..1

    fbm = _fbm_2d(h, w, ((5, 0.42), (12, 0.30), (26, 0.18), (58, 0.10)), seed)
    tooth = _pencil_hatch_2d(h, w, -24.0, seed + 31)

    c_top = np.array(top_col, dtype=np.float32)
    c_mid = np.array(mid_col, dtype=np.float32)
    c_bel = np.array(belly_col, dtype=np.float32)

    # 1. Unified smooth-union field across all puffs (log-sum-exp smooth max)
    #    Eliminates every internal circle seam while keeping billowing cumulus domes!
    k_union = 5.2
    field_terms = []
    dome_light = np.zeros((h, w), dtype=np.float32)
    for px, py, rx, ry in puffs:
        d = np.sqrt(((u - px) / rx) ** 2 + ((v - py) / ry) ** 2)
        field_terms.append(1.0 - d)
        # Soft upper-left sunlit puff volume (pure smooth Gaussian, no borders!)
        dl = np.sqrt(((u - (px - rx * 0.18)) / (rx * 0.85)) ** 2 +
                     ((v - (py - ry * 0.24)) / (ry * 0.85)) ** 2)
        dome_light = np.maximum(dome_light, np.exp(-(dl ** 2) * 2.1))

    stacked = np.stack(field_terms, axis=0)
    f_max = np.max(stacked, axis=0)
    smooth_union = f_max + np.log(np.sum(np.exp(k_union * (stacked - f_max[None, :, :])), axis=0)) / k_union

    # 2. Smoothly blend with a softly curved, organic flat cloud underside (smooth-min)
    base_line = 0.46 + 0.05 * (u ** 2) + (fbm - 0.5) * 0.08
    base_sdf = (base_line - v) * 1.45
    k_clip = 7.5
    m_min = np.minimum(smooth_union, base_sdf)
    cloud_sdf = m_min - np.log(np.exp(-k_clip * (smooth_union - m_min)) +
                               np.exp(-k_clip * (base_sdf - m_min))) / k_clip

    # Organic wispy perturbation so edges feel like soft cotton watercolor rather than geometric blobs
    cloud_sdf = cloud_sdf + (fbm - 0.5) * 0.16

    # 3. Wide, silky feathered alpha falloff (cubic smoothstep)
    t_a = np.clip((cloud_sdf + 0.08) / 0.34, 0.0, 1.0)
    out_a = (t_a * t_a * (3.0 - 2.0 * t_a)) * max_opa
    # Gentle dry-brush watercolor tooth near the misty outer rim
    rim_wisp = np.clip(1.0 - np.abs(t_a - 0.35) / 0.35, 0.0, 1.0)
    out_a *= (1.0 - rim_wisp * (0.18 - 0.22 * tooth))
    out_a = np.clip(out_a, 0.0, 1.0)

    # 4. Continuous 3D cloud shading across the unified volume (sunlit top -> mid -> gentle shaded belly)
    global_y = np.clip((v + 0.56) / 1.06, 0.0, 1.0)
    # Interior thickness boosts bright creamy core; lower & outer underside softens into belly shade
    sh = np.clip(global_y * 0.72 + (1.0 - dome_light) * 0.26 + (fbm - 0.5) * 0.16 - 0.06, 0.0, 1.0)

    t1 = np.clip(sh * 1.65, 0.0, 1.0)[..., None]
    t2 = np.clip((sh - 0.42) / 0.58, 0.0, 1.0)[..., None]
    out_rgb = c_top[None, None, :] * (1.0 - t1) + c_mid[None, None, :] * t1
    out_rgb = out_rgb * (1.0 - t2) + c_bel[None, None, :] * t2

    # Delicate colored-pencil paper grain (very subtle, preserves creamy softness)
    grain = 0.04 + 0.09 * t2[..., 0]
    out_rgb *= (1.0 - grain[..., None] * (0.52 - tooth[..., None]))

    rgba = np.dstack([np.clip(out_rgb, 0, 255).astype(np.uint8),
                      np.clip(out_a * 255.0, 0, 255).astype(np.uint8)])
    return resize_clean_rgba(Image.fromarray(rgba, "RGBA"), (target_w, target_h))


# ============================================================================
# 4. LVGL 9 C Asset Emitters (RGB565 & RGB565A8)
# ============================================================================
def rgb888_to_rgb565_le_bytes(im_rgb: Image.Image) -> bytes:
    arr = np.array(im_rgb.convert("RGB"), dtype=np.uint16)
    v = ((arr[..., 0] & 0xF8) << 8) | ((arr[..., 1] & 0xFC) << 3) | (arr[..., 2] >> 3)
    return v.astype("<u2").tobytes()


def rgba_to_rgb565a8_bytes(im_rgba: Image.Image) -> bytes:
    arr = np.array(im_rgba.convert("RGBA"), dtype=np.uint16)
    v = ((arr[..., 0] & 0xF8) << 8) | ((arr[..., 1] & 0xFC) << 3) | (arr[..., 2] >> 3)
    rgb_bytes = v.astype("<u2").tobytes()
    a_bytes = arr[..., 3].astype(np.uint8).tobytes()
    return rgb_bytes + a_bytes


def format_c_array(name: str, data: bytes, w: int, h: int, is_alpha: bool) -> str:
    cf = "LV_COLOR_FORMAT_RGB565A8" if is_alpha else "LV_COLOR_FORMAT_RGB565"
    stride = w * 2
    lines = [f"static const uint8_t {name}_map[] = {{"]
    for i in range(0, len(data), 24):
        chunk = data[i:i + 24]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    lines.append("};")
    lines.append(f"const lv_image_dsc_t {name} = {{")
    lines.append("    .header = {")
    lines.append("        .magic = LV_IMAGE_HEADER_MAGIC,")
    lines.append(f"        .cf = {cf},")
    lines.append("        .flags = 0,")
    lines.append(f"        .w = {w},")
    lines.append(f"        .h = {h},")
    lines.append(f"        .stride = {stride},")
    lines.append("    },")
    lines.append(f"    .data_size = sizeof({name}_map),")
    lines.append(f"    .data = {name}_map,")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def write_c_file(path: Path, entries: list[tuple[str, Image.Image, bool]]) -> int:
    parts = ['#include "tarantula_assets.h"', "#include <stdint.h>", ""]
    total = 0
    for name, im, is_alpha in entries:
        raw = rgba_to_rgb565a8_bytes(im) if is_alpha else rgb888_to_rgb565_le_bytes(im)
        total += len(raw)
        parts.append(format_c_array(name, raw, im.width, im.height, is_alpha))
    path.write_text("\n".join(parts), encoding="utf-8")
    return total


def main() -> None:
    # 1. Backgrounds (RGB565)
    bgs: list[tuple[str, Image.Image, bool]] = [
        ("asset_bg_starter",    normalize_paper_bg(Image.open(SRC_DIR / "bg_starter.png"), 240, 320), False),
        ("asset_bg_canopy",     normalize_paper_bg(Image.open(SRC_DIR / "bg_canopy.png"), 288, 320), False),
        ("asset_bg_burrow",     normalize_paper_bg(Image.open(SRC_DIR / "bg_burrow.png"), 288, 320), False),
        ("asset_bg_silkvalley", normalize_paper_bg(Image.open(SRC_DIR / "bg_silkvalley.png"), 288, 320), False),
        ("asset_bg_fern",       normalize_paper_bg(Image.open(SRC_DIR / "bg_fern.png"), 288, 320), False),
    ]

    # 2. Extract isolated spider masters for 48x48 codex portraits (3D sprite banks live in tarantula_assets_sp3d.c)
    iso_sling   = extract_on_white(Image.open(SRC_DIR / "spider_sling.png"),   pad_frac=0.14)
    iso_pinktoe = extract_on_white(Image.open(SRC_DIR / "spider_pinktoe.png"), pad_frac=0.14)
    iso_redknee = extract_on_white(Image.open(SRC_DIR / "spider_redknee.png"), pad_frac=0.14)
    iso_gbb     = extract_on_white(Image.open(SRC_DIR / "spider_gbb.png"),     pad_frac=0.14)
    iso_jumping = extract_on_white(Image.open(SRC_DIR / "spider_jumping.png"), pad_frac=0.14)

    sprites: list[tuple[str, Image.Image, bool]] = []

    # Props, Action Emotes & Spider Switch / Codex portraits
    exuvia_im = resize_clean_rgba(Image.open(SRC_DIR / "prop_exuvia.png").convert("RGBA"), (116, 100))
    egg_im    = resize_clean_rgba(Image.open(SRC_DIR / "prop_egg_sac.png").convert("RGBA"), (66, 66))
    ball_im   = resize_clean_rgba(Image.open(SRC_DIR / "prop_prey_ball.png").convert("RGBA"), (26, 26))
    silk_im   = build_plush_silk_mat(172, 116)
    leaf_im   = build_leaf_note(68, 50)

    sprites.extend([
        ("asset_sp_exuvia",        exuvia_im, True),
        ("asset_sp_silk_mat",      silk_im,   True),
        ("asset_sp_egg_sac",       egg_im,    True),
        ("asset_sp_prey_ball",     ball_im,   True),
        ("asset_sp_leaf_note",     leaf_im,   True),
        ("asset_sp_emote_heart",   build_emote_heart(28), True),
        ("asset_sp_emote_shy",     build_emote_shy(28),   True),
        ("asset_sp_emote_dew",     build_emote_dew(28),   True),
        ("asset_codex_egg",        resize_clean_rgba(egg_im,      (42, 42)), True),
        ("asset_codex_sling",      resize_clean_rgba(iso_sling,   (48, 48)), True),
        ("asset_codex_pinktoe",    resize_clean_rgba(iso_pinktoe, (48, 48)), True),
        ("asset_codex_redknee",    resize_clean_rgba(iso_redknee, (48, 48)), True),
        ("asset_codex_gbb",        resize_clean_rgba(iso_gbb,     (48, 48)), True),
        ("asset_codex_jumping",    resize_clean_rgba(iso_jumping, (48, 48)), True),
        # Hand-painted watercolor + colored-pencil botanical sky sprites
        ("asset_sky_sun_dawn",     build_sky_sun((255, 246, 232), (246, 182, 152), (248, 198, 174),
                                                 (238, 166, 134), (198, 126, 102), 68, seed=401), True),
        ("asset_sky_sun_day",      build_sky_sun((255, 253, 240), (250, 214, 126), (255, 238, 178),
                                                 (236, 190, 96),  (196, 150, 74),  68, seed=402), True),
        ("asset_sky_sun_dusk",     build_sky_sun((255, 242, 206), (238, 146, 82),  (246, 176, 112),
                                                 (226, 132, 68),  (176, 98, 56),   68, seed=403), True),
        ("asset_sky_moon",         build_sky_moon(64, seed=411), True),
        ("asset_sky_cloud_light",  build_sky_cloud(
            88, 48, (255, 253, 248), (242, 236, 228), (206, 198, 188), (156, 144, 134),
            [(-0.58, 0.24, 0.28, 0.44), (0.56, 0.26, 0.28, 0.42),
             (-0.26, -0.02, 0.34, 0.62), (0.28, 0.04, 0.34, 0.58),
             (0.02, -0.22, 0.38, 0.72), (0.00, 0.28, 0.56, 0.42)],
            seed=421, max_opa=0.94), True),
        ("asset_sky_cloud_soft",   build_sky_cloud(
            74, 40, (255, 252, 246), (240, 234, 224), (204, 196, 186), (156, 144, 134),
            [(-0.52, 0.26, 0.28, 0.42), (0.52, 0.28, 0.26, 0.40),
             (-0.18, -0.14, 0.36, 0.68), (0.24, 0.04, 0.34, 0.56),
             (0.02, 0.28, 0.50, 0.40)],
            seed=422, max_opa=0.90), True),
        ("asset_sky_cloud_storm",  build_sky_cloud(
            90, 50, (206, 216, 230), (152, 168, 188), (98, 114, 138), (66, 80, 102),
            [(-0.60, 0.22, 0.28, 0.46), (0.58, 0.24, 0.28, 0.44),
             (-0.28, -0.06, 0.36, 0.64), (0.30, -0.02, 0.36, 0.60),
             (0.02, -0.24, 0.40, 0.74), (0.00, 0.28, 0.60, 0.44)],
            seed=423, max_opa=0.94), True),
    ])

    # 3. Icons (4 feeders + 6 medallions + 24 collectibles)
    icons: list[tuple[str, Image.Image, bool]] = [
        ("asset_ic_fly",      resize_clean_rgba(build_fruit_fly(),         (24, 24)), True),
        ("asset_ic_dubia",    resize_clean_rgba(build_dubia(),             (24, 24)), True),
        ("asset_ic_mealworm", resize_clean_rgba(build_mealworm(),          (24, 24)), True),
        ("asset_ic_cricket",  resize_clean_rgba(build_cricket(),           (24, 24)), True),
        ("asset_ic_feed",     resize_clean_rgba(build_medallion_feed(),    (26, 26)), True),
        ("asset_ic_mist",     resize_clean_rgba(build_medallion_mist(),    (26, 26)), True),
        ("asset_ic_travel",   resize_clean_rgba(build_medallion_travel(),  (26, 26)), True),
        ("asset_ic_habitat",  resize_clean_rgba(build_medallion_habitat(), (26, 26)), True),
        ("asset_ic_relics",   resize_clean_rgba(build_medallion_relics(),  (26, 26)), True),
        ("asset_ic_journal",  resize_clean_rgba(build_medallion_journal(), (26, 26)), True),
    ]
    for tid in range(12):
        icons.append((f"asset_ic_tr_{tid:02d}", build_common_treasure_icon(tid, 34), True))
    sheet2_icons = slice_treasures_sheet_2(Image.open(SRC_DIR / "treasures_sheet_2.png"), 34)
    for k, im_ic in enumerate(sheet2_icons):
        icons.append((f"asset_ic_tr_{12 + k:02d}", im_ic, True))
    for tid in range(24, 48):
        icons.append((f"asset_ic_tr_{tid:02d}", build_expansion_treasure_icon(tid, 34), True))

    # Header
    h_lines = [
        "#pragma once",
        '#include "lvgl.h"',
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        f"#define TARANTULA_SPIDER_FRAMES {SPIDER_POSE_COUNT}",
        f"#define TARANTULA_MOLT_FRAMES   {MOLT_POSE_COUNT}",
        "",
    ]
    for group in (bgs, sprites, icons):
        for name, _, _ in group:
            h_lines.append(f"extern const lv_image_dsc_t {name};")
    h_lines += ["", "#ifdef __cplusplus", "}", "#endif", ""]
    OUT_H.write_text("\n".join(h_lines), encoding="utf-8")

    b_bg = write_c_file(OUT_BG_C, bgs)
    b_sp = write_c_file(OUT_SP_C, sprites)
    b_ic = write_c_file(OUT_IC_C, icons)
    print(f"Generated V8 assets: bg={b_bg/1024:.1f}KB, sprites={b_sp/1024:.1f}KB, "
          f"icons={b_ic/1024:.1f}KB, total={(b_bg+b_sp+b_ic)/1024:.1f}KB")


if __name__ == "__main__":
    main()
