<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

# Tarantula Velvet Den (`毛足蛛 · 丝绒小窝`)

A colored-pencil storybook **3D virtual pet and Pomodoro focus companion** built for **FoloToy AI Passport** (ESP32-C3, 240×320 `R30` rounded LCD, 8 MB Flash, no PSRAM).

Four fuzzy spiders live in their own hand-painted botanical habitats: feed them live prey, mist their enclosure, pet them to lift their mood, guide the three tarantulas through three molts to reveal their adult species, and send them on 5–20 minute Pomodoro focus trips to collect **48 woodland and habitat relics** that can be placed right on their bark perches.

---

## Highlights

- **4 Spiders & 8 Pre-Baked True-3D Skeletal Frame Banks**
  - **3 Colored-Pencil Tarantulas** (hatch as slings and reveal their adult species after 3 manual molts):
    - **Antilles Pinktoe** (*Caribena versicolor* — Canopy Moss Branch)
    - **Mexican Redknee** (*Brachypelma hamorii* — Warm Sand Burrow)
    - **Greenbottle Blue** (*Chromatopelma cyaneopubescens* — Dry Vine Silk Valley)
  - **Black Velvet Jumping Spider** (*Phidippus audax* — Dewy Fern Leaf, hatches directly as an adult with bespoke leaping, mitten-waving, eye-wiping, and pouncing poses).
  - Pre-baked via `tools/gen_sp3d_assets.py` into native 1:1 `RGB565A8` sprite banks (`main/tarantula_assets_sp3d.c`, zero runtime bitmap scaling/rotation and zero extra SRAM), covering hunting, 3 eating styles (big-bite munch / perched prey ball / happy foot-tap dance), mist shaking, silk weaving, grooming, butt-rubbing, shy curling, and upside-down molting.
- **48 Collectible Relics Across 8 Album Pages**
  - Keeps the 24 classic forest curios (pages 1–4) and adds 24 habitat-themed relics across pages 5–8 (6 per spider biome; `22` Common ★, `17` Rare ★★, `9` Legendary ★★★).
  - **Pomodoro duration rarity scaling**: `5 / 10 / 15 / 20 min` trips award `6% / 12% / 20% / 30%` Legendary and `26% / 36% / 44% / 48%` Rare odds.
  - **Species habitat affinity & anti-duplicate pity**: each spider gets **4× weight** toward its biome's signature curios, and every 5th trip guarantees an unowned relic inside the rolled rarity tier. Owned relics can be placed as live bark ornaments.
- **Cozy Stat & Mood Loop**
  - Home screen displays a bottom **triple frosted status bar (`Hunger · Humidity · Mood`)** inside the `R30` bezel; the Status Journal shows a **6-cell grid** (Hunger, Humidity, Mood, Silk, Growth, Personality).
  - Never starves or punishes offline time: online `ACT_IDLE` gently decays `hunger -1` (floor `10`) and `humidity -1` (floor `15`) every 45 s (and `mood -1`, floor `25`, only while `hunger < 30`). Power-off only advances travel timers.
- **Live Weather, Day/Night Sky & SoftAP Wi-Fi**
  - Built-in SoftAP provisioning (`Tarantula-Nest` / `192.168.4.1`, stores up to 5 Wi-Fi networks) syncs SNTP time and weather to render 4 day phases and 8 animated botanical weather effects.
- **Dual-Slot CRC32 NVS Storage with Lossless Migration**
  - Ping-pong A/B CRC32 save blobs (`v5`) transparently migrate existing `v3` (3-slot) and `v4` (24-relic) saves without losing progress.

---

## Three-Button Controls

