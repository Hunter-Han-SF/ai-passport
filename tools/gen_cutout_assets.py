#!/usr/bin/env python3
"""Bake cut-out skeletal frames from the original hand-drawn spider illustrations.

Each species illustration is partitioned into body parts and limb segments, posed by a 2D
skeleton and emitted as the same 8 banks x 28 tight-cropped RGB565A8 frames that
tools/gen_sp3d_assets.py produces, so firmware, simulator and host tests stay unchanged.

Stages, each runnable on its own while authoring a species:
  analyse  matte the illustration, skeletonise it and trace every limb (writes an overlay)
  draft    write a first rig_<species>.json from the traced limbs; body parts are hand-authored
  rig      draw a rig over its illustration to check capsules, joints and body polygons
  parts    cut a rig into drawables and prove the static pose equals the illustration
  sample   render the 28 frames of one species into a contact sheet
  bake     emit main/tarantula_assets_sp3d.c for every bank
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

import cv2
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import binary_fill_holes, maximum_filter1d

TOOLS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS_DIR))
from gen_tarantula_assets import extract_on_white, unpremultiply_rgba  # noqa: E402
from gen_sp3d_assets import (  # noqa: E402
    SPECIES_V4,
    SP3D_BANK_COUNT,
    SP3D_FRAME_COUNT,
    build_jumping_spider_rig_v4,
    build_tarantula_rig_v4,
    format_dsc_c,
    jumping_28_specs,
    render_spider_3d_v4,
    rgba_to_rgb565a8_bytes,
    tarantula_28_specs,
    tight_crop_rgba,
)

ROOT = TOOLS_DIR.parent
IMG_DIR = ROOT / "assets" / "images" / "tarantula"
OUT_H = ROOT / "main" / "tarantula_assets_sp3d.h"
OUT_C = ROOT / "main" / "tarantula_assets_sp3d.c"

# Neighbours in clockwise order starting north; used for thinning and for the skeleton graph.
_N8 = ((-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1))

# A body is much thicker than a leg: pixels whose solid half-width exceeds this belong to the core.
CORE_HALF_WIDTH = 56.0
# Skeleton spurs shorter than this are fur noise, not limbs.
MIN_SPUR = 18
# Limbs shorter than this are ignored (palps are well above it).
MIN_LIMB = 70
# Pixels this close to paper white are background grain. The matting gives them a faint alpha,
# which would show as pale dots wherever a cut-out part moves away from them.
PAPER_WHITE_DIST = 16.0


# ============================================================================
# 1. Matting, silhouette and skeleton
# ============================================================================
def matte(name: str) -> np.ndarray:
    """Full-canvas premultiplied RGBA in [0, 1] of assets/images/tarantula/spider_<name>.png.

    Paper-coloured translucent pixels are dropped so no haze follows the cut-out parts."""
    im = extract_on_white(Image.open(IMG_DIR / f"spider_{name}.png"), crop=False)
    arr = np.asarray(im, dtype=np.float32)
    # Same white-distance the matting uses (t_low 9 .. t_high 34).
    paper = np.sqrt(np.mean((arr[..., :3] - 255.0) ** 2, axis=-1)) < PAPER_WHITE_DIST
    arr[..., 3][paper] = 0.0
    # The matting also keeps a faint tint on paper grain everywhere. Downscaled, that adds up
    # to a pale rectangle over the scene, so translucent pixels survive only next to solid fur.
    solid = (arr[..., 3] >= 140).astype(np.uint8)
    near_fur = cv2.dilate(solid, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (11, 11))).astype(bool)
    arr[..., 3][~near_fur] = 0
    arr /= 255.0
    arr[..., :3] *= arr[..., 3:4]
    return arr


def solid_mask(alpha: np.ndarray) -> np.ndarray:
    """Largest solid region of the illustration, closed and with interior holes filled: light
    pencil highlights inside a leg would otherwise read as holes and halve its width."""
    solid = (alpha >= 0.55).astype(np.uint8)
    solid = cv2.morphologyEx(solid, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9)))
    count, labels, stats, _ = cv2.connectedComponentsWithStats(solid)
    if count <= 1:
        raise RuntimeError("illustration has no solid region")
    largest = 1 + int(np.argmax(stats[1:, cv2.CC_STAT_AREA]))
    return binary_fill_holes(labels == largest)


def zhang_suen(mask: np.ndarray) -> np.ndarray:
    """Iterative thinning to a 1-pixel-wide skeleton (no OpenCV contrib needed)."""
    img = mask.astype(np.uint8).copy()
    h, w = img.shape
    while True:
        changed = False
        for first in (True, False):
            p = np.pad(img, 1)
            n = [p[1 + dy:h + 1 + dy, 1 + dx:w + 1 + dx] for dy, dx in _N8]
            neighbours = sum(n)
            transitions = sum(((n[k] == 0) & (n[(k + 1) % 8] == 1)).astype(np.uint8) for k in range(8))
            p2, p4, p6, p8 = n[0], n[2], n[4], n[6]
            if first:
                cond = (p2 * p4 * p6 == 0) & (p4 * p6 * p8 == 0)
            else:
                cond = (p2 * p4 * p8 == 0) & (p2 * p6 * p8 == 0)
            remove = (img == 1) & (neighbours >= 2) & (neighbours <= 6) & (transitions == 1) & cond
            if remove.any():
                img[remove] = 0
                changed = True
        if not changed:
            return img.astype(bool)


def build_links(sk: np.ndarray) -> dict[tuple[int, int], list[tuple[int, int]]]:
    """Adjacency of the skeleton. A diagonal link is dropped when an orthogonal path exists,
    which removes the corner triangles that would otherwise look like junctions."""
    ys, xs = np.nonzero(sk)
    pts = set(zip(ys.tolist(), xs.tolist()))
    links: dict[tuple[int, int], list[tuple[int, int]]] = {p: [] for p in pts}
    for y, x in pts:
        out = links[(y, x)]
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            if (y + dy, x + dx) in pts:
                out.append((y + dy, x + dx))
        for dy, dx in ((-1, -1), (-1, 1), (1, -1), (1, 1)):
            if (y + dy, x + dx) in pts and (y + dy, x) not in pts and (y, x + dx) not in pts:
                out.append((y + dy, x + dx))
    return links


def decompose(links: dict) -> tuple[set, list]:
    """Split the skeleton graph into nodes (degree != 2) and the chains between them."""
    nodes = {p for p, near in links.items() if len(near) != 2}
    used: set = set()
    chains: list = []
    for node in nodes:
        for nxt in links[node]:
            if (node, nxt) in used:
                continue
            path = [node]
            a, b = node, nxt
            while True:
                used.add((a, b))
                used.add((b, a))
                path.append(b)
                if b in nodes:
                    break
                a, b = b, next(c for c in links[b] if c != a)
            chains.append(path)
    return nodes, chains


def prune(sk: np.ndarray, min_len: int) -> np.ndarray:
    """Remove short dead-end spurs; the fur edge grows many of them."""
    while True:
        links = build_links(sk)
        nodes, chains = decompose(links)
        doomed: set = set()
        for chain in chains:
            first, last = chain[0], chain[-1]
            end_spur = (len(links[first]) == 1) != (len(links[last]) == 1)
            isolated = len(links[first]) == 1 and len(links[last]) == 1
            if (end_spur or isolated) and len(chain) < min_len:
                doomed.update(chain[1:-1] if end_spur else chain)
        if not doomed:
            return sk
        keep = np.zeros_like(sk)
        ys, xs = np.nonzero(sk)
        for y, x in zip(ys.tolist(), xs.tolist()):
            if (y, x) not in doomed:
                keep[y, x] = True
        sk = keep


# ============================================================================
# 2. Limb tracing: follow the skeleton from every tip until it reaches the body core
# ============================================================================
def _direction(a, b) -> np.ndarray:
    d = np.array([b[0] - a[0], b[1] - a[1]], dtype=np.float32)
    norm = float(np.linalg.norm(d))
    return d / norm if norm > 1e-6 else d


def trace_limbs(sk: np.ndarray, solid: np.ndarray, core_half_width: float = CORE_HALF_WIDTH) -> list[list[tuple[int, int]]]:
    """Return one pixel chain per limb, ordered tip -> root (the root is the last point that
    still lies inside the body core). Fur spikes on the body are rejected by the length they
    spend outside the core."""
    links = build_links(sk)
    nodes, chains = decompose(links)
    at_node: dict = defaultdict(list)
    for chain in chains:
        at_node[chain[0]].append(chain)
        at_node[chain[-1]].append(chain)
    half_width = cv2.distanceTransform(solid.astype(np.uint8), cv2.DIST_L2, 5)
    core = half_width > core_half_width
    to_core = cv2.distanceTransform((~core).astype(np.uint8), cv2.DIST_L2, 5)

    limbs = []
    for start in sorted(nodes):
        if len(links[start]) != 1 or to_core[start] < MIN_LIMB:
            continue
        used: set = set()
        path = [start]
        cur, heading = start, None
        while True:
            options = [c for c in at_node[cur] if id(c) not in used]
            if not options:
                break

            def score(chain, cur=cur, heading=heading):
                other = chain[-1] if chain[0] == cur else chain[0]
                # Direction just after leaving cur: follow the chain ~10 px from that end.
                probe = chain[min(len(chain) - 1, 10)] if chain[0] == cur else chain[max(0, len(chain) - 11)]
                d = _direction(cur, probe)
                s = 2.0 * float(np.dot(d, heading)) if heading is not None else 0.0
                return s + (to_core[cur] - to_core[other]) / 40.0

            chain = max(options, key=score)
            used.add(id(chain))
            body = chain[1:-1] if chain[0] == cur else chain[::-1][1:-1]
            path.extend(body)
            nxt = chain[-1] if chain[0] == cur else chain[0]
            path.append(nxt)
            heading = _direction(cur, nxt)
            cur = nxt
            if core[cur] or len(links[cur]) == 1:
                break
        outside = sum(1 for y, x in path if not core[y, x])
        if len(path) >= MIN_LIMB and outside >= MIN_LIMB:
            limbs.append(path)
    return dedupe_limbs(limbs)


def dedupe_limbs(limbs: list) -> list:
    """Around a thick joint the skeleton forms a small loop, which yields two chains for one
    leg. Keep only the longest limb of any group whose sampled points lie on the other path."""
    kept: list = []
    for limb in sorted(limbs, key=len, reverse=True):
        pts = np.array(limb, dtype=np.float32)
        samples = np.array_split(pts, max(1, len(pts) // 24))
        for other in kept:
            o = np.array(other, dtype=np.float32)
            on_other = sum(np.min(np.abs(o - chunk[0]).max(axis=1)) <= 8.0 for chunk in samples)
            if on_other >= 0.6 * len(samples):
                break
        else:
            kept.append(limb)
    return kept


def smooth_polyline(path: list, step: float = 3.0, window: int = 21) -> np.ndarray:
    """Resample a pixel chain every `step` px and average out skeleton wobble."""
    pts = np.array([(x, y) for y, x in path], dtype=np.float32)
    seg = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    s = np.concatenate([[0.0], np.cumsum(seg)])
    if s[-1] < step:
        return pts
    count = max(2, int(s[-1] / step) + 1)
    grid = np.linspace(0.0, s[-1], count)
    res = np.stack([np.interp(grid, s, pts[:, 0]), np.interp(grid, s, pts[:, 1])], axis=1)
    kernel = np.ones(window, dtype=np.float32) / window
    padded = np.pad(res, ((window // 2, window // 2), (0, 0)), mode="edge")
    return np.stack([
        np.convolve(padded[:, 0], kernel, mode="valid")[:count],
        np.convolve(padded[:, 1], kernel, mode="valid")[:count],
    ], axis=1)


def _sample(image: np.ndarray, pts: np.ndarray) -> np.ndarray:
    h, w = image.shape
    xs = np.clip(np.rint(pts[:, 0]).astype(int), 0, w - 1)
    ys = np.clip(np.rint(pts[:, 1]).astype(int), 0, h - 1)
    return image[ys, xs]


def _arc_length(pts: np.ndarray) -> np.ndarray:
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(pts, axis=0), axis=1))])


def limb_from_path(path: list, half_width: np.ndarray, hip_depth: float = 30.0) -> dict:
    """Turn a tip->root pixel chain into a rest-pose limb: hip, two joints and the toe,
    each with the solid half-width measured there. The root is extended `hip_depth` px
    into the body so the leg stays plugged in while it swings."""
    pts = smooth_polyline(path)[::-1]  # root -> tip
    hip = pts[0] + _direction(pts[1], pts[0]) * hip_depth
    pts = np.vstack([hip, pts])
    arc = _arc_length(pts)
    width = _sample(half_width, pts)
    # The hip lies inside the body, where the half-width is the body's: reuse the root's.
    width[0] = width[1]
    # Joints sit where the leg is narrowest: the two deepest local minima of the width profile.
    smooth = np.convolve(width, np.ones(9) / 9.0, mode="same")
    total = arc[-1]
    lo, hi = int(0.20 * len(pts)), int(0.93 * len(pts))
    minima = [i for i in range(lo, hi) if smooth[i] <= smooth[i - 1] and smooth[i] < smooth[i + 1]]
    minima.sort(key=lambda i: smooth[i])
    joints: list = []
    for i in minima:
        if all(arc[i] - arc[j] > 0.15 * total for j in joints):
            joints.append(i)
        if len(joints) == 2:
            break
    if len(joints) < 2:
        joints = sorted(int(f * (len(pts) - 1)) for f in (0.45, 0.80))[: 2 - len(joints)] + joints
        joints.sort()
    picks = [0, *joints, len(pts) - 1]
    return {
        "points": [[round(float(v), 1) for v in pts[i]] for i in picks],
        "radii": [round(float(width[i]), 1) for i in picks],
    }


# ============================================================================
# 3. Debug overlay used while authoring a rig
# ============================================================================
def analysis_overlay(rgba: np.ndarray, solid: np.ndarray, sk: np.ndarray, limbs: list,
                     core_half_width: float = CORE_HALF_WIDTH, scale: float = 1.0) -> Image.Image:
    a = rgba[..., 3:4]
    rgb = np.where(a > 1e-4, rgba[..., :3] / np.maximum(a, 1e-4), 1.0)
    im = Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8)).convert("RGB")
    im = im.resize((int(im.width * scale), int(im.height * scale)), Image.Resampling.LANCZOS)
    draw = ImageDraw.Draw(im)
    core = cv2.distanceTransform(solid.astype(np.uint8), cv2.DIST_L2, 5) > core_half_width
    contours, _ = cv2.findContours(core.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    for c in contours:
        draw.line([tuple(p[0] * scale) for p in c] + [tuple(c[0][0] * scale)], fill=(0, 170, 90), width=2)
    ys, xs = np.nonzero(sk)
    for y, x in zip(ys.tolist(), xs.tolist()):
        draw.point((x * scale, y * scale), fill=(40, 90, 255))
    palette = [(230, 40, 40), (240, 130, 0), (170, 40, 220), (0, 150, 220), (200, 0, 120), (60, 170, 60), (120, 80, 30)]
    for i, limb in enumerate(limbs):
        col = palette[i % len(palette)]
        poly = smooth_polyline(limb)
        draw.line([tuple(p * scale) for p in poly], fill=col, width=2)
        tx, ty = poly[0] * scale
        draw.ellipse((tx - 5, ty - 5, tx + 5, ty + 5), outline=col, width=2)
        draw.text((tx + 7, ty - 6), str(i), fill=col)
    return im


def stage_analyse(name: str, preview: Path, core_half_width: float = CORE_HALF_WIDTH) -> None:
    rgba = matte(name)
    solid = solid_mask(rgba[..., 3])
    sk = prune(zhang_suen(solid), MIN_SPUR)
    limbs = trace_limbs(sk, solid, core_half_width)
    limbs.sort(key=lambda p: (p[0][1], p[0][0]))
    preview.mkdir(parents=True, exist_ok=True)
    out = preview / f"{name}_analyse.png"
    analysis_overlay(rgba, solid, sk, limbs, core_half_width).save(out)
    for i, limb in enumerate(limbs):
        tip, root = limb[0], limb[-1]
        print(f"  limb {i}: tip=({tip[1]},{tip[0]}) root=({root[1]},{root[0]}) length={len(limb)}")
    print(f"  core half-width {core_half_width:.0f}: {len(limbs)} limbs -> {out}")


def densify(limb: dict, step: float = 3.0) -> tuple[np.ndarray, np.ndarray]:
    """Interpolate a limb's joints into a dense centreline with one radius per point."""
    pts = np.array(limb["points"], dtype=np.float32)
    radii = np.array(limb["radii"], dtype=np.float32)
    arc = _arc_length(pts)
    grid = np.linspace(0.0, arc[-1], max(2, int(arc[-1] / step) + 1))
    line = np.stack([np.interp(grid, arc, pts[:, 0]), np.interp(grid, arc, pts[:, 1])], axis=1)
    return line, np.interp(grid, arc, radii)


