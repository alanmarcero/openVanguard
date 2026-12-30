/* SPDX-License-Identifier: MPL-2.0 */
#include "plugin/PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace vanguard_plugin
{

namespace
{

struct QwertyKey
{
    int code;
    int midiNote;
};

constexpr QwertyKey kQwertyMap[25] = {
    {'Z', 48}, {'S', 49}, {'X', 50}, {'D', 51}, {'C', 52}, {'V', 53}, {'G', 54},
    {'B', 55}, {'H', 56}, {'N', 57}, {'J', 58}, {'M', 59},
    {'Q', 60}, {'2', 61}, {'W', 62}, {'3', 63}, {'E', 64}, {'R', 65}, {'5', 66},
    {'T', 67}, {'6', 68}, {'Y', 69}, {'7', 70}, {'U', 71}, {'I', 72}
};

juce::Colour vanguardBrandAccent(suite::UiTheme theme) noexcept
{
    if (theme == suite::UiTheme::HighContrast)
        return juce::Colour(0xffffdd00);
    return vanguard_ui::pal::kCyan;
}

bool isSupportedPatchArchive(const juce::File &f)
{
    if (f.isDirectory())
        return true;
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".fxb" || ext == ".fxp" || ext == ".zip" || ext == ".rar";
}

} // namespace

OpenVanguardEditor::OpenVanguardEditor(OpenVanguardProcessor &processor)
    : AudioProcessorEditor(&processor),
      proc_(processor)
{
    setTitle("openValkyrie Synthesizer");
    setDescription("openValkyrie 3-Oscillator Stereo Trancegate Synthesizer");
    setOpaque(true);
    setWantsKeyboardFocus(true);
    setLookAndFeel(&laf_);

    const auto &ext = proc_.extendedSettings();
    if (ext.tooltipsEnabled)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 380);

    addAndMakeVisible(stage_);

    // 1. Unified Top SuiteToolbar (SUITE-035: patch title immediately initialized in constructor; SUITE-040: Drag WAV & MIDI)
    suite::SuiteToolbar::Callbacks tbCb;
    tbCb.onOpenBrowser = [this]() {
        if (isPatchBrowserOpen()) closePatchBrowser();
        else openPatchBrowser();
    };
    tbCb.onPrevPatch = [this]() { proc_.stepPatch(-1); refreshFromProcessorNow(); };
    tbCb.onNextPatch = [this]() { proc_.stepPatch(1); refreshFromProcessorNow(); };
    tbCb.onUndo = [this]() { proc_.undoEdit(); refreshFromProcessorNow(); };
    tbCb.onRedo = [this]() { proc_.redoEdit(); refreshFromProcessorNow(); };
    tbCb.onSelectAb = [this](int slot) { proc_.selectAbSlot(slot); refreshFromProcessorNow(); };
    tbCb.onCopyAb = [this]() { proc_.copyAbSlot(); refreshFromProcessorNow(); };
    tbCb.onPanic = [this]() {
        proc_.triggerPanic();
        releaseAllQwertyNotes();
        if (panel_ != nullptr)
            panel_->releasePerformanceInputs();
    };
    tbCb.onMasterVolumeChanged = [this](float db) { proc_.setMasterVolumeDbFromUi(db); };
    tbCb.onMasterVolumeContextMenu = [this](juce::Component &, juce::Point<int> screenPos) {
        showParamContextMenu(pid::kMasterVolDb, screenPos);
    };
    tbCb.onLimiterModeChanged = [this](int mode) {
        auto s = proc_.extendedSettings();
        s.rt.limiterMode = std::clamp(mode, 0, 3);
        proc_.applyExtendedSettings(s, false);
    };
    tbCb.onMasterLockToggled = [this](bool locked) {
        proc_.midiCc().setLocked(pid::kMasterVolDb, locked);
        auto s = proc_.extendedSettings();
        s.rt.lockMasterSection = locked;
        proc_.applyExtendedSettings(s, false);
    };
    tbCb.onTogglePostFx = [this]() {
        auto s = proc_.extendedSettings();
        s.rt.postFx.enabled = !s.rt.postFx.enabled;
        proc_.applyExtendedSettings(s, false);
        refreshFromProcessorNow();
    };
    tbCb.onZoomSelected = [this](float sc) {
        if (sc <= 0.0f) {
            float fit = 1.0f;
            if (const auto *disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
                const auto area = disp->userArea.reduced(40, 80);
                const float sx = static_cast<float>(area.getWidth()) / static_cast<float>(kLogicalW);
                const float sy = static_cast<float>(area.getHeight()) / static_cast<float>(currentLogicalHeight());
                fit = std::clamp(std::min(sx, sy), 0.5f, 2.0f);
            }
            setZoomScale(fit);
        } else {
            setZoomScale(sc);
        }
    };
    tbCb.onToggleKeyboard = [this]() { setKeyboardVisible(!proc_.isKeyboardVisible()); };
    tbCb.onOpenSettings = [this]() {
        if (isSettingsOpen()) closeSettingsDialog();
        else openSettingsDialog();
    };
    tbCb.onRenderWav = [this]() { return proc_.renderPreviewWavFile(); };
    tbCb.onRenderMidi = [this]() { return proc_.renderPatternMidiFile(); };

    toolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(tbCb), true, true, true);
    toolbar_->setPostFxTooltip("Toggle optional studio Post-FX Rack (3-Band EQ, Chorus, Extra Delay/Reverb, Stereo Width)");
    toolbar_->setPatchDisplay(proc_.currentPatchName(), proc_.isPatchDirty()); // SUITE-035 immediate init!
    stage_.addAndMakeVisible(*toolbar_);

    // 2. Main Brushed Titanium-Cobalt Hardware Rack Panel
    vanguard_ui::ControlInteractionHooks hooks;
    hooks.onContextMenu = [this](const juce::String &id, juce::Point<int> screenPos) {
        showParamContextMenu(id, screenPos);
    };
    hooks.onHoverParam = [this](const juce::String &id, const juce::String &help) {
        updateHoverReadout(id, help);
    };
    hooks.onHoverClear = [this]() {
        if (!proc_.midiCc().isLearning())
            hoverBar_.clearInfo();
    };
    hooks.onUndoPush = [this](const juce::String &tag) { proc_.pushUndoSnapshot(tag); };

    panel_ = std::make_unique<vanguard_ui::VanguardPanel>(proc_, std::move(hooks));
    stage_.addAndMakeVisible(*panel_);

    // 3. Bottom HoverInfoBar
    hoverBar_.clearInfo();
    stage_.addAndMakeVisible(hoverBar_);

    applyUiPreferences(ext, false);

    uiScale_ = std::clamp(ext.uiScale > 0.1f ? ext.uiScale : 1.0f, 0.5f, 2.0f);
    setConstrainer(&constrainer_);
    setResizable(true, true);
    updateWindowGeometry(uiScale_);

    refreshFromProcessorNow();
    startTimerHz(30);
}

