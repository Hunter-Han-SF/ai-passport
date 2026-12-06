<p align="right">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

# Glock 17 Decompression Gun Simulator

A pistol simulator firmware for the **FoloToy AI Passport** (ESP32-C3, 240×320 `R30` rounded colour display, 8 MB Flash, no PSRAM). Three buttons rack the slide, swap the magazine and fire, with recoil, casing ejection, a muzzle flash, slide lock-back and synthesized sound.

The reference project renders software 3D on an ESP32-S3. The ESP32-C3 has no FPU and no PSRAM, so real-time 3D is out of reach here. Instead the pistol is split into four parts (inner core, magazine, frame and slide), pre-rendered into layered sprites in flash (about 350 KB) and composited by LVGL; each frame moves only the parts whose position changed.

![UI preview: unchambered, firing, locked back](assets/images/gun/preview.png)

<p align="center"><sub>Off-device render (the firmware's own LVGL UI code, fonts and sprites), not a photograph of the device.</sub></p>

## Controls

Every action triggers on the **press edge**; nothing waits for the release.

| Button | Action | Behaviour |
| :--- | :--- | :--- |
| **Up** | Rack the slide | The slide travels back and returns. With an empty chamber it feeds a round from the magazine; with a chambered round it ejects that live round. While locked back the slide stays locked and only the catch clicks |
| **Down** | Swap the magazine | Drops the magazine and inserts a full 17-round one. If the slide is locked back it releases the slide, leaving `17+1` |
| **OK** | Fire | One press, one shot. With an empty chamber the trigger only clicks |
| **OK, double-click** | 3-round burst | Press OK again within 300 ms: the first press fires 1 round as usual, the second adds 2 more, 3 in total |

A single click never waits for a double-click window: the first round leaves on the first press, and the second press only adds the follow-up pair.

## Rules

- 17 rounds in the magazine plus 1 in the chamber, 18 in total. In the `N+1` readout `N` is the magazine count and `+1` means a chambered round.
- After the last round the slide stays back (lock-back); swapping the magazine is the only way to continue.
- Pressing OK during a fire cycle queues more shots, up to 6 in total.
- Pressing Down during firing or racking discards the queued shots and swaps the magazine as soon as the current action ends. OK is ignored while racking or reloading.
- Pressing Up or Down twice within 300 ms performs the action once: the second press counts as a double-click.

## Screen layout

| Area | Content |
| :--- | :--- |
| Top bar | Model name and battery percentage. The battery block disappears when the fuel gauge cannot be read |
| Ammo strip | One cell for the chamber on the left, 17 cells for the magazine; spent rounds vanish from the right |
| Readout | `N+1` remaining and the lifetime shot counter |
| Pistol | Layered sprites; slide and magazine move independently. Ejected casings bounce on the bench line and disappear after about 1.6 s |
| Status panel | Current state (chambered, unchambered, firing, burst, dry fire, locked back, racking, reloading) and a hint for the next step |
| Footer | Quick reference for the three buttons |

## Sound and power

- All 9 sound effects are physically modelled, synthesized PCM (16 kHz / 16 bit / mono, 27.5 KB), mixed by a 4-voice software mixer so the shot and the lock-back click can overlap.
- The audio task keeps the I2S DMA only about 30 ms ahead, so the second and third shots of a burst sound right after their muzzle flashes instead of about 80 ms later.
- After 30 s without input the backlight dims to 15 %, and after 120 s the device enters deep sleep. Any button wakes it and restarts the app; the button that woke it does not trigger an action until it is released.

## Build, validation and on-device checks

Requires ESP-IDF 5.5.3.

```bash
./tools/validate.sh --static    # repository checks + host tests (gun rules, timing, gestures, mixer, layout contract)
./tools/validate.sh             # complete gate: adds the isolated build, merged-image check and debug archive
```

The firmware is about 1.1 MB and uses the repository's default partition table. Flashing and the stored-data policy are described in [firmware-layout.md](docs/development/engineering/firmware-layout.md).

During on-device acceptance the serial log prints one render-timing line after every action, which answers the "is it smooth" question:

```text
gun: 动作渲染 7 帧：最慢 31 ms，平均 24 ms，超过 20 ms 的 3 帧
```

The animation period is 20 ms; a worst-case figure that stays above it means that action drops frames on real hardware. Also check on the device: Chinese glyphs render correctly, all three buttons feel right and stay in sync with the sound, and dimming plus sleep and wake behave.

## PC simulator

When you do not want to plug in the board, you can try it on Windows. The simulator compiles the firmware's own model, UI, fonts, sprites and mixer, and it shares the button rules (Up racks, Down swaps the magazine, OK fires, a double-click bursts) and the timing of every step with the firmware's main loop through the same code.

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_pc_sim.ps1              # build and open the window
powershell -ExecutionPolicy Bypass -File tools\run_pc_sim.ps1 -SelfTest   # build and run the self-test only
```

| Keyboard | Device button |
| :--- | :--- |
| `Up arrow` | Up: rack the slide |
| `Down arrow` | Down: swap the magazine |
| `Enter` or `Space` | OK: fire; two presses within 300 ms burst |
| `Esc` | Quit |

Holding a key down does not repeat the action: like the physical buttons, only the press edge counts. The window shows the 240×320 frame with nearest-neighbour integer scaling, and the rounded corners use the same geometry as the device. Sound is the firmware's own sample set, played through the sound card. To try it silently, run `build\pc_sim_gun\gun_sim.exe --mute`.

The self-test opens no window: it injects key presses through racking, a double-click burst, firing to lock-back and reloading, saves a frame of each key state plus a log under `build\pc_sim_gun\selftest\`, then runs the real main loop for a moment. A non-zero exit code means it failed.

It needs cmake and ninja from the ESP-IDF tools plus a MinGW-w64 gcc. LVGL comes from `managed_components/`, so build the firmware successfully once first.

**The simulator does not replace on-device testing.** The PC will always look smoother than the ESP32-C3: SPI transfer time, codec latency, the key lock's roughly 40 ms delay, dimming and sleep are out of its scope. Use it to check the feel of the controls, action pacing, layout and wording.

## Regenerating assets

```bash
python tools/gen_gun_assets.py                                        # sprites and sound arrays (needs Pillow, numpy)
python tools/gen_gun_assets.py --import-sfx <reference>/assets/audio   # also convert the 44.1 kHz sounds (needs scipy)
python tools/gen_gun_font.py                                          # Chinese font subsets (needs Pillow and a Noto Sans SC file)
python tools/check_glyphs.py                                          # confirm every UI string is covered
```

Regenerate the fonts whenever a UI string changes: the default fonts have no Chinese glyphs, and a successful build does not prove the text can be displayed.

## Licences and notices

- The firmware code follows the repository's [MIT License](LICENSE).
- The pistol model is the CC0 (public domain) model from Poly Pizza; the layered renders are derived data and are public domain as well.
- The Chinese font subsets come from Noto Sans SC (SIL Open Font License 1.1).
- The sound effects are synthesized by script and contain no recordings.
- GLOCK is a trademark of Glock Ges.m.b.h. This is an unofficial hobby project with no affiliation with or endorsement by that company.

## Related documentation

- AI Passport project overview: [docs/README.md](docs/README.md)
- Fork branches and collaboration rules: [docs/fork-guide.md](docs/fork-guide.md)
- Assets and copyright notes: [assets/README.md](assets/README.md)