def _unpremultiplied(rgba: np.ndarray) -> Image.Image:
    a = rgba[..., 3:4]
    rgb = np.where(a > 1e-4, rgba[..., :3] / np.maximum(a, 1e-4), 1.0)
    return Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8)).convert("RGB")


def rig_overlay(rgba: np.ndarray, rig: dict, scale: float = 1.0) -> Image.Image:
    """Draw every limb capsule, joint and body polygon of a rig over the illustration."""
    im = _unpremultiplied(rgba)
    im = im.resize((int(im.width * scale), int(im.height * scale)), Image.Resampling.LANCZOS)
    draw = ImageDraw.Draw(im)
    for part in rig.get("body", []):
        poly = [(x * scale, y * scale) for x, y in part["polygon"]]
        draw.line(poly + poly[:1], fill=(0, 150, 220), width=2)
        draw.text((poly[0][0] + 3, poly[0][1] + 3), f"{part['id']} z{part['z']}", fill=(0, 90, 200))
    palette = [(230, 40, 40), (240, 130, 0), (170, 40, 220), (0, 150, 220), (200, 0, 120), (60, 170, 60), (120, 80, 30)]
    for i, limb in enumerate(rig.get("limbs", [])):
        col = palette[i % len(palette)]
        line, radii = densify(limb)
        tangent = np.gradient(line, axis=0)
        tangent /= np.maximum(np.linalg.norm(tangent, axis=1, keepdims=True), 1e-6)
        normal = np.stack([-tangent[:, 1], tangent[:, 0]], axis=1)
        left = (line + normal * radii[:, None]) * scale
        right = (line - normal * radii[:, None])[::-1] * scale
        draw.line([tuple(p) for p in np.vstack([left, right, left[:1]])], fill=col, width=2)
        for (x, y), r in zip(limb["points"], limb["radii"]):
            draw.ellipse(((x - r) * scale, (y - r) * scale, (x + r) * scale, (y + r) * scale), outline=col, width=1)
        hx, hy = limb["points"][0]
        draw.rectangle((hx * scale - 4, hy * scale - 4, hx * scale + 4, hy * scale + 4), fill=col)
        draw.text((hx * scale + 7, hy * scale - 6), f"{limb['id']} z{limb['z']}", fill=col)
    ax, ay = rig.get("anchor", (0, 0))
    draw.line([(ax * scale - 10, ay * scale), (ax * scale + 10, ay * scale)], fill=(0, 0, 0), width=2)
    draw.line([(ax * scale, ay * scale - 10), (ax * scale, ay * scale + 10)], fill=(0, 0, 0), width=2)
    return im


