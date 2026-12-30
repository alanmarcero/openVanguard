/* SPDX-License-Identifier: MPL-2.0 */
#include "ui/VanguardPanel.h"

#include <algorithm>
#include <cmath>

namespace vanguard_ui
{

namespace
{

juce::StringArray buildWaveList()
{
    juce::StringArray items;
    for (int i = 0; i < vanguard::kNumTotalWaves; ++i)
        items.add(juce::String(i).paddedLeft('0', 2) + " " + vanguard::waveformName(i));
    return items;
}

juce::StringArray buildFilterList()
{
    juce::StringArray items;
    for (int i = 0; i < vanguard::kNumFilterTypes; ++i)
        items.add(juce::String(i + 1).paddedLeft('0', 2) + " " + vanguard::filterTypeName(i));
    return items;
}

juce::StringArray buildSyncList(bool includeFree)
{
    juce::StringArray items;
    for (int i = includeFree ? 0 : 1; i < 14; ++i)
        items.add(vanguard::syncDivName(i));
    return items;
}

} // namespace

VanguardPanel::VanguardPanel(vanguard_plugin::OpenVanguardProcessor &proc, ControlInteractionHooks hooks)
    : proc_(proc),
      hooks_(std::move(hooks)),
      keyboardVisible_(proc.isKeyboardVisible())
{
    setOpaque(true);
    setLookAndFeel(&laf_);

    auto makeKnob = [this](const juce::String &id, const juce::String &lbl, const juce::String &tip,
                           bool bipolar = false, bool hero = false) {
        auto k = std::make_unique<RackKnob>(proc_, id, lbl, tip, hooks_, bipolar, hero);
        addAndMakeVisible(*k);
        allKnobs_.push_back(k.get());
        return k;
    };

    auto makeToggle = [this](const juce::String &id, const juce::String &lbl, const juce::String &tip,
                             bool danger = false) {
        auto b = std::make_unique<RackToggle>(proc_, id, lbl, tip, hooks_, danger);
        addAndMakeVisible(*b);
        allToggles_.push_back(b.get());
        return b;
    };

    auto makeCombo = [this](const juce::String &id, const juce::StringArray &items,
                            const juce::String &tip, int offset = 0) {
        auto c = std::make_unique<RackCombo>(proc_, id, items, tip, hooks_, offset);
        c->setLookAndFeel(&laf_);
        addAndMakeVisible(*c);
        allCombos_.push_back(c.get());
        return c;
    };

    // --- Row 0: Character Pills, Glass OLED Display, Analog Unison Module ---
    charVintageBtn_ = makeToggle({}, "2004 VINTAGE", "Engine Character: 2004 Vintage crisp wavetable grit");
    charModernBtn_ = makeToggle({}, "MODERN HQ", "Engine Character: Modern HQ bandlimited anti-aliased synthesis");
    charVintageBtn_->setContextMenuParamId(vanguard_plugin::pid::kOscCharacter);
    charModernBtn_->setContextMenuParamId(vanguard_plugin::pid::kOscCharacter);
    charVintageBtn_->onClick = [this]() { setCharacterMode(0); };
    charModernBtn_->onClick = [this]() { setCharacterMode(1); };

    oled_ = std::make_unique<OledDisplayBay>(proc_, hooks_);
    addAndMakeVisible(*oled_);

    suite::AnalogUnisonStrip::Theme uniTheme;
    uniTheme.layout = suite::AnalogUnisonStrip::LayoutKind::CompactBox;
    uniTheme.controlKind = suite::AnalogUnisonStrip::ControlKind::RotaryKnob;
    uniTheme.drawWell = true;
    uniTheme.roundLed = true;
    uniTheme.cornerRadius = 5.0f;
    uniTheme.wellTop = pal::kCardCobaltTop;
    uniTheme.wellBot = pal::kCardCobaltBot;
    uniTheme.wellBorder = pal::kCardBorder;
    uniTheme.ruleCol = pal::kCyan;
    uniTheme.headerInk = pal::kInk;
    uniTheme.labelInk = pal::kInkMuted;
    uniTheme.valueInk = pal::kCyanBright;
    uniTheme.btnOffTop = juce::Colour(0xff263142);
    uniTheme.btnOffBot = juce::Colour(0xff171f2b);
    uniTheme.btnOnTop = juce::Colour(0xff157094);
    uniTheme.btnOnBot = juce::Colour(0xff0d4760);
    uniTheme.analogOnTop = juce::Colour(0xff215994);
    uniTheme.analogOnBot = juce::Colour(0xff143862);
    uniTheme.ledOff = juce::Colour(0xff0b222c);
    uniTheme.ledOn = pal::kCyan;
    uniTheme.ledCore = pal::kCyanBright;
    uniTheme.trackFill = pal::kCyan;
    uniTheme.capTop = juce::Colour(0xff344056);
    uniTheme.capBot = juce::Colour(0xff18202c);
    uniTheme.capAccent = pal::kCyanBright;

    unisonStrip_ = std::make_unique<suite::AnalogUnisonStrip>(proc_.apvts(), uniTheme);
    unisonStrip_->fontProvider = [](float h, bool mono) {
        return VanguardFonts::make(mono ? VanguardFonts::mono() : VanguardFonts::headerCond(), h);
    };
    unisonStrip_->onParamContextMenu = [this](const juce::String &id, juce::Component &, const juce::MouseEvent &e) {
        if (hooks_.onContextMenu)
            hooks_.onContextMenu(id, e.getScreenPosition());
    };
    unisonStrip_->onParamGroupMenu = [this](const std::vector<juce::String> &ids) {
        if (!ids.empty())
            proc_.midiCc().showMenu(ids, *unisonStrip_);
    };
    unisonStrip_->onUndoCheckpoint = [this](const char *lbl) {
        if (hooks_.onUndoPush)
            hooks_.onUndoPush(lbl);
    };
    addAndMakeVisible(*unisonStrip_);

    // --- Row 1: 3 Oscillators + Osc Global + Multimode Filter ---
    const auto waveItems = buildWaveList();
    for (int o = 0; o < 3; ++o) {
        const juce::String n = juce::String(o + 1);
        auto &ui = oscUi_[static_cast<size_t>(o)];
        ui.muteBtn = makeToggle(vanguard_plugin::pid::kOscMute[o], "MUTE",
                                "Mute Oscillator " + n + " output", true);
        ui.waveCombo = makeCombo(vanguard_plugin::pid::kOscWave[o], waveItems,
                                 "Oscillator " + n + " Waveform (42 classic & modern trance waveforms)");
        ui.waveIcon = std::make_unique<MiniWavePreview>(proc_, o, hooks_);
        addAndMakeVisible(*ui.waveIcon);
        ui.semiKnob = makeKnob(vanguard_plugin::pid::kOscSemi[o], "SEMI",
                               "Oscillator " + n + " Coarse Pitch (-36 to +36 semitones)", true);
        ui.fineKnob = makeKnob(vanguard_plugin::pid::kOscFine[o], "FINE",
                               "Oscillator " + n + " Fine Detune (-50 to +50 cents)", true);
        ui.pwKnob = makeKnob(vanguard_plugin::pid::kOscPw[o], "PW",
                             "Oscillator " + n + " Pulse Width / Symmetry / Morph index");
        ui.levelKnob = makeKnob(vanguard_plugin::pid::kOscLevel[o], "LEVEL",
                                "Oscillator " + n + " Mix Level");
    }

    freePhaseBtn_ = makeToggle(vanguard_plugin::pid::kOscFreePhase, "FREE PH",
                               "Free-running analog oscillator phase vs key-synced attack phase");
    fatnessKnob_ = makeKnob(vanguard_plugin::pid::kOscFatness, "FATNESS",
                            "In-oscillator stereo sub-oscillator detune & stereo width");
    vcsKnob_ = makeKnob(vanguard_plugin::pid::kOscVcs, "VCS",
                        "Sub-oscillators per active oscillator (1x to 10x stereo unison stack)");
    maxPolyKnob_ = makeKnob(vanguard_plugin::pid::kMaxPoly, "POLY",
                            "Maximum Polyphony Voices (1 to 32 voices)");
    glideKnob_ = makeKnob(vanguard_plugin::pid::kGlideTime, "GLIDE",
                          "Portamento pitch glide time between consecutive notes");
    glideOfsKnob_ = makeKnob(vanguard_plugin::pid::kGlideOffset, "GLD OFS",
                             "Starting semitone glide interval offset (0 to 12 semitones)");
    bendRangeKnob_ = makeKnob(vanguard_plugin::pid::kBendRange, "BEND",
                              "MIDI Pitch Bend Wheel Range (+/-1 to +/-24 semitones)");
    voiceModeCombo_ = makeCombo(vanguard_plugin::pid::kVoiceMode, {"Polyphonic", "Mono Retrig", "Mono Legato"},
                                "Voice Allocation Mode (32-voice Poly, Mono Retrig, or Mono Legato)");

    fltTypeCombo_ = makeCombo(vanguard_plugin::pid::kFltType, buildFilterList(),
                              "27-Mode Zero-Delay-Feedback Resonant Filter Topology");
    fltCutoffKnob_ = makeKnob(vanguard_plugin::pid::kFltCutoff, "CUTOFF",
                              "Filter Cutoff Frequency (20 Hz to 20 kHz)", false, true);
    fltResoKnob_ = makeKnob(vanguard_plugin::pid::kFltReso, "RESONANCE",
                            "Filter Resonance / Q Peak Emphasis", false, true);
    fltKeytrackKnob_ = makeKnob(vanguard_plugin::pid::kFltKeytrack, "KEYTRACK",
                                "Filter Cutoff MIDI Note Keytracking (0% to 100%)");
    fltDriveKnob_ = makeKnob(vanguard_plugin::pid::kFltDrive, "DRIVE",
                             "Pre-Filter Asymmetric Analog Input Saturation");

    // --- Row 2: ENV 1, ENV 2, LFO 1/2/3 ---
    env1Knobs_[0] = makeKnob(vanguard_plugin::pid::kEnv1A, "ATTACK", "Env 1 (Amp) Attack Time");
    env1Knobs_[1] = makeKnob(vanguard_plugin::pid::kEnv1D, "DECAY", "Env 1 (Amp) Decay Time");
    env1Knobs_[2] = makeKnob(vanguard_plugin::pid::kEnv1S, "SUSTAIN", "Env 1 (Amp) Sustain Level");
    env1Knobs_[3] = makeKnob(vanguard_plugin::pid::kEnv1R, "RELEASE", "Env 1 (Amp) Release Time");
    env1Knobs_[4] = makeKnob(vanguard_plugin::pid::kEnv1Vel, "VEL", "Env 1 MIDI Velocity Sensitivity");
    env1Knobs_[5] = makeKnob(vanguard_plugin::pid::kEnv1Cutoff, "CUTOFF", "Env 1 Bipolar Filter Cutoff Modulation Depth", true);
    env1Knobs_[6] = makeKnob(vanguard_plugin::pid::kEnv1Pitch, "PITCH", "Env 1 Bipolar Oscillator Pitch Modulation Depth", true);
    env1Knobs_[7] = makeKnob(vanguard_plugin::pid::kEnv1Pwm, "PWM", "Env 1 Bipolar Pulse Width Modulation Depth", true);

    env2Knobs_[0] = makeKnob(vanguard_plugin::pid::kEnv2A, "ATTACK", "Env 2 (Mod) Attack Time");
    env2Knobs_[1] = makeKnob(vanguard_plugin::pid::kEnv2D, "DECAY", "Env 2 (Mod) Decay Time");
    env2Knobs_[2] = makeKnob(vanguard_plugin::pid::kEnv2S, "SUSTAIN", "Env 2 (Mod) Sustain Level");
    env2Knobs_[3] = makeKnob(vanguard_plugin::pid::kEnv2R, "RELEASE", "Env 2 (Mod) Release Time");
    env2Knobs_[4] = makeKnob(vanguard_plugin::pid::kEnv2Pitch, "PITCH", "Env 2 Bipolar Oscillator Pitch Modulation Depth", true);
    env2Knobs_[5] = makeKnob(vanguard_plugin::pid::kEnv2Pwm, "PWM", "Env 2 Bipolar Pulse Width Modulation Depth", true);
    env2Knobs_[6] = makeKnob(vanguard_plugin::pid::kEnv2Cutoff, "CUTOFF", "Env 2 Bipolar Filter Cutoff Modulation Depth", true);
    env2Knobs_[7] = makeKnob(vanguard_plugin::pid::kEnv2Reso, "RESO", "Env 2 Bipolar Filter Resonance Modulation Depth", true);

    for (int l = 0; l < 3; ++l) {
        const juce::String ln = juce::String(l + 1);
        lfoTabBtns_[static_cast<size_t>(l)] = makeToggle({}, "LFO " + ln,
                                                         "Select LFO " + ln + " controls (modulates Osc " + ln + " Pitch/PWM & Filter Cutoff)");
        lfoTabBtns_[static_cast<size_t>(l)]->onClick = [this, l]() { selectLfoTab(l); };
    }

    lfoWaveCombo_ = makeCombo(vanguard_plugin::pid::kLfoWave[0], {"Sine", "Triangle", "Saw", "Square", "S&H"},
                              "LFO Waveform Shape");
    lfoSyncCombo_ = makeCombo(vanguard_plugin::pid::kLfoSync[0], buildSyncList(true),
                              "LFO Tempo Sync Division (or Free Hz)");
    lfoRetrigBtn_ = makeToggle(vanguard_plugin::pid::kLfoRetrig[0], "RETRIG",
                               "Reset LFO phase on every new MIDI note");
    lfoRateKnob_ = makeKnob(vanguard_plugin::pid::kLfoRate[0], "RATE", "LFO Free-Running Rate (0.05 Hz to 60 Hz)");
    lfoPitchKnob_ = makeKnob(vanguard_plugin::pid::kLfoPitch[0], "PITCH", "LFO Bipolar Oscillator Pitch / Vibrato Depth", true);
    lfoPwmKnob_ = makeKnob(vanguard_plugin::pid::kLfoPwm[0], "PWM", "LFO Bipolar Oscillator Pulse Width Depth", true);
    lfoCutoffKnob_ = makeKnob(vanguard_plugin::pid::kLfoCutoff[0], "CUTOFF", "LFO Bipolar Filter Cutoff Wobble Depth", true);

    // --- Row 3: Stereo Trancegate + Arpeggiator + Amp / Delay / Reverb ---
    gateOnBtn_ = makeToggle(vanguard_plugin::pid::kGateOn, "ON", "Enable 16/32-Step Rhythmic Audio Trancegate");
    gateStereoBtn_ = makeToggle(vanguard_plugin::pid::kGateStereo, "STEREO",
                                "Toggle Stereo Independent L/R Step Masks vs Mono Linked Gate");
    gateSpeedCombo_ = makeCombo(vanguard_plugin::pid::kGateSpeed, {"1/8", "1/16", "1/16T", "1/32"},
                                "Trancegate Tempo-Synced Step Division");
    gatePageBtn_ = makeToggle({}, "1-16", "Switch Trancegate Step Editor Page between Steps 1-16 and Steps 17-32 (auto-enables 32 Steps)");
    gatePageBtn_->onClick = [this]() {
        const int next = 1 - gateMatrix_->page();
        if (next == 1) {
            if (auto *pSteps = proc_.apvts().getParameter(vanguard_plugin::pid::kGateSteps)) {
                if (pSteps->getValue() < 0.5f && !proc_.midiCc().isLocked(vanguard_plugin::pid::kGateSteps)) {
                    pSteps->beginChangeGesture();
                    pSteps->setValueNotifyingHost(1.0f);
                    pSteps->endChangeGesture();
                }
            }
        }
        gateMatrix_->setPage(next);
        gatePageBtn_->setButtonText(next == 0 ? "1-16" : "17-32");
        gatePageBtn_->setToggleState(next == 1, juce::dontSendNotification);
    };

    static constexpr const char *kMacLbls[5] = {"ALL", "CLR", "INV", "ALT", "RND"};
    static constexpr const char *kMacTips[5] = {
        "Enable all 16 Trancegate L/R steps",
        "Clear all 16 Trancegate L/R steps",
        "Invert active Trancegate L/R step pattern",
        "Load classic ping-pong offbeat Trancegate pattern",
        "Generate musical randomized stereo Trancegate pattern"
    };
    for (int m = 0; m < 5; ++m) {
        gateMacroBtns_[static_cast<size_t>(m)] = makeToggle({}, kMacLbls[m], kMacTips[m]);
        gateMacroBtns_[static_cast<size_t>(m)]->onClick = [this, m]() { gateMatrix_->applyPatternOperation(m); };
    }

    gateMatrix_ = std::make_unique<TrancegateMatrix>(proc_, hooks_);
    addAndMakeVisible(*gateMatrix_);

    gateStepsCombo_ = makeCombo(vanguard_plugin::pid::kGateSteps, {"16 Steps", "32 Steps"},
                                "Trancegate Loop Length (16 steps or 32 steps)");
    gateContourKnob_ = makeKnob(vanguard_plugin::pid::kGateContour, "CONTOUR",
                                "De-clicked exponential step attack & release envelope contour");
    gateMixKnob_ = makeKnob(vanguard_plugin::pid::kGateMix, "MIX",
                            "Trancegate Dry / Gated Rhythmic Depth");
    gateWetKnob_ = makeKnob(vanguard_plugin::pid::kGateWet, "WET LVL",
                            "Trancegate Gated Output Gain Trim");
    gateVelKnob_ = makeKnob(vanguard_plugin::pid::kGateVel, "VEL SENS",
                            "Trancegate MIDI Velocity Depth Scaling");

    arpOnBtn_ = makeToggle(vanguard_plugin::pid::kArpOn, "ON", "Enable 5-Mode Tempo-Synced Arpeggiator");
    arpHoldBtn_ = makeToggle(vanguard_plugin::pid::kArpHold, "HOLD", "Latch held Arpeggiator notes after releasing keys");
    arpModeCombo_ = makeCombo(vanguard_plugin::pid::kArpMode, {"Up", "Down", "Up / Down", "Random", "Ordered"},
                              "Arpeggiator Step Direction Mode");
    arpSyncCombo_ = makeCombo(vanguard_plugin::pid::kArpSync, buildSyncList(false),
                              "Arpeggiator Tempo-Synced Note Division", 1);
    arpOctKnob_ = makeKnob(vanguard_plugin::pid::kArpOctaves, "OCTAVES", "Arpeggiator Octave Span (1 to 5 octaves)");
    arpGateKnob_ = makeKnob(vanguard_plugin::pid::kArpGate, "GATE", "Arpeggiator Step Note Duration (25% to 100%)");

    ampDriveKnob_ = makeKnob(vanguard_plugin::pid::kAmpDrive, "DRIVE", "Warm Asymmetric Post-VCA Tube/Transistor Drive");
    ampVolKnob_ = makeKnob(vanguard_plugin::pid::kAmpVol, "LEVEL", "Patch Voice Amp Output Trim Level");
    ampPanKnob_ = makeKnob(vanguard_plugin::pid::kAmpPan, "PAN", "Patch Voice Stereo Pan Balance (100L..C..100R)", true);
    ampSpreadKnob_ = makeKnob(vanguard_plugin::pid::kAmpSpread, "SPREAD", "Mid/Side Stereo Imaging Width");

    dlyOnBtn_ = makeToggle(vanguard_plugin::pid::kDlyOn, "DELAY", "Enable 4-Mode Tempo-Synced Stereo Delay");
    dlyModeCombo_ = makeCombo(vanguard_plugin::pid::kDlyMode, {"Mono", "Stereo", "Ping-Pong", "Widen"},
                              "Stereo Delay Routing Topology");
    dlyLeftKnob_ = makeKnob(vanguard_plugin::pid::kDlyLeft, "L SYNC", "Left Delay Channel Tempo Sync Division");
    dlyRightKnob_ = makeKnob(vanguard_plugin::pid::kDlyRight, "R SYNC", "Right Delay Channel Tempo Sync Division");
    dlyFbKnob_ = makeKnob(vanguard_plugin::pid::kDlyFb, "FEEDBK", "HP/LP-Damped Stereo Delay Feedback");
    dlyDampKnob_ = makeKnob(vanguard_plugin::pid::kDlyDamp, "DAMP", "Stereo Delay Feedback High-Frequency Damping");
    dlyWidenKnob_ = makeKnob(vanguard_plugin::pid::kDlyWiden, "WIDEN", "Stereo Delay Cross-Feed & Haas Width");
    dlyMixKnob_ = makeKnob(vanguard_plugin::pid::kDlyMix, "MIX", "Stereo Delay Wet / Dry Mix");

    revOnBtn_ = makeToggle(vanguard_plugin::pid::kRevOn, "REVERB", "Enable Stereo Trance Hall Reverb");
    revLushBtn_ = makeToggle(vanguard_plugin::pid::kRevLush, "LUSH", "Switch Lush Modulated Hall vs Classic 2004 Reverb");
    revPreDelayKnob_ = makeKnob(vanguard_plugin::pid::kRevPreDelay, "PRE-DLY", "Reverb Pre-Delay Time (0 to 110 ms)");
    revSizeKnob_ = makeKnob(vanguard_plugin::pid::kRevSize, "SIZE", "Reverb Hall Room Size & Decay Time");
    revDampKnob_ = makeKnob(vanguard_plugin::pid::kRevDamp, "DAMP", "Reverb High-Frequency Damping");
    revWidthKnob_ = makeKnob(vanguard_plugin::pid::kRevWidth, "WIDTH", "Reverb Stereo M/S Width");
    revMixKnob_ = makeKnob(vanguard_plugin::pid::kRevMix, "MIX", "Reverb Wet / Dry Mix");

    // --- Row 4: Collapsible Performance Deck ---
    pitchWheel_ = std::make_unique<PerformanceWheel>(proc_, true);
    modWheel_ = std::make_unique<PerformanceWheel>(proc_, false);
    keybed_ = std::make_unique<VanguardKeybed>(proc_);
    addAndMakeVisible(*pitchWheel_);
    addAndMakeVisible(*modWheel_);
    addAndMakeVisible(*keybed_);

    selectLfoTab(0);
    setKeyboardVisible(keyboardVisible_);
    syncAllControls(proc_.readTelemetry());
}

VanguardPanel::~VanguardPanel()
{
    for (auto *c : allCombos_)
        c->setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void VanguardPanel::selectLfoTab(int lfoIndex)
{
    activeLfoTab_ = std::clamp(lfoIndex, 0, 2);
    for (int i = 0; i < 3; ++i)
        lfoTabBtns_[static_cast<size_t>(i)]->setToggleState(i == activeLfoTab_, juce::dontSendNotification);

    const juce::String ln = juce::String(activeLfoTab_ + 1);
    lfoWaveCombo_->bindParam(vanguard_plugin::pid::kLfoWave[activeLfoTab_], "LFO " + ln + " Waveform Shape");
    lfoSyncCombo_->bindParam(vanguard_plugin::pid::kLfoSync[activeLfoTab_], "LFO " + ln + " Tempo Sync Division");
    lfoRetrigBtn_->bindParam(vanguard_plugin::pid::kLfoRetrig[activeLfoTab_], "LFO " + ln + " Note-On Phase Retrig");
    lfoRateKnob_->bindParam(vanguard_plugin::pid::kLfoRate[activeLfoTab_], "LFO " + ln + " Free Rate (0.05 to 60 Hz)");
    lfoPitchKnob_->bindParam(vanguard_plugin::pid::kLfoPitch[activeLfoTab_], "LFO " + ln + " -> Osc " + ln + " Pitch Depth");
    lfoPwmKnob_->bindParam(vanguard_plugin::pid::kLfoPwm[activeLfoTab_], "LFO " + ln + " -> Osc " + ln + " PWM Depth");
    lfoCutoffKnob_->bindParam(vanguard_plugin::pid::kLfoCutoff[activeLfoTab_], "LFO " + ln + " -> Filter Cutoff Depth");
}

void VanguardPanel::setCharacterMode(int mode)
{
    const int clamped = std::clamp(mode, 0, 1);
    if (!proc_.midiCc().isLocked(vanguard_plugin::pid::kOscCharacter)) {
        if (auto *p = proc_.apvts().getParameter(vanguard_plugin::pid::kOscCharacter)) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(clamped)));
            p->endChangeGesture();
            if (hooks_.onUndoPush)
                hooks_.onUndoPush("character");
        }
    }
    charVintageBtn_->setToggleState(clamped == 0, juce::dontSendNotification);
    charModernBtn_->setToggleState(clamped == 1, juce::dontSendNotification);
}