OpenVanguardEditor::~OpenVanguardEditor()
{
    stopTimer();
    releaseAllQwertyNotes();
    if (browserAuditionActive_) {
        browserAuditionActive_ = false;
        proc_.sendUiNoteOff(60);
    }
    if (panel_ != nullptr)
        panel_->releasePerformanceInputs();
    juce::PopupMenu::dismissAllActiveMenus();
    activeChooser_.reset();
    settingsDialog_.reset();
    patchBrowser_.reset();
    tooltipWindow_.reset();
    setConstrainer(nullptr);
    setLookAndFeel(nullptr);
}

int OpenVanguardEditor::currentLogicalHeight() const noexcept
{
    const int h = proc_.isKeyboardVisible() ? kExpandedLogicalH : kCollapsedLogicalH;
    return proc_.extendedSettings().hoverBarEnabled ? h : (h - suite::HoverInfoBar::kBarHeight);
}

void OpenVanguardEditor::updateWindowGeometry(float desiredScale)
{
    inResizeGuard_ = true;
    uiScale_ = std::clamp(desiredScale, 0.5f, 2.0f);
    const int lh = currentLogicalHeight();
    const double aspect = static_cast<double>(kLogicalW) / static_cast<double>(lh);

    constrainer_.setFixedAspectRatio(aspect);
    constrainer_.setSizeLimits(
        static_cast<int>(std::lround(kLogicalW * 0.5)),
        static_cast<int>(std::lround(lh * 0.5)),
        kLogicalW * 2,
        lh * 2);

    const int targetW = static_cast<int>(std::lround(static_cast<float>(kLogicalW) * uiScale_));
    const int targetH = static_cast<int>(std::lround(static_cast<float>(lh) * uiScale_));
    if (toolbar_ != nullptr)
        toolbar_->setZoomPercent(static_cast<int>(std::lround(uiScale_ * 100.0f)));
    setSize(targetW, targetH);
    inResizeGuard_ = false;
    layoutStage();
}

