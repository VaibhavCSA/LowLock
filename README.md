# FEN!X LowLock: kick & bass aligner

LowLock goes on your **bass** with the **kick routed to its sidechain**. It does three things:

- Lines up the bass with the kick using delay, phase and polarity.
- Ducks the bass under each kick with a drawable volume curve.
- Checks whether the result is good for phase, balance and kick room.

It builds as VST3 (Windows / macOS), AU (macOS), CLAP, and a standalone app, from one JUCE/C++ codebase.

## Quick start
1. Insert **FENIX LowLock** on the bass track.
2. Send the kick to the plugin's sidechain input:
   - **FL Studio:** route the kick mixer track to the bass mixer track as a "sidechain to this track", then pick it in the plugin's input settings.
   - **Ableton:** use the plugin's Sidechain section.
   - **Logic:** use the Side Chain menu in the header.
3. Play a loop with kick and bass, then press **AUTO MIX**. It listens for 4 s and then sets:
   - phase and delay
   - bass type
   - sidechain curve, depth and band amounts
   - bass level
   - SUB MONO
4. Fine-tune on the **PHASE** and **SIDECHAIN** pages. The verdict on **ALIGN** shows phase, balance and kick room.

Nothing changes until you press AUTO MIX. **FOLLOW** is off by default.

## Pages
| Page | What's there |
|---|---|
| ALIGN | AUTO MIX ring, status steps, KICK & BASS verdict, PHASE MATCH, SC AMOUNT / BASS LEVEL / BASS TONE / MIX, BASS TYPE keys |
| PHASE | Kick/bass overlay (light = adds, hatched = cancels only where both are sounding), SPLIT view (kick lane above bass lane, each auto-scaled), bass-only free-run when no kick arrives, 4-beat clash map, DELAY and PHASE, AUTO ALIGN, FOLLOW, PER HIT, polarity invert, TOGETHER readout, ALIGN BAND, SMOOTH, FOLLOW SPEED |
| SIDECHAIN | SIDECHAIN DUCK on/off (off = no ducking, phase/delay still use the kick), drawable volume curve over the kick and bass (drag, double-click to add, right-click to remove), FROM KICK, presets, CLASSIC / MULTI / SPECTRAL modes, BEAT / KICK / MIDI triggers, LENGTH, AMOUNT, CURVE, CROSSOVER, ATTACK, LOOKAHEAD, multiband depths, KICK ROOM |
| SETTINGS | What AUTO MIX may change, latency mode (NORMAL 90 ms / SHORT 38 ms / LIVE 0 ms), linear-phase split, low-end view, sub mono, polarity, theme colour |

## How it works (DSP)
- **Phase rotation:**
  - Two first-order all-pass filters are tuned so the bass is shifted by exactly the requested angle at ALIGN BAND (default 55 Hz). The magnitude stays flat, with 0 latency.
  - Angles over 180° use polarity flip plus (angle − 180°), so the filter settles in under 3 ms.
  - Two rotators crossfade over 10 ms, so phase changes and PER HIT jumps don't click.
- **Delay:** cubic-interpolated delay line. Negative delays (moving the bass earlier, up to −10 ms) use the latency the plugin reports to the host.
- **AUTO ALIGN / AUTO MIX:**
  - Both signals are low-passed without adding phase shift. A joint search over delay and phase runs at about 4 kHz, then is refined at full rate with parabolic interpolation.
  - The score is phase coherence per 10 ms frame, weighted by where kick and the ducked bass actually sound together.
- **PER HIT:** at each kick, LowLock looks ahead and picks the best phase for that hit, then crossfades to it just before the kick plays. This works for basses that run freely against the kick (NORMAL / SHORT only).
- **Sidechain:**
  - **CLASSIC:** one curve ducks everything under CROSSOVER. The split is high-pass plus remainder, so it reconstructs perfectly.
  - **MULTI:** three bands split at 120 Hz and 1 kHz with linear-phase FIR filters run through an FFT convolver. It switches to a zero-latency split in LIVE mode.
  - **SPECTRAL:** STFT mask with sqrt-Hann windows at 75% overlap that ducks only the frequency bins where the kick dominates.
  - All three run in parallel and crossfade, so you can switch modes during playback.
- **SUB MONO:** everything below 100 Hz is folded to mono with an 8th-order split. Stereo above that is untouched.

## Verified (run `LowLockHarness --test`)
28 automated checks, including:
- Phase rotator lands on the requested angle within 0.01°, with a flat magnitude.
- Null test below −90 dB in all 9 combinations of mode and latency.
- Reported latency matches the actual latency exactly.
- AUTO ALIGN finds a 2.00 ms late bass (to within 0.01 ms) and fixes a 90° offset (match 0% → 99.8%).
- Sidechain ducks to −30 dB under the kick and comes back to 0 dB.
- SPECTRAL ducks 60 Hz while leaving 2 kHz within 0.01 dB.
- SUB MONO removes out-of-phase sub.
- Bass-type detection works.
- PER HIT raises kick-window correlation from −0.13 to 0.99.
- State save and restore works.

The VST3 also passes **pluginval at strictness 10**, including the editor tests.

## Build
Requirements: CMake ≥ 3.22 plus one of:
- Visual Studio 2022 (Windows)
- Xcode 14+ (macOS)
- GCC/Clang (Linux)

JUCE 8.0.4 and clap-juce-extensions are downloaded automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```
Plugins end up in `build/LowLock_artefacts/Release/{VST3,AU,CLAP,Standalone}`.

**GitHub Actions** (`.github/workflows/build.yml`) builds Windows, macOS (universal) and Linux on every push, runs the tests and pluginval, and uploads ready-to-install zips as build artifacts.

## Install
- **Windows:**
  - Copy `FENIX LowLock.vst3` to `C:\Program Files\Common Files\VST3\`.
  - Copy `FENIX LowLock.clap` to `C:\Program Files\Common Files\CLAP\`.
  - In FL Studio, rescan plugins.
- **macOS:**
  - Copy `.vst3` to `~/Library/Audio/Plug-Ins/VST3/`, `.component` to `~/Library/Audio/Plug-Ins/Components/`, and `.clap` to `~/Library/Audio/Plug-Ins/CLAP/`.
  - The builds are ad-hoc signed, not notarised. If macOS blocks them, run `xattr -dr com.apple.quarantine <file>`.

## Troubleshooting
- **Header shows `SC: = BASS !` and the graph says SIDECHAIN = MAIN INPUT:** the sidechain is getting the bass itself. Route the *kick* insert to the bass insert as "Sidechain to this track".
- **White bass line is flat / "BASS SILENT UNDER KICK":** your bass isn't playing while the kick plays (e.g. an offbeat bass). Nothing clashes, so there's nothing to align. Leave DELAY and PHASE at 0.
- **Graph says "NO KICK · BASS ONLY":** no kick has arrived for 1 s. Unmute the kick or check the routing.
- **Ducking by hand (e.g. with ShaperBox):** turn SIDECHAIN DUCK off and keep LowLock for phase/delay.

## Known limits (v0.2)
- MULTI uses one curve with a depth per band, not three fully separate curves.
- SPECTRAL needs NORMAL or SHORT latency mode. In LIVE mode it runs as MULTI.
- In LIVE mode the bass can only be delayed, not moved earlier.
- There is no licence or activation system. This is your own tool.
