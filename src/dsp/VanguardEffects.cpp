/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardEffects.h"

#include <algorithm>
#include <cmath>

namespace vanguard
{

namespace
{

inline float sanitize(float x) noexcept
{
    return std::isfinite(x) ? std::clamp(x, -8.0f, 8.0f) : 0.0f;
}

inline float fastTanhFx(float x) noexcept
{
    const float a = std::abs(x);
    if (a >= 4.5f)
        return (x > 0.0f) ? 1.0f : -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

double gateSpeedBeats(int speedDiv) noexcept
{
    switch (std::clamp(speedDiv, 0, 3)) {
        case 0: return 0.5;        // 1/8
        case 1: return 0.25;       // 1/16
        case 2: return 1.0 / 6.0;  // 1/16T
        case 3: return 0.125;      // 1/32
        default: return 0.25;
    }
}

} // namespace

// ============================================================================
// VanguardArpeggiator
// ============================================================================

void VanguardArpeggiator::prepare(double sampleRate) noexcept
{
    sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0) ? sampleRate : 48000.0;
    reset();
}

void VanguardArpeggiator::reset() noexcept
{
    heldCount_ = 0;
    orderSeq_ = 0u;
    stepPhase_ = 1.0;
    lastPpqStep_ = INT64_MIN;
    stepIndex_ = 0;
    upDownDir_ = 1;
    activeNote_ = -1;
    gateOpen_ = false;
    prevArpOn_ = false;
}

void VanguardArpeggiator::noteOn(int midiNote, float velocity, bool holdEnabled) noexcept
{
    const int note = std::clamp(midiNote, 0, 127);
    const float vel = std::clamp(velocity, 0.01f, 1.0f);

    // If hold was active and NO keys were physically down, starting a fresh chord clears latched chord!
    if (holdEnabled && heldCount_ > 0) {
        bool anyPhysDown = false;
        for (int i = 0; i < heldCount_; ++i) {
            if (held_[static_cast<size_t>(i)].physicallyDown) {
                anyPhysDown = true;
                break;
            }
        }
        if (!anyPhysDown)
            heldCount_ = 0;
    }

    const bool wasEmpty = (heldCount_ == 0);
    for (int i = 0; i < heldCount_; ++i) {
        if (held_[static_cast<size_t>(i)].note == note) {
            held_[static_cast<size_t>(i)].velocity = vel;
            held_[static_cast<size_t>(i)].physicallyDown = true;
            return;
        }
    }

    if (heldCount_ < kMaxHeld) {
        held_[static_cast<size_t>(heldCount_)] = {note, vel, true, ++orderSeq_};
        ++heldCount_;
    }

    if (wasEmpty) {
        stepPhase_ = 1.0; // trigger immediately at sample 0
        lastPpqStep_ = INT64_MIN;
        stepIndex_ = 0;
        upDownDir_ = 1;
    }
}

void VanguardArpeggiator::noteOff(int midiNote, bool holdEnabled, bool sustainDown) noexcept
{
    const int note = std::clamp(midiNote, 0, 127);
    for (int i = 0; i < heldCount_; ++i) {
        if (held_[static_cast<size_t>(i)].note == note) {
            held_[static_cast<size_t>(i)].physicallyDown = false;
            if (!holdEnabled && !sustainDown) {
                for (int j = i; j + 1 < heldCount_; ++j)
                    held_[static_cast<size_t>(j)] = held_[static_cast<size_t>(j + 1)];
                --heldCount_;
            }
            break;
        }
    }
}

void VanguardArpeggiator::releaseSustained(bool holdEnabled) noexcept
{
    if (holdEnabled)
        return;
    int dst = 0;
    for (int i = 0; i < heldCount_; ++i) {
        if (held_[static_cast<size_t>(i)].physicallyDown)
            held_[static_cast<size_t>(dst++)] = held_[static_cast<size_t>(i)];
    }
    heldCount_ = dst;
}

void VanguardArpeggiator::setHold(bool holdEnabled) noexcept
{
    if (!holdEnabled)
        releaseSustained(false);
}

void VanguardArpeggiator::allNotesOff() noexcept
{
    heldCount_ = 0;
}

int VanguardArpeggiator::pickNextNote(const ArpParams &arp, float &outVel) noexcept
{
    if (heldCount_ <= 0) {
        outVel = 0.0f;
        return -1;
    }

    std::array<HeldEntry, kMaxHeld> sorted{};
    for (int i = 0; i < heldCount_; ++i)
        sorted[static_cast<size_t>(i)] = held_[static_cast<size_t>(i)];

    const int mode = std::clamp(arp.mode, 0, 4);
    if (mode == 4) {
        // Ordered (as played)
        std::sort(sorted.begin(), sorted.begin() + heldCount_,
                  [](const HeldEntry &a, const HeldEntry &b) { return a.order < b.order; });
    } else {
        // Pitch-sorted ascending
        std::sort(sorted.begin(), sorted.begin() + heldCount_,
                  [](const HeldEntry &a, const HeldEntry &b) { return a.note < b.note; });
    }

    const int octs = std::clamp(arp.octaves, 1, 5);
    const int totalSteps = heldCount_ * octs;
    int chosenIdx = 0;

    switch (mode) {
        case 0: // Up
        case 4: // Ordered
            chosenIdx = stepIndex_ % totalSteps;
            stepIndex_ = (stepIndex_ + 1) % totalSteps;
            break;
        case 1: // Down
            chosenIdx = (totalSteps - 1) - (stepIndex_ % totalSteps);
            stepIndex_ = (stepIndex_ + 1) % totalSteps;
            break;
        case 2: { // Up / Down
            if (totalSteps <= 1) {
                chosenIdx = 0;
                stepIndex_ = 0;
            } else {
                const int cycle = 2 * totalSteps - 2;
                const int pos = stepIndex_ % cycle;
                chosenIdx = (pos < totalSteps) ? pos : (cycle - pos);
                stepIndex_ = (stepIndex_ + 1) % cycle;
            }
            break;
        }
        case 3: // Random
            rng_ = rng_ * 1664525u + 1013904223u;
            chosenIdx = static_cast<int>((rng_ >> 16) % static_cast<uint32_t>(totalSteps));
            stepIndex_ = chosenIdx;
            break;
    }

    const int baseIdx = chosenIdx % heldCount_;
    const int octShift = chosenIdx / heldCount_;
    outVel = sorted[static_cast<size_t>(baseIdx)].velocity;
    return std::clamp(sorted[static_cast<size_t>(baseIdx)].note + octShift * 12, 0, 127);
}

int VanguardArpeggiator::processBlock(const ArpParams &arp,
                                      int numSamples,
                                      double bpm,
                                      bool hostPlaying,
                                      double hostPpq,
                                      NoteEvent *outEvents,
                                      int maxEvents) noexcept
{
    if (outEvents == nullptr || maxEvents <= 0)
        return 0;

    int count = 0;
    auto pushEv = [&](int offset, int note, float vel, bool on) {
        if (count < maxEvents && note >= 0)
            outEvents[count++] = {std::max(0, offset), note, vel, on};
    };

    if (!arp.on) {
        if (prevArpOn_ && gateOpen_ && activeNote_ >= 0) {
            pushEv(0, activeNote_, 0.0f, false);
            gateOpen_ = false;
            activeNote_ = -1;
        }
        prevArpOn_ = false;
        return count;
    }
    prevArpOn_ = true;

    if (heldCount_ == 0) {
        if (gateOpen_ && activeNote_ >= 0) {
            pushEv(0, activeNote_, 0.0f, false);
            gateOpen_ = false;
            activeNote_ = -1;
        }
        stepPhase_ = 1.0;
        lastPpqStep_ = INT64_MIN;
        return count;
    }

    if (numSamples <= 0)
        return count;

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 138.0, 20.0, 300.0);
    const double stepBeats = std::max(0.02, syncDivBeats(std::clamp(arp.syncDiv, 1, 13)));
    const double beatsPerSample = (safeBpm / 60.0) / sr_;
    const double phaseInc = beatsPerSample / stepBeats;
    const double gateFrac = static_cast<double>(std::clamp(arp.gate, 0.20f, 0.99f));

