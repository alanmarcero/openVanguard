/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardEngine.h"

#include <algorithm>
#include <cmath>

namespace vanguard
{

namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

float envTimeParamToCoeff(float param01, float minSec, float maxSec, double sr) noexcept
{
    const float p = std::clamp(param01, 0.0f, 1.0f);
    const double sec = static_cast<double>(minSec)
                     + static_cast<double>(maxSec - minSec) * static_cast<double>(p * p * p);
    const double samples = std::max(1.0, sec * sr);
    return static_cast<float>(1.0 - std::exp(-1.0 / (samples * 0.35)));
}

float lfoRateParamToHz(float rate01) noexcept
{
    const float r = std::clamp(rate01, 0.0f, 1.0f);
    return 0.05f * std::pow(1200.0f, r); // 0.05 Hz .. 60 Hz exponential
}

float unisonCenterShare(float count, float body) noexcept
{
    const float sides = std::max(1.0f, count - 1.0f);
    const float maximum = std::max(0.76f, sides / (sides + 0.65f));
    return (1.0f - body) / count + body * maximum;
}

} // namespace

VanguardEngine::VanguardEngine()
    : voices_(static_cast<size_t>(kMaxVoices))
{
    patch_ = VanguardPatch::makeInit();
    resetTuning12Tet(440.0f);
    for (int i = 0; i < kMaxVoices; ++i) {
        voices_[static_cast<size_t>(i)].cardId = static_cast<uint32_t>(i);
        for (int o = 0; o < 3; ++o)
            voices_[static_cast<size_t>(i)].oscs[static_cast<size_t>(o)].reset(0x13579BDFu + static_cast<uint32_t>(i * 31 + o * 7), true);
    }
    prepare(48000.0, 512);
}

float VanguardEngine::unisonCardTrim(uint32_t card, uint32_t lane) noexcept
{
    uint32_t x = (card + 1u) * 0x9E3779B9u + (lane + 1u) * 0x85EBCA6Bu;
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

float VanguardEngine::unisonPanForSlot(int slot, int count) noexcept
{
    if (count <= 1)
        return 0.0f;
    if (count == 2)
        return (slot == 0) ? -0.70710678f : 0.70710678f;
    const int pairs = (count - 1) / 2;
    if (slot == 0 || slot > pairs * 2)
        return 0.0f;
    const int pair = (slot + 1) / 2;
    const float width = std::sqrt(static_cast<float>(pair) / static_cast<float>(pairs));
    return (((slot ^ pair) & 1) != 0) ? width : -width;
}

float VanguardEngine::unisonHermiteWander(uint32_t card, double seconds) noexcept
{
    const double phase = seconds * (0.65 + 0.20 * static_cast<double>(unisonCardTrim(card, 16u)))
                       + 0.5 * (1.0 + static_cast<double>(unisonCardTrim(card, 17u)));
    const auto epoch = static_cast<uint32_t>(std::max(0.0, phase));
    const float t = static_cast<float>(phase - static_cast<double>(epoch));
    const float a = unisonCardTrim(card, 18u + epoch);
    const float b = unisonCardTrim(card, 19u + epoch);
    return a + t * t * (3.0f - 2.0f * t) * (b - a);
}

void VanguardEngine::prepare(double sampleRate, int /*maxBlockSize*/)
{
    sr_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0 && sampleRate <= 384000.0) ? sampleRate : 48000.0;
    invSr_ = static_cast<float>(1.0 / sr_);

    const float g = std::tan(kPi * std::min(210.0f, 0.25f * static_cast<float>(sr_)) * invSr_);
    bodyG_ = g;
    bodyR_ = 1.41421356f;
    bodyH_ = 1.0f / (1.0f + bodyR_ * g + g * g);

    for (int i = 0; i < kMaxVoices; ++i) {
        auto &v = voices_[static_cast<size_t>(i)];
        v.cardId = static_cast<uint32_t>(i);
        for (auto &osc : v.oscs)
            osc.prepare(sr_);
        v.filter.prepare(sr_);
    }

    arp_.prepare(sr_);
    gate_.prepare(sr_);
    fx_.prepare(sr_);
    reset();
}

void VanguardEngine::reset() noexcept
{
    for (int i = 0; i < kMaxVoices; ++i) {
        auto &v = voices_[static_cast<size_t>(i)];
        v.active = false;
        v.gate = false;
        v.sustained = false;
        v.fromArp = false;
        v.env1.reset();
        v.env2.reset();
        v.filter.reset();
        v.bodyL.reset();
        v.bodyR.reset();
        for (int l = 0; l < 3; ++l)
            v.lfos[static_cast<size_t>(l)].reset(0x1234u + static_cast<uint32_t>(i * 17 + l));
    }
    monoStackCount_ = 0;
    hasLastMonoPitch_ = false;
    sustainDown_ = false;
    pitchBend_ = 0.0f;
    modWheel_ = 0.0f;
    aftertouch_ = 0.0f;
    vibPhase_ = 0.0f;
    unisonSumDrive_ = 0.0f;
    arp_.reset();
    gate_.reset();
    fx_.reset();
    telemetry_ = Telemetry{};
}