void OpenVanguardEditor::layoutStage()
{
    const int lh = currentLogicalHeight();
    stage_.setBounds(0, 0, kLogicalW, lh);
    const float scale = (getWidth() > 0) ? (static_cast<float>(getWidth()) / static_cast<float>(kLogicalW)) : 1.0f;
    stage_.setTransform(juce::AffineTransform::scale(scale));

    toolbar_->setBounds(0, 0, kLogicalW, suite::SuiteToolbar::kBarHeight);
    const int panelH = panel_->currentLogicalHeight();
    panel_->setBounds(0, suite::SuiteToolbar::kBarHeight, kLogicalW, panelH);
    hoverBar_.setBounds(0, suite::SuiteToolbar::kBarHeight + panelH, kLogicalW, suite::HoverInfoBar::kBarHeight);

    const auto overlayRect = juce::Rectangle<int>(18, suite::SuiteToolbar::kBarHeight + 6,
                                                  kLogicalW - 36, lh - suite::SuiteToolbar::kBarHeight - 28);
    if (patchBrowser_ != nullptr)
        patchBrowser_->setBounds(overlayRect);
    if (settingsDialog_ != nullptr)
        settingsDialog_->setBounds(overlayRect);
}

void OpenVanguardEditor::resized()
{
    if (!inResizeGuard_ && getWidth() > 0) {
        uiScale_ = std::clamp(static_cast<float>(getWidth()) / static_cast<float>(kLogicalW), 0.5f, 2.0f);
        if (toolbar_ != nullptr)
            toolbar_->setZoomPercent(static_cast<int>(std::lround(uiScale_ * 100.0f)));
    }
    layoutStage();
}

void OpenVanguardEditor::paint(juce::Graphics &g)
{
    g.fillAll(vanguard_ui::pal::kChassisBot);
}

void OpenVanguardEditor::paintOverChildren(juce::Graphics &g)
{
    if (!dragOver_)
        return;
    const auto r = getLocalBounds().toFloat().reduced(10.0f);
    g.setColour(juce::Colour(0xd4060b12));
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(vanguard_ui::pal::kCyan);
    g.drawRoundedRectangle(r, 8.0f, 2.5f);
    g.setColour(vanguard_ui::pal::kCyanBright);
    g.setFont(vanguard_ui::VanguardFonts::make(vanguard_ui::VanguardFonts::brandItalic(), 22.0f, 0.03f));
    g.drawText("DROP 'VGRD' .FXB / .FXP / .ZIP SOUNDSET TO IMPORT", r.toNearestInt(), juce::Justification::centred);
}

void OpenVanguardEditor::setKeyboardVisible(bool visible)
{
    proc_.setKeyboardVisible(visible);
    panel_->setKeyboardVisible(visible);
    auto s = proc_.extendedSettings();
    s.keyboardVisible = visible;
    proc_.applyExtendedSettings(s, false);
    if (toolbar_ != nullptr)
        toolbar_->setKeyboardVisibleState(visible);
    updateWindowGeometry(uiScale_);
    refreshFromProcessorNow();
}

void OpenVanguardEditor::setZoomScale(float scale)
{
    const float clamped = std::clamp(scale, 0.5f, 2.0f);
    auto s = proc_.extendedSettings();
    s.uiScale = clamped;
    proc_.applyExtendedSettings(s, false);
    updateWindowGeometry(clamped);
}

void OpenVanguardEditor::applyUiPreferences(const suite::ExtendedSettings &s, bool resizeWindow)
{
    if (s.tooltipsEnabled && tooltipWindow_ == nullptr)
        tooltipWindow_ = std::make_unique<juce::TooltipWindow>(this, 380);
    else if (!s.tooltipsEnabled)
        tooltipWindow_.reset();

    const auto th = suite::ToolbarTheme::forTheme(s.theme, vanguardBrandAccent(s.theme));
    if (toolbar_ != nullptr) {
        toolbar_->setTheme(th);
        toolbar_->setKeyboardVisibleState(s.keyboardVisible);
        toolbar_->setPostFxActive(s.rt.postFx.enabled);
    }
    hoverBar_.setTheme(th);
    hoverBar_.setVisible(s.hoverBarEnabled);
    if (panel_ != nullptr) {
        panel_->setScrollWheelEnabled(s.scrollWheelEnabled);
        if (panel_->isKeyboardVisible() != s.keyboardVisible)
            panel_->setKeyboardVisible(s.keyboardVisible);
    }
    if (patchBrowser_ != nullptr)
        patchBrowser_->setTheme(th);
    if (settingsDialog_ != nullptr)
        settingsDialog_->setTheme(th);

    if (resizeWindow)
        updateWindowGeometry(s.uiScale);
}