void VanguardPanel::setKeyboardVisible(bool visible)
{
    keyboardVisible_ = visible;
    if (!keyboardVisible_)
        releasePerformanceInputs();
    pitchWheel_->setVisible(keyboardVisible_);
    modWheel_->setVisible(keyboardVisible_);
    keybed_->setVisible(keyboardVisible_);
    chassisCache_ = juce::Image();
    resized();
    repaint();
}

void VanguardPanel::setScrollWheelEnabled(bool enabled)
{
    for (auto *k : allKnobs_)
        k->setScrollWheelEnabled(enabled);
    if (unisonStrip_ != nullptr)
        unisonStrip_->setScrollWheelEnabled(enabled);
}

void VanguardPanel::releasePerformanceInputs()
{
    if (pitchWheel_ != nullptr)
        pitchWheel_->releaseInput();
    if (keybed_ != nullptr)
        keybed_->releaseMouseNote();
}

void VanguardPanel::syncAllControls(const vanguard_plugin::UiTelemetrySnapshot &tele)
{
    for (auto *k : allKnobs_)
        k->syncFromParam();
    for (auto *b : allToggles_)
        b->syncFromParam();
    for (auto *c : allCombos_)
        c->syncFromParam();

    const auto patch = proc_.snapshotCurrentPatchFromApvts();
    charVintageBtn_->setToggleState(patch.characterMode == 0, juce::dontSendNotification);
    charModernBtn_->setToggleState(patch.characterMode == 1, juce::dontSendNotification);
    for (int i = 0; i < 3; ++i) {
        lfoTabBtns_[static_cast<size_t>(i)]->setToggleState(i == activeLfoTab_, juce::dontSendNotification);
        oscUi_[static_cast<size_t>(i)].waveIcon->refreshWave();
    }

    if (unisonStrip_ != nullptr)
        unisonStrip_->syncFromProcessor();
    if (oled_ != nullptr)
        oled_->refreshDisplay(tele);
    if (gateMatrix_ != nullptr) {
        if (patch.gate.numSteps < 32 && gateMatrix_->page() == 1) {
            gateMatrix_->setPage(0);
            gatePageBtn_->setButtonText("1-16");
            gatePageBtn_->setToggleState(false, juce::dontSendNotification);
        }
        gateMatrix_->syncFromProcessor(tele.engine.gateStep, patch.gate.on);
    }

    if (keyboardVisible_) {
        pitchWheel_->syncFromTelemetry(tele.pitchBend14, tele.modWheel7);
        modWheel_->syncFromTelemetry(tele.pitchBend14, tele.modWheel7);
        keybed_->syncHeldMask(tele.heldNotesLo, tele.heldNotesHi, tele.engine.arpActiveNote);
    }
}

