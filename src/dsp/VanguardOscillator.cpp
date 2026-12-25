/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardOscillator.h"

#include <algorithm>
#include <cmath>

namespace vanguard
{

namespace
{

constexpr float kTwoPi = 6.28318530717958647692f;

inline float polyBlep(float t, float dt) noexcept
{
    if (dt <= 1e-7f)
        return 0.0f;
    if (t < dt) {
        const float u = t / dt;
        return u + u - u * u - 1.0f;
    }
    if (t > 1.0f - dt) {
        const float u = (t - 1.0f) / dt;
        return u * u + u + u + 1.0f;
    }
    return 0.0f;
}

inline float wrap01(float p) noexcept
{
    p -= std::floor(p);
    return (p < 0.0f) ? (p + 1.0f) : p;
}

inline float blSaw(float phase, float dt, bool hq) noexcept
{
    float y = 2.0f * phase - 1.0f;
    if (hq)
        y -= polyBlep(phase, dt);
    return y;
}

inline float blPulse(float phase, float dt, float duty, bool hq) noexcept
{
    const float w = std::clamp(duty, 0.02f, 0.98f);
    float y = (phase < w) ? 1.0f : -1.0f;
    if (hq) {
        y += polyBlep(phase, dt);
        y -= polyBlep(wrap01(phase - w), dt);
    }
    // Remove DC offset on narrow pulses so high-pass/filter stages stay centered
    y -= (2.0f * w - 1.0f) * 0.65f;
    return y * 0.85f;
}

inline float nextWhiteNoise(uint32_t &state) noexcept
{
    if (state == 0u)
        state = 0xACE1u;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

inline float stepChipLfsr(uint32_t &lfsr) noexcept
{
    if (lfsr == 0u)
        lfsr = 0x7FFFF8u;
    const uint32_t bit = ((lfsr >> 22) ^ (lfsr >> 17)) & 1u;
    lfsr = ((lfsr << 1) | bit) & 0x7FFFFFu;
    // 8-bit DAC tap mimicking classic 1980s chip sound generator
    const uint32_t dac8 = ((lfsr >> 15) & 0xFEu) | (lfsr & 1u);
    return (static_cast<float>(dac8) / 127.5f) - 1.0f;
}

// Precomputed 10-octave bandlimited mipmap tables for additive/digital waves (#29 Digital Harmonics)
// so zero transcendental loops are needed per sample and high notes never alias.
struct BandlimitedTableBank
{
    static constexpr int kOctaves = 10;
    static constexpr int kSize = 1024;
    static constexpr int kMask = kSize - 1;
    std::array<std::array<float, kSize>, kOctaves> digital{};
    std::array<std::array<float, kSize>, kOctaves> brightTrance{};

    BandlimitedTableBank() noexcept
    {
        for (int oct = 0; oct < kOctaves; ++oct) {
            const int maxHarm = std::max(1, (kSize / 2) >> oct);
            float peakDig = 1e-5f;
            float peakTr = 1e-5f;
            for (int i = 0; i < kSize; ++i) {
                const float th = kTwoPi * static_cast<float>(i) / static_cast<float>(kSize);
                float sumD = 0.0f;
                float sumT = 0.0f;
                for (int h = 1; h <= std::min(maxHarm, 64); ++h) {
                    const float hf = static_cast<float>(h);
                    // Digital Harmonics: prominent 1, 3, 5, 8, 9, 12 formant cluster
                    const float wD = ((h == 1) ? 0.65f : 0.0f)
                                   + ((h % 2 == 1) ? (0.75f / hf) : (0.20f / hf))
                                   + ((h >= 6 && h <= 10) ? 0.24f : 0.0f);
                    sumD += wD * std::sin(hf * th + ((h & 2) ? 0.35f : 0.0f));

                    // Bright Trance Saw (#22): sawtooth 1/h boosted cleanly across harmonics 3..24
                    const float presence = 1.0f + 0.95f * std::clamp((hf - 2.0f) / 10.0f, 0.0f, 1.4f);
                    sumT += (presence / hf) * std::sin(hf * th);
                }
                digital[static_cast<size_t>(oct)][static_cast<size_t>(i)] = sumD;
                brightTrance[static_cast<size_t>(oct)][static_cast<size_t>(i)] = sumT;
                peakDig = std::max(peakDig, std::abs(sumD));
                peakTr = std::max(peakTr, std::abs(sumT));
            }
            const float normD = 0.92f / peakDig;
            const float normT = 0.92f / peakTr;
            for (int i = 0; i < kSize; ++i) {
                digital[static_cast<size_t>(oct)][static_cast<size_t>(i)] *= normD;
                brightTrance[static_cast<size_t>(oct)][static_cast<size_t>(i)] *= normT;
            }
        }
    }

    static float readMip(const std::array<std::array<float, kSize>, kOctaves> &tbl,
                         float phase, float dt, bool hq) noexcept
    {
        int oct = 0;
        if (hq && dt > 0.0f) {
            // dt = f / sr. At dt = 1/1024 (~46 Hz), oct = 0; each octave up increments oct.
            const float ratio = std::max(1.0f, dt * static_cast<float>(kSize));
            oct = std::clamp(static_cast<int>(std::floor(std::log2(ratio))) + 1, 0, kOctaves - 1);
        }
        const auto &row = tbl[static_cast<size_t>(oct)];
        const float pos = wrap01(phase) * static_cast<float>(kSize);
        const int i0 = static_cast<int>(pos) & kMask;
        const int i1 = (i0 + 1) & kMask;
        const float frac = pos - std::floor(pos);
        return row[static_cast<size_t>(i0)] + frac * (row[static_cast<size_t>(i1)] - row[static_cast<size_t>(i0)]);
    }
};

const BandlimitedTableBank &tables() noexcept
{
    static const BandlimitedTableBank kBank;
    return kBank;
}

inline float foldWave(float x) noexcept
{
    // Triangle mirror fold into [-1, +1]
    float v = x * 0.25f + 0.25f;
    v -= std::floor(v);
    return 1.0f - 4.0f * std::abs(v - 0.5f);
}

} // namespace

VanguardOscillator::VanguardOscillator() noexcept
{
    // Ensure static table bank is constructed before realtime processing begins.
    (void)tables();
    reset(0x12345678u, true);
}

void VanguardOscillator::prepare(double sampleRate) noexcept
{
    sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0)
        ? static_cast<float>(sampleRate)
        : 48000.0f;
    invSr_ = 1.0f / sr_;
}

void VanguardOscillator::reset(uint32_t seed, bool randomizePhase) noexcept
{
    uint32_t rng = (seed != 0u) ? seed : 0x6D2B79F5u;
    for (int i = 0; i < kMaxVcs; ++i) {
        rng = rng * 1664525u + 1013904223u;
        phases_[static_cast<size_t>(i)] = randomizePhase
            ? (static_cast<float>(rng >> 8) * (1.0f / 16777216.0f))
            : 0.0f;
        auxPhases_[static_cast<size_t>(i)] = phases_[static_cast<size_t>(i)];
        lfsr_[static_cast<size_t>(i)] = 0x7FFFF8u ^ (rng & 0x3FFFFFu);
        shHold_[static_cast<size_t>(i)] = 0.0f;
        noiseFilterState_[static_cast<size_t>(i)] = 0.0f;
    }
}

void VanguardOscillator::triggerNote(bool freePhase, uint32_t noteSeed) noexcept
{
    if (freePhase)
        return;
    // Key-synced mode: align primary oscillator at 0 with slight deterministic stereo phase offsets on VCS > 1
    for (int i = 0; i < kMaxVcs; ++i) {
        phases_[static_cast<size_t>(i)] = (i == 0) ? 0.0f : wrap01(0.035f * static_cast<float>(i));
        auxPhases_[static_cast<size_t>(i)] = 0.0f;
        lfsr_[static_cast<size_t>(i)] = 0x5A5A5Au ^ (noteSeed + static_cast<uint32_t>(i * 977));
    }
}

float VanguardOscillator::evalWaveform(int wave,
                                       float phase,
                                       float dt,
                                       float pw,
                                       int characterMode,
                                       float &auxPhase,
                                       uint32_t &lfsrState,
                                       float &shHold,
                                       float &lpState) noexcept
{
    if (wave <= 0 || wave >= kNumTotalWaves)
        return 0.0f;

    const bool hq = (characterMode != 0);
    // In Vintage 2004 mode, quantize phase lookup lightly to 512 steps for crisp 2004 wavetable grit
    const float p = hq ? phase : (std::floor(phase * 512.0f) * (1.0f / 512.0f));
    const float w = std::clamp(pw, 0.03f, 0.97f);

    float out = 0.0f;
    switch (wave) {
        case 1: // Square (50%)
            out = blPulse(p, dt, 0.50f, hq);
            break;
        case 2: // Square 67%
            out = blPulse(p, dt, 0.67f, hq);
            break;
        case 3: // Sawtooth
            out = blSaw(p, dt, hq);
            break;
        case 4: // Peak (1% PW narrow resonant impulse)
            out = blPulse(p, dt, 0.04f, hq) * 1.15f;
            break;
        case 5: // Peak PWM
            out = blPulse(p, dt, 0.03f + 0.32f * w, hq);
            break;
        case 6: // Combed Sqr 1
            out = 0.62f * (blPulse(p, dt, 0.50f, hq) - blPulse(wrap01(p + 0.08f + 0.08f * w), dt, 0.50f, hq));
            break;
        case 7: // Combed Sqr 2
            out = 0.62f * (blPulse(p, dt, 0.50f, hq) - blPulse(wrap01(p + 0.19f + 0.12f * w), dt, 0.50f, hq));
            break;
        case 8: // Combed Sqr 3
            out = 0.62f * (blPulse(p, dt, 0.50f, hq) + blPulse(wrap01(p + 0.33f + 0.14f * w), dt, 0.33f, hq));
            break;
        case 9: // Saw + Sine
            out = 0.62f * blSaw(p, dt, hq) + 0.48f * std::sin(kTwoPi * p);
            break;
        case 10: // Sine
            out = std::sin(kTwoPi * p);
            break;
        case 11: // Pulse PWM
            out = blPulse(p, dt, 0.06f + 0.88f * w, hq);
            break;
        case 12: { // Pulse Double
            const float off = 0.14f + 0.32f * w;
            out = 0.58f * (blPulse(p, dt, 0.12f, hq) + blPulse(wrap01(p + off), dt, 0.12f, hq));
            break;
        }
        case 13: { // Pulse Triple
            const float off = 0.11f + 0.20f * w;
            out = 0.46f * (blPulse(p, dt, 0.09f, hq)
                         + blPulse(wrap01(p + off), dt, 0.09f, hq)
                         + blPulse(wrap01(p + 2.0f * off), dt, 0.09f, hq));
            break;
        }
        case 14: { // Bi-Pulse (alternating + and - narrow pulses)
            const float d = 0.08f + 0.28f * w;
            const float p1 = blPulse(p, dt, d, hq);
            const float p2 = blPulse(wrap01(p + 0.5f), dt, d, hq);
            out = 0.60f * (p1 - p2);
            break;
        }
        case 15: { // FM Pulse
            const float mod = (0.35f + 1.8f * w) * std::sin(kTwoPi * p);
            const float phm = wrap01(p + 0.18f * mod);
            out = blPulse(phm, dt, 0.42f, hq);
            break;
        }
        case 16: { // PWM Saw (variable-slope skewed saw)
            const float brk = std::clamp(0.10f + 0.80f * w, 0.10f, 0.90f);
            float y = (p < brk) ? (-1.0f + 2.0f * (p / brk)) : -1.0f;
            if (hq)
                y -= polyBlep(wrap01(p - brk), dt);
            out = y + (1.0f - brk) * 0.5f;
            break;
        }
        case 17: // Bi-Saw Tight
            out = 0.58f * (blSaw(p, dt, hq) + blSaw(wrap01(p + 0.12f + 0.20f * w), dt, hq));
            break;
        case 18: // Bi-Saw Wide (signature octave/fifth-tinged multi-tooth saw)
            out = 0.52f * blSaw(p, dt, hq)
                + 0.42f * blSaw(wrap01(p + 0.37f + 0.35f * w), dt, hq)
                + 0.24f * blSaw(wrap01(2.0f * p + 0.15f), std::min(0.45f, 2.0f * dt), hq);
            break;
        case 19: { // Synced Saw (hard-synced slave sawtooth, ratio 1.2x..5.2x via PW)
            const float ratio = 1.25f + 3.95f * w;
            const float slavePh = wrap01(p * ratio);
            const float win = 1.0f - 0.35f * p; // smooth window reduces sync harshness
            out = blSaw(slavePh, std::min(0.45f, dt * ratio), hq) * win;
            break;
        }
        case 20: { // Bright Saw 1 (ajx saw 1)
            const float s = blSaw(p, dt, hq);
            out = 0.72f * s + 0.34f * blSaw(wrap01(2.0f * p), std::min(0.45f, 2.0f * dt), hq);
            break;
        }
        case 21: { // Bright Saw 2 (ajx saw 2)
            const float s = blSaw(p, dt, hq);
            out = 0.64f * s + 0.30f * blPulse(wrap01(2.0f * p), std::min(0.45f, 2.0f * dt), 0.35f, hq)
                + 0.18f * std::sin(3.0f * kTwoPi * p);
            break;
        }
        case 22: // Bright Trance Saw (ajx saw 3 — mipmapped presence-boosted trance saw!)
            out = tables().readMip(tables().brightTrance, p, dt, hq);
            break;
        case 23: { // Tri / Saw Morph
            const float tri = 1.0f - 4.0f * std::abs(p - 0.5f);
            const float saw = blSaw(p, dt, hq);
            out = tri + w * (saw - tri);
            break;
        }
        case 24: { // Sin / Peak Morph
            const float sn = std::sin(kTwoPi * p);
            const float pk = blPulse(p, dt, 0.08f, hq);
            out = sn + w * (pk - sn);
            break;
        }
        case 25: { // Morph Sine (folded harmonic sine)
            const float sn = std::sin(kTwoPi * p + (0.4f + 2.2f * w) * std::sin(kTwoPi * p));
            out = sn;
            break;
        }
        case 26: { // FM Sine (1:2 metallic FM)
            const float idx = (0.4f + 3.4f * w) * (hq ? std::clamp(1.0f - dt * 14.0f, 0.15f, 1.0f) : 1.0f);
            out = std::sin(kTwoPi * p + idx * std::sin(2.0f * kTwoPi * p));
            break;
        }
        case 27: { // AM Sine (1:3 amplitude/ring modulated sine)
            const float car = std::sin(kTwoPi * p);
            const float mod = 1.0f - w + w * std::cos(3.0f * kTwoPi * p);
            out = car * mod;
            break;
        }
        case 28: { // Bell Ring (R2 — inharmonic ring chime)
            auxPhase = wrap01(auxPhase + dt * (2.76f + 0.85f * w));
            out = std::sin(kTwoPi * p) * std::sin(kTwoPi * auxPhase);
            break;
        }
        case 29: // Digital Harmonics (mipmapped additive digital cluster)
            out = tables().readMip(tables().digital, p, dt, hq);
            break;
        case 30: { // Synced Noise (pitch-clocked S&H tonal digital noise)
            const float subSteps = 4.0f + 12.0f * w;
            const float prevAux = auxPhase;
            auxPhase = wrap01(auxPhase + dt * subSteps);
            if (auxPhase < prevAux)
                shHold = nextWhiteNoise(lfsrState);
            out = shHold * 0.85f;
            break;
        }
        case 31: { // Chip LFSR Noise (pitched 23-bit retro chip LFSR)
            const float prevAux = auxPhase;
            auxPhase = wrap01(auxPhase + dt * 8.0f);
            if (auxPhase < prevAux)
                shHold = stepChipLfsr(lfsrState);
            out = shHold * 0.85f;
            break;
        }
        case 32: { // Hi-Pass Noise (crisp sizzle/air noise)
            const float wn = nextWhiteNoise(lfsrState);
            lpState += 0.22f * (wn - lpState);
            out = (wn - lpState) * 0.90f;
            break;
        }
        case 33: // White Noise
            out = nextWhiteNoise(lfsrState) * 0.78f;
            break;
        case 34: { // Async PWM (dual asynchronous drifting PWM)
            auxPhase = wrap01(auxPhase + dt * 1.007f);
            const float d1 = 0.15f + 0.70f * w;
            const float d2 = 0.85f - 0.65f * w;
            out = 0.55f * (blPulse(p, dt, d1, hq) + blPulse(auxPhase, dt, d2, hq));
            break;
        }
        case 35: { // FM Simple 1 (1:1 warm brass FM)
            const float idx = (0.6f + 2.6f * w) * (hq ? std::clamp(1.0f - dt * 10.0f, 0.2f, 1.0f) : 1.0f);
            out = std::sin(kTwoPi * p + idx * std::sin(kTwoPi * p));
            break;
        }
        case 36: { // FM Simple 2 (1:3 hollow woody FM)
            const float idx = (0.5f + 2.8f * w) * (hq ? std::clamp(1.0f - dt * 16.0f, 0.15f, 1.0f) : 1.0f);
            out = std::sin(kTwoPi * p + idx * std::sin(3.0f * kTwoPi * p));
            break;
        }
        case 37: { // FM Simple 3 (2:5 glassy pluck FM)
            const float idx = (0.4f + 2.4f * w) * (hq ? std::clamp(1.0f - dt * 20.0f, 0.10f, 1.0f) : 1.0f);
            out = std::sin(2.0f * kTwoPi * p + idx * std::sin(5.0f * kTwoPi * p));
            break;
        }
        case 38: { // Mirror Fold (West-Coast symmetric wavefolder)
            const float gain = 1.2f + 4.2f * w;
            out = foldWave(std::sin(kTwoPi * p) * gain);
            break;
        }
        case 39: { // Nasty Scream (driven asymmetric formant saw)
            const float s = blSaw(p, dt, hq) + 0.65f * std::sin(4.0f * kTwoPi * p);
            out = std::tanh(s * (1.8f + 3.5f * w));
            break;
        }
        case 40: { // Sinebend (warped exponential phase-bent sine)
            const float expP = std::pow(p, 0.35f + 1.8f * w);
            out = std::sin(kTwoPi * expP);
            break;
        }
        case 41: { // Vowel Yay (formant-windowed vocal trance wave)
            const float win = 0.5f * (1.0f - std::cos(kTwoPi * p));
            const float f1 = 2.0f + 4.0f * w;
            const float f2 = 6.0f + 6.0f * (1.0f - w);
            out = win * (0.68f * std::sin(f1 * kTwoPi * p) + 0.48f * std::sin(f2 * kTwoPi * p)) * 1.15f;
            break;
        }
        default:
            out = 0.0f;
            break;
    }

    if (!hq) {
        // Subtle 2004 high-presence crispness difference
        const float diff = out - lpState;
        lpState = out;
        out = std::clamp(out + 0.14f * diff, -1.25f, 1.25f);
    }
    return out;
}

void VanguardOscillator::processSample(int wave,
                                       float freqHz,
                                       float pw,
                                       float fatness,
                                       int vcsVoices,
                                       int characterMode,
                                       float &outL,
                                       float &outR) noexcept
{
    outL = 0.0f;
    outR = 0.0f;
    if (wave <= 0 || wave >= kNumTotalWaves)
        return;

    const float safeHz = std::clamp(std::isfinite(freqHz) ? freqHz : 440.0f, 8.0f, 0.47f * sr_);
    const int count = (fatness <= 0.005f) ? 1 : std::clamp(vcsVoices, 1, kMaxVcs);
    if (count <= 1) {
        const float dt = safeHz * invSr_;
        const float s = evalWaveform(wave, phases_[0], dt, pw, characterMode,
                                     auxPhases_[0], lfsr_[0], shHold_[0], noiseFilterState_[0]);
        phases_[0] = wrap01(phases_[0] + dt);
        outL = s;
        outR = s;
        return;
    }

    // Symmetric nonlinear detune curve across VCS 2..10 sub-oscillators (up to ±40 cents at full Fatness)
    static constexpr float kDetuneSpread[kMaxVcs] = {
        0.0f, -0.34f, 0.36f, -0.68f, 0.71f, -1.00f, 1.03f, -0.51f, 0.53f, -0.86f
    };
    const float maxRatioDelta = (std::exp2((fatness * 40.0f) / 1200.0f) - 1.0f);
    const float norm = 1.0f / std::sqrt(static_cast<float>(count));

    float sumL = 0.0f;
    float sumR = 0.0f;
    for (int i = 0; i < count; ++i) {
        const size_t idx = static_cast<size_t>(i);
        const float subHz = std::clamp(safeHz * (1.0f + kDetuneSpread[idx] * maxRatioDelta), 8.0f, 0.47f * sr_);
        const float dt = subHz * invSr_;
        const float s = evalWaveform(wave, phases_[idx], dt, pw, characterMode,
                                     auxPhases_[idx], lfsr_[idx], shHold_[idx], noiseFilterState_[idx]);
        phases_[idx] = wrap01(phases_[idx] + dt);

        if (i == 0) {
            sumL += s * 0.78f;
            sumR += s * 0.78f;
        } else {
            const float pan = ((i & 1) != 0 ? -1.0f : 1.0f) * std::clamp(fatness * 0.92f, 0.0f, 1.0f);
            const float gL = 0.70710678f * (1.0f - 0.5f * pan);
            const float gR = 0.70710678f * (1.0f + 0.5f * pan);
            sumL += s * gL;
            sumR += s * gR;
        }
    }

    outL = sumL * norm;
    outR = sumR * norm;
}

void VanguardOscillator::renderWavePreview(int wave, float pw, float *outSamples, int numPoints) noexcept
{
    if (outSamples == nullptr || numPoints <= 0)
        return;
    if (wave <= 0 || wave >= kNumTotalWaves) {
        std::fill_n(outSamples, numPoints, 0.0f);
        return;
    }

    float aux = 0.0f;
    uint32_t lfsr = 0x5A5A5Au;
    float sh = 0.4f;
    float lp = 0.0f;
    const float dt = 1.0f / static_cast<float>(std::max(16, numPoints));
    for (int i = 0; i < numPoints; ++i) {
        const float ph = static_cast<float>(i) * dt;
        outSamples[i] = std::clamp(evalWaveform(wave, ph, dt, pw, 1, aux, lfsr, sh, lp), -1.15f, 1.15f);
    }
}

} // namespace vanguard