void OpenVanguardEditor::showParamContextMenu(const juce::String &paramId, juce::Point<int> screenPos)
{
    if (proc_.apvts().getParameter(paramId) == nullptr)
        return;
    proc_.midiCc().showMenu(paramId, *this, juce::Rectangle<int>(screenPos.x, screenPos.y, 1, 1));
}

void OpenVanguardEditor::updateHoverReadout(const juce::String &paramId, const juce::String &helpText)
{
    if (proc_.midiCc().isLearning()) {
        hoverBar_.setInfo(proc_.midiCc().learningDisplayName(), {}, -1, false, true,
                          "Listening for incoming MIDI CC (Esc or click banner to cancel)");
        wasLearningHover_ = true;
        return;
    }
    auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(proc_.apvts().getParameter(paramId));
    if (ranged == nullptr)
        return;
    hoverBar_.setInfo(ranged->getName(64),
                      proc_.midiCc().formattedValueFor(paramId),
                      proc_.midiCc().assignment(paramId),
                      proc_.midiCc().isLocked(paramId),
                      proc_.midiCc().isLearning(paramId),
                      helpText);
}

void OpenVanguardEditor::openPatchBrowser()
{
    closeSettingsDialog();
    if (patchBrowser_ != nullptr) {
        proc_.rescanUserBanks();
        patchBrowser_->reload();
        patchBrowser_->setVisible(true);
        patchBrowser_->toFront(true);
        return;
    }

    suite::PatchBrowserComponent::Callbacks cb;
    cb.onLoadPatch = [this](const suite::PatchRecord &r) {
        proc_.selectBankPatch(r.bankId, r.slotIndex);
        refreshFromProcessorNow();
    };
    cb.onAutoAudition = [this]() {
        browserAuditionActive_ = true;
        proc_.sendUiNoteOn(60, 100);
    };
    cb.onStopAudition = [this]() {
        browserAuditionActive_ = false;
        proc_.sendUiNoteOff(60);
    };
    cb.onSavePatch = [this](const juce::String &name, const juce::String &cat) {
        const auto prefBank = (patchBrowser_ != nullptr) ? patchBrowser_->selectedUserBankId() : juce::String{};
        proc_.savePatchToUserBank(name, cat, false, prefBank);
        if (patchBrowser_ != nullptr) patchBrowser_->reload();
        refreshFromProcessorNow();
    };
    cb.onSavePatchAs = [this](const juce::String &name, const juce::String &cat) {
        const auto prefBank = (patchBrowser_ != nullptr) ? patchBrowser_->selectedUserBankId() : juce::String{};
        proc_.savePatchToUserBank(name, cat, true, prefBank);
        if (patchBrowser_ != nullptr) patchBrowser_->reload();
        refreshFromProcessorNow();
    };
    cb.onRevertPatch = [this]() { proc_.revertCurrentPatch(); refreshFromProcessorNow(); };
    cb.onInitPatch = [this]() { proc_.loadInitPatch(); refreshFromProcessorNow(); };
    cb.onMutatePatch = [this](float amt) { proc_.loadMutatedPatch(amt); refreshFromProcessorNow(); };
    cb.onCopyPatch = [this]() { proc_.copyPatchToClipboard(); };
    cb.onPastePatch = [this]() { proc_.pastePatchFromClipboard(); refreshFromProcessorNow(); };
    cb.onImportFiles = [this]() { browseImportBank(); };
    cb.onExportSyx = [this]() { promptExportFxbOrFxpMenu(); };
    cb.onExportZip = [this]() { browseExportZipPack(); };
    cb.onExportBank = [this](const juce::String &bankId) { browseExportFxbOrFxp(true, bankId); };
    cb.onCreateUserBank = [this](const juce::String &bankName) { proc_.createUserBank(bankName); };
    cb.onRenameUserBank = [this](const juce::String &bankId, const juce::String &newName) {
        proc_.renameUserBank(bankId, newName);
        refreshFromProcessorNow();
    };
    cb.onDuplicateUserBank = [this](const juce::String &bankId) { proc_.duplicateUserBank(bankId); };
    cb.onDeleteUserBank = [this](const juce::String &bankId) {
        proc_.deleteUserBank(bankId);
        refreshFromProcessorNow();
    };
    cb.onRenameUserPatch = [this](const suite::PatchRecord &rec, const juce::String &newName) {
        proc_.renameUserPatch(rec.bankId, rec.slotIndex, newName);
        refreshFromProcessorNow();
    };
    cb.onDuplicateUserPatch = [this](const suite::PatchRecord &rec) {
        proc_.duplicateUserPatch(rec.bankId, rec.slotIndex);
    };
    cb.onDeleteUserPatch = [this](const suite::PatchRecord &rec) {
        proc_.deleteUserPatch(rec.bankId, rec.slotIndex);
        refreshFromProcessorNow();
    };
    cb.onRescan = [this]() { proc_.rescanUserBanks(); };
    cb.onAddExternalFolder = [this](const juce::File &folder) {
        proc_.patchManager().addExternalSource(folder);
        proc_.rescanUserBanks();
    };
    cb.onAddExternalFile = [this](const juce::File &file) {
        proc_.patchManager().addExternalSource(file);
        proc_.rescanUserBanks();
    };
    cb.onRemoveExternalSource = [this](const juce::String &id) {
        proc_.patchManager().removeExternalSource(id);
        proc_.rescanUserBanks();
    };
    cb.onClose = [safe = juce::Component::SafePointer<OpenVanguardEditor>(this)]() {
        juce::MessageManager::callAsync([safe]() {
            if (safe != nullptr)
                safe->closePatchBrowser();
        });
    };

    patchBrowser_ = std::make_unique<suite::PatchBrowserComponent>(proc_.patchManager(), std::move(cb));
    const auto &ext = proc_.extendedSettings();
    patchBrowser_->setTheme(suite::ToolbarTheme::forTheme(ext.theme, vanguardBrandAccent(ext.theme)));
    patchBrowser_->setExportButtonLabels("Exp .fxb",
                                         "Export current patch (.fxp) or full bank (.fxb)",
                                         "Exp .zip",
                                         "Export portable .zip soundbank pack of User Banks & metadata");
    patchBrowser_->setImportBankCtaText("Import .FXB / .FXP / .ZIP...",
                                        "Import one or more 'VGRD' .fxb/.fxp files or .zip/.rar soundbank archives");
    patchBrowser_->setCurrentPatchUri(proc_.currentBankId() + "::" + juce::String(proc_.currentPatchIndex()),
                                      proc_.isPatchDirty());
    stage_.addAndMakeVisible(*patchBrowser_);
    layoutStage();
}