    if (hostPlaying && std::isfinite(hostPpq) && hostPpq >= 0.0) {
        for (int s = 0; s < numSamples; ++s) {
            const double ppqNow = hostPpq + static_cast<double>(s) * beatsPerSample;
            const double stepPos = ppqNow / stepBeats;
            const auto curStep = static_cast<int64_t>(std::floor(stepPos));
            const double frac = stepPos - std::floor(stepPos);
            if (curStep != lastPpqStep_) {
                lastPpqStep_ = curStep;
                if (gateOpen_ && activeNote_ >= 0) {
                    pushEv(s, activeNote_, 0.0f, false);
                    gateOpen_ = false;
                }
                float vel = 0.85f;
                activeNote_ = pickNextNote(arp, vel);
                if (activeNote_ >= 0) {
                    pushEv(s, activeNote_, vel, true);
                    gateOpen_ = true;
                }
            } else if (gateOpen_ && activeNote_ >= 0 && frac >= gateFrac) {
                pushEv(s, activeNote_, 0.0f, false);
                gateOpen_ = false;
            }
        }
        return count;
    }

    lastPpqStep_ = INT64_MIN;
    for (int s = 0; s < numSamples; ++s) {
        const double nextPhase = stepPhase_ + phaseInc;
        if (stepPhase_ >= 1.0 || nextPhase >= 1.0) {
            if (gateOpen_ && activeNote_ >= 0) {
                pushEv(s, activeNote_, 0.0f, false);
                gateOpen_ = false;
            }
            float vel = 0.85f;
            activeNote_ = pickNextNote(arp, vel);
            if (activeNote_ >= 0) {
                pushEv(s, activeNote_, vel, true);
                gateOpen_ = true;
            }
            stepPhase_ = (stepPhase_ >= 1.0) ? 0.0 : (nextPhase - 1.0);
        } else {
            if (gateOpen_ && activeNote_ >= 0 && nextPhase >= gateFrac) {
                pushEv(s, activeNote_, 0.0f, false);
                gateOpen_ = false;
            }
            stepPhase_ = nextPhase;
        }
    }

