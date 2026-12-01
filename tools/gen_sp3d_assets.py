#!/usr/bin/env python3
"""Bake 8x28 tight-cropped true-3D colored-pencil spider sprites into Flash .rodata (RGB565A8)."""

from __future__ import annotations

import argparse
import math
import time
from dataclasses import dataclass
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import binary_erosion, gaussian_filter

ROOT = Path(__file__).resolve().parent.parent
OUT_H = ROOT / "main" / "tarantula_assets_sp3d.h"
OUT_C = ROOT / "main" / "tarantula_assets_sp3d.c"

SP3D_BANK_COUNT = 8
SP3D_FRAME_COUNT = 28


# ============================================================================
# 1. 3D Math, Rotation & 2-Bone Analytic IK
# ============================================================================
def normalize(v: np.ndarray) -> np.ndarray:
    n = float(np.linalg.norm(v))
    return v / n if n > 1e-8 else np.array([1.0, 0.0, 0.0], dtype=np.float32)


def rot_x(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], dtype=np.float32)


def rot_y(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], dtype=np.float32)


def rot_z(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], dtype=np.float32)


def basis_from_x(x_dir: np.ndarray, up_hint: np.ndarray | None = None) -> np.ndarray:
    ex = normalize(x_dir.astype(np.float32))
    hint = np.array([0.0, 0.0, 1.0], dtype=np.float32) if up_hint is None else normalize(up_hint)
    if abs(float(np.dot(ex, hint))) > 0.96:
        hint = np.array([0.0, 1.0, 0.0], dtype=np.float32)
    ey = normalize(np.cross(hint, ex))
    ez = normalize(np.cross(ex, ey))
    return np.stack([ex, ey, ez], axis=1)


def solve_2bone_ik(
    hip: np.ndarray,
    foot: np.ndarray,
    l1: float,
    l2: float,
    pole_dir: np.ndarray,
) -> np.ndarray:
    diff = foot - hip
    d = float(np.linalg.norm(diff))
    d_min = abs(l1 - l2) + 0.02
    d_max = (l1 + l2) - 0.01
    if d < 1e-5:
        d_clamped = d_min
        dir_hf = np.array([1.0, 0.0, 0.0], dtype=np.float32)
    else:
        dir_hf = diff / d
        d_clamped = max(d_min, min(d_max, d))

    pole_perp = pole_dir - float(np.dot(pole_dir, dir_hf)) * dir_hf
    if float(np.linalg.norm(pole_perp)) < 1e-5:
        pole_perp = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        pole_perp = pole_perp - float(np.dot(pole_perp, dir_hf)) * dir_hf
    pole_u = normalize(pole_perp)

    cos_a = (l1 * l1 + d_clamped * d_clamped - l2 * l2) / (2.0 * l1 * d_clamped)
    cos_a = max(-1.0, min(1.0, cos_a))
    sin_a = math.sqrt(max(0.0, 1.0 - cos_a * cos_a))
    return hip + dir_hf * (l1 * cos_a) + pole_u * (l1 * sin_a)


def hex_rgb(h: int) -> tuple[float, float, float]:
    return (((h >> 16) & 0xFF) / 255.0, ((h >> 8) & 0xFF) / 255.0, (h & 0xFF) / 255.0)


# ============================================================================
# 2. Primitives & Matte Colored-Pencil Species Specs (8 Morphologies)
# ============================================================================
@dataclass
class Prim:
    kind: str
    part: str
    bone_id: int
    origin: np.ndarray
    R: np.ndarray
    dims: tuple[float, float, float]
    color: tuple[float, float, float]
    color2: tuple[float, float, float] | None = None
    color3: tuple[float, float, float] | None = None
    fur_len: float = 0.032
    fur_count: int = 90
    fur_tint: tuple[float, float, float] | None = None
    fur_comb: tuple[float, float, float] = (-0.75, 0.0, 0.14)
    fur_spiky: float = 0.12
    bulge: float = 0.0
    joint_pinch: float = 0.0
    stripe_mode: int = 0
    dorsal_guard: bool = False


SPECIES_V4: dict[str, dict] = {
    "sling": {
        "scale": 0.70,
        "head_scale": 1.16,
        "abd_scale": (1.02, 1.04, 1.02),
        "abd_pitch_ofs": 0.10,
        "leg_reach": 0.88,
        "leg_thick": 1.14,
        "patella_thick": 1.02,
        "eye_scale": 1.22,
        "chel_scale": 1.08,
        "spin_len": 0.90,
        "has_blush": False,
        "carapace": hex_rgb(0xB8A38E),
        "carapace_rim": hex_rgb(0xE2D2BE),
        "carapace_mode": 2,
        "abdomen": hex_rgb(0xA08B77),
        "abdomen_2": hex_rgb(0xC8B49E),
        "abdomen_3": hex_rgb(0x826E5C),
        "abd_mode": 0,
        "femur": hex_rgb(0x9C8876),
        "patella": hex_rgb(0xDCCAB4),
        "tibia": hex_rgb(0xC4B09B),
        "metatarsus": hex_rgb(0xB6A18C),
        "tarsus": hex_rgb(0x907C6A),
        "band_col": hex_rgb(0xEAE0D0),
        "palp": hex_rgb(0xC6B29C),
        "chelicera": hex_rgb(0xAE9884),
        "fur_hi": hex_rgb(0xEFE4D4),
        "rim_tint": hex_rgb(0xF4EAE0),
        "blush": hex_rgb(0xEE988C),
        "femur_mode": 12,
        "patella_mode": 12,
        "tibia_mode": 12,
        "meta_mode": 12,
        "tarsus_mode": 0,
    },
    "juv_pinktoe": {
        "scale": 0.84,
        "head_scale": 1.08,
        "abd_scale": (1.04, 1.04, 1.02),
        "abd_pitch_ofs": 0.12,
        "leg_reach": 0.96,
        "leg_thick": 1.06,
        "patella_thick": 1.00,
        "eye_scale": 1.12,
        "chel_scale": 1.04,
        "spin_len": 1.00,
        "has_blush": True,
        "carapace": hex_rgb(0x70A2C4),
        "carapace_rim": hex_rgb(0xA6D0E2),
        "carapace_mode": 2,
        "abdomen": hex_rgb(0x6482BA),
        "abdomen_2": hex_rgb(0xAA9CD8),
        "abdomen_3": hex_rgb(0x84B2D6),
        "abd_mode": 5,
        "femur": hex_rgb(0x6286BE),
        "patella": hex_rgb(0x7096C8),
        "tibia": hex_rgb(0x688CC2),
        "metatarsus": hex_rgb(0x7092C4),
        "tarsus": hex_rgb(0xF0A4BC),
        "band_col": hex_rgb(0x9EC4D8),
        "palp": hex_rgb(0x7298C6),
        "chelicera": hex_rgb(0x729EC2),
        "fur_hi": hex_rgb(0xDAE8FA),
        "rim_tint": hex_rgb(0xE8F0FC),
        "blush": hex_rgb(0xF492A0),
        "femur_mode": 7,
        "patella_mode": 7,
        "tibia_mode": 7,
        "meta_mode": 7,
        "tarsus_mode": 11,
    },
    "juv_redknee": {
        "scale": 0.84,
        "head_scale": 1.08,
        "abd_scale": (1.08, 1.10, 1.06),
        "abd_pitch_ofs": 0.08,
        "leg_reach": 0.94,
        "leg_thick": 1.14,
        "patella_thick": 1.06,
        "eye_scale": 1.10,
        "chel_scale": 1.10,
        "spin_len": 0.92,
        "has_blush": False,
        "carapace": hex_rgb(0x664B3C),
        "carapace_rim": hex_rgb(0xDFBC90),
        "carapace_mode": 2,
        "abdomen": hex_rgb(0xA6754B),
        "abdomen_2": hex_rgb(0x36241C),
        "abdomen_3": hex_rgb(0xDBA66E),
        "abd_mode": 6,
        "femur": hex_rgb(0x5C4335),
        "patella": hex_rgb(0xE68444),
        "tibia": hex_rgb(0x604638),
        "metatarsus": hex_rgb(0x644A3B),
        "tarsus": hex_rgb(0x543D30),
        "band_col": hex_rgb(0xEED4AE),
        "palp": hex_rgb(0x664B3C),
        "chelicera": hex_rgb(0x624738),
        "fur_hi": hex_rgb(0xECCBA2),
        "rim_tint": hex_rgb(0xF0D8BC),
        "blush": hex_rgb(0xEC927E),
        "femur_mode": 0,
        "patella_mode": 3,
        "tibia_mode": 8,
        "meta_mode": 8,
        "tarsus_mode": 0,
    },
    "juv_gbb": {
        "scale": 0.84,
        "head_scale": 1.04,
        "abd_scale": (1.04, 1.02, 1.02),
        "abd_pitch_ofs": 0.16,
        "leg_reach": 0.96,
        "leg_thick": 1.04,
        "patella_thick": 1.00,
        "eye_scale": 1.10,
        "chel_scale": 1.02,
        "spin_len": 1.50,
        "has_blush": False,
        "carapace": hex_rgb(0x56867A),
        "carapace_rim": hex_rgb(0xD69E52),
        "carapace_mode": 13,
        "abdomen": hex_rgb(0xE49030),
        "abdomen_2": hex_rgb(0x46281A),
        "abdomen_3": hex_rgb(0xF6B85C),
        "abd_mode": 1,
        "femur": hex_rgb(0x3B5F9E),
        "patella": hex_rgb(0x4A70B2),
        "tibia": hex_rgb(0x385C9A),
        "metatarsus": hex_rgb(0x33548E),
        "tarsus": hex_rgb(0x2C4A80),
        "band_col": hex_rgb(0x6C96D6),
        "palp": hex_rgb(0x4268A6),
        "chelicera": hex_rgb(0x4E8078),
        "fur_hi": hex_rgb(0xB4D0F0),
        "rim_tint": hex_rgb(0xD2E4F6),
        "blush": hex_rgb(0xEE967E),
        "femur_mode": 10,
        "patella_mode": 10,
        "tibia_mode": 10,
        "meta_mode": 10,
        "tarsus_mode": 10,
    },
    "adult_pinktoe": {
        "scale": 1.00,
        "head_scale": 1.04,
        "abd_scale": (1.08, 1.08, 1.06),
        "abd_pitch_ofs": 0.14,
        "leg_reach": 1.02,
        "leg_thick": 1.06,
        "patella_thick": 1.02,
        "eye_scale": 1.08,
        "chel_scale": 1.12,
        "spin_len": 1.00,
        "has_blush": True,
        "carapace": hex_rgb(0x88C2BC),
        "carapace_rim": hex_rgb(0xB4DCD6),
        "carapace_mode": 2,
        "abdomen": hex_rgb(0x908AC0),
        "abdomen_2": hex_rgb(0xDFA2C0),
        "abdomen_3": hex_rgb(0x7096BA),
        "abd_mode": 5,
        "femur": hex_rgb(0x80B6B2),
        "patella": hex_rgb(0x8CA6C6),
        "tibia": hex_rgb(0x9296C6),
        "metatarsus": hex_rgb(0x9692C2),
        "tarsus": hex_rgb(0xF2A0B8),
        "band_col": hex_rgb(0x88C2BC),
        "palp": hex_rgb(0x86B8BC),
        "chelicera": hex_rgb(0x88BEB8),
        "fur_hi": hex_rgb(0xF2D8E6),
        "rim_tint": hex_rgb(0xF8E4EE),
        "blush": hex_rgb(0xF48A92),
        "femur_mode": 7,
        "patella_mode": 7,
        "tibia_mode": 7,
        "meta_mode": 7,
        "tarsus_mode": 11,
    },
    "adult_redknee": {
        "scale": 1.00,
        "head_scale": 1.12,
        "abd_scale": (1.14, 1.14, 1.10),
        "abd_pitch_ofs": 0.08,
        "leg_reach": 0.96,
        "leg_thick": 1.18,
        "patella_thick": 1.06,
        "eye_scale": 1.06,
        "chel_scale": 1.16,
        "spin_len": 0.95,
        "has_blush": False,
        "carapace": hex_rgb(0x2F211A),
        "carapace_rim": hex_rgb(0xE2A65C),
        "carapace_mode": 2,
        "abdomen": hex_rgb(0x36241B),
        "abdomen_2": hex_rgb(0x644332),
        "abdomen_3": hex_rgb(0x241712),
        "abd_mode": 9,
        "femur": hex_rgb(0x2E2019),
        "patella": hex_rgb(0xE86226),
        "tibia": hex_rgb(0x32231B),
        "metatarsus": hex_rgb(0x34251D),
        "tarsus": hex_rgb(0x3C2B22),
        "band_col": hex_rgb(0xE8C490),
        "palp": hex_rgb(0x34251D),
        "chelicera": hex_rgb(0x3E2C23),
        "fur_hi": hex_rgb(0xCCA074),
        "rim_tint": hex_rgb(0xE8C89E),
        "blush": hex_rgb(0xEC907C),
        "femur_mode": 0,
        "patella_mode": 3,
        "tibia_mode": 8,
        "meta_mode": 8,
        "tarsus_mode": 0,
    },
    "adult_gbb": {
        "scale": 1.00,
        "head_scale": 1.04,
        "abd_scale": (1.10, 1.06, 1.06),
        "abd_pitch_ofs": 0.16,
        "leg_reach": 1.02,
        "leg_thick": 1.06,
        "patella_thick": 1.02,
        "eye_scale": 1.06,
        "chel_scale": 1.06,
        "spin_len": 1.75,
        "has_blush": False,
        "carapace": hex_rgb(0x2A8882),
        "carapace_rim": hex_rgb(0xD88038),
        "carapace_mode": 13,
        "abdomen": hex_rgb(0xE8741E),
        "abdomen_2": hex_rgb(0x7A3D18),
        "abdomen_3": hex_rgb(0xFAA848),
        "abd_mode": 1,
        "femur": hex_rgb(0x2456A6),
        "patella": hex_rgb(0x2C62B4),
        "tibia": hex_rgb(0x2252A0),
        "metatarsus": hex_rgb(0x1F4C96),
        "tarsus": hex_rgb(0x1C448A),
        "band_col": hex_rgb(0x5A8ED8),
        "palp": hex_rgb(0x285CAE),
        "chelicera": hex_rgb(0x3A8E88),
        "fur_hi": hex_rgb(0x84B4EC),
        "rim_tint": hex_rgb(0xC2DCF8),
        "blush": hex_rgb(0xEE947C),
        "femur_mode": 10,
        "patella_mode": 10,
        "tibia_mode": 10,
        "meta_mode": 10,
        "tarsus_mode": 10,
    },
}