void OpenVanguardEditor::closePatchBrowser()
{
    if (browserAuditionActive_) {
        browserAuditionActive_ = false;
        proc_.sendUiNoteOff(60);
    }
    patchBrowser_.reset();
}

bool OpenVanguardEditor::isPatchBrowserOpen() const noexcept
{
    return patchBrowser_ != nullptr && patchBrowser_->isVisible();
}

void OpenVanguardEditor::openSettingsDialog()
{
    closePatchBrowser();
    if (settingsDialog_ != nullptr) {
        settingsDialog_->setVisible(true);
        settingsDialog_->toFront(true);
        return;
    }

    suite::HardwareRomInfo hwInfo;
    hwInfo.isHardwareEmulator = false;

    suite::ExtendedSettingsCapabilities caps;
    caps.showQuality = false;
    caps.showSafetyBuffer = false;
    caps.showTurboMidi = false;
    caps.showMulticore = false;
    caps.showOpenGl = false;
    caps.showMpe = false;
    caps.showMacros = false;
    caps.showAuthenticDac = false;

    suite::ExtendedSettingsDialog::Callbacks cb;
    cb.onSettingsChanged = [this](const suite::ExtendedSettings &s) {
        const bool kbChanged = (s.keyboardVisible != proc_.isKeyboardVisible());
        const bool hoverChanged = (s.hoverBarEnabled != hoverBar_.isVisible());
        const bool scaleChanged = (std::abs(s.uiScale - uiScale_) > 0.02f);
        if (kbChanged)
            proc_.setKeyboardVisible(s.keyboardVisible);
        proc_.applyExtendedSettings(s, false);
        applyUiPreferences(s, kbChanged || hoverChanged || scaleChanged);
        refreshFromProcessorNow();
    };
    cb.onSaveDefaults = [this]() { proc_.saveDefaultSettings(); };
    cb.onLoadScala = [this](const juce::File &f) {
        auto s = proc_.extendedSettings();
        s.sclFilePath = f.getFullPathName();
        s.tunFilePath.clear();
        proc_.applyExtendedSettings(s, false);
    };
    cb.onLoadKbm = [this](const juce::File &f) {
        auto s = proc_.extendedSettings();
        s.kbmFilePath = f.getFullPathName();
        proc_.applyExtendedSettings(s, false);
    };
    cb.onLoadTun = [this](const juce::File &f) {
        auto s = proc_.extendedSettings();
        s.tunFilePath = f.getFullPathName();
        proc_.applyExtendedSettings(s, false);
    };
    cb.onResetTuning = [this]() {
        auto s = proc_.extendedSettings();
        s.sclFilePath.clear();
        s.kbmFilePath.clear();
        s.tunFilePath.clear();
        s.rt.masterTuneA4Hz = 440.0;
        s.rt.masterTuneCents = 0.0;
        proc_.applyExtendedSettings(s, false);
    };
    cb.onSaveCcProfile = [this](const juce::File &f) { proc_.midiCc().saveProfile(f); };
    cb.onLoadCcProfile = [this](const juce::File &f) { proc_.midiCc().loadProfile(f); };
    cb.onClose = [safe = juce::Component::SafePointer<OpenVanguardEditor>(this)]() {
        juce::MessageManager::callAsync([safe]() {
            if (safe != nullptr)
                safe->closeSettingsDialog();
        });
    };

    const auto &ext = proc_.extendedSettings();
    settingsDialog_ = std::make_unique<suite::ExtendedSettingsDialog>(
        ext, &proc_.midiCc(), &proc_.mtsClient(), hwInfo, std::move(cb), "openValkyrie", caps);
    settingsDialog_->setTheme(suite::ToolbarTheme::forTheme(ext.theme, vanguardBrandAccent(ext.theme)));
    stage_.addAndMakeVisible(*settingsDialog_);
    layoutStage();
}

