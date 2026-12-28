# Leviathan

**The guitar plug in from hell!!**

A guitar amplifier plug-in for macOS, built for extreme metal guitar players: death metal, black metal, thrash
and everything else tuned low and played hard. Audio Unit, VST®3 and a standalone app, universal for Apple
Silicon and Intel. A three-channel tube amp, eight pedals, two miked cabinets with an impulse-response
loader, a tuner and 26 presets.

Leviathan is free software under the [GNU Affero General Public License](#license), built with
[JUCE](https://juce.com). All DSP and artwork is original and generated in code: no sampled impulse responses,
no bitmap assets. The title typeface is UnifrakturMaguntia, bundled under the SIL Open Font License.

**[Web page](https://denmanjohn-maker.github.io/Leviathan/)** ·
**[Download](https://github.com/denmanjohn-maker/Leviathan/releases/latest)** ·
**[Changelog](CHANGELOG.md)**

![Amp front](docs/front.png)

<p>
  <img src="docs/rear.png" width="49%" alt="Amp rear">
  <img src="docs/cab.png" width="49%" alt="Cabinets and microphones">
  <img src="docs/pedals.png" width="49%" alt="Pedals in front of the amp">
  <img src="docs/pedals2.png" width="49%" alt="Pedals after the amp">
</p>

## Install

Download the installer (`.pkg`) from the [latest release](https://github.com/denmanjohn-maker/Leviathan/releases/latest)
and open it. It offers the Audio Unit, the VST3 plug-in and the standalone app, and needs macOS 10.15 or later.

The released installer is signed with a Developer ID and notarized by Apple, so it opens like any other
installer. `Leviathan-uninstall.command` on the same page removes everything again. To build it yourself, see
[Build](#build).

## Signal chain

```
Input -> [Transpose] -> Suppressor (detector on the dry guitar) -> [Compressor]
      -> [Overdrive] -> [Phaser, Pre Amp position]
      -> preamp: Clean, Crunch or Lead (Snarl, Mod) -> Suppressor second stage -> Bass / Middle / Treble
      -> push-pull power amp (6L6 / EL34 / KT88, Bias, Sag, Feedback, Presence, Depth, Master)
      -> [Punch] -> [Graphic equaliser]
      -> Cabinet A and Cabinet B, each with its microphone -> Mix -> Level -> [Low Cut] [High Cut]
      -> Mono / Stereo / Wide
      -> [Phaser, Post Cab position] -> [Chorus] -> [Delay] -> [Reverb] -> Output
```

The overdrive, pre-amp phaser, preamp and power amp run oversampled (1x / 2x / 4x / 8x).

| Page | Controls |
|--------|----------|
| AMP | Standby (bypass), Channel, Preamp, Bass, Middle, Treble, Master, Presence, Depth |
| REAR | Mod, Power Tubes, Bias, Sag, Feedback, Snarl |
| CAB | For each cabinet: Model, Microphone, Position, Distance, Res, Load IR. Between them: Mix, Low Cut, High Cut, Level, Phase B, IR Bypass |
| FX 1 | The pedals in front of the amp: Suppressor, Compressor, Overdrive, Phaser |
| FX 2 | The pedals after the amp: Equaliser, Chorus, Delay, Reverb |
| Bar, top row | Presets, page tabs, Input, Output, Mono / Stereo / Wide, Oversampling, Punch, Power Amp |
| Bar, bottom row | Save, Tuner, Transpose, Tempo, Tap, Click (standalone app), level meters, CAL |

Hold the pointer over any control for a line on what it does and its present setting. Controls read in the unit
they work in (ms, Hz, dB, %, inches), in the window and in the host's automation list. Double-click a knob to
put it back to its default.

## Amp

- **Channels.** Clean uses two gentle stages and only breaks up near the top of the gain. Crunch uses three, for
  break-up and classic rhythm sounds. Lead cascades all four. With the gain at 6 the three come out within 3 dB
  of each other.
- **Power Tubes.** 6L6: round and slightly scooped. EL34: breaks up earlier, with a mid push. KT88: the most
  headroom, big lows and an extended top.
- **Mod** loosens the lows, darkens the top and adds a clipping stage on Crunch and Lead.
- **Power Amp off** leaves only the preamp and tone controls, for running into a real power amp.
- **Punch** adds weight at 105 Hz and attack at 2.4 kHz after the amp.
- **Wide** turns the mono amp into a double-tracked stereo image. It is not mono-compatible; use Mono and
  track twice when that matters.

## Cabinets and microphones

The CAB page has two cabinets that can be blended. Its window shows each microphone against its speaker and the
frequency response of cabinet A, of cabinet B and of what comes out.

- **Model.** Eight built-in cabinets, synthesised when they are loaded (`lev::makeCabIR` in `Source/Dsp.h`):
  4x12 Modern, Vintage, Scooped, Dark and Mid Forward, 2x12 Open, 1x12 Tight and 8x10 Deep.
- **Microphone.** Dynamic is the classic close mic. Ribbon has fuller lows and a smooth top. Condenser extends
  the lows and the highs.
- **Position** moves the mic from the dust cap (0 %, the brightest spot) to the edge of the cone (100 %, darker
  and fuller). **Distance** moves it from the grille to twelve inches back: close has the most bass, further
  back is leaner and takes in some room. **Res** cuts or boosts the thump of the cabinet around 110 Hz.
- **Load IR** puts your own impulse response (WAV, AIFF or FLAC) in that slot. Its microphone is part of the
  recording, so Microphone, Position and Distance rest; Res and the controls between the cabinets still apply.
  Choose another Model to go back to a built-in cabinet. Of a file longer than ten seconds, the first ten are
  used; a file that cannot be read, or is silent, leaves the first built-in cabinet playing.
- **Sessions and presets remember where the file is, not the file itself.** If it is not there when they are
  opened (another Mac, a folder moved since) or cannot be read, the first built-in cabinet plays and the
  button reads MISSING or UNREADABLE, with the path in its tooltip. Click it to choose the file again.
- **Changing a cabinet while playing.** Another model, a moved microphone or a loaded file fades in over 50 ms.
  In an offline bounce the change lands in the block in which it is automated.
- **Mix** blends A and B. **Phase B** flips the polarity of cabinet B: try it when a blend sounds thin.
- **Low Cut** (20 to 400 Hz) and **High Cut** (2 to 20 kHz) follow the blend at 24 dB an octave, and are out of
  the path at their Off ends. **Level** is the output of the section.
- **IR Bypass** switches the whole section off, so a cabinet simulator of your own or a real cab can follow.

The microphone at its default setting (Dynamic, 30 %, 1.2 in) gives the cabinets of version 0.1.0.

## Pedals

| Pedal | Controls | What it does |
|---|---|---|
| Suppressor | Threshold, Decay (5-500 ms), Gate / Suppress, reduction meter | Listens to the dry guitar and closes both before the pedals and after the preamp, so it shuts fast on palm-muted stops without eating sustain. **Gate** is hard with a short hold for staccato riffing; **Suppress** is a soft downward expander for leads. |
| Compressor | Sustain, Attack (0.5-50 ms), Level, Blend, reduction meter | Soft-knee 4:1 compressor with automatic make-up, for sustaining leads and evening out clean parts. Blend mixes the uncompressed guitar back in. |
| Overdrive | Drive, Tone, Level, Voice, +10dB, +Low | **Mid Hump**: classic mid-boosting tightener. **Tight**: steep low cut and flat mids for low tunings. **Chainsaw**: two clipping stages into a dimed low/mid EQ, the Swedish buzzsaw. **Rodent**: op-amp hard clipping with a darkening filter. |
| Phaser | Rate (0.05-8 Hz), Depth, Feedback, Mix, 4 or 8 stages, Pre Amp / Post Cab | All-pass phaser. Pre Amp is the classic placement in front of the gain; Post Cab is cleaner and moves in stereo. |
| Equaliser | Nine bands from 62 Hz to 16 kHz (±12 dB), Level | Octave graphic equaliser between the power amp and the cabinet, for scoops and mid pushes the tone controls do not reach. Double-click a fader to set it flat. |
| Chorus | Rate (0.1-8 Hz), Depth, Mix, Tone, Classic / Tri | Stereo chorus after the cabinet. **Classic** has one swept voice a side; **Tri** has three, thicker and steadier. |
| Delay | Time (20 ms-1.5 s), Feedback, Mix, Tone, Sync, Digital / Tape / Ping Pong | Stereo delay after the cabinet. Sync follows the tempo at 1/4, dotted 1/8, 1/8, 1/8 triplet or 1/16. **Tape** repeats are darker and saturate, with a slow wow; **Ping Pong** alternates left and right. |
| Reverb | Mix, Decay, Pre-Delay (0-200 ms), Tone, Room / Plate / Hall / Cathedral | Stereo feedback-delay-network reverb with modulated lines and a low cut on its input so palm mutes stay clear. |

## Tuner, transpose, tempo and levels

![Tuner](docs/tuner.png)

- **Tuner.** Chromatic, A4 = 440 Hz, from the low B of a five-string bass upwards. It mutes the output while it
  is open unless you switch that off in its corner, works on standby, hears a guitar on either input, and reads
  it before Transpose. CLOSE or **Esc** puts it away.
- **Transpose** shifts the guitar by up to an octave either way in semitones, to try a lower tuning without
  retuning. It adds between 3 and 30 ms of delay while it is shifting, and none at 0.
- **Tempo, Tap.** The delay's note values follow the host's tempo. Where there is none, which is always the case
  in the standalone app, they follow the TEMPO box (40 to 300 BPM): drag it, roll the wheel over it,
  double-click to type, or tap. From the keyboard, the arrow keys move it and Return opens it for typing. It is
  saved with the session and presets leave it alone.
- **Click** is a metronome at that tempo, in the standalone app only, and always off when the app starts.
- **Meters.** IN shows the guitar after INPUT, OUT what leaves the plug-in. The last two lamps mean clipping.
- **CAL** sets INPUT for your guitar and interface: click it, then strum as hard as you play for three seconds.
  Your peaks then reach -12 dB, where the IN meter turns amber, the level the amp and the presets are voiced
  for. It leaves INPUT alone when nothing is played, and says so when the guitar arrives already clipped or
  is too quiet for INPUT to make up (then the gain has to come from the interface).

## Presets

Twenty-six presets plus Default, grouped by genre in the preset menu. The names are allusive; the table says
whose tone each one is aiming at. They are voiced from what is publicly known about those rigs, not matched by
ear against the records, so treat them as starting points. Each is trimmed to come out as loud as Default, so
changing preset does not change the volume.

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
| Thrash metal | Cowboy Scoop | Pantera | Razor-edged groove scoop, carved with the graphic equaliser |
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
| Leads & ambient | Gothenburg Lead | In Flames, At the Gates | Melodic lead with a dotted-eighth echo that follows the tempo |
| Clean & crunch | Fade to Clean | Metallica's clean intros | Clean channel, compressor, chorus, hall; condenser off the cap |
| Clean & crunch | Frostbitten Arpeggio | Black metal interludes | Clean channel into tape echo and a cathedral; condenser six inches back |
| Clean & crunch | Iron Gallop | Iron Maiden, classic heavy metal | Crunch channel, EL34, a ribbon blended under the dynamic mic |
| Clean & crunch | Sabbath Sludge | Black Sabbath, sludge and doom | Crunch channel with Mod, KT88, sag; ribbon towards the edge |

**In a VST3 host.** Where a host shows a program list of its own, that list has Default and the twenty presets
of 0.1.0. A VST3 host stores a program as a position along the list, so a longer list would make the Program
automation of a 0.1.0 session choose other presets. The six presets added in 1.0.0 are chosen in Leviathan's own
preset menu, which lists every preset in every format. An Audio Unit host lists all of them.

**Your own presets.** SAVE, or "Save preset as..." at the end of the preset menu, stores the current settings
as a `.levpreset` file in `~/Library/Audio/Presets/Leviathan Audio/Leviathan`. They appear in the menu after
the factory presets; the menu also deletes the current one and opens the folder, and a file copied into the
folder appears the next time the plug-in window opens. Presets leave Input, Output, Oversampling, Standby,
Transpose and the tempo alone: those belong to your rig and session, not to a tone.

## Full screen

The arrows in the top-right corner of the window toggle full screen.

- **Standalone app:** real macOS full screen, with the amp scaled up and centred on black. **F** toggles it, **Esc** leaves.
- **In a DAW (AU / VST3):** the plug-in window belongs to the host, so the button grows it to the largest size the display allows, with the backdrop turned black; press it again (or **Esc**) to go back.

The window can also be resized by dragging its corner.

## About box

The **i** in the top-left corner shows the version, the copyright and no-warranty notice, a link to this
repository, and the full text of the license and of the credits, which are built into the plug-in.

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

writes `build/installer/Leviathan-<version>-macOS-unsigned.pkg`: a standard macOS installer with a license
page and three optional components, installed for all users.

| Component | Installs to |
|---|---|
| Audio Unit | `/Library/Audio/Plug-Ins/Components/Leviathan.component` |
| VST3 | `/Library/Audio/Plug-Ins/VST3/Leviathan.vst3` |
| Standalone app | `/Applications/Leviathan.app` |

`Installer/uninstall.command` removes all three.

**Unsigned installers**, such as one from a build of your own that somebody else downloads, are blocked by
Gatekeeper: right-click the `.pkg`, choose Open, or allow it under System Settings > Privacy & Security. One
you built yourself opens normally on the Mac that built it.

**Signing and notarization** switch on when the script finds `DEVELOPER_ID_APPLICATION`,
`DEVELOPER_ID_INSTALLER` and, to notarize, `NOTARY_KEY_FILE` / `NOTARY_KEY_ID` / `NOTARY_ISSUER_ID` in the
environment (see the header of `Installer/build-pkg.sh`).

**Releases:** the version lives in `project(Leviathan VERSION ...)` in `CMakeLists.txt`. Pushing a matching
tag (`v1.0.0`) runs `.github/workflows/release.yml`, which builds the installer and publishes it as a GitHub
Release, signed and notarized if the repository secrets listed at the top of that file exist.

## Test

```bash
ctest --test-dir build --output-on-failure
```

runs two tests.

**`smoke`** runs audio through every preset, channel, routing mode, oversampling factor and switch, checks for
non-finite or out-of-range output and for state save and restore, and measures what the controls claim: the
channels' levels, each pedal (suppressor hiss rejection and chatter, compressor ratio, each overdrive voice's
response and aliasing, phaser notch count, equaliser bands, chorus, delay times and sync, reverb decay times),
the microphone model and cut filters, cabinet loading (in place for the first block, automated offline, faded in
without a step), the tail length reported to the host, the tuner and the transposer, tap tempo and click timing,
input calibration, user presets, and the loudness and peak level of every factory preset. It checks that audio
starts in silence with every preset (no thump from the amp finding its feet), that every switch on the audio
path makes no sound when it is thrown with nothing played, that the amp stays steady with
nothing played at oversampled rates up to 1.5 MHz, that the default microphone reproduces the cabinet formula
of 0.1.0, that a 0.1.0 session loads with the newer controls at their defaults, that the parameters and the
factory presets keep the order hosts and sessions saw in 0.1.0, and that the value a VST3 host stored for each
program of 0.1.0 still chooses it.

**`notices`** compares `LICENSES/` with the copies in the JUCE checkout the build uses, and fails when JUCE moves
to a version `THIRD-PARTY-NOTICES.md` does not name.

The smoke test program takes options (on Linux, run the two that build the editor under `xvfb-run -a`):

| Command | What it does |
|---|---|
| `LeviathanSmokeTest` | The audio checks |
| `LeviathanSmokeTest <folder>` | The audio checks, then builds the editor, checks it (pages, tooltips, tuner, About box, full screen) and renders every page and the app icon to PNG files in the folder |
| `LeviathanSmokeTest --ui <folder>` | Only the editor part |
| `LeviathanSmokeTest --levels` | Prints how loud each factory preset is and the trim that brings it level with Default |

## Web page

The [web page](https://denmanjohn-maker.github.io/Leviathan/) is the `docs/` folder, served by GitHub Pages
from `main`: plain HTML and CSS with one small script, and no build step. [`docs/DESIGN.md`](docs/DESIGN.md)
records its colours, type and components. Its pictures, and the screenshots at the top of this file, are made
from the renders of the test suite:

```sh
LeviathanSmokeTest --ui shots
python3 Tools/make_web_images.py shots    # needs Pillow
```

Use renders made on a Mac, since the lettering is drawn with the system's fonts. The Build workflow uploads
them from every run as `Leviathan-screenshots`.

## Where to tweak

| What | Where |
|------|-------|
| Gain staging, channels, clipping curves, tube voicings | `lev::AmpCore` in `Source/Dsp.h` |
| Cabinet voicings, microphone model, cut filters | `lev::cabVoicings()`, `lev::makeCabIR`, `lev::CutFilter` in `Source/Dsp.h` |
| Suppressor, overdrive, phaser, reverb | `Source/Effects.h` |
| Compressor, graphic equaliser, chorus, delay, transposer, tuner, tap tempo, metronome | `Source/Extras.h` |
| Parameters, ranges and units, presets and their level trims | `Source/PluginProcessor.cpp` |
| Layout, drawing, tooltips, About box | `Source/PluginEditor.cpp` |
| Shared artwork (tolex, brushed metal plates, pentagrams, lettering, app icon) | `Source/Artwork.h` |
| The web page | `docs/index.html`, `docs/styles.css`, `docs/site.js` |

## License

Leviathan is Copyright (C) 2026 Leviathan Audio.

It is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public
License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any
later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the
implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. The full text is in [`LICENSE`](LICENSE).

The downloads are built with JUCE and other software that stays under its own terms.
[`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md) lists each part and [`LICENSES/`](LICENSES) holds the texts;
the About box shows both. The source code of a release is the tag of the same number in this repository,
together with the JUCE version named in `CMakeLists.txt`.

VST is a registered trademark of Steinberg Media Technologies GmbH. Mac, macOS and Audio Units are trademarks of
Apple Inc. Other product and company names are trademarks of their owners. The bands named in the preset table
are there only to say what sound a preset aims at; Leviathan is not affiliated with or endorsed by any of them.