    return count;
}

// ============================================================================
// VanguardTrancegate
// ============================================================================

void VanguardTrancegate::prepare(double sampleRate) noexcept
{
    sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0) ? sampleRate : 48000.0;
    reset();
}

void VanguardTrancegate::reset() noexcept
{
    freeBeats_ = 0.0;
    envL_ = 1.0f;
    envR_ = 1.0f;
    lastVelocity_ = 1.0f;
    currentStep_ = 0;
    snapNextStep_ = true;
}

void VanguardTrancegate::triggerNote(float velocity01) noexcept
{
    lastVelocity_ = std::clamp(velocity01, 0.05f, 1.0f);
    freeBeats_ = 0.0;
    snapNextStep_ = true;
}

bool VanguardTrancegate::isStepEnabled(uint16_t mask16, uint16_t ext16, int stepIndex) noexcept
{
    // Step 0..15 maps bit 0..15 of mask16; step 16..31 maps bit 0..15 of ext16.
    const int s = ((stepIndex % 32) + 32) % 32;
    if (s < 16)
        return ((mask16 >> s) & 1u) != 0u;
    return ((ext16 >> (s - 16)) & 1u) != 0u;
}

void VanguardTrancegate::processBlock(const TrancegateParams &params,
                                      float *ioL,
                                      float *ioR,
                                      int numSamples,
                                      double bpm,
                                      bool hostPlaying,
                                      double hostPpq) noexcept
{
    if (ioL == nullptr || ioR == nullptr || numSamples <= 0)
        return;

    if (!params.on) {
        envL_ = 1.0f;
        envR_ = 1.0f;
        return;
    }

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 138.0, 20.0, 300.0);
    const double stepBeats = gateSpeedBeats(params.speedDiv);
    const double beatsPerSample = (safeBpm / 60.0) / sr_;
    const int numSteps = (params.numSteps >= 32) ? 32 : 16;

    // De-clicked exponential attack (1.6..10 ms) & contour-shaped release (6..160 ms)
    const float contour = std::clamp(params.contour, 0.0f, 1.0f);
    const double atkSec = 0.0016 + 0.008 * static_cast<double>(contour);
    const double relSec = 0.0060 + 0.154 * static_cast<double>(contour * contour);
    const float atkCoeff = 1.0f - static_cast<float>(std::exp(-1.0 / std::max(1.0, sr_ * atkSec)));
    const float relCoeff = 1.0f - static_cast<float>(std::exp(-1.0 / std::max(1.0, sr_ * relSec)));

    const float mix = std::clamp(params.mix, 0.0f, 1.0f);
    const float velScale = (1.0f - std::clamp(params.velSens, 0.0f, 1.0f))
                         + std::clamp(params.velSens, 0.0f, 1.0f) * lastVelocity_;
    const float depth = std::clamp(mix * velScale, 0.0f, 1.0f);
    const float wetGain = (params.wetLevel > 0.001f) ? (0.35f + 0.65f * std::clamp(params.wetLevel, 0.0f, 1.0f)) : 1.0f;

    const uint16_t rMask16 = params.stereo ? params.maskR16 : params.maskL16;
    const uint16_t rExt16 = params.stereo ? params.extR16 : params.extL16;

    for (int i = 0; i < numSamples; ++i) {
        const double beatNow = (hostPlaying && std::isfinite(hostPpq))
            ? (hostPpq + static_cast<double>(i) * beatsPerSample)
            : (freeBeats_ + static_cast<double>(i) * beatsPerSample);

        const double stepFloat = beatNow / stepBeats;
        const int rawStep = static_cast<int>(std::floor(stepFloat));
        const int step = ((rawStep % numSteps) + numSteps) % numSteps;
        currentStep_ = step;

        const float targetL = isStepEnabled(params.maskL16, params.extL16, step) ? 1.0f : 0.0f;
        const float targetR = isStepEnabled(rMask16, rExt16, step) ? 1.0f : 0.0f;

        if (snapNextStep_) {
            envL_ = targetL;
            envR_ = targetR;
            snapNextStep_ = false;
        } else {
            envL_ += ((targetL > envL_) ? atkCoeff : relCoeff) * (targetL - envL_);
            envR_ += ((targetR > envR_) ? atkCoeff : relCoeff) * (targetR - envR_);
        }

        const float gL = (1.0f - depth) + depth * envL_ * wetGain;
        const float gR = (1.0f - depth) + depth * envR_ * wetGain;
        ioL[i] *= gL;
        ioR[i] *= gR;
    }

    freeBeats_ += static_cast<double>(numSamples) * beatsPerSample;
}

