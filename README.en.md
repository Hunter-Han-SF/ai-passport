<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

# AI Passport Open-Source Firmware Catalog (Hunter-Han-SF Fork)

Custom firmware projects built on [FoloToy/ai-passport](https://github.com/FoloToy/ai-passport) (ESP32-C3, 240×320 `R30` rounded LCD, 8 MB Flash, no PSRAM).

- **`main` branch**: stays synchronized with upstream and serves as the complete catalog of applications hosted in this fork (see [Fork Workflow](docs/fork-guide.md) and [AI Passport Overview](docs/README.md)).
- **Feature branches (`feature/*`)**: host the complete source code, assets, and host tests for each standalone firmware application.

---

## Application 1: Tarantula Velvet Den (`毛足蛛 · 丝绒小窝`)

- **Branch**: [`feature/tarantula-pet`](https://github.com/Hunter-Han-SF/ai-passport/tree/feature/tarantula-pet)
- **Category**: Colored-pencil storybook **3D virtual pet & Pomodoro focus companion**

Four fuzzy spiders live in their own hand-painted botanical habitats: feed them live prey, mist their enclosure, pet them to lift their mood, guide the three tarantulas through three molts to reveal their adult species, and send them on 5–20 minute Pomodoro focus trips to collect **48 woodland and habitat relics** that can be placed right on their bark perches.

### Highlights

- **4 Spiders & 8 Pre-Baked True-3D Skeletal Frame Banks**
  - **3 Colored-Pencil Tarantulas** (hatch as slings and reveal their adult species after 3 manual molts): **Antilles Pinktoe** (Canopy Moss Branch), **Mexican Redknee** (Warm Sand Burrow), and **Greenbottle Blue** (Dry Vine Silk Valley).
  - **Black Velvet Jumping Spider** (Dewy Fern Leaf, hatches directly as an adult with bespoke leaping, mitten-waving, eye-wiping, and pouncing poses).
  - Pre-baked into native 1:1 `RGB565A8` sprite banks (zero runtime scaling/rotation and zero extra SRAM), covering hunting, 3 eating styles (big-bite munch / perched prey ball / happy foot-tap dance), mist shaking, silk weaving, grooming, butt-rubbing, shy curling, and upside-down molting.
- **48 Collectible Relics Across 8 Album Pages**
  - 24 classic woodland curios (pages 1–4) plus 24 habitat-themed relics across pages 5–8 (6 per spider biome; `22` Common ★, `17` Rare ★★, `9` Legendary ★★★).
  - **Pomodoro duration rarity scaling**: `5 / 10 / 15 / 20 min` trips award `6% / 12% / 20% / 30%` Legendary and `26% / 36% / 44% / 48%` Rare odds.
  - **Species habitat affinity & anti-duplicate pity**: each spider gets **4× weight** toward its biome's signature curios, and every 5th trip guarantees an unowned relic inside the rolled rarity tier. Owned relics can be placed as live bark ornaments.
- **Cozy Stat & Mood Loop**
  - Home screen displays a bottom **triple frosted status bar (`Hunger · Humidity · Mood`)** inside the `R30` bezel; the Status Journal shows a **6-cell grid** (Hunger, Humidity, Mood, Silk, Growth, Personality).
  - Never starves or punishes offline time: online `ACT_IDLE` gently decays `hunger -1` (floor `10`) and `humidity -1` (floor `15`) every 45 s (and `mood -1`, floor `25`, only while `hunger < 30`). Power-off only advances travel timers.
- **Live Weather, Day/Night Sky & SoftAP Wi-Fi**
  - Built-in SoftAP provisioning (`Tarantula-Nest` / `192.168.4.1`, stores up to 5 Wi-Fi networks) syncs SNTP time and weather to render 4 day phases and 8 animated botanical weather effects.
- **Dual-Slot CRC32 NVS Storage with Lossless Migration**
  - Ping-pong A/B CRC32 save blobs (`v5`) transparently migrate existing `v3` (3-slot) and `v4` (24-relic) saves without losing progress.

### Three-Button Controls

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

### Care & Progression Values

| Action / Feeder | Hunger | Humidity | Mood | Molt Growth (Pre-Adult) | Silk |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Fruit Fly** | `+18` | — | `+8` | `+25` | `+14` (Eat 1) / `+8` (Eat 2–3) |
| **Mealworm** | `+24` | — | `+9` | `+40` | `+14` / `+8` |
| **Cricket** | `+26` | — | `+15` | `+34` | `+14` / `+8` |
| **Dubia Roach** | `+28` | — | `+10` | `+34` | `+14` / `+8` |
| **Mist** | — | `+22` | `+6` | — | — |
| **Pet / Interact** | — | — | `+6..+8` (`+5` busy) | — | `+10` on silk weave |
| **Pomodoro Travel** | `-10` on depart (needs `>= 25`) | — | `+22` new relic / `+16` repeat | — | — |

### Checkout, Build & Simulator

```bash
git checkout feature/tarantula-pet

# Static checks and host unit tests
./tools/validate.sh --static

# Full ESP-IDF 5.5.3 build, merged-image check, and debug archive
./tools/validate.sh

# Windows 1:1 desktop simulator (supports double-tap UP/DOWN or Q/E quick spider switch)
.\tools\run_pc_sim.ps1
```

- To keep existing NVS saves and Wi-Fi credentials when updating, flash segmented component images and leave `nvs` (`0x9000`) untouched; for a clean fresh flash, write `build/FoloToy-AI-Passport-full.bin` at `0x0`. See [firmware-layout.md](docs/development/engineering/firmware-layout.md).
