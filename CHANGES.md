# Changelog

## v1.1.1 (2026-12-30)

- **Interactive MIDI Learn on Every Parameter**: Added top-level `MIDI Learn` / `Cancel MIDI Learn` and `MIDI Unlearn (CC N)` actions to single- and multi-parameter context menus with an editor-anchored status banner, Escape/click cancel, learned confirmation readout, and live hover-bar status.
- **MIDI CC Routing & Control Coverage**: Wired `Engine Character` (`2004 Vintage` / `Modern HQ`), OLED Filter Cutoff/Resonance, and toolbar `Master Volume` controls to the parameter context menu; routed CC 0-119 through MIDI Learn and CC mappings before built-in handlers with immediate per-block parameter sync; and ignored channel mode messages (CC 120/121/123) during MIDI Learn while preserving Panic, Reset All Controllers, and All Notes Off.

## v1.1.0 (2026-12-28)

- **Plugin & Repository Rename**: Renamed plugin, product targets, bundle identifiers, and faceplate branding to **`openValkyrie`** (`https://github.com/alanmarcero/openValkyrie`), retaining backwards-compatible state loading and `'VGRD'` `.fxb` / `.fxp` soundbank interoperability.
- **Licensing & Third-Party Notices**: Updated distribution license to **GNU Affero General Public License v3.0 (AGPL-3.0)** and added [THIRD_PARTY.md](THIRD_PARTY.md) covering JUCE 8.0.9, Steinberg VST3 SDK, CLAP (`clap-juce-extensions`), shared suite headers, and SIL OFL 1.1 bundled fonts.

## v1.0.2 (2026-12-27)

- **Bottom-Right Version Readout**: Display the plugin version (`v1.0.2`) right-aligned in the bottom `HoverInfoBar` clear of parameter hover text and the 18×18 bottom-right window resize grip.

## v1.0.1 (2026-12-27)

- **Windows Release Packaging Fix**: Explicitly validate and package `Release\VST3\openVanguard.vst3`, `Release\CLAP\openVanguard.clap`, and `Release\Standalone\openVanguard.exe` in Windows CI, verify a non-empty `Contents\x86_64-win\*.vst3` binary before running `pluginval` and before zipping, and fail the workflow if `pluginval` exits non-zero.
- **Windows Stack-Overflow Fix**: Allocate `VanguardEngine::voices_` once on the heap in the constructor instead of inline (>1 MB) so `renderPreviewWavFile()` and local stack-allocated engines never overflow Windows' 1 MB thread stack.
- **24-Voice Default Polyphony**: Raised default `maxPolyphony` from `16` to `24` (retaining `32` max voices) across `VanguardPatch`, `Init`, and polyphonic patches in `Alan_M_Vanguard_Bank_A.fxb` while preserving mono/legato presets unchanged.
- **Session Persistence Helper Guard**: Excluded `python`, `python3`, and `pythonw` helper hosts from `LastSessionState` disk persistence.

## v1.0.0 (2026-12-25)

- Initial release of **`openVanguard`** (VST3, AU, LV2, CLAP, and Low-Latency Standalone).
- **32-Voice Synthesis Engine**:
  - 3 oscillators per voice with 42 waveforms (32 classic `'VGRD'` slots + 10 extended modern wavetables), switchable `2004 Vintage` and `Modern HQ` character modes, and in-oscillator `Fatness` (`VCS 1..10`) detuned stereo sub-oscillators.
  - Built-in **Analog Unison** (`2..12` voices, `Analog 60%` default) with ZDF ~210 Hz Body center crossover, Hermite drift wander, and `±0.7071` equal-power 2-voice stereo panning.
  - 27-slot zero-delay-feedback (ZDF) multimode resonant filter including 24 dB nonlinear Transistor Ladder LP, Dual Serial LP+BP, Formant Vowel, Dual BP, Notch+LP, Comb, Phaser, and Acid 18 dB modes.
  - `ENV 1` (Amp + Mod), `ENV 2` (Modulation), and `LFO 1 / 2 / 3` (free Hz or host tempo-synced).
- **Rhythmic Performance & Effects**:
  - Integrated 16/32-step **Stereo Audio Trancegate** with independent Left and Right step bitmasks, host PPQ phase lock, and de-clicked exponential contour.
  - 5-mode tempo-synced **Arpeggiator** (`Up`, `Down`, `Up / Down`, `Random`, `Ordered`, `1..5` octaves, `Hold`).
  - Asymmetric `Amp Drive`, 4-mode tempo-synced Stereo Delay (`Mono`, `Stereo`, `Ping-Pong`, `Widen`), and switchable `Classic` / `Lush Hall` Stereo Reverb.
- **Presets & Hardware-Rack Interface**:
  - Native `'VGRD'` 96-parameter big-endian `.fxb` and `.fxp` loader/exporter (`byteSize == 0` tolerant, lossless 16-bit Left/Right Trancegate bitmask encoding) + bundled 128-patch **Alan M Vanguard Bank A**.
  - Brushed Titanium-Cobalt hardware-rack UI (`1180 × 760` collapsed, `1180 × 880` expanded with Pitch/Mod wheels & 61-key MIDI keyboard), real-time Glass OLED 3-Oscillator Scope + ZDF Filter Response Curve, Patch Browser, A/B compare, Undo/Redo, Drag WAV/MIDI export, MIDI CC Learn, and Extended Settings.
