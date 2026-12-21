# Leviathan

A high-gain guitar amplifier plugin for macOS (AU / VST3 / Standalone, universal Apple Silicon + Intel) built with [JUCE](https://juce.com).
All DSP and artwork is original and generated in code: no sampled impulse responses, no bitmap assets. The
title typeface is UnifrakturMaguntia, bundled under the SIL Open Font License (`Resources/UnifrakturMaguntia-OFL.txt`).

![Amp front](docs/front.png)
![Pedals](docs/pedals.png)
![Amp rear](docs/rear.png)

## Signal chain

```
Input -> Suppressor (detector on the dry guitar) -> [Overdrive] -> [Phaser, Pre Amp position]
      -> 4-stage triode preamp (Snarl, Mod) -> Suppressor second stage -> Bass / Middle / Treble
      -> push-pull power amp (6L6 / EL34 / KT88, Bias, Sag, Feedback, Presence, Depth, Master) -> [Punch]
      -> Cabinet A/B blend (Resonance, Amplitude, IR bypass) -> Mono / Stereo / Wide
      -> [Phaser, Post Cab position] -> [Reverb] -> Output
```

The overdrive, pre-amp phaser, preamp and power amp run oversampled (1x / 2x / 4x / 8x).

| Page (AMP / REAR / FX) | Controls |
|--------|----------|
| Amp front | Preamp, Bass, Middle, Treble, Master, Presence, Depth, Standby (bypass) |
| Amp rear  | Mod, Power Tubes, Bias, Sag, Feedback, Snarl, Amplitude, Cabinet A/B + Mix, Resonance A/B, Load IR, IR Bypass |
| Pedals (FX) | Suppressor, Overdrive, Phaser, Reverb (below) |
| Bottom bar | Presets, page selector, Input, Output, Mono/Stereo/Wide, Oversampling, Punch, Power Amp |

## Pedals

| Pedal | Controls | What it does |
|---|---|---|
| Suppressor | Threshold, Decay (5-500 ms), Mode, reduction meter | Listens to the dry guitar and closes both before the pedals and after the preamp, so it shuts fast on palm-muted stops without eating sustain. **Gate** is hard with a short hold for staccato riffing; **Suppress** is a soft downward expander for leads. |
| Overdrive | Drive, Tone, Level, Voice, +10dB, +Low | **Mid Hump**: classic mid-boosting tightener. **Tight**: steep low cut and flat mids for low tunings. **Chainsaw**: two clipping stages into a dimed low/mid EQ, the Swedish buzzsaw. **Rodent**: op-amp hard clipping with a darkening filter. |
| Phaser | Rate, Depth, Feedback, Mix, 4 or 8 stages, Pre Amp / Post Cab | All-pass phaser. Pre Amp is the classic placement in front of the gain; Post Cab is cleaner and moves in stereo. |
| Reverb | Mix, Decay, Pre-Delay, Tone, Room / Plate / Hall / Cathedral | Stereo feedback-delay-network reverb with modulated lines and a low cut on its input so palm mutes stay clear. |

- **Cabinets**: eight built-in voicings are synthesised at load time (`lev::makeCabIR` in `Source/Dsp.h`).
  Each slot can instead load your own IR file (`LOAD IR`). `IR BYPASS` disables the cabinet section so an
  external IR loader or a real cab can follow the plugin.
- **Power Amp off** leaves only the preamp, for running into a real power amp.
- **Wide** turns the mono amp into a double-tracked stereo image. It is not mono-compatible; use Mono and
  track twice when that matters.

## Presets

Twenty presets plus Default, grouped by genre in the preset menu. The names are allusive; the table says
whose tone each one is aiming at. They are voiced from what is publicly known about those rigs, not matched by
ear against the records, so treat them as starting points.

| Genre | Preset | Aiming at | Character |
|---|---|---|---|
| Black metal | Northern Frost | Darkthrone, early Mayhem | Raw, thin and trebly; no boost, 1x12, wide |
| Black metal | Blizzard Tremolo | Immortal | Tighter, scooped, icy |
| Black metal | Imperial Night | Emperor, Dimmu Borgir | Fuller and polished, EL34, blended cabs |
| Black metal | Cascadian Haze | Wolves in the Throne Room | Dark, saggy, atmospheric wash |
| Thrash metal | Bay Area Crunch | 80s Metallica | Scooped mids, tight palm mutes, big depth |
| Thrash metal | Reign Attack | Slayer | Mid-forward bite, EL34, lots of Snarl |
| Thrash metal | Rust Precision | Megadeth | Dry, articulate, upper-mid focus |
| Thrash metal | Teutonic Saw | Kreator, Sodom | Harsher top, +10dB boost |
| Metalcore | Massachusetts Chug | Killswitch Engage | Boosted, tight, mids present, Punch on |
| Metalcore | Parkway Breakdown | Parkway Drive | Huge lows, KT88, 8x10 blended in |
| Metalcore | Lamb Groove | Lamb of God | Dry mid-heavy groove, less gain than it sounds |
| Metalcore | Modern Djentle | Architects, modern low tunings | Very tight, hard gate, stereo |
| Death metal | Swedish Chainsaw | Entombed, Dismember | Chainsaw pedal dimed into a mid-heavy amp |
| Death metal | Florida Scoop | Death, Morbid Angel | Scooped, saggy, old-school |
| Death metal | Cannibal Grind | Cannibal Corpse | Thick low-mid brutality, KT88 |
| Death metal | Technical Precision | Necrophagist, Obscura | Tight and articulate for fast riffing |
| Leads & ambient | Altar Lead | Old-school Florida death metal solos | Phased, swirling lead with plate reverb |
| Leads & ambient | Singing Solo | Melodic lead | Smooth sustain, soft suppressor, plate |
| Leads & ambient | Cathedral Tremolo | Atmospheric black metal | Tremolo-picked wall under a long dark reverb |
| Leads & ambient | Void Drone | Doom and drone | Rodent fuzz, slow post-cab phaser, long hall |

## Full screen

The arrows in the top-right corner of the window toggle full screen.

- **Standalone app:** real macOS full screen, with the amp scaled up and centred on black. **F** toggles it, **Esc** leaves.
- **In a DAW (AU / VST3):** the plug-in window belongs to the host, so the button grows it to the largest size the display allows, with the backdrop turned black; press it again (or **Esc**) to go back.

The window can also be resized by dragging its corner.

## Build

Requires macOS 10.15+, Xcode command line tools and CMake 3.22+. JUCE 8.0.4 is fetched automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release
```

Artefacts land in `build/Leviathan_artefacts/Release/` (`AU/`, `VST3/`, `Standalone/`). To install by hand, for your user only (or build the [installer](#installer)):

```bash
mkdir -p ~/Library/Audio/Plug-Ins/Components && cp -R build/Leviathan_artefacts/Release/AU/Leviathan.component ~/Library/Audio/Plug-Ins/Components/
```

```bash
mkdir -p ~/Library/Audio/Plug-Ins/VST3 && cp -R build/Leviathan_artefacts/Release/VST3/Leviathan.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

macOS is the only supported and released platform. The code still compiles on Linux, which is used only for
headless development testing.

## Installer

```bash
Installer/build-pkg.sh
```

writes `build/installer/Leviathan-<version>-macOS-unsigned.pkg`: a standard macOS installer with three
optional components, installed for all users.

| Component | Installs to |
|---|---|
| Audio Unit | `/Library/Audio/Plug-Ins/Components/Leviathan.component` |
| VST3 | `/Library/Audio/Plug-Ins/VST3/Leviathan.vst3` |
| Standalone app | `/Applications/Leviathan.app` |

`Installer/uninstall.command` removes all three.

**Unsigned installers** are blocked by Gatekeeper when downloaded: right-click the `.pkg`, choose Open, or allow
it under System Settings > Privacy & Security. One you built yourself opens normally.

**Signing and notarization** switch on when the script finds `DEVELOPER_ID_APPLICATION`,
`DEVELOPER_ID_INSTALLER` and, to notarize, `NOTARY_KEY_FILE` / `NOTARY_KEY_ID` / `NOTARY_ISSUER_ID` in the
environment (see the header of `Installer/build-pkg.sh`).

**Releases:** the version lives in `project(Leviathan VERSION ...)` in `CMakeLists.txt`. Pushing a matching
tag (`v0.1.0`) runs `.github/workflows/release.yml`, which builds the installer and publishes it as a GitHub
Release, signed and notarized if the repository secrets listed at the top of that file exist.

## Test

```bash
ctest --test-dir build --output-on-failure
```

The smoke test runs audio through every preset, routing mode, oversampling factor and switch, checks for
non-finite or out-of-range output and state save/restore, and measures the pedals: suppressor hiss rejection and
chatter, each overdrive voice's frequency response and aliasing, phaser notch count, and reverb decay times
against their targets. `LeviathanSmokeTest <output-dir>` also renders the three pages and the app icon to PNG.

## Where to tweak

| What | Where |
|------|-------|
| Gain staging, clipping curves, tube voicings | `lev::AmpCore` in `Source/Dsp.h` |
| Cabinet voicings | `lev::cabVoicings()` in `Source/Dsp.h` |
| Parameters, ranges, presets | `Source/PluginProcessor.cpp` |
| Layout and drawing | `Source/PluginEditor.cpp` |
| Suppressor, overdrive, phaser, reverb | `Source/Effects.h` |
| Shared artwork (tolex, brushed metal plates, pentagrams, lettering, app icon) | `Source/Artwork.h` |
