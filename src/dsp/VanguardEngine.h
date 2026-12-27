/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardEffects.h"
#include "dsp/VanguardFilter.h"
#include "dsp/VanguardOscillator.h"
#include "dsp/VanguardPatch.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace vanguard
{

class VanguardEngine final
{
public:
    static constexpr int kMaxVoices = 32;
    static constexpr int kScopeSize = 256;

    struct UnisonParams
    {
        bool enabled = false;
        int model = 1;           // 0 = Classic, 1 = Analog 60% (default), 2 = Analog Full
        int voices = 4;          // 2..12 (clamped to kMaxVoices)
        float detuneCents = 14.0f; // 0..50 cents
        float spread = 0.75f;    // 0..1
        float body = 1.0f;       // 0..1 ZDF ~210 Hz fundamental center anchor
        float vintage = 1.0f;    // 0..1 Hermite drift wander & per-card trim
    };

    struct Telemetry
    {
        int activeVoices = 0;
        int gateStep = 0;
        int arpStep = 0;
        int arpActiveNote = -1;
        float gateEnvL = 1.0f;
        float gateEnvR = 1.0f;
        float env1Peak = 0.0f;
        float env2Peak = 0.0f;
        std::array<float, 3> lfoValues{};
        float effectiveCutoffHz = 2400.0f;
        float peakL = 0.0f;
        float peakR = 0.0f;
        std::array<float, kScopeSize> scope{};
    };

    using MidiNoteCallback = void (*)(void *ctx, int sampleOffset, int midiNote, float velocity01, bool isNoteOn) noexcept;

    VanguardEngine();

    void prepare(double sampleRate, int maxBlockSize = 512);
    void reset() noexcept;

    void setPatch(const VanguardPatch &patch) noexcept;
    const VanguardPatch &patch() const noexcept { return patch_; }
    VanguardPatch &patchMut() noexcept { return patch_; }

    void setUnisonParams(const UnisonParams &u) noexcept { unison_ = u; }
    const UnisonParams &unisonParams() const noexcept { return unison_; }
    void setVoicePriorityParams(int stealPriority, int monoNotePriority, float baseVintageDrift) noexcept
    {
        voiceStealPriority_ = (stealPriority < 0) ? 0 : ((stealPriority > 3) ? 3 : stealPriority);
        monoNotePriority_ = (monoNotePriority < 0) ? 0 : ((monoNotePriority > 2) ? 2 : monoNotePriority);
        baseVintageDrift_ = (baseVintageDrift < 0.0f) ? 0.0f : ((baseVintageDrift > 1.0f) ? 1.0f : baseVintageDrift);
    }

    void setHostTransport(double bpm, bool isPlaying, double ppqPosition) noexcept;
    void setTuningTable(const std::array<float, 128> &midiNoteTable) noexcept;
    void resetTuning12Tet(float a4Hz = 440.0f) noexcept;
    void setMidiOutCallback(MidiNoteCallback cb, void *ctx) noexcept;

    // Zero-allocation MIDI event handlers (safe in 0-sample blocks — SUITE-007)
    void noteOn(int midiNote, float velocity01, int channel = 0) noexcept;
    void noteOff(int midiNote, int channel = 0) noexcept;
    void setPitchBend(float bipolarMinus1To1) noexcept;
    void setModWheel(float norm01) noexcept;
    void setAftertouch(float norm01) noexcept;
    void setSustainPedal(bool down) noexcept;
    void allNotesOff() noexcept; // CC 123: release notes & latched arp
    void allSoundOff() noexcept; // CC 120: immediate silence + clear delay/reverb
    void handleMidiCc(int cc, int value, int channel = 0) noexcept;

    // Renders stereo block [0..numSamples] with zero heap allocations.
    void renderBlock(float *outL, float *outR, int numSamples) noexcept;

    const Telemetry &telemetry() const noexcept { return telemetry_; }
    int activeVoiceCount() const noexcept { return telemetry_.activeVoices; }

    // Exposed pure helpers for deterministic unit testing of Analog Unison invariants.
    static float unisonPanForSlot(int slot, int count) noexcept;
    static float unisonHermiteWander(uint32_t card, double seconds) noexcept;
    static float unisonCardTrim(uint32_t card, uint32_t lane) noexcept;

private:
    struct AdsrState
    {
        enum class Stage : uint8_t { Idle = 0, Attack, Decay, Sustain, Release };
        Stage stage = Stage::Idle;
        double level = 0.0;

        void reset() noexcept
        {
            stage = Stage::Idle;
            level = 0.0;
        }

        void trigger(bool legatoKeep) noexcept
        {
            if (legatoKeep && stage != Stage::Idle && stage != Stage::Release)
                return;
            stage = Stage::Attack;
        }

        void release() noexcept
        {
            if (stage != Stage::Idle)
                stage = Stage::Release;
        }

        float step(float atkCoeff, float decCoeff, float sustainLvl, float relCoeff) noexcept
        {
            switch (stage) {
                case Stage::Idle:
                    level = 0.0;
                    break;
                case Stage::Attack:
                    // Aim slightly above 1.0 (1.12) for punchy analog exponential RC charging curve
                    level += static_cast<double>(atkCoeff) * (1.12 - level);
                    if (level >= 1.0) {
                        level = 1.0;
                        stage = Stage::Decay;
                    }
                    break;
                case Stage::Decay: {
                    const double target = static_cast<double>(std::clamp(sustainLvl, 0.0f, 1.0f));
                    level += static_cast<double>(decCoeff) * (target - level);
                    if (std::abs(level - target) < 1e-4) {
                        level = target;
                        stage = Stage::Sustain;
                    }
                    break;
                }
                case Stage::Sustain:
                    level += 0.02 * (static_cast<double>(std::clamp(sustainLvl, 0.0f, 1.0f)) - level);
                    break;
                case Stage::Release:
                    level += static_cast<double>(relCoeff) * (0.0 - level);
                    if (level < 1e-5) {
                        level = 0.0;
                        stage = Stage::Idle;
                    }
                    break;
            }
            return static_cast<float>(level);
        }
    };

    struct LfoState
    {
        float phase = 0.0f;
        float shValue = 0.0f;
        uint32_t rng = 0x2468ACE1u;
        float lastOut = 0.0f;

        void reset(uint32_t seed) noexcept
        {
            phase = 0.0f;
            shValue = 0.0f;
            rng = (seed != 0u) ? seed : 0x2468ACE1u;
            lastOut = 0.0f;
        }
    };

    struct BodyCrossover210
    {
        float lp1 = 0.0f;
        float bp1 = 0.0f;
        void reset() noexcept { lp1 = bp1 = 0.0f; }
    };

    struct Voice
    {
        bool active = false;
        bool gate = false;
        bool sustained = false;
        bool fromArp = false;
        int midiNote = 60;
        int unisonSlot = 0;
        int unisonCount = 1;
        uint32_t cardId = 0u;
        uint64_t age = 0u;

        float currentPitchNote = 60.0f;
        float targetPitchNote = 60.0f;
        float velocity = 0.85f;

        std::array<VanguardOscillator, 3> oscs{};
        VanguardFilter filter{};
        AdsrState env1{};
        AdsrState env2{};
        std::array<LfoState, 3> lfos{};
        BodyCrossover210 bodyL{};
        BodyCrossover210 bodyR{};
    };

    struct MonoKey
    {
        int note = 60;
        float velocity = 0.85f;
    };

    void internalVoiceNoteOn(int midiNote, float velocity01, bool fromArp) noexcept;
    void internalVoiceNoteOff(int midiNote, bool fromArp) noexcept;
    int allocateVoiceSlot() noexcept;
    float evalLfo(LfoState &st, const LfoParams &lp, float dtSample) noexcept;
    float noteToHz(float fractionalMidiNote) const noexcept;
    void renderVoiceSubSpan(float *outL, float *outR, int startSample, int count) noexcept;

    double sr_ = 48000.0;
    float invSr_ = 1.0f / 48000.0f;
    float a4Hz_ = 440.0f;
    double hostBpm_ = 138.0;
    bool hostPlaying_ = false;
    double hostPpq_ = 0.0;
    double elapsedSec_ = 0.0;

    // ZDF 210 Hz Body crossover coefficients
    float bodyG_ = 0.013f;
    float bodyR_ = 1.41421356f;
    float bodyH_ = 0.98f;
    float unisonSumDrive_ = 0.0f;

    VanguardPatch patch_;
    UnisonParams unison_{};
    int voiceStealPriority_ = 0; // 0=Oldest, 1=Quietest, 2=Lowest, 3=Highest
    int monoNotePriority_ = 0;   // 0=Last, 1=Low, 2=High
    float baseVintageDrift_ = 0.0f;
    std::array<float, 128> tuningNotes_{};

    std::vector<Voice> voices_;
    uint64_t voiceAgeSeq_ = 0u;

    std::array<MonoKey, 32> monoStack_{};
    int monoStackCount_ = 0;
    float lastMonoPitch_ = 60.0f;
    bool hasLastMonoPitch_ = false;

    bool sustainDown_ = false;
    float pitchBend_ = 0.0f;
    float modWheel_ = 0.0f;
    float aftertouch_ = 0.0f;
    float vibPhase_ = 0.0f;

    VanguardArpeggiator arp_{};
    VanguardTrancegate gate_{};
    VanguardFxChain fx_{};

    MidiNoteCallback midiOutCb_ = nullptr;
    void *midiOutCtx_ = nullptr;

    int scopeWritePos_ = 0;
    Telemetry telemetry_{};
};

} // namespace vanguard
