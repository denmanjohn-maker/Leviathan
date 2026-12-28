# Changelog

What changed in each release of Leviathan. The release workflow puts the section for a version on its GitHub release page.

<!-- Keep each paragraph and each list item on one line: the release page shows line breaks as they are written. -->

## 1.0.0

The first full release: everything since 0.1.0. Sessions saved with 0.1.0 open with the sound they had (see Compatibility below).

### New

- **Three channels.** Clean and Crunch join Lead, for intros, interludes and classic rhythm sounds.
- **Four more pedals**, eight in all on two pages: a compressor, a nine-band graphic equaliser between the power amp and the cabinet, a stereo chorus, and a stereo delay (Digital, Tape or Ping Pong) that can follow the tempo.
- **Miked cabinets.** A CAB page with a dynamic, ribbon or condenser microphone on each cabinet, moved across the cone and back from the grille, a low cut and a high cut after the blend, a polarity switch for cabinet B, and a graph of each cabinet's response and of what comes out.
- **Tuner.** Chromatic, from the low B of a five-string bass upwards. It mutes the output while it is open, works on standby, and closes with Esc.
- **Transpose** by up to an octave either way, to try a lower tuning without retuning.
- **Tempo and tap tempo** for the delay where the host gives no tempo, and a metronome in the standalone app.
- **Level meters and CAL.** Input and output meters with clip lamps, which keep working on standby, and a button that sets INPUT from three seconds of your hardest strumming.
- **Your own presets**, saved as `.levpreset` files and listed in the preset menu.
- **Six more factory presets**: Cowboy Scoop, Gothenburg Lead, Fade to Clean, Frostbitten Arpeggio, Iron Gallop and Sabbath Sludge. That makes 26, plus Default. In a VST3 host they are chosen in Leviathan's own preset menu (see Compatibility).
- **Tooltips** on every control, and controls that read in real units (ms, Hz, dB, %, inches) in the window and in the host's automation list. Every control also carries a name for screen readers.
- **About box** with the version, the license and the credits.

### Changed

- **Factory presets are level-matched.** Each comes out as loud as Default, so choosing one of the 0.1.0 presets again changes its volume by between -4.5 and +2.5 dB. Saved sessions keep the level they had.
- **The cabinet level is the same at every sample rate.** 0.1.0 was 0.4 dB quieter at 44.1 kHz and 3 dB louder at 96 kHz than at 48 kHz; both now match 48 kHz.
- **The cabinet controls moved** from REAR to the new CAB page.
- **Offline bounces follow cabinet and microphone automation** at the block in which it is written. Before, a change waited for a timer and could land late, or not at all, in a fast bounce.
- **The tail length reported to the host follows the settings** (phaser, cabinet, delay, reverb) instead of a fixed ten seconds, so an offline bounce is not cut off before a long reverb or delay has died away. On standby, where nothing rings on, it is zero.
- **License.** Leviathan is now free software under the GNU Affero General Public License, version 3 or later. The installer shows the license, and the credits for the software it is built with are in `THIRD-PARTY-NOTICES.md` and in the About box.

### Fixed

- Choosing another cabinet or loading an impulse response while audio was running loaded it into the convolver the audio thread was using. Cabinets are now built aside and handed over.
- The cabinet is in place for the first block after playback starts. Before, it arrived a moment later, so an offline bounce could begin without it. The same holds when the host restores a session, or chooses a program, after it has prepared playback.
- **A missing impulse response is shown.** When the file a session or a preset names is not there, or cannot be read, its button reads MISSING or UNREADABLE and the tooltip gives the path. Before, the first cabinet played in its place without a word.
- **Text that is no number is turned away.** "nan" typed for a control, or found in a saved session, was taken for a number and went on into the amp's filters: 0.1.0 then put out nothing usable until audio was restarted. Such text now leaves the control at its default.
- **No thump when audio starts.** The amp's valve stages started a long way from where they rest, so starting audio put out a thump of up to about -6 dBFS with nothing played, and a long reverb carried it on for seconds. The amp, the overdrive, the phaser and the suppressor now start where silence leaves them, and a session begins in silence. The suppressor therefore starts closed when it is on: a note on the very first sample of a bounce gets its usual attack (0.7 ms as a gate, 2 ms as an expander), as a note after any silence does.
- **Switches are silent.** Changing the power valves, switching the power amp, the overdrive, the phaser or the cabinets in or out, changing the routing, or coming off standby could let out a thump, or a burst of whatever was sounding when that part was last switched off: up to -8 dBFS with nothing played. The amp now fades out for a few milliseconds, is set up afresh at rest and fades back in, and a pedal or cabinet that is switched off is emptied. With nothing played a switch makes no sound; under a held note it is a dip of about a hundredth of a second. Changing the channel works the same way.
- **No offset with the power amp off.** With POWER AMP switched off, the preamp left a constant offset of -32 dBFS on the output whenever the suppressor was off or open (measured with the cabinets bypassed). The preamp now leaves through a coupling capacitor (a 10 Hz high-pass), as it reaches the power amp otherwise.
- **The amp's filters are computed in double precision.** In single precision the low filters lost accuracy at oversampled rates. At the default 4x the amp's output carried an error 30 to 50 dB below the signal, the Lead channel hummed faintly at rest with the suppressor off, and in a 192 kHz session with 8x oversampling the output could run away with nothing played. Double precision agrees with extended precision to 159 dB or better at every rate tried, and costs no measurable processor time.

### Compatibility

- A session saved with 0.1.0 loads with every newer control at its default and keeps its sound. Rendered at 48 kHz, 32 sessions saved by 0.1.0 come out within 0.03 dB of their old level and within 0.4 dB in every third-octave band (0.07 dB for the typical session). They are not the same sample for sample: what differs is the rounding error of the old single-precision filters (see Fixed) and, with POWER AMP off, the new 10 Hz high-pass, which takes 0.2 dB off at 50 Hz. At other sample rates the cabinet level differs as well, as described above.
- Parameter IDs, ranges and defaults, and the numbers of the factory presets, are those of 0.1.0. The newer parameters and presets are added after them.
- A VST3 host's own program list keeps the 21 entries it had in 0.1.0. Such a host stores a program as a position along the list, so with a longer list the Program automation written with 0.1.0 would choose other presets. The six newer presets are chosen in Leviathan's preset menu, which lists every preset in every format. An Audio Unit host knows a preset by its number and lists all 27.
- Requires macOS 10.15 or later. Audio Unit, VST3 and standalone app, for Apple silicon and Intel.

## 0.1.0

The first release: the Lead channel, eight cabinets with an impulse-response loader, the suppressor, overdrive, phaser and reverb pedals, and 20 presets plus Default.