void OpenVanguardEditor::closeSettingsDialog()
{
    settingsDialog_.reset();
}

bool OpenVanguardEditor::isSettingsOpen() const noexcept
{
    return settingsDialog_ != nullptr && settingsDialog_->isVisible();
}

void OpenVanguardEditor::setSettingsTabIndex(int idx)
{
    if (settingsDialog_ != nullptr)
        settingsDialog_->setActiveTabIndex(idx);
}

void OpenVanguardEditor::browseImportBank()
{
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Import 'VGRD' Soundbank (.fxb, .fxp, .zip, .rar)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.fxb;*.fxp;*.zip;*.rar");
    activeChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::canSelectMultipleItems,
        [safe = juce::Component::SafePointer<OpenVanguardEditor>(this)](const juce::FileChooser &fc) {
            if (safe == nullptr)
                return;
            const auto results = fc.getResults();
            if (results.isEmpty())
                return;
            for (const auto &f : results) {
                if (f.existsAsFile()) {
                    juce::String msg;
                    safe->proc_.importBankOrPatchFile(f, msg);
                }
            }
            if (safe->patchBrowser_ != nullptr)
                safe->patchBrowser_->reload();
            safe->refreshFromProcessorNow();
        });
}

void OpenVanguardEditor::promptExportFxbOrFxpMenu()
{
    juce::PopupMenu m;
    m.addItem(1, "Export Active Full Bank (.fxb)");
    m.addItem(2, "Export Active Single Patch (.fxp)");
    auto *anchor = (patchBrowser_ != nullptr && patchBrowser_->isVisible())
                       ? static_cast<juce::Component *>(patchBrowser_.get())
                       : static_cast<juce::Component *>(&stage_);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor),
        [safe = juce::Component::SafePointer<OpenVanguardEditor>(this)](int sel) {
            if (safe == nullptr || sel <= 0)
                return;
            safe->browseExportFxbOrFxp(sel == 1);
        });
}