void VanguardEngine::setPatch(const VanguardPatch &patch) noexcept
{
    const bool arpTurnedOff = (patch_.arp.on && !patch.arp.on);
    const bool holdTurnedOff = (patch_.arp.hold && !patch.arp.hold);
    patch_ = patch;
    if (holdTurnedOff)
        arp_.setHold(false);
    if (arpTurnedOff) {
        arp_.allNotesOff();
        for (auto &v : voices_) {
            if (v.active && v.fromArp) {
                v.gate = false;
                v.env1.release();
                v.env2.release();
            }
        }
    }
}

void VanguardEngine::setHostTransport(double bpm, bool isPlaying, double ppqPosition) noexcept
{
    if (std::isfinite(bpm) && bpm >= 20.0 && bpm <= 300.0)
        hostBpm_ = bpm;
    hostPlaying_ = isPlaying;
    if (std::isfinite(ppqPosition))
        hostPpq_ = ppqPosition;
}

void VanguardEngine::setTuningTable(const std::array<float, 128> &midiNoteTable) noexcept
{
    tuningNotes_ = midiNoteTable;
}

void VanguardEngine::resetTuning12Tet(float a4Hz) noexcept
{
    a4Hz_ = std::clamp(std::isfinite(a4Hz) ? a4Hz : 440.0f, 300.0f, 600.0f);
    for (int n = 0; n < 128; ++n)
        tuningNotes_[static_cast<size_t>(n)] = static_cast<float>(n);
}

void VanguardEngine::setMidiOutCallback(MidiNoteCallback cb, void *ctx) noexcept
{
    midiOutCb_ = cb;
    midiOutCtx_ = ctx;
}

float VanguardEngine::noteToHz(float fractionalMidiNote) const noexcept
{
    const float clamped = std::clamp(fractionalMidiNote, -24.0f, 144.0f);
    const int n0 = std::clamp(static_cast<int>(std::floor(clamped)), 0, 126);
    const float frac = clamped - static_cast<float>(n0);
    float tunedNote = clamped;
    if (clamped >= 0.0f && clamped <= 127.0f) {
        const float t0 = tuningNotes_[static_cast<size_t>(n0)];
        const float t1 = tuningNotes_[static_cast<size_t>(std::min(127, n0 + 1))];
        tunedNote = t0 + frac * (t1 - t0);
    }
    return a4Hz_ * std::exp2((tunedNote - 69.0f) / 12.0f);
}

int VanguardEngine::allocateVoiceSlot() noexcept
{
    const int limit = std::clamp(patch_.maxPolyphony, 1, kMaxVoices);
    const int pool = unison_.enabled
        ? std::min(kMaxVoices, std::max(limit, std::clamp(unison_.voices, 2, 12) * 2))
        : limit;

    // 1. Free inactive voice
    for (int i = 0; i < pool; ++i) {
        if (!voices_[static_cast<size_t>(i)].active)
            return i;
    }

    // 2. Quietest releasing voice (or direct steal priority when all voices held)
    int bestRelease = -1;
    double lowestRelLevel = 1e9;
    for (int i = 0; i < pool; ++i) {
        const auto &v = voices_[static_cast<size_t>(i)];
        if (!v.gate && v.env1.level < lowestRelLevel) {
            lowestRelLevel = v.env1.level;
            bestRelease = i;
        }
    }
    if (bestRelease >= 0)
        return bestRelease;

    // 3. Active voice steal according to configured voiceStealPriority_
    int chosen = 0;
    for (int i = 1; i < pool; ++i) {
        const auto &cand = voices_[static_cast<size_t>(i)];
        const auto &cur = voices_[static_cast<size_t>(chosen)];
        const bool take = (voiceStealPriority_ == 1) ? (cand.env1.level < cur.env1.level)
                        : (voiceStealPriority_ == 2) ? (cand.midiNote < cur.midiNote)
                        : (voiceStealPriority_ == 3) ? (cand.midiNote > cur.midiNote)
                                                     : (cand.age < cur.age);
        if (take)
            chosen = i;
    }
    return chosen;
}

