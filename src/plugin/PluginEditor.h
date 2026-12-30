/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "plugin/PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteToolbar.h"
#include "ui/VanguardPanel.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <memory>

namespace vanguard_plugin
{

class OpenVanguardEditor final : public juce::AudioProcessorEditor,
                                 public juce::FileDragAndDropTarget,
                                 private juce::Timer
{
public:
    static constexpr int kLogicalW = vanguard_ui::VanguardPanel::kLogicalW; // 1180
    static constexpr int kCollapsedLogicalH =
        suite::SuiteToolbar::kBarHeight + vanguard_ui::VanguardPanel::kCollapsedH + suite::HoverInfoBar::kBarHeight; // 760
    static constexpr int kExpandedLogicalH =
        suite::SuiteToolbar::kBarHeight + vanguard_ui::VanguardPanel::kExpandedH + suite::HoverInfoBar::kBarHeight; // 880

    explicit OpenVanguardEditor(OpenVanguardProcessor &processor);
    ~OpenVanguardEditor() override;

    void setKeyboardVisible(bool visible);
    void setZoomScale(float scale);
    void openPatchBrowser();
    void closePatchBrowser();
    void openSettingsDialog();
    void closeSettingsDialog();
    bool isPatchBrowserOpen() const noexcept;
    bool isSettingsOpen() const noexcept;
    void setSettingsTabIndex(int idx);
    void refreshFromProcessorNow();

    vanguard_ui::VanguardPanel &panel() noexcept { return *panel_; }
    suite::SuiteToolbar &toolbar() noexcept { return *toolbar_; }
    suite::PatchBrowserComponent *patchBrowser() noexcept { return patchBrowser_.get(); }

    // Full recursive UI control bounds, overlap, and tooltip verification (toolbar + panel).
    juce::String runFullEditorAudit() const;

    void paint(juce::Graphics &g) override;
    void paintOverChildren(juce::Graphics &g) override;
    void resized() override;
    void focusLost(FocusChangeType cause) override;

    bool isInterestedInFileDrag(const juce::StringArray &files) override;
    void fileDragEnter(const juce::StringArray &files, int x, int y) override;
    void fileDragExit(const juce::StringArray &files) override;
    void filesDropped(const juce::StringArray &files, int x, int y) override;
    bool keyPressed(const juce::KeyPress &key) override;

private:
    void timerCallback() override;
    int currentLogicalHeight() const noexcept;
    void updateWindowGeometry(float desiredScale);
    void layoutStage();
    void applyUiPreferences(const suite::ExtendedSettings &s, bool resizeWindow);
    void showParamContextMenu(const juce::String &paramId, juce::Point<int> screenPos);
    void updateHoverReadout(const juce::String &paramId, const juce::String &helpText);

    void browseImportBank();
    void promptExportFxbOrFxpMenu();
    void browseExportFxbOrFxp(bool exportWholeBank, const juce::String &bankId = {});
    void browseExportZipPack();
    void syncQwertyKeys();
    void releaseAllQwertyNotes();

    OpenVanguardProcessor &proc_;
    vanguard_ui::VanguardLookAndFeel laf_;
    juce::Component stage_;

    std::unique_ptr<suite::SuiteToolbar> toolbar_;
    std::unique_ptr<vanguard_ui::VanguardPanel> panel_;
    suite::HoverInfoBar hoverBar_;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow_;
    juce::ComponentBoundsConstrainer constrainer_;

    std::unique_ptr<suite::PatchBrowserComponent> patchBrowser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settingsDialog_;
    std::unique_ptr<juce::FileChooser> activeChooser_;

    float uiScale_ = 1.0f;
    bool inResizeGuard_ = false;
    bool dragOver_ = false;
    bool browserAuditionActive_ = false;
    bool wasLearningHover_ = false;
    std::array<bool, 25> qwertyDown_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenVanguardEditor)
};

} // namespace vanguard_plugin
