# openValkyrie

**`openValkyrie`** is a clean-room 32-voice, 3-oscillator modern trance & electronic music synthesizer (**VST3 / AU / LV2 / CLAP / Standalone**) featuring an integrated **16/32-Step Stereo Audio Trancegate**, **27-mode Zero-Delay-Feedback (ZDF) resonant filter**, **5-mode tempo-synced Arpeggiator**, **Built-in Analog Unison**, **4-mode Stereo Tempo Delay**, **Lush Modulated Hall Reverb**, and native **`'VGRD'` `.fxb` / `.fxp` soundbank import and export**.

![openValkyrie Main Rack Interface](docs/screenshots/preview.png)

![openValkyrie Stereo Trancegate, Arpeggiator & Performance Deck](docs/screenshots/trancegate_arp.png)

---

## Key Features

- **3 Oscillators × 42 Waveforms + `Fatness` (`VCS 1..10`)**:
  - **32 Classic Waveforms (`00..31`)**: `Off`, `Square`, `Square 67%`, `Sawtooth`, `Peak (1% PW)`, `Peak PWM`, `Combed Sqr 1..3`, `Saw + Sine`, `Sine`, `Pulse PWM`, `Pulse Double`, `Pulse Triple`, `Bi-Pulse`, `FM Pulse`, `PWM Saw`, `Bi-Saw Tight`, `Bi-Saw Wide`, `Synced Saw`, `Bright Saw 1..2`, `Bright Trance Saw`, `Tri / Saw Morph`, `Sin / Peak Morph`, `Morph Sine`, `FM Sine`, `AM Sine`, `Bell Ring (R2)`, `Digital Harmonics`, `Synced Noise`, `Chip LFSR Noise`.
  - **10 Extended Modern Waveforms (`32..41`)**: `Hi-Pass Noise`, `White Noise`, `Async PWM`, `FM Simple 1..3`, `Mirror Fold`, `Nasty Scream`, `Sinebend`, `Vowel Yay`.
  - **Switchable Engine Character**: **`2004 Vintage`** (crisp early-2000s single-cycle table presence) vs. **`Modern HQ`** (PolyBLEP & bandlimited mipmap anti-aliased synthesis).
  - **In-Oscillator `Fatness` & `VCS` (`1x..10x`)** detuned stereo sub-oscillators with free-running analog phase option.
- **Built-in Analog Unison**:
  - Multi-voice stack (`2..12` voices) defaulting to **`Analog 60%`** calibration with a **ZDF ~210 Hz Body fundamental center crossover**, **Hermite analog card drift wander**, and **`±0.7071` equal-power 2-voice stereo panning** so sub-bass stays anchored dead-center while upper trance harmonics spread wide.
- **27-Mode Multimode ZDF Resonant Filter**:
  - Includes `Low 6/12/18/24 dB`, **`Ladder LP 24 dB`** (4-pole nonlinear transistor ladder with bass-compensated resonance), **`Dual Serial LP+BP`**, `Shaper Drive LP`, `Ladder HP 24 dB`, `Acid 18 dB LP`, `High 6/12/24 dB`, `Band 12/24 dB`, `Dual BP (- X - / - M -)`, `Formant Vowel` (A–E–I–O–U morph), `Notch 12 dB`, `Notch + Low`, `Band + Soft/Hard Shaper`, `Comb +/-`, `Phaser 4-Stage`, `Dual Peak Reso`, and `Screamer Drive LP`.
- **Integrated 16/32-Step Stereo Audio Trancegate**:
  - Independent **Left** and **Right** 16-step (or 32-step) rhythmic gate masks (`Mono` linked or `Stereo` ping-pong chopping), host PPQ phase-locked when transport plays or note-triggered when stopped, de-clicked exponential `Contour`, `Mix`, `Wet Level`, `Velocity` scaling, and `ALL / CLR / INV / ALT / RND` pattern macros.
- **5-Mode Arpeggiator & Fast Modulation**:
  - `Up`, `Down`, `Up / Down`, `Random`, and `Ordered` modes across `1..5` octaves with `Hold / Latch`, tempo sync (`1/1`..`1/32T`), and `Gate Length`.
  - `ENV 1` (Amp + bipolar Cutoff/Pitch/PWM), `ENV 2` (Mod + bipolar Pitch/PWM/Cutoff/Resonance), and `LFO 1 / 2 / 3` (`Sine`, `Triangle`, `Saw`, `Square`, `S&H`, `0.05..60 Hz` free or tempo-synced, `Retrig`).
- **Built-in FX Chain + Studio Post-FX & Safety Limiter**:
  - Warm asymmetric `Amp Drive` + `Stereo Spread` -> **4-Mode Tempo Stereo Delay** (`Mono`, `Stereo`, `Ping-Pong`, `Widen` with HP/LP feedback damping) -> **Stereo Trance Reverb** (`Classic` vs. `Lush Modulated Hall`) -> optional Studio `Post-FX Rack` -> `Safety Limiter` (`Off`, `Soft Clip`, `Brickwall`, `Lookahead`).
- **Native `'VGRD'` `.fxb` / `.fxp` Soundbank Support**:
  - Bundled with the 128-patch **Alan M Bank A** startup soundbank (`GAT`, `LD`, `ARP`, `BAS`, `PLK`, `PAD`, `SYN`, `FX`) and supports drag-and-drop or Patch Browser loading/saving of `'VGRD'` `.fxb`, `.fxp`, and `.zip` banks with lossless 16-bit Left/Right Trancegate bitmask preservation.

---

## Building from Source

Requires **CMake 3.22+** and a **C++17** compiler (Xcode / Clang on macOS, MSVC 2022 on Windows, GCC 11+ / Clang on Linux).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j 8
ctest --test-dir build --output-on-failure
```

---

## License

Released under the **GNU Affero General Public License v3.0 (AGPL-3.0)**. See [LICENSE](LICENSE), [THIRD_PARTY.md](THIRD_PARTY.md), and bundled font licenses in `fonts/OFL-*.txt`.