void VanguardEngine::internalVoiceNoteOn(int midiNote, float velocity01, bool fromArp) noexcept
{
    const int note = std::clamp(midiNote, 0, 127);
    const float vel = std::clamp(velocity01, 0.01f, 1.0f);
    const int stackCount = unison_.enabled ? std::clamp(unison_.voices, 2, 12) : 1;
    const bool isMono = (patch_.voiceMode == 1 || patch_.voiceMode == 2);
    const bool isLegato = (patch_.voiceMode == 2);

    // Trigger Trancegate step phase when first voice starts while host transport is stopped
    bool anyHeldBefore = false;
    for (const auto &v : voices_) {
        if (v.active && v.gate) {
            anyHeldBefore = true;
            break;
        }
    }
    if (!anyHeldBefore && !hostPlaying_)
        gate_.triggerNote(vel);

    if (isMono) {
        // Push onto mono note stack
        for (int i = 0; i < monoStackCount_; ++i) {
            if (monoStack_[static_cast<size_t>(i)].note == note) {
                for (int j = i; j + 1 < monoStackCount_; ++j)
                    monoStack_[static_cast<size_t>(j)] = monoStack_[static_cast<size_t>(j + 1)];
                --monoStackCount_;
                break;
            }
        }
        if (monoStackCount_ < static_cast<int>(monoStack_.size()))
            monoStack_[static_cast<size_t>(monoStackCount_++)] = {note, vel};

        int playNote = note;
        float playVel = vel;
        if (monoNotePriority_ != 0 && monoStackCount_ > 0) {
            int bestIdx = monoStackCount_ - 1;
            for (int i = 0; i < monoStackCount_; ++i) {
                const int n = monoStack_[static_cast<size_t>(i)].note;
                const int bn = monoStack_[static_cast<size_t>(bestIdx)].note;
                if ((monoNotePriority_ == 1 && n < bn) || (monoNotePriority_ == 2 && n > bn))
                    bestIdx = i;
            }
            playNote = monoStack_[static_cast<size_t>(bestIdx)].note;
            playVel = monoStack_[static_cast<size_t>(bestIdx)].velocity;
        }

        const bool legatoOverlap = isLegato && anyHeldBefore;
        const float startPitch = (patch_.glideTime > 0.005f && hasLastMonoPitch_)
            ? lastMonoPitch_
            : ((patch_.glideTime > 0.005f && patch_.glideOffset > 0)
                   ? static_cast<float>(playNote - patch_.glideOffset)
                   : static_cast<float>(playNote));

        for (int s = 0; s < kMaxVoices; ++s) {
            auto &v = voices_[static_cast<size_t>(s)];
            if (s >= stackCount) {
                if (v.active) {
                    v.gate = false;
                    v.env1.release();
                    v.env2.release();
                }
                continue;
            }
            const bool wasActive = v.active;
            v.active = true;
            v.gate = true;
            v.sustained = false;
            v.fromArp = fromArp;
            v.midiNote = playNote;
            v.unisonSlot = s;
            v.unisonCount = stackCount;
            v.age = ++voiceAgeSeq_;
            v.velocity = playVel;
            v.targetPitchNote = static_cast<float>(playNote);
            v.currentPitchNote = (wasActive && legatoOverlap) ? v.currentPitchNote : startPitch;
            if (!legatoOverlap || !wasActive) {
                for (int o = 0; o < 3; ++o)
                    v.oscs[static_cast<size_t>(o)].triggerNote(patch_.freePhase, static_cast<uint32_t>(playNote * 13 + s));
                for (int l = 0; l < 3; ++l) {
                    if (patch_.lfo[static_cast<size_t>(l)].retrig)
                        v.lfos[static_cast<size_t>(l)].phase = 0.0f;
                }
            }
            v.env1.trigger(legatoOverlap && wasActive);
            v.env2.trigger(legatoOverlap && wasActive);
        }
        lastMonoPitch_ = static_cast<float>(playNote);
        hasLastMonoPitch_ = true;
        return;
    }

    // Polyphonic mode: reuse existing voices for same note if retriggered, else allocate stackCount slots
    for (auto &v : voices_) {
        if (v.active && v.midiNote == note && v.fromArp == fromArp) {
            v.gate = false;
            v.env1.release();
            v.env2.release();
        }
    }

    const float startPitch = (patch_.glideTime > 0.005f && hasLastMonoPitch_)
        ? lastMonoPitch_
        : ((patch_.glideTime > 0.005f && patch_.glideOffset > 0)
               ? static_cast<float>(note - patch_.glideOffset)
               : static_cast<float>(note));

    for (int s = 0; s < stackCount; ++s) {
        const int idx = allocateVoiceSlot();
        auto &v = voices_[static_cast<size_t>(idx)];
        const bool stealing = v.active;
        v.active = true;
        v.gate = true;
        v.sustained = false;
        v.fromArp = fromArp;
        v.midiNote = note;
        v.unisonSlot = s;
        v.unisonCount = stackCount;
        v.age = ++voiceAgeSeq_;
        v.velocity = vel;
        v.targetPitchNote = static_cast<float>(note);
        v.currentPitchNote = startPitch;
        if (!stealing) {
            v.filter.reset();
            v.bodyL.reset();
            v.bodyR.reset();
            v.env1.reset();
            v.env2.reset();
        }
        for (int o = 0; o < 3; ++o)
            v.oscs[static_cast<size_t>(o)].triggerNote(patch_.freePhase, static_cast<uint32_t>(note * 19 + s));
        for (int l = 0; l < 3; ++l) {
            if (patch_.lfo[static_cast<size_t>(l)].retrig)
                v.lfos[static_cast<size_t>(l)].phase = 0.0f;
        }
        v.env1.trigger(false);
        v.env2.trigger(false);
    }

    lastMonoPitch_ = static_cast<float>(note);
    hasLastMonoPitch_ = true;
}

