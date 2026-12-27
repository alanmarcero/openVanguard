/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vanguard
{

constexpr int kNumClassicWaves = 32; // 0..31 ('VGRD' P[0..2] = k / 31.0f)
constexpr int kNumTotalWaves = 42;   // 0..41 (classic 32 + 10 modern v2 waves)
constexpr int kNumFilterTypes = 27;  // 0..26 ('VGRD' P[42] = k / 26.0f)
constexpr int kNumVgrdParams = 96;   // Standard 'VGRD' float32 count
constexpr int kBankPatchCount = 128;

// Tempo-sync divisions shared by Arp, LFOs, and Delay.
enum class SyncDiv : int
{
    Free = 0,
    Bars1_1 = 1,   // 4.0 beats
    Half = 2,      // 2.0 beats
    QuarterD = 3,  // 1.5 beats
    Quarter = 4,   // 1.0 beat
    QuarterT = 5,  // 2/3 beat
    EighthD = 6,   // 0.75 beat
    Eighth = 7,    // 0.5 beat
    EighthT = 8,   // 1/3 beat
    SixteenthD = 9,// 0.375 beat
    Sixteenth = 10,// 0.25 beat
    SixteenthT = 11,// 1/6 beat
    ThirtySec = 12,// 0.125 beat
    ThirtySecT = 13,// 1/12 beat
    Count = 14
};

const char *waveformName(int index) noexcept;
const char *filterTypeName(int index) noexcept;
const char *arpModeName(int index) noexcept;
const char *lfoWaveName(int index) noexcept;
const char *delayModeName(int index) noexcept;
const char *syncDivName(int index) noexcept;
double syncDivBeats(int index) noexcept;

float cutoffParamToHz(float norm01) noexcept;
float cutoffHzToParam(float hz) noexcept;

uint16_t unpackGateMask16(float norm01) noexcept;
float packGateMask16(uint16_t mask) noexcept;

struct OscParams
{
    int wave = 3;         // 0..41 (3 = Sawtooth)
    int semitone = 0;     // -36..+36
    float fineCents = 0.0f; // -50..+50
    float pw = 0.50f;     // 0..1
    float level = 0.85f;  // 0..1
    bool mute = false;
};

struct Env1Params
{
    float attack = 0.005f; // 0..1 normalized curve
    float decay = 0.45f;
    float sustain = 0.75f;
    float release = 0.28f;
    float velSens = 0.80f;   // 0..1
    float toCutoff = 0.0f;   // -1..+1
    float toPitch = 0.0f;    // -1..+1
    float toPwm = 0.0f;      // -1..+1
};

struct Env2Params
{
    float attack = 0.003f;
    float decay = 0.38f;
    float sustain = 0.18f;
    float release = 0.32f;
    float toPitch = 0.0f;    // -1..+1
    float toPwm = 0.0f;      // -1..+1
    float toCutoff = 0.45f;  // -1..+1
    float toReso = 0.0f;     // -1..+1
};

struct LfoParams
{
    int wave = 0;            // 0=Sine, 1=Triangle, 2=Saw, 3=Square, 4=S&H
    float rate = 0.25f;      // 0..1 -> 0.05..60 Hz when syncDiv == 0
    int syncDiv = 0;         // 0=Free Hz, 1..13=SyncDiv
    float toPitch = 0.0f;    // -1..+1 (routes primarily to corresponding Osc i+1)
    float toPwm = 0.0f;      // -1..+1
    float toCutoff = 0.0f;   // -1..+1
    bool retrig = false;
};

struct FilterParams
{
    int type = 20;           // 0..26 (20 = Ladder LP 24 dB, 3 = LP 24 dB Classic)
    float cutoffHz = 2400.0f;// 20..20000 Hz
    float resonance = 0.35f; // 0..1
    float keytrack = 0.25f;  // 0..1
    float drive = 0.15f;     // 0..1
};

struct ArpParams
{
    bool on = false;
    bool hold = false;
    int mode = 0;            // 0=Up, 1=Down, 2=Up/Down, 3=Random, 4=Ordered
    int octaves = 2;         // 1..5
    int syncDiv = 10;        // 1..13 (default 10 = 1/16)
    float gate = 0.65f;      // 0.25..1.0
};

struct TrancegateParams
{
    bool on = false;
    int speedDiv = 1;        // 0=1/8, 1=1/16, 2=1/16T, 3=1/32
    bool stereo = true;      // false=Mono (uses maskL for both L/R), true=Stereo L/R
    int numSteps = 16;       // 16 or 32
    uint16_t maskL16 = 0xD5D5u; // Steps 1..16 Left (LSB = step 0 or MSB-mapped consistently)
    uint16_t maskR16 = 0x5D5Du; // Steps 1..16 Right
    uint16_t extL16 = 0xD5D5u;  // Optional steps 17..32 Left
    uint16_t extR16 = 0x5D5Du;  // Optional steps 17..32 Right
    float contour = 0.45f;   // 0..1 de-clicked attack/decay smoothing
    float mix = 0.85f;       // 0..1 dry/gated depth
    float wetLevel = 1.0f;   // 0..1
    float velSens = 0.35f;   // 0..1
};

struct AmpParams
{
    float drive = 0.18f;     // 0..1 warm asymmetric saturation
    float volume = 0.82f;    // 0..1
    float pan = 0.50f;       // 0..1 (0.5 = center)
    float spread = 0.45f;    // 0..1 stereo spread
    float velSens = 0.75f;   // 0..1
};

struct DelayParams
{
    bool on = true;
    int mode = 2;            // 0=Mono, 1=Stereo, 2=Ping-Pong, 3=Widen
    int leftSync = 6;        // SyncDiv 1..13 (6 = 1/8D)
    int rightSync = 7;       // SyncDiv 1..13 (7 = 1/8)
    float feedback = 0.42f;  // 0..0.92
    float widen = 0.55f;     // 0..1
    float damp = 0.38f;      // 0..1
    float mix = 0.28f;       // 0..1
};

struct ReverbParams
{
    bool on = true;
    bool lushHall = true;    // false=Classic 2004, true=Lush Modulated Hall
    float preDelay = 0.18f;  // 0..1 (0..120 ms)
    float roomSize = 0.68f;  // 0..1
    float damp = 0.40f;      // 0..1
    float width = 1.0f;      // 0..1
    float mix = 0.24f;       // 0..1
};

struct VanguardPatch
{
    std::string name = "Init Trance Saw";
    std::array<OscParams, 3> osc{};
    float fatness = 0.45f;   // 0..1 detune/stereo stack depth
    int vcsVoices = 3;       // 1..10 sub-oscillators per active oscillator
    bool freePhase = true;   // true = free-running analog phase, false = hard key-sync
    int characterMode = 1;   // 0 = Vintage 2004, 1 = Modern HQ

    int voiceMode = 0;       // 0 = Poly, 1 = Mono, 2 = Legato
    float glideTime = 0.0f;  // 0..1
    int glideOffset = 0;     // 0..12 semitone glide offset
    int maxPolyphony = 24;   // 1..32
    int bendRange = 2;       // 2..24 semitones

    FilterParams filter{};
    Env1Params env1{};
    Env2Params env2{};
    std::array<LfoParams, 3> lfo{};
    ArpParams arp{};
    TrancegateParams gate{};
    AmpParams amp{};
    DelayParams delay{};
    ReverbParams reverb{};

    // Preserved raw 96-float 'VGRD' vector for lossless round-trip of reserved/global slots.
    std::array<float, kNumVgrdParams> rawVgrd{};
    bool hasRawVgrd = false;

    static VanguardPatch makeInit();
    static VanguardPatch fromVgrdFloats(const std::string &patchName, const float params[kNumVgrdParams]);
    void toVgrdFloats(float outParams[kNumVgrdParams]) const noexcept;
};

// Generates the 128-patch "Alan M Vanguard Bank A" startup bank (leads, gated pads, arps, plucks, acid, basses, FX).
std::vector<VanguardPatch> generateAlanMBankA();

} // namespace vanguard
