# Handoff: FEN!X LowLock v0.1 (for ChatGPT as planner)

## What it is
LowLock is a JUCE 8 / C++17 kick-and-bass aligner plugin: VST3 (Win/Mac), AU (Mac), CLAP and Standalone.
It goes on the bass, with the kick on the sidechain.
Features are equivalent to Sample Agency BassAlign, but the GUI and branding are our own (FEN!X, dark orange theme).

## Status: DONE in v0.1
- **DSP** in `Source/Dsp/`:
  - delay and phase rotation (all-pass, crossfaded)
  - AUTO ALIGN, FOLLOW, PER HIT
  - sidechain modes CLASSIC / MULTI (linear-phase FIR via FFT convolver) / SPECTRAL (STFT)
  - BEAT / KICK / MIDI triggers, curve editor data, SUB MONO
  - latency modes NORMAL 90 ms / SHORT 38 ms / LIVE 0 ms
- **AUTO MIX**, in `Analysis.cpp`, sets:
  - BPM
  - delay and phase
  - bass-type detection
  - curve from the kick
  - band depths
  - bass level
- **GUI** in `Source/Gui/` and `PluginEditor.cpp`: 4 pages (ALIGN / PHASE / SIDECHAIN / SETTINGS) and 4 accent themes.
- **Tests:** `Tests/Harness.cpp`. `LowLockHarness --test` runs 28 checks, all passing. They are also clean under AddressSanitizer.
- **pluginval:** strictness 10 passes on Linux VST3, including the editor tests.
- **CI:** `.github/workflows/build.yml` builds Windows, macOS (universal, ad-hoc signed) and Linux, runs the tests and pluginval, and uploads artifacts.

## NOT verified yet
- No Windows or Mac binary has been built yet. That needs the GitHub repo plus Actions, or a local build.
- Not yet tested inside FL Studio or Logic. Sidechain routing in a real DAW needs a manual check.
- The CLAP build is not validated: the clap-validator run was blocked in the sandbox.

## Suggested next steps (ordered)
1. Create the repo `VaibhavCSA/fenix-lowlock`, push, and check that the Actions run is green on all 3 OSes.
2. Manual DAW test in FL Studio (Windows): sidechain routing, AUTO MIX on a real kick+bass loop, CPU usage, latency compensation.
3. Fix whatever the DAW test finds. Then consider:
   - 3 independent curves for MULTI
   - A/B compare
   - undo
   - resizable UI
4. An installer (Inno Setup for Windows, pkg for Mac) and notarisation if it will be shared.

## Build
`cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`