void VanguardEngine::internalVoiceNoteOff(int midiNote, bool fromArp) noexcept
{
    const int note = std::clamp(midiNote, 0, 127);
    const bool isMono = (patch_.voiceMode == 1 || patch_.voiceMode == 2);

    if (isMono) {
        for (int i = 0; i < monoStackCount_; ++i) {
            if (monoStack_[static_cast<size_t>(i)].note == note) {
                for (int j = i; j + 1 < monoStackCount_; ++j)
                    monoStack_[static_cast<size_t>(j)] = monoStack_[static_cast<size_t>(j + 1)];
                --monoStackCount_;
                break;
            }
        }
        if (monoStackCount_ > 0) {
            int bestIdx = monoStackCount_ - 1;
            if (monoNotePriority_ != 0) {
                for (int i = 0; i < monoStackCount_; ++i) {
                    const int n = monoStack_[static_cast<size_t>(i)].note;
                    const int bn = monoStack_[static_cast<size_t>(bestIdx)].note;
                    if ((monoNotePriority_ == 1 && n < bn) || (monoNotePriority_ == 2 && n > bn))
                        bestIdx = i;
                }
            }
            const auto &top = monoStack_[static_cast<size_t>(bestIdx)];
            for (auto &v : voices_) {
                if (v.active && v.gate) {
                    v.midiNote = top.note;
                    v.targetPitchNote = static_cast<float>(top.note);
                    if (patch_.voiceMode == 1) {
                        v.env1.trigger(false);
                        v.env2.trigger(false);
                    }
                }
            }
            lastMonoPitch_ = static_cast<float>(top.note);
            return;
        }
    }

    for (auto &v : voices_) {
        if (!v.active || v.midiNote != note || v.fromArp != fromArp)
            continue;
        if (sustainDown_ && !fromArp) {
            v.sustained = true;
        } else {
            v.gate = false;
            v.sustained = false;
            v.env1.release();
            v.env2.release();
        }
    }
}

void VanguardEngine::noteOn(int midiNote, float velocity01, int /*channel*/) noexcept
{
    if (velocity01 <= 0.0f) {
        noteOff(midiNote, 0);
        return;
    }
    if (patch_.arp.on) {
        arp_.noteOn(midiNote, velocity01, patch_.arp.hold);
        return;
    }
    internalVoiceNoteOn(midiNote, velocity01, false);
}

void VanguardEngine::noteOff(int midiNote, int /*channel*/) noexcept
{
    if (patch_.arp.on) {
        arp_.noteOff(midiNote, patch_.arp.hold, sustainDown_);
        return;
    }
    internalVoiceNoteOff(midiNote, false);
}

void VanguardEngine::setPitchBend(float bipolarMinus1To1) noexcept
{
    pitchBend_ = std::isfinite(bipolarMinus1To1) ? std::clamp(bipolarMinus1To1, -1.0f, 1.0f) : 0.0f;
}

void VanguardEngine::setModWheel(float norm01) noexcept
{
    modWheel_ = std::isfinite(norm01) ? std::clamp(norm01, 0.0f, 1.0f) : 0.0f;
}

void VanguardEngine::setAftertouch(float norm01) noexcept
{
    aftertouch_ = std::isfinite(norm01) ? std::clamp(norm01, 0.0f, 1.0f) : 0.0f;
}

void VanguardEngine::setSustainPedal(bool down) noexcept
{
    if (sustainDown_ == down)
        return;
    sustainDown_ = down;
    if (!sustainDown_) {
        arp_.releaseSustained(patch_.arp.hold);
        for (auto &v : voices_) {
            if (v.active && v.sustained) {
                v.sustained = false;
                v.gate = false;
                v.env1.release();
                v.env2.release();
            }
        }
    }
}

void VanguardEngine::allNotesOff() noexcept
{
    // CC 123: release all voices and clear latched arp
    sustainDown_ = false;
    monoStackCount_ = 0;
    arp_.allNotesOff();
    for (auto &v : voices_) {
        if (v.active) {
            v.gate = false;
            v.sustained = false;
            v.env1.release();
            v.env2.release();
        }
    }
}