def rig_path(name: str) -> Path:
    return IMG_DIR / f"rig_{name}.json"


def stage_draft(name: str, preview: Path, core_half_width: float) -> None:
    """Write a first rig_<name>.json from the traced limbs. An existing rig is never
    overwritten: the draft then goes to the preview directory for manual merging."""
    rgba = matte(name)
    solid = solid_mask(rgba[..., 3])
    sk = prune(zhang_suen(solid), MIN_SPUR)
    limbs = trace_limbs(sk, solid, core_half_width)
    limbs.sort(key=lambda p: (p[0][1], p[0][0]))
    half_width = cv2.distanceTransform(solid.astype(np.uint8), cv2.DIST_L2, 5)
    draft = {"source": name, "anchor": [512, 512], "body": [], "limbs": []}
    for i, path in enumerate(limbs):
        draft["limbs"].append({"id": f"limb_{i}", "z": 20 + i, **limb_from_path(path, half_width)})
    target = rig_path(name)
    if target.exists():
        preview.mkdir(parents=True, exist_ok=True)
        target = preview / f"rig_{name}.draft.json"
        print(f"  {rig_path(name)} exists; draft written next to the preview instead")
    target.write_text(json.dumps(draft, indent=2) + "\n", encoding="utf-8")
    print(f"  {len(draft['limbs'])} limbs -> {target}")


