# ShiftForge (v0.1 prototype)

A pitch + frequency shifting effect for sound design: monsters, magic, sci-fi, UI, robots, weapons and vehicles.
Built with JUCE 8 (VST3, AU on macOS, Standalone).

## Signal flow

```
input ─(+ feedback)─► Pitch Shift ─► Frequency Shift ─► Echo line ─► wet ─► Mix ─► Output
                         ▲                                  │
                         └──────── tanh + DC block ◄────────┘   (the shifters sit INSIDE the feedback loop)
```

- **Pitch Shift** – two-tap crossfaded delay-line shifter (±24 st + fine, grain 10–200 ms). Gritty, characterful, zero latency.
- **Frequency Shift** – single-sideband (Hilbert) shifter, ±2000 Hz. Positive = every partial moves up by N Hz, so harmonics become inharmonic.
  *Stereo Spread* sends the left channel +N Hz and the right −N Hz.
- **Echo / Feedback** – because the shifters are inside the loop, every repeat is shifted again (shimmer, endless rise/fall).
- **Modulation** – 2 LFOs (sine, triangle, saw up/down, square, sample & hold, smooth random; 0.01–200 Hz) and an
  envelope follower, each routable to Pitch (±24 st) and Frequency (±2000 Hz).
- 11 starter presets (Monster Growl, Magic Shimmer, Laser Zap, Robot Voice, ...).

Notes: the pitch shifter's wet signal is not latency-compensated (it averages ~half a grain), so Mix < 100 % gives a slight
comb/phasing character -- usually desirable for design work, but print wet-only for tight layering.
Grain lengths that are not a whole number of the source's periods add sidebands at the grain rate (an inherent trait of this algorithm).

## Build

Requires CMake 3.22+ and a C++17 compiler. JUCE is downloaded automatically.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSF_COPY_AFTER_BUILD=ON
cmake --build build --config Release
```

`SF_COPY_AFTER_BUILD=ON` copies the VST3 into your system plugin folder. Otherwise find it in
`build/ShiftForge_artefacts/Release/VST3/`.

**No compiler?** Push this folder to a GitHub repository; the included workflow (`.github/workflows/build.yml`)
builds Windows and macOS binaries and attaches them as downloadable artifacts under the Actions tab.
Unsigned macOS plugins may need: `xattr -cr ShiftForge.vst3` after download.

## DSP tests (no JUCE needed)

```
g++ -std=c++17 -O2 -o dsp_test Tests/dsp_test.cpp && ./dsp_test && python3 Tests/analyze.py
```

Checks: freq shift lands exactly +/-N Hz (image rejection ~49 dB), pitch shift lands on target (+12/-12/+7 st), stereo spread, bypass
transparency, and feedback stability with all modulation at maximum.

## License note

JUCE is AGPLv3 or commercial. Fine for personal use; if you distribute the plugin you must either open-source it
under AGPLv3 or buy a JUCE license.

## Roadmap ideas

Formant shift, multiband shifting, tempo-synced LFOs, drawable curve envelope (Doppler / power-down),
MIDI-played pitch, a quantise-to-scale mode for UI sounds, oversampling around the frequency shifter, a nicer UI.


---

## v0.2 additions

- **Modulation matrix** -- LFO 1, LFO 2, LFO 3, the envelope follower and the curve envelope each have 3 routing slots:
  *Target* (any parameter with a target label), *Depth* (fraction of the target's full range) and *Polarity*:
  **Bipolar** swings +/- around the knob value, **Uni (+)** only pushes it up, **Uni (-)** only pushes it down.
  The direct "> Pitch" / "> Freq" knobs on LFO 1/2 and the envelope follower are kept as a separate, audio-rate route.
  Slots are evaluated at ~1.5 kHz; for fast pitch/frequency modulation (growls above ~25 Hz) use the direct routes.
- **On/off per section** (Pitch, Formant, Frequency, Echo, LFO 1-3, Envelope, Curve). A switched-off modulation source outputs 0,
  so its slots do nothing. **Bypass** in the Output section crossfades to the latency-aligned dry signal and is exposed to the host.
- **Width** 0-200 % (mid/side) in the Output section. 0 % = mono.
- **Formant shift** (spectral-envelope warp; adds ~2048 samples of latency, reported to the host) and a **drawable curve envelope**
  (loop or one-shot, triggered by input level or free-running) that can drive Pitch / Freq / Formant directly or any parameter through its slots.
- **Live displays** for every LFO, the envelope follower and the curve playhead.
- **MIDI learn** on every control: right-click a knob, menu or switch -> *MIDI Learn*, then move a knob/fader on your controller.
  Mappings are stored with the project. (The track needs MIDI input routed to the plugin; some hosts do not deliver MIDI to effects.)
- **UI scale** 100 / 125 / 150 / 175 / 200 % (also resizable by dragging the corner).
- **User presets**: *Save...* in the header writes a `.sfpreset` file; *Folder* opens the preset folder
  (macOS: `~/Library/Application Support/ShiftForge/Presets`, Windows: `%APPDATA%\ShiftForge\Presets`). Bypass and MIDI mappings are not part of a preset.

### Tests

```
g++ -std=c++17 -O2 -o dsp_test Tests/dsp_test.cpp && ./dsp_test && python3 Tests/analyze.py        # DSP only, no JUCE
cmake --build build --target sf_processor_test && ./build/sf_processor_test                       # the real processor (21 checks)
SF_SNAPSHOT=editor.png ./build/sf_processor_test                                                  # also renders the editor to a PNG
```