void VanguardEngine::allSoundOff() noexcept
{
    // CC 120: silence all voices + clear delay/reverb/trancegate buffers immediately
    sustainDown_ = false;
    monoStackCount_ = 0;
    arp_.reset();
    gate_.reset();
    fx_.reset();
    for (auto &v : voices_) {
        v.active = false;
        v.gate = false;
        v.sustained = false;
        v.env1.reset();
        v.env2.reset();
        v.filter.reset();
        v.bodyL.reset();
        v.bodyR.reset();
    }
    telemetry_.activeVoices = 0;
    telemetry_.peakL = 0.0f;
    telemetry_.peakR = 0.0f;
}

void VanguardEngine::handleMidiCc(int cc, int value, int /*channel*/) noexcept
{
    const int v = std::clamp(value, 0, 127);
    switch (cc) {
        case 1:  setModWheel(static_cast<float>(v) / 127.0f); break;
        case 64: setSustainPedal(v >= 64); break;
        case 120: allSoundOff(); break;
        case 123: allNotesOff(); break;
        default: break;
    }
}

float VanguardEngine::evalLfo(LfoState &st, const LfoParams &lp, float dtSample) noexcept
{
    float freqHz = 1.0f;
    if (lp.syncDiv > 0) {
        const double beats = syncDivBeats(lp.syncDiv);
        const double secPerCycle = std::max(0.02, beats * (60.0 / std::max(20.0, hostBpm_)));
        freqHz = static_cast<float>(1.0 / secPerCycle);
    } else {
        freqHz = lfoRateParamToHz(lp.rate);
    }

    const float prev = st.phase;
    st.phase += freqHz * dtSample;
    st.phase -= std::floor(st.phase);

    float out = 0.0f;
    switch (std::clamp(lp.wave, 0, 4)) {
        case 0: // Sine
            out = std::sin(kTwoPi * st.phase);
            break;
        case 1: // Triangle
            out = 1.0f - 4.0f * std::abs(st.phase - 0.5f);
            break;
        case 2: // Saw
            out = 2.0f * st.phase - 1.0f;
            break;
        case 3: // Square
            out = (st.phase < 0.5f) ? 1.0f : -1.0f;
            break;
        case 4: // S&H
            if (st.phase < prev) {
                st.rng = st.rng * 1664525u + 1013904223u;
                st.shValue = static_cast<float>(st.rng >> 8) * (1.0f / 8388608.0f) - 1.0f;
            }
            out = st.shValue;
            break;
    }
    st.lastOut = out;
    return out;
}

