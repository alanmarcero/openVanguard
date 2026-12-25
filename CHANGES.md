# Changelog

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