void VanguardPanel::drawRackBolt(juce::Graphics &g, float cx, float cy)
{
    g.setColour(juce::Colour(0xff0b0e14));
    g.fillEllipse(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);
    juce::ColourGradient bg(juce::Colour(0xff526078), cx - 4.0f, cy - 4.0f,
                            juce::Colour(0xff202733), cx + 4.0f, cy + 4.0f, false);
    g.setGradientFill(bg);
    g.fillEllipse(cx - 4.2f, cy - 4.2f, 8.4f, 8.4f);
    g.setColour(juce::Colour(0xff10141c));
    g.fillEllipse(cx - 1.8f, cy - 1.8f, 3.6f, 3.6f);
}

void VanguardPanel::drawCard(juce::Graphics &g, juce::Rectangle<float> r, const juce::String &title,
                             bool cobaltHero, float headerRightTrim)
{
    g.setColour(juce::Colour(0x70000000));
    g.fillRoundedRectangle(r.translated(0.0f, 1.5f), 5.0f);

    juce::ColourGradient cg(cobaltHero ? pal::kCardCobaltTop : pal::kCardTop, r.getX(), r.getY(),
                            cobaltHero ? pal::kCardCobaltBot : pal::kCardBot, r.getX(), r.getBottom(), false);
    g.setGradientFill(cg);
    g.fillRoundedRectangle(r, 5.0f);

    // Header band
    const auto hdr = r.withHeight(24.0f);
    g.setColour(pal::kHeaderBar.withAlpha(0.88f));
    g.fillRoundedRectangle(hdr, 5.0f);
    g.fillRect(hdr.withTop(hdr.getBottom() - 5.0f));

    // Glowing top cyan hairline on hero cards
    g.setColour(cobaltHero ? pal::kCyan.withAlpha(0.55f) : pal::kCardHiLine);
    g.drawLine(r.getX() + 6.0f, r.getY() + 0.8f, r.getRight() - 6.0f, r.getY() + 0.8f, 1.0f);

    g.setColour(cobaltHero ? pal::kCobaltIce.withAlpha(0.65f) : pal::kCardBorder);
    g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.0f);

    if (title.isNotEmpty()) {
        // Cyan section chevron dot
        g.setColour(cobaltHero ? pal::kCyan : pal::kCobaltIce);
        g.fillRoundedRectangle(r.getX() + 8.0f, r.getY() + 7.5f, 3.0f, 9.0f, 1.2f);

        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), 10.8f, 0.05f));
        g.setColour(pal::kInk);
        g.drawText(title,
                   juce::Rectangle<float>(r.getX() + 15.0f, r.getY() + 2.0f,
                                          std::max(30.0f, r.getWidth() - 22.0f - headerRightTrim), 20.0f),
                   juce::Justification::centredLeft, false);
    }
}

