# Leviathan

A high-gain guitar amplifier plugin for macOS (AU / VST3 / Standalone, universal Apple Silicon + Intel) built with [JUCE](https://juce.com).
All DSP and artwork is original and generated in code: no sampled impulse responses, no bitmap assets.

![Front panel](docs/front.png)
![Rear panel](docs/rear.png)

## Signal chain

```
Input -> Gate -> [Punish overdrive (+10dB, +Low)] -> 4-stage triode preamp (Snarl, Mod)
      -> Bass / Middle / Treble -> push-pull power amp (6L6 / EL34 / KT88, Bias, Sag, Feedback,
         Presence, Depth, Master) -> [Punch] -> Cabinet A/B blend (Resonance, Amplitude, IR bypass)
      -> Mono / Stereo / Wide -> Output
```

The overdrive, preamp and power amp run oversampled (1x / 2x / 4x / 8x).

| Panel  | Controls |
|--------|----------|
| Front  | Preamp, Bass, Middle, Treble, Master, Presence, Depth, Standby (bypass) |
| Rear   | Mod, Punish, +10dB, +Low, Gate, Power Tubes, Bias, Sag, Feedback, Snarl, Amplitude, Cabinet A/B + Mix, Resonance A/B, Load IR, IR Bypass |
| Bottom | Presets, panel flip, Input, Output, Mono/Stereo/Wide, Oversampling, Punch, Power Amp |

- **Cabinets**: eight built-in voicings are synthesised at load time (`lev::makeCabIR` in `Source/Dsp.h`).
  Each slot can instead load your own IR file (`LOAD IR`). `IR BYPASS` disables the cabinet section so an
  external IR loader or a real cab can follow the plugin.
- **Power Amp off** leaves only the preamp, for running into a real power amp.
- **Wide** turns the mono amp into a double-tracked stereo image. It is not mono-compatible; use Mono and
  track twice when that matters.

## Presets

Sixteen genre presets plus Default, grouped by genre in the preset menu. The names are allusive; the table says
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
| Death metal | Swedish Chainsaw | Entombed, Dismember | Everything dimed into a boosted overdrive |
| Death metal | Florida Scoop | Death, Morbid Angel | Scooped, saggy, old-school |
| Death metal | Cannibal Grind | Cannibal Corpse | Thick low-mid brutality, KT88 |
| Death metal | Technical Precision | Necrophagist, Obscura | Tight and articulate for fast riffing |

## Build

Requires macOS 10.15+, Xcode command line tools and CMake 3.22+. JUCE 8.0.4 is fetched automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release
```

Artefacts land in `build/Leviathan_artefacts/Release/` (`AU/`, `VST3/`, `Standalone/`). To install:

```bash
mkdir -p ~/Library/Audio/Plug-Ins/Components && cp -R build/Leviathan_artefacts/Release/AU/Leviathan.component ~/Library/Audio/Plug-Ins/Components/
```

```bash
mkdir -p ~/Library/Audio/Plug-Ins/VST3 && cp -R build/Leviathan_artefacts/Release/VST3/Leviathan.vst3 ~/Library/Audio/Plug-Ins/VST3/
```

macOS is the only supported and released platform. The code still compiles on Linux, which is used only for
headless development testing.

## Test

```bash
ctest --test-dir build --output-on-failure
```

The smoke test runs audio through every preset, routing mode, oversampling factor and switch, checks for
non-finite or out-of-range output, verifies the gate and state save/restore, and can render both panels to
PNG (`LeviathanSmokeTest <output-dir>`).

## Where to tweak

| What | Where |
|------|-------|
| Gain staging, clipping curves, tube voicings | `lev::AmpCore` in `Source/Dsp.h` |
| Cabinet voicings | `lev::cabVoicings()` in `Source/Dsp.h` |
| Parameters, ranges, presets | `Source/PluginProcessor.cpp` |
| Layout and drawing | `Source/PluginEditor.cpp` |
| Shared artwork (dry-brush, pentagrams, fire, app icon) | `Source/Artwork.h` |