void VanguardEngine::renderVoiceSubSpan(float *outL, float *outR, int startSample, int count) noexcept
{
    if (count <= 0)
        return;

    const float atk1 = envTimeParamToCoeff(patch_.env1.attack, 0.0008f, 5.5f, sr_);
    const float dec1 = envTimeParamToCoeff(patch_.env1.decay, 0.0040f, 7.5f, sr_);
    const float sus1 = std::clamp(patch_.env1.sustain, 0.0f, 1.0f);
    const float rel1 = envTimeParamToCoeff(patch_.env1.release, 0.0040f, 9.0f, sr_);

    const float atk2 = envTimeParamToCoeff(patch_.env2.attack, 0.0008f, 5.5f, sr_);
    const float dec2 = envTimeParamToCoeff(patch_.env2.decay, 0.0040f, 7.5f, sr_);
    const float sus2 = std::clamp(patch_.env2.sustain, 0.0f, 1.0f);
    const float rel2 = envTimeParamToCoeff(patch_.env2.release, 0.0040f, 9.0f, sr_);

    const float glideCoeff = (patch_.glideTime <= 0.002f)
        ? 1.0f
        : (1.0f - static_cast<float>(std::exp(-1.0 / std::max(1.0, sr_ * (0.004 + 1.25 * patch_.glideTime * patch_.glideTime)))));

    const bool uniOn = unison_.enabled && unison_.voices >= 2;
    const float uniModelScale = (unison_.model == 1) ? 0.60f : 1.0f;
    const float uniAnalogAmt = (uniOn && unison_.model > 0) ? std::clamp(unison_.vintage, 0.0f, 1.0f) : 0.0f;
    const float uniBodyAmt = (uniOn && unison_.model > 0) ? std::clamp(unison_.body, 0.0f, 1.0f) : 0.0f;
    const float uniSpread = uniOn ? std::clamp(unison_.spread, 0.0f, 1.0f) : 0.0f;
    const float uniDetuneSemis = uniOn ? (std::clamp(unison_.detuneCents, 0.0f, 50.0f) * uniModelScale * 0.01f) : 0.0f;
    const float sumDriveStep = 0.18f / std::max(1.0f, 0.005f * static_cast<float>(sr_));

    const float bendSemis = pitchBend_ * static_cast<float>(std::clamp(patch_.bendRange, 1, 24));
    const float exprCutOct = (modWheel_ * 1.15f) + (aftertouch_ * 1.25f);

    float maxE1 = 0.0f;
    float maxE2 = 0.0f;
    float lastCutHz = patch_.filter.cutoffHz;
    std::array<float, 3> lfoSnap{};
    bool capturedLfo = false;

    for (int s = 0; s < count; ++s) {
        const int idx = startSample + s;
        float mixL = 0.0f;
        float mixR = 0.0f;

        vibPhase_ += 5.6f * invSr_;
        if (vibPhase_ >= 1.0f)
            vibPhase_ -= 1.0f;
        const float modVibSemis = (modWheel_ * 0.42f + aftertouch_ * 0.20f) * std::sin(kTwoPi * vibPhase_);
        const double tNow = elapsedSec_ + static_cast<double>(s) * static_cast<double>(invSr_);

        for (int vi = 0; vi < kMaxVoices; ++vi) {
            auto &v = voices_[static_cast<size_t>(vi)];
            if (!v.active)
                continue;

            const float e1 = v.env1.step(atk1, dec1, sus1, rel1);
            const float e2 = v.env2.step(atk2, dec2, sus2, rel2);
            if (v.env1.stage == AdsrState::Stage::Idle) {
                v.active = false;
                continue;
            }
            maxE1 = std::max(maxE1, e1);
            maxE2 = std::max(maxE2, e2);

            v.currentPitchNote += glideCoeff * (v.targetPitchNote - v.currentPitchNote);

            float lfoOut[3]{};
            for (int l = 0; l < 3; ++l)
                lfoOut[l] = evalLfo(v.lfos[static_cast<size_t>(l)], patch_.lfo[static_cast<size_t>(l)], invSr_);
            if (!capturedLfo) {
                lfoSnap = {lfoOut[0], lfoOut[1], lfoOut[2]};
                capturedLfo = true;
            }

            // Unison per-slot detune + Hermite analog wander + permanent card trim
            float uniPitchOffset = 0.0f;
            float uniCutTrimOct = 0.0f;
            float uniVcaTrim = 1.0f;
            const int uCount = std::max(1, v.unisonCount);
            if (uniOn && uCount >= 2) {
                float slotPos = 0.0f;
                if (uCount == 2) {
                    slotPos = (v.unisonSlot == 0) ? -0.5f : 0.5f;
                } else {
                    const int step = (v.unisonSlot & 1) ? ((v.unisonSlot + 1) / 2) : -(v.unisonSlot / 2);
                    slotPos = static_cast<float>(step) / static_cast<float>(std::max(1, uCount / 2));
                }
                const float drift = uniAnalogAmt * 0.045f * unisonHermiteWander(v.cardId, tNow);
                const float cardPitchTrim = uniAnalogAmt * 0.018f * unisonCardTrim(v.cardId, 1u);
                uniPitchOffset = slotPos * uniDetuneSemis + drift + cardPitchTrim;
                uniCutTrimOct = uniAnalogAmt * 0.075f * unisonCardTrim(v.cardId, 2u);
                uniVcaTrim = 1.0f + uniAnalogAmt * 0.045f * unisonCardTrim(v.cardId, 3u);
            } else if (baseVintageDrift_ > 0.001f) {
                uniPitchOffset = baseVintageDrift_ * 0.032f * unisonHermiteWander(v.cardId, tNow);
                uniCutTrimOct = baseVintageDrift_ * 0.055f * unisonCardTrim(v.cardId, 2u);
            }

            const float baseNote = v.currentPitchNote
                                 + bendSemis
                                 + modVibSemis
                                 + uniPitchOffset
                                 + e1 * patch_.env1.toPitch * 24.0f
                                 + e2 * patch_.env2.toPitch * 36.0f;

            float oscSumL = 0.0f;
            float oscSumR = 0.0f;
            for (int o = 0; o < 3; ++o) {
                const auto &op = patch_.osc[static_cast<size_t>(o)];
                if (op.mute || op.wave <= 0 || op.level <= 0.0005f)
                    continue;

                // LFO i modulates Osc i pitch & PWM; LFO 1 also subtly modulates Osc 2/3 if their own LFO pitch is 0
                const float lfoPitch = lfoOut[o] * patch_.lfo[static_cast<size_t>(o)].toPitch * 12.0f
                                     + ((o > 0 && std::abs(patch_.lfo[static_cast<size_t>(o)].toPitch) < 1e-4f)
                                            ? (lfoOut[0] * patch_.lfo[0].toPitch * 12.0f)
                                            : 0.0f);
                const float lfoPwm = lfoOut[o] * patch_.lfo[static_cast<size_t>(o)].toPwm * 0.45f;

                const float oscNote = baseNote
                                    + static_cast<float>(op.semitone)
                                    + op.fineCents * 0.01f
                                    + lfoPitch;
                const float oscPw = std::clamp(op.pw
                                             + e1 * patch_.env1.toPwm * 0.45f
                                             + e2 * patch_.env2.toPwm * 0.45f
                                             + lfoPwm,
                                               0.03f, 0.97f);

                float oL = 0.0f, oR = 0.0f;
                v.oscs[static_cast<size_t>(o)].processSample(
                    op.wave, noteToHz(oscNote), oscPw, patch_.fatness, patch_.vcsVoices, patch_.characterMode, oL, oR);
                oscSumL += oL * op.level;
                oscSumR += oR * op.level;
            }

            oscSumL *= 0.42f;
            oscSumR *= 0.42f;

            // Multimode ZDF Filter with Cutoff, Keytrack, Env1, Env2, LFO 1..3, ModWheel/AT, and Resonance modulation
            const float ktOct = ((v.currentPitchNote - 60.0f) / 12.0f) * patch_.filter.keytrack;
            const float lfoCutOct = (lfoOut[0] * patch_.lfo[0].toCutoff
                                   + lfoOut[1] * patch_.lfo[1].toCutoff
                                   + lfoOut[2] * patch_.lfo[2].toCutoff) * 3.5f;
            const float cutOct = ktOct
                               + exprCutOct
                               + uniCutTrimOct
                               + e1 * patch_.env1.toCutoff * 5.0f
                               + e2 * patch_.env2.toCutoff * 8.0f
                               + lfoCutOct;
            const float modCutHz = std::clamp(patch_.filter.cutoffHz * std::exp2(std::clamp(cutOct, -8.0f, 8.0f)),
                                              20.0f, 20000.0f);
            const float modReso = std::clamp(patch_.filter.resonance + e2 * patch_.env2.toReso * 0.65f, 0.0f, 0.98f);
            lastCutHz = modCutHz;

            v.filter.processSampleStereo(patch_.filter.type, modCutHz, modReso, patch_.filter.drive, oscSumL, oscSumR);

            // VCA Velocity + ENV 1 contour
            const float velBlend = std::clamp(0.5f * (patch_.env1.velSens + patch_.amp.velSens), 0.0f, 1.0f);
            const float velGain = (1.0f - velBlend) + velBlend * v.velocity;
            const float ampEnv = e1 * velGain * uniVcaTrim;
            float vL = oscSumL * ampEnv;
            float vR = oscSumR * ampEnv;

            if (uniOn && uCount >= 2) {
                // ZDF ~210 Hz Body center crossover + equal-power ±0.70710678f (2v) / concave (3+v) pan!
                const float nF = static_cast<float>(uCount);
                const float share = (uniBodyAmt > 0.0f) ? unisonCenterShare(nF, uniBodyAmt) : (1.0f / nF);
                const float hiWeight = (v.unisonSlot == 0)
                    ? std::sqrt(share)
                    : std::sqrt(std::max(0.0f, (1.0f - share) / std::max(1.0f, nF - 1.0f)));
                const float lowWeight = (v.unisonSlot == 0)
                    ? std::sqrt(std::min(0.98f, share + 0.22f * uniBodyAmt))
                    : std::sqrt(std::max(0.0f, (1.0f - std::min(0.98f, share + 0.22f * uniBodyAmt)) / std::max(1.0f, nF - 1.0f)));

                auto split210 = [&](BodyCrossover210 &b, float in) noexcept -> float {
                    const float hp = (in - (bodyR_ + bodyG_) * b.bp1 - b.lp1) * bodyH_;
                    const float v1 = bodyG_ * hp;
                    const float bp = v1 + b.bp1;
                    b.bp1 = bp + v1;
                    const float v2 = bodyG_ * bp;
                    const float low = v2 + b.lp1;
                    b.lp1 = low + v2;
                    return low;
                };

                const float lowL = split210(v.bodyL, vL);
                const float lowR = split210(v.bodyR, vR);
                const float hiL = vL - uniBodyAmt * lowL;
                const float hiR = vR - uniBodyAmt * lowR;

                const float pan = std::clamp(unisonPanForSlot(v.unisonSlot, uCount) * uniSpread, -1.0f, 1.0f);
                const float ang = (pan + 1.0f) * 0.78539816f;
                const float pL = std::cos(ang) * 1.41421356f;
                const float pR = std::sin(ang) * 1.41421356f;

                const float lowMono = 0.5f * (lowL + lowR) * lowWeight;
                vL = uniBodyAmt * lowMono + hiL * hiWeight * pL;
                vR = uniBodyAmt * lowMono + hiR * hiWeight * pR;
            }

            mixL += vL;
            mixR += vR;
        }

        // Gentle analog bus compression when Analog Unison (model > 0) is active
        unisonSumDrive_ = std::clamp(unisonSumDrive_ + ((uniOn && unison_.model > 0) ? sumDriveStep : -sumDriveStep),
                                     0.0f, 0.18f);
        if (unisonSumDrive_ > 0.0f) {
            mixL /= std::sqrt(1.0f + unisonSumDrive_ * mixL * mixL);
            mixR /= std::sqrt(1.0f + unisonSumDrive_ * mixR * mixR);
        }

        outL[idx] = mixL;
        outR[idx] = mixR;
    }

    telemetry_.env1Peak = maxE1;
    telemetry_.env2Peak = maxE2;
    telemetry_.effectiveCutoffHz = lastCutHz;
    if (capturedLfo)
        telemetry_.lfoValues = lfoSnap;
    elapsedSec_ += static_cast<double>(count) * static_cast<double>(invSr_);
}