void VanguardPanel::buildChassisCache()
{
    const int h = currentLogicalHeight();
    chassisCache_ = juce::Image(juce::Image::ARGB, kLogicalW, h, true, juce::SoftwareImageType());
    juce::Graphics g(chassisCache_);

    // Brushed Titanium-Cobalt Chassis Base
    juce::ColourGradient base(pal::kChassisTop, 0.0f, 0.0f, pal::kChassisBot, 0.0f, static_cast<float>(h), false);
    base.addColour(0.45, pal::kChassisMid);
    g.setGradientFill(base);
    g.fillAll();

    // Subtle horizontal brushed-metal micro-striations
    for (int y = 0; y < h; y += 2) {
        const float a = ((y % 6) == 0) ? 0.022f : 0.010f;
        g.setColour(juce::Colours::white.withAlpha(a));
        g.fillRect(10, y, kLogicalW - 20, 1);
    }

    // Left & Right 10 px Anodized Rack Ears + Hex Bolts
    g.setColour(pal::kRackEar);
    g.fillRect(0, 0, 11, h);
    g.fillRect(kLogicalW - 11, 0, 11, h);
    g.setColour(pal::kCardBorder);
    g.drawVerticalLine(11, 0.0f, static_cast<float>(h));
    g.drawVerticalLine(kLogicalW - 12, 0.0f, static_cast<float>(h));

    for (float by : {34.0f, 215.0f, 410.0f, 602.0f}) {
        drawRackBolt(g, 5.5f, by);
        drawRackBolt(g, static_cast<float>(kLogicalW) - 5.5f, by);
    }
    if (keyboardVisible_) {
        drawRackBolt(g, 5.5f, 770.0f);
        drawRackBolt(g, static_cast<float>(kLogicalW) - 5.5f, 770.0f);
    }

    // --- Row 0: Brand Bay Card ---
    drawCard(g, {16.0f, 6.0f, 232.0f, 108.0f}, {}, true);
    {
        // Custom Geometric Double-V Emblem (zero brand names!)
        const float ex = 30.0f, ey = 20.0f;
        juce::Path outerV, innerV;
        outerV.startNewSubPath(ex, ey);
        outerV.lineTo(ex + 14.0f, ey + 34.0f);
        outerV.lineTo(ex + 28.0f, ey);
        outerV.lineTo(ex + 21.5f, ey);
        outerV.lineTo(ex + 14.0f, ey + 20.0f);
        outerV.lineTo(ex + 6.5f, ey);
        outerV.closeSubPath();

        innerV.startNewSubPath(ex + 8.5f, ey + 2.0f);
        innerV.lineTo(ex + 14.0f, ey + 15.0f);
        innerV.lineTo(ex + 19.5f, ey + 2.0f);
        innerV.closeSubPath();

        g.setColour(pal::kCyan.withAlpha(0.28f));
        g.strokePath(outerV, juce::PathStrokeType(3.5f));
        g.setColour(pal::kCyan);
        g.fillPath(outerV);
        g.setColour(pal::kCyanBright);
        g.fillPath(innerV);

        const auto brandFont = VanguardFonts::make(VanguardFonts::brandItalic(), 20.5f, 0.01f);
        g.setFont(brandFont);
        const float openW = juce::GlyphArrangement::getStringWidth(brandFont, "open");
        g.setColour(pal::kInk);
        g.drawText("open", 63, 17, 56, 24, juce::Justification::centredLeft, false);
        g.setColour(pal::kCyan);
        g.drawText("Valkyrie", static_cast<int>(std::lround(63.0f + openW + 0.5f)), 17, 136, 24,
                   juce::Justification::centredLeft, false);

        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), 8.8f, 0.08f));
        g.setColour(pal::kInkMuted);
        g.drawText("3-OSC STEREO TRANCEGATE SYNTH", 64, 42, 178, 13, juce::Justification::centredLeft, false);

        g.setFont(VanguardFonts::make(VanguardFonts::mono(), 7.8f));
        g.setColour(pal::kInkDim);
        g.drawText("CHARACTER ENGINE", 26, 63, 210, 12, juce::Justification::centred, false);
    }

    // --- Row 1 Cards ---
    drawCard(g, {16.0f,  120.0f, 216.0f, 198.0f}, "OSC 1", false, 58.0f);
    drawCard(g, {238.0f, 120.0f, 216.0f, 198.0f}, "OSC 2", false, 58.0f);
    drawCard(g, {460.0f, 120.0f, 216.0f, 198.0f}, "OSC 3", false, 58.0f);
    drawCard(g, {682.0f, 120.0f, 170.0f, 198.0f}, "OSC GLOBAL", false, 64.0f);
    drawCard(g, {858.0f, 120.0f, 306.0f, 198.0f}, "MULTIMODE ZDF FILTER", true);

    // --- Row 2 Cards ---
    drawCard(g, {16.0f,  324.0f, 372.0f, 170.0f}, "ENV 1 (AMP & MOD)");
    drawCard(g, {394.0f, 324.0f, 372.0f, 170.0f}, "ENV 2 (MODULATION)");
    drawCard(g, {772.0f, 324.0f, 392.0f, 170.0f}, "LFO MODULATION", false, 196.0f);

    // --- Row 3 Cards ---
    drawCard(g, {16.0f,  500.0f, 540.0f, 204.0f}, "STEREO TRANCEGATE", true, 386.0f);
    drawCard(g, {562.0f, 500.0f, 204.0f, 204.0f}, "ARPEGGIATOR", false, 96.0f);
    drawCard(g, {772.0f, 500.0f, 392.0f, 204.0f}, {});
    {
        // Internal sub-headers & dividers for AMP & STEREO | DELAY | REVERB inside FX Rack
        g.setColour(pal::kCardBorder);
        g.drawVerticalLine(876, 504.0f, 700.0f);
        g.drawVerticalLine(1020, 504.0f, 700.0f);
        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), 10.2f, 0.04f));
        g.setColour(pal::kInk);
        g.drawText("AMP & STEREO", 774, 503, 100, 20, juce::Justification::centred, false);
    }

    // --- Row 4 Performance Keybed Bezel ---
    if (keyboardVisible_) {
        drawCard(g, {16.0f, 710.0f, 1148.0f, 116.0f}, {});
    }
}