// ============================================================================
// VanguardFxChain (Amp Drive -> 4-Mode Tempo Delay -> Classic/Lush Hall Reverb)
// ============================================================================

void VanguardFxChain::prepare(double sampleRate)
{
    sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0) ? sampleRate : 48000.0;
    const int maxDelaySamples = std::max(8192, static_cast<int>(std::ceil(sr_ * 4.2)));
    dlyBufL_.assign(static_cast<size_t>(maxDelaySamples), 0.0f);
    dlyBufR_.assign(static_cast<size_t>(maxDelaySamples), 0.0f);

    const int maxPreDelay = std::max(1024, static_cast<int>(std::ceil(sr_ * 0.20)));
    preDelayBuf_.assign(static_cast<size_t>(maxPreDelay), 0.0f);

    static constexpr int kCombBase[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static constexpr int kApBase[4] = {556, 441, 341, 225};
    const double scale = sr_ / 44100.0;
    const int modMargin = static_cast<int>(std::ceil(0.0012 * sr_)) + 32;
    for (int i = 0; i < 8; ++i) {
        const int lenL = std::max(128, static_cast<int>(std::lround(kCombBase[i] * scale)) + modMargin);
        const int lenR = std::max(128, static_cast<int>(std::lround((kCombBase[i] + 27) * scale)) + modMargin);
        combL_[static_cast<size_t>(i)].assign(static_cast<size_t>(lenL), 0.0f);
        combR_[static_cast<size_t>(i)].assign(static_cast<size_t>(lenR), 0.0f);
    }
    for (int i = 0; i < 4; ++i) {
        const int lenL = std::max(64, static_cast<int>(std::lround(kApBase[i] * scale)));
        const int lenR = std::max(64, static_cast<int>(std::lround((kApBase[i] + 19) * scale)));
        apL_[static_cast<size_t>(i)].assign(static_cast<size_t>(lenL), 0.0f);
        apR_[static_cast<size_t>(i)].assign(static_cast<size_t>(lenR), 0.0f);
    }

    reset();
}

void VanguardFxChain::reset() noexcept
{
    std::fill(dlyBufL_.begin(), dlyBufL_.end(), 0.0f);
    std::fill(dlyBufR_.begin(), dlyBufR_.end(), 0.0f);
    std::fill(preDelayBuf_.begin(), preDelayBuf_.end(), 0.0f);
    for (auto &c : combL_) std::fill(c.begin(), c.end(), 0.0f);
    for (auto &c : combR_) std::fill(c.begin(), c.end(), 0.0f);
    for (auto &a : apL_) std::fill(a.begin(), a.end(), 0.0f);
    for (auto &a : apR_) std::fill(a.begin(), a.end(), 0.0f);
    dlyWritePos_ = 0;
    dlyLpL_ = dlyLpR_ = dlyHpL_ = dlyHpR_ = 0.0f;
    preDelayPos_ = 0;
    combPosL_.fill(0);
    combPosR_.fill(0);
    combLpL_.fill(0.0f);
    combLpR_.fill(0.0f);
    apPosL_.fill(0);
    apPosR_.fill(0);
    revModPhase_ = 0.0;
}

