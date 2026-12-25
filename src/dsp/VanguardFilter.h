/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardPatch.h"

#include <array>
#include <cstdint>

namespace vanguard
{

// 27-slot zero-delay-feedback (ZDF) stereo multimode resonant filter ('VGRD' P[42] = k / 26.0f).
// Zero heap allocation, unconditionally stable across 20 Hz..20 kHz, resonance 0..1, 44.1..192 kHz.
class VanguardFilter final
{
public:
    static constexpr int kCombBufSize = 4096;
    static constexpr int kCombBufMask = kCombBufSize - 1;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    void processSampleStereo(int type,
                             float cutoffHz,
                             float resonance,
                             float drive,
                             float &ioL,
                             float &ioR) noexcept;

    // Computes dB magnitude curve [-36..+24 dB] across log-spaced frequencies [20 Hz..20 kHz] for the OLED display.
    static void computeMagnitudeResponse(int type,
                                         float cutoffHz,
                                         float resonance,
                                         float drive,
                                         double sampleRate,
                                         float *outDb,
                                         int numBins) noexcept;

private:
    struct ChannelState
    {
        // Primary & secondary 2-pole ZDF SVF states + 3rd/4th pole integrators
        float ic1eqA = 0.0f, ic2eqA = 0.0f;
        float ic1eqB = 0.0f, ic2eqB = 0.0f;
        float ic1eqC = 0.0f, ic2eqC = 0.0f;
        // 4-pole ZDF transistor ladder states
        float lad[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        // 4-stage allpass phaser states + feedback
        float ap[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float phaserFb = 0.0f;
        // Pitched comb delay line (fixed-size zero-allocation)
        std::array<float, kCombBufSize> comb{};
        int combPos = 0;
        float combLp = 0.0f;

        void reset() noexcept
        {
            ic1eqA = ic2eqA = ic1eqB = ic2eqB = ic1eqC = ic2eqC = 0.0f;
            lad[0] = lad[1] = lad[2] = lad[3] = 0.0f;
            ap[0] = ap[1] = ap[2] = ap[3] = 0.0f;
            phaserFb = 0.0f;
            comb.fill(0.0f);
            combPos = 0;
            combLp = 0.0f;
        }
    };

    float processOneChannel(ChannelState &st,
                            int type,
                            float cutoffHz,
                            float resonance,
                            float drive,
                            float x) noexcept;

    float sr_ = 48000.0f;
    float invSr_ = 1.0f / 48000.0f;
    int lastType_ = -1;
    ChannelState chL_{};
    ChannelState chR_{};
};

} // namespace vanguard
