# Leviathan

A high-gain guitar amplifier plugin (VST3 / AU / Standalone) built with [JUCE](https://juce.com).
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

## Build

Requires CMake 3.22+ and a C++17 compiler. JUCE 8.0.4 is fetched automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release
```

Artefacts land in `build/Leviathan_artefacts/Release/` (`VST3/`, `AU/` on macOS, `Standalone/`).

Linux additionally needs:

```bash
sudo apt-get install libasound2-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxcomposite-dev libxrender-dev libgl1-mesa-dev
```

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
