# Tempo Match

![Tempo Match logo](assets/tempo-match-logo.svg)

A free plugin that tells you the **BPM, key, and vibe** of a beat —
built for the community. Made by DEARI$ (Knoxville) with Chilli.
Source: https://github.com/ddouble3/tempo-match

Drop it on a track in Logic Pro, play the beat, hit **SCAN** — or just drag
an audio file (wav / mp3 / aiff / m4a / flac / ogg) onto the plugin window.
It never changes your sound; it only listens. The window is a tall,
channel-strip-style layout in an Apple-clean graphite/green/blue look:
BPM in a glowing ring, and a frosted card holding the key, the vibe,
similar artists, and a flow tip. All text is all caps. The logo and the
power button stack at the top-left; the power button bypasses it — no
capture, no analysis, audio untouched either way; it's also the host
bypass parameter, so it's automatable. When it's off, only the BPM
ring fill goes dull grey (and the power button itself) — everything
else keeps its colour. Switch between **COMPACT**
(220x400 — ring BPM, key, also-close alternate key, SCAN) and **FULL**
(300x560 — everything, including waveform, vibe, similar artists, and
the flow tip) with the pill at the top. The half-time reading always
shows, and the mode is remembered with your project. The window follows
your system appearance: dark mode is the graphite look, light mode is
the same layout on white — flip your Mac or Windows theme and it
follows within a couple of seconds.

- **AU** for Logic Pro / GarageBand on Mac
- **VST3** for FL Studio, Ableton, Reaper, Cubase, etc.
- **Standalone** app if you just want to check files without a DAW

## How it works

Same engine as the Python prototype it grew from:

- **BPM:** spectral-flux onset envelope → autocorrelation over 50–200 BPM,
  weighted toward common tempos, with sub-frame interpolation. It also shows
  the half/double-time readings (140 vs 70), because trap beats live there.
- **Key:** the audio's energy is folded into 12 pitch classes (a chromagram)
  and matched against Krumhansl–Schmuckler major/minor key profiles. The
  closest alternate keys are shown too — relative major/minor pairs
  (A minor vs C major) are the usual close call.
- **Vibe + flow tip:** a rough guess from tempo band + major/minor, shown
  as a vibe name, similar artists, and a tip for how to rap/sing on it —
  e.g. 140 BPM minor reads **DARK TRAP**, similar to Lil Baby and Future,
  "ride it half-time with short, punchy bars..."; 86 minor reads
  **SLOW EMOTIONAL R&B**, similar to Drake and The Weeknd; 155+ reads
  **RAGE / HYPER ENERGY**. It's a tempo+key estimate to spark ideas, not a
  measurement of the actual sound.

## Build it on a Mac (for Logic Pro)

You need two free tools first:

1. **Xcode** — from the Mac App Store. Open it once and accept the license.
2. **CMake** — from https://cmake.org/download/ (or `brew install cmake`).

Then, in Terminal, from this folder:

```bash
cmake -B build -G Xcode
cmake --build build --config Release
```

First configure downloads JUCE automatically (pinned to 8.0.7) — that part
takes a few minutes. The build is a **universal binary** (Apple Silicon +
Intel), so it runs on any modern Mac.

Because `COPY_PLUGIN_AFTER_BUILD` is on, the finished plugins install
themselves to:

- AU: `~/Library/Audio/Plug-Ins/Components/Tempo Match.component`
- VST3: `~/Library/Audio/Plug-Ins/VST3/Tempo Match.vst3`

### Load it in Logic Pro

1. Quit and reopen Logic (or Logic Pro → Settings → Plug-in Manager →
   **Reset & Rescan Selection**).
2. On any audio track, click an empty Audio FX slot →
   **Audio Units → Dearis → Tempo Match**.
3. Play your beat for 15–30 seconds, hit **SCAN**.
   Or drag a beat file straight onto the plugin window.

### Validate the AU (optional, proves Logic will accept it)

```bash
auval -v aufx Dbkf Dris
```

You want to see `AU VALIDATION SUCCEEDED` at the end.

## Build on Windows (VST3 / Standalone)

Install Visual Studio 2022 (Desktop development with C++) and CMake, then:

```bat
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The VST3 copies to `C:\Program Files\Common Files\VST3\` (may need an
admin terminal), and the Standalone `.exe` lands in the build folder.

## Known limits (honest ones)

- These are **estimates, not gospel.** Dense samples, key changes, swing,
  or very sparse drums can throw either number off.
- **Half/double-time:** a 140 BPM trap beat and a 70 BPM reading are the
  same pulse. The plugin shows all candidates — pick by feel.
- **Relative major/minor:** A minor and C major share the same notes, so
  they score close. The alternates line shows you the runner-up.
- **Vibe + flow tip:** tempo+key only. A bright, happy beat at 140 minor
  still gets called dark trap. Treat it as a starting guess.
- Live Scan analyzes up to the last **30 seconds** that played through the
  plugin. Dropped files analyze up to the first 2 minutes.
- Sharing the built plugin with other people (outside your own Mac) needs
  Apple code-signing + notarization, or macOS will warn them. Building it
  yourself from this source always works.

## License / intent

Free for the community. Use it, share it, learn from the code.
Built with [JUCE](https://juce.com) — check JUCE's licensing terms if you
ever distribute builds commercially.