# ============================================================================
# 3. 3D Articulated Rig Builders (Tarantulas + Black Velvet Jumping Spider)
# ============================================================================
def build_tarantula_rig_v4(
    species: str = "adult_redknee",
    yaw: float = 0.0,
    pitch: float = 0.0,
    roll: float = 0.0,
    body_pos: tuple[float, float, float] = (0.0, 0.0, 0.25),
    abdomen_yaw: float = 0.0,
    abdomen_pitch: float = 0.0,
    breath: float = 0.0,
    walk_phase: float = 0.0,
    walk_amp: float = 0.0,
    groom_l: float = 0.0,
    groom_r: float = 0.0,
    butt_rub_l: float = 0.0,
    butt_rub_r: float = 0.0,
    butt_phase: float = 0.0,
    shy: float = 0.0,
    molt_flex: float = 0.0,
    threat_rear: float = 0.0,
    hold_bolus: float = 0.0,
    facing_base: float = -2.36,
) -> tuple[list[Prim], list[np.ndarray], np.ndarray]:
    sp = SPECIES_V4[species]
    sc = sp["scale"]
    hsc = sp["head_scale"]
    ax, ay, az = sp["abd_scale"]
    l_reach = sp["leg_reach"]
    l_thick = sp["leg_thick"]
    prims: list[Prim] = []
    bid = 1

    R_body = rot_z(facing_base + yaw) @ rot_y(-(pitch + 0.34 * threat_rear)) @ rot_x(roll)
    body_o = np.array(body_pos, dtype=np.float32) * max(0.84, sc)
    if threat_rear > 0.01:
        body_o[2] += 0.10 * threat_rear * sc
    if abs(roll) > 0.1:
        roll_f = min(1.0, abs(roll) / math.pi)
        body_o[2] = body_o[2] * (1.0 - 0.12 * roll_f) + 0.06 * sc * roll_f

    def to_world(p_local: tuple[float, float, float]) -> np.ndarray:
        return body_o + R_body @ (np.array(p_local, dtype=np.float32) * sc)

    R_abd = R_body @ rot_z(abdomen_yaw) @ rot_y(-(abdomen_pitch + sp["abd_pitch_ofs"]))
    abd_z_lift = 0.18 + 0.022 * breath + 0.08 * max(0.0, sp["abd_pitch_ofs"] - 0.10)
    abd_origin = to_world((-0.49 * (0.96 + 0.04 * ax), 0.0, abd_z_lift))
    abd_rx = (0.48 * ax + 0.020 * breath) * sc
    abd_ry = (0.43 * ay + 0.018 * breath) * sc
    abd_rz = (0.39 * az + 0.018 * breath) * sc
    prims.append(Prim(
        kind="ellipsoid", part="abdomen", bone_id=bid,
        origin=abd_origin, R=R_abd, dims=(abd_rx, abd_ry, abd_rz),
        color=sp["abdomen"], color2=sp["abdomen_2"], color3=sp["abdomen_3"],
        fur_len=0.048 * sc, fur_count=680,
        fur_tint=sp["fur_hi"], fur_comb=(-0.82, 0.0, 0.16), fur_spiky=0.14,
        stripe_mode=sp["abd_mode"], dorsal_guard=True,
    ))
    bid += 1

    s_len = sp["spin_len"]
    flick = 0.24 * math.sin(butt_phase * 2.5) * max(butt_rub_l, butt_rub_r)
    for side in (-1.0, 1.0):
        sp_p0 = abd_origin + R_abd @ (np.array([-0.42 * ax, side * 0.10 * ay, -0.02 * az], dtype=np.float32) * sc)
        dir1 = R_abd @ np.array([-0.84, side * (0.28 + flick), 0.48 + 0.18 * max(butt_rub_l, butt_rub_r)], dtype=np.float32)
        L1 = 0.11 * s_len * sc
        p_mid = sp_p0 + normalize(dir1) * L1
        prims.append(Prim(
            kind="capsule", part="spinneret", bone_id=bid,
            origin=sp_p0, R=basis_from_x(dir1, R_abd[:, 2]),
            dims=(L1, 0.042 * sc, 0.030 * sc),
            color=sp["abdomen"], color2=sp["abdomen_2"],
            fur_len=0.020 * sc, fur_count=24, fur_tint=sp["fur_hi"],
            bulge=0.06, joint_pinch=0.08,
        ))
        bid += 1
        if s_len > 1.2:
            dir2 = R_abd @ np.array([-0.55, side * (0.34 + flick), 0.85], dtype=np.float32)
            L2 = 0.08 * s_len * sc
            prims.append(Prim(
                kind="capsule", part="spinneret", bone_id=bid,
                origin=p_mid, R=basis_from_x(dir2, R_abd[:, 2]),
                dims=(L2, 0.028 * sc, 0.018 * sc),
                color=sp["femur"] if "gbb" in species else sp["abdomen_2"],
                fur_len=0.018 * sc, fur_count=18, fur_tint=sp["fur_hi"],
                bulge=0.05, joint_pinch=0.08,
            ))
            bid += 1

    car_origin = to_world((0.12, 0.0, 0.115))
    prims.append(Prim(
        kind="ellipsoid", part="carapace", bone_id=bid,
        origin=car_origin, R=R_body,
        dims=(0.37 * hsc * sc, 0.40 * hsc * sc, 0.185 * hsc * sc),
        color=sp["carapace"], color2=sp["carapace_rim"],
        fur_len=0.024 * sc, fur_count=200,
        fur_tint=sp["carapace_rim"], fur_comb=(-0.80, 0.0, 0.15), fur_spiky=0.08,
        stripe_mode=sp["carapace_mode"],
    ))
    bid += 1

    esc = sp["eye_scale"]
    for side in (1.0, -1.0):
        prims.append(Prim(
            kind="ellipsoid", part="eye", bone_id=bid,
            origin=to_world((0.382 * hsc, side * 0.052 * hsc, 0.232 * hsc)), R=R_body,
            dims=(0.052 * esc * sc, 0.052 * esc * sc, 0.052 * esc * sc),
            color=(0.04, 0.03, 0.025), fur_len=0.0, fur_count=0,
        ))
        bid += 1

    if sp["has_blush"]:
        for side in (-1.0, 1.0):
            prims.append(Prim(
                kind="ellipsoid", part="blush", bone_id=bid,
                origin=to_world((0.355 * hsc, side * 0.160 * hsc, 0.182 * hsc)), R=R_body,
                dims=(0.040 * hsc * sc, 0.072 * hsc * sc, 0.038 * hsc * sc),
                color=sp["blush"], fur_len=0.0, fur_count=0,
            ))
            bid += 1

    csc = sp["chel_scale"]
    for side in (-1.0, 1.0):
        ch_p0 = to_world((0.365 * hsc, side * 0.072 * hsc, 0.088 * hsc))
        ch_dir = R_body @ np.array([0.62, side * 0.04, -0.78], dtype=np.float32)
        prims.append(Prim(
            kind="capsule", part="chelicera", bone_id=bid,
            origin=ch_p0, R=basis_from_x(ch_dir, R_body[:, 2]),
            dims=(0.125 * csc * sc, 0.084 * csc * sc, 0.074 * csc * sc),
            color=sp["chelicera"], color2=sp["carapace_rim"],
            fur_len=0.020 * sc, fur_count=36,
            fur_tint=sp["fur_hi"], fur_comb=(0.82, side * 0.10, -0.20), fur_spiky=0.08,
            bulge=0.09, joint_pinch=0.06,
        ))
        bid += 1

    if hold_bolus > 0.05:
        prims.append(Prim(
            kind="ellipsoid", part="bolus", bone_id=bid,
            origin=to_world((0.52 * hsc, 0.0, -0.08)), R=R_body,
            dims=(0.105 * hold_bolus * sc, 0.115 * hold_bolus * sc, 0.095 * hold_bolus * sc),
            color=hex_rgb(0xF2EDE4), color2=hex_rgb(0xDCD2C2),
            fur_len=0.008 * sc, fur_count=18, fur_tint=hex_rgb(0xFAF6EE),
        ))
        bid += 1

    for idx_p, side in enumerate((1.0, -1.0)):
        g = groom_l if side > 0 else groom_r
        p_hip = to_world((0.30 * hsc, side * 0.175 * hsc, 0.02))
        if g > 0.01:
            rub_w = math.sin(walk_phase * 2.2 + idx_p * 1.6)
            p_tip = to_world((
                0.50 + 0.05 * rub_w,
                side * (0.13 - 0.04 * g),
                0.08 + 0.15 * g + 0.04 * rub_w * g,
            ))
            pole = R_body @ np.array([0.2, side * 0.5, 1.0], dtype=np.float32)
        elif hold_bolus > 0.05:
            p_tip = to_world((0.52, side * 0.12, -0.09 + 0.03 * math.sin(walk_phase * 2.0 + idx_p)))
            pole = R_body @ np.array([0.3, side * 0.5, 0.9], dtype=np.float32)
        elif threat_rear > 0.05:
            p_tip = to_world((0.56, side * 0.26, 0.28 * threat_rear))
            pole = R_body @ np.array([0.2, side * 0.4, 1.0], dtype=np.float32)
        else:
            curl = 1.0 - 0.34 * shy
            p_tip = to_world((
                0.55 * l_reach * curl,
                side * (0.22 * l_reach * curl),
                -0.23 + 0.12 * shy + 0.10 * molt_flex,
            ))
            if abs(roll) < 0.4 and molt_flex < 0.05:
                p_tip[2] = max(0.045 * sc, p_tip[2])
            pole = R_body @ np.array([0.3, side * 0.4, 1.0], dtype=np.float32)

        p_knee = solve_2bone_ik(p_hip, p_tip, 0.24 * l_reach * sc, 0.25 * l_reach * sc, pole)
        p_pat = p_knee + (p_tip - p_knee) * 0.38 + normalize(pole) * (0.022 * sc)
        p_ank = p_knee + (p_tip - p_knee) * 0.74 + normalize(pole) * (0.010 * sc)
        palp_tip_col = sp["tarsus"] if "pinktoe" in species else sp["palp"]
        for a, b, r0, r1, col, smode in [
            (p_hip, p_knee, 0.072 * l_thick * sc, 0.076 * l_thick * sc, sp["femur"], sp["femur_mode"]),
            (p_knee, p_pat, 0.076 * l_thick * sc, 0.072 * l_thick * sc, sp["patella"], sp["patella_mode"]),
            (p_pat, p_ank, 0.072 * l_thick * sc, 0.064 * l_thick * sc, sp["tibia"], sp["tibia_mode"]),
            (p_ank, p_tip, 0.064 * l_thick * sc, 0.052 * l_thick * sc, palp_tip_col, sp["tarsus_mode"]),
        ]:
            v = b - a
            prims.append(Prim(
                kind="capsule", part="palp", bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=col, color2=sp["band_col"], color3=sp["patella"],
                fur_len=0.028 * sc, fur_count=28,
                fur_tint=sp["fur_hi"], fur_comb=(0.82, 0.0, 0.10), fur_spiky=0.12,
                bulge=0.06, joint_pinch=0.08, stripe_mode=smode,
            ))
            bid += 1

    leg_defs = [
        (( 0.21,  0.25, 0.02), ( 0.74,  0.60, -0.25), 0.43, 0.50, 0.0,      True),
        (( 0.08,  0.28, 0.01), ( 0.30,  0.84, -0.25), 0.43, 0.50, math.pi,  False),
        ((-0.06,  0.27, 0.01), (-0.24,  0.82, -0.25), 0.43, 0.50, 0.0,      False),
        ((-0.18,  0.22, 0.02), (-0.74,  0.62, -0.25), 0.46, 0.54, math.pi,  False),
        (( 0.21, -0.25, 0.02), ( 0.74, -0.60, -0.25), 0.43, 0.50, math.pi,  True),
        (( 0.08, -0.28, 0.01), ( 0.30, -0.84, -0.25), 0.43, 0.50, 0.0,      False),
        ((-0.06, -0.27, 0.01), (-0.24, -0.82, -0.25), 0.43, 0.50, math.pi,  False),
        ((-0.18, -0.22, 0.02), (-0.74, -0.62, -0.25), 0.46, 0.54, 0.0,      False),
    ]

    foot_positions: list[np.ndarray] = []
    for li, (hip_l, rest_l, l1, l2, g_ofs, is_front) in enumerate(leg_defs):
        side = 1.0 if li < 4 else -1.0
        is_hind = li in (3, 7)
        hip_w = to_world((hip_l[0] * hsc, hip_l[1] * hsc, hip_l[2]))

        ph = walk_phase + g_ofs
        swing = max(0.0, math.sin(ph)) * walk_amp
        stride = math.cos(ph) * 0.18 * walk_amp

        rx, ry, rz = rest_l[0] * l_reach, rest_l[1] * l_reach, rest_l[2]
        curl_k = 1.0 - 0.35 * shy
        fx_l, fy_l, fz_l = rx * curl_k + stride, ry * curl_k, rz + 0.06 * shy

        g_act = (groom_l if side > 0 else groom_r) if is_front else 0.0
        br_act = (butt_rub_l if side > 0 else butt_rub_r) if is_hind else 0.0
        pole_l = np.array([rx * 0.18, side * 0.42, 1.0], dtype=np.float32)

        if br_act > 0.01:
            stroke = math.sin(butt_phase * 2.4 + (0.0 if side > 0 else math.pi))
            abd_target_l = np.array([
                (-0.18 - 0.13 * stroke) * ax,
                side * (0.37 - 0.08 * stroke) * ay,
                (0.38 + 0.14 * stroke) * az,
            ], dtype=np.float32) * sc
            rub_w = abd_origin + R_abd @ abd_target_l
            rest_w = to_world((rx, ry, rz))
            rest_w[2] = 0.045 * sc
            foot_w = rest_w * (1.0 - br_act) + rub_w * br_act
            pole_l = np.array([-0.40, side * 0.96, 0.90], dtype=np.float32)
        elif g_act > 0.01:
            wave = math.sin(walk_phase * 2.2 + (0.0 if side > 0 else 1.8))
            fx_l = rx * (1.0 - 0.42 * g_act) + 0.15 * g_act
            fy_l = ry * (1.0 - 0.56 * g_act)
            fz_l = rz * (1.0 - g_act) + (0.28 + 0.09 * wave) * g_act
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.045 * sc, foot_w[2])
        elif is_front and threat_rear > 0.01:
            fx_l = rx + 0.12 * threat_rear
            fy_l = ry * (1.0 - 0.08 * threat_rear)
            fz_l = rz + 0.65 * threat_rear
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.045 * sc, foot_w[2])
        elif abs(roll) > 0.35:
            flex = 0.5 + 0.5 * math.sin(walk_phase * 1.4 + li * 0.85)
            curl_m = 0.74 + 0.20 * flex * molt_flex
            foot_w = to_world((rx * curl_m, ry * curl_m, rz * 0.85 - 0.16 * flex))
        else:
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = (0.045 + 0.20 * swing) * sc

        foot_positions.append(foot_w)

        pole_w = normalize(R_body @ pole_l)
        knee_w = solve_2bone_ik(hip_w, foot_w, l1 * l_reach * sc, l2 * l_reach * sc, pole_w)

        pat_end_w = knee_w + (foot_w - knee_w) * 0.28 + pole_w * (0.042 * sc)
        meta_start_w = knee_w + (foot_w - knee_w) * 0.60 + pole_w * (0.036 * sc)
        ankle_w = knee_w + (foot_w - knee_w) * 0.83 + pole_w * (0.012 * sc)

        ptk = sp["patella_thick"]
        podites = [
            (hip_w,        knee_w,       0.088 * l_thick * sc,       0.094 * l_thick * sc,       sp["femur"],      sp["femur_mode"],   "leg",     52),
            (knee_w,       pat_end_w,    0.094 * l_thick * ptk * sc, 0.088 * l_thick * ptk * sc, sp["patella"],    sp["patella_mode"], "patella", 42),
            (pat_end_w,    meta_start_w, 0.086 * l_thick * sc,       0.078 * l_thick * sc,       sp["tibia"],      sp["tibia_mode"],   "leg",     48),
            (meta_start_w, ankle_w,      0.076 * l_thick * sc,       0.068 * l_thick * sc,       sp["metatarsus"], sp["meta_mode"],    "leg",     38),
            (ankle_w,      foot_w,       0.066 * l_thick * sc,       0.052 * l_thick * sc,       sp["tarsus"],     sp["tarsus_mode"],  "tarsus",  26),
        ]
        for a, b, r0, r1, col, smode, p_name, hcnt in podites:
            v = b - a
            prims.append(Prim(
                kind="capsule", part=p_name, bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=col, color2=sp["band_col"], color3=sp["patella"],
                fur_len=0.032 * sc, fur_count=hcnt,
                fur_tint=sp["fur_hi"], fur_comb=(0.82, 0.0, 0.12), fur_spiky=0.14,
                bulge=0.06, joint_pinch=0.08, stripe_mode=smode,
            ))
            bid += 1

    return prims, foot_positions, body_o


def build_jumping_spider_rig_v4(
    yaw: float = 0.0,
    pitch: float = 0.0,
    head_tilt: float = 0.0,
    body_pos: tuple[float, float, float] = (0.0, 0.0, 0.24),
    abdomen_yaw: float = 0.0,
    abdomen_pitch: float = 0.0,
    breath: float = 0.0,
    crouch: float = 0.0,
    air_leap: float = 0.0,
    wave_l: float = 0.0,
    wave_r: float = 0.0,
    eye_wipe_l: float = 0.0,
    eye_wipe_r: float = 0.0,
    wipe_phase: float = 0.0,
    butt_rub_l: float = 0.0,
    butt_rub_r: float = 0.0,
    butt_phase: float = 0.0,
    shy: float = 0.0,
    facing_base: float = -1.84,
) -> tuple[list[Prim], list[np.ndarray], np.ndarray]:
    prims: list[Prim] = []
    bid = 1
    sc = 0.90

    c_velvet = hex_rgb(0x21232B)
    c_velvet_hi = hex_rgb(0x4E5262)
    c_fur_rim = hex_rgb(0x9E948A)
    c_leg = hex_rgb(0x252730)
    c_mitten = hex_rgb(0x2B2E38)
    c_chel = hex_rgb(0x46D8A4)
    c_chel2 = hex_rgb(0x1E8264)
    c_blush = hex_rgb(0xF4927E)

    R_body = rot_z(facing_base + yaw) @ rot_y(-pitch) @ rot_x(head_tilt)
    body_o = np.array(body_pos, dtype=np.float32) * sc
    body_o[2] -= 0.05 * crouch * sc

    def to_world(p_local: tuple[float, float, float]) -> np.ndarray:
        return body_o + R_body @ (np.array(p_local, dtype=np.float32) * sc)

    R_abd = R_body @ rot_z(abdomen_yaw) @ rot_y(-abdomen_pitch + 0.14)
    abd_origin = to_world((-0.45, 0.0, 0.13 + 0.025 * breath - 0.03 * crouch))
    prims.append(Prim(
        kind="ellipsoid", part="abdomen", bone_id=bid,
        origin=abd_origin, R=R_abd,
        dims=((0.45 + 0.02 * breath) * sc, (0.43 + 0.015 * breath) * sc, (0.39 + 0.015 * breath) * sc),
        color=c_velvet, color2=c_velvet_hi,
        fur_len=0.068 * sc, fur_count=980,
        fur_tint=c_fur_rim, fur_comb=(-0.72, 0.0, 0.22), fur_spiky=0.18, dorsal_guard=True,
    ))
    bid += 1

    for side in (-1.0, 1.0):
        sp_p0 = abd_origin + R_abd @ (np.array([-0.42, side * 0.08, -0.05], dtype=np.float32) * sc)
        sp_dir = R_abd @ np.array([-0.85, side * 0.22, 0.35], dtype=np.float32)
        prims.append(Prim(
            kind="capsule", part="spinneret", bone_id=bid,
            origin=sp_p0, R=basis_from_x(sp_dir, R_abd[:, 2]),
            dims=(0.08 * sc, 0.032 * sc, 0.020 * sc),
            color=c_velvet, fur_len=0.020 * sc, fur_count=20, fur_tint=c_fur_rim,
        ))
        bid += 1

    car_origin = to_world((0.08, 0.0, 0.085))
    prims.append(Prim(
        kind="ellipsoid", part="carapace", bone_id=bid,
        origin=car_origin, R=R_body,
        dims=(0.37 * sc, 0.42 * sc, 0.33 * sc),
        color=c_velvet, color2=c_velvet_hi,
        fur_len=0.058 * sc, fur_count=760,
        fur_tint=c_fur_rim, fur_comb=(-0.64, 0.0, 0.28), fur_spiky=0.16, dorsal_guard=True,
    ))
    bid += 1

    jump_eyes = [
        ((0.405,  0.128, 0.140), 0.138),
        ((0.405, -0.128, 0.140), 0.138),
        ((0.285,  0.315, 0.180), 0.068),
        ((0.285, -0.315, 0.180), 0.068),
        ((0.125,  0.360, 0.225), 0.034),
        ((0.125, -0.360, 0.225), 0.034),
    ]
    for epos, er in jump_eyes:
        prims.append(Prim(
            kind="ellipsoid", part="eye", bone_id=bid,
            origin=to_world(epos), R=R_body,
            dims=(er * sc, er * sc, er * sc),
            color=(0.03, 0.025, 0.03), fur_len=0.0, fur_count=0,
        ))
        bid += 1

    for side in (-1.0, 1.0):
        prims.append(Prim(
            kind="ellipsoid", part="blush", bone_id=bid,
            origin=to_world((0.365, side * 0.275, 0.025)), R=R_body,
            dims=(0.048 * sc, 0.086 * sc, 0.052 * sc),
            color=c_blush, fur_len=0.0, fur_count=0,
        ))
        bid += 1

    for side in (-1.0, 1.0):
        ch_p0 = to_world((0.415, side * 0.072, 0.005))
        ch_dir = R_body @ np.array([0.45, side * 0.05, -0.88], dtype=np.float32)
        prims.append(Prim(
            kind="capsule", part="chelicera", bone_id=bid,
            origin=ch_p0, R=basis_from_x(ch_dir, R_body[:, 2]),
            dims=(0.13 * sc, 0.072 * sc, 0.058 * sc),
            color=c_chel, color2=c_chel2,
            fur_len=0.0, fur_count=0, stripe_mode=4, bulge=0.10,
        ))
        bid += 1

    for idx_p, side in enumerate((1.0, -1.0)):
        w = wave_l if side > 0 else wave_r
        ew = eye_wipe_l if side > 0 else eye_wipe_r
        p_hip = to_world((0.32, side * 0.23, -0.05))
        if ew > 0.01:
            rub = math.sin(wipe_phase * 2.4 + idx_p * 1.4)
            p_tip = to_world((0.58 + 0.03 * abs(rub), side * (0.165 - 0.045 * rub), 0.20 + 0.085 * rub))
            pole = R_body @ np.array([0.25, side * 0.90, 0.40], dtype=np.float32)
        elif shy > 0.05:
            p_tip = to_world((0.55, side * 0.11, 0.10 * shy - 0.05 * (1.0 - shy)))
            pole = R_body @ np.array([0.3, side * 0.8, 0.2], dtype=np.float32)
        elif w > 0.01:
            p_tip = to_world((0.46 + 0.14 * w, side * (0.22 + 0.22 * w), -0.02 + 0.44 * w))
            pole = R_body @ np.array([0.5, side * 0.7, 0.9], dtype=np.float32)
        elif air_leap > 0.05:
            p_tip = to_world((0.56, side * 0.18, 0.08))
            pole = R_body @ np.array([0.5, side * 0.7, 0.1], dtype=np.float32)
        else:
            p_tip = to_world((0.48, side * 0.105, -0.085))
            pole = R_body @ np.array([0.5, side * 0.75, -0.1], dtype=np.float32)

        p_mid = solve_2bone_ik(p_hip, p_tip, 0.22 * sc, 0.22 * sc, pole)
        for a, b, r0, r1, cnt in [
            (p_hip, p_mid, 0.074 * sc, 0.086 * sc, 72),
            (p_mid, p_tip, 0.086 * sc, 0.090 * sc, 92),
        ]:
            v = b - a
            prims.append(Prim(
                kind="capsule", part="palp", bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=c_mitten, color2=c_velvet_hi,
                fur_len=0.054 * sc, fur_count=cnt,
                fur_tint=c_fur_rim, fur_comb=(0.72, side * 0.15, 0.18), fur_spiky=0.20,
                bulge=0.08, joint_pinch=0.10,
            ))
            bid += 1

    jleg_defs = [
        (( 0.20,  0.30, -0.04), ( 0.60,  0.64, -0.24), 0.37, 0.42, True),
        (( 0.05,  0.34, -0.05), ( 0.14,  0.78, -0.24), 0.35, 0.40, False),
        ((-0.10,  0.32, -0.05), (-0.28,  0.74, -0.24), 0.37, 0.42, False),
        ((-0.24,  0.25, -0.04), (-0.66,  0.56, -0.24), 0.42, 0.46, False),
        (( 0.20, -0.30, -0.04), ( 0.60, -0.64, -0.24), 0.37, 0.42, True),
        (( 0.05, -0.34, -0.05), ( 0.14, -0.78, -0.24), 0.35, 0.40, False),
        ((-0.10, -0.32, -0.05), (-0.28, -0.74, -0.24), 0.37, 0.42, False),
        ((-0.24, -0.25, -0.04), (-0.66, -0.56, -0.24), 0.42, 0.46, False),
    ]

    foot_positions: list[np.ndarray] = []
    for li, (hip_l, rest_l, l1, l2, is_front) in enumerate(jleg_defs):
        side = 1.0 if li < 4 else -1.0
        is_hind = li in (3, 7)
        hip_w = to_world(hip_l)
        rx, ry, rz = rest_l

        curl = 1.0 - 0.30 * shy + 0.14 * crouch
        fx_l, fy_l, fz_l = rx * curl, ry * curl, rz
        pole_l = np.array([rx * 0.18, side * 0.55, 0.95], dtype=np.float32)

        br_act = (butt_rub_l if side > 0 else butt_rub_r) if is_hind else 0.0
        if br_act > 0.01:
            stroke = math.sin(butt_phase * 3.0 + (0.0 if side > 0 else math.pi))
            rub_w = abd_origin + R_abd @ (np.array([-0.18 - 0.14 * stroke, side * (0.38 - 0.08 * stroke), 0.36 + 0.15 * stroke], dtype=np.float32) * sc)
            rest_w = to_world((rx, ry, rz))
            rest_w[2] = 0.035 * sc
            foot_w = rest_w * (1.0 - br_act) + rub_w * br_act
            pole_l = np.array([-0.38, side * 0.98, 0.86], dtype=np.float32)
        elif is_front and ((side > 0 and wave_l > 0.01) or (side < 0 and wave_r > 0.01)):
            w = wave_l if side > 0 else wave_r
            fx_l, fy_l, fz_l = rx + 0.16 * w, ry * (1.0 + 0.14 * w), rz + 0.72 * w
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.035 * sc, foot_w[2])
        elif air_leap > 0.01:
            if is_front:
                fx_l, fy_l, fz_l = rx + 0.28 * air_leap, ry * 0.85, rz + 0.40 * air_leap
            elif is_hind:
                fx_l, fy_l, fz_l = rx - 0.28 * air_leap, ry * 0.72, rz - 0.08 * air_leap
            else:
                fx_l, fy_l, fz_l = rx - 0.08 * air_leap, ry * 0.86, rz + 0.08 * air_leap
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.035 * sc, foot_w[2])
        else:
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.032 * sc, foot_w[2] * 0.12 + 0.032 * sc)

        foot_positions.append(foot_w)

        pole_w = normalize(R_body @ pole_l)
        knee_w = solve_2bone_ik(hip_w, foot_w, l1 * sc, l2 * sc, pole_w)
        pat_w = knee_w + (foot_w - knee_w) * 0.36 + pole_w * (0.028 * sc)
        ank_w = knee_w + (foot_w - knee_w) * 0.72 + pole_w * (0.012 * sc)

        for a, b, r0, r1, cnt in [
            (hip_w, knee_w, 0.092 * sc, 0.090 * sc, 60),
            (knee_w, pat_w, 0.088 * sc, 0.082 * sc, 42),
            (pat_w, ank_w, 0.080 * sc, 0.068 * sc, 50),
            (ank_w, foot_w, 0.066 * sc, 0.048 * sc, 32),
        ]:
            v = b - a
            prims.append(Prim(
                kind="capsule", part="leg", bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=c_leg, color2=c_velvet_hi,
                fur_len=0.046 * sc, fur_count=cnt,
                fur_tint=c_fur_rim, fur_comb=(0.76, 0.0, 0.16), fur_spiky=0.18,
                bulge=0.08, joint_pinch=0.10,
            ))
            bid += 1

    return prims, foot_positions, body_o


# ============================================================================
# 4. Cached Camera3D & Matte Colored-Pencil Shader
# ============================================================================
class Camera3D:
    def __init__(self, w: int, h: int, elev_deg: float, dist: float,
                 look_at: tuple[float, float, float], view_w: float):
        self.w, self.h = w, h
        el = math.radians(elev_deg)
        self.target = np.array(look_at, dtype=np.float32)
        self.pos = self.target + np.array([0.0, -dist * math.cos(el), dist * math.sin(el)], dtype=np.float32)
        self.fwd = normalize(self.target - self.pos)
        world_up = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        self.right = normalize(np.cross(self.fwd, world_up))
        self.up = normalize(np.cross(self.right, self.fwd))
        self.dist = dist
        self.view_w = view_w
        self.view_h = view_w * (h / w)

        xs = (np.arange(w, dtype=np.float32) + 0.5) / w - 0.5
        ys = 0.5 - (np.arange(h, dtype=np.float32) + 0.5) / h
        gx, gy = np.meshgrid(xs * self.view_w, ys * self.view_h)
        plane_pt = (
            self.target[None, None, :]
            + gx[..., None] * self.right[None, None, :]
            + gy[..., None] * self.up[None, None, :]
        )
        rd = plane_pt - self.pos[None, None, :]
        self.rd = (rd / np.maximum(np.linalg.norm(rd, axis=-1, keepdims=True), 1e-8)).astype(np.float32)
        self.ro = np.broadcast_to(self.pos[None, None, :], self.rd.shape).copy()

    def project_sphere_aabb(self, center: np.ndarray, radius: float) -> tuple[int, int, int, int] | None:
        rel = center - self.pos
        depth = float(np.dot(rel, self.fwd))
        if depth <= 0.2:
            return None
        scale = self.dist / depth
        sx = float(np.dot(rel, self.right)) * scale
        sy = float(np.dot(rel, self.up)) * scale
        sr = radius * scale * 1.15
        x0 = max(0, min(self.w, int(math.floor(((sx - sr) / self.view_w + 0.5) * self.w))))
        x1 = max(0, min(self.w, int(math.ceil(((sx + sr) / self.view_w + 0.5) * self.w))))
        y0 = max(0, min(self.h, int(math.floor((0.5 - (sy + sr) / self.view_h) * self.h))))
        y1 = max(0, min(self.h, int(math.ceil((0.5 - (sy - sr) / self.view_h) * self.h))))
        return (x0, y0, x1, y1) if (x1 > x0 and y1 > y0) else None

    def project_points(self, pts: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        rel = pts - self.pos[None, :]
        depth = np.maximum(rel @ self.fwd, 0.25)
        scale = self.dist / depth
        px = ((rel @ self.right) * scale / self.view_w + 0.5) * self.w
        py = (0.5 - (rel @ self.up) * scale / self.view_h) * self.h
        return px, py, np.linalg.norm(rel, axis=-1)


_CAM_CACHE: dict[tuple, Camera3D] = {}
_HAIR_CACHE: dict[tuple, tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]] = {}