void VanguardPanel::paint(juce::Graphics &g)
{
    const int expectedH = currentLogicalHeight();
    if (!chassisCache_.isValid() || chassisCache_.getHeight() != expectedH)
        buildChassisCache();
    g.drawImageAt(chassisCache_, 0, 0);
}

void VanguardPanel::resized()
{
    // Row 0
    charVintageBtn_->setBounds(26, 78, 102, 24);
    charModernBtn_->setBounds(134, 78, 104, 24);
    oled_->setBounds(254, 6, 542, 108);
    unisonStrip_->setBounds(802, 6, 362, 108);

    // Row 1: OSC 1..3
    for (int o = 0; o < 3; ++o) {
        const int cx = 16 + o * 222;
        auto &ui = oscUi_[static_cast<size_t>(o)];
        ui.muteBtn->setBounds(cx + 158, 123, 48, 18);
        ui.waveCombo->setBounds(cx + 8, 150, 148, 23);
        ui.waveIcon->setBounds(cx + 160, 150, 48, 23);
        ui.semiKnob->setBounds(cx + 6,   180, 48, 130);
        ui.fineKnob->setBounds(cx + 57,  180, 48, 130);
        ui.pwKnob->setBounds(cx + 108,   180, 48, 130);
        ui.levelKnob->setBounds(cx + 159, 180, 48, 130);
    }

    // Row 1: OSC GLOBAL (3x2 grid + Voice Mode combo)
    freePhaseBtn_->setBounds(682 + 104, 123, 58, 18);
    fatnessKnob_->setBounds(688,  147, 50, 68);
    vcsKnob_->setBounds(742,      147, 50, 68);
    maxPolyKnob_->setBounds(796,  147, 50, 68);
    glideKnob_->setBounds(688,    219, 50, 68);
    glideOfsKnob_->setBounds(742, 219, 50, 68);
    bendRangeKnob_->setBounds(796, 219, 50, 68);
    voiceModeCombo_->setBounds(682 + 10, 291, 150, 21);

    // Row 1: MULTIMODE ZDF FILTER
    fltTypeCombo_->setBounds(858 + 10, 149, 286, 23);
    fltCutoffKnob_->setBounds(858 + 10,  176, 98, 134);
    fltResoKnob_->setBounds(858 + 112,   176, 98, 134);
    fltKeytrackKnob_->setBounds(858 + 216, 175, 80, 67);
    fltDriveKnob_->setBounds(858 + 216,    245, 80, 67);

    // Row 2: ENV 1 & ENV 2
    for (int k = 0; k < 4; ++k) {
        env1Knobs_[static_cast<size_t>(k)]->setBounds(16 + 6 + k * 91, 350, 86, 68);
        env1Knobs_[static_cast<size_t>(4 + k)]->setBounds(16 + 6 + k * 91, 421, 86, 68);

        env2Knobs_[static_cast<size_t>(k)]->setBounds(394 + 6 + k * 91, 350, 86, 68);
        env2Knobs_[static_cast<size_t>(4 + k)]->setBounds(394 + 6 + k * 91, 421, 86, 68);
    }

    // Row 2: LFO 1 / 2 / 3
    for (int l = 0; l < 3; ++l)
        lfoTabBtns_[static_cast<size_t>(l)]->setBounds(772 + 196 + l * 62, 327, 58, 18);
    lfoWaveCombo_->setBounds(772 + 10,  353, 132, 23);
    lfoSyncCombo_->setBounds(772 + 148, 353, 132, 23);
    lfoRetrigBtn_->setBounds(772 + 286, 353, 96,  23);
    lfoRateKnob_->setBounds(772 + 8,    383, 90, 104);
    lfoPitchKnob_->setBounds(772 + 103, 383, 90, 104);
    lfoPwmKnob_->setBounds(772 + 198,   383, 90, 104);
    lfoCutoffKnob_->setBounds(772 + 293, 383, 90, 104);

    // Row 3: STEREO TRANCEGATE
    gateOnBtn_->setBounds(168, 503, 38, 18);
    gateStereoBtn_->setBounds(210, 503, 54, 18);
    gateSpeedCombo_->setBounds(268, 503, 68, 18);
    gatePageBtn_->setBounds(340, 503, 44, 18);
    for (int m = 0; m < 5; ++m)
        gateMacroBtns_[static_cast<size_t>(m)]->setBounds(388 + m * 32, 503, 30, 18);

    gateMatrix_->setBounds(24, 528, 524, 92);
    gateStepsCombo_->setBounds(24, 650, 88, 22);
    gateContourKnob_->setBounds(118, 624, 102, 74);
    gateMixKnob_->setBounds(224,     624, 102, 74);
    gateWetKnob_->setBounds(330,     624, 102, 74);
    gateVelKnob_->setBounds(436,     624, 102, 74);

    // Row 3: ARPEGGIATOR
    arpOnBtn_->setBounds(670, 503, 40, 18);
    arpHoldBtn_->setBounds(714, 503, 44, 18);
    arpModeCombo_->setBounds(570, 530, 92, 23);
    arpSyncCombo_->setBounds(666, 530, 92, 23);
    arpOctKnob_->setBounds(576, 562, 84, 134);
    arpGateKnob_->setBounds(668, 562, 84, 134);

    // Row 3: AMP & STEREO / DELAY / REVERB
    ampDriveKnob_->setBounds(776,  528, 46, 80);
    ampVolKnob_->setBounds(826,    528, 46, 80);
    ampPanKnob_->setBounds(776,    614, 46, 80);
    ampSpreadKnob_->setBounds(826, 614, 46, 80);

    dlyOnBtn_->setBounds(882, 503, 52, 18);
    dlyModeCombo_->setBounds(938, 503, 76, 18);
    dlyLeftKnob_->setBounds(880,  528, 44, 80);
    dlyRightKnob_->setBounds(927, 528, 44, 80);
    dlyFbKnob_->setBounds(974,    528, 44, 80);
    dlyDampKnob_->setBounds(880,  614, 44, 80);
    dlyWidenKnob_->setBounds(927, 614, 44, 80);
    dlyMixKnob_->setBounds(974,   614, 44, 80);

    revOnBtn_->setBounds(1026, 503, 62, 18);
    revLushBtn_->setBounds(1092, 503, 66, 18);
    revPreDelayKnob_->setBounds(1024, 528, 44, 80);
    revSizeKnob_->setBounds(1071,     528, 44, 80);
    revDampKnob_->setBounds(1118,     528, 44, 80);
    revWidthKnob_->setBounds(1046,    614, 44, 80);
    revMixKnob_->setBounds(1096,      614, 44, 80);

    // Row 4: Collapsible Performance Deck
    if (keyboardVisible_) {
        pitchWheel_->setBounds(24, 715, 44, 106);
        modWheel_->setBounds(74, 715, 44, 106);
        keybed_->setBounds(126, 715, 1030, 106);
    }
}

