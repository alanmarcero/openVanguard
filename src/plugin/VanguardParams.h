/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardPatch.h"
#include "suite/AnalogUnisonStrip.h"
#include "suite/MidiCcMapping.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>

namespace vanguard_plugin
{

namespace pid
{
inline constexpr const char *kMasterVolDb = "master_vol_db";

inline constexpr const char *kOscWave[3]  = {"osc1_wave",  "osc2_wave",  "osc3_wave"};
inline constexpr const char *kOscSemi[3]  = {"osc1_semi",  "osc2_semi",  "osc3_semi"};
inline constexpr const char *kOscFine[3]  = {"osc1_fine",  "osc2_fine",  "osc3_fine"};
inline constexpr const char *kOscPw[3]    = {"osc1_pw",    "osc2_pw",    "osc3_pw"};
inline constexpr const char *kOscLevel[3] = {"osc1_level", "osc2_level", "osc3_level"};
inline constexpr const char *kOscMute[3]  = {"osc1_mute",  "osc2_mute",  "osc3_mute"};

inline constexpr const char *kOscFatness   = "osc_fatness";
inline constexpr const char *kOscVcs       = "osc_vcs";
inline constexpr const char *kOscFreePhase = "osc_free_phase";
inline constexpr const char *kOscCharacter = "osc_character";
inline constexpr const char *kVoiceMode    = "voice_mode";
inline constexpr const char *kGlideTime    = "glide_time";
inline constexpr const char *kGlideOffset  = "glide_offset";
inline constexpr const char *kMaxPoly      = "max_poly";
inline constexpr const char *kBendRange    = "bend_range";

inline constexpr const char *kFltType     = "flt_type";
inline constexpr const char *kFltCutoff   = "flt_cutoff";
inline constexpr const char *kFltReso     = "flt_reso";
inline constexpr const char *kFltKeytrack = "flt_keytrack";
inline constexpr const char *kFltDrive    = "flt_drive";

inline constexpr const char *kEnv1A      = "env1_a";
inline constexpr const char *kEnv1D      = "env1_d";
inline constexpr const char *kEnv1S      = "env1_s";
inline constexpr const char *kEnv1R      = "env1_r";
inline constexpr const char *kEnv1Vel    = "env1_vel";
inline constexpr const char *kEnv1Cutoff = "env1_cutoff";
inline constexpr const char *kEnv1Pitch  = "env1_pitch";
inline constexpr const char *kEnv1Pwm    = "env1_pwm";

inline constexpr const char *kEnv2A      = "env2_a";
inline constexpr const char *kEnv2D      = "env2_d";
inline constexpr const char *kEnv2S      = "env2_s";
inline constexpr const char *kEnv2R      = "env2_r";
inline constexpr const char *kEnv2Pitch  = "env2_pitch";
inline constexpr const char *kEnv2Pwm    = "env2_pwm";
inline constexpr const char *kEnv2Cutoff = "env2_cutoff";
inline constexpr const char *kEnv2Reso   = "env2_reso";

inline constexpr const char *kLfoWave[3]   = {"lfo1_wave",   "lfo2_wave",   "lfo3_wave"};
inline constexpr const char *kLfoRate[3]   = {"lfo1_rate",   "lfo2_rate",   "lfo3_rate"};
inline constexpr const char *kLfoSync[3]   = {"lfo1_sync",   "lfo2_sync",   "lfo3_sync"};
inline constexpr const char *kLfoPitch[3]  = {"lfo1_pitch",  "lfo2_pitch",  "lfo3_pitch"};
inline constexpr const char *kLfoPwm[3]    = {"lfo1_pwm",    "lfo2_pwm",    "lfo3_pwm"};
inline constexpr const char *kLfoCutoff[3] = {"lfo1_cutoff", "lfo2_cutoff", "lfo3_cutoff"};
inline constexpr const char *kLfoRetrig[3] = {"lfo1_retrig", "lfo2_retrig", "lfo3_retrig"};

inline constexpr const char *kArpOn      = "arp_on";
inline constexpr const char *kArpHold    = "arp_hold";
inline constexpr const char *kArpMode    = "arp_mode";
inline constexpr const char *kArpOctaves = "arp_octaves";
inline constexpr const char *kArpSync    = "arp_sync";
inline constexpr const char *kArpGate    = "arp_gate";

inline constexpr const char *kGateOn      = "gate_on";
inline constexpr const char *kGateSpeed   = "gate_speed";
inline constexpr const char *kGateStereo  = "gate_stereo";
inline constexpr const char *kGateSteps   = "gate_steps";
inline constexpr const char *kGateMaskL   = "gate_mask_l";
inline constexpr const char *kGateMaskR   = "gate_mask_r";
inline constexpr const char *kGateExtL    = "gate_ext_l";
inline constexpr const char *kGateExtR    = "gate_ext_r";
inline constexpr const char *kGateContour = "gate_contour";
inline constexpr const char *kGateMix     = "gate_mix";
inline constexpr const char *kGateWet     = "gate_wet";
inline constexpr const char *kGateVel     = "gate_vel";

inline constexpr const char *kAmpDrive  = "amp_drive";
inline constexpr const char *kAmpVol    = "amp_vol";
inline constexpr const char *kAmpPan    = "amp_pan";
inline constexpr const char *kAmpSpread = "amp_spread";
inline constexpr const char *kAmpVel    = "amp_vel";

inline constexpr const char *kDlyOn    = "dly_on";
inline constexpr const char *kDlyMode  = "dly_mode";
inline constexpr const char *kDlyLeft  = "dly_left";
inline constexpr const char *kDlyRight = "dly_right";
inline constexpr const char *kDlyFb    = "dly_fb";
inline constexpr const char *kDlyWiden = "dly_widen";
inline constexpr const char *kDlyDamp  = "dly_damp";
inline constexpr const char *kDlyMix   = "dly_mix";

inline constexpr const char *kRevOn       = "rev_on";
inline constexpr const char *kRevLush     = "rev_lush";
inline constexpr const char *kRevPreDelay = "rev_predelay";
inline constexpr const char *kRevSize     = "rev_size";
inline constexpr const char *kRevDamp     = "rev_damp";
inline constexpr const char *kRevWidth    = "rev_width";
inline constexpr const char *kRevMix      = "rev_mix";
} // namespace pid

inline juce::String macroParamId(int index)
{
    return "macro_" + juce::String(std::clamp(index, 0, 7) + 1);
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    auto parseNum = [](const juce::String &s) -> float {
        return s.trim().retainCharacters("0123456789.-+").getFloatValue();
    };
    auto pctAttr = [parseNum](float maxVal = 1.0f) {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                const float pct = v * 100.0f;
                return (std::abs(pct - std::round(pct)) < 0.05f
                            ? juce::String(juce::roundToInt(pct))
                            : juce::String(pct, 1))
                     + "%";
            })
            .withValueFromStringFunction([parseNum, maxVal](const juce::String &s) {
                return std::clamp(parseNum(s) * 0.01f, 0.0f, maxVal);
            });
    };
    auto bipAttr = [parseNum]() {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                const float pct = (std::abs(v) < 0.0005f) ? 0.0f : (v * 100.0f);
                const juce::String sign = (pct > 0.05f) ? "+" : "";
                return sign
                     + (std::abs(pct - std::round(pct)) < 0.05f
                            ? juce::String(juce::roundToInt(pct))
                            : juce::String(pct, 1))
                     + "%";
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                return std::clamp(parseNum(s) * 0.01f, -1.0f, 1.0f);
            });
    };
    auto envTimeAttr = [parseNum](float minSec, float maxSec) {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([minSec, maxSec](float v, int) {
                const float p = std::clamp(v, 0.0f, 1.0f);
                const float sec = minSec + (maxSec - minSec) * (p * p * p);
                if (p > 0.0005f && (sec - minSec) < 0.00005f)
                    return juce::String(sec * 1000.0f, 5) + " ms";
                if (sec < 0.01f) {
                    const float ms = sec * 1000.0f;
                    return juce::String(ms, std::abs(ms * 100.0f - std::round(ms * 100.0f)) < 0.05f ? 2 : 3) + " ms";
                }
                if (sec < 0.1f)
                    return juce::String(sec * 1000.0f, 2) + " ms";
                if (sec < 1.0f)
                    return juce::String(sec * 1000.0f, 1) + " ms";
                return juce::String(sec, 2) + " s";
            })
            .withValueFromStringFunction([parseNum, minSec, maxSec](const juce::String &s) {
                const auto low = s.trim().toLowerCase();
                const float raw = parseNum(low);
                if (low.containsChar('%'))
                    return std::clamp(raw * 0.01f, 0.0f, 1.0f);
                const float sec = low.contains("ms") ? (raw * 0.001f)
                                : low.containsChar('s') ? raw
                                : ((raw > maxSec) ? (raw * 0.001f) : raw);
                const float norm = std::clamp((sec - minSec) / std::max(1e-5f, maxSec - minSec), 0.0f, 1.0f);
                return std::cbrt(norm);
            });
    };
    auto matchChoiceInt = [](const juce::String &s, int lo, int hi, auto nameFn) -> int {
        const auto t = s.trim().toLowerCase();
        for (int i = lo; i <= hi; ++i) {
            if (juce::String(nameFn(i)).trim().toLowerCase() == t)
                return i;
        }
        if (t.isNotEmpty() && t.containsOnly("0123456789-+"))
            return std::clamp(t.getIntValue(), lo, hi);
        for (int i = lo; i <= hi; ++i) {
            if (juce::String(nameFn(i)).toLowerCase().contains(t) && t.length() >= 2)
                return i;
        }
        return std::clamp(t.retainCharacters("0123456789-+").getIntValue(), lo, hi);
    };

    const auto init = vanguard::VanguardPatch::makeInit();
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // 1. Oscillators
    auto grpOsc = std::make_unique<juce::AudioProcessorParameterGroup>("grp_osc", "Oscillators", "|");
    for (int o = 0; o < 3; ++o) {
        const juce::String pfx = "Osc " + juce::String(o + 1) + " ";
        grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kOscWave[o], 1}, pfx + "Waveform", 0, vanguard::kNumTotalWaves - 1,
            init.osc[static_cast<size_t>(o)].wave,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::waveformName(v)); })
                .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                    return matchChoiceInt(s, 0, vanguard::kNumTotalWaves - 1, &vanguard::waveformName);
                })));

        grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kOscSemi[o], 1}, pfx + "Semitone", -36, 36,
            init.osc[static_cast<size_t>(o)].semitone,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([](int v, int) { return (v > 0 ? "+" : "") + juce::String(v) + " st"; })
                .withValueFromStringFunction([](const juce::String &s) {
                    return std::clamp(s.trim().retainCharacters("0123456789-+").getIntValue(), -36, 36);
                })));

        grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kOscFine[o], 1}, pfx + "Fine Tune",
            juce::NormalisableRange<float>(-50.0f, 50.0f, 0.1f),
            init.osc[static_cast<size_t>(o)].fineCents,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction([](float v, int) {
                    const float clean = (std::abs(v) < 0.05f) ? 0.0f : v;
                    return (clean > 0.05f ? "+" : "") + juce::String(clean, 1) + " ct";
                })
                .withValueFromStringFunction([parseNum](const juce::String &s) {
                    return std::clamp(parseNum(s), -50.0f, 50.0f);
                })));

        grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kOscPw[o], 1}, pfx + "Pulse Width",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
            init.osc[static_cast<size_t>(o)].pw, pctAttr()));

        grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kOscLevel[o], 1}, pfx + "Level",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f),
            init.osc[static_cast<size_t>(o)].level, pctAttr()));

        grpOsc->addChild(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{pid::kOscMute[o], 1}, pfx + "Mute",
            init.osc[static_cast<size_t>(o)].mute));
    }

    grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kOscFatness, 1}, "Osc Fatness",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.fatness, pctAttr()));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kOscVcs, 1}, "Osc Sub-Voices (VCS)", 1, 10, init.vcsVoices,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(v) + "x"; })
            .withValueFromStringFunction([](const juce::String &s) {
                return std::clamp(s.trim().retainCharacters("0123456789").getIntValue(), 1, 10);
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{pid::kOscFreePhase, 1}, "Osc Free Phase", init.freePhase));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kOscCharacter, 1}, "Engine Character", 0, 1, init.characterMode,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return (v == 0) ? juce::String("2004 Vintage") : juce::String("Modern HQ"); })
            .withValueFromStringFunction([](const juce::String &s) {
                const auto t = s.trim().toLowerCase();
                if (t.contains("mod") || t.contains("hq") || t == "1") return 1;
                return 0;
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kVoiceMode, 1}, "Voice Mode", 0, 2, init.voiceMode,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) {
                if (v == 1) return juce::String("Mono");
                if (v == 2) return juce::String("Legato");
                return juce::String("Poly");
            })
            .withValueFromStringFunction([](const juce::String &s) {
                const auto t = s.trim().toLowerCase();
                if (t.contains("leg") || t == "2") return 2;
                if (t.contains("mon") || t == "1") return 1;
                return 0;
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGlideTime, 1}, "Glide Time",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.glideTime,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                if (v <= 0.0005f)
                    return juce::String("Off");
                const float sec = 0.004f + 1.25f * v * v;
                if (v > 0.0005f && (sec - 0.004f) < 0.00005f)
                    return juce::String(sec * 1000.0f, 5) + " ms";
                if (sec < 0.01f) {
                    const float ms = sec * 1000.0f;
                    return juce::String(ms, std::abs(ms * 100.0f - std::round(ms * 100.0f)) < 0.05f ? 2 : 3) + " ms";
                }
                if (sec < 0.1f)
                    return juce::String(sec * 1000.0f, 2) + " ms";
                if (sec < 1.0f)
                    return juce::String(sec * 1000.0f, 1) + " ms";
                return juce::String(sec, 3) + " s";
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                const auto low = s.trim().toLowerCase();
                if (low == "off") return 0.0f;
                const float raw = parseNum(low);
                if (low.containsChar('%')) return std::clamp(raw * 0.01f, 0.0f, 1.0f);
                const float sec = low.contains("ms") ? (raw * 0.001f)
                                : low.containsChar('s') ? raw
                                : ((raw > 1.26f) ? (raw * 0.001f) : raw);
                if (sec <= 0.004f) return 0.0f;
                return std::clamp(std::sqrt((sec - 0.004f) / 1.25f), 0.0f, 1.0f);
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGlideOffset, 1}, "Glide Offset", 0, 12, init.glideOffset,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(v) + " st"; })
            .withValueFromStringFunction([](const juce::String &s) {
                return std::clamp(s.trim().retainCharacters("0123456789").getIntValue(), 0, 12);
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kMaxPoly, 1}, "Max Polyphony", 1, 32, init.maxPolyphony,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(v) + "v"; })
            .withValueFromStringFunction([](const juce::String &s) {
                return std::clamp(s.trim().retainCharacters("0123456789").getIntValue(), 1, 32);
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kBendRange, 1}, "Pitch Bend Range", 1, 24, init.bendRange,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return "+/-" + juce::String(v) + " st"; })
            .withValueFromStringFunction([](const juce::String &s) {
                return std::clamp(s.trim().retainCharacters("0123456789").getIntValue(), 1, 24);
            })));
    layout.add(std::move(grpOsc));

    // 2. Multimode ZDF Filter
    auto grpFlt = std::make_unique<juce::AudioProcessorParameterGroup>("grp_flt", "Multimode Filter", "|");
    grpFlt->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kFltType, 1}, "Filter Type", 0, vanguard::kNumFilterTypes - 1, init.filter.type,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::filterTypeName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 0, vanguard::kNumFilterTypes - 1, &vanguard::filterTypeName);
            })));

    juce::NormalisableRange<float> cutRange(20.0f, 20000.0f, 0.1f, 0.28f);
    grpFlt->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kFltCutoff, 1}, "Filter Cutoff", cutRange, init.filter.cutoffHz,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                if (v >= 1000.0f)
                    return juce::String(v * 0.001f, 2) + " kHz";
                return (std::abs(v - std::round(v)) < 0.05f
                            ? juce::String(juce::roundToInt(v))
                            : juce::String(v, 1))
                     + " Hz";
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                const auto low = s.trim().toLowerCase();
                float hz = parseNum(low);
                if (low.contains("khz") || (low.endsWithChar('k') && hz <= 25.0f))
                    hz *= 1000.0f;
                return std::clamp(hz, 20.0f, 20000.0f);
            })));

    grpFlt->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kFltReso, 1}, "Filter Resonance",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.filter.resonance, pctAttr()));
    grpFlt->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kFltKeytrack, 1}, "Filter Keytrack",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.filter.keytrack, pctAttr()));
    grpFlt->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kFltDrive, 1}, "Filter Drive",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.filter.drive, pctAttr()));
    layout.add(std::move(grpFlt));

    // 3. Envelopes & LFOs
    auto grpMod = std::make_unique<juce::AudioProcessorParameterGroup>("grp_mod", "Envelopes & LFOs", "|");
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1A, 1}, "Env 1 Attack", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.attack, envTimeAttr(0.0008f, 5.5f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1D, 1}, "Env 1 Decay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.decay, envTimeAttr(0.0040f, 7.5f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1S, 1}, "Env 1 Sustain", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.sustain, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1R, 1}, "Env 1 Release", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.release, envTimeAttr(0.0040f, 9.0f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Vel, 1}, "Env 1 Velocity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.velSens, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Cutoff, 1}, "Env 1 -> Cutoff", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toCutoff, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Pitch, 1}, "Env 1 -> Pitch", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toPitch, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Pwm, 1}, "Env 1 -> PWM", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toPwm, bipAttr()));

    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2A, 1}, "Env 2 Attack", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.attack, envTimeAttr(0.0008f, 5.5f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2D, 1}, "Env 2 Decay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.decay, envTimeAttr(0.0040f, 7.5f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2S, 1}, "Env 2 Sustain", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.sustain, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2R, 1}, "Env 2 Release", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.release, envTimeAttr(0.0040f, 9.0f)));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Pitch, 1}, "Env 2 -> Pitch", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toPitch, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Pwm, 1}, "Env 2 -> PWM", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toPwm, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Cutoff, 1}, "Env 2 -> Cutoff", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toCutoff, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Reso, 1}, "Env 2 -> Resonance", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toReso, bipAttr()));

    for (int l = 0; l < 3; ++l) {
        const juce::String pfx = "LFO " + juce::String(l + 1) + " ";
        grpMod->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kLfoWave[l], 1}, pfx + "Waveform", 0, 4, init.lfo[static_cast<size_t>(l)].wave,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::lfoWaveName(v)); })
                .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                    return matchChoiceInt(s, 0, 4, &vanguard::lfoWaveName);
                })));

        grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kLfoRate[l], 1}, pfx + "Rate",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.lfo[static_cast<size_t>(l)].rate,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction([](float v, int) {
                    const float hz = 0.05f * std::pow(1200.0f, std::clamp(v, 0.0f, 1.0f));
                    return juce::String(hz, hz < 1.0f ? 3 : (hz < 10.0f ? 2 : 1)) + " Hz";
                })
                .withValueFromStringFunction([parseNum](const juce::String &s) {
                    const float hz = std::clamp(parseNum(s), 0.05f, 60.0f);
                    return std::clamp(std::log(hz / 0.05f) / std::log(1200.0f), 0.0f, 1.0f);
                })));

        grpMod->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kLfoSync[l], 1}, pfx + "Sync", 0, 13, init.lfo[static_cast<size_t>(l)].syncDiv,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::syncDivName(v)); })
                .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                    return matchChoiceInt(s, 0, 13, &vanguard::syncDivName);
                })));

        grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kLfoPitch[l], 1}, pfx + "-> Pitch",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.lfo[static_cast<size_t>(l)].toPitch, bipAttr()));
        grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kLfoPwm[l], 1}, pfx + "-> PWM",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.lfo[static_cast<size_t>(l)].toPwm, bipAttr()));
        grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kLfoCutoff[l], 1}, pfx + "-> Cutoff",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.lfo[static_cast<size_t>(l)].toCutoff, bipAttr()));
        grpMod->addChild(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{pid::kLfoRetrig[l], 1}, pfx + "Retrig", init.lfo[static_cast<size_t>(l)].retrig));
    }
    layout.add(std::move(grpMod));

    // 4. Arpeggiator & Stereo Trancegate
    auto grpPerf = std::make_unique<juce::AudioProcessorParameterGroup>("grp_perf", "Arpeggiator & Trancegate", "|");
    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kArpOn, 1}, "Arp On", init.arp.on));
    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kArpHold, 1}, "Arp Hold", init.arp.hold));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kArpMode, 1}, "Arp Mode", 0, 4, init.arp.mode,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::arpModeName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 0, 4, &vanguard::arpModeName);
            })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kArpOctaves, 1}, "Arp Octaves", 1, 5, init.arp.octaves,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(v) + " Oct"; })
            .withValueFromStringFunction([](const juce::String &s) {
                return std::clamp(s.trim().retainCharacters("0123456789").getIntValue(), 1, 5);
            })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kArpSync, 1}, "Arp Sync Rate", 1, 13, init.arp.syncDiv,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::syncDivName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 1, 13, &vanguard::syncDivName);
            })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kArpGate, 1}, "Arp Gate Length",
        juce::NormalisableRange<float>(0.25f, 1.0f, 0.01f), init.arp.gate,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                return std::clamp(parseNum(s) * 0.01f, 0.25f, 1.0f);
            })));

    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kGateOn, 1}, "Trancegate On", init.gate.on));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateSpeed, 1}, "Trancegate Speed", 0, 3, init.gate.speedDiv,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) {
                static constexpr const char *kSpd[4] = {"1/8", "1/16", "1/16T", "1/32"};
                return juce::String(kSpd[std::clamp(v, 0, 3)]);
            })
            .withValueFromStringFunction([](const juce::String &s) {
                const auto t = s.trim().toLowerCase();
                if (t == "1/32" || t == "3") return 3;
                if (t == "1/16t" || t == "2") return 2;
                if (t == "1/16" || t == "1") return 1;
                if (t == "1/8" || t == "0") return 0;
                return std::clamp(t.getIntValue(), 0, 3);
            })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kGateStereo, 1}, "Trancegate Stereo L/R", init.gate.stereo));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateSteps, 1}, "Trancegate Length", 0, 1, 0,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return (v == 0) ? juce::String("16 Steps") : juce::String("32 Steps"); })
            .withValueFromStringFunction([](const juce::String &s) {
                const auto t = s.trim().toLowerCase();
                return (t.contains("32") || t == "1") ? 1 : 0;
            })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateMaskL, 1}, "Trancegate Left Mask", 0, 65535, static_cast<int>(init.gate.maskL16)));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateMaskR, 1}, "Trancegate Right Mask", 0, 65535, static_cast<int>(init.gate.maskR16)));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateExtL, 1}, "Trancegate Left Mask 17-32", 0, 65535, static_cast<int>(init.gate.extL16)));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateExtR, 1}, "Trancegate Right Mask 17-32", 0, 65535, static_cast<int>(init.gate.extR16)));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGateContour, 1}, "Trancegate Contour",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.gate.contour, pctAttr()));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGateMix, 1}, "Trancegate Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.gate.mix, pctAttr()));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGateWet, 1}, "Trancegate Wet Level",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.gate.wetLevel, pctAttr()));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGateVel, 1}, "Trancegate Velocity",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.gate.velSens, pctAttr()));
    layout.add(std::move(grpPerf));

    // 5. Amp, Delay, Reverb
    auto grpFx = std::make_unique<juce::AudioProcessorParameterGroup>("grp_fx", "Amp, Delay & Reverb", "|");
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpDrive, 1}, "Amp Drive", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.drive, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpVol, 1}, "Amp Volume", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.volume, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpPan, 1}, "Amp Pan", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.pan,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                const float p = (v - 0.5f) * 200.0f;
                if (std::abs(p) < 0.05f) return juce::String("C");
                const float mag = std::abs(p);
                const juce::String num = (std::abs(mag - std::round(mag)) < 0.05f)
                    ? juce::String(juce::roundToInt(mag))
                    : juce::String(mag, 1);
                return num + (p < 0.0f ? "L" : "R");
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                const auto up = s.trim().toUpperCase();
                if (up == "C" || up == "CENTER") return 0.5f;
                const float mag = parseNum(up);
                if (up.endsWithChar('L')) return std::clamp(0.5f - std::abs(mag) / 200.0f, 0.0f, 1.0f);
                if (up.endsWithChar('R')) return std::clamp(0.5f + std::abs(mag) / 200.0f, 0.0f, 1.0f);
                return std::clamp(0.5f + mag / 200.0f, 0.0f, 1.0f);
            })));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpSpread, 1}, "Stereo Spread", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.spread, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpVel, 1}, "Amp Velocity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.velSens, pctAttr()));

    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kDlyOn, 1}, "Delay On", init.delay.on));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyMode, 1}, "Delay Mode", 0, 3, init.delay.mode,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::delayModeName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 0, 3, &vanguard::delayModeName);
            })));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyLeft, 1}, "Delay Left Sync", 1, 13, init.delay.leftSync,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::syncDivName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 1, 13, &vanguard::syncDivName);
            })));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyRight, 1}, "Delay Right Sync", 1, 13, init.delay.rightSync,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([](int v, int) { return juce::String(vanguard::syncDivName(v)); })
            .withValueFromStringFunction([matchChoiceInt](const juce::String &s) {
                return matchChoiceInt(s, 1, 13, &vanguard::syncDivName);
            })));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyFb, 1}, "Delay Feedback", juce::NormalisableRange<float>(0.0f, 0.92f, 0.001f), init.delay.feedback, pctAttr(0.92f)));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyWiden, 1}, "Delay Widen", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.widen, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyDamp, 1}, "Delay Damping", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.damp, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyMix, 1}, "Delay Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.mix, pctAttr()));

    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kRevOn, 1}, "Reverb On", init.reverb.on));
    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kRevLush, 1}, "Reverb Lush Hall", init.reverb.lushHall));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevPreDelay, 1}, "Reverb Pre-Delay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.preDelay,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                const float ms = v * 110.0f;
                return (std::abs(ms - std::round(ms)) < 0.04f
                            ? juce::String(juce::roundToInt(ms))
                            : juce::String(ms, 1))
                     + " ms";
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                const auto low = s.trim().toLowerCase();
                const float raw = parseNum(low);
                if (low.containsChar('%')) return std::clamp(raw * 0.01f, 0.0f, 1.0f);
                if (low.containsChar('s') && !low.contains("ms")) return std::clamp((raw * 1000.0f) / 110.0f, 0.0f, 1.0f);
                return std::clamp(raw / 110.0f, 0.0f, 1.0f);
            })));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevSize, 1}, "Reverb Room Size", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.roomSize, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevDamp, 1}, "Reverb Damping", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.damp, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevWidth, 1}, "Reverb Stereo Width", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.width, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevMix, 1}, "Reverb Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.mix, pctAttr()));
    layout.add(std::move(grpFx));

    // 6. Built-in Analog Unison (suite-standard group)
    layout.add(suite::createAnalogUnisonParamGroup());

    // 7. Master & Macros (8 wired performance macros)
    static constexpr const char *kMacroTitles[8] = {
        "Macro 1 Cutoff", "Macro 2 Resonance", "Macro 3 Fatness", "Macro 4 Env Mod",
        "Macro 5 Drive", "Macro 6 Trancegate", "Macro 7 Delay", "Macro 8 Reverb"
    };
    auto grpMaster = std::make_unique<juce::AudioProcessorParameterGroup>("grp_master", "Master & Macros", "|");
    grpMaster->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kMasterVolDb, 1}, "Master Volume",
        juce::NormalisableRange<float>(-36.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                const float clean = (std::abs(v) < 0.05f) ? 0.0f : v;
                return juce::String(clean, 1) + " dB";
            })
            .withValueFromStringFunction([parseNum](const juce::String &s) {
                return std::clamp(parseNum(s), -36.0f, 6.0f);
            })));
    for (int m = 0; m < 8; ++m) {
        grpMaster->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{macroParamId(m), 1}, kMacroTitles[m],
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f, pctAttr()));
    }
    layout.add(std::move(grpMaster));

    return layout;
}

} // namespace vanguard_plugin
