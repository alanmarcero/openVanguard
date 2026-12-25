/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardPatch.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vanguard
{

// 5-Mode Arpeggiator (zero-allocation fixed-capacity note pool).
class VanguardArpeggiator final
{
public:
    static constexpr int kMaxHeld = 32;

    struct NoteEvent
    {
        int sampleOffset = 0;
        int midiNote = 60;
        float velocity = 0.8f;
        bool isNoteOn = true;
    };

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    void noteOn(int midiNote, float velocity, bool holdEnabled) noexcept;
    void noteOff(int midiNote, bool holdEnabled, bool sustainDown) noexcept;
    void releaseSustained(bool holdEnabled) noexcept;
    void setHold(bool holdEnabled) noexcept;
    void allNotesOff() noexcept;

    // Populates outEvents (fixed array up to maxEvents) for the current block when arp.on == true.
    int processBlock(const ArpParams &arp,
                     int numSamples,
                     double bpm,
                     bool hostPlaying,
                     double hostPpq,
                     NoteEvent *outEvents,
                     int maxEvents) noexcept;

    bool hasActiveNotes() const noexcept { return heldCount_ > 0; }
    int currentStepIndex() const noexcept { return stepIndex_; }
    int activeArpNote() const noexcept { return activeNote_; }

private:
    struct HeldEntry
    {
        int note = 60;
        float velocity = 0.8f;
        bool physicallyDown = false;
        uint32_t order = 0u;
    };

    int pickNextNote(const ArpParams &arp, float &outVel) noexcept;

    double sr_ = 48000.0;
    std::array<HeldEntry, kMaxHeld> held_{};
    int heldCount_ = 0;
    uint32_t orderSeq_ = 0u;
    uint32_t rng_ = 0x9E3779B9u;

    double stepPhase_ = 1.0; // triggers immediately on first held note
    int64_t lastPpqStep_ = INT64_MIN;
    int stepIndex_ = 0;
    int upDownDir_ = 1;
    int activeNote_ = -1;
    bool gateOpen_ = false;
    bool prevArpOn_ = false;
};

// 16/32-Step Stereo Audio Trancegate with de-clicked exponential contour & host PPQ lock.
class VanguardTrancegate final
{
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void triggerNote(float velocity01) noexcept;

    void processBlock(const TrancegateParams &params,
                      float *ioL,
                      float *ioR,
                      int numSamples,
                      double bpm,
                      bool hostPlaying,
                      double hostPpq) noexcept;

    int currentStep() const noexcept { return currentStep_; }
    float lastEnvL() const noexcept { return envL_; }
    float lastEnvR() const noexcept { return envR_; }

    static bool isStepEnabled(uint16_t mask16, uint16_t ext16, int stepIndex) noexcept;

private:
    double sr_ = 48000.0;
    double freeBeats_ = 0.0;
    float envL_ = 1.0f;
    float envR_ = 1.0f;
    float lastVelocity_ = 1.0f;
    int currentStep_ = 0;
    bool snapNextStep_ = true;
};

// Amp Drive + Stereo Spread + Pan + Volume -> 4-Mode Tempo Stereo Delay -> Classic / Lush Hall Reverb.
class VanguardFxChain final
{
public:
    void prepare(double sampleRate);
    void reset() noexcept;

    void processAmp(const AmpParams &amp, float *ioL, float *ioR, int numSamples) noexcept;
    void processDelay(const DelayParams &dly, float *ioL, float *ioR, int numSamples, double bpm) noexcept;
    void processReverb(const ReverbParams &rev, float *ioL, float *ioR, int numSamples) noexcept;

private:
    double sr_ = 48000.0;

    // Delay pre-allocated stereo buffers
    std::vector<float> dlyBufL_;
    std::vector<float> dlyBufR_;
    int dlyWritePos_ = 0;
    float dlyLpL_ = 0.0f, dlyLpR_ = 0.0f;
    float dlyHpL_ = 0.0f, dlyHpR_ = 0.0f;

    // Reverb pre-allocated pre-delay + 8 stereo combs + 4 stereo allpasses
    std::vector<float> preDelayBuf_;
    int preDelayPos_ = 0;
    std::array<std::vector<float>, 8> combL_{};
    std::array<std::vector<float>, 8> combR_{};
    std::array<int, 8> combPosL_{};
    std::array<int, 8> combPosR_{};
    std::array<float, 8> combLpL_{};
    std::array<float, 8> combLpR_{};
    std::array<std::vector<float>, 4> apL_{};
    std::array<std::vector<float>, 4> apR_{};
    std::array<int, 4> apPosL_{};
    std::array<int, 4> apPosR_{};
    double revModPhase_ = 0.0;
};

} // namespace vanguard