void VanguardFxChain::processAmp(const AmpParams &amp, float *ioL, float *ioR, int numSamples) noexcept
{
    if (ioL == nullptr || ioR == nullptr || numSamples <= 0)
        return;

    const float drv = std::clamp(amp.drive, 0.0f, 1.0f);
    const float vol = std::clamp(amp.volume, 0.0f, 1.2f);
    const float pan = std::clamp((amp.pan - 0.5f) * 2.0f, -1.0f, 1.0f);
    const float spread = 0.5f + std::clamp(amp.spread, 0.0f, 1.0f) * 0.90f; // M/S stereo width 0.5..1.4

    const float ang = (pan + 1.0f) * 0.78539816f;
    const float panL = std::cos(ang) * 1.41421356f * vol;
    const float panR = std::sin(ang) * 1.41421356f * vol;

    const float driveGain = 1.0f + drv * 4.5f;
    const float driveNorm = 1.0f / std::max(0.35f, fastTanhFx(driveGain));

    for (int i = 0; i < numSamples; ++i) {
        float l = sanitize(ioL[i]);
        float r = sanitize(ioR[i]);

        if (drv > 0.001f) {
            const float asymL = 0.09f * drv * l * l;
            const float asymR = 0.09f * drv * r * r;
            const float sl = (fastTanhFx(l * driveGain + asymL) - fastTanhFx(asymL)) * driveNorm;
            const float sr = (fastTanhFx(r * driveGain + asymR) - fastTanhFx(asymR)) * driveNorm;
            l = l + drv * (sl - l);
            r = r + drv * (sr - r);
        }

        const float mid = 0.5f * (l + r);
        const float side = 0.5f * (l - r) * spread;
        ioL[i] = (mid + side) * panL;
        ioR[i] = (mid - side) * panR;
    }
}