juce::String VanguardPanel::runGeometryAndTooltipAudit() const
{
    const auto panelBounds = getLocalBounds();
    const auto &children = getChildren();
    std::vector<const juce::Component *> visibleControls;
    visibleControls.reserve(static_cast<size_t>(children.size()));

    for (const auto *c : children) {
        if (c == nullptr || !c->isVisible())
            continue;
        const auto cb = c->getBounds();
        if (cb.getWidth() < 14 || cb.getHeight() < 14)
            return "Control too small: " + c->getTitle() + " (" + cb.toString() + ")";
        if (!panelBounds.contains(cb))
            return "Control out of panel bounds: " + c->getTitle() + " (" + cb.toString() + ")";

        if (const auto *tc = dynamic_cast<const juce::TooltipClient *>(c)) {
            if (const_cast<juce::TooltipClient *>(tc)->getTooltip().trim().isEmpty())
                return "Missing tooltip on control: " + c->getTitle();
        } else {
            return "Visible control does not implement TooltipClient: " + c->getTitle();
        }
        visibleControls.push_back(c);
    }

    for (size_t i = 0; i < visibleControls.size(); ++i) {
        for (size_t j = i + 1; j < visibleControls.size(); ++j) {
            const auto bi = visibleControls[i]->getBounds();
            const auto bj = visibleControls[j]->getBounds();
            if (bi.intersects(bj)) {
                return "Control overlap between '" + visibleControls[i]->getTitle() + "' (" + bi.toString()
                     + ") and '" + visibleControls[j]->getTitle() + "' (" + bj.toString() + ")";
            }
        }
    }
    return {};
}

} // namespace vanguard_ui