def stage_rig(name: str, preview: Path) -> None:
    rig = json.loads(rig_path(name).read_text(encoding="utf-8"))
    preview.mkdir(parents=True, exist_ok=True)
    out = preview / f"{name}_rig.png"
    rig_overlay(matte(rig["source"]), rig).save(out)
    print(f"  {len(rig.get('limbs', []))} limbs, {len(rig.get('body', []))} body parts -> {out}")


# ============================================================================
# 4. Cutting: every pixel goes to exactly one part; hidden regions are completed
# ============================================================================
HIP_DEPTH = 12.0      # hidden stub (px) that seals a leg root; short enough to stay under the body
CLAIM_FRINGE = 1.6    # a limb claims up to this multiple of its solid half-width (fur and ink edge)
WIDTH_WINDOW = 51     # px along a limb within which the local half-width is held at its maximum
JOINT_OVERLAP = 0.45  # each bone keeps this fraction of the joint radius on its neighbour's side
T_BIN = 2.0           # cross-section bin (px) used when replicating fur along a limb


@dataclass
class Drawable:
    """One cut-out piece: a premultiplied RGBA layer that moves about `pivot`."""
    id: str
    z: float
    parent: str
    pivot: tuple[float, float]
    layer: np.ndarray
    u8: Image.Image | None = None