void VanguardFxChain::processDelay(const DelayParams &dly, float *ioL, float *ioR, int numSamples, double bpm) noexcept
{
    if (!dly.on || dly.mix <= 0.001f || ioL == nullptr || ioR == nullptr || numSamples <= 0 || dlyBufL_.empty())
        return;

    const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 138.0, 20.0, 300.0);
    const double secPerBeat = 60.0 / safeBpm;
    const int maxD = static_cast<int>(dlyBufL_.size()) - 4;
    const int sampL = std::clamp(static_cast<int>(std::lround(syncDivBeats(std::clamp(dly.leftSync, 1, 13)) * secPerBeat * sr_)), 16, maxD);
    int sampR = std::clamp(static_cast<int>(std::lround(syncDivBeats(std::clamp(dly.rightSync, 1, 13)) * secPerBeat * sr_)), 16, maxD);

    const int mode = std::clamp(dly.mode, 0, 3);
    const float widen = std::clamp(dly.widen, 0.0f, 1.0f);
    if (mode == 3) {
        // Widen mode adds Haas micro-offset to R tap
        const int haas = static_cast<int>(std::lround(widen * 0.018 * sr_));
        sampR = std::clamp(sampL + haas, 16, maxD);
    }

    const float fb = std::clamp(dly.feedback, 0.0f, 0.92f);
    const float mix = std::clamp(dly.mix, 0.0f, 1.0f);
    const float dampBase = std::clamp(dly.damp, 0.05f, 0.92f);
    const float lpAlpha = static_cast<float>(std::pow(static_cast<double>(dampBase), 44100.0 / sr_));
    const float hpAlpha = 1.0f - static_cast<float>(std::exp(-2.0 * 3.14159265 * 115.0 / sr_));
    const int bufSize = static_cast<int>(dlyBufL_.size());

    for (int i = 0; i < numSamples; ++i) {
        const float inL = sanitize(ioL[i]);
        const float inR = sanitize(ioR[i]);

        const int rPosL = (dlyWritePos_ - sampL + bufSize) % bufSize;
        const int rPosR = (dlyWritePos_ - sampR + bufSize) % bufSize;
        const float tapL = dlyBufL_[static_cast<size_t>(rPosL)];
        const float tapR = dlyBufR_[static_cast<size_t>(rPosR)];

        // Feedback LP + HP damping (clean trance echoes without low-end mud)
        dlyLpL_ = tapL * (1.0f - lpAlpha) + dlyLpL_ * lpAlpha;
        dlyLpR_ = tapR * (1.0f - lpAlpha) + dlyLpR_ * lpAlpha;
        dlyHpL_ += hpAlpha * (dlyLpL_ - dlyHpL_);
        dlyHpR_ += hpAlpha * (dlyLpR_ - dlyHpR_);
        if (std::abs(dlyLpL_) < 1e-24f) dlyLpL_ = 0.0f;
        if (std::abs(dlyLpR_) < 1e-24f) dlyLpR_ = 0.0f;
        if (std::abs(dlyHpL_) < 1e-24f) dlyHpL_ = 0.0f;
        if (std::abs(dlyHpR_) < 1e-24f) dlyHpR_ = 0.0f;

        const float fbSigL = dlyLpL_ - dlyHpL_;
        const float fbSigR = dlyLpR_ - dlyHpR_;

        float writeL = 0.0f;
        float writeR = 0.0f;
        switch (mode) {
            case 0: { // Mono
                const float m = 0.5f * (inL + inR);
                writeL = m + fb * fbSigL;
                writeR = writeL;
                break;
            }
            case 1: // Stereo
                writeL = inL + fb * fbSigL;
                writeR = inR + fb * fbSigR;
                break;
            case 2: { // Ping-Pong / Cross
                const float monoIn = 0.5f * (inL + inR);
                writeL = monoIn * (0.5f + 0.5f * widen) + inL * (0.5f - 0.5f * widen) + fb * fbSigR;
                writeR = inR * (0.5f - 0.5f * widen) + fb * fbSigL;
                break;
            }
            case 3: // Widen
                writeL = inL + fb * (0.7f * fbSigL + 0.3f * fbSigR);
                writeR = inR + fb * (0.7f * fbSigR + 0.3f * fbSigL);
                break;
        }

        dlyBufL_[static_cast<size_t>(dlyWritePos_)] = std::clamp(writeL, -4.0f, 4.0f);
        dlyBufR_[static_cast<size_t>(dlyWritePos_)] = std::clamp(writeR, -4.0f, 4.0f);
        dlyWritePos_ = (dlyWritePos_ + 1) % bufSize;

        const float wetOutL = (mode == 0) ? (0.5f * (tapL + tapR)) : tapL;
        const float wetOutR = (mode == 0) ? (0.5f * (tapL + tapR)) : tapR;
        ioL[i] = inL * (1.0f - 0.25f * mix) + wetOutL * mix;
        ioR[i] = inR * (1.0f - 0.25f * mix) + wetOutR * mix;
    }
}