void OpenVanguardEditor::browseExportFxbOrFxp(bool exportWholeBank, const juce::String &bankId)
{
    const juce::String ext = exportWholeBank ? ".fxb" : ".fxp";
    const juce::String baseTitle = exportWholeBank
        ? (bankId.isNotEmpty() ? proc_.patchManager().bankNameForId(bankId) : proc_.patchManager().bankNameForId(proc_.currentBankId()))
        : proc_.currentPatchName();
    const juce::String defaultName = juce::File::createLegalFileName(baseTitle.isEmpty() ? "openValkyrie_Bank" : baseTitle) + ext;
    activeChooser_ = std::make_unique<juce::FileChooser>(
        exportWholeBank ? "Export 'VGRD' Bank (.fxb)" : "Export 'VGRD' Single Patch (.fxp)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultName),
        "*" + ext);
    activeChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<OpenVanguardEditor>(this), exportWholeBank, bankId](const juce::FileChooser &fc) {
            if (safe == nullptr)
                return;
            auto f = fc.getResult();
            if (f == juce::File())
                return;
            if (exportWholeBank)
                safe->proc_.exportBankByIdFxb(bankId, f.withFileExtension(".fxb"));
            else
                safe->proc_.exportCurrentPatchFxp(f.withFileExtension(".fxp"));
        });
}

void OpenVanguardEditor::browseExportZipPack()
{
    activeChooser_ = std::make_unique<juce::FileChooser>(
        "Export openValkyrie Soundbank Pack (.zip)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("openValkyrie_UserBanks.zip"),
        "*.zip");
    activeChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<OpenVanguardEditor>(this)](const juce::FileChooser &fc) {
            if (safe == nullptr)
                return;
            const auto f = fc.getResult();
            if (f != juce::File())
                safe->proc_.exportUserBanksZip(f.withFileExtension(".zip"));
        });
}

void OpenVanguardEditor::refreshFromProcessorNow()
{
    const auto &tele = proc_.readTelemetry();
    const auto &ext = proc_.extendedSettings();

    if (toolbar_ != nullptr) {
        toolbar_->setPatchDisplay(proc_.currentPatchName(), proc_.isPatchDirty());
        toolbar_->setUndoState(proc_.canUndo(), proc_.canRedo());
        toolbar_->setAbState(proc_.activeAbSlot());
        toolbar_->setMasterState(proc_.masterVolumeDb(),
                                 ext.rt.limiterMode,
                                 ext.rt.lockMasterSection || proc_.midiCc().isLocked(pid::kMasterVolDb));
        toolbar_->setPostFxActive(ext.rt.postFx.enabled);
        toolbar_->setKeyboardVisibleState(proc_.isKeyboardVisible());
        toolbar_->updateTelemetry(tele.limiterPeakL, tele.limiterPeakR, tele.limiterGrDb,
                                  tele.limiterClipped, tele.engine.activeVoices, tele.cpuPct);
    }

    if (panel_ != nullptr)
        panel_->syncAllControls(tele);

    if (patchBrowser_ != nullptr && patchBrowser_->isVisible()) {
        patchBrowser_->setCurrentPatchUri(proc_.currentBankId() + "::" + juce::String(proc_.currentPatchIndex()),
                                          proc_.isPatchDirty());
    }
}

void OpenVanguardEditor::timerCallback()
{
    proc_.syncPendingMidiProgramOnMessageThread();
    if (hoverBar_.isVisible()) {
        const bool isLearning = proc_.midiCc().isLearning();
        if (isLearning) {
            hoverBar_.setInfo(proc_.midiCc().learningDisplayName(), {}, -1, false, true,
                              "Listening for incoming MIDI CC (Esc or click banner to cancel)");
            wasLearningHover_ = true;
        }
        if (!isLearning && wasLearningHover_) {
            wasLearningHover_ = false;
            hoverBar_.clearInfo();
        }
    }
    refreshFromProcessorNow();
    syncQwertyKeys();
}

void OpenVanguardEditor::focusLost(FocusChangeType)
{
    releaseAllQwertyNotes();
}

void OpenVanguardEditor::releaseAllQwertyNotes()
{
    for (size_t i = 0; i < qwertyDown_.size(); ++i) {
        if (qwertyDown_[i]) {
            qwertyDown_[i] = false;
            proc_.sendUiNoteOff(kQwertyMap[i].midiNote);
        }
    }
}

void OpenVanguardEditor::syncQwertyKeys()
{
    const bool qwertyAllowed = (proc_.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                            || proc_.extendedSettings().qwertyCaptureEnabled;
    const bool textFocused = dynamic_cast<juce::TextEditor *>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
    const bool modalOpen = juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
    if (!qwertyAllowed || textFocused || modalOpen || isSettingsOpen() || isPatchBrowserOpen() || !hasKeyboardFocus(true)) {
        releaseAllQwertyNotes();
        return;
    }

    const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown()) {
        releaseAllQwertyNotes();
        return;
    }

    for (size_t i = 0; i < qwertyDown_.size(); ++i) {
        const bool down = juce::KeyPress::isKeyCurrentlyDown(kQwertyMap[i].code);
        if (down && !qwertyDown_[i]) {
            qwertyDown_[i] = true;
            proc_.sendUiNoteOn(kQwertyMap[i].midiNote, 102);
        } else if (!down && qwertyDown_[i]) {
            qwertyDown_[i] = false;
            proc_.sendUiNoteOff(kQwertyMap[i].midiNote);
        }
    }
}

