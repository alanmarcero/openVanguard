/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardPatch.h"

#include <array>
#include <cstdint>

namespace vanguard
{

class VanguardOscillator final
{
public:
    static constexpr int kMaxVcs = 10;

    VanguardOscillator() noexcept;

    void prepare(double sampleRate) noexcept;
    void reset(uint32_t seed, bool randomizePhase) noexcept;
    void triggerNote(bool freePhase, uint32_t noteSeed) noexcept;

    // Renders one stereo sample pair for a single oscillator card (including VCS 1..10 detuned sub-oscillators).
    void processSample(int wave,
                       float freqHz,
                       float pw,
                       float fatness,
                       int vcsVoices,
                       int characterMode,
                       float &outL,
                       float &outR) noexcept;

    // Deterministic single-cycle preview [-1..+1] for UI mini wave icon and OLED scope.
    static void renderWavePreview(int wave, float pw, float *outSamples, int numPoints) noexcept;

    // Evaluates a single sub-oscillator sample for any of the 42 waveforms.
    static float evalWaveform(int wave,
                              float phase,
                              float dt,
                              float pw,
                              int characterMode,
                              float &auxPhase,
                              uint32_t &lfsrState,
                              float &shHold,
                              float &lpState) noexcept;

private:
    float sr_ = 48000.0f;
    float invSr_ = 1.0f / 48000.0f;
    std::array<float, kMaxVcs> phases_{};
    std::array<float, kMaxVcs> auxPhases_{};
    std::array<uint32_t, kMaxVcs> lfsr_{};
    std::array<float, kMaxVcs> shHold_{};
    std::array<float, kMaxVcs> noiseFilterState_{};
};

} // namespace vanguard
