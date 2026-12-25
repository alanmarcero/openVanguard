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
    auto pctAttr = []() {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; });
    };
    auto bipAttr = []() {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) {
                const int pct = juce::roundToInt(v * 100.0f);
                return (pct > 0 ? "+" : "") + juce::String(pct) + "%";
            });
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
            juce::AudioParameterIntAttributes().withStringFromValueFunction(
                [](int v, int) { return juce::String(vanguard::waveformName(v)); })));

        grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kOscSemi[o], 1}, pfx + "Semitone", -36, 36,
            init.osc[static_cast<size_t>(o)].semitone,
            juce::AudioParameterIntAttributes().withStringFromValueFunction(
                [](int v, int) { return (v > 0 ? "+" : "") + juce::String(v) + " st"; })));

        grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kOscFine[o], 1}, pfx + "Fine Tune",
            juce::NormalisableRange<float>(-50.0f, 50.0f, 0.1f),
            init.osc[static_cast<size_t>(o)].fineCents,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                [](float v, int) { return (v > 0.05f ? "+" : "") + juce::String(v, 1) + " ct"; })));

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
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(v) + "x"; })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{pid::kOscFreePhase, 1}, "Osc Free Phase", init.freePhase));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kOscCharacter, 1}, "Engine Character", 0, 1, init.characterMode,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return (v == 0) ? juce::String("2004 Vintage") : juce::String("Modern HQ"); })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kVoiceMode, 1}, "Voice Mode", 0, 2, init.voiceMode,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) {
                if (v == 1) return juce::String("Mono");
                if (v == 2) return juce::String("Legato");
                return juce::String("Poly");
            })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kGlideTime, 1}, "Glide Time",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.glideTime, pctAttr()));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGlideOffset, 1}, "Glide Offset", 0, 12, init.glideOffset,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(v) + " st"; })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kMaxPoly, 1}, "Max Polyphony", 1, 32, init.maxPolyphony,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(v) + "v"; })));

    grpOsc->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kBendRange, 1}, "Pitch Bend Range", 1, 24, init.bendRange,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return "+/-" + juce::String(v) + " st"; })));
    layout.add(std::move(grpOsc));

    // 2. Multimode ZDF Filter
    auto grpFlt = std::make_unique<juce::AudioProcessorParameterGroup>("grp_flt", "Multimode Filter", "|");
    grpFlt->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kFltType, 1}, "Filter Type", 0, vanguard::kNumFilterTypes - 1, init.filter.type,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::filterTypeName(v)); })));

    juce::NormalisableRange<float> cutRange(20.0f, 20000.0f, 0.1f, 0.28f);
    grpFlt->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kFltCutoff, 1}, "Filter Cutoff", cutRange, init.filter.cutoffHz,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            if (v >= 1000.0f)
                return juce::String(v * 0.001f, 2) + " kHz";
            return juce::String(juce::roundToInt(v)) + " Hz";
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
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1A, 1}, "Env 1 Attack", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.attack, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1D, 1}, "Env 1 Decay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.decay, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1S, 1}, "Env 1 Sustain", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.sustain, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1R, 1}, "Env 1 Release", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.release, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Vel, 1}, "Env 1 Velocity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env1.velSens, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Cutoff, 1}, "Env 1 -> Cutoff", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toCutoff, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Pitch, 1}, "Env 1 -> Pitch", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toPitch, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv1Pwm, 1}, "Env 1 -> PWM", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env1.toPwm, bipAttr()));

    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2A, 1}, "Env 2 Attack", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.attack, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2D, 1}, "Env 2 Decay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.decay, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2S, 1}, "Env 2 Sustain", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.sustain, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2R, 1}, "Env 2 Release", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.env2.release, pctAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Pitch, 1}, "Env 2 -> Pitch", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toPitch, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Pwm, 1}, "Env 2 -> PWM", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toPwm, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Cutoff, 1}, "Env 2 -> Cutoff", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toCutoff, bipAttr()));
    grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kEnv2Reso, 1}, "Env 2 -> Resonance", juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), init.env2.toReso, bipAttr()));

    for (int l = 0; l < 3; ++l) {
        const juce::String pfx = "LFO " + juce::String(l + 1) + " ";
        grpMod->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kLfoWave[l], 1}, pfx + "Waveform", 0, 4, init.lfo[static_cast<size_t>(l)].wave,
            juce::AudioParameterIntAttributes().withStringFromValueFunction(
                [](int v, int) { return juce::String(vanguard::lfoWaveName(v)); })));

        grpMod->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{pid::kLfoRate[l], 1}, pfx + "Rate",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.lfo[static_cast<size_t>(l)].rate,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                const float hz = 0.05f * std::pow(1200.0f, std::clamp(v, 0.0f, 1.0f));
                return juce::String(hz, hz < 10.0f ? 2 : 1) + " Hz";
            })));

        grpMod->addChild(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{pid::kLfoSync[l], 1}, pfx + "Sync", 0, 13, init.lfo[static_cast<size_t>(l)].syncDiv,
            juce::AudioParameterIntAttributes().withStringFromValueFunction(
                [](int v, int) { return juce::String(vanguard::syncDivName(v)); })));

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
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::arpModeName(v)); })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kArpOctaves, 1}, "Arp Octaves", 1, 5, init.arp.octaves,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(v) + " Oct"; })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kArpSync, 1}, "Arp Sync Rate", 1, 13, init.arp.syncDiv,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::syncDivName(v)); })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kArpGate, 1}, "Arp Gate Length",
        juce::NormalisableRange<float>(0.25f, 1.0f, 0.01f), init.arp.gate, pctAttr()));

    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kGateOn, 1}, "Trancegate On", init.gate.on));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateSpeed, 1}, "Trancegate Speed", 0, 3, init.gate.speedDiv,
        juce::AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) {
            static constexpr const char *kSpd[4] = {"1/8", "1/16", "1/16T", "1/32"};
            return juce::String(kSpd[std::clamp(v, 0, 3)]);
        })));
    grpPerf->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kGateStereo, 1}, "Trancegate Stereo L/R", init.gate.stereo));
    grpPerf->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kGateSteps, 1}, "Trancegate Length", 0, 1, 0,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return (v == 0) ? juce::String("16 Steps") : juce::String("32 Steps"); })));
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
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            const int p = juce::roundToInt((v - 0.5f) * 200.0f);
            if (p == 0) return juce::String("C");
            return (p < 0) ? (juce::String(-p) + "L") : (juce::String(p) + "R");
        })));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpSpread, 1}, "Stereo Spread", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.spread, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kAmpVel, 1}, "Amp Velocity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.amp.velSens, pctAttr()));

    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kDlyOn, 1}, "Delay On", init.delay.on));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyMode, 1}, "Delay Mode", 0, 3, init.delay.mode,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::delayModeName(v)); })));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyLeft, 1}, "Delay Left Sync", 1, 13, init.delay.leftSync,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::syncDivName(v)); })));
    grpFx->addChild(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{pid::kDlyRight, 1}, "Delay Right Sync", 1, 13, init.delay.rightSync,
        juce::AudioParameterIntAttributes().withStringFromValueFunction(
            [](int v, int) { return juce::String(vanguard::syncDivName(v)); })));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyFb, 1}, "Delay Feedback", juce::NormalisableRange<float>(0.0f, 0.92f, 0.001f), init.delay.feedback, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyWiden, 1}, "Delay Widen", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.widen, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyDamp, 1}, "Delay Damping", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.damp, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kDlyMix, 1}, "Delay Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.delay.mix, pctAttr()));

    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kRevOn, 1}, "Reverb On", init.reverb.on));
    grpFx->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{pid::kRevLush, 1}, "Reverb Lush Hall", init.reverb.lushHall));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevPreDelay, 1}, "Reverb Pre-Delay", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.preDelay, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevSize, 1}, "Reverb Room Size", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.roomSize, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevDamp, 1}, "Reverb Damping", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.damp, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevWidth, 1}, "Reverb Stereo Width", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.width, pctAttr()));
    grpFx->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{pid::kRevMix, 1}, "Reverb Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), init.reverb.mix, pctAttr()));
    layout.add(std::move(grpFx));

    // 6. Built-in Analog Unison (suite-standard group)
    layout.add(suite::createAnalogUnisonParamGroup());

    // 7. Master & Macros
    auto grpMaster = std::make_unique<juce::AudioProcessorParameterGroup>("grp_master", "Master & Macros", "|");
    grpMaster->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{pid::kMasterVolDb, 1}, "Master Volume",
        juce::NormalisableRange<float>(-36.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float v, int) { return juce::String(v, 1) + " dB"; })));
    for (int m = 0; m < 8; ++m) {
        grpMaster->addChild(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{macroParamId(m), 1}, "Macro " + juce::String(m + 1),
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f, pctAttr()));
    }
    layout.add(std::move(grpMaster));

    return layout;
}

} // namespace vanguard_plugin