bool OpenVanguardEditor::isInterestedInFileDrag(const juce::StringArray &files)
{
    for (const auto &path : files) {
        if (isSupportedPatchArchive(juce::File(path)))
            return true;
    }
    return false;
}

void OpenVanguardEditor::fileDragEnter(const juce::StringArray &, int, int)
{
    dragOver_ = true;
    repaint();
}

void OpenVanguardEditor::fileDragExit(const juce::StringArray &)
{
    dragOver_ = false;
    repaint();
}

void OpenVanguardEditor::filesDropped(const juce::StringArray &files, int, int)
{
    dragOver_ = false;
    for (const auto &path : files) {
        const juce::File f(path);
        if (isSupportedPatchArchive(f)) {
            juce::String msg;
            proc_.importBankOrPatchFile(f, msg);
        }
    }
    if (patchBrowser_ != nullptr)
        patchBrowser_->reload();
    refreshFromProcessorNow();
    repaint();
}

bool OpenVanguardEditor::keyPressed(const juce::KeyPress &key)
{
    const bool textFocused = dynamic_cast<juce::TextEditor *>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
    const bool modalOpen = juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;

    if (key == juce::KeyPress::escapeKey) {
        if (proc_.midiCc().isLearning()) { proc_.midiCc().cancelLearn(); return true; }
        if (isSettingsOpen()) { closeSettingsDialog(); return true; }
        if (isPatchBrowserOpen()) { closePatchBrowser(); return true; }
        if (!textFocused && !modalOpen) {
            proc_.triggerPanic();
            releaseAllQwertyNotes();
            return true;
        }
        return false;
    }
    if ((key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown())
        && !textFocused && !modalOpen && !isSettingsOpen() && !isPatchBrowserOpen()) {
        if (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z'
            || key.getTextCharacter() == 'z' || key.getTextCharacter() == 'Z') {
            if (key.getModifiers().isShiftDown())
                proc_.redoEdit();
            else
                proc_.undoEdit();
            refreshFromProcessorNow();
            return true;
        }
    }
    return false;
}

juce::String OpenVanguardEditor::runFullEditorAudit() const
{
    if (panel_ == nullptr || toolbar_ == nullptr)
        return "Missing panel or toolbar";

    // 1. Panel controls bounds, pairwise overlap, and 100% tooltip audit
    const auto panelErr = panel_->runGeometryAndTooltipAudit();
    if (panelErr.isNotEmpty())
        return "Panel audit failed: " + panelErr;

    // 2. Toolbar controls bounds, pairwise overlap, and 100% tooltip audit
    const auto tbBounds = toolbar_->getLocalBounds();
    std::vector<const juce::Component *> tbKids;
    for (const auto *c : toolbar_->getChildren()) {
        if (c == nullptr || !c->isVisible())
            continue;
        if (!tbBounds.contains(c->getBounds()))
            return "Toolbar child out of bounds: " + c->getTitle();
        if (const auto *tc = dynamic_cast<const juce::TooltipClient *>(c)) {
            if (const_cast<juce::TooltipClient *>(tc)->getTooltip().trim().isEmpty())
                return "Toolbar control missing tooltip: " + c->getTitle();
        }
        tbKids.push_back(c);
    }
    for (size_t i = 0; i < tbKids.size(); ++i) {
        for (size_t j = i + 1; j < tbKids.size(); ++j) {
            if (tbKids[i]->getBounds().intersects(tbKids[j]->getBounds())) {
                return "Toolbar overlap between '" + tbKids[i]->getTitle() + "' and '" + tbKids[j]->getTitle() + "'";
            }
        }
    }

    // 3. Top-level stage bands (toolbar, panel, hoverBar) must never overlap
    if (toolbar_->getBounds().intersects(panel_->getBounds())
        || panel_->getBounds().intersects(hoverBar_.getBounds())) {
        return "Stage band overlap between toolbar, panel, and hoverBar";
    }

    return {};
}

} // namespace vanguard_plugin