def _nearest_on_path(line: np.ndarray, shape: tuple[int, int]) -> tuple[np.ndarray, np.ndarray]:
    """Distance of every pixel to a polyline and the index of its nearest polyline point."""
    h, w = shape
    xs = np.clip(np.rint(line[:, 0]).astype(int), 0, w - 1)
    ys = np.clip(np.rint(line[:, 1]).astype(int), 0, h - 1)
    src = np.ones((h, w), np.uint8)
    src[ys, xs] = 0
    dist, labels = cv2.distanceTransformWithLabels(src, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    index = np.zeros(int(labels.max()) + 1, np.int32)
    index[labels[ys, xs]] = np.arange(len(line))
    return dist, index[labels]


def _path_fields(line: np.ndarray, shape: tuple[int, int]) -> tuple:
    """Per-pixel distance to a limb axis, index of the nearest axis point, arc position and
    the signed cross offset (positive = left of the limb direction)."""
    dist, idx = _nearest_on_path(line, shape)
    tangent = np.gradient(line, axis=0)
    tangent /= np.maximum(np.linalg.norm(tangent, axis=1, keepdims=True), 1e-6)
    py, px = np.mgrid[0:shape[0], 0:shape[1]]
    q, u = line[idx], tangent[idx]
    cross = (px - q[..., 0]) * u[..., 1] - (py - q[..., 1]) * u[..., 0]
    return dist, idx, _arc_length(line)[idx], cross


def limb_fields(limb: dict, half_width: np.ndarray, shape: tuple[int, int]) -> tuple:
    """What the cutter needs per pixel for one limb: its dense axis, joint radii and arc
    positions, then distance, nearest axis index, arc position, cross offset and local
    half-width. Segments bulge between narrow joints, so the local width is the widest
    measurement within WIDTH_WINDOW. It is capped by the reviewed joint radii: at the root
    the solid mask is the body, whose half-width would otherwise inflate the leg."""
    line, radii, joints = limb_axis(limb)
    dist, idx, s, cross = _path_fields(line, shape)
    width = maximum_filter1d(_sample(half_width, line), WIDTH_WINDOW, mode="nearest")
    width = np.minimum(width, 1.15 * float(max(limb["radii"])))
    return line, radii, joints, dist, idx, s, cross, width[idx]


def limb_axis(limb: dict) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Dense centreline and radius of a limb starting at the hidden hip, plus the arc
    positions of hip, root, joints and toe."""
    pts = np.asarray(limb["points"], dtype=np.float32)
    radii = np.asarray(limb["radii"], dtype=np.float32)
    hip = (np.asarray(limb["hip"], dtype=np.float32) if "hip" in limb
           else pts[0] + _direction(pts[1], pts[0]) * HIP_DEPTH)
    full = np.vstack([hip, pts])
    full_radii = np.concatenate([[radii[0]], radii])
    line, dense_radii = densify({"points": full.tolist(), "radii": full_radii.tolist()})
    return line, dense_radii, _arc_length(full)


def replicate_along(rgba: np.ndarray, s: np.ndarray, cross: np.ndarray, visible: np.ndarray,
                    hidden: np.ndarray, source: np.ndarray) -> np.ndarray:
    """Complete the hidden stretch of a limb: for every cross-section bin, each hidden pixel
    copies the nearest source pixel along the limb, so fur streaks simply continue. Only
    interior pixels (`source`) seed the copy: fur-edge strokes would streak into dark lines."""
    flat = rgba.reshape(-1, 4)
    out = np.zeros_like(flat)
    bins = np.floor(cross / T_BIN).astype(np.int32).ravel()
    arc = s.ravel()
    vis = np.flatnonzero(visible.ravel())
    hid = np.flatnonzero(hidden.ravel())
    src = np.flatnonzero(source.ravel())
    out[vis] = flat[vis]
    if len(hid) == 0 or len(src) == 0:
        return out.reshape(rgba.shape)
    src = src[np.argsort(bins[src], kind="stable")]
    src_bins = np.unique(bins[src])
    # A bin without source pixels borrows from the nearest bin that has some.
    hb = bins[hid]
    right = np.clip(np.searchsorted(src_bins, hb), 0, len(src_bins) - 1)
    left = np.clip(right - 1, 0, len(src_bins) - 1)
    pick_bin = np.where(np.abs(src_bins[left] - hb) <= np.abs(src_bins[right] - hb), left, right)
    target = src_bins[pick_bin]
    for tb in np.unique(target):
        v = src[bins[src] == tb]
        v = v[np.argsort(arc[v], kind="stable")]
        sv = arc[v]
        dst = hid[target == tb]
        k = np.searchsorted(sv, arc[dst])
        lo = np.clip(k - 1, 0, len(v) - 1)
        hi = np.clip(k, 0, len(v) - 1)
        near = np.where(np.abs(arc[dst] - sv[lo]) <= np.abs(sv[hi] - arc[dst]), lo, hi)
        out[dst] = flat[v[near]]
    return out.reshape(rgba.shape)


def replicate_nearest(rgba: np.ndarray, visible: np.ndarray, hidden: np.ndarray) -> np.ndarray:
    """Complete a body part that another part covers: each hidden pixel copies the nearest
    visible pixel of the same part."""
    out = np.zeros_like(rgba)
    out[visible] = rgba[visible]
    if not hidden.any():
        return out
    src = np.where(visible, 0, 1).astype(np.uint8)
    _, labels = cv2.distanceTransformWithLabels(src, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    vy, vx = np.nonzero(visible)
    lut_y, lut_x = np.zeros(labels.max() + 1, np.int32), np.zeros(labels.max() + 1, np.int32)
    lut_y[labels[vy, vx]], lut_x[labels[vy, vx]] = vy, vx
    hy, hx = np.nonzero(hidden)
    out[hy, hx] = rgba[lut_y[labels[hy, hx]], lut_x[labels[hy, hx]]]
    return out


def cut_parts(rig: dict, rgba: np.ndarray) -> tuple[list[Drawable], np.ndarray, list]:
    """Split the illustration into drawables. The static pose composes back to the original
    pixel for pixel: parts only claim what they own, and anything left over is the base layer."""
    h, w = rgba.shape[:2]
    alpha = rgba[..., 3]
    # A semi-transparent fur pixel must be composited exactly once, or its alpha would grow.
    # So caps and bone overlaps only carry opaque pixels, and completed regions are only laid
    # under opaque cover. With that, the static pose reproduces the illustration bit for bit.
    opaque = alpha >= 0.999
    half_width = cv2.distanceTransform(solid_mask(alpha).astype(np.uint8), cv2.DIST_L2, 5)
    entries = sorted([(p["z"], "body", p) for p in rig["body"]] + [(l["z"], "limb", l) for l in rig["limbs"]],
                     key=lambda e: e[0])
    fields = {i: limb_fields(spec, half_width, (h, w))
              for i, (_, kind, spec) in enumerate(entries) if kind == "limb"}

    # Every pixel goes to the limb whose visible axis is nearest (a Voronoi split): the bulging
    # middle of a segment follows its own leg, and neighbouring legs split a gap down the middle.
    src = np.ones((h, w), np.uint8)
    path_pixels = {}
    for i, (line, _, joints, *_rest) in fields.items():
        visible = line[_arc_length(line) >= joints[1] - 1e-3]  # the hidden hip stub claims nothing
        xs = np.clip(np.rint(visible[:, 0]).astype(int), 0, w - 1)
        ys = np.clip(np.rint(visible[:, 1]).astype(int), 0, h - 1)
        src[ys, xs] = 0
        path_pixels[i] = (ys, xs)
    _, labels = cv2.distanceTransformWithLabels(src, cv2.DIST_L2, 5, labelType=cv2.DIST_LABEL_PIXEL)
    nearest = np.full(int(labels.max()) + 1, -1, np.int16)
    for i, (ys, xs) in path_pixels.items():
        nearest[labels[ys, xs]] = i
    nearest = nearest[labels]

    claims = []
    for i, (_, kind, spec) in enumerate(entries):
        if kind == "body":
            poly = np.zeros((h, w), np.uint8)
            cv2.fillPoly(poly, [np.rint(np.asarray(spec["polygon"])).astype(np.int32)], 1)
            claims.append(poly.astype(bool) & (alpha > 0))
        else:
            dist, local_r = fields[i][3], fields[i][7]
            claims.append((nearest == i) & (dist <= CLAIM_FRINGE * local_r) & (alpha > 0))
    owner = np.full((h, w), -1, np.int16)
    owner_z = np.full((h, w), -np.inf, np.float32)
    owner_is_limb = np.zeros((h, w), bool)
    for i, mask in enumerate(claims):  # ascending z: where claims overlap the later entry wins
        owner[mask] = i
        owner_z[mask] = entries[i][0]
        owner_is_limb[mask] = entries[i][1] == "limb"

    anchor = tuple(float(v) for v in rig["anchor"])
    yy, xx = np.mgrid[0:h, 0:w]
    drawables: list[Drawable] = []
    for i, (z, kind, spec) in enumerate(entries):
        if kind == "body":
            visible = owner == i
            hidden = claims[i] & opaque & ~visible & (owner_z > z)
            root = "" if spec["id"] == "carapace" else "carapace"
            drawables.append(Drawable(spec["id"], z, root, anchor, replicate_nearest(rgba, visible, hidden)))
            continue
        line, radii, joints, dist, _idx, s, cross, local_r = fields[i]
        full_radii = np.concatenate([[spec["radii"][0]], spec["radii"]])
        mine = owner == i
        # Geometrically this limb, but drawn behind a leg that overlaps it: completed, never
        # claimed. Cover held by the body is not completed: legs hang off the carapace, so
        # that cover never moves away, and a completed patch would only swing out on a big turn.
        along = (dist <= local_r) & opaque & ~mine & (owner_z > z) & owner_is_limb
        # Interior pixels of the limb seed the completion.
        interior = cv2.erode(mine.astype(np.uint8), np.ones((7, 7), np.uint8)).astype(bool) & (alpha >= 0.9)
        last = len(joints) - 3
        for k in range(last + 1):  # bone k runs from point k+1 (hip excluded) to k+2
            lo = 0.0 if k == 0 else joints[k + 1] - JOINT_OVERLAP * full_radii[k + 1]
            hi = math.inf if k == last else joints[k + 2] + JOINT_OVERLAP * full_radii[k + 2]
            core = (s >= joints[k + 1]) if k == last else (s >= joints[k + 1]) & (s < joints[k + 2])
            if k == 0:
                core |= s < joints[1]  # the hidden stub belongs to the first bone
            span = ((s >= lo) & (s <= hi) & opaque) | core
            bone = f"{spec['id']}/{k}"
            parent = "carapace" if k == 0 else f"{spec['id']}/{k - 1}"
            pivot = (float(spec["points"][k][0]), float(spec["points"][k][1]))
            layer = replicate_along(rgba, s, cross, mine & span, along & span, interior & span)
            drawables.append(Drawable(bone, z, parent, pivot, layer))
            if k >= 1:
                # A feathered disc of the leg's interior, drawn over the joint so bends never
                # open a seam. Opaque pixels composite exactly at rest, whatever the feather.
                jx, jy = spec["points"][k]
                r = float(spec["radii"][k])
                dist_j = np.sqrt((xx - jx) ** 2 + (yy - jy) ** 2)
                feather = np.clip((r - dist_j) / (0.35 * r), 0.0, 1.0)
                inside = (dist_j <= r) & mine & opaque & cv2.erode(mine.astype(np.uint8), np.ones((5, 5), np.uint8)).astype(bool)
                drawables.append(Drawable(f"{bone}/cap", z + 0.5, f"{spec['id']}/{k - 1}", (float(jx), float(jy)),
                                          np.where(inside[..., None], rgba * feather[..., None], 0.0)))
    rest = (owner < 0) & (alpha > 0)
    drawables.append(Drawable("rest", float(rig.get("rest_z", 40)), "carapace", anchor,
                              np.where(rest[..., None], rgba, 0.0)))
    drawables.sort(key=lambda d: d.z)
    return drawables, owner, entries


# ============================================================================
# 5. Posing: forward kinematics about each pivot, premultiplied compositing
# ============================================================================
@dataclass
class Pose:
    """Local transform of one drawable relative to its rest pose."""
    rot: float = 0.0    # degrees, clockwise on screen
    dx: float = 0.0
    dy: float = 0.0
    sx: float = 1.0
    sy: float = 1.0

    def is_identity(self) -> bool:
        return self.rot == 0.0 and self.dx == 0.0 and self.dy == 0.0 and self.sx == 1.0 and self.sy == 1.0


def local_matrix(pivot: tuple[float, float], pose: Pose) -> tuple[np.ndarray, np.ndarray]:
    a = math.radians(pose.rot)
    c, s = math.cos(a), math.sin(a)
    m = np.array([[c, -s], [s, c]], np.float64) @ np.diag([pose.sx, pose.sy])
    p = np.asarray(pivot, np.float64)
    return m, p - m @ p + np.array([pose.dx, pose.dy])


def world_matrices(drawables: list[Drawable], poses: dict[str, Pose]) -> dict[str, tuple[np.ndarray, np.ndarray]]:
    world = {"": (np.eye(2), np.zeros(2))}
    pending = {d.id: d for d in drawables}
    while pending:
        for did in [k for k, d in pending.items() if d.parent in world]:
            m, t = local_matrix(pending[did].pivot, poses.get(did, Pose()))
            pm, pt = world[pending[did].parent]
            world[did] = (pm @ m, pm @ t + pt)
            del pending[did]
        if pending and not any(d.parent in world for d in pending.values()):
            raise RuntimeError(f"rig has a cycle or a missing parent: {sorted(pending)}")
    return world


def render_frame(drawables: list[Drawable], poses: dict[str, Pose], base: np.ndarray | None = None) -> np.ndarray:
    """Composite every drawable in z order. Layers stay premultiplied throughout so the fur
    edges never pick up a fringe."""
    canvas = np.zeros_like(drawables[0].layer) if base is None else base.copy()
    world = world_matrices(drawables, poses)
    h, w = canvas.shape[:2]
    for d in drawables:
        m, t = world[d.id]
        if np.allclose(m, np.eye(2), atol=1e-7) and np.allclose(t, 0.0, atol=1e-4):
            src = d.layer
        else:
            inv = np.linalg.inv(m)
            c = -inv @ t
            coeffs = (inv[0, 0], inv[0, 1], c[0], inv[1, 0], inv[1, 1], c[1])
            if d.u8 is None:
                d.u8 = Image.fromarray(np.clip(d.layer * 255.0 + 0.5, 0, 255).astype(np.uint8), "RGBA")
            src = np.asarray(d.u8.transform((w, h), Image.AFFINE, coeffs, resample=Image.Resampling.BICUBIC),
                             dtype=np.float32) / 255.0
        canvas = src + canvas * (1.0 - src[..., 3:4])
    return canvas


def stage_parts(name: str, preview: Path) -> None:
    rig = json.loads(rig_path(name).read_text(encoding="utf-8"))
    rgba = matte(rig["source"])
    drawables, owner, entries = cut_parts(rig, rgba)
    h, w = rgba.shape[:2]
    recomposed = render_frame(drawables, {})
    diff = np.abs(recomposed - rgba)
    print(f"  {len(drawables)} drawables; static pose vs. illustration: max abs diff {diff.max():.4f}")

    palette = [(230, 40, 40), (240, 130, 0), (170, 40, 220), (0, 150, 220), (200, 0, 120), (60, 170, 60),
               (120, 80, 30), (0, 170, 170), (150, 150, 0), (90, 60, 160)]
    tint = np.zeros((h, w, 3), np.float32)
    for i in range(len(entries)):
        tint[owner == i] = palette[i % len(palette)]
    im = _unpremultiplied(rgba)
    over = Image.fromarray(np.clip(np.asarray(im, np.float32) * 0.45 + tint * 0.55, 0, 255).astype(np.uint8))
    draw = ImageDraw.Draw(over)
    for i, (_, _, spec) in enumerate(entries):
        ys, xs = np.nonzero(owner == i)
        if len(xs):
            draw.text((float(xs.mean()), float(ys.mean())), spec["id"], fill=(0, 0, 0))
    preview.mkdir(parents=True, exist_ok=True)
    over.save(preview / f"{name}_parts.png")
    print(f"  ownership map -> {preview / f'{name}_parts.png'}")


# ============================================================================
# 6. Poses: the 28-frame vocabulary of gen_sp3d_assets.tarantula_28_specs() as joint angles
# ============================================================================
LEGS = ("L1", "L2", "L3", "L4", "R1", "R2", "R3", "R4")
GAIT_TOGETHER = ("L1", "R2", "L3", "R4")  # legs that swing as one diagonal pair
WALK_SWING = 10.0                         # femur amplitude (degrees) of a walking leg
CANVAS_PX = (160, 160)                    # output window around the anchor; frames are tight-cropped


def bone_counts(rig: dict) -> dict[str, int]:
    return {limb["id"]: len(limb["points"]) - 1 for limb in rig["limbs"]}


def _leg(poses: dict[str, Pose], counts: dict[str, int], leg_id: str,
         femur: float = 0.0, tibia: float = 0.0, foot: float = 0.0) -> None:
    """Bone 0 is the femur, bone 1 the tibia and every later bone part of the foot; the foot
    angle is shared out over its bones so a leg curls the same amount however many it has.
    Left and right legs mirror, so callers pass signed angles."""
    if leg_id not in counts:
        return
    foot_bones = max(1, counts[leg_id] - 2)
    rots = [femur, tibia] + [foot / foot_bones] * (counts[leg_id] - 2)
    for k, rot in enumerate(rots):
        if rot:
            poses[f"{leg_id}/{k}"] = Pose(rot=rot)


def _walk(poses: dict[str, Pose], counts: dict[str, int], phase: float, amp: float = 1.0) -> None:
    """Diagonal gait: the femur swings, the tibia and foot follow with a phase lag. A limb
    with a single bone is a stump and stays still."""
    for leg_id in LEGS:
        if counts.get(leg_id, 0) < 2:
            continue
        s = -1.0 if leg_id.startswith("L") else 1.0
        off = 0.0 if leg_id in GAIT_TOGETHER else math.pi
        _leg(poses, counts, leg_id,
             femur=s * WALK_SWING * amp * math.sin(phase + off),
             tibia=-s * WALK_SWING * 0.7 * amp * math.sin(phase + off + 0.7),
             foot=-s * WALK_SWING * 0.4 * amp * math.sin(phase + off + 1.3))
    poses[""] = Pose(rot=1.5 * amp * math.sin(phase), dy=-6.0 * amp * abs(math.sin(phase)))


def _fold(poses: dict[str, Pose], counts: dict[str, int], amount: float) -> None:
    """Tuck every leg under the body (shy curl, molting)."""
    for leg_id in LEGS:
        s = -1.0 if leg_id.startswith("L") else 1.0
        _leg(poses, counts, leg_id, femur=-25.0 * s * amount, tibia=50.0 * s * amount, foot=40.0 * s * amount)


def frame_pose(index: int, counts: dict[str, int]) -> dict[str, Pose]:
    """Local transforms for frame `index` of a bank, in the order the firmware expects.

    Idle, walk and groom are final poses. Turn, butt-rub, spin and molt frames are flat
    placeholders (a paper-puppet squash of the front view) until the rear-view design is
    settled; they keep every frame index meaningful for the simulator review.
    """
    poses: dict[str, Pose] = {}
    if index <= 2:  # idle_0..2: breathing
        b = index / 2.0
        poses[""] = Pose(sy=1.0 + 0.02 * b, sx=1.0 - 0.008 * b)
        poses["abdomen"] = Pose(rot=1.2 * math.sin(b * math.pi))
        _leg(poses, counts, "L4", femur=3.0 * b)
    elif index <= 8:  # walk_0..5
        _walk(poses, counts, (index - 3) / 6.0 * 2.0 * math.pi)
    elif index <= 11:  # groom_l, groom_both, groom_r: a front leg folds up over the face
        left, right = ((105.0, 20.0) if index == 9 else (95.0, 95.0) if index == 10 else (20.0, 105.0))
        _leg(poses, counts, "L1", femur=left, tibia=1.1 * left, foot=0.15 * left)
        _leg(poses, counts, "R1", femur=-right, tibia=-1.1 * right, foot=-0.15 * right)
        poses[""] = Pose(rot=-4.0)
    elif index <= 13:  # turn_60, turn_125: placeholder
        poses[""] = Pose(sx=0.5 if index == 12 else -0.75)
    elif index <= 16:  # butt_rub_l/mid/r: placeholder
        poses[""] = Pose(sx=-0.55)
        poses["abdomen"] = Pose(rot=(12.0 if index == 14 else 0.0 if index == 15 else -12.0))
    elif index <= 20:  # spin_0/90/180/270: placeholder
        poses[""] = Pose(sx=(1.0, 0.35, -0.7, 0.35)[index - 17])
        _walk(poses, counts, (index - 17) * 1.5, 0.85)
    elif index == 21:  # crouch_sip
        poses[""] = Pose(sx=1.05, sy=0.9)
        for leg_id in LEGS:
            _leg(poses, counts, leg_id, femur=8.0 if leg_id.startswith("L") else -8.0)
    elif index == 22:  # threat_up: rears back with both front legs lifted
        poses[""] = Pose(rot=-8.0, sx=0.96, sy=1.04)
        poses["abdomen"] = Pose(sy=0.92)
        _leg(poses, counts, "L1", femur=70.0, tibia=45.0, foot=20.0)
        _leg(poses, counts, "R1", femur=-70.0, tibia=-45.0, foot=-20.0)
    elif index == 23:  # pounce_lunge
        poses[""] = Pose(rot=6.0, sx=0.97, sy=1.06)
        for leg_id in LEGS:
            _leg(poses, counts, leg_id, femur=25.0 if leg_id.startswith("L") else -25.0)
    elif index == 24:  # shy_curl
        poses[""] = Pose(sx=0.9, sy=0.9)
        _fold(poses, counts, 0.8)
    else:  # molt_roll_90, molt_back_in, molt_back_out: placeholder (upside down, legs curled)
        poses[""] = Pose(rot=180.0, sx=0.95, sy=0.95)
        _fold(poses, counts, 1.0)
        poses["abdomen"] = Pose(rot=(0.0 if index == 25 else 8.0 if index == 26 else -8.0))
    return poses


# ============================================================================
# 7. Frames: ground shadow, compositing, downscale to the sprite window
# ============================================================================
SHADOW_RGB = (0.82, 0.76, 0.74)


def ground_shadow(shape: tuple[int, int], rig: dict, world: dict, poses: dict[str, Pose]) -> np.ndarray:
    """Soft warm shadow under the body and small blobs under the feet, like the 3D bake."""
    h, w = shape
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    ax, ay = rig["anchor"]
    alpha = 0.24 * np.exp(-((((xx - ax) / 240.0) ** 2 + ((yy - ay - 110.0) / 130.0) ** 2) * 2.0))
    for limb in rig["limbs"]:
        toe = np.asarray(limb["points"][-1], np.float64)
        m, t = world[f"{limb['id']}/{len(limb['points']) - 2}"]
        tx, ty = m @ toe + t
        lifted = any(key.startswith(limb["id"] + "/") for key in poses)
        a = 0.06 if lifted else 0.2
        alpha = np.maximum(alpha, a * np.exp(-((((xx - tx) / 46.0) ** 2 + ((yy - ty) / 46.0) ** 2) * 2.0)))
    shadow = np.zeros((h, w, 4), np.float32)
    shadow[..., :3] = np.asarray(SHADOW_RGB, np.float32) * alpha[..., None]
    shadow[..., 3] = alpha
    return shadow


def frame_sprite(canvas: np.ndarray, anchor: tuple[float, float], scale: float) -> Image.Image:
    """Cut a CANVAS_PX window centred on the anchor and downscale it (premultiplied LANCZOS,
    so fur edges stay clean) to a straight-alpha RGBA sprite."""
    cw, ch = CANVAS_PX
    half_w, half_h = cw / scale / 2.0, ch / scale / 2.0
    # The window can be wider than the illustration (small scales); pad so the crop stays valid.
    pad = int(math.ceil(max(half_w, half_h))) + 4
    padded = np.pad(canvas, ((pad, pad), (pad, pad), (0, 0)))
    x0 = int(round(anchor[0] + pad - half_w))
    y0 = int(round(anchor[1] + pad - half_h))
    crop = padded[y0:y0 + int(math.ceil(2.0 * half_h)) + 1, x0:x0 + int(math.ceil(2.0 * half_w)) + 1]
    im = Image.fromarray(np.clip(crop * 255.0 + 0.5, 0, 255).astype(np.uint8), "RGBA")
    return unpremultiply_rgba(im.resize((cw, ch), Image.Resampling.LANCZOS))


def render_cutout_frame(rig: dict, drawables: list[Drawable], counts: dict[str, int], index: int,
                        scale: float) -> Image.Image:
    poses = frame_pose(index, counts)
    world = world_matrices(drawables, poses)
    canvas = render_frame(drawables, poses, base=ground_shadow(drawables[0].layer.shape[:2], rig, world, poses))
    return frame_sprite(canvas, tuple(rig["anchor"]), scale)


def stage_sample(name: str, preview: Path, scale: float) -> None:
    rig = json.loads(rig_path(name).read_text(encoding="utf-8"))
    drawables, _, _ = cut_parts(rig, matte(rig["source"]))
    counts = bone_counts(rig)
    frames = [render_cutout_frame(rig, drawables, counts, i, scale) for i in range(SP3D_FRAME_COUNT)]
    tiles = [tight_crop_rgba(f)[0] for f in frames]
    names = [spec[0] for spec in tarantula_28_specs()]
    zoom, cols, pad, lab = 2, 7, 8, 14
    tw = max(t.width for t in tiles) * zoom
    th = max(t.height for t in tiles) * zoom
    rows = (len(tiles) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (tw + pad) + pad, rows * (th + lab + pad) + pad), (60, 56, 52))
    draw = ImageDraw.Draw(sheet)
    total = 0
    preview.mkdir(parents=True, exist_ok=True)
    for i, (tile, fname) in enumerate(zip(tiles, names)):
        total += tile.width * tile.height * 3
        x = pad + (i % cols) * (tw + pad)
        y = pad + (i // cols) * (th + lab + pad)
        draw.text((x, y), f"{i} {fname} {tile.width}x{tile.height}", fill=(255, 255, 255))
        bg = Image.new("RGBA", tile.size, (246, 241, 229, 255))
        bg.alpha_composite(tile)
        sheet.paste(bg.convert("RGB").resize((tile.width * zoom, tile.height * zoom), Image.Resampling.NEAREST),
                    (x + (tw - tile.width * zoom) // 2, y + lab))
    out = preview / f"{name}_frames.png"
    sheet.save(out)
    print(f"  {len(tiles)} frames, {total / 1024.0:.0f} KB raw at scale {scale} -> {out}")


# ============================================================================
# 8. Bake: cut-out frames for rigged species, 3D frames for the rest, one C file
# ============================================================================
ADULT_SCALE = 0.135   # output pixels per illustration pixel; set by the flash budget
BANKS = (
    # bank key as the firmware knows it, enum name, illustration, size relative to the adult
    ("sling", "SP3D_BANK_SLING", "sling", 0.62),
    ("juv_pinktoe", "SP3D_BANK_JUV_PINKTOE", "pinktoe", 0.80),
    ("juv_redknee", "SP3D_BANK_JUV_REDKNEE", "redknee", 0.80),
    ("juv_gbb", "SP3D_BANK_JUV_GBB", "gbb", 0.80),
    ("adult_pinktoe", "SP3D_BANK_ADULT_PINKTOE", "pinktoe", 1.0),
    ("adult_redknee", "SP3D_BANK_ADULT_REDKNEE", "redknee", 1.0),
    ("adult_gbb", "SP3D_BANK_ADULT_GBB", "gbb", 1.0),
    ("jumping", "SP3D_BANK_JUMPING", "jumping", 1.0),
)
RIGGED = ("pinktoe",)  # illustrations with a reviewed rig_<name>.json


def render_3d_bank(bank_key: str) -> list:
    """Fallback for species without a rig: the same frames tools/gen_sp3d_assets.py bakes."""
    jumping = bank_key == "jumping"
    frames = []
    for f_idx in range(SP3D_FRAME_COUNT):
        if jumping:
            fname, kw, draw_shadow = jumping_28_specs()[f_idx]
            pr, fp, bc = build_jumping_spider_rig_v4(**kw)
            im = render_spider_3d_v4(pr, fp, bc, 112, 104, view_w=2.55, look_at=(0.0, 0.0, 0.26),
                                     rim_tint=(0.95, 0.91, 0.86), is_jumping=True,
                                     draw_ground_shadow=draw_shadow, ss=2, clip_tag=f"{bank_key}_f{f_idx}_{fname}")
        else:
            fname, kw = tarantula_28_specs()[f_idx]
            pr, fp, bc = build_tarantula_rig_v4(species=bank_key, **kw)
            im = render_spider_3d_v4(pr, fp, bc, 138, 126, view_w=2.66, look_at=(0.0, 0.0, 0.26),
                                     rim_tint=SPECIES_V4[bank_key]["rim_tint"], is_jumping=False,
                                     draw_ground_shadow=True, ss=2, clip_tag=f"{bank_key}_f{f_idx}_{fname}")
        frames.append(im)
    return frames


def stage_bake() -> None:
    cutout_cache: dict[str, tuple] = {}
    c_parts = [
        "/* Auto-generated by tools/gen_cutout_assets.py — do not edit manually. */",
        "/* Banks with a rig_<species>.json are cut-out poses of the original illustration;",
        "   the others fall back to the 3D bake of tools/gen_sp3d_assets.py. */",
        '#include "tarantula_assets_sp3d.h"',
        "#include <stdint.h>",
        "",
    ]
    table_rows: list[str] = []
    grand = 0
    for bank_key, enum_name, species, size in BANKS:
        if species in RIGGED and species != "jumping":
            if species not in cutout_cache:
                rig = json.loads(rig_path(species).read_text(encoding="utf-8"))
                cutout_cache[species] = (rig, cut_parts(rig, matte(rig["source"]))[0], bone_counts(rig))
            rig, drawables, counts = cutout_cache[species]
            scale = ADULT_SCALE * size
            frames = [render_cutout_frame(rig, drawables, counts, i, scale) for i in range(SP3D_FRAME_COUNT)]
            origin = "cut-out"
        else:
            frames = render_3d_bank(bank_key)
            origin = "3D"
        row_entries: list[str] = []
        bank_bytes = 0
        for f_idx, full_im in enumerate(frames):
            crop_im, ox, oy = tight_crop_rgba(full_im, alpha_thresh=6, pad=1)
            raw = rgba_to_rgb565a8_bytes(crop_im)
            bank_bytes += len(raw)
            sym = f"sp3d_{bank_key}_f{f_idx}"
            c_parts.append(format_dsc_c(sym, raw, crop_im.width, crop_im.height))
            row_entries.append(f"        {{ &{sym}_dsc, {ox}, {oy} }},")
        grand += bank_bytes
        print(f"  Bank {bank_key:14s} [{origin:6s}]: {SP3D_FRAME_COUNT} frames, {bank_bytes / 1024.0:6.1f} KB")
        table_rows.append(f"    [{enum_name}] = {{")
        table_rows.extend(row_entries)
        table_rows.append("    },")

    c_parts.append("const sp3d_frame_t g_sp3d_banks[SP3D_BANK_COUNT][SP3D_FRAME_COUNT] = {")
    c_parts.extend(table_rows)
    c_parts.append("};")
    c_parts.append("")
    OUT_C.write_text("\n".join(c_parts), encoding="utf-8")
    print(f"Generated {OUT_C.name}: {SP3D_BANK_COUNT} banks x {SP3D_FRAME_COUNT} frames, "
          f"total={grand / 1024.0:.1f} KB ({grand / (1024.0 * 1024.0):.2f} MB)")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("stage", choices=["analyse", "draft", "rig", "parts", "sample", "bake"])
    parser.add_argument("name", nargs="?", default="",
                        help="illustration file stem, e.g. spider_pinktoe -> pinktoe (not needed for bake)")
    parser.add_argument("--preview", type=Path, default=Path("build/cutout_preview"),
                        help="directory for overlay and sample-frame PNGs")
    parser.add_argument("--core", type=float, default=CORE_HALF_WIDTH,
                        help="solid half-width (px) above which a pixel counts as body core")
    parser.add_argument("--scale", type=float, default=0.15,
                        help="output pixels per illustration pixel for the sample stage")
    args = parser.parse_args()
    if args.stage == "analyse":
        stage_analyse(args.name, args.preview, args.core)
    elif args.stage == "draft":
        stage_draft(args.name, args.preview, args.core)
    elif args.stage == "rig":
        stage_rig(args.name, args.preview)
    elif args.stage == "parts":
        stage_parts(args.name, args.preview)
    elif args.stage == "sample":
        stage_sample(args.name, args.preview, args.scale)
    elif args.stage == "bake":
        stage_bake()


if __name__ == "__main__":
    main()