void VanguardEngine::renderBlock(float *outL, float *outR, int numSamples) noexcept
{
    std::array<VanguardArpeggiator::NoteEvent, 256> arpEvents{};
    const int numArpEv = arp_.processBlock(
        patch_.arp, std::max(0, numSamples), hostBpm_, hostPlaying_, hostPpq_,
        arpEvents.data(), static_cast<int>(arpEvents.size()));

    if (numSamples <= 0 || outL == nullptr || outR == nullptr) {
        // Zero-sample block invariant (SUITE-007): still apply any sample-0 Arp transitions!
        for (int e = 0; e < numArpEv; ++e) {
            const auto &ev = arpEvents[static_cast<size_t>(e)];
            if (ev.isNoteOn)
                internalVoiceNoteOn(ev.midiNote, ev.velocity, true);
            else
                internalVoiceNoteOff(ev.midiNote, true);
            if (midiOutCb_ != nullptr)
                midiOutCb_(midiOutCtx_, 0, ev.midiNote, ev.velocity, ev.isNoteOn);
        }
        int activeCount = 0;
        for (const auto &v : voices_) {
            if (v.active)
                ++activeCount;
        }
        telemetry_.activeVoices = activeCount;
        return;
    }

    std::fill_n(outL, numSamples, 0.0f);
    std::fill_n(outR, numSamples, 0.0f);

    int cursor = 0;
    for (int e = 0; e < numArpEv; ++e) {
        const auto &ev = arpEvents[static_cast<size_t>(e)];
        const int target = std::clamp(ev.sampleOffset, cursor, numSamples);
        if (target > cursor) {
            renderVoiceSubSpan(outL, outR, cursor, target - cursor);
            cursor = target;
        }
        if (ev.isNoteOn)
            internalVoiceNoteOn(ev.midiNote, ev.velocity, true);
        else
            internalVoiceNoteOff(ev.midiNote, true);
        if (midiOutCb_ != nullptr)
            midiOutCb_(midiOutCtx_, target, ev.midiNote, ev.velocity, ev.isNoteOn);
    }
    if (cursor < numSamples)
        renderVoiceSubSpan(outL, outR, cursor, numSamples - cursor);

    // 16/32-Step Stereo Audio Trancegate (chops post-filter/VCA stereo voice bus before Delay & Reverb!)
    gate_.processBlock(patch_.gate, outL, outR, numSamples, hostBpm_, hostPlaying_, hostPpq_);

    // Amp Drive / Pan / Spread / Volume -> 4-Mode Tempo Stereo Delay -> Classic/Lush Hall Reverb
    fx_.processAmp(patch_.amp, outL, outR, numSamples);
    fx_.processDelay(patch_.delay, outL, outR, numSamples, hostBpm_);
    fx_.processReverb(patch_.reverb, outL, outR, numSamples);

    // Update Telemetry & OLED Scope Ring
    float pkL = 0.0f;
    float pkR = 0.0f;
    for (int i = 0; i < numSamples; ++i) {
        if (!std::isfinite(outL[i])) outL[i] = 0.0f;
        if (!std::isfinite(outR[i])) outR[i] = 0.0f;
        pkL = std::max(pkL, std::abs(outL[i]));
        pkR = std::max(pkR, std::abs(outR[i]));
        telemetry_.scope[static_cast<size_t>(scopeWritePos_)] = 0.5f * (outL[i] + outR[i]);
        scopeWritePos_ = (scopeWritePos_ + 1) & (kScopeSize - 1);
    }

    int activeCount = 0;
    for (const auto &v : voices_) {
        if (v.active)
            ++activeCount;
    }
    telemetry_.activeVoices = activeCount;
    telemetry_.gateStep = gate_.currentStep();
    telemetry_.gateEnvL = gate_.lastEnvL();
    telemetry_.gateEnvR = gate_.lastEnvR();
    telemetry_.arpStep = arp_.currentStepIndex();
    telemetry_.arpActiveNote = patch_.arp.on ? arp_.activeArpNote() : -1;
    telemetry_.peakL = pkL;
    telemetry_.peakR = pkR;

    if (!hostPlaying_)
        hostPpq_ += (static_cast<double>(numSamples) / sr_) * (hostBpm_ / 60.0);
}

} // namespace vanguard
