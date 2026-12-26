/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "plugin/PluginProcessor.h"
#include "suite/AnalogUnisonStrip.h"
#include "ui/VanguardWidgets.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <memory>
#include <vector>

namespace vanguard_ui
{

class VanguardPanel final : public juce::Component
{
public:
    static constexpr int kLogicalW = 1180;
    static constexpr int kCollapsedH = 710;
    static constexpr int kDeckH = 120;
    static constexpr int kExpandedH = kCollapsedH + kDeckH; // 830

    VanguardPanel(vanguard_plugin::OpenVanguardProcessor &proc, ControlInteractionHooks hooks);
    ~VanguardPanel() override;

    void setKeyboardVisible(bool visible);
    bool isKeyboardVisible() const noexcept { return keyboardVisible_; }
    int currentLogicalHeight() const noexcept { return keyboardVisible_ ? kExpandedH : kCollapsedH; }

    void setScrollWheelEnabled(bool enabled);
    void syncAllControls(const vanguard_plugin::UiTelemetrySnapshot &tele);
    void releasePerformanceInputs();

    // Deterministic geometry, overlap, and 100% tooltip audit across all visible controls.
    juce::String runGeometryAndTooltipAudit() const;

    void paint(juce::Graphics &g) override;
    void resized() override;

private:
    void selectLfoTab(int lfoIndex);
    void setCharacterMode(int mode);
    void buildChassisCache();
    static void drawCard(juce::Graphics &g, juce::Rectangle<float> r, const juce::String &title,
                         bool cobaltHero = false, float headerRightTrim = 0.0f);
    static void drawRackBolt(juce::Graphics &g, float cx, float cy);

    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;
    VanguardLookAndFeel laf_;
    bool keyboardVisible_ = true;
    int activeLfoTab_ = 0;
    juce::Image chassisCache_;

    // Top row: Character switches, OLED Display, Analog Unison Strip
    std::unique_ptr<RackToggle> charVintageBtn_;
    std::unique_ptr<RackToggle> charModernBtn_;
    std::unique_ptr<OledDisplayBay> oled_;
    std::unique_ptr<suite::AnalogUnisonStrip> unisonStrip_;

    // Row 1: 3 Oscillators + Osc Global + Multimode Filter
    struct OscUi
    {
        std::unique_ptr<RackToggle> muteBtn;
        std::unique_ptr<RackCombo> waveCombo;
        std::unique_ptr<MiniWavePreview> waveIcon;
        std::unique_ptr<RackKnob> semiKnob;
        std::unique_ptr<RackKnob> fineKnob;
        std::unique_ptr<RackKnob> pwKnob;
        std::unique_ptr<RackKnob> levelKnob;
    };
    std::array<OscUi, 3> oscUi_{};

    std::unique_ptr<RackToggle> freePhaseBtn_;
    std::unique_ptr<RackKnob> fatnessKnob_;
    std::unique_ptr<RackKnob> vcsKnob_;
    std::unique_ptr<RackKnob> maxPolyKnob_;
    std::unique_ptr<RackKnob> glideKnob_;
    std::unique_ptr<RackKnob> glideOfsKnob_;
    std::unique_ptr<RackKnob> bendRangeKnob_;
    std::unique_ptr<RackCombo> voiceModeCombo_;

    std::unique_ptr<RackCombo> fltTypeCombo_;
    std::unique_ptr<RackKnob> fltCutoffKnob_;
    std::unique_ptr<RackKnob> fltResoKnob_;
    std::unique_ptr<RackKnob> fltKeytrackKnob_;
    std::unique_ptr<RackKnob> fltDriveKnob_;

    // Row 2: ENV 1, ENV 2, LFO 1/2/3
    std::array<std::unique_ptr<RackKnob>, 8> env1Knobs_{};
    std::array<std::unique_ptr<RackKnob>, 8> env2Knobs_{};

    std::array<std::unique_ptr<RackToggle>, 3> lfoTabBtns_{};
    std::unique_ptr<RackCombo> lfoWaveCombo_;
    std::unique_ptr<RackCombo> lfoSyncCombo_;
    std::unique_ptr<RackToggle> lfoRetrigBtn_;
    std::unique_ptr<RackKnob> lfoRateKnob_;
    std::unique_ptr<RackKnob> lfoPitchKnob_;
    std::unique_ptr<RackKnob> lfoPwmKnob_;
    std::unique_ptr<RackKnob> lfoCutoffKnob_;

    // Row 3: Stereo Trancegate + Arpeggiator + Amp / Delay / Reverb
    std::unique_ptr<RackToggle> gateOnBtn_;
    std::unique_ptr<RackToggle> gateStereoBtn_;
    std::unique_ptr<RackCombo> gateSpeedCombo_;
    std::unique_ptr<RackToggle> gatePageBtn_;
    std::array<std::unique_ptr<RackToggle>, 5> gateMacroBtns_{};
    std::unique_ptr<TrancegateMatrix> gateMatrix_;
    std::unique_ptr<RackCombo> gateStepsCombo_;
    std::unique_ptr<RackKnob> gateContourKnob_;
    std::unique_ptr<RackKnob> gateMixKnob_;
    std::unique_ptr<RackKnob> gateWetKnob_;
    std::unique_ptr<RackKnob> gateVelKnob_;

    std::unique_ptr<RackToggle> arpOnBtn_;
    std::unique_ptr<RackToggle> arpHoldBtn_;
    std::unique_ptr<RackCombo> arpModeCombo_;
    std::unique_ptr<RackCombo> arpSyncCombo_;
    std::unique_ptr<RackKnob> arpOctKnob_;
    std::unique_ptr<RackKnob> arpGateKnob_;

    std::unique_ptr<RackKnob> ampDriveKnob_;
    std::unique_ptr<RackKnob> ampVolKnob_;
    std::unique_ptr<RackKnob> ampPanKnob_;
    std::unique_ptr<RackKnob> ampSpreadKnob_;

    std::unique_ptr<RackToggle> dlyOnBtn_;
    std::unique_ptr<RackCombo> dlyModeCombo_;
    std::unique_ptr<RackKnob> dlyLeftKnob_;
    std::unique_ptr<RackKnob> dlyRightKnob_;
    std::unique_ptr<RackKnob> dlyFbKnob_;
    std::unique_ptr<RackKnob> dlyDampKnob_;
    std::unique_ptr<RackKnob> dlyWidenKnob_;
    std::unique_ptr<RackKnob> dlyMixKnob_;

    std::unique_ptr<RackToggle> revOnBtn_;
    std::unique_ptr<RackToggle> revLushBtn_;
    std::unique_ptr<RackKnob> revPreDelayKnob_;
    std::unique_ptr<RackKnob> revSizeKnob_;
    std::unique_ptr<RackKnob> revDampKnob_;
    std::unique_ptr<RackKnob> revWidthKnob_;
    std::unique_ptr<RackKnob> revMixKnob_;

    // Row 4: Collapsible Performance Deck (Pitch Wheel, Mod Wheel, 61-Key MIDI Keybed)
    std::unique_ptr<PerformanceWheel> pitchWheel_;
    std::unique_ptr<PerformanceWheel> modWheel_;
    std::unique_ptr<VanguardKeybed> keybed_;

    std::vector<RackKnob *> allKnobs_;
    std::vector<RackToggle *> allToggles_;
    std::vector<RackCombo *> allCombos_;
};

} // namespace vanguard_ui