| Action | Home Habitat | Floating HUD / Sub-Tray | Switch / Relics / Journal Cards |
| :--- | :--- | :--- | :--- |
| **UP click** | Interact & boost mood (`+6..+8`, or `+5` while busy); claim postcard if just returned | Previous medallion / feeder / travel duration | Previous item / cursor up |
| **DOWN click** | Open bottom 6-medallion Floating HUD (auto-hides after 4 s) | Next medallion / feeder / travel duration | Next item / cursor down |
| **OK click** | Same as UP click (interact / hatch egg / claim postcard) | Confirm medallion or sub-tray choice | Select slot / place or stow ornament / toggle setting / close Status |
| **UP double-click** | **Quick-switch to previous spider** (cycles all 4 slots) | Close HUD & switch to previous spider | Quick-switch to previous spider |
| **DOWN double-click** | **Quick-switch to next spider** (cycles all 4 slots) | Close HUD & switch to next spider | Quick-switch to next spider |
| **UP long-press** | Open 4-Spider Switch card | Close sub-tray, or open Switch card | Previous Relics page / switch Journal tab / close Switch card |
| **DOWN long-press** | Open 48-Relic Album (8 pages) | Close sub-tray, or open Relics Album | Next Relics page / switch Journal tab / close Switch card |
| **OK long-press** | Open Status Journal | Return to Home Habitat | **Trigger manual molt** on Status (pre-adult); save & return home on other cards |

> When the screen is off, the first key press only wakes the display without firing a game action.

---

## Care & Progression Values

| Action / Feeder | Hunger | Humidity | Mood | Molt Growth (Pre-Adult) | Silk |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Fruit Fly** | `+18` | — | `+8` | `+25` | `+14` (Eat 1) / `+8` (Eat 2–3) |
| **Mealworm** | `+24` | — | `+9` | `+40` | `+14` / `+8` |
| **Cricket** | `+26` | — | `+15` | `+34` | `+14` / `+8` |
| **Dubia Roach** | `+28` | — | `+10` | `+34` | `+14` / `+8` |
| **Mist** | — | `+22` | `+6` | — | — |
| **Pet / Interact** | — | — | `+6..+8` (`+5` busy) | — | `+10` on silk weave |
| **Pomodoro Travel** | `-10` on depart (needs `>= 25`) | — | `+22` new relic / `+16` repeat | — | — |

---

## Build, Validation & Desktop Simulator

### 1. Static Checks & Host Unit Tests

```bash
./tools/validate.sh --static
```

### 2. ESP32-C3 Firmware Build & Packaging (ESP-IDF 5.5.3)

```bash
# Full gate: static checks + host tests + isolated build + merged-image verification + debug archive
./tools/validate.sh
```

- **Preserve existing NVS saves & Wi-Fi (recommended)**: flash segmented images only (`bootloader` at `0x0`, `partition-table` at `0x8000`, `FoloToy-AI-Passport.bin` at `0x10000`), leaving `nvs` (`0x9000`) untouched.
- **Complete fresh flash**: flash `build/FoloToy-AI-Passport-full.bin` at `0x0` (overwrites NVS).
- See [firmware-layout.md](docs/development/engineering/firmware-layout.md) for partition and flashing rules.

### 3. Windows 1:1 Desktop Simulator

Preview the 240×320 rounded display, all 8 3D sprite banks, audio cues, and save migration locally (supports `↑/↓/W/S`, double-tap or `Q/E` quick spider switch, `Space/Enter` OK, and `1–9` debug tools):

```powershell
.\tools\run_pc_sim.ps1
```

### 4. Asset & Font Regeneration

```bash
python tools/gen_sp3d_assets.py       # 8-bank 3D tarantula & jumping-spider sprites
python tools/gen_tarantula_assets.py  # Habitats, sky sprites, and 48 relic icons
python tools/gen_tarantula_fonts.py   # Scan main/ strings and rebuild 4bpp CJK fonts
```

---

## Related Documentation

- AI Passport overview: [docs/README.md](docs/README.md)
- Fork workflow & README rules: [docs/fork-guide.md](docs/fork-guide.md)
- Asset catalog & licenses: [assets/README.md](assets/README.md)