void VanguardFxChain::processReverb(const ReverbParams &rev, float *ioL, float *ioR, int numSamples) noexcept
{
    if (!rev.on || rev.mix <= 0.001f || ioL == nullptr || ioR == nullptr || numSamples <= 0 || preDelayBuf_.empty())
        return;

    const int preSize = static_cast<int>(preDelayBuf_.size());
    const int preDelaySamples = std::clamp(static_cast<int>(std::lround(std::clamp(rev.preDelay, 0.0f, 1.0f) * 0.11 * sr_)),
                                           1, preSize - 2);
    const float roomFb = 0.72f + 0.235f * std::clamp(rev.roomSize, 0.0f, 1.0f);
    const float dampBase = std::clamp(rev.damp, 0.05f, 0.92f);
    const float damp = static_cast<float>(std::pow(static_cast<double>(dampBase), 44100.0 / sr_));
    const float width = std::clamp(rev.width, 0.0f, 1.0f);
    const float mix = std::clamp(rev.mix, 0.0f, 1.0f);
    const bool lush = rev.lushHall;
    const double modInc = 0.58 / sr_;
    const float modDepthSamp = lush ? static_cast<float>(0.00038 * sr_) : 0.0f;
    const float modBaseSamp = static_cast<float>(0.00046 * sr_) + 4.0f;

    for (int i = 0; i < numSamples; ++i) {
        const float dryL = sanitize(ioL[i]);
        const float dryR = sanitize(ioR[i]);

        preDelayBuf_[static_cast<size_t>(preDelayPos_)] = (dryL + dryR) * 0.16f;
        const int rdPre = (preDelayPos_ - preDelaySamples + preSize) % preSize;
        const float inMono = preDelayBuf_[static_cast<size_t>(rdPre)];
        preDelayPos_ = (preDelayPos_ + 1) % preSize;

        revModPhase_ += modInc;
        if (revModPhase_ >= 1.0)
            revModPhase_ -= 1.0;
        const float modSin = lush ? static_cast<float>(std::sin(revModPhase_ * 6.283185307)) : 0.0f;
        const float modCos = lush ? static_cast<float>(std::cos(revModPhase_ * 6.283185307)) : 0.0f;

        float outL = 0.0f;
        float outR = 0.0f;

        for (int c = 0; c < 8; ++c) {
            const size_t ci = static_cast<size_t>(c);
            auto &bL = combL_[ci];
            auto &bR = combR_[ci];
            const int lenL = static_cast<int>(bL.size());
            const int lenR = static_cast<int>(bR.size());
            const int wL = combPosL_[ci];
            const int wR = combPosR_[ci];

            float yL = 0.0f;
            float yR = 0.0f;
            if (lush && c < 4) {
                const float off = std::max(1.0f, modBaseSamp + modDepthSamp * ((c & 1) ? modSin : modCos));
                const int offInt = static_cast<int>(off);
                const int i0L = (wL + offInt) % lenL;
                const int i1L = (i0L + 1) % lenL;
                const float fL = off - static_cast<float>(offInt);
                yL = bL[static_cast<size_t>(i0L)] + fL * (bL[static_cast<size_t>(i1L)] - bL[static_cast<size_t>(i0L)]);

                const int i0R = (wR + offInt) % lenR;
                const int i1R = (i0R + 1) % lenR;
                yR = bR[static_cast<size_t>(i0R)] + fL * (bR[static_cast<size_t>(i1R)] - bR[static_cast<size_t>(i0R)]);
            } else {
                yL = bL[static_cast<size_t>(wL)];
                yR = bR[static_cast<size_t>(wR)];
            }

            combLpL_[ci] = yL * (1.0f - damp) + combLpL_[ci] * damp;
            combLpR_[ci] = yR * (1.0f - damp) + combLpR_[ci] * damp;
            if (std::abs(combLpL_[ci]) < 1e-24f) combLpL_[ci] = 0.0f;
            if (std::abs(combLpR_[ci]) < 1e-24f) combLpR_[ci] = 0.0f;

            bL[static_cast<size_t>(wL)] = inMono + combLpL_[ci] * roomFb;
            bR[static_cast<size_t>(wR)] = inMono + combLpR_[ci] * roomFb;
            combPosL_[ci] = (wL + 1) % lenL;
            combPosR_[ci] = (wR + 1) % lenR;

            outL += yL;
            outR += yR;
        }

        for (int a = 0; a < 4; ++a) {
            const size_t ai = static_cast<size_t>(a);
            auto &aL = apL_[ai];
            auto &aR = apR_[ai];
            const float bufL = aL[static_cast<size_t>(apPosL_[ai])];
            const float bufR = aR[static_cast<size_t>(apPosR_[ai])];
            const float vnL = outL + bufL * 0.5f;
            const float vnR = outR + bufR * 0.5f;
            aL[static_cast<size_t>(apPosL_[ai])] = (std::abs(vnL) < 1e-24f) ? 0.0f : vnL;
            aR[static_cast<size_t>(apPosR_[ai])] = (std::abs(vnR) < 1e-24f) ? 0.0f : vnR;
            outL = bufL - vnL * 0.5f;
            outR = bufR - vnR * 0.5f;
            apPosL_[ai] = (apPosL_[ai] + 1) % static_cast<int>(aL.size());
            apPosR_[ai] = (apPosR_[ai] + 1) % static_cast<int>(aR.size());
        }

        const float wetMid = 0.5f * (outL + outR);
        const float wetSide = 0.5f * (outL - outR) * width;
        const float wetL = wetMid + wetSide;
        const float wetR = wetMid - wetSide;

        ioL[i] = dryL * (1.0f - 0.28f * mix) + wetL * mix;
        ioR[i] = dryR * (1.0f - 0.28f * mix) + wetR * mix;
    }
}

} // namespace vanguard
