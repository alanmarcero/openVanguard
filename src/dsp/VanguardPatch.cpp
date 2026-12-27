/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardPatch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vanguard
{

namespace
{

constexpr const char *kWaveNames[kNumTotalWaves] = {
    "Off (---)",          // 0
    "Square",             // 1
    "Square 67%",         // 2
    "Sawtooth",           // 3
    "Peak (1% PW)",       // 4
    "Peak PWM",           // 5
    "Combed Sqr 1",       // 6
    "Combed Sqr 2",       // 7
    "Combed Sqr 3",       // 8
    "Saw + Sine",         // 9
    "Sine",               // 10
    "Pulse PWM",          // 11
    "Pulse Double",       // 12
    "Pulse Triple",       // 13
    "Bi-Pulse",           // 14
    "FM Pulse",           // 15
    "PWM Saw",            // 16
    "Bi-Saw Tight",       // 17
    "Bi-Saw Wide",        // 18
    "Synced Saw",         // 19
    "Bright Saw 1",       // 20
    "Bright Saw 2",       // 21
    "Bright Trance Saw",  // 22
    "Tri / Saw Morph",    // 23
    "Sin / Peak Morph",   // 24
    "Morph Sine",         // 25
    "FM Sine",            // 26
    "AM Sine",            // 27
    "Bell Ring (R2)",     // 28
    "Digital Harmonics",  // 29
    "Synced Noise",       // 30
    "Chip LFSR Noise",    // 31
    "Hi-Pass Noise",      // 32
    "White Noise",        // 33
    "Async PWM",          // 34
    "FM Simple 1",        // 35
    "FM Simple 2",        // 36
    "FM Simple 3",        // 37
    "Mirror Fold",        // 38
    "Nasty Scream",       // 39
    "Sinebend",           // 40
    "Vowel Yay"           // 41
};

constexpr const char *kFilterNames[kNumFilterTypes] = {
    "Gentle LP 6 dB",     // 0
    "Low 6 dB",           // 1
    "Low 12 dB",          // 2
    "Low 24 dB Classic",  // 3
    "High 6 dB",          // 4
    "High 24 dB",         // 5
    "Dual BP (- X -)",    // 6
    "Band 24 dB",         // 7
    "Formant Vowel",      // 8
    "Notch 12 dB",        // 9
    "Notch + Low",        // 10
    "Steep Dual BP (- M -)", // 11
    "Band + Soft Shaper", // 12
    "Band + Hard Shaper", // 13
    "Low 18 dB",          // 14
    "High 12 dB",         // 15
    "Band 12 dB",         // 16
    "Comb +",             // 17
    "Comb -",             // 18
    "Phaser 4-Stage",     // 19
    "Ladder LP 24 dB",    // 20
    "Dual Serial LP+BP",  // 21
    "Shaper Drive LP",    // 22
    "Ladder HP 24 dB",    // 23
    "Acid 18 dB LP",      // 24
    "Dual Peak Reso",     // 25
    "Screamer Drive LP"   // 26
};

constexpr const char *kArpModes[5] = {
    "Up", "Down", "Up / Down", "Random", "Ordered"
};

constexpr const char *kLfoWaves[5] = {
    "Sine", "Triangle", "Saw", "Square", "S&H"
};

constexpr const char *kDelayModes[4] = {
    "Mono", "Stereo", "Ping-Pong", "Widen"
};

constexpr const char *kSyncNames[14] = {
    "Free Hz", "1/1", "1/2", "1/4D", "1/4", "1/4T",
    "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/32T"
};

constexpr double kSyncBeats[14] = {
    1.0, 4.0, 2.0, 1.5, 1.0, 2.0 / 3.0,
    0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0
};

inline float clamp01(float v) noexcept
{
    if (!std::isfinite(v))
        return 0.0f;
    return std::clamp(v, 0.0f, 1.0f);
}

inline float normToBipolar(float norm01) noexcept
{
    return std::clamp((clamp01(norm01) - 0.5f) * 2.0f, -1.0f, 1.0f);
}

inline float bipolarToNorm(float bip) noexcept
{
    if (!std::isfinite(bip))
        return 0.5f;
    return std::clamp(0.5f + bip * 0.5f, 0.0f, 1.0f);
}

int vgrdArpSyncToDiv(float v) noexcept
{
    const int idx = std::clamp(static_cast<int>(std::lround(clamp01(v) * 20.0f)), 0, 20);
    switch (idx) {
        case 0: return static_cast<int>(SyncDiv::Eighth);
        case 1: return static_cast<int>(SyncDiv::Sixteenth);
        case 2: return static_cast<int>(SyncDiv::Sixteenth);
        case 3: return static_cast<int>(SyncDiv::SixteenthT);
        case 4: return static_cast<int>(SyncDiv::ThirtySec);
        case 5: return static_cast<int>(SyncDiv::EighthT);
        case 6: return static_cast<int>(SyncDiv::Quarter);
        case 9: return static_cast<int>(SyncDiv::Sixteenth); // 0.45 = 1/16 sync
        default: return static_cast<int>(SyncDiv::Sixteenth);
    }
}

float divToVgrdArpSync(int div) noexcept
{
    switch (static_cast<SyncDiv>(std::clamp(div, 1, 13))) {
        case SyncDiv::Quarter: return 0.30f;
        case SyncDiv::EighthD: return 0.25f;
        case SyncDiv::Eighth: return 0.05f;
        case SyncDiv::EighthT: return 0.20f;
        case SyncDiv::SixteenthD: return 0.45f;
        case SyncDiv::Sixteenth: return 0.10f;
        case SyncDiv::SixteenthT: return 0.15f;
        case SyncDiv::ThirtySec: return 0.20f;
        default: return 0.10f;
    }
}

int vgrdDelaySyncToDiv(float v) noexcept
{
    const float c = clamp01(v);
    if (c < 0.03f) return static_cast<int>(SyncDiv::Sixteenth);
    if (c < 0.052f) return static_cast<int>(SyncDiv::Eighth);
    if (c < 0.072f) return static_cast<int>(SyncDiv::EighthD);   // ~1/17 = 0.0588 -> dotted 8th
    if (c < 0.105f) return static_cast<int>(SyncDiv::Eighth);    // ~1/12 = 0.0833 -> 1/8
    if (c < 0.171f) return static_cast<int>(SyncDiv::Quarter);   // 3/23 (0.130) & 2/12 (0.1667) -> 1/4
    if (c < 0.185f) return static_cast<int>(SyncDiv::EighthD);   // 3/17 (0.1765) -> dotted 1/8 L
    if (c < 0.25f) return static_cast<int>(SyncDiv::QuarterD);
    if (c < 0.60f) return static_cast<int>(SyncDiv::Half);
    return static_cast<int>(SyncDiv::Bars1_1);
}

float divToVgrdDelaySync(int div) noexcept
{
    switch (static_cast<SyncDiv>(std::clamp(div, 1, 13))) {
        case SyncDiv::ThirtySec:
        case SyncDiv::Sixteenth: return 0.0f;
        case SyncDiv::SixteenthD: return 0.043478f;
        case SyncDiv::EighthD: return 1.0f / 17.0f;
        case SyncDiv::Eighth:
        case SyncDiv::EighthT: return 1.0f / 12.0f;
        case SyncDiv::Quarter:
        case SyncDiv::QuarterT: return 3.0f / 23.0f;
        case SyncDiv::QuarterD: return 4.0f / 23.0f;
        case SyncDiv::Half: return 10.0f / 23.0f;
        case SyncDiv::Bars1_1: return 21.0f / 23.0f;
        default: return 1.0f / 12.0f;
    }
}

void populateDefaultRawVgrd(std::array<float, kNumVgrdParams> &r) noexcept
{
    r.fill(0.0f);
    r[0] = 3.0f / 31.0f;
    r[1] = 22.0f / 31.0f;
    r[2] = 0.0f;
    r[4] = 0.5f;
    r[5] = 0.5f;
    r[6] = 0.5f;
    r[14] = 1.0f;
    r[15] = 0.5f;
    r[16] = 0.5f;
    r[17] = 0.5f;
    r[22] = 0.5f;
    r[23] = 0.5f;
    r[24] = 0.5f;
    r[25] = 0.5f;
    r[27] = 0.5f; r[28] = 0.5f; r[29] = 0.5f;
    r[32] = 0.5f; r[33] = 0.5f; r[34] = 0.5f;
    r[37] = 0.5f; r[38] = 0.5f; r[39] = 0.5f;
    r[59] = 0.82f;
    r[60] = 0.5f;
    r[62] = 0.80f;
    r[63] = 0.05f;
    r[67] = 1.0f;
    r[73] = 1.0f;
    r[74] = 2.0f / 3.0f;
    r[75] = 1.0f;
    r[80] = 1.0f;
    r[82] = 0.85f;
    r[83] = 0.70f;
    r[84] = 0.0f;
    r[85] = 0.705f;
    r[86] = 1.0f;
    r[87] = 1.0f;
    r[88] = 1.0f;
    r[91] = 23.0f / 49.0f;
    r[93] = 50.0f / 51.0f;
    r[94] = 1.0f;
}

} // namespace

const char *waveformName(int index) noexcept
{
    if (index < 0 || index >= kNumTotalWaves)
        return kWaveNames[0];
    return kWaveNames[index];
}

const char *filterTypeName(int index) noexcept
{
    if (index < 0 || index >= kNumFilterTypes)
        return kFilterNames[0];
    return kFilterNames[index];
}

const char *arpModeName(int index) noexcept
{
    return kArpModes[std::clamp(index, 0, 4)];
}

const char *lfoWaveName(int index) noexcept
{
    return kLfoWaves[std::clamp(index, 0, 4)];
}

const char *delayModeName(int index) noexcept
{
    return kDelayModes[std::clamp(index, 0, 3)];
}

const char *syncDivName(int index) noexcept
{
    return kSyncNames[std::clamp(index, 0, 13)];
}

double syncDivBeats(int index) noexcept
{
    return kSyncBeats[std::clamp(index, 0, 13)];
}

float cutoffParamToHz(float norm01) noexcept
{
    const float c = clamp01(norm01);
    return 32.0f + 19968.0f * (c * c);
}

float cutoffHzToParam(float hz) noexcept
{
    if (!std::isfinite(hz))
        return 0.3f;
    const float clamped = std::clamp(hz, 32.0f, 20000.0f);
    return std::sqrt((clamped - 32.0f) / 19968.0f);
}

uint16_t unpackGateMask16(float norm01) noexcept
{
    const long v = std::lround(static_cast<double>(clamp01(norm01)) * 65535.0);
    return static_cast<uint16_t>(std::clamp(v, 0L, 65535L));
}

float packGateMask16(uint16_t mask) noexcept
{
    return static_cast<float>(static_cast<double>(mask) / 65535.0);
}

VanguardPatch VanguardPatch::makeInit()
{
    VanguardPatch p;
    p.name = "Init Trance Saw";
    p.osc[0] = {22, 0, 0.0f, 0.50f, 0.90f, false}; // Bright Trance Saw
    p.osc[1] = {3, 0, 7.0f, 0.50f, 0.72f, false};  // Detuned Sawtooth
    p.osc[2] = {0, -12, 0.0f, 0.50f, 0.55f, false}; // Off by default
    p.fatness = 0.42f;
    p.vcsVoices = 3;
    p.freePhase = true;
    p.characterMode = 1; // Modern HQ
    p.voiceMode = 0;     // Poly
    p.glideTime = 0.0f;
    p.glideOffset = 0;
    p.maxPolyphony = 24;
    p.bendRange = 2;

    p.filter.type = 20;  // Ladder LP 24 dB
    p.filter.cutoffHz = 4200.0f;
    p.filter.resonance = 0.32f;
    p.filter.keytrack = 0.30f;
    p.filter.drive = 0.16f;

    p.env1 = {0.005f, 0.48f, 0.78f, 0.28f, 0.80f, 0.0f, 0.0f, 0.0f};
    p.env2 = {0.003f, 0.36f, 0.15f, 0.28f, 0.0f, 0.0f, 0.42f, 0.0f};

    p.lfo[0] = {0, 0.22f, 0, 0.0f, 0.0f, 0.0f, false};
    p.lfo[1] = {1, 0.30f, 0, 0.0f, 0.0f, 0.0f, false};
    p.lfo[2] = {0, 0.18f, 0, 0.0f, 0.0f, 0.0f, false};

    p.arp = {false, false, 0, 2, static_cast<int>(SyncDiv::Sixteenth), 0.65f};
    p.gate = {false, 1, true, 16, 0xD755u, 0x75D5u, 0xD755u, 0x75D5u, 0.42f, 0.85f, 1.0f, 0.30f};
    p.amp = {0.16f, 0.82f, 0.50f, 0.40f, 0.80f};
    p.delay = {true, 2, static_cast<int>(SyncDiv::EighthD), static_cast<int>(SyncDiv::Eighth), 0.40f, 0.55f, 0.38f, 0.24f};
    p.reverb = {true, true, 0.18f, 0.68f, 0.40f, 1.0f, 0.22f};

    populateDefaultRawVgrd(p.rawVgrd);
    p.toVgrdFloats(p.rawVgrd.data());
    p.hasRawVgrd = true;
    return p;
}

VanguardPatch VanguardPatch::fromVgrdFloats(const std::string &patchName, const float params[kNumVgrdParams])
{
    VanguardPatch p = makeInit();
    p.name = patchName.empty() ? "Imported Patch" : patchName;
    if (params == nullptr)
        return p;

    for (int i = 0; i < kNumVgrdParams; ++i)
        p.rawVgrd[static_cast<size_t>(i)] = clamp01(params[i]);
    p.hasRawVgrd = true;

    const float detune01 = p.rawVgrd[7];
    const float sharedPw = std::clamp(0.50f - 0.42f * p.rawVgrd[8], 0.05f, 0.95f);
    const float oscMix = p.rawVgrd[9];

    for (int o = 0; o < 3; ++o) {
        const size_t idx = static_cast<size_t>(o);
        p.osc[idx].wave = std::clamp(static_cast<int>(std::lround(p.rawVgrd[idx] * 31.0f)), 0, 31);
        const float totalSemis = (p.rawVgrd[static_cast<size_t>(4 + o)] - 0.5f) * 72.0f;
        const int semi = std::clamp(static_cast<int>(std::lround(totalSemis)), -36, 36);
        float fine = (totalSemis - static_cast<float>(semi)) * 100.0f;
        if (std::abs(fine) < 0.5f && detune01 > 0.005f) {
            if (o == 1) fine = detune01 * 20.0f;
            if (o == 2) fine = -detune01 * 16.0f;
        }
        p.osc[idx].semitone = semi;
        p.osc[idx].fineCents = std::clamp(fine, -50.0f, 50.0f);
        p.osc[idx].pw = sharedPw;
        p.osc[idx].mute = (p.rawVgrd[static_cast<size_t>(86 + o)] < 0.25f);
    }
    p.osc[0].level = (p.osc[0].wave > 0) ? 0.88f : 0.0f;
    p.osc[1].level = (p.osc[1].wave > 0) ? std::clamp(0.38f + 0.58f * oscMix, 0.0f, 1.0f) : 0.0f;
    p.osc[2].level = (p.osc[2].wave > 0) ? 0.72f : 0.0f;

    p.fatness = p.rawVgrd[3];
    p.vcsVoices = (p.fatness > 0.02f) ? std::clamp(1 + static_cast<int>(std::lround(p.fatness * 6.0f)), 2, 10) : 1;
    p.voiceMode = (p.rawVgrd[75] < 0.25f) ? 1 : ((p.rawVgrd[75] < 0.75f) ? 2 : 0);
    p.glideTime = (p.voiceMode == 0 && p.rawVgrd[82] <= 0.08f)
        ? 0.0f
        : std::clamp((p.rawVgrd[82] - 0.06f) / 0.94f, 0.0f, 1.0f);
    p.glideOffset = 0;

    // ENV 1
    p.env1.attack = p.rawVgrd[10];
    p.env1.decay = p.rawVgrd[11];
    p.env1.sustain = p.rawVgrd[12];
    p.env1.release = p.rawVgrd[13];
    p.env1.velSens = p.rawVgrd[14];
    p.env1.toCutoff = normToBipolar(p.rawVgrd[15]);
    p.env1.toPitch = normToBipolar(p.rawVgrd[16]);
    p.env1.toPwm = normToBipolar(p.rawVgrd[17]);

    // ENV 2
    p.env2.attack = p.rawVgrd[18];
    p.env2.decay = p.rawVgrd[19];
    p.env2.sustain = p.rawVgrd[20];
    p.env2.release = p.rawVgrd[21];
    p.env2.toPitch = normToBipolar(p.rawVgrd[22]);
    p.env2.toPwm = normToBipolar(p.rawVgrd[23]);
    p.env2.toCutoff = normToBipolar(p.rawVgrd[24]);
    p.env2.toReso = normToBipolar(p.rawVgrd[25]);

    // LFO 1..3
    for (int l = 0; l < 3; ++l) {
        const size_t base = static_cast<size_t>(26 + l * 5);
        p.lfo[static_cast<size_t>(l)].wave = 0;
        p.lfo[static_cast<size_t>(l)].syncDiv = 0;
        p.lfo[static_cast<size_t>(l)].rate = p.rawVgrd[base + 0];
        p.lfo[static_cast<size_t>(l)].toPitch = normToBipolar(p.rawVgrd[base + 1]);
        p.lfo[static_cast<size_t>(l)].toPwm = normToBipolar(p.rawVgrd[base + 2]);
        p.lfo[static_cast<size_t>(l)].toCutoff = normToBipolar(p.rawVgrd[base + 3]);
        p.lfo[static_cast<size_t>(l)].retrig = (p.rawVgrd[base + 4] >= 0.5f);
    }

    // Filter
    p.filter.cutoffHz = cutoffParamToHz(p.rawVgrd[41]);
    p.filter.type = std::clamp(static_cast<int>(std::lround(p.rawVgrd[42] * 26.0f)), 0, 26);
    p.filter.resonance = p.rawVgrd[43];
    p.filter.keytrack = p.rawVgrd[44];
    p.filter.drive = std::clamp(p.rawVgrd[58] * 0.65f, 0.0f, 1.0f);

    // Arpeggiator
    p.arp.on = (p.rawVgrd[45] >= 0.5f);
    p.arp.hold = (p.rawVgrd[46] >= 0.5f) || (p.rawVgrd[51] >= 0.5f);
    p.arp.mode = std::clamp(static_cast<int>(std::lround(p.rawVgrd[47] * 4.0f)), 0, 4);
    p.arp.octaves = std::clamp(static_cast<int>(std::lround(p.rawVgrd[48] * 20.0f)) - 1, 1, 5);
    p.arp.syncDiv = vgrdArpSyncToDiv(p.rawVgrd[49]);
    p.arp.gate = std::clamp(0.25f + 0.75f * p.rawVgrd[50], 0.25f, 1.0f);

    // Delay
    p.delay.leftSync = vgrdDelaySyncToDiv(p.rawVgrd[52]);
    p.delay.rightSync = vgrdDelaySyncToDiv(p.rawVgrd[53]);
    p.delay.feedback = std::clamp(p.rawVgrd[54], 0.0f, 0.92f);
    p.delay.widen = p.rawVgrd[55];
    p.delay.mix = p.rawVgrd[56];
    p.delay.on = (p.rawVgrd[73] >= 0.5f);
    p.delay.mode = std::clamp(static_cast<int>(std::lround(p.rawVgrd[74] * 3.0f)), 0, 3);
    p.delay.damp = 0.36f;

    // Amp
    p.amp.drive = p.rawVgrd[58];
    p.amp.volume = p.rawVgrd[59];
    p.amp.pan = p.rawVgrd[60];
    p.amp.spread = p.rawVgrd[61];
    p.amp.velSens = p.rawVgrd[62];

    // Stereo Trancegate (P[63..72])
    p.gate.speedDiv = (p.rawVgrd[63] >= 0.075f) ? 3 : 1; // 0.05 -> 1/16 (1), 0.10 -> 1/32 (3)
    p.gate.maskL16 = unpackGateMask16(p.rawVgrd[64]);
    p.gate.maskR16 = unpackGateMask16(p.rawVgrd[65]);
    p.gate.extL16 = p.gate.maskL16;
    p.gate.extR16 = p.gate.maskR16;
    p.gate.stereo = (p.rawVgrd[66] >= 0.5f);
    p.gate.contour = p.rawVgrd[68];
    p.gate.mix = p.rawVgrd[69];
    p.gate.wetLevel = (p.rawVgrd[70] > 0.02f) ? p.rawVgrd[70] : 1.0f;
    p.gate.on = (p.rawVgrd[71] >= 0.5f);
    p.gate.velSens = p.rawVgrd[72];

    // Reverb (P[76..81])
    p.reverb.preDelay = p.rawVgrd[76];
    p.reverb.mix = p.rawVgrd[77];
    p.reverb.roomSize = p.rawVgrd[78];
    p.reverb.damp = p.rawVgrd[79];
    p.reverb.width = p.rawVgrd[80];
    p.reverb.on = (p.rawVgrd[81] >= 0.5f);

    const int rawVoices = 1 + static_cast<int>(std::lround(p.rawVgrd[91] * 49.0f));
    p.maxPolyphony = std::clamp(rawVoices, 1, 32);

    return p;
}

void VanguardPatch::toVgrdFloats(float outParams[kNumVgrdParams]) const noexcept
{
    if (outParams == nullptr)
        return;

    std::array<float, kNumVgrdParams> r = rawVgrd;
    if (!hasRawVgrd)
        populateDefaultRawVgrd(r);

    for (int o = 0; o < 3; ++o) {
        r[static_cast<size_t>(o)] = static_cast<float>(std::clamp(osc[static_cast<size_t>(o)].wave, 0, 31)) / 31.0f;
        const float semis = static_cast<float>(osc[static_cast<size_t>(o)].semitone)
                          + osc[static_cast<size_t>(o)].fineCents * 0.01f;
        r[static_cast<size_t>(4 + o)] = clamp01(0.5f + semis / 72.0f);
        r[static_cast<size_t>(86 + o)] = osc[static_cast<size_t>(o)].mute ? 0.0f : 1.0f;
    }

    r[3] = clamp01(fatness);
    if (!hasRawVgrd) {
        r[7] = clamp01(std::abs(osc[1].fineCents) / 20.0f);
        r[9] = clamp01((osc[1].level - 0.38f) / 0.58f);
        r[83] = 0.5f;
        r[84] = 0.5f;
    }
    r[8] = clamp01((0.50f - osc[0].pw) / 0.42f);
    r[82] = (glideTime <= 0.001f) ? (hasRawVgrd ? r[82] : 0.06f) : clamp01(0.06f + glideTime * 0.94f);

    r[10] = clamp01(env1.attack);
    r[11] = clamp01(env1.decay);
    r[12] = clamp01(env1.sustain);
    r[13] = clamp01(env1.release);
    r[14] = clamp01(env1.velSens);
    r[15] = bipolarToNorm(env1.toCutoff);
    r[16] = bipolarToNorm(env1.toPitch);
    r[17] = bipolarToNorm(env1.toPwm);

    r[18] = clamp01(env2.attack);
    r[19] = clamp01(env2.decay);
    r[20] = clamp01(env2.sustain);
    r[21] = clamp01(env2.release);
    r[22] = bipolarToNorm(env2.toPitch);
    r[23] = bipolarToNorm(env2.toPwm);
    r[24] = bipolarToNorm(env2.toCutoff);
    r[25] = bipolarToNorm(env2.toReso);

    for (int l = 0; l < 3; ++l) {
        const size_t base = static_cast<size_t>(26 + l * 5);
        r[base + 0] = clamp01(lfo[static_cast<size_t>(l)].rate);
        r[base + 1] = bipolarToNorm(lfo[static_cast<size_t>(l)].toPitch);
        r[base + 2] = bipolarToNorm(lfo[static_cast<size_t>(l)].toPwm);
        r[base + 3] = bipolarToNorm(lfo[static_cast<size_t>(l)].toCutoff);
        r[base + 4] = lfo[static_cast<size_t>(l)].retrig ? 1.0f : 0.0f;
    }

    r[41] = cutoffHzToParam(filter.cutoffHz);
    r[42] = static_cast<float>(std::clamp(filter.type, 0, 26)) / 26.0f;
    r[43] = clamp01(filter.resonance);
    r[44] = clamp01(filter.keytrack);

    r[45] = arp.on ? 1.0f : 0.0f;
    r[46] = arp.hold ? 1.0f : 0.0f;
    r[47] = static_cast<float>(std::clamp(arp.mode, 0, 4)) / 4.0f;
    r[48] = static_cast<float>(std::clamp(arp.octaves, 1, 5) + 1) / 20.0f;
    r[49] = divToVgrdArpSync(arp.syncDiv);
    r[50] = clamp01((arp.gate - 0.25f) / 0.75f);
    r[51] = arp.hold ? 1.0f : 0.0f;

    r[52] = divToVgrdDelaySync(delay.leftSync);
    r[53] = divToVgrdDelaySync(delay.rightSync);
    r[54] = clamp01(delay.feedback);
    r[55] = clamp01(delay.widen);
    r[56] = clamp01(delay.mix);

    r[58] = clamp01(amp.drive);
    r[59] = clamp01(amp.volume);
    r[60] = clamp01(amp.pan);
    r[61] = clamp01(amp.spread);
    r[62] = clamp01(amp.velSens);

    r[63] = (gate.speedDiv >= 3) ? 0.10f : 0.05f;
    r[64] = packGateMask16(gate.maskL16);
    r[65] = packGateMask16(gate.maskR16);
    r[66] = gate.stereo ? 1.0f : 0.0f;
    r[67] = 1.0f;
    r[68] = clamp01(gate.contour);
    r[69] = clamp01(gate.mix);
    r[70] = clamp01(gate.wetLevel);
    r[71] = gate.on ? 1.0f : 0.0f;
    r[72] = clamp01(gate.velSens);

    r[73] = delay.on ? 1.0f : 0.0f;
    r[74] = static_cast<float>(std::clamp(delay.mode, 0, 3)) / 3.0f;
    r[75] = (voiceMode == 1) ? 0.0f : ((voiceMode == 2) ? 0.5f : 1.0f);

    r[76] = clamp01(reverb.preDelay);
    r[77] = clamp01(reverb.mix);
    r[78] = clamp01(reverb.roomSize);
    r[79] = clamp01(reverb.damp);
    r[80] = clamp01(reverb.width);
    r[81] = reverb.on ? 1.0f : 0.0f;

    r[91] = clamp01(static_cast<float>(std::clamp(maxPolyphony, 1, 32) - 1) / 49.0f);

    std::memcpy(outParams, r.data(), sizeof(float) * kNumVgrdParams);
}

std::vector<VanguardPatch> generateAlanMBankA()
{
    std::vector<VanguardPatch> bank;
    bank.reserve(kBankPatchCount);

    struct Recipe
    {
        const char *name;
        int w1, w2, w3;
        int s1, s2, s3;
        float f2, fat;
        int flt;
        float cutHz, res, e2c;
        float a, d, s, r;
        bool gateOn, gateSt;
        uint16_t maskL, maskR;
        bool arpOn;
        int arpMode, arpOct;
        float drive, dlyMix, revMix;
        int voiceMode;
        float glide;
    };

    // 32 handcrafted core trance archetypes expanded into 128 musical patches across GAT, LD, ARP, BAS, PLK, PAD, SYN, FX.
    static constexpr Recipe kArchetypes[32] = {
        // 0..7: Gated Trance Anthems & Leads (Patch #1 = Showcase Hero Patch!)
        {"GAT Cobalt Anthem AM",   22, 18,  3,   0,   0, -12,  9.0f, 0.72f, 20, 2600.0f, 0.44f,  0.48f, 0.01f, 0.62f, 0.82f, 0.42f, true,  true,  0xD755u, 0x75D7u, false, 0, 2, 0.24f, 0.34f, 0.30f, 0, 0.00f},
        {"LD Hypernova Trance AM", 22, 22, 17,   0,  12, -12, 11.0f, 0.85f, 20, 3800.0f, 0.36f,  0.44f, 0.00f, 0.56f, 0.86f, 0.38f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.28f, 0.36f, 0.32f, 0, 0.08f},
        {"ARP Cyber Sunrise AM",   22, 11,  4,   0,   0,  12,  6.0f, 0.52f, 20, 1450.0f, 0.48f,  0.56f, 0.00f, 0.34f, 0.24f, 0.22f, false, false, 0x5555u, 0xAAAAu, true,  0, 2, 0.20f, 0.38f, 0.26f, 0, 0.00f},
        {"BAS Offbeat Rolling AM",  3, 18, 10, -12, -12, -24,  5.0f, 0.32f,  3,  340.0f, 0.42f,  0.62f, 0.00f, 0.28f, 0.18f, 0.14f, false, false, 0xAAAAu, 0xAAAAu, false, 0, 1, 0.34f, 0.12f, 0.06f, 1, 0.00f},
        {"PLK Ibiza Glass AM",     23, 26,  3,   0,  12,   0,  4.0f, 0.44f,  3,  920.0f, 0.34f,  0.68f, 0.00f, 0.30f, 0.08f, 0.26f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.14f, 0.40f, 0.34f, 0, 0.00f},
        {"GAT PingPong Chop AM",   18, 22, 11,   0,   7, -12,  8.0f, 0.66f, 21, 2100.0f, 0.50f,  0.40f, 0.02f, 0.70f, 0.85f, 0.48f, true,  true,  0xF0F0u, 0x0F0Fu, false, 0, 2, 0.22f, 0.35f, 0.32f, 0, 0.00f},
        {"PAD Northern Aurora AM", 22, 23, 10,   0,   0, -12, 12.0f, 0.78f, 20, 1650.0f, 0.30f,  0.35f, 0.42f, 0.80f, 0.90f, 0.72f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.12f, 0.30f, 0.46f, 0, 0.00f},
        {"LD Acid Screamer AM",     3, 16,  0, -12, -12,   0,  3.0f, 0.18f, 20,  480.0f, 0.74f,  0.72f, 0.00f, 0.32f, 0.15f, 0.16f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 1, 0.52f, 0.30f, 0.16f, 2, 0.26f},

        // 8..15
        {"ARP Titanium Pulse AM",  11, 16, 22,   0, -12,   0,  6.0f, 0.48f,  3, 1200.0f, 0.52f,  0.58f, 0.00f, 0.26f, 0.16f, 0.20f, false, false, 0x7575u, 0x5757u, true,  2, 3, 0.22f, 0.38f, 0.24f, 0, 0.00f},
        {"GAT Stutter Sky AM",     22,  3, 25,   0,  12, -12,  7.5f, 0.70f,  3, 2900.0f, 0.40f,  0.38f, 0.04f, 0.65f, 0.88f, 0.46f, true,  true,  0xCCAAu, 0xAACCu, false, 0, 2, 0.18f, 0.34f, 0.38f, 0, 0.00f},
        {"BAS Hard Drive Sub AM",   2,  3, 10, -12, -12, -24,  4.0f, 0.40f, 20,  290.0f, 0.48f,  0.66f, 0.00f, 0.25f, 0.12f, 0.12f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 1, 0.48f, 0.08f, 0.04f, 1, 0.00f},
        {"LD Anthem Detune AM",    22, 18, 21,   0,   0,   0, 14.0f, 0.92f,  3, 4500.0f, 0.28f,  0.42f, 0.00f, 0.58f, 0.85f, 0.36f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.26f, 0.36f, 0.34f, 0, 0.12f},
        {"SYN Formant Choir AM",   29, 22, 10,   0,  12, -12,  8.0f, 0.64f,  8, 1900.0f, 0.54f,  0.32f, 0.16f, 0.68f, 0.82f, 0.52f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.16f, 0.32f, 0.42f, 0, 0.00f},
        {"ARP Synced Laser AM",    19,  3, 30,   0, -12,  24,  5.0f, 0.36f, 21, 1750.0f, 0.56f,  0.54f, 0.00f, 0.24f, 0.10f, 0.18f, true,  false, 0x7755u, 0x7755u, true,  0, 2, 0.30f, 0.36f, 0.22f, 0, 0.00f},
        {"PLK Velvet Chord AM",    17, 11, 10,   0,   0, -12,  6.5f, 0.54f, 20,  780.0f, 0.36f,  0.64f, 0.00f, 0.34f, 0.14f, 0.28f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.16f, 0.36f, 0.32f, 0, 0.00f},
        {"FX Riser Turbine AM",    30, 22, 31,  12,   0,  24, 15.0f, 0.88f,  6, 1400.0f, 0.66f,  0.52f, 0.68f, 0.85f, 0.90f, 0.78f, true,  true,  0xAAAAu, 0x5555u, false, 0, 2, 0.34f, 0.44f, 0.48f, 0, 0.45f},

        // 16..23
        {"LD Solo Mono Glide AM",   3, 19, 10,   0,   0, -12,  6.0f, 0.46f, 20, 2200.0f, 0.46f,  0.50f, 0.00f, 0.48f, 0.78f, 0.26f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 1, 0.32f, 0.36f, 0.26f, 2, 0.34f},
        {"GAT Gallop Trance AM",   22, 17,  3,   0,   0, -12,  9.5f, 0.74f,  3, 2500.0f, 0.42f,  0.46f, 0.01f, 0.60f, 0.86f, 0.40f, true,  false, 0xBBBBu, 0xBBBBu, false, 0, 2, 0.20f, 0.34f, 0.30f, 0, 0.00f},
        {"BAS Electro Reese AM",   18, 16,  3, -12, -12, -24, 13.0f, 0.68f, 22,  520.0f, 0.50f,  0.48f, 0.01f, 0.46f, 0.72f, 0.20f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 1, 0.44f, 0.10f, 0.08f, 2, 0.18f},
        {"ARP Bell Matrix AM",     28, 26, 10,   0,  12,   0,  3.5f, 0.38f, 10, 2800.0f, 0.40f,  0.46f, 0.00f, 0.32f, 0.12f, 0.30f, false, false, 0xFFFFu, 0xFFFFu, true,  1, 3, 0.12f, 0.42f, 0.36f, 0, 0.00f},
        {"PAD Deep Horizon AM",    18, 24,  9,   0,  12, -12, 10.0f, 0.80f,  3, 1350.0f, 0.34f,  0.30f, 0.52f, 0.84f, 0.92f, 0.80f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.10f, 0.32f, 0.50f, 0, 0.00f},
        {"SYN Fifth Stab AM",      22, 22,  3,   0,   7, -12,  8.0f, 0.62f, 20, 1500.0f, 0.44f,  0.58f, 0.00f, 0.36f, 0.32f, 0.26f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.24f, 0.36f, 0.28f, 0, 0.00f},
        {"GAT Stereo Lattice AM",  21, 14, 22,   0,  12, -12,  7.0f, 0.60f, 21, 2300.0f, 0.48f,  0.44f, 0.01f, 0.66f, 0.84f, 0.44f, true,  true,  0x9696u, 0x6969u, true,  0, 2, 0.22f, 0.36f, 0.32f, 0, 0.00f},
        {"BAS Chip Arp Sub AM",    31,  1, 10,   0, -12, -24,  2.0f, 0.24f,  3,  680.0f, 0.54f,  0.60f, 0.00f, 0.22f, 0.14f, 0.14f, false, false, 0xFFFFu, 0xFFFFu, true,  0, 2, 0.30f, 0.22f, 0.12f, 1, 0.00f},

        // 24..31: Showcasing Modern v2 Extended Wavetables (32..41) & Classic Hybrids
        {"LD Mirror Wavefold AM",  20, 18,  3,   0,   0, -12,  8.0f, 0.65f, 20, 3100.0f, 0.42f,  0.48f, 0.00f, 0.50f, 0.80f, 0.32f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.30f, 0.34f, 0.28f, 0, 0.06f},
        {"ARP FM Crystal Run AM",  26, 27, 22,   0,  12,   0,  5.0f, 0.46f,  3, 1800.0f, 0.42f,  0.54f, 0.00f, 0.28f, 0.14f, 0.24f, false, false, 0xFFFFu, 0xFFFFu, true,  3, 3, 0.14f, 0.40f, 0.34f, 0, 0.00f},
        {"GAT Vowel Trance AM",    22, 25,  3,   0,   0, -12,  9.0f, 0.70f,  8, 2000.0f, 0.56f,  0.42f, 0.02f, 0.68f, 0.86f, 0.44f, true,  true,  0xE3C7u, 0x7CE3u, false, 0, 2, 0.22f, 0.34f, 0.34f, 0, 0.00f},
        {"BAS Notch Punch AM",      3,  9,  2, -12, -12, -24,  4.0f, 0.34f, 10,  420.0f, 0.50f,  0.64f, 0.00f, 0.26f, 0.16f, 0.14f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 1, 0.38f, 0.10f, 0.06f, 1, 0.00f},
        {"PLK Dual Peak Harp AM",  12, 23, 10,   0,  12,   0,  5.5f, 0.42f, 25, 1100.0f, 0.44f,  0.62f, 0.00f, 0.30f, 0.06f, 0.28f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.14f, 0.40f, 0.36f, 0, 0.00f},
        {"PAD Phaser Silk AM",     22, 17, 23,   0,   0, -12, 11.0f, 0.76f, 19, 1500.0f, 0.58f,  0.34f, 0.46f, 0.82f, 0.90f, 0.76f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.12f, 0.30f, 0.48f, 0, 0.00f},
        {"LD Screamer Riff AM",    16, 22,  4,   0,   0, -12,  7.0f, 0.58f, 26, 1850.0f, 0.62f,  0.54f, 0.00f, 0.44f, 0.74f, 0.24f, false, false, 0xFFFFu, 0xFFFFu, false, 0, 2, 0.46f, 0.34f, 0.24f, 2, 0.14f},
        {"FX Cybernetic Drop AM",  28, 30, 19,  12, -12,   0, 16.0f, 0.84f, 11, 1600.0f, 0.68f, -0.56f, 0.04f, 0.72f, 0.40f, 0.66f, true,  true,  0xF33Cu, 0x3CF3u, false, 0, 2, 0.36f, 0.44f, 0.42f, 0, 0.32f}
    };

    static constexpr const char *kVarSuffix[4] = {"", " II", " Wide", " Dark"};
    static constexpr uint16_t kAltMasksL[4] = {0x0000u, 0x5577u, 0xE79Fu, 0xB5ADu};
    static constexpr uint16_t kAltMasksR[4] = {0x0000u, 0x7755u, 0x9FE7u, 0xADB5u};

    for (int variant = 0; variant < 4; ++variant) {
        for (int a = 0; a < 32; ++a) {
            const auto &rc = kArchetypes[a];
            VanguardPatch p = VanguardPatch::makeInit();

            std::string baseName(rc.name);
            // Insert variant tag cleanly before " AM" while fitting 27 chars for .fxb prgName[28]
            const auto amPos = baseName.rfind(" AM");
            if (variant > 0 && amPos != std::string::npos)
                baseName.insert(amPos, kVarSuffix[variant]);
            if (baseName.size() > 27)
                baseName.resize(27);
            p.name = baseName;

            p.osc[0] = {rc.w1, rc.s1, 0.0f, 0.46f + 0.06f * static_cast<float>(variant), 0.90f, false};
            p.osc[1] = {rc.w2, rc.s2, rc.f2 + 2.0f * static_cast<float>(variant), 0.52f, (rc.w2 > 0) ? 0.76f : 0.0f, false};
            p.osc[2] = {rc.w3, rc.s3, -rc.f2 * 0.6f, 0.38f, (rc.w3 > 0) ? 0.62f : 0.0f, false};

            p.fatness = std::clamp(rc.fat + (variant == 2 ? 0.14f : (variant == 3 ? -0.06f : 0.0f)), 0.0f, 1.0f);
            p.vcsVoices = (p.fatness > 0.05f) ? std::clamp(2 + static_cast<int>(std::lround(p.fatness * 5.0f)), 2, 8) : 1;
            p.voiceMode = rc.voiceMode;
            p.glideTime = rc.glide;
            p.glideOffset = (rc.glide > 0.15f && variant == 1) ? 12 : 0;

            p.filter.type = (variant == 1 && rc.flt == 20) ? 3 : ((variant == 2 && rc.flt == 3) ? 20 : rc.flt);
            const float cutScale = (variant == 3) ? 0.68f : ((variant == 2) ? 1.24f : 1.0f);
            p.filter.cutoffHz = std::clamp(rc.cutHz * cutScale, 45.0f, 18500.0f);
            p.filter.resonance = std::clamp(rc.res + (variant == 1 ? 0.08f : 0.0f), 0.05f, 0.88f);
            p.filter.keytrack = 0.25f;
            p.filter.drive = std::clamp(rc.drive * 0.7f, 0.0f, 1.0f);

            p.env1 = {rc.a, rc.d, rc.s, rc.r, 0.82f, (variant == 1 ? 0.16f : 0.0f), 0.0f, 0.0f};
            p.env2 = {0.003f, std::clamp(rc.d * 0.85f, 0.08f, 0.95f), 0.12f, rc.r,
                      0.0f, (rc.w1 == 11 || rc.w2 == 11) ? 0.30f : 0.0f, rc.e2c, 0.0f};

            p.lfo[0] = {0, 0.20f + 0.05f * static_cast<float>(variant), 0, 0.0f,
                        (rc.w1 == 11 || rc.w1 == 5) ? 0.28f : 0.0f,
                        (a % 5 == 0) ? 0.12f : 0.0f, false};

            p.arp.on = rc.arpOn;
            p.arp.hold = false;
            p.arp.mode = (rc.arpMode + variant) % 5;
            p.arp.octaves = std::clamp(rc.arpOct + (variant == 2 ? 1 : 0), 1, 4);
            p.arp.syncDiv = static_cast<int>(SyncDiv::Sixteenth);
            p.arp.gate = (variant == 3) ? 0.48f : 0.68f;

            p.gate.on = rc.gateOn;
            p.gate.stereo = rc.gateSt || (variant == 2 && rc.gateOn);
            p.gate.speedDiv = (variant == 1 && rc.gateOn) ? 3 : 1;
            p.gate.maskL16 = (variant == 0) ? rc.maskL : static_cast<uint16_t>(rc.maskL ^ kAltMasksL[variant]);
            p.gate.maskR16 = (variant == 0) ? rc.maskR : static_cast<uint16_t>(rc.maskR ^ kAltMasksR[variant]);
            if (p.gate.maskL16 == 0u) p.gate.maskL16 = 0xD555u;
            if (p.gate.maskR16 == 0u) p.gate.maskR16 = 0x55D5u;
            p.gate.extL16 = p.gate.maskL16;
            p.gate.extR16 = p.gate.maskR16;
            p.gate.contour = (variant == 3) ? 0.58f : 0.36f;
            p.gate.mix = 0.86f;
            p.gate.wetLevel = 1.0f;
            p.gate.velSens = 0.30f;

            p.amp.drive = rc.drive;
            p.amp.volume = 0.82f;
            p.amp.pan = 0.50f;
            p.amp.spread = (variant == 2) ? 0.72f : 0.45f;
            p.amp.velSens = 0.78f;

            p.delay.on = (rc.dlyMix > 0.05f);
            p.delay.mode = 2; // Ping-Pong
            p.delay.leftSync = static_cast<int>(SyncDiv::EighthD);
            p.delay.rightSync = static_cast<int>(SyncDiv::Eighth);
            p.delay.feedback = 0.42f;
            p.delay.widen = 0.62f;
            p.delay.mix = rc.dlyMix;

            p.reverb.on = (rc.revMix > 0.05f);
            p.reverb.lushHall = (variant != 1);
            p.reverb.preDelay = 0.18f;
            p.reverb.roomSize = 0.72f;
            p.reverb.damp = (variant == 3) ? 0.58f : 0.36f;
            p.reverb.width = 1.0f;
            p.reverb.mix = rc.revMix;

            p.toVgrdFloats(p.rawVgrd.data());
            p.hasRawVgrd = true;
            // Canonicalize to exact IEEE-754 'VGRD' fixed-point float representation for 0-ULP .fxb idempotency
            p = VanguardPatch::fromVgrdFloats(p.name, p.rawVgrd.data());
            p.toVgrdFloats(p.rawVgrd.data());
            bank.push_back(std::move(p));
        }
    }

    return bank;
}

} // namespace vanguard