def get_camera(w: int, h: int, elev_deg: float, dist: float,
               look_at: tuple[float, float, float], view_w: float) -> Camera3D:
    key = (w, h, round(elev_deg, 2), round(dist, 2), tuple(round(v, 3) for v in look_at), round(view_w, 3))
    if key not in _CAM_CACHE:
        _CAM_CACHE[key] = Camera3D(w, h, elev_deg, dist, look_at, view_w)
    return _CAM_CACHE[key]


def get_hair_template(kind: str, bone_id: int, n: int) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    key = (kind, bone_id, n)
    if key in _HAIR_CACHE:
        return _HAIR_CACHE[key]
    rng = np.random.default_rng(bone_id * 7919 + (131 if kind == "ellipsoid" else 313) + n * 23)
    if kind == "ellipsoid":
        z = rng.uniform(-0.88, 0.96, size=n).astype(np.float32)
        phi = rng.uniform(0.0, 2.0 * math.pi, size=n).astype(np.float32)
        r_xy = np.sqrt(np.maximum(1.0 - z * z, 0.0))
        u_dir = np.stack([r_xy * np.cos(phi), r_xy * np.sin(phi), z], axis=-1)
    else:
        u_s = rng.uniform(0.14, 0.86, size=n).astype(np.float32)
        phi = rng.uniform(0.0, 2.0 * math.pi, size=n).astype(np.float32)
        u_dir = np.stack([u_s, np.cos(phi), np.sin(phi)], axis=-1)
    jitter = rng.normal(0.0, 1.0, size=(n, 3)).astype(np.float32)
    c_rand = rng.uniform(0.0, 1.0, size=n).astype(np.float32)
    l_rand = rng.uniform(0.62, 1.38, size=n).astype(np.float32)
    res = (u_dir, jitter, c_rand, l_rand)
    _HAIR_CACHE[key] = res
    return res


