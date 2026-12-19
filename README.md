# ShiftForge (v0.3)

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


---

## v0.3 additions

### Re-orderable module chain
The five processing modules -- **Pitch Shift, Formant, Freq Shift, Delay, Filter Cut** -- can be put in any order. Click and hold a
module's **name** (the grip dots) and drag it left or right; the other boxes slide out of the way and the small number badge shows its
position. The **Output** box (Gain, Width, Mix, Bypass) always stays last. The order is saved with the project and with user presets.
Because the Delay's feedback loop wraps the whole chain, whatever sits before the Delay is re-processed on every repeat.
(The order switches instantly, so changing it while audio is playing can click once.)

### Modulation: drag sources onto knobs, rings show the result
- Every source header (**LFO 1, LFO 2, LFO 3, Envelope, Curve**) is a coloured chip. **Drag it onto any knob** to route it into the
  first free slot of that source (depth 35 %, bipolar -- adjust in the slot rows). While you drag, valid knobs glow.
- Knobs with modulation get a **ring in the source's colour**: the arc is the range the source can add (both sides for bipolar, one side
  for Uni +/-), the dot is the live position. The "> Pitch" / "> Freq" amount knobs on the sources show up on the Pitch / Freq Shift knobs too.
- Right-click a knob: *Modulate with* (menu alternative to dragging) and *Remove ... modulation*.
- **LFO 3 Delay** (0-5 s): after a retrigger -- a MIDI note-on, the transport starting, or the input starting after silence -- LFO 3 stays
  neutral for the delay time, then fades in from phase 0. At 0 ms LFO 3 free-runs as before.

### Modules
- **Every module has its own Mix** (Pitch, Formant, Freq Shift, Delay, Filter Cut); Output order is now Gain, Width, Mix.
- **Delay** (was Echo / Feedback): time mode **Msec / Note / Dotted / Triplet** with note values 1/1 ... 1/64 from the host tempo
  (120 bpm if the host gives none). Repeats stay on the grid even when the Formant stage (which has latency) sits before the Delay.
- **Formant**: shift +/-24 st. *Detail* is replaced by **Character**: 48 profiles in 8 categories x 6 -- Creatures (Ogre, Troll, Goblin, Demon,
  Dragon, Ghoul), Robots (Vocoder, Metal Tube, Android, Servo, Mech Suit, Tin Bot), Animals (Bird, Cat, Dog, Frog, Whale, Insect),
  Devices (Telephone, Radio, Walkie, Megaphone, Old TV, Tiny Speaker), Vehicles (Engine, Diesel, Motorbike, Jet, Helicopter, Train),
  Sci-Fi (Plasma, Force Field, Alien, Hologram, Warp Core, Laser), Spaces (Small Tube, Long Pipe, Bottle, Barrel, Tunnel, Cave),
  Materials (Metal Plate, Glass, Wood, Stone, Plastic, Ice). Profiles are zero-phase spectral colourings (resonances, tilt, band limits, combs) applied inside the
  formant FFT, so they add **no extra latency, no phase distortion** and cost almost nothing. The Character knob is the amount.
  **Grit** adds pre-emphasised, anti-aliased saturation (even + odd harmonics) and, above 50 %, bit / sample-rate crush.
  These are hand-built spectral shapes, not measured impulse responses -- tune by ear.
- **Filter Cut**: Low Cut and High Cut (20 Hz - 20 kHz), each with its own slope **12 / 24 / 36 / 48 / 72 / 96 dB/oct or Brickwall (192 dB/oct)**, plus Mix.

### Bypass, locks, randomiser
- **Bypass** greys out every module and source box and shows their On switches disengaged (the real settings are kept and come back when you leave bypass).
- **Padlock** on each module: locked modules (and their position in the chain) are not touched by **RANDOMISE**. The randomiser changes On states, all
  module parameters, character profiles and (with **Shuffle order** on) the order of the unlocked modules. It never touches the Output section,
  the modulation sources or the routing slots.

### Notes
- The plugin reports a fixed latency (2047 samples at 48 kHz, 4095 at 96 kHz) at all times; the dry path is aligned to it.
- Slot modulation runs at ~1.5 kHz control rate; use the direct "> Pitch" / "> Freq" knobs for fast growl-rate modulation.
- Fixed in this version: delay-time changes could leave the echo a few samples off the set time (float smoother stall).
- Old projects still load; the removed *Formant Detail* control is ignored. The v0.2 "Echo" parameters keep their ids.

### Tests

```
g++ -std=c++17 -O2 -o dsp_test Tests/dsp_test.cpp && ./dsp_test && python3 Tests/analyze.py        # DSP: 67 checks, no JUCE
cmake --build build --target sf_processor_test && ./build/sf_processor_test                       # real processor + editor: parameters, order, drag, randomiser, routing, bypass
SF_SNAPSHOT=editor.png ./build/sf_processor_test                                                  # also writes editor.png and editor_bypass.png
```
(Headless Linux needs `xvfb-run -a` in front of the processor test.)
