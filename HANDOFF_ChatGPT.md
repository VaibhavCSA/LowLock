# Handoff: FEN!X LowLock v0.2.0 (for ChatGPT as planner)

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

## v0.2.0 changes (from Vaibhav's first FL Studio test, 30 Nov 2026)
FL test findings: (1) first routing fed the bass into the sidechain, so the overlay showed one line and a fake 100% sum; (2) with correct routing the bass was an offbeat Serum bass, silent under the kick, and the graph hatched "cancels" over a near-zero bass; (3) with the kick muted the graph froze.
- **SIDECHAIN DUCK** switch (param `duck`, default on): off = no ducking at any AMOUNT; phase/delay still use the kick. AUTO MIX turns it back on when it applies a curve.
- **Misrouting detector:** engine tracks |corr(sidechain, main input)| per 250 ms (`Engine::scSameAsMain`); above 0.95 the header pill reads `SC: = BASS !` and the overlay shows a warning banner.
- **SPLIT view** (param `splitView`): kick lane above bass lane, each auto-scaled; the bass lane shows its gain factor.
- **Free-running graph:** no kick for 1 s, then bass-only captures marked `ScopeFrame::freeRun`; meters are not updated from them and the PHASE readouts show "waiting for kick".
- **Hatch fix:** adds/cancels shading only where both kick and bass are above 6% of the peak; bass line is drawn on top of the kick; label "BASS SILENT UNDER KICK" when bass < 3% of the kick.
- Version is now taken from CMake (`project(... VERSION 0.2.0)` -> `LOWLOCK_VERSION`).
- Tests: 31/31 pass (3 new: misrouting detector, free-run without fake metrics, DUCK off null test at -300 dB). pluginval strictness 10 passes on Linux VST3.
- CI: macOS job moved to `macos-latest` (macos-14 image retired); new native **Windows-ARM64** job (`windows-11-arm`, pluginval skipped - no ARM64 build of pluginval). Vaibhav's PC is Windows on ARM.

## NOT verified yet
- No Windows or Mac binary has been built yet. That needs the GitHub repo plus Actions, or a local build.
- Not yet tested inside FL Studio or Logic. Sidechain routing in a real DAW needs a manual check.
- The CLAP build is not validated: the clap-validator run was blocked in the sandbox.

## Suggested next steps (ordered)
1. Repo is live at `VaibhavCSA/LowLock`. Claude cannot push (Claude GitHub App not installed), so Vaibhav pushes bundles/patches by hand. Check the Actions run is green on all 4 jobs.
2. Manual DAW test in FL Studio (Windows ARM64 build): kick insert -> bass insert as "Sidechain to this track", test with a bass that overlaps the kick (rolling bass or long held note), AUTO MIX on a real kick+bass loop, CPU usage, latency compensation.
3. Fix whatever the DAW test finds. Then consider:
   - 3 independent curves for MULTI
   - A/B compare
   - undo
   - resizable UI
4. An installer (Inno Setup for Windows, pkg for Mac) and notarisation if it will be shared.

## Build
`cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release`