def eval_surface_color_v4(p: Prim, pl_norm: np.ndarray, u_s: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray]:
    n = pl_norm.shape[0]
    c1 = np.array(p.color, dtype=np.float32)
    base_c = np.broadcast_to(c1, (n, 3)).copy()
    groove = np.zeros(n, dtype=np.float32)

    px, py, pz = pl_norm[:, 0], pl_norm[:, 1], pl_norm[:, 2]

    if p.stripe_mode == 1 and p.color2 is not None:
        mottle = (
            np.exp(-(((px - 0.14) / 0.24) ** 2 + ((py - 0.12) / 0.22) ** 2)) * 0.42
            + np.exp(-(((px + 0.18) / 0.28) ** 2 + ((py + 0.14) / 0.24) ** 2)) * 0.34
            + np.exp(-(((px - 0.04) / 0.22) ** 2 + ((py + 0.22) / 0.20) ** 2)) * 0.28
        ) * np.clip(pz + 0.20, 0.0, 1.0)
        base_c = base_c * (1.0 - mottle[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * mottle[:, None]
        if p.color3 is not None:
            sun_top = np.clip(pz * 0.72 + 0.22, 0.0, 1.0) * (1.0 - mottle) * 0.42
            base_c = base_c * (1.0 - sun_top[:, None]) + np.array(p.color3, dtype=np.float32)[None, :] * sun_top[:, None]

    elif p.stripe_mode in (2, 13) and p.color2 is not None:
        dx = px + 0.10
        r_fov = np.hypot(dx, py)
        ang = np.arctan2(py, dx)
        fovea = np.exp(-(((dx) / 0.12) ** 2 + (py / 0.14) ** 2)) * np.clip(pz * 1.4, 0.0, 1.0)
        rad_lines = (np.maximum(0.0, np.cos(ang * 6.0)) ** 9.0) * np.clip((r_fov - 0.16) * 3.5, 0.0, 1.0) * np.clip(0.84 - r_fov, 0.0, 1.0) * 3.0 * np.clip(pz, 0.0, 1.0)
        groove = np.clip(fovea * 0.36 + rad_lines * (0.28 if p.stripe_mode == 13 else 0.18), 0.0, 0.44)

        if p.stripe_mode == 13:
            center_glow = np.clip(pz * 0.75 + 0.15, 0.0, 1.0) * np.clip(0.80 - r_fov, 0.0, 1.0) * 0.45
            base_c = base_c * (1.0 - center_glow[:, None]) + np.array([0.36, 0.72, 0.68], dtype=np.float32)[None, :] * center_glow[:, None]

        rad_xy = np.hypot(px, py * 0.96)
        rim_ring = np.clip((rad_xy - 0.865) / 0.065, 0.0, 1.0) * np.clip((pz + 0.16) / 0.22, 0.0, 1.0) * 0.90
        base_c = base_c * (1.0 - rim_ring[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * rim_ring[:, None]
        rim_seam = np.exp(-(((rad_xy - 0.855) / 0.024) ** 2)) * np.clip(pz + 0.10, 0.0, 1.0) * 0.24
        groove = np.clip(groove + rim_seam, 0.0, 0.48)

    elif p.stripe_mode == 3 and p.color2 is not None and u_s is not None:
        cream = np.clip((u_s - 0.72) / 0.14, 0.0, 1.0) * np.clip((0.97 - u_s) / 0.06, 0.0, 1.0) * 0.88
        base_c = base_c * (1.0 - cream[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * cream[:, None]

    elif p.stripe_mode == 8 and p.color2 is not None and u_s is not None:
        apricot = np.exp(-(((u_s - 0.75) / 0.12) ** 2)) * 0.62
        cream = np.exp(-(((u_s - 0.86) / 0.08) ** 2)) * 0.85
        if p.color3 is not None:
            base_c = base_c * (1.0 - apricot[:, None]) + np.array(p.color3, dtype=np.float32)[None, :] * apricot[:, None]
        base_c = base_c * (1.0 - cream[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * cream[:, None]

    elif p.stripe_mode == 9 and p.color2 is not None:
        warm_top = np.clip(pz * 0.60 + 0.35, 0.0, 1.0) * 0.38
        base_c = base_c * (1.0 - warm_top[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * warm_top[:, None]

    elif p.stripe_mode == 4 and p.color2 is not None and u_s is not None:
        g_mix = np.clip(u_s * 0.82 + 0.12, 0.0, 1.0)
        base_c = base_c * (1.0 - g_mix[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * g_mix[:, None]

    elif p.stripe_mode == 5 and p.color2 is not None:
        w_rose = np.clip(0.5 + 0.5 * np.sin(px * 4.0 + py * 3.4 + 0.6 * np.cos(pz * 4.0)), 0.0, 1.0) ** 1.25 * 0.62
        base_c = base_c * (1.0 - w_rose[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * w_rose[:, None]
        if p.color3 is not None:
            w_sky = np.clip(0.5 + 0.5 * np.cos(px * 3.4 - py * 4.2 + pz * 2.8), 0.0, 1.0) * 0.44
            base_c = base_c * (1.0 - w_sky[:, None]) + np.array(p.color3, dtype=np.float32)[None, :] * w_sky[:, None]

    elif p.stripe_mode == 6 and p.color2 is not None:
        patch = np.exp(-(((px + 0.16) / 0.42) ** 2 + (py / 0.36) ** 2)) * np.clip(pz * 1.5, 0.0, 1.0) * 0.80
        base_c = base_c * (1.0 - patch[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * patch[:, None]

    elif p.stripe_mode == 7 and p.color2 is not None and u_s is not None:
        aq_w = np.clip((1.0 - u_s) * 0.65 + pz * 0.30, 0.0, 1.0) * 0.54
        base_c = base_c * (1.0 - aq_w[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * aq_w[:, None]

    elif p.stripe_mode == 10 and p.color2 is not None and u_s is not None:
        dorsal = np.clip(pz * 0.72 + 0.25, 0.0, 1.0) * 0.44
        rim = np.exp(-(((u_s - 0.88) / 0.08) ** 2)) * 0.26
        w_hi = np.clip(dorsal + rim, 0.0, 0.58)
        base_c = base_c * (1.0 - w_hi[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * w_hi[:, None]

    elif p.stripe_mode == 11 and p.color2 is not None and u_s is not None:
        collar = np.clip((0.24 - u_s) / 0.14, 0.0, 1.0) * 0.78
        base_c = base_c * (1.0 - collar[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * collar[:, None]

    elif p.stripe_mode == 12 and p.color2 is not None and u_s is not None:
        hi = np.clip(pz * 0.55 + 0.30, 0.0, 1.0) * 0.26 + np.exp(-(((u_s - 0.86) / 0.09) ** 2)) * 0.34
        base_c = base_c * (1.0 - hi[:, None]) + np.array(p.color2, dtype=np.float32)[None, :] * hi[:, None]

    return base_c, groove


def assert_no_edge_clipping(im: Image.Image, tag: str) -> None:
    arr = np.asarray(im)
    a = arr[..., 3]
    top_m = int(a[0, :].max())
    bot_m = int(a[-1, :].max())
    lft_m = int(a[:, 0].max())
    rgt_m = int(a[:, -1].max())
    if max(top_m, bot_m, lft_m, rgt_m) > 10:
        raise RuntimeError(
            f"EDGE CLIPPING DETECTED in '{tag}' ({im.width}x{im.height}): "
            f"top={top_m}, bot={bot_m}, left={lft_m}, right={rgt_m}"
        )


def render_spider_3d_v4(
    prims: list[Prim],
    foot_positions: list[np.ndarray],
    body_center: np.ndarray,
    out_w: int,
    out_h: int,
    view_w: float = 2.66,
    look_at: tuple[float, float, float] = (0.0, 0.0, 0.26),
    rim_tint: tuple[float, float, float] = (0.95, 0.90, 0.84),
    is_jumping: bool = False,
    draw_ground_shadow: bool = True,
    ss: int = 2,
    clip_tag: str = "",
) -> Image.Image:
    W, H = out_w * ss, out_h * ss
    cam = get_camera(
        W, H,
        elev_deg=28.0 if not is_jumping else 23.0,
        dist=6.5,
        look_at=look_at,
        view_w=view_w,
    )

    z_buf = np.full((H, W), 1e9, dtype=np.float32)
    n_buf = np.zeros((H, W, 3), dtype=np.float32)
    col_buf = np.zeros((H, W, 3), dtype=np.float32)
    bone_buf = np.zeros((H, W), dtype=np.int32)
    part_buf = np.zeros((H, W), dtype=np.uint8)
    grain_buf = np.zeros((H, W), dtype=np.float32)
    crease_buf = np.zeros((H, W), dtype=np.float32)
    alpha_buf = np.zeros((H, W), dtype=np.float32)

    L_key = normalize(np.array([0.46, -0.58, 0.67], dtype=np.float32))
    L_fill = normalize(np.array([-0.55, -0.35, 0.75], dtype=np.float32))

    all_h_p0: list[np.ndarray] = []
    all_h_p1: list[np.ndarray] = []
    all_h_col: list[np.ndarray] = []
    all_h_n: list[np.ndarray] = []

    for p in prims:
        if p.kind == "ellipsoid":
            rx, ry, rz = p.dims
            rmax = max(rx, ry, rz) + 0.04
            aabb = cam.project_sphere_aabb(p.origin, rmax)
        else:
            L, r0, r1 = p.dims
            mid = p.origin + p.R[:, 0] * (L * 0.5)
            rmax = L * 0.5 + max(r0, r1) * (1.0 + p.bulge) + 0.04
            aabb = cam.project_sphere_aabb(mid, rmax)
        if aabb is None:
            continue

        x0, y0, x1, y1 = aabb
        ro_t = cam.ro[y0:y1, x0:x1]
        rd_t = cam.rd[y0:y1, x0:x1]

        rel = ro_t - p.origin[None, None, :]
        ro_l = np.einsum("hwj,ji->hwi", rel, p.R)
        rd_l = np.einsum("hwj,ji->hwi", rd_t, p.R)

        if p.kind == "ellipsoid":
            rx, ry, rz = p.dims
            inv_r = np.array([1.0 / rx, 1.0 / ry, 1.0 / rz], dtype=np.float32)
            ros = ro_l * inv_r[None, None, :]
            rds = rd_l * inv_r[None, None, :]

            A = np.sum(rds * rds, axis=-1)
            B = np.sum(ros * rds, axis=-1)
            C = np.sum(ros * ros, axis=-1) - 1.0
            disc = B * B - A * C
            t_hit = (-B - np.sqrt(np.maximum(disc, 0.0))) / np.maximum(A, 1e-8)
            valid = (disc >= 0.0) & (t_hit > 0.1) & (t_hit < z_buf[y0:y1, x0:x1])

            if np.any(valid):
                pl = ro_l[valid] + rd_l[valid] * t_hit[valid, None]
                nl = pl * (inv_r * inv_r)[None, :]
                nl /= np.maximum(np.linalg.norm(nl, axis=-1, keepdims=True), 1e-8)
                nw = np.einsum("ij,nj->ni", p.R, nl)

                pl_n = pl * inv_r[None, :]
                px_n, py_n, pz_n = pl_n[:, 0], pl_n[:, 1], pl_n[:, 2]
                ang_flow = np.arctan2(py_n, pz_n)
                grain = (
                    0.38 * np.sin(ang_flow * 29.0 + px_n * 3.1 + p.bone_id * 1.7)
                    + 0.32 * np.cos(ang_flow * 47.0 - px_n * 2.4 + py_n * 7.3)
                    + 0.30 * np.sin(px_n * 11.7 + py_n * 17.3 - pz_n * 13.9)
                ) * 0.72

                base_c, groove = eval_surface_color_v4(p, pl_n)

                z_buf[y0:y1, x0:x1][valid] = t_hit[valid]
                n_buf[y0:y1, x0:x1][valid] = nw
                col_buf[y0:y1, x0:x1][valid] = base_c
                bone_buf[y0:y1, x0:x1][valid] = p.bone_id
                grain_buf[y0:y1, x0:x1][valid] = grain if p.fur_len > 0.0 else 0.0
                crease_buf[y0:y1, x0:x1][valid] = groove
                alpha_buf[y0:y1, x0:x1][valid] = 1.0
                if p.part == "eye":
                    part_buf[y0:y1, x0:x1][valid] = 2
                elif p.part == "blush":
                    part_buf[y0:y1, x0:x1][valid] = 3
                elif p.part == "bolus":
                    part_buf[y0:y1, x0:x1][valid] = 6
                else:
                    part_buf[y0:y1, x0:x1][valid] = 1

            if p.fur_len > 0.005 and p.fur_count > 0:
                u_dir, jitter, c_rand, l_rand = get_hair_template("ellipsoid", p.bone_id, p.fur_count)
                dims_v = np.array([rx, ry, rz], dtype=np.float32)
                p0_l = u_dir * (dims_v[None, :] * 0.96)
                n_l = u_dir / np.maximum(dims_v[None, :], 1e-5)
                n_l /= np.maximum(np.linalg.norm(n_l, axis=-1, keepdims=True), 1e-8)
                n_w = n_l @ p.R.T

                view_dot = np.abs(n_w @ cam.fwd)
                keep_h = (view_dot < 0.64) | (p.dorsal_guard & (c_rand > 0.66))
                if np.any(keep_h):
                    u_dir, jitter, c_rand, l_rand = u_dir[keep_h], jitter[keep_h], c_rand[keep_h], l_rand[keep_h]
                    p0_l, n_l, n_w = p0_l[keep_h], n_l[keep_h], n_w[keep_h]

                    comb_l = np.array(p.fur_comb, dtype=np.float32)[None, :]
                    h_dir_l = n_l * (0.42 + p.fur_spiky) + comb_l * 0.78 + jitter * 0.12
                    h_dir_l /= np.maximum(np.linalg.norm(h_dir_l, axis=-1, keepdims=True), 1e-8)
                    p1_l = p0_l + h_dir_l * (p.fur_len * l_rand[:, None])

                    p0_w = p.origin[None, :] + p0_l @ p.R.T
                    p1_w = p.origin[None, :] + p1_l @ p.R.T

                    h_col, _ = eval_surface_color_v4(p, u_dir)
                    hi_c = np.array(p.fur_tint if p.fur_tint is not None else rim_tint, dtype=np.float32)
                    hi_mix = np.clip((c_rand - 0.42) * 1.0, 0.0, 0.52)
                    h_col = h_col * (1.0 - hi_mix[:, None]) + hi_c[None, :] * hi_mix[:, None]
                    h_col = np.where((c_rand < 0.28)[:, None], h_col * 0.76, h_col)

                    all_h_p0.append(p0_w)
                    all_h_p1.append(p1_w)
                    all_h_col.append(h_col)
                    all_h_n.append(n_w)

        else:
            L, r0, r1 = p.dims
            rdx = rd_l[..., 0]
            rox = ro_l[..., 0]
            dot_or = np.sum(ro_l * rd_l, axis=-1)
            denom = np.maximum(1.0 - rdx * rdx, 1e-5)
            s = np.clip((rox - rdx * dot_or) / denom, 0.0, L)
            t_closest = np.maximum(0.05, -dot_or + s * rdx)

            px = rox + t_closest * rdx - s
            py = ro_l[..., 1] + t_closest * rd_l[..., 1]
            pz = ro_l[..., 2] + t_closest * rd_l[..., 2]
            dist2 = px * px + py * py + pz * pz

            u_s = s / max(L, 1e-5)
            if p.bulge > 0.0 or p.joint_pinch > 0.0:
                pinch = 1.0 - p.joint_pinch * (
                    np.exp(-((u_s / 0.11) ** 2)) + np.exp(-(((1.0 - u_s) / 0.11) ** 2))
                )
                swell = 1.0 + p.bulge * np.sin(math.pi * u_s)
                r_loc = (r0 + (r1 - r0) * u_s) * pinch * swell
            else:
                r_loc = r0 + (r1 - r0) * u_s
            r2 = r_loc * r_loc

            hit_core = dist2 <= r2
            t_hit = t_closest - np.sqrt(np.maximum(r2 - dist2, 0.0))
            valid = hit_core & (t_hit > 0.1) & (t_hit < z_buf[y0:y1, x0:x1])

            if np.any(valid):
                pl = ro_l[valid] + rd_l[valid] * t_hit[valid, None]
                sv = s[valid]
                usv = u_s[valid]
                nl = pl.copy()
                nl[:, 0] -= sv
                nl /= np.maximum(np.linalg.norm(nl, axis=-1, keepdims=True), 1e-8)
                nw = np.einsum("ij,nj->ni", p.R, nl)

                grain = (
                    0.38 * np.sin(nl[:, 1] * 21.3 + nl[:, 2] * 29.7 + usv * 13.1 + p.bone_id * 1.7)
                    + 0.34 * np.cos(nl[:, 1] * 33.7 - nl[:, 2] * 19.1 + usv * 23.3)
                    + 0.28 * np.sin(nl[:, 1] * 51.1 + nl[:, 2] * 47.9 - usv * 31.7)
                )
                base_c, groove = eval_surface_color_v4(p, nl, usv)

                if p.part in ("leg", "patella", "palp", "tarsus"):
                    j_ring = (
                        np.exp(-((usv / 0.08) ** 2)) * 0.36
                        + np.exp(-(((1.0 - usv) / 0.08) ** 2)) * 0.32
                    )
                    groove = np.clip(groove + j_ring, 0.0, 0.48)

                z_buf[y0:y1, x0:x1][valid] = t_hit[valid]
                n_buf[y0:y1, x0:x1][valid] = nw
                col_buf[y0:y1, x0:x1][valid] = base_c
                bone_buf[y0:y1, x0:x1][valid] = p.bone_id
                grain_buf[y0:y1, x0:x1][valid] = grain if p.fur_len > 0.0 else 0.0
                crease_buf[y0:y1, x0:x1][valid] = groove
                alpha_buf[y0:y1, x0:x1][valid] = 1.0
                part_buf[y0:y1, x0:x1][valid] = 4 if p.stripe_mode == 4 else 1

            if p.fur_len > 0.005 and p.fur_count > 0:
                u_dir, jitter, c_rand, l_rand = get_hair_template("capsule", p.bone_id, p.fur_count)
                us = u_dir[:, 0]
                rad_y, rad_z = u_dir[:, 1], u_dir[:, 2]
                n_l = np.stack([np.zeros_like(us), rad_y, rad_z], axis=-1)
                n_w = n_l @ p.R.T

                keep_h = np.abs(n_w @ cam.fwd) < 0.60
                if np.any(keep_h):
                    us, rad_y, rad_z = us[keep_h], rad_y[keep_h], rad_z[keep_h]
                    jitter, c_rand, l_rand = jitter[keep_h], c_rand[keep_h], l_rand[keep_h]
                    n_l, n_w = n_l[keep_h], n_w[keep_h]

                    swell_h = 1.0 + p.bulge * np.sin(math.pi * us)
                    r_at = (r0 + (r1 - r0) * us) * swell_h
                    p0_l = np.stack([us * L, rad_y * r_at * 0.95, rad_z * r_at * 0.95], axis=-1)

                    comb_l = np.array(p.fur_comb, dtype=np.float32)[None, :]
                    h_dir_l = n_l * (0.46 + p.fur_spiky) + comb_l * 0.72 + jitter * 0.10
                    h_dir_l /= np.maximum(np.linalg.norm(h_dir_l, axis=-1, keepdims=True), 1e-8)
                    p1_l = p0_l + h_dir_l * (p.fur_len * l_rand[:, None])

                    p0_w = p.origin[None, :] + p0_l @ p.R.T
                    p1_w = p.origin[None, :] + p1_l @ p.R.T

                    h_col, _ = eval_surface_color_v4(p, n_l, us)
                    hi_c = np.array(p.fur_tint if p.fur_tint is not None else rim_tint, dtype=np.float32)
                    hi_mix = np.clip((c_rand - 0.45) * 0.95, 0.0, 0.48)
                    h_col = h_col * (1.0 - hi_mix[:, None]) + hi_c[None, :] * hi_mix[:, None]
                    h_col = np.where((c_rand < 0.28)[:, None], h_col * 0.76, h_col)

                    all_h_p0.append(p0_w)
                    all_h_p1.append(p1_w)
                    all_h_col.append(h_col)
                    all_h_n.append(n_w)

    out_rgb = np.zeros((H, W, 3), dtype=np.float32)
    out_a = np.zeros((H, W), dtype=np.float32)

    if draw_ground_shadow:
        rd_z = cam.rd[..., 2]
        g_hit = rd_z < -1e-4
        t_g = np.where(g_hit, -cam.ro[..., 2] / np.where(g_hit, rd_z, -1.0), -1.0)
        gx_w = cam.ro[..., 0] + t_g * cam.rd[..., 0]
        gy_w = cam.ro[..., 1] + t_g * cam.rd[..., 1]

        sh_opa = np.zeros((H, W), dtype=np.float32)
        bh = max(0.0, float(body_center[2]) - 0.20)
        b_fade = math.exp(-bh * 2.2)
        b_rad = (0.64 if not is_jumping else 0.48) * (1.0 + 0.40 * bh)
        d2_b = ((gx_w - body_center[0]) / b_rad) ** 2 + ((gy_w - body_center[1]) / (b_rad * 0.85)) ** 2
        sh_opa = np.maximum(sh_opa, np.exp(-d2_b * 2.0) * (0.24 * b_fade))

        for fp in foot_positions:
            fz = max(0.0, float(fp[2]) - 0.03)
            f_fade = math.exp(-fz * 5.0)
            if f_fade < 0.03:
                continue
            fr = 0.13 + 0.09 * fz
            d2_f = ((gx_w - fp[0]) / fr) ** 2 + ((gy_w - fp[1]) / fr) ** 2
            sh_opa = np.maximum(sh_opa, np.exp(-d2_f * 2.4) * (0.22 * f_fade))

        sh_opa = np.where(g_hit & (t_g > 0.1), sh_opa, 0.0)
        border_fade = np.ones((H, W), dtype=np.float32)
        bf = max(4, 3 * ss)
        for k in range(bf):
            v = k / float(bf)
            border_fade[k, :] = np.minimum(border_fade[k, :], v)
            border_fade[H - 1 - k, :] = np.minimum(border_fade[H - 1 - k, :], v)
            border_fade[:, k] = np.minimum(border_fade[:, k], v)
            border_fade[:, W - 1 - k] = np.minimum(border_fade[:, W - 1 - k], v)
        sh_opa *= border_fade
        out_rgb[:] = np.array([0.28, 0.22, 0.16], dtype=np.float32)[None, None, :]
        out_a[:] = sh_opa

    hit = alpha_buf > 0.5
    eye_mask = np.zeros((H, W), dtype=bool)
    blush_mask = np.zeros((H, W), dtype=bool)
    if np.any(hit):
        N = n_buf[hit]
        V = -cam.rd[hit]
        C0 = col_buf[hit]
        pt = part_buf[hit]
        gr = grain_buf[hit]
        cr = crease_buf[hit]

        z_clean = np.where(hit, z_buf, float(np.median(z_buf[hit])) + 1.0)
        z_blur_s = gaussian_filter(z_clean, sigma=2.0 * ss)
        z_blur_l = gaussian_filter(z_clean, sigma=5.0 * ss)
        ao_map = 1.0 - np.clip((z_buf - z_blur_s) * 2.4 + (z_buf - z_blur_l) * 1.3, 0.0, 0.42)
        ao = ao_map[hit]

        ndotl_key = np.sum(N * L_key[None, :], axis=-1) + gr * 0.08
        ndotl_fill = np.sum(N * L_fill[None, :], axis=-1)
        ndotv = np.clip(np.sum(N * V, axis=-1), 0.0, 1.0)

        diff = np.clip(ndotl_key * 0.50 + 0.54, 0.0, 1.0)
        fill = np.clip(ndotl_fill * 0.5 + 0.5, 0.0, 1.0) * 0.24

        fres = (1.0 - ndotv) ** (2.1 if is_jumping else 2.8)
        rim_strength = (0.38 if is_jumping else 0.18) * (0.55 + 0.45 * np.clip(ndotl_key + 0.4, 0.0, 1.0))

        warm_shadow = np.array([0.82, 0.76, 0.74], dtype=np.float32)
        warm_sun = np.array([1.07, 1.04, 0.99], dtype=np.float32)
        lit_tint = warm_shadow[None, :] * (1.0 - diff[:, None]) + warm_sun[None, :] * diff[:, None]

        fur_tex = 1.0 + gr * 0.085
        crease_k = 1.0 - cr
        shaded = C0 * lit_tint * (0.76 + 0.34 * diff[:, None] + fill[:, None]) * fur_tex[:, None] * ao[:, None] * crease_k[:, None]
        shaded += np.array(rim_tint, dtype=np.float32)[None, :] * (fres * rim_strength)[:, None]

        is_eye = pt == 2
        if np.any(is_eye):
            Ne = N[is_eye]
            Ve = V[is_eye]
            H1 = normalize(L_key + np.array([0.08, -0.55, 0.30], dtype=np.float32))
            H2 = normalize(np.array([-0.42, -0.78, -0.18], dtype=np.float32))
            spec1 = np.clip(np.sum(Ne * H1[None, :], axis=-1), 0.0, 1.0) ** 56.0
            spec2 = np.clip(np.sum(Ne * H2[None, :], axis=-1), 0.0, 1.0) ** 110.0
            iris_glow = np.clip(-Ne[:, 2] * 0.8 + 0.25, 0.0, 1.0) * (1.0 - np.clip(np.sum(Ne * Ve, axis=-1), 0.0, 1.0) * 0.5)
            iris_col = np.array([0.26, 0.36, 0.32], dtype=np.float32) if is_jumping else np.array([0.36, 0.22, 0.12], dtype=np.float32)
            eye_col = np.array([0.04, 0.032, 0.03], dtype=np.float32)[None, :]
            eye_col = eye_col + iris_col[None, :] * (iris_glow ** 1.5)[:, None]
            eye_col = eye_col + np.array([1.0, 0.99, 0.94], dtype=np.float32)[None, :] * np.clip(spec1 * 2.1 + spec2 * 1.25, 0.0, 1.0)[:, None]
            eye_rim = ((1.0 - np.clip(np.sum(Ne * Ve, axis=-1), 0.0, 1.0)) ** 3.8) * (0.48 if is_jumping else 0.24)
            eye_col = eye_col + np.array([0.86, 0.74, 0.58], dtype=np.float32)[None, :] * eye_rim[:, None]
            shaded[is_eye] = eye_col

        is_blush = pt == 3
        if np.any(is_blush):
            bl_w = np.clip(ndotv[is_blush] ** 0.65, 0.38, 1.0)
            shaded[is_blush] = C0[is_blush] * (0.90 + 0.15 * diff[is_blush, None]) * bl_w[:, None]

        is_chel = pt == 4
        if np.any(is_chel):
            Nc = N[is_chel]
            Hc = normalize(L_key + np.array([0.0, -0.65, 0.25], dtype=np.float32))
            sc_spec = np.clip(np.sum(Nc * Hc[None, :], axis=-1), 0.0, 1.0) ** 24.0
            c_fres = (1.0 - ndotv[is_chel]) ** 2.0
            shaded[is_chel] = (
                C0[is_chel] * (0.72 + 0.48 * diff[is_chel, None]) * ao[is_chel, None]
                + np.array([0.84, 1.0, 0.95], dtype=np.float32)[None, :] * (sc_spec * 0.56 + c_fres * 0.24)[:, None]
            )

        is_bol = pt == 6
        if np.any(is_bol):
            shaded[is_bol] = C0[is_bol] * (0.82 + 0.24 * diff[is_bol, None]) * ao[is_bol, None]

        out_rgb[hit] = np.clip(shaded, 0.0, 1.0)
        out_a[hit] = 1.0
        eye_mask = part_buf == 2
        blush_mask = part_buf == 3

        b_pad = np.pad(bone_buf, 1, mode="edge")
        z_pad = np.pad(z_buf, 1, mode="edge")
        h_pad = np.pad(hit.astype(np.uint8), 1, mode="constant", constant_values=0)
        edge_mask = np.zeros((H, W), dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            nb = b_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            nz = z_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            nh = h_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            is_outer = hit & (nh == 0) & (part_buf != 2) & (part_buf != 3)
            is_deep = hit & (nb != bone_buf) & ((nz - z_buf) > 0.085) & (part_buf != 2) & (part_buf != 3)
            is_joint = hit & (nb != bone_buf) & (nb > 0) & ((nz - z_buf) >= -0.02) & (part_buf == 1)
            w_out = 0.28 if is_jumping else 0.56
            w_dp = 0.26 if is_jumping else 0.48
            w_jt = 0.16 if is_jumping else 0.30
            edge_mask = np.maximum(edge_mask, np.where(is_outer, w_out, np.where(is_deep, w_dp, np.where(is_joint, w_jt, 0.0))).astype(np.float32))
        if np.any(edge_mask > 0.04):
            pencil_col = np.array([0.23, 0.16, 0.12], dtype=np.float32)
            em = edge_mask[..., None]
            out_rgb = out_rgb * (1.0 - em) + pencil_col[None, None, :] * em

    if all_h_p0:
        hp0 = np.concatenate(all_h_p0, axis=0)
        hp1 = np.concatenate(all_h_p1, axis=0)
        hcol = np.concatenate(all_h_col, axis=0)
        hn = np.concatenate(all_h_n, axis=0)

        x0s, y0s, z0s = cam.project_points(hp0)
        x1s, y1s, z1s = cam.project_points(hp1)
        zm = 0.5 * (z0s + z1s)
        ix0 = np.clip(np.rint(x0s).astype(np.int32), 0, W - 1)
        iy0 = np.clip(np.rint(y0s).astype(np.int32), 0, H - 1)
        ix1 = np.clip(np.rint(x1s).astype(np.int32), 0, W - 1)
        iy1 = np.clip(np.rint(y1s).astype(np.int32), 0, H - 1)

        in_bounds = (x0s >= 1) & (x0s < W - 1) & (y0s >= 1) & (y0s < H - 1) & (x1s >= 1) & (x1s < W - 1) & (y1s >= 1) & (y1s < H - 1)
        vis = in_bounds & ((z0s < z_buf[iy0, ix0] + 0.09) | (z1s < z_buf[iy1, ix1] + 0.07))

        if np.any(vis):
            x0v, y0v = x0s[vis], y0s[vis]
            x1v, y1v = x1s[vis], y1s[vis]
            zmv, nv, cv = zm[vis], hn[vis], hcol[vis]

            ndotl = np.sum(nv * L_key[None, :], axis=-1)
            diff_h = np.clip(ndotl * 0.50 + 0.56, 0.0, 1.0)
            lit_h = cv * (0.78 + 0.32 * diff_h[:, None])
            lit_u8 = np.clip(lit_h * 255.0, 0, 255).astype(np.uint8)

            order = np.argsort(-zmv)
            x0o = np.rint(x0v[order]).astype(np.int32).tolist()
            y0o = np.rint(y0v[order]).astype(np.int32).tolist()
            x1o = np.rint(x1v[order]).astype(np.int32).tolist()
            y1o = np.rint(y1v[order]).astype(np.int32).tolist()
            co = lit_u8[order].tolist()

            hair_rgb = np.zeros((H, W, 3), dtype=np.uint8)
            hair_a = np.zeros((H, W), dtype=np.uint8)
            for px0, py0, px1, py1, col_t in zip(x0o, y0o, x1o, y1o, co):
                cv2.line(hair_rgb, (px0, py0), (px1, py1), col_t, 1, cv2.LINE_AA)
                cv2.line(hair_a, (px0, py0), (px1, py1), 215, 1, cv2.LINE_AA)

            ha_f = hair_a.astype(np.float32) / 255.0
            hrgb_f = hair_rgb.astype(np.float32) / 255.0

            if np.any(eye_mask):
                eye_inner = binary_erosion(eye_mask, iterations=1)
                ha_f *= (1.0 - 0.96 * gaussian_filter(eye_inner.astype(np.float32), sigma=0.8))
            if np.any(blush_mask):
                ha_f *= (1.0 - 0.78 * gaussian_filter(blush_mask.astype(np.float32), sigma=1.0))

            out_w_hair = 0.80 if is_jumping else 0.62
            in_w_hair = 0.24 if is_jumping else 0.18
            ha_eff = np.where(hit, ha_f * in_w_hair, ha_f * out_w_hair)
            m = ha_eff > 0.01
            if np.any(m):
                sa = ha_eff[m]
                da = out_a[m]
                na = sa + da * (1.0 - sa)
                out_rgb[m] = (
                    hrgb_f[m] * sa[:, None] + out_rgb[m] * (da * (1.0 - sa))[:, None]
                ) / np.maximum(na[:, None], 1e-5)
                out_a[m] = na

    sp_mask = out_a > 0.25
    if np.any(sp_mask):
        yy, xx = np.mgrid[0:H, 0:W]
        tooth = (0.5 * np.sin(xx * 0.72 + yy * 0.31) + 0.5 * np.cos(xx * 0.29 - yy * 0.81)).astype(np.float32) * 0.016
        out_rgb = np.clip(out_rgb + tooth[..., None] * sp_mask[..., None], 0.0, 1.0)

    rgba = np.dstack([
        np.clip(out_rgb * 255.0, 0, 255).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ])
    im_hi = Image.fromarray(rgba, "RGBA")
    if ss > 1:
        arr = np.array(im_hi, dtype=np.float32)
        a = arr[..., 3:4] / 255.0
        arr[..., :3] *= a
        pre_im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")
        lo = pre_im.resize((out_w, out_h), Image.Resampling.LANCZOS)
        lo_arr = np.array(lo, dtype=np.float32)
        la = lo_arr[..., 3:4] / 255.0
        lo_arr[..., :3] = np.where(la > 1e-4, lo_arr[..., :3] / np.maximum(la, 1e-4), 0.0)
        res = Image.fromarray(np.clip(lo_arr, 0, 255).astype(np.uint8), "RGBA")
    else:
        res = im_hi

    if clip_tag:
        assert_no_edge_clipping(res, clip_tag)
    return res


# ============================================================================
# 5. 28-Frame Pose Specifications (Tarantulas & Black Velvet Jumping Spider)
# ============================================================================
def tarantula_28_specs() -> list[tuple[str, dict]]:
    specs: list[tuple[str, dict]] = [
        ("idle_0", dict(breath=0.0)),
        ("idle_1", dict(breath=0.5, pitch=0.02)),
        ("idle_2", dict(breath=1.0, pitch=0.03, yaw=0.03)),
    ]
    for k in range(6):
        u = k / 6.0
        specs.append((f"walk_{k}", dict(
            walk_phase=u * 2.0 * math.pi,
            walk_amp=1.0,
            yaw=0.18 * math.sin(u * 2.0 * math.pi),
            body_pos=(0.0, 0.0, 0.25 + 0.018 * abs(math.sin(u * 4.0 * math.pi))),
        )))
    specs.extend([
        ("groom_l", dict(pitch=0.20, groom_l=1.0, groom_r=0.35, walk_phase=0.6)),
        ("groom_both", dict(pitch=0.24, groom_l=0.90, groom_r=0.90, walk_phase=1.5)),
        ("groom_r", dict(pitch=0.20, groom_l=0.35, groom_r=1.0, walk_phase=2.4)),
        ("turn_60", dict(yaw=1.12, walk_phase=1.0, walk_amp=1.0)),
        ("turn_125", dict(yaw=2.24, walk_phase=2.5, walk_amp=1.0)),
        ("butt_rub_l", dict(yaw=3.35, pitch=-0.10, abdomen_yaw=0.24, abdomen_pitch=0.18,
                            butt_rub_l=1.0, butt_rub_r=0.85, butt_phase=0.65)),
        ("butt_rub_mid", dict(yaw=3.35, pitch=-0.10, abdomen_yaw=0.0, abdomen_pitch=0.20,
                              butt_rub_l=0.95, butt_rub_r=0.95, butt_phase=1.95)),
        ("butt_rub_r", dict(yaw=3.35, pitch=-0.10, abdomen_yaw=-0.24, abdomen_pitch=0.18,
                            butt_rub_l=0.85, butt_rub_r=1.0, butt_phase=3.25)),
    ])
    for k in range(4):
        specs.append((f"spin_{k * 90}", dict(
            yaw=k * 0.5 * math.pi,
            abdomen_pitch=-0.08 + 0.10 * (1.0 if (k % 2) == 0 else -1.0),
            body_pos=(0.0, 0.0, 0.29),
            walk_phase=k * 1.5,
            walk_amp=0.85,
            hold_bolus=0.0,
        )))
    specs.extend([
        ("crouch_sip", dict(pitch=-0.18, body_pos=(0.0, 0.0, 0.20))),
        ("threat_up", dict(threat_rear=0.95, abdomen_yaw=0.12, body_pos=(0.0, 0.0, 0.26))),
        ("pounce_lunge", dict(pitch=-0.16, body_pos=(-0.10, -0.08, 0.31), walk_phase=0.8, walk_amp=1.0)),
        ("shy_curl", dict(shy=1.0, pitch=-0.10, yaw=-0.10)),
        ("molt_roll_90", dict(roll=math.pi * 0.52, body_pos=(0.0, 0.0, 0.32), molt_flex=0.35, walk_phase=0.6)),
        ("molt_back_in", dict(roll=math.pi, body_pos=(0.0, 0.0, 0.34), molt_flex=0.20, walk_phase=0.0)),
        ("molt_back_out", dict(roll=math.pi, body_pos=(0.0, 0.0, 0.34), molt_flex=1.00, walk_phase=1.5)),
    ])
    assert len(specs) == SP3D_FRAME_COUNT
    return specs


def jumping_28_specs() -> list[tuple[str, dict, bool]]:
    """Return (name, rig_kwargs, draw_ground_shadow) for all 28 jumping spider frames."""
    specs: list[tuple[str, dict, bool]] = [
        ("idle_0", dict(breath=0.0), True),
        ("idle_1", dict(breath=0.9, yaw=0.05), True),
        ("tilt_l", dict(head_tilt=0.34, yaw=0.16, pitch=0.05), True),
        ("tilt_r", dict(head_tilt=-0.32, yaw=-0.16, pitch=0.05), True),
        ("wipe_up", dict(head_tilt=-0.10, eye_wipe_l=1.0, eye_wipe_r=1.0, wipe_phase=0.65), True),
        ("wipe_mid", dict(head_tilt=0.12, eye_wipe_l=1.0, eye_wipe_r=1.0, wipe_phase=1.95), True),
        ("wipe_dn", dict(head_tilt=-0.12, eye_wipe_l=1.0, eye_wipe_r=1.0, wipe_phase=3.25), True),
        ("wave_l", dict(yaw=0.12, pitch=0.16, head_tilt=0.15, wave_l=1.0, wave_r=0.45), True),
        ("wave_both", dict(yaw=0.0, pitch=0.20, head_tilt=0.0, wave_l=1.0, wave_r=1.0), True),
        ("wave_r", dict(yaw=-0.12, pitch=0.16, head_tilt=-0.15, wave_l=0.45, wave_r=1.0), True),
        ("turn_60", dict(yaw=1.02), True),
        ("turn_125", dict(yaw=2.05), True),
        ("butt_rub_l", dict(yaw=3.02, pitch=-0.08, abdomen_yaw=0.30, abdomen_pitch=0.16,
                            butt_rub_l=1.0, butt_rub_r=0.85, butt_phase=0.52), True),
        ("butt_rub_mid", dict(yaw=3.02, pitch=-0.08, abdomen_yaw=0.0, abdomen_pitch=0.18,
                              butt_rub_l=0.95, butt_rub_r=0.95, butt_phase=1.57), True),
        ("butt_rub_r", dict(yaw=3.02, pitch=-0.08, abdomen_yaw=-0.30, abdomen_pitch=0.16,
                            butt_rub_l=0.85, butt_rub_r=1.0, butt_phase=2.62), True),
        ("crouch_coil", dict(crouch=1.0, pitch=-0.14), True),
        ("wiggle_l", dict(crouch=0.90, pitch=-0.12, abdomen_yaw=0.44, abdomen_pitch=0.16), True),
        ("wiggle_r", dict(crouch=0.90, pitch=-0.12, abdomen_yaw=-0.44, abdomen_pitch=0.16), True),
        ("leap_up_l", dict(yaw=-0.16, pitch=0.26, body_pos=(0.0, 0.0, 0.28), air_leap=0.85), False),
        ("leap_apex", dict(yaw=-0.06, pitch=0.06, body_pos=(0.0, 0.0, 0.28), air_leap=1.00), False),
        ("leap_dn_l", dict(yaw=-0.14, pitch=-0.22, body_pos=(0.0, 0.0, 0.28), air_leap=0.80), False),
        ("leap_right", dict(yaw=0.36, pitch=0.18, body_pos=(0.0, 0.0, 0.28), air_leap=0.95), False),
        ("land_squash", dict(crouch=0.85, head_tilt=0.10), True),
        ("shy_ball", dict(shy=1.0, pitch=-0.06), True),
        ("shy_peek", dict(shy=0.45, head_tilt=0.24, yaw=0.12), True),
        ("munch_0", dict(pitch=0.10, wave_l=0.25, wave_r=0.25), True),
        ("munch_1", dict(crouch=0.35, head_tilt=-0.10), True),
        ("munch_turn", dict(yaw=-0.34, head_tilt=0.16), True),
    ]
    assert len(specs) == SP3D_FRAME_COUNT
    return specs


# ============================================================================
# 6. Tight-Cropped RGB565A8 C Emitter
# ============================================================================
def tight_crop_rgba(im: Image.Image, alpha_thresh: int = 6, pad: int = 1) -> tuple[Image.Image, int, int]:
    """Crop RGBA image tightly around non-transparent pixels; return (cropped, ofs_x, ofs_y)."""
    arr = np.asarray(im)
    ys, xs = np.where(arr[..., 3] > alpha_thresh)
    if len(xs) == 0:
        return im.crop((0, 0, 2, 2)), 0, 0
    x0 = max(0, int(xs.min()) - pad)
    y0 = max(0, int(ys.min()) - pad)
    x1 = min(im.width, int(xs.max()) + 1 + pad)
    y1 = min(im.height, int(ys.max()) + 1 + pad)
    ofs_x = x0 - (im.width // 2)
    ofs_y = y0 - (im.height // 2)
    return im.crop((x0, y0, x1, y1)), ofs_x, ofs_y


def rgba_to_rgb565a8_bytes(im_rgba: Image.Image) -> bytes:
    arr = np.array(im_rgba.convert("RGBA"), dtype=np.uint16)
    v = ((arr[..., 0] & 0xF8) << 8) | ((arr[..., 1] & 0xFC) << 3) | (arr[..., 2] >> 3)
    rgb_bytes = v.astype("<u2").tobytes()
    a_bytes = arr[..., 3].astype(np.uint8).tobytes()
    return rgb_bytes + a_bytes


def format_dsc_c(sym: str, data: bytes, w: int, h: int) -> str:
    stride = w * 2
    lines = [f"static const uint8_t {sym}_map[] = {{"]
    for i in range(0, len(data), 24):
        chunk = data[i:i + 24]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    lines.append("};")
    lines.append(f"static const lv_image_dsc_t {sym}_dsc = {{")
    lines.append("    .header = {")
    lines.append("        .magic = LV_IMAGE_HEADER_MAGIC,")
    lines.append("        .cf = LV_COLOR_FORMAT_RGB565A8,")
    lines.append("        .flags = 0,")
    lines.append(f"        .w = {w},")
    lines.append(f"        .h = {h},")
    lines.append(f"        .stride = {stride},")
    lines.append("    },")
    lines.append(f"    .data_size = sizeof({sym}_map),")
    lines.append(f"    .data = {sym}_map,")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


# ============================================================================
# 7. Hand-Drawn Colored-Pencil 3D Tarantula Rig & Renderer (V5)
#    (Jumping spider stays 100% on build_jumping_spider_rig_v4 / render_spider_3d_v4)
# ============================================================================
SPECIES_PENCIL: dict[str, dict] = {
    "sling": {
        "scale": 0.70,
        "head_scale": 1.08,
        "abd_scale": (1.02, 1.03, 1.01),
        "abd_pitch_ofs": 0.13,
        "leg_reach": 1.00,
        "leg_thick": 0.96,
        "patella_thick": 1.04,
        "eye_scale": 1.12,
        "chel_scale": 1.06,
        "spin_len": 0.68,
        "has_blush": False,
        "raised_r4": False,
        "eye_rim_strength": 0.44,
        "carapace": hex_rgb(0x9E8B78),
        "carapace_hi": hex_rgb(0xCFC0AE),
        "carapace_dark": hex_rgb(0x5A493B),
        "carapace_rim": hex_rgb(0xDECDB8),
        "carapace_mode": "sling",
        "abdomen": hex_rgb(0x887564),
        "abdomen_2": hex_rgb(0xBBA894),
        "abdomen_3": hex_rgb(0x5E4D3F),
        "abd_mode": "sling",
        "femur": hex_rgb(0x8E7B6A),
        "patella": hex_rgb(0xD8C6B0),
        "tibia": hex_rgb(0x9A8775),
        "metatarsus": hex_rgb(0x8E7B6A),
        "tarsus": hex_rgb(0x746252),
        "band_col": hex_rgb(0xE6D8C6),
        "apricot_col": hex_rgb(0xC6B29C),
        "palp": hex_rgb(0x988573),
        "chelicera": hex_rgb(0x9C8976),
        "fur_hi": hex_rgb(0xE8DEC8),
        "fur_lo": hex_rgb(0x524236),
        "rim_tint": hex_rgb(0xEDE2D4),
        "blush": hex_rgb(0xEE9088),
        "pencil_ink": hex_rgb(0x3D2E23),
        "leg_style": "sling",
    },
    "juv_pinktoe": {
        "scale": 0.81,
        "head_scale": 1.04,
        "abd_scale": (1.03, 1.04, 1.02),
        "abd_pitch_ofs": 0.14,
        "leg_reach": 1.08,
        "leg_thick": 0.94,
        "patella_thick": 1.02,
        "eye_scale": 1.08,
        "chel_scale": 1.06,
        "spin_len": 0.68,
        "has_blush": True,
        "raised_r4": True,
        "eye_rim_strength": 0.22,
        "carapace": hex_rgb(0x7EB4BA),
        "carapace_hi": hex_rgb(0xBEDEE0),
        "carapace_dark": hex_rgb(0x505E84),
        "carapace_rim": hex_rgb(0x9EA8CE),
        "carapace_mode": "pinktoe",
        "abdomen": hex_rgb(0x7876B8),
        "abdomen_2": hex_rgb(0xE0A2C8),
        "abdomen_3": hex_rgb(0x88BED2),
        "abd_mode": "pinktoe",
        "femur": hex_rgb(0x78AEB8),
        "patella": hex_rgb(0x9490CA),
        "tibia": hex_rgb(0x80A8C4),
        "metatarsus": hex_rgb(0x8E8EC8),
        "tarsus": hex_rgb(0xF0A0B6),
        "band_col": hex_rgb(0xB8D8E2),
        "apricot_col": hex_rgb(0xB4A4D8),
        "palp": hex_rgb(0x86AAC4),
        "chelicera": hex_rgb(0x7EB2BC),
        "fur_hi": hex_rgb(0xECE6F4),
        "fur_lo": hex_rgb(0x4E4A7E),
        "rim_tint": hex_rgb(0xF0E4F0),
        "blush": hex_rgb(0xF27680),
        "pencil_ink": hex_rgb(0x4A3E60),
        "leg_style": "pinktoe",
    },
    "juv_redknee": {
        "scale": 0.81,
        "head_scale": 1.04,
        "abd_scale": (1.05, 1.06, 1.03),
        "abd_pitch_ofs": 0.11,
        "leg_reach": 1.04,
        "leg_thick": 0.98,
        "patella_thick": 1.05,
        "eye_scale": 1.08,
        "chel_scale": 1.08,
        "spin_len": 0.66,
        "has_blush": False,
        "raised_r4": False,
        "eye_rim_strength": 0.54,
        "carapace": hex_rgb(0x34231A),
        "carapace_hi": hex_rgb(0x644331),
        "carapace_dark": hex_rgb(0x1A100B),
        "carapace_rim": hex_rgb(0xE4B26E),
        "carapace_mode": "redknee",
        "abdomen": hex_rgb(0x342218),
        "abdomen_2": hex_rgb(0x8E502B),
        "abdomen_3": hex_rgb(0xC68248),
        "abd_mode": "redknee",
        "femur": hex_rgb(0x2E1F17),
        "patella": hex_rgb(0xEC6626),
        "tibia": hex_rgb(0x302018),
        "metatarsus": hex_rgb(0x322219),
        "tarsus": hex_rgb(0x38271E),
        "band_col": hex_rgb(0xF2D4A6),
        "apricot_col": hex_rgb(0xE27232),
        "palp": hex_rgb(0x34231A),
        "chelicera": hex_rgb(0x3A281F),
        "fur_hi": hex_rgb(0xCE9864),
        "fur_lo": hex_rgb(0x180F0A),
        "rim_tint": hex_rgb(0xE8CCA0),
        "blush": hex_rgb(0xEC927E),
        "pencil_ink": hex_rgb(0x241610),
        "leg_style": "redknee",
    },
    "juv_gbb": {
        "scale": 0.81,
        "head_scale": 1.02,
        "abd_scale": (1.03, 1.03, 1.02),
        "abd_pitch_ofs": 0.14,
        "leg_reach": 1.08,
        "leg_thick": 0.92,
        "patella_thick": 1.02,
        "eye_scale": 1.08,
        "chel_scale": 1.04,
        "spin_len": 0.66,
        "has_blush": False,
        "raised_r4": False,
        "eye_rim_strength": 0.42,
        "carapace": hex_rgb(0x32867E),
        "carapace_hi": hex_rgb(0x64BCB4),
        "carapace_dark": hex_rgb(0x144A46),
        "carapace_rim": hex_rgb(0xDE9048),
        "carapace_mode": "gbb",
        "abdomen": hex_rgb(0xE66A1A),
        "abdomen_2": hex_rgb(0x883A12),
        "abdomen_3": hex_rgb(0xFCA442),
        "abd_mode": "gbb",
        "femur": hex_rgb(0x2252A4),
        "patella": hex_rgb(0x2E64BC),
        "tibia": hex_rgb(0x204EA0),
        "metatarsus": hex_rgb(0x1C4694),
        "tarsus": hex_rgb(0x183E88),
        "band_col": hex_rgb(0x74ACF0),
        "apricot_col": hex_rgb(0x427AD4),
        "palp": hex_rgb(0x285CB0),
        "chelicera": hex_rgb(0x40928A),
        "fur_hi": hex_rgb(0x8CBCE8),
        "fur_lo": hex_rgb(0x102458),
        "rim_tint": hex_rgb(0xBED8F4),
        "blush": hex_rgb(0xEE947C),
        "pencil_ink": hex_rgb(0x14264E),
        "leg_style": "gbb",
    },
    "adult_pinktoe": {
        "scale": 1.00,
        "head_scale": 1.02,
        "abd_scale": (1.06, 1.06, 1.04),
        "abd_pitch_ofs": 0.14,
        "leg_reach": 1.12,
        "leg_thick": 0.92,
        "patella_thick": 1.02,
        "eye_scale": 1.06,
        "chel_scale": 1.10,
        "spin_len": 0.66,
        "has_blush": True,
        "raised_r4": True,
        "eye_rim_strength": 0.24,
        "carapace": hex_rgb(0x80B4BA),
        "carapace_hi": hex_rgb(0xBEDCDC),
        "carapace_dark": hex_rgb(0x525E84),
        "carapace_rim": hex_rgb(0x9E96C6),
        "carapace_mode": "pinktoe",
        "abdomen": hex_rgb(0x827CB8),
        "abdomen_2": hex_rgb(0xE6A6C6),
        "abdomen_3": hex_rgb(0x8AC0D2),
        "abd_mode": "pinktoe",
        "femur": hex_rgb(0x84B6BC),
        "patella": hex_rgb(0xA498CC),
        "tibia": hex_rgb(0x88B2BE),
        "metatarsus": hex_rgb(0x9C94C6),
        "tarsus": hex_rgb(0xF2A0B6),
        "band_col": hex_rgb(0xC2DCE4),
        "apricot_col": hex_rgb(0xB6A6D6),
        "palp": hex_rgb(0x8EB4C4),
        "chelicera": hex_rgb(0x8ABCC0),
        "fur_hi": hex_rgb(0xF0E4EE),
        "fur_lo": hex_rgb(0x524A7E),
        "rim_tint": hex_rgb(0xF4E8F0),
        "blush": hex_rgb(0xF47680),
        "pencil_ink": hex_rgb(0x504062),
        "leg_style": "pinktoe",
    },
    "adult_redknee": {
        "scale": 1.00,
        "head_scale": 1.04,
        "abd_scale": (1.08, 1.07, 1.04),
        "abd_pitch_ofs": 0.12,
        "leg_reach": 1.09,
        "leg_thick": 0.98,
        "patella_thick": 1.06,
        "eye_scale": 1.06,
        "chel_scale": 1.12,
        "spin_len": 0.66,
        "has_blush": False,
        "raised_r4": False,
        "eye_rim_strength": 0.58,
        "carapace": hex_rgb(0x261A13),
        "carapace_hi": hex_rgb(0x543828),
        "carapace_dark": hex_rgb(0x140C08),
        "carapace_rim": hex_rgb(0xE4AE66),
        "carapace_mode": "redknee",
        "abdomen": hex_rgb(0x2B1C14),
        "abdomen_2": hex_rgb(0x884C28),
        "abdomen_3": hex_rgb(0xC48046),
        "abd_mode": "redknee",
        "femur": hex_rgb(0x251812),
        "patella": hex_rgb(0xEB5E22),
        "tibia": hex_rgb(0x271913),
        "metatarsus": hex_rgb(0x271913),
        "tarsus": hex_rgb(0x2E1E17),
        "band_col": hex_rgb(0xF2D4A6),
        "apricot_col": hex_rgb(0xDF6C2C),
        "palp": hex_rgb(0x2C1D16),
        "chelicera": hex_rgb(0x32221A),
        "fur_hi": hex_rgb(0xC89460),
        "fur_lo": hex_rgb(0x140C08),
        "rim_tint": hex_rgb(0xE4C498),
        "blush": hex_rgb(0xEC907C),
        "pencil_ink": hex_rgb(0x20140E),
        "leg_style": "redknee",
    },
    "adult_gbb": {
        "scale": 1.00,
        "head_scale": 1.02,
        "abd_scale": (1.06, 1.05, 1.03),
        "abd_pitch_ofs": 0.14,
        "leg_reach": 1.13,
        "leg_thick": 0.91,
        "patella_thick": 1.02,
        "eye_scale": 1.06,
        "chel_scale": 1.06,
        "spin_len": 0.66,
        "has_blush": False,
        "raised_r4": False,
        "eye_rim_strength": 0.46,
        "carapace": hex_rgb(0x288078),
        "carapace_hi": hex_rgb(0x52B2A8),
        "carapace_dark": hex_rgb(0x10403E),
        "carapace_rim": hex_rgb(0xDC8840),
        "carapace_mode": "gbb",
        "abdomen": hex_rgb(0xDE5C10),
        "abdomen_2": hex_rgb(0x78300C),
        "abdomen_3": hex_rgb(0xFA9836),
        "abd_mode": "gbb",
        "femur": hex_rgb(0x1A489C),
        "patella": hex_rgb(0x265AB6),
        "tibia": hex_rgb(0x184698),
        "metatarsus": hex_rgb(0x16408E),
        "tarsus": hex_rgb(0x143880),
        "band_col": hex_rgb(0x6CA4EC),
        "apricot_col": hex_rgb(0x3A74CE),
        "palp": hex_rgb(0x2052AA),
        "chelicera": hex_rgb(0x3A8E88),
        "fur_hi": hex_rgb(0x80B4EC),
        "fur_lo": hex_rgb(0x0E204E),
        "rim_tint": hex_rgb(0xB8D4F4),
        "blush": hex_rgb(0xEE947C),
        "pencil_ink": hex_rgb(0x102248),
        "leg_style": "gbb",
    },
}


def build_tarantula_pencil_rig(
    species: str = "adult_redknee",
    yaw: float = 0.0,
    pitch: float = 0.0,
    roll: float = 0.0,
    body_pos: tuple[float, float, float] = (0.0, 0.0, 0.25),
    abdomen_yaw: float = 0.0,
    abdomen_pitch: float = 0.0,
    breath: float = 0.0,
    walk_phase: float = 0.0,
    walk_amp: float = 0.0,
    groom_l: float = 0.0,
    groom_r: float = 0.0,
    butt_rub_l: float = 0.0,
    butt_rub_r: float = 0.0,
    butt_phase: float = 0.0,
    shy: float = 0.0,
    molt_flex: float = 0.0,
    threat_rear: float = 0.0,
    hold_bolus: float = 0.0,
    facing_base: float = -2.28,
) -> tuple[list[Prim], list[np.ndarray], np.ndarray]:
    """Build anatomical 3D colored-pencil tarantula rig matching the hand-drawn masters."""
    sp = SPECIES_PENCIL[species]
    sc = sp["scale"]
    hsc = sp["head_scale"]
    ax, ay, az = sp["abd_scale"]
    l_reach = sp["leg_reach"]
    l_thick = sp["leg_thick"]
    prims: list[Prim] = []
    bid = 1

    R_body = rot_z(facing_base + yaw) @ rot_y(-(pitch + 0.34 * threat_rear)) @ rot_x(roll)
    body_o = np.array(body_pos, dtype=np.float32) * max(0.84, sc)
    if threat_rear > 0.01:
        body_o[2] += 0.11 * threat_rear * sc
    if abs(roll) > 0.1:
        roll_f = min(1.0, abs(roll) / math.pi)
        body_o[2] = body_o[2] * (1.0 - 0.12 * roll_f) + 0.07 * sc * roll_f

    def to_world(p_local: tuple[float, float, float]) -> np.ndarray:
        return body_o + R_body @ (np.array(p_local, dtype=np.float32) * sc)

    # 1. Plump velvety oval abdomen (positioned cleanly BEHIND the rounded posterior carapace arc)
    R_abd = R_body @ rot_z(abdomen_yaw) @ rot_y(-(abdomen_pitch + sp["abd_pitch_ofs"]))
    abd_z_lift = 0.192 + 0.020 * breath + 0.04 * max(0.0, sp["abd_pitch_ofs"] - 0.10)
    abd_origin = to_world((-0.56 * (0.96 + 0.04 * ax), 0.0, abd_z_lift))
    abd_rx = (0.44 * ax + 0.018 * breath) * sc
    abd_ry = (0.40 * ay + 0.015 * breath) * sc
    abd_rz = (0.37 * az + 0.015 * breath) * sc
    prims.append(Prim(
        kind="ellipsoid", part="abdomen", bone_id=bid,
        origin=abd_origin, R=R_abd, dims=(abd_rx, abd_ry, abd_rz),
        color=sp["abdomen"], color2=sp["abdomen_2"], color3=sp["abdomen_3"],
        fur_len=0.046 * sc, fur_count=1350,
        fur_tint=sp["fur_hi"], fur_comb=(-0.92, 0.0, 0.10), fur_spiky=0.14,
        dorsal_guard=True,
    ))
    bid += 1

    # 1b. Shaded narrow pedicel waist connector between carapace and abdomen
    prims.append(Prim(
        kind="ellipsoid", part="pedicel", bone_id=bid,
        origin=to_world((-0.18, 0.0, 0.105)), R=R_body,
        dims=(0.085 * sc, 0.115 * sc, 0.082 * sc),
        color=sp["carapace_dark"], color2=sp["fur_lo"],
        fur_len=0.018 * sc, fur_count=26, fur_tint=sp["fur_lo"],
    ))
    bid += 1

    # 2. Short, soft tucked furry spinnerets (never a stiff spike)
    s_len = sp["spin_len"]
    flick = 0.22 * math.sin(butt_phase * 2.5) * max(butt_rub_l, butt_rub_r)
    for side in (-1.0, 1.0):
        sp_p0 = abd_origin + R_abd @ (np.array([-0.38 * ax, side * 0.090 * ay, -0.06 * az], dtype=np.float32) * sc)
        dir1 = R_abd @ np.array([-0.88, side * (0.24 + flick), 0.26 + 0.16 * max(butt_rub_l, butt_rub_r)], dtype=np.float32)
        L1 = 0.084 * s_len * sc
        prims.append(Prim(
            kind="capsule", part="spinneret", bone_id=bid,
            origin=sp_p0, R=basis_from_x(dir1, R_abd[:, 2]),
            dims=(L1, 0.034 * sc, 0.022 * sc),
            color=sp["abdomen"], color2=sp["abdomen_2"],
            fur_len=0.020 * sc, fur_count=22, fur_tint=sp["fur_hi"],
            bulge=0.08, joint_pinch=0.06,
        ))
        bid += 1

    # 3. Sculpted domed shield carapace (level, unburied rounded posterior arc clearly visible in front of abdomen!)
    R_car = R_body @ rot_y(0.02)
    car_origin = to_world((0.16, 0.0, 0.148))
    prims.append(Prim(
        kind="ellipsoid", part="carapace", bone_id=bid,
        origin=car_origin, R=R_car,
        dims=(0.325 * hsc * sc, 0.335 * hsc * sc, 0.202 * hsc * sc),
        color=sp["carapace"], color2=sp["carapace_rim"], color3=sp["carapace_hi"],
        fur_len=0.028 * sc, fur_count=340 if sp["carapace_mode"] == "pinktoe" else 220,
        fur_tint=sp["fur_hi"], fur_comb=(-0.82, 0.0, 0.16), fur_spiky=0.08,
        dorsal_guard=True,
    ))
    bid += 1

    # 4. Crisp, well-spaced glossy onyx bead eyes perched on the rounded front brow
    esc = sp["eye_scale"]
    for side in (1.0, -1.0):
        prims.append(Prim(
            kind="ellipsoid", part="eye", bone_id=bid,
            origin=to_world((0.382 * hsc, side * 0.064 * hsc, 0.244 * hsc)), R=R_body,
            dims=(0.056 * esc * sc, 0.054 * esc * sc, 0.056 * esc * sc),
            color=(0.03, 0.025, 0.024), fur_len=0.0, fur_count=0,
        ))
        bid += 1

    # 5. Two big plush downward-curving furry chelicerae right under the eyes
    csc = sp["chel_scale"]
    for side in (-1.0, 1.0):
        ch_p0 = to_world((0.376 * hsc, side * 0.082 * hsc, 0.120 * hsc))
        ch_dir = R_body @ np.array([0.46, side * 0.03, -0.89], dtype=np.float32)
        prims.append(Prim(
            kind="capsule", part="chelicera", bone_id=bid,
            origin=ch_p0, R=basis_from_x(ch_dir, R_body[:, 2]),
            dims=(0.165 * csc * sc, 0.088 * csc * sc, 0.074 * csc * sc),
            color=sp["chelicera"], color2=sp["carapace_hi"], color3=sp["carapace_dark"],
            fur_len=0.026 * sc, fur_count=68,
            fur_tint=sp["fur_hi"], fur_comb=(0.86, side * 0.05, -0.16), fur_spiky=0.08,
            bulge=0.14, joint_pinch=0.04,
        ))
        bid += 1

    # 6. White silk prey bolus (only when hold_bolus > 0.05)
    if hold_bolus > 0.05:
        prims.append(Prim(
            kind="ellipsoid", part="bolus", bone_id=bid,
            origin=to_world((0.56 * hsc, 0.0, -0.08)), R=R_body,
            dims=(0.105 * hold_bolus * sc, 0.115 * hold_bolus * sc, 0.095 * hold_bolus * sc),
            color=hex_rgb(0xF4EFE6), color2=hex_rgb(0xDCD2C2),
            fur_len=0.010 * sc, fur_count=20, fur_tint=hex_rgb(0xFAF6EE),
        ))
        bid += 1

    # 7. Two distinct, slender, forward-arching 4-segment pedipalps framing the chelicerae
    for idx_p, side in enumerate((1.0, -1.0)):
        g = groom_l if side > 0 else groom_r
        p_hip = to_world((0.31 * hsc, side * 0.175 * hsc, 0.04))
        if g > 0.01:
            rub_w = math.sin(walk_phase * 2.2 + idx_p * 1.6)
            p_tip = to_world((
                0.52 + 0.05 * rub_w,
                side * (0.14 - 0.04 * g),
                0.10 + 0.16 * g + 0.04 * rub_w * g,
            ))
            pole = R_body @ np.array([0.2, side * 0.5, 1.0], dtype=np.float32)
        elif hold_bolus > 0.05:
            p_tip = to_world((0.54, side * 0.13, -0.08 + 0.03 * math.sin(walk_phase * 2.0 + idx_p)))
            pole = R_body @ np.array([0.3, side * 0.5, 0.9], dtype=np.float32)
        elif threat_rear > 0.05:
            p_tip = to_world((0.60, side * 0.28, 0.30 * threat_rear))
            pole = R_body @ np.array([0.2, side * 0.4, 1.0], dtype=np.float32)
        else:
            curl = 1.0 - 0.34 * shy
            p_tip = to_world((
                0.60 * l_reach * curl,
                side * (0.25 * l_reach * curl),
                -0.24 + 0.12 * shy + 0.10 * molt_flex,
            ))
            if abs(roll) < 0.4 and molt_flex < 0.05:
                p_tip[2] = max(0.040 * sc, p_tip[2])
            pole = R_body @ np.array([0.25, side * 0.35, 1.15], dtype=np.float32)

        p_knee = solve_2bone_ik(p_hip, p_tip, 0.27 * l_reach * sc, 0.30 * l_reach * sc, pole)
        p_pat = p_knee + (p_tip - p_knee) * 0.34 + normalize(pole) * (0.025 * sc)
        p_ank = p_knee + (p_tip - p_knee) * 0.72 + normalize(pole) * (0.012 * sc)
        palp_tip_col = sp["tarsus"] if "pinktoe" in species else sp["palp"]
        for a, b, r0, r1, col, seg_name in [
            (p_hip, p_knee, 0.052 * l_thick * sc, 0.056 * l_thick * sc, sp["femur"],    "femur"),
            (p_knee, p_pat, 0.056 * l_thick * sc, 0.050 * l_thick * sc, sp["patella"],  "patella"),
            (p_pat, p_ank,  0.049 * l_thick * sc, 0.041 * l_thick * sc, sp["tibia"],    "tibia"),
            (p_ank, p_tip,  0.040 * l_thick * sc, 0.031 * l_thick * sc, palp_tip_col,   "tarsus"),
        ]:
            v = b - a
            prims.append(Prim(
                kind="capsule", part=f"palp_{seg_name}", bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=col, color2=sp["band_col"], color3=sp["apricot_col"],
                fur_len=0.032 * sc, fur_count=48,
                fur_tint=sp["fur_hi"], fur_comb=(0.84, 0.0, 0.12), fur_spiky=0.18,
                bulge=0.07, joint_pinch=0.09,
            ))
            bid += 1

    # 8. Eight wide-sprawling, high-kneed, gracefully tapered hairy legs
    # All 8 coxae attach cleanly to the cephalothorax IN FRONT of the pedicel waist (zero abdomen clipping!)
    leg_defs = [
        # (hip_local,           rest_foot_local,      l1,   l2,   gait_ofs, is_front)
        (( 0.26,  0.22, 0.04), ( 0.85,  0.56, -0.25), 0.49, 0.59, 0.0,      True),   # 0: L1
        (( 0.15,  0.27, 0.03), ( 0.38,  0.98, -0.25), 0.49, 0.59, math.pi,  False),  # 1: L2
        (( 0.03,  0.28, 0.03), (-0.24,  0.96, -0.25), 0.50, 0.59, 0.0,      False),  # 2: L3
        ((-0.07,  0.24, 0.04), (-0.76,  0.78, -0.25), 0.52, 0.62, math.pi,  False),  # 3: L4 (screen upper-right)
        (( 0.26, -0.22, 0.04), ( 0.85, -0.56, -0.25), 0.49, 0.59, math.pi,  True),   # 4: R1
        (( 0.15, -0.27, 0.03), ( 0.38, -0.98, -0.25), 0.49, 0.59, 0.0,      False),  # 5: R2
        (( 0.03, -0.28, 0.03), (-0.24, -0.96, -0.25), 0.50, 0.59, math.pi,  False),  # 6: R3
        ((-0.07, -0.24, 0.04), (-0.76, -0.78, -0.25), 0.52, 0.62, 0.0,      False),  # 7: R4 (screen upper-back)
    ]

    abd_radii_v = np.array([abd_rx, abd_ry, abd_rz], dtype=np.float32)

    def push_outside_abdomen(pt_w: np.ndarray, side_s: float, min_scale: float = 1.22) -> np.ndarray:
        """Guarantee leg joints clear the abdomen ellipsoid laterally (zero abdomen-side clipping)."""
        p_a = R_abd.T @ (pt_w - abd_origin)
        q = p_a / np.maximum(abd_radii_v, 1e-4)
        d = float(np.linalg.norm(q))
        if d < min_scale:
            # Push primarily outward along the leg's side (+/- y_abd) and gently upward
            push_dir = np.array([q[0] * 0.25, side_s * max(0.75, abs(float(q[1])) + 0.55), max(0.18, float(q[2]) * 0.35)], dtype=np.float32)
            push_dir = normalize(push_dir)
            # Advance along push_dir until normalized ellipsoid distance >= min_scale
            q_new = q.copy()
            for _ in range(12):
                if float(np.linalg.norm(q_new)) >= min_scale:
                    break
                q_new = q_new + push_dir * 0.08
            return abd_origin + R_abd @ (q_new * abd_radii_v)
        return pt_w

    foot_positions: list[np.ndarray] = []
    is_calm_idle = (
        walk_amp < 0.05 and shy < 0.05 and threat_rear < 0.05
        and abs(roll) < 0.1 and butt_rub_l < 0.05 and butt_rub_r < 0.05
        and groom_l < 0.05 and groom_r < 0.05 and hold_bolus < 0.05
    )

    for li, (hip_l, rest_l, l1, l2, g_ofs, is_front) in enumerate(leg_defs):
        side = 1.0 if li < 4 else -1.0
        is_hind = li in (3, 7)
        is_mid_hind = li in (2, 6)
        hip_w = to_world((hip_l[0] * hsc, hip_l[1] * hsc, hip_l[2]))

        ph = walk_phase + g_ofs
        swing = max(0.0, math.sin(ph)) * walk_amp
        stride = math.cos(ph) * 0.17 * walk_amp

        rx, ry, rz = rest_l[0] * l_reach, rest_l[1] * l_reach, rest_l[2]
        curl_k = 1.0 - 0.35 * shy
        fx_l, fy_l, fz_l = rx * curl_k + stride, ry * curl_k, rz + 0.06 * shy

        g_act = (groom_l if side > 0 else groom_r) if is_front else 0.0
        br_act = (butt_rub_l if side > 0 else butt_rub_r) if is_hind else 0.0
        if is_hind:
            # Strong outward lateral pole keeps hind femur & knee cleanly outside the abdomen flank!
            pole_l = np.array([-0.04, side * 0.96, 0.98], dtype=np.float32)
        elif is_mid_hind:
            pole_l = np.array([-0.02, side * 0.68, 1.12], dtype=np.float32)
        else:
            pole_l = np.array([rx * 0.14, side * 0.38, 1.24], dtype=np.float32)

        if br_act > 0.01:
            stroke = math.sin(butt_phase * 2.4 + (0.0 if side > 0 else math.pi))
            abd_target_l = np.array([
                (-0.18 - 0.13 * stroke) * ax,
                side * (0.37 - 0.08 * stroke) * ay,
                (0.38 + 0.14 * stroke) * az,
            ], dtype=np.float32) * sc
            rub_w = abd_origin + R_abd @ abd_target_l
            rest_w = to_world((rx, ry, rz))
            rest_w[2] = 0.042 * sc
            foot_w = rest_w * (1.0 - br_act) + rub_w * br_act
            pole_l = np.array([-0.32, side * 1.12, 0.92], dtype=np.float32)
        elif g_act > 0.01:
            wave = math.sin(walk_phase * 2.2 + (0.0 if side > 0 else 1.8))
            fx_l = rx * (1.0 - 0.42 * g_act) + 0.14 * g_act
            fy_l = ry * (1.0 - 0.56 * g_act)
            fz_l = rz * (1.0 - g_act) + (0.28 + 0.09 * wave) * g_act
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.042 * sc, foot_w[2])
        elif is_front and threat_rear > 0.01:
            fx_l = rx + 0.10 * threat_rear
            fy_l = ry * (1.0 - 0.10 * threat_rear)
            fz_l = rz + 0.68 * threat_rear
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = max(0.042 * sc, foot_w[2])
        elif abs(roll) > 0.35:
            flex = 0.5 + 0.5 * math.sin(walk_phase * 1.4 + li * 0.85)
            curl_m = 0.72 + 0.18 * flex * molt_flex
            foot_w = to_world((rx * curl_m, ry * curl_m, rz * 0.82 - 0.16 * flex))
        elif sp["raised_r4"] and li == 3 and is_calm_idle and abs(yaw) < 0.2:
            # Playful lifted pink hind toe arcing cleanly OUTSIDE the abdomen (zero clipping!)
            foot_w = to_world((rx * 0.98, ry * 1.08, 0.16 + 0.03 * breath))
            pole_l = np.array([0.0, side * 1.06, 0.90], dtype=np.float32)
        else:
            foot_w = to_world((fx_l, fy_l, fz_l))
            foot_w[2] = (0.042 + 0.22 * swing) * sc

        foot_positions.append(foot_w)

        pole_w = normalize(R_body @ pole_l)
        knee_w = solve_2bone_ik(hip_w, foot_w, l1 * l_reach * sc, l2 * l_reach * sc, pole_w)
        knee_w = push_outside_abdomen(knee_w, side, min_scale=1.24)
        # Also verify femur midpoint stays clear of abdomen flank
        fem_mid = 0.5 * (hip_w + knee_w)
        fem_mid_clean = push_outside_abdomen(fem_mid, side, min_scale=1.18)
        if float(np.linalg.norm(fem_mid_clean - fem_mid)) > 1e-4:
            knee_w = knee_w + (fem_mid_clean - fem_mid) * 1.65

        # Graceful curved knee-patella-tibia-metatarsus-tarsus chain
        pat_end_w = knee_w + (foot_w - knee_w) * 0.26 + pole_w * (0.048 * sc)
        pat_end_w = push_outside_abdomen(pat_end_w, side, min_scale=1.20)
        meta_start_w = knee_w + (foot_w - knee_w) * 0.58 + pole_w * (0.040 * sc)
        if br_act < 0.25:
            meta_start_w = push_outside_abdomen(meta_start_w, side, min_scale=1.15)
        ankle_w = knee_w + (foot_w - knee_w) * 0.82 + pole_w * (0.016 * sc)

        ptk = sp["patella_thick"]
        podites = [
            (hip_w,        knee_w,       0.068 * l_thick * sc,       0.074 * l_thick * sc,       sp["femur"],      "leg_femur",      68),
            (knee_w,       pat_end_w,    0.074 * l_thick * ptk * sc, 0.066 * l_thick * ptk * sc, sp["patella"],    "leg_patella",    58),
            (pat_end_w,    meta_start_w, 0.064 * l_thick * sc,       0.052 * l_thick * sc,       sp["tibia"],      "leg_tibia",      64),
            (meta_start_w, ankle_w,      0.050 * l_thick * sc,       0.041 * l_thick * sc,       sp["metatarsus"], "leg_metatarsus", 50),
            (ankle_w,      foot_w,       0.040 * l_thick * sc,       0.033 * l_thick * sc,       sp["tarsus"],     "leg_tarsus",     38),
        ]
        for a, b, r0, r1, col, p_name, hcnt in podites:
            v = b - a
            prims.append(Prim(
                kind="capsule", part=p_name, bone_id=bid,
                origin=a, R=basis_from_x(v, R_body[:, 2]),
                dims=(max(0.02, float(np.linalg.norm(v))), r0, r1),
                color=col, color2=sp["band_col"], color3=sp["apricot_col"],
                fur_len=0.034 * sc, fur_count=hcnt,
                fur_tint=sp["fur_hi"], fur_comb=(0.82, 0.0, 0.10), fur_spiky=0.20,
                bulge=0.07 if p_name != "leg_tarsus" else 0.10,
                joint_pinch=0.10 if p_name != "leg_tarsus" else 0.06,
            ))
            bid += 1

    return prims, foot_positions, body_o


def eval_tarantula_pencil_surface(
    p: Prim,
    sp: dict,
    pl_norm: np.ndarray,
    u_s: np.ndarray | None = None,
) -> tuple[np.ndarray, np.ndarray]:
    """Evaluate hand-drawn colored-pencil pigment, anatomical markings & pencil grooves."""
    n = pl_norm.shape[0]
    c1 = np.array(p.color, dtype=np.float32)
    base_c = np.broadcast_to(c1, (n, 3)).copy()
    groove = np.zeros(n, dtype=np.float32)
    px, py, pz = pl_norm[:, 0], pl_norm[:, 1], pl_norm[:, 2]

    if p.part == "abdomen":
        amode = sp["abd_mode"]
        # Fine non-periodic fur micro-variation (NO coarse watermelon stripes!)
        ang = np.arctan2(py, pz + 0.42)
        fine1 = 0.5 + 0.5 * np.sin(ang * 74.0 + px * 11.3 + py * 17.7)
        fine2 = 0.5 + 0.5 * np.cos(ang * 118.0 - px * 15.1 + pz * 13.9)
        fine_fur = fine1 * 0.55 + fine2 * 0.45
        dorsal = np.clip(pz * 0.72 + 0.34, 0.0, 1.0)

        if amode == "pinktoe":
            # Soft dreamy swirled pastel violet + cotton-candy rose + robin-egg aqua clouds
            c_rose = np.array(sp["abdomen_2"], dtype=np.float32)
            c_aqua = np.array(sp["abdomen_3"], dtype=np.float32)
            c_deep = np.array(sp["fur_lo"], dtype=np.float32)
            w_rose = np.clip(0.5 + 0.5 * np.sin(px * 3.1 + py * 2.9 + 0.45 * fine1), 0.0, 1.0) ** 1.15 * 0.62
            w_aqua = np.clip(0.5 + 0.5 * np.cos(px * 2.7 - py * 3.5 + pz * 2.0 + 0.40 * fine2), 0.0, 1.0) * 0.44
            w_deep = (1.0 - fine_fur) * 0.20 + np.clip(-pz * 0.45, 0.0, 0.32)
            base_c = base_c * (1.0 - w_rose[:, None]) + c_rose[None, :] * w_rose[:, None]
            base_c = base_c * (1.0 - w_aqua[:, None]) + c_aqua[None, :] * w_aqua[:, None]
            base_c = base_c * (1.0 - w_deep[:, None]) + c_deep[None, :] * w_deep[:, None]
        elif amode == "redknee":
            # Deep velvety espresso-brown undercoat with subtle warm bronze-copper sheen (fine guard hairs add copper glow)
            c_rust = np.array(sp["abdomen_2"], dtype=np.float32)
            c_gold = np.array(sp["abdomen_3"], dtype=np.float32)
            rust_w = np.clip((0.22 + 0.38 * dorsal) * (0.45 + 0.55 * fine_fur), 0.0, 0.56)
            gold_w = np.clip((fine1 * fine2) * dorsal * 0.24, 0.0, 0.26)
            base_c = base_c * (1.0 - rust_w[:, None]) + c_rust[None, :] * rust_w[:, None]
            base_c = base_c * (1.0 - gold_w[:, None]) + c_gold[None, :] * gold_w[:, None]
        elif amode == "gbb":
            # Glowing tangerine-orange velvet with soft russet dorsal spots & golden top highlight
            c_dark = np.array(sp["abdomen_2"], dtype=np.float32)
            c_gold = np.array(sp["abdomen_3"], dtype=np.float32)
            mottle = (
                np.exp(-(((px - 0.14) / 0.18) ** 2 + ((py - 0.14) / 0.16) ** 2)) * 0.44
                + np.exp(-(((px + 0.12) / 0.22) ** 2 + ((py + 0.16) / 0.18) ** 2)) * 0.36
                + np.exp(-(((px - 0.02) / 0.16) ** 2 + ((py + 0.24) / 0.16) ** 2)) * 0.26
            ) * np.clip(pz + 0.18, 0.0, 1.0)
            base_c = base_c * (1.0 - mottle[:, None]) + c_dark[None, :] * mottle[:, None]
            gold_w = np.clip(dorsal * (0.42 + 0.28 * fine_fur), 0.0, 0.68) * (1.0 - mottle * 0.85)
            base_c = base_c * (1.0 - gold_w[:, None]) + c_gold[None, :] * gold_w[:, None]
        else:
            # Sling: soft velvety taupe-mushroom with subtle oatmeal dorsal highlight
            c_hi = np.array(sp["abdomen_2"], dtype=np.float32)
            c_lo = np.array(sp["abdomen_3"], dtype=np.float32)
            hi_w = dorsal * (0.24 + 0.24 * fine_fur)
            lo_w = (1.0 - fine_fur) * 0.18
            base_c = base_c * (1.0 - hi_w[:, None]) + c_hi[None, :] * hi_w[:, None]
            base_c = base_c * (1.0 - lo_w[:, None]) + c_lo[None, :] * lo_w[:, None]

        # Ventral pale cream book-lung patches (visible only when rolled upside down in molt frames F25..F27)
        ventral = np.clip((-pz - 0.32) / 0.35, 0.0, 1.0)
        if np.any(ventral > 0.01):
            bl1 = np.exp(-(((px - 0.26) / 0.18) ** 2 + ((np.abs(py) - 0.26) / 0.14) ** 2))
            bl2 = np.exp(-(((px + 0.02) / 0.16) ** 2 + ((np.abs(py) - 0.24) / 0.13) ** 2))
            bl_w = np.clip((bl1 + bl2) * ventral * 0.72, 0.0, 0.78)
            c_lung = np.array([0.88, 0.82, 0.68], dtype=np.float32)
            base_c = base_c * (1.0 - bl_w[:, None]) + c_lung[None, :] * bl_w[:, None]

        # Subtle deep waist-cleft shading at the anterior abdomen pole (tucks cleanly behind carapace rim!)
        waist_sh = np.clip((px - 0.58) / 0.36, 0.0, 1.0) * 0.34
        c_wlo = np.array(sp["fur_lo"], dtype=np.float32)
        base_c = base_c * (1.0 - waist_sh[:, None]) + c_wlo[None, :] * waist_sh[:, None]

        groove = np.clip((1.0 - fine_fur) * 0.09 + waist_sh * 0.65, 0.0, 0.45)

    elif p.part == "carapace":
        cmode = sp["carapace_mode"]
        c_rim = np.array(sp["carapace_rim"], dtype=np.float32)
        c_hi = np.array(sp["carapace_hi"], dtype=np.float32)
        c_dk = np.array(sp["carapace_dark"], dtype=np.float32)

        dx = px + 0.10
        r_fov = np.hypot(dx, py)
        ang = np.arctan2(py, dx)
        dorsal = np.clip(pz * 1.25 + 0.15, 0.0, 1.0)

        fovea = np.exp(-((dx / 0.12) ** 2 + (py / 0.14) ** 2)) * np.clip(pz * 1.4, 0.0, 1.0)
        rad_grooves = (
            (np.maximum(0.0, np.cos(ang * 6.0)) ** 7.0)
            * np.clip((r_fov - 0.14) * 3.5, 0.0, 1.0)
            * np.clip(0.84 - r_fov, 0.0, 1.0)
            * 3.0 * np.clip(pz + 0.10, 0.0, 1.0)
        )
        rad_fibers = 0.5 + 0.5 * np.sin(ang * 52.0 + r_fov * 9.0)

        if cmode == "gbb":
            # Sculpted peacock-teal ridges + deep dark-teal radial grooves + clean copper-gold rim
            ridge_w = np.clip(dorsal * (0.26 + 0.30 * rad_fibers) * np.clip(0.82 - r_fov, 0.0, 1.0), 0.0, 0.52)
            base_c = base_c * (1.0 - ridge_w[:, None]) + c_hi[None, :] * ridge_w[:, None]
            dk_w = np.clip(fovea * 0.65 + rad_grooves * 0.52, 0.0, 0.72)
            base_c = base_c * (1.0 - dk_w[:, None]) + c_dk[None, :] * dk_w[:, None]
            groove = np.clip(fovea * 0.34 + rad_grooves * 0.32, 0.0, 0.46)
        elif cmode == "redknee":
            # Deep velvety espresso dome with subtle bronze sheen
            sheen = np.clip(dorsal * rad_fibers * 0.18 * np.clip(0.72 - r_fov, 0.0, 1.0), 0.0, 0.22)
            base_c = base_c * (1.0 - sheen[:, None]) + c_hi[None, :] * sheen[:, None]
            groove = np.clip(fovea * 0.34 + rad_grooves * 0.18, 0.0, 0.42)
        elif cmode == "pinktoe":
            # Soft fluffy pastel aqua-teal dome blending gently into lilac-lavender posterior rim + dark violet waist shadow
            c_lav = np.array(sp["carapace_rim"], dtype=np.float32)
            lav_w = np.clip((r_fov - 0.36) * 0.85 + (-px * 0.34), 0.0, 0.58) * np.clip(pz + 0.25, 0.0, 1.0)
            hi_w = np.clip(dorsal * rad_fibers * 0.30, 0.0, 0.34)
            base_c = base_c * (1.0 - lav_w[:, None]) + c_lav[None, :] * lav_w[:, None]
            base_c = base_c * (1.0 - hi_w[:, None]) + c_hi[None, :] * hi_w[:, None]
            rear_cleft = np.clip((-px - 0.66) / 0.30, 0.0, 1.0) * 0.38
            base_c = base_c * (1.0 - rear_cleft[:, None]) + c_dk[None, :] * rear_cleft[:, None]
            groove = np.clip(fovea * 0.22 + rad_grooves * 0.16 + (1.0 - rad_fibers) * 0.08 + rear_cleft * 0.55, 0.0, 0.44)
        else:
            hi_w = np.clip(dorsal * rad_fibers * 0.26, 0.0, 0.32)
            base_c = base_c * (1.0 - hi_w[:, None]) + c_hi[None, :] * hi_w[:, None]
            groove = np.clip(fovea * 0.30 + rad_grooves * 0.20, 0.0, 0.40)

        # Complete rounded golden/copper marginal carapace border (wraps visibly all around posterior arc & sides + thin front brow!)
        rad_xy = np.hypot(px, py * 1.02)
        if cmode in ("redknee", "gbb", "sling"):
            front_t = np.clip((px - 0.32) / 0.42, 0.0, 1.0)
            back_t = np.clip((-px - 0.20) / 0.50, 0.0, 1.0)
            rim_start = 0.78 + 0.08 * front_t - 0.05 * back_t
            ring_outer = np.clip((rad_xy - rim_start) / 0.070, 0.0, 1.0) * np.clip((0.99 - rad_xy) / 0.04, 0.35, 1.0)
            eye_clear = 1.0 - np.exp(-(((px - 0.72) / 0.24) ** 2 + (py / 0.32) ** 2)) * np.clip((pz - 0.16) / 0.20, 0.0, 1.0)
            vis_z = np.clip((pz + 0.16) / 0.24, 0.0, 1.0)
            rim_strength_c = 0.94 if cmode == "redknee" else (0.82 if cmode == "gbb" else 0.72)
            rim_w = np.clip(ring_outer * vis_z * eye_clear * rim_strength_c, 0.0, 0.94)
            base_c = base_c * (1.0 - rim_w[:, None]) + c_rim[None, :] * rim_w[:, None]
            rim_seam = np.exp(-(((rad_xy - (rim_start - 0.02)) / 0.026) ** 2)) * vis_z * eye_clear * 0.26
            groove = np.clip(groove + rim_seam, 0.0, 0.48)

        # Generous warm airbrushed rosy cheek blush on BOTH anterior cheeks flanking Pinktoe's eyes!
        if sp["has_blush"]:
            bl_l = np.exp(-(((px - 0.56) / 0.28) ** 2 + ((py - 0.50) / 0.27) ** 2 + ((pz - 0.25) / 0.36) ** 2))
            bl_r = np.exp(-(((px - 0.56) / 0.28) ** 2 + ((py + 0.50) / 0.27) ** 2 + ((pz - 0.25) / 0.36) ** 2))
            bl_w = np.clip((bl_l + bl_r) * 0.96, 0.0, 0.96)
            c_bl = np.array(sp["blush"], dtype=np.float32)
            base_c = base_c * (1.0 - bl_w[:, None]) + c_bl[None, :] * bl_w[:, None]

        # Ventral dark sternum & coxal base shading (visible only during upside-down molt frames F25..F27)
        ventral = np.clip((-pz - 0.22) / 0.28, 0.0, 1.0)
        if np.any(ventral > 0.01):
            c_stern = np.array([0.20, 0.14, 0.11], dtype=np.float32)
            base_c = base_c * (1.0 - ventral[:, None] * 0.82) + c_stern[None, :] * (ventral[:, None] * 0.82)

    elif p.part == "chelicera" and u_s is not None:
        # Plump downward-streaked colored-pencil chelicerae with dark base/tip shading
        ang_c = np.arctan2(py, pz)
        fib = 0.5 + 0.5 * np.sin(ang_c * 18.0 + u_s * 5.0)
        c_hi = np.array(sp["carapace_hi"], dtype=np.float32)
        c_dk = np.array(sp["carapace_dark"], dtype=np.float32)
        hi_w = np.clip((1.0 - u_s * 0.55) * fib * 0.34, 0.0, 0.42)
        dk_w = np.clip(u_s * 0.42, 0.0, 0.45)
        base_c = base_c * (1.0 - hi_w[:, None]) + c_hi[None, :] * hi_w[:, None]
        base_c = base_c * (1.0 - dk_w[:, None]) + c_dk[None, :] * dk_w[:, None]
        groove = (1.0 - fib) * 0.16

    elif (p.part.startswith("leg_") or p.part.startswith("palp_")) and u_s is not None:
        lstyle = sp["leg_style"]
        seg = p.part.split("_", 1)[1]
        c_band = np.array(sp["band_col"], dtype=np.float32)
        c_apr = np.array(sp["apricot_col"], dtype=np.float32)
        c_hi = np.array(sp["fur_hi"], dtype=np.float32)
        c_lo = np.array(sp["fur_lo"], dtype=np.float32)

        ang_l = np.arctan2(py, pz)
        fib = 0.5 + 0.5 * np.sin(ang_l * 16.0 + u_s * 4.5 + p.bone_id * 0.9)
        dorsal = np.clip(pz * 0.65 + 0.35, 0.0, 1.0)

        if lstyle == "redknee":
            # Exact spider_redknee.png segment banding!
            if seg == "femur":
                # Solid velvety dark espresso femur with subtle warm pencil sheen
                w_sheen = dorsal * fib * 0.16
                base_c = base_c * (1.0 - w_sheen[:, None]) + c_hi[None, :] * w_sheen[:, None]
            elif seg == "patella":
                # Iconic fiery vermilion-orange knee transitioning to warm cream-buff distal collar
                cream = np.clip((u_s - 0.66) / 0.16, 0.0, 1.0) * np.clip((0.98 - u_s) / 0.06, 0.0, 1.0) * 0.92
                dark_base = np.clip((0.12 - u_s) / 0.12, 0.0, 1.0) * 0.45
                base_c = base_c * (1.0 - cream[:, None]) + c_band[None, :] * cream[:, None]
                base_c = base_c * (1.0 - dark_base[:, None]) + c_lo[None, :] * dark_base[:, None]
            elif seg == "tibia":
                # Dark espresso proximal 58%, then warm burnt-orange + cream-buff distal ring
                apr = np.exp(-(((u_s - 0.68) / 0.13) ** 2)) * 0.78
                cream = np.exp(-(((u_s - 0.85) / 0.09) ** 2)) * 0.92
                base_c = base_c * (1.0 - apr[:, None]) + c_apr[None, :] * apr[:, None]
                base_c = base_c * (1.0 - cream[:, None]) + c_band[None, :] * cream[:, None]
            elif seg == "metatarsus":
                # Dark espresso with crisp cream-buff distal ankle ring
                cream = np.exp(-(((u_s - 0.84) / 0.10) ** 2)) * 0.88
                base_c = base_c * (1.0 - cream[:, None]) + c_band[None, :] * cream[:, None]
            else:
                # Tarsus: dark espresso paw with subtle pale sheen
                w_sheen = dorsal * fib * 0.14
                base_c = base_c * (1.0 - w_sheen[:, None]) + c_hi[None, :] * w_sheen[:, None]

        elif lstyle == "pinktoe":
            # Soft pastel aqua-teal & lilac-lavender blended colored-pencil segments + sweet pink toes!
            if seg == "tarsus":
                # Crisp pastel collar at ankle leading into lush baby-pink toe pad
                collar = np.clip((0.28 - u_s) / 0.16, 0.0, 1.0) * 0.76
                c_col = np.array(sp["metatarsus"], dtype=np.float32)
                base_c = base_c * (1.0 - collar[:, None]) + c_col[None, :] * collar[:, None]
            else:
                # Blend aqua-teal and lavender pencil streaks smoothly along each segment
                c_other = np.array(sp["patella"] if seg in ("femur", "tibia") else sp["femur"], dtype=np.float32)
                mix_w = np.clip(u_s * 0.45 + fib * 0.25, 0.0, 0.62)
                base_c = base_c * (1.0 - mix_w[:, None]) + c_other[None, :] * mix_w[:, None]
                hi_w = dorsal * fib * 0.24
                base_c = base_c * (1.0 - hi_w[:, None]) + c_band[None, :] * hi_w[:, None]

        elif lstyle == "gbb":
            # Rich cobalt/ultramarine blue with luminous ice-blue longitudinal pencil highlight & indigo shadows
            dorsal_hi = np.clip(dorsal * (0.28 + 0.42 * fib), 0.0, 0.60)
            joint_hi = np.exp(-(((u_s - 0.88) / 0.08) ** 2)) * 0.24
            base_c = base_c * (1.0 - dorsal_hi[:, None]) + c_band[None, :] * dorsal_hi[:, None]
            base_c = base_c * (1.0 - joint_hi[:, None]) + c_apr[None, :] * joint_hi[:, None]
            underside = np.clip((-pz - 0.15) * 0.55, 0.0, 0.45)
            base_c = base_c * (1.0 - underside[:, None]) + c_lo[None, :] * underside[:, None]

        else:
            # Sling: warm mushroom-taupe with pale cream-oatmeal knees & distal bands
            hi_w = dorsal * fib * 0.26 + np.exp(-(((u_s - 0.86) / 0.09) ** 2)) * 0.42
            base_c = base_c * (1.0 - np.clip(hi_w, 0.0, 0.65)[:, None]) + c_band[None, :] * np.clip(hi_w, 0.0, 0.65)[:, None]

        # Longitudinal fiber shading + crisp dark colored-pencil joint creases at segment ends
        j_ring = (
            np.exp(-((u_s / 0.085) ** 2)) * 0.40
            + np.exp(-(((1.0 - u_s) / 0.085) ** 2)) * 0.34
        )
        groove = np.clip((1.0 - fib) * 0.16 + j_ring, 0.0, 0.52)

    return base_c, groove


def render_tarantula_pencil_3d(
    prims: list[Prim],
    foot_positions: list[np.ndarray],
    body_center: np.ndarray,
    species: str,
    out_w: int = 144,
    out_h: int = 132,
    view_w: float = 3.16,
    look_at: tuple[float, float, float] = (0.0, 0.0, 0.23),
    draw_ground_shadow: bool = True,
    ss: int = 2,
    clip_tag: str = "",
) -> Image.Image:
    """Render a 3D tarantula rig with authentic hand-drawn colored-pencil strokes & fluffy leg bristles."""
    sp = SPECIES_PENCIL[species]
    rim_tint = sp["rim_tint"]
    pencil_ink = np.array(sp["pencil_ink"], dtype=np.float32)

    W, H = out_w * ss, out_h * ss
    cam = get_camera(
        W, H,
        elev_deg=38.0,
        dist=6.5,
        look_at=look_at,
        view_w=view_w,
    )

    z_buf = np.full((H, W), 1e9, dtype=np.float32)
    n_buf = np.zeros((H, W, 3), dtype=np.float32)
    col_buf = np.zeros((H, W, 3), dtype=np.float32)
    bone_buf = np.zeros((H, W), dtype=np.int32)
    part_buf = np.zeros((H, W), dtype=np.uint8)
    grain_buf = np.zeros((H, W), dtype=np.float32)
    crease_buf = np.zeros((H, W), dtype=np.float32)
    alpha_buf = np.zeros((H, W), dtype=np.float32)

    L_key = normalize(np.array([0.42, -0.52, 0.74], dtype=np.float32))
    L_fill = normalize(np.array([-0.55, -0.32, 0.76], dtype=np.float32))

    # Separate interior surface pencil strokes from outward-fanned silhouette fur bristles
    in_h_p0: list[np.ndarray] = []
    in_h_p1: list[np.ndarray] = []
    in_h_col: list[np.ndarray] = []
    in_h_n: list[np.ndarray] = []

    out_h_p0: list[np.ndarray] = []
    out_h_p1: list[np.ndarray] = []
    out_h_col: list[np.ndarray] = []
    out_h_n: list[np.ndarray] = []

    fur_lo_c = np.array(sp["fur_lo"], dtype=np.float32)

    for p in prims:
        if p.kind == "ellipsoid":
            rx, ry, rz = p.dims
            rmax = max(rx, ry, rz) + 0.04
            aabb = cam.project_sphere_aabb(p.origin, rmax)
        else:
            L, r0, r1 = p.dims
            mid = p.origin + p.R[:, 0] * (L * 0.5)
            rmax = L * 0.5 + max(r0, r1) * (1.0 + p.bulge) + 0.04
            aabb = cam.project_sphere_aabb(mid, rmax)
        if aabb is None:
            continue

        x0, y0, x1, y1 = aabb
        ro_t = cam.ro[y0:y1, x0:x1]
        rd_t = cam.rd[y0:y1, x0:x1]

        rel = ro_t - p.origin[None, None, :]
        ro_l = np.einsum("hwj,ji->hwi", rel, p.R)
        rd_l = np.einsum("hwj,ji->hwi", rd_t, p.R)

        if p.kind == "ellipsoid":
            rx, ry, rz = p.dims
            inv_r = np.array([1.0 / rx, 1.0 / ry, 1.0 / rz], dtype=np.float32)
            ros = ro_l * inv_r[None, None, :]
            rds = rd_l * inv_r[None, None, :]

            A = np.sum(rds * rds, axis=-1)
            B = np.sum(ros * rds, axis=-1)
            C = np.sum(ros * ros, axis=-1) - 1.0
            disc = B * B - A * C
            t_hit = (-B - np.sqrt(np.maximum(disc, 0.0))) / np.maximum(A, 1e-8)
            valid = (disc >= 0.0) & (t_hit > 0.1) & (t_hit < z_buf[y0:y1, x0:x1])

            if np.any(valid):
                pl = ro_l[valid] + rd_l[valid] * t_hit[valid, None]
                nl = pl * (inv_r * inv_r)[None, :]
                nl /= np.maximum(np.linalg.norm(nl, axis=-1, keepdims=True), 1e-8)
                nw = np.einsum("ij,nj->ni", p.R, nl)

                pl_n = pl * inv_r[None, :]
                px_n, py_n, pz_n = pl_n[:, 0], pl_n[:, 1], pl_n[:, 2]
                if p.part == "carapace":
                    ang_f = np.arctan2(py_n, px_n + 0.10)
                    grain = (
                        0.42 * np.sin(ang_f * 48.0 + np.hypot(px_n, py_n) * 9.0)
                        + 0.34 * np.cos(ang_f * 84.0 - px_n * 7.0)
                        + 0.24 * np.sin(px_n * 27.0 + py_n * 31.0)
                    )
                else:
                    ang_f = np.arctan2(py_n, pz_n + 0.38)
                    grain = (
                        0.40 * np.sin(ang_f * 78.0 + px_n * 11.2 + p.bone_id * 1.7)
                        + 0.35 * np.cos(ang_f * 124.0 - px_n * 9.4 + py_n * 14.5)
                        + 0.25 * np.sin(px_n * 29.3 + py_n * 33.1 - pz_n * 27.7)
                    )

                base_c, groove = eval_tarantula_pencil_surface(p, sp, pl_n)

                z_buf[y0:y1, x0:x1][valid] = t_hit[valid]
                n_buf[y0:y1, x0:x1][valid] = nw
                col_buf[y0:y1, x0:x1][valid] = base_c
                bone_buf[y0:y1, x0:x1][valid] = p.bone_id
                grain_buf[y0:y1, x0:x1][valid] = grain if p.fur_len > 0.0 else 0.0
                crease_buf[y0:y1, x0:x1][valid] = groove
                alpha_buf[y0:y1, x0:x1][valid] = 1.0
                if p.part == "eye":
                    part_buf[y0:y1, x0:x1][valid] = 2
                elif p.part == "bolus":
                    part_buf[y0:y1, x0:x1][valid] = 6
                else:
                    part_buf[y0:y1, x0:x1][valid] = 1

            if p.fur_len > 0.005 and p.fur_count > 0:
                u_dir, jitter, c_rand, l_rand = get_hair_template("ellipsoid", p.bone_id + 500, p.fur_count)
                dims_v = np.array([rx, ry, rz], dtype=np.float32)
                p0_l = u_dir * (dims_v[None, :] * 0.96)
                n_l = u_dir / np.maximum(dims_v[None, :], 1e-5)
                n_l /= np.maximum(np.linalg.norm(n_l, axis=-1, keepdims=True), 1e-8)
                n_w = n_l @ p.R.T

                # Keep front-facing dorsal hairs AND silhouette hairs (no interior suppression!)
                facing_cam = -(n_w @ cam.fwd)
                is_sil = np.abs(n_w @ cam.fwd) < 0.62
                is_dorsal = (facing_cam > 0.05) & (c_rand > 0.18)

                for mask_h, is_outer_pass in ((is_dorsal & ~is_sil, False), (is_sil, True)):
                    if not np.any(mask_h):
                        continue
                    ud = u_dir[mask_h]
                    jt = jitter[mask_h]
                    cr = c_rand[mask_h]
                    lr = l_rand[mask_h]
                    p0m = p0_l[mask_h]
                    nlm = n_l[mask_h]
                    nwm = n_w[mask_h]

                    if p.part == "carapace":
                        # Radial hair flow outward from fovea
                        rad_v = np.stack([ud[:, 0] + 0.10, ud[:, 1], np.full_like(ud[:, 2], 0.22)], axis=-1)
                        rad_v /= np.maximum(np.linalg.norm(rad_v, axis=-1, keepdims=True), 1e-6)
                        comb_l = rad_v
                    else:
                        comb_l = np.broadcast_to(np.array(p.fur_comb, dtype=np.float32), nlm.shape)

                    if is_outer_pass:
                        h_dir_l = nlm * (0.40 + p.fur_spiky * 0.50) + comb_l * 0.84 + jt * 0.10
                        hlen = p.fur_len * 1.05
                    else:
                        h_dir_l = nlm * 0.18 + comb_l * 0.94 + jt * 0.08
                        hlen = p.fur_len * 1.15
                    h_dir_l /= np.maximum(np.linalg.norm(h_dir_l, axis=-1, keepdims=True), 1e-8)
                    p1_l = p0m + h_dir_l * (hlen * lr[:, None])

                    p0_w = p.origin[None, :] + p0m @ p.R.T
                    p1_w = p.origin[None, :] + p1_l @ p.R.T

                    h_col, _ = eval_tarantula_pencil_surface(p, sp, ud)
                    hi_c = np.array(p.fur_tint if p.fur_tint is not None else rim_tint, dtype=np.float32)
                    # Mix bright highlight pencil strokes AND deep shadow pencil strokes for rich texture
                    if p.part == "abdomen" and sp["abd_mode"] == "redknee":
                        # Deep espresso velvet with delicate sweeping copper-rust & golden guard hairs
                        c_copper = np.array(sp["abdomen_2"], dtype=np.float32)
                        c_gold = np.array(sp["abdomen_3"], dtype=np.float32)
                        h_col = np.where((cr > 0.64)[:, None], c_copper[None, :], h_col)
                        h_col = np.where((cr > 0.88)[:, None], c_gold[None, :], h_col)
                        h_col = np.where((cr < 0.34)[:, None], fur_lo_c[None, :], h_col)
                    elif p.part == "abdomen" and sp["abd_mode"] == "gbb":
                        c_gold = np.array(sp["abdomen_3"], dtype=np.float32)
                        hi_mix = np.clip((cr - 0.45) * 0.95, 0.0, 0.60)
                        h_col = h_col * (1.0 - hi_mix[:, None]) + c_gold[None, :] * hi_mix[:, None]
                        h_col = np.where((cr < 0.22)[:, None], h_col * 0.72, h_col)
                    elif p.part == "carapace" and sp["has_blush"]:
                        # Preserve warm coral cheek blush on Pinktoe carapace hairs!
                        hi_mix = np.clip((cr - 0.56) * 0.85, 0.0, 0.36)
                        h_col = h_col * (1.0 - hi_mix[:, None]) + hi_c[None, :] * hi_mix[:, None]
                    else:
                        hi_mix = np.clip((cr - 0.48) * 0.95, 0.0, 0.46)
                        h_col = h_col * (1.0 - hi_mix[:, None]) + hi_c[None, :] * hi_mix[:, None]
                        h_col = np.where((cr < 0.28)[:, None], h_col * 0.66 + fur_lo_c[None, :] * 0.34, h_col)

                    if is_outer_pass:
                        out_h_p0.append(p0_w)
                        out_h_p1.append(p1_w)
                        out_h_col.append(h_col)
                        out_h_n.append(nwm)
                    else:
                        in_h_p0.append(p0_w)
                        in_h_p1.append(p1_w)
                        in_h_col.append(h_col)
                        in_h_n.append(nwm)

        else:
            L, r0, r1 = p.dims
            rdx = rd_l[..., 0]
            rox = ro_l[..., 0]
            dot_or = np.sum(ro_l * rd_l, axis=-1)
            denom = np.maximum(1.0 - rdx * rdx, 1e-5)
            s = np.clip((rox - rdx * dot_or) / denom, 0.0, L)
            t_closest = np.maximum(0.05, -dot_or + s * rdx)

            px = rox + t_closest * rdx - s
            py = ro_l[..., 1] + t_closest * rd_l[..., 1]
            pz = ro_l[..., 2] + t_closest * rd_l[..., 2]
            dist2 = px * px + py * py + pz * pz

            u_s = s / max(L, 1e-5)
            if p.bulge > 0.0 or p.joint_pinch > 0.0:
                pinch = 1.0 - p.joint_pinch * (
                    np.exp(-((u_s / 0.11) ** 2)) + np.exp(-(((1.0 - u_s) / 0.11) ** 2))
                )
                swell = 1.0 + p.bulge * np.sin(math.pi * u_s)
                r_loc = (r0 + (r1 - r0) * u_s) * pinch * swell
            else:
                r_loc = r0 + (r1 - r0) * u_s
            r2 = r_loc * r_loc

            hit_core = dist2 <= r2
            t_hit = t_closest - np.sqrt(np.maximum(r2 - dist2, 0.0))
            valid = hit_core & (t_hit > 0.1) & (t_hit < z_buf[y0:y1, x0:x1])

            if np.any(valid):
                pl = ro_l[valid] + rd_l[valid] * t_hit[valid, None]
                sv = s[valid]
                usv = u_s[valid]
                nl = pl.copy()
                nl[:, 0] -= sv
                nl /= np.maximum(np.linalg.norm(nl, axis=-1, keepdims=True), 1e-8)
                nw = np.einsum("ij,nj->ni", p.R, nl)

                ang_c = np.arctan2(nl[:, 1], nl[:, 2])
                grain = (
                    0.44 * np.sin(ang_c * 22.0 + usv * 9.0 + p.bone_id * 1.7)
                    + 0.34 * np.cos(ang_c * 38.0 - usv * 14.0)
                    + 0.22 * np.sin(nl[:, 1] * 48.0 + nl[:, 2] * 44.0 - usv * 24.0)
                )
                base_c, groove = eval_tarantula_pencil_surface(p, sp, nl, usv)

                z_buf[y0:y1, x0:x1][valid] = t_hit[valid]
                n_buf[y0:y1, x0:x1][valid] = nw
                col_buf[y0:y1, x0:x1][valid] = base_c
                bone_buf[y0:y1, x0:x1][valid] = p.bone_id
                grain_buf[y0:y1, x0:x1][valid] = grain if p.fur_len > 0.0 else 0.0
                crease_buf[y0:y1, x0:x1][valid] = groove
                alpha_buf[y0:y1, x0:x1][valid] = 1.0
                part_buf[y0:y1, x0:x1][valid] = 1

            if p.fur_len > 0.005 and p.fur_count > 0:
                u_dir, jitter, c_rand, l_rand = get_hair_template("capsule", p.bone_id + 500, p.fur_count)
                us = u_dir[:, 0]
                rad_y, rad_z = u_dir[:, 1], u_dir[:, 2]
                n_l = np.stack([np.zeros_like(us), rad_y, rad_z], axis=-1)
                n_w = n_l @ p.R.T

                is_sil = np.abs(n_w @ cam.fwd) < 0.72
                is_front = (-(n_w @ cam.fwd) > 0.25) & (c_rand > 0.35)

                for mask_h, is_outer_pass in ((is_front & ~is_sil, False), (is_sil, True)):
                    if not np.any(mask_h):
                        continue
                    usm = us[mask_h]
                    rym, rzm = rad_y[mask_h], rad_z[mask_h]
                    jtm, crm, lrm = jitter[mask_h], c_rand[mask_h], l_rand[mask_h]
                    nlm, nwm = n_l[mask_h], n_w[mask_h]

                    swell_h = 1.0 + p.bulge * np.sin(math.pi * usm)
                    r_at = (r0 + (r1 - r0) * usm) * swell_h
                    p0_l = np.stack([usm * L, rym * r_at * 0.94, rzm * r_at * 0.94], axis=-1)

                    comb_l = np.array(p.fur_comb, dtype=np.float32)[None, :]
                    if is_outer_pass:
                        # Soft sleek feathery leg fur swept ~28 deg toward toe (NOT perpendicular cactus needles!)
                        h_dir_l = nlm * (0.42 + p.fur_spiky * 0.45) + comb_l * 0.84 + jtm * 0.12
                        hlen = p.fur_len * 1.06
                    else:
                        h_dir_l = nlm * 0.18 + comb_l * 0.94 + jtm * 0.08
                        hlen = p.fur_len * 0.96
                    h_dir_l /= np.maximum(np.linalg.norm(h_dir_l, axis=-1, keepdims=True), 1e-8)
                    p1_l = p0_l + h_dir_l * (hlen * lrm[:, None])

                    p0_w = p.origin[None, :] + p0_l @ p.R.T
                    p1_w = p.origin[None, :] + p1_l @ p.R.T

                    h_col, _ = eval_tarantula_pencil_surface(p, sp, nlm, usm)
                    hi_c = np.array(p.fur_tint if p.fur_tint is not None else rim_tint, dtype=np.float32)
                    hi_mix = np.clip((crm - 0.42) * 1.05, 0.0, 0.56)
                    h_col = h_col * (1.0 - hi_mix[:, None]) + hi_c[None, :] * hi_mix[:, None]
                    h_col = np.where((crm < 0.28)[:, None], h_col * 0.66 + fur_lo_c[None, :] * 0.34, h_col)

                    if is_outer_pass:
                        out_h_p0.append(p0_w)
                        out_h_p1.append(p1_w)
                        out_h_col.append(h_col)
                        out_h_n.append(nwm)
                    else:
                        in_h_p0.append(p0_w)
                        in_h_p1.append(p1_w)
                        in_h_col.append(h_col)
                        in_h_n.append(nwm)

    out_rgb = np.zeros((H, W, 3), dtype=np.float32)
    out_a = np.zeros((H, W), dtype=np.float32)

    # Compact warm contact shadow (tighter radius so tight-crop Flash size stays lean)
    if draw_ground_shadow:
        rd_z = cam.rd[..., 2]
        g_hit = rd_z < -1e-4
        t_g = np.where(g_hit, -cam.ro[..., 2] / np.where(g_hit, rd_z, -1.0), -1.0)
        gx_w = cam.ro[..., 0] + t_g * cam.rd[..., 0]
        gy_w = cam.ro[..., 1] + t_g * cam.rd[..., 1]

        sh_opa = np.zeros((H, W), dtype=np.float32)
        bh = max(0.0, float(body_center[2]) - 0.20)
        b_fade = math.exp(-bh * 2.4)
        b_rad = 0.52 * (1.0 + 0.32 * bh)
        d2_b = ((gx_w - body_center[0]) / b_rad) ** 2 + ((gy_w - body_center[1]) / (b_rad * 0.85)) ** 2
        sh_opa = np.maximum(sh_opa, np.exp(-d2_b * 2.6) * (0.22 * b_fade))

        for fp in foot_positions:
            fz = max(0.0, float(fp[2]) - 0.03)
            f_fade = math.exp(-fz * 5.2)
            if f_fade < 0.04:
                continue
            fr = 0.10 + 0.06 * fz
            d2_f = ((gx_w - fp[0]) / fr) ** 2 + ((gy_w - fp[1]) / fr) ** 2
            sh_opa = np.maximum(sh_opa, np.exp(-d2_f * 3.0) * (0.18 * f_fade))

        sh_opa = np.where(g_hit & (t_g > 0.1) & (sh_opa > 0.025), sh_opa, 0.0)
        border_fade = np.ones((H, W), dtype=np.float32)
        bf = max(5, 4 * ss)
        for k in range(bf):
            v = k / float(bf)
            border_fade[k, :] = np.minimum(border_fade[k, :], v)
            border_fade[H - 1 - k, :] = np.minimum(border_fade[H - 1 - k, :], v)
            border_fade[:, k] = np.minimum(border_fade[:, k], v)
            border_fade[:, W - 1 - k] = np.minimum(border_fade[:, W - 1 - k], v)
        sh_opa *= border_fade
        out_rgb[:] = np.array([0.30, 0.23, 0.17], dtype=np.float32)[None, None, :]
        out_a[:] = sh_opa

    hit = alpha_buf > 0.5
    eye_mask = np.zeros((H, W), dtype=bool)
    if np.any(hit):
        N = n_buf[hit]
        V = -cam.rd[hit]
        C0 = col_buf[hit]
        pt = part_buf[hit]
        gr = grain_buf[hit]
        cr = crease_buf[hit]

        z_clean = np.where(hit, z_buf, float(np.median(z_buf[hit])) + 1.0)
        z_blur_s = gaussian_filter(z_clean, sigma=2.0 * ss)
        z_blur_l = gaussian_filter(z_clean, sigma=5.0 * ss)
        ao_map = 1.0 - np.clip((z_buf - z_blur_s) * 2.3 + (z_buf - z_blur_l) * 1.2, 0.0, 0.42)
        ao = ao_map[hit]

        ndotl_key = np.sum(N * L_key[None, :], axis=-1) + gr * 0.16
        ndotl_fill = np.sum(N * L_fill[None, :], axis=-1)
        ndotv = np.clip(np.sum(N * V, axis=-1), 0.0, 1.0)

        diff = np.clip(ndotl_key * 0.48 + 0.56, 0.0, 1.0)
        fill = np.clip(ndotl_fill * 0.5 + 0.5, 0.0, 1.0) * 0.22

        fres = (1.0 - ndotv) ** 2.6
        rim_strength = 0.16 * (0.50 + 0.50 * np.clip(ndotl_key + 0.35, 0.0, 1.0))

        warm_shadow = np.array([0.84, 0.78, 0.76], dtype=np.float32)
        warm_sun = np.array([1.06, 1.04, 1.00], dtype=np.float32)
        lit_tint = warm_shadow[None, :] * (1.0 - diff[:, None]) + warm_sun[None, :] * diff[:, None]

        # Soft velvety colored-pencil fiber texture (fine grain, NO harsh banding)
        fur_tex = 1.0 + gr * 0.11
        crease_k = 1.0 - cr
        shaded = C0 * lit_tint * (0.76 + 0.34 * diff[:, None] + fill[:, None]) * fur_tex[:, None] * ao[:, None] * crease_k[:, None]
        shaded += np.array(rim_tint, dtype=np.float32)[None, :] * (fres * rim_strength)[:, None]

        is_eye = pt == 2
        if np.any(is_eye):
            Ne = N[is_eye]
            Ve = V[is_eye]
            H1 = normalize(L_key + np.array([0.06, -0.58, 0.32], dtype=np.float32))
            H2 = normalize(np.array([-0.40, -0.78, -0.18], dtype=np.float32))
            spec1 = np.clip(np.sum(Ne * H1[None, :], axis=-1), 0.0, 1.0) ** 44.0
            spec2 = np.clip(np.sum(Ne * H2[None, :], axis=-1), 0.0, 1.0) ** 95.0
            iris_glow = np.clip(-Ne[:, 2] * 0.75 + 0.22, 0.0, 1.0) * (1.0 - np.clip(np.sum(Ne * Ve, axis=-1), 0.0, 1.0) * 0.45)
            iris_col = np.array([0.34, 0.22, 0.13], dtype=np.float32)
            eye_col = np.array([0.035, 0.028, 0.026], dtype=np.float32)[None, :]
            eye_col = eye_col + iris_col[None, :] * (iris_glow ** 1.5)[:, None]
            eye_col = eye_col + np.array([1.0, 0.99, 0.96], dtype=np.float32)[None, :] * np.clip(spec1 * 2.4 + spec2 * 1.35, 0.0, 1.0)[:, None]
            eye_rim = ((1.0 - np.clip(np.sum(Ne * Ve, axis=-1), 0.0, 1.0)) ** 3.2) * sp["eye_rim_strength"]
            eye_col = eye_col + np.array([0.92, 0.80, 0.64], dtype=np.float32)[None, :] * eye_rim[:, None]
            shaded[is_eye] = eye_col

        is_bol = pt == 6
        if np.any(is_bol):
            shaded[is_bol] = C0[is_bol] * (0.82 + 0.24 * diff[is_bol, None]) * ao[is_bol, None]

        out_rgb[hit] = np.clip(shaded, 0.0, 1.0)
        out_a[hit] = 1.0
        eye_mask = part_buf == 2

        # Paper-tooth modulated warm colored-pencil contour & joint-crease sketch lines
        b_pad = np.pad(bone_buf, 1, mode="edge")
        z_pad = np.pad(z_buf, 1, mode="edge")
        h_pad = np.pad(hit.astype(np.uint8), 1, mode="constant", constant_values=0)
        edge_mask = np.zeros((H, W), dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            nb = b_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            nz = z_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            nh = h_pad[1 + dy:H + 1 + dy, 1 + dx:W + 1 + dx]
            is_outer = hit & (nh == 0) & (part_buf != 2)
            is_deep = hit & (nb != bone_buf) & ((nz - z_buf) > 0.080) & (part_buf != 2)
            is_joint = hit & (nb != bone_buf) & (nb > 0) & ((nz - z_buf) >= -0.02) & (part_buf == 1)
            edge_mask = np.maximum(
                edge_mask,
                np.where(is_outer, 0.44, np.where(is_deep, 0.46, np.where(is_joint, 0.34, 0.0))).astype(np.float32),
            )
        if np.any(edge_mask > 0.04):
            yy_e, xx_e = np.mgrid[0:H, 0:W]
            sketch_wobble = 0.78 + 0.22 * np.sin(xx_e * 0.91 + yy_e * 0.63) * np.cos(xx_e * 0.37 - yy_e * 0.89)
            em = (edge_mask * sketch_wobble.astype(np.float32))[..., None]
            out_rgb = out_rgb * (1.0 - em) + pencil_ink[None, None, :] * em

    def composite_hair_pass(
        p0_list: list[np.ndarray],
        p1_list: list[np.ndarray],
        col_list: list[np.ndarray],
        n_list: list[np.ndarray],
        in_w: float,
        out_w_hair: float,
    ) -> None:
        if not p0_list:
            return
        hp0 = np.concatenate(p0_list, axis=0)
        hp1 = np.concatenate(p1_list, axis=0)
        hcol = np.concatenate(col_list, axis=0)
        hn = np.concatenate(n_list, axis=0)

        x0s, y0s, z0s = cam.project_points(hp0)
        x1s, y1s, z1s = cam.project_points(hp1)
        zm = 0.5 * (z0s + z1s)
        ix0 = np.clip(np.rint(x0s).astype(np.int32), 0, W - 1)
        iy0 = np.clip(np.rint(y0s).astype(np.int32), 0, H - 1)
        ix1 = np.clip(np.rint(x1s).astype(np.int32), 0, W - 1)
        iy1 = np.clip(np.rint(y1s).astype(np.int32), 0, H - 1)

        in_bounds = (
            (x0s >= 1) & (x0s < W - 1) & (y0s >= 1) & (y0s < H - 1)
            & (x1s >= 1) & (x1s < W - 1) & (y1s >= 1) & (y1s < H - 1)
        )
        vis = in_bounds & ((z0s < z_buf[iy0, ix0] + 0.095) | (z1s < z_buf[iy1, ix1] + 0.080))
        if not np.any(vis):
            return

        x0v, y0v = x0s[vis], y0s[vis]
        x1v, y1v = x1s[vis], y1s[vis]
        zmv, nv, cv = zm[vis], hn[vis], hcol[vis]

        ndotl = np.sum(nv * L_key[None, :], axis=-1)
        diff_h = np.clip(ndotl * 0.48 + 0.58, 0.0, 1.0)
        lit_h = cv * (0.76 + 0.34 * diff_h[:, None])
        lit_u8 = np.clip(lit_h * 255.0, 0, 255).astype(np.uint8)

        order = np.argsort(-zmv)
        x0o = np.rint(x0v[order]).astype(np.int32).tolist()
        y0o = np.rint(y0v[order]).astype(np.int32).tolist()
        x1o = np.rint(x1v[order]).astype(np.int32).tolist()
        y1o = np.rint(y1v[order]).astype(np.int32).tolist()
        co = lit_u8[order].tolist()

        hair_rgb = np.zeros((H, W, 3), dtype=np.uint8)
        hair_a = np.zeros((H, W), dtype=np.uint8)
        for px0, py0, px1, py1, col_t in zip(x0o, y0o, x1o, y1o, co):
            cv2.line(hair_rgb, (px0, py0), (px1, py1), col_t, 1, cv2.LINE_AA)
            cv2.line(hair_a, (px0, py0), (px1, py1), 225, 1, cv2.LINE_AA)

        ha_f = hair_a.astype(np.float32) / 255.0
        hrgb_f = hair_rgb.astype(np.float32) / 255.0

        if np.any(eye_mask):
            eye_inner = binary_erosion(eye_mask, iterations=1)
            ha_f *= (1.0 - 0.98 * gaussian_filter(eye_inner.astype(np.float32), sigma=0.8))

        ha_eff = np.where(hit, ha_f * in_w, ha_f * out_w_hair)
        m = ha_eff > 0.01
        if np.any(m):
            sa = ha_eff[m]
            da = out_a[m]
            na = sa + da * (1.0 - sa)
            out_rgb[m] = (
                hrgb_f[m] * sa[:, None] + out_rgb[m] * (da * (1.0 - sa))[:, None]
            ) / np.maximum(na[:, None], 1e-5)
            out_a[m] = na

    # Pass A: Fine silky interior colored-pencil fur strokes; Pass B: Sleek velvety silhouette fringe
    composite_hair_pass(in_h_p0, in_h_p1, in_h_col, in_h_n, in_w=0.34, out_w_hair=0.40)
    composite_hair_pass(out_h_p0, out_h_p1, out_h_col, out_h_n, in_w=0.26, out_w_hair=0.68)

    # Subtle warm sketchbook paper-tooth texture across painted pigment
    sp_mask = out_a > 0.25
    if np.any(sp_mask):
        yy, xx = np.mgrid[0:H, 0:W]
        tooth = (
            0.5 * np.sin(xx * 0.78 + yy * 0.33)
            + 0.5 * np.cos(xx * 0.31 - yy * 0.85)
        ).astype(np.float32) * 0.022
        out_rgb = np.clip(out_rgb + tooth[..., None] * sp_mask[..., None], 0.0, 1.0)

    rgba = np.dstack([
        np.clip(out_rgb * 255.0, 0, 255).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ])
    im_hi = Image.fromarray(rgba, "RGBA")
    if ss > 1:
        arr = np.array(im_hi, dtype=np.float32)
        a = arr[..., 3:4] / 255.0
        arr[..., :3] *= a
        pre_im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")
        lo = pre_im.resize((out_w, out_h), Image.Resampling.LANCZOS)
        lo_arr = np.array(lo, dtype=np.float32)
        la = lo_arr[..., 3:4] / 255.0
        lo_arr[..., :3] = np.where(la > 1e-4, lo_arr[..., :3] / np.maximum(la, 1e-4), 0.0)
        res = Image.fromarray(np.clip(lo_arr, 0, 255).astype(np.uint8), "RGBA")
    else:
        res = im_hi

    if clip_tag:
        assert_no_edge_clipping(res, clip_tag)
    return res


def render_preview_sheets(preview_dir: Path) -> None:
    """Render side-by-side comparison vs original art and 28-frame contact sheets for visual review."""
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import gen_tarantula_assets as gta

    preview_dir.mkdir(parents=True, exist_ok=True)
    src_dir = ROOT / "assets" / "images" / "tarantula"
    pairs = [
        ("sling", "spider_sling.png"),
        ("adult_pinktoe", "spider_pinktoe.png"),
        ("adult_redknee", "spider_redknee.png"),
        ("adult_gbb", "spider_gbb.png"),
    ]
    W, H = 152, 140
    comp = Image.new("RGBA", (W * 4 * 2, H * 2 * 2), (248, 242, 230, 255))
    for col, (k, png) in enumerate(pairs):
        orig = gta.extract_on_white(Image.open(src_dir / png), pad_frac=0.04)
        orig_sz = 92 if k == "sling" else 124
        orig_s = gta.resize_clean_rgba(orig, (orig_sz, orig_sz))
        bg1 = Image.new("RGBA", (W, H), (248, 242, 230, 255))
        bg1.alpha_composite(orig_s, ((W - orig_sz) // 2, (H - orig_sz) // 2))

        pr, fp, bc = build_tarantula_pencil_rig(species=k)
        im3d = render_tarantula_pencil_3d(pr, fp, bc, species=k, clip_tag=f"preview_{k}_idle")
        cr, _, _ = tight_crop_rgba(im3d, alpha_thresh=6, pad=1)
        print(f"  preview {k:14s}: tight_crop={cr.width}x{cr.height}")
        bg2 = Image.new("RGBA", (W, H), (248, 242, 230, 255))
        bg2.alpha_composite(im3d, ((W - im3d.width) // 2, (H - im3d.height) // 2))

        comp.paste(bg1.resize((W * 2, H * 2), Image.Resampling.NEAREST), (col * W * 2, 0))
        comp.paste(bg2.resize((W * 2, H * 2), Image.Resampling.NEAREST), (col * W * 2, H * 2))
    comp.save(preview_dir / "orig_vs_new_3d_2x.png")
    print(f"Saved {preview_dir / 'orig_vs_new_3d_2x.png'}")

    tar_specs = tarantula_28_specs()
    for sp_key in ("adult_pinktoe", "adult_redknee", "adult_gbb", "sling"):
        tiles = []
        raw_bytes = 0
        for f_idx, (fname, kw) in enumerate(tar_specs):
            pr, fp, bc = build_tarantula_pencil_rig(species=sp_key, **kw)
            im = render_tarantula_pencil_3d(pr, fp, bc, species=sp_key, clip_tag=f"{sp_key}_f{f_idx}_{fname}")
            cr, _, _ = tight_crop_rgba(im, alpha_thresh=6, pad=1)
            raw_bytes += cr.width * cr.height * 3
            tiles.append(cr)
        zoom, cols, pad, lab = 2, 7, 6, 14
        tw = max(t.width for t in tiles) * zoom
        th = max(t.height for t in tiles) * zoom
        rows = (len(tiles) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * (tw + pad) + pad, rows * (th + lab + pad) + pad), (60, 56, 52))
        draw = ImageDraw.Draw(sheet)
        for i, (tile, (fname, _)) in enumerate(zip(tiles, tar_specs)):
            x = pad + (i % cols) * (tw + pad)
            y = pad + (i // cols) * (th + lab + pad)
            draw.text((x, y), f"{i} {fname} {tile.width}x{tile.height}", fill=(255, 255, 255))
            bg = Image.new("RGBA", tile.size, (248, 242, 230, 255))
            bg.alpha_composite(tile)
            sheet.paste(
                bg.convert("RGB").resize((tile.width * zoom, tile.height * zoom), Image.Resampling.NEAREST),
                (x + (tw - tile.width * zoom) // 2, y + lab),
            )
        out_p = preview_dir / f"{sp_key}_28frames.png"
        sheet.save(out_p)
        print(f"  {sp_key:14s}: 28 frames, {raw_bytes / 1024.0:6.1f} KB -> {out_p}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", type=Path, default=None,
                        help="Render visual comparison & 28-frame contact sheets to this directory without writing C")
    args = parser.parse_args()

    if args.preview is not None:
        render_preview_sheets(args.preview)
        return

    t0 = time.perf_counter()
    tar_specs = tarantula_28_specs()
    jmp_specs = jumping_28_specs()

    bank_order = [
        ("sling",         "SP3D_BANK_SLING",         False),
        ("juv_pinktoe",   "SP3D_BANK_JUV_PINKTOE",   False),
        ("juv_redknee",   "SP3D_BANK_JUV_REDKNEE",   False),
        ("juv_gbb",       "SP3D_BANK_JUV_GBB",       False),
        ("adult_pinktoe", "SP3D_BANK_ADULT_PINKTOE", False),
        ("adult_redknee", "SP3D_BANK_ADULT_REDKNEE", False),
        ("adult_gbb",     "SP3D_BANK_ADULT_GBB",     False),
        ("jumping",       "SP3D_BANK_JUMPING",       True),
    ]
    assert len(bank_order) == SP3D_BANK_COUNT

    c_parts = [
        "/* Auto-generated by tools/gen_sp3d_assets.py — do not edit manually. */",
        '#include "tarantula_assets_sp3d.h"',
        "#include <stdint.h>",
        "",
    ]
    table_rows: list[str] = []
    grand_bytes = 0

    for bank_key, enum_name, is_j in bank_order:
        bank_bytes = 0
        row_entries: list[str] = []
        for f_idx in range(SP3D_FRAME_COUNT):
            if is_j:
                fname, kw, draw_sh = jmp_specs[f_idx]
                pr, fp, bc = build_jumping_spider_rig_v4(**kw)
                full_im = render_spider_3d_v4(
                    pr, fp, bc, 112, 104, view_w=2.55, look_at=(0.0, 0.0, 0.26),
                    rim_tint=(0.95, 0.91, 0.86), is_jumping=True,
                    draw_ground_shadow=draw_sh, ss=2, clip_tag=f"{bank_key}_f{f_idx}_{fname}",
                )
            else:
                fname, kw = tar_specs[f_idx]
                pr, fp, bc = build_tarantula_pencil_rig(species=bank_key, **kw)
                full_im = render_tarantula_pencil_3d(
                    pr, fp, bc, species=bank_key,
                    draw_ground_shadow=True, ss=2, clip_tag=f"{bank_key}_f{f_idx}_{fname}",
                )

            crop_im, ox, oy = tight_crop_rgba(full_im, alpha_thresh=6, pad=1)
            raw = rgba_to_rgb565a8_bytes(crop_im)
            bank_bytes += len(raw)
            sym = f"sp3d_{bank_key}_f{f_idx}"
            c_parts.append(format_dsc_c(sym, raw, crop_im.width, crop_im.height))
            row_entries.append(f"        {{ &{sym}_dsc, {ox}, {oy} }},")

        grand_bytes += bank_bytes
        print(f"  Bank {bank_key:14s}: {SP3D_FRAME_COUNT} frames, {bank_bytes / 1024.0:6.1f} KB")
        table_rows.append(f"    [{enum_name}] = {{")
        table_rows.extend(row_entries)
        table_rows.append("    },")

    c_parts.append("const sp3d_frame_t g_sp3d_banks[SP3D_BANK_COUNT][SP3D_FRAME_COUNT] = {")
    c_parts.extend(table_rows)
    c_parts.append("};")
    c_parts.append("")

    h_text = "\n".join([
        "#pragma once",
        '#include "lvgl.h"',
        "#include <stdint.h>",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        f"#define SP3D_BANK_COUNT  {SP3D_BANK_COUNT}",
        f"#define SP3D_FRAME_COUNT {SP3D_FRAME_COUNT}",
        "",
        "typedef enum {",
        "    SP3D_BANK_SLING = 0,",
        "    SP3D_BANK_JUV_PINKTOE,",
        "    SP3D_BANK_JUV_REDKNEE,",
        "    SP3D_BANK_JUV_GBB,",
        "    SP3D_BANK_ADULT_PINKTOE,",
        "    SP3D_BANK_ADULT_REDKNEE,",
        "    SP3D_BANK_ADULT_GBB,",
        "    SP3D_BANK_JUMPING,",
        "} sp3d_bank_id_t;",
        "",
        "typedef struct {",
        "    const lv_image_dsc_t *dsc;",
        "    int16_t ofs_x;",
        "    int16_t ofs_y;",
        "} sp3d_frame_t;",
        "",
        "extern const sp3d_frame_t g_sp3d_banks[SP3D_BANK_COUNT][SP3D_FRAME_COUNT];",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ])

    OUT_H.write_text(h_text, encoding="utf-8")
    OUT_C.write_text("\n".join(c_parts), encoding="utf-8")
    print(f"Generated {OUT_C.name}: 224 zero-clipped 3D frames, total={grand_bytes / 1024.0:.1f} KB "
          f"({grand_bytes / (1024.0 * 1024.0):.2f} MB) in {time.perf_counter() - t0:.2f}s")


if __name__ == "__main__":
    main()
