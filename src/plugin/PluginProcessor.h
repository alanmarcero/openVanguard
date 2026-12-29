/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardEngine.h"
#include "plugin/VanguardParams.h"
#include "preset/VanguardFxb.h"
#include "suite/AbSlots.h"
#include "suite/AnalogUnisonStrip.h"
#include "suite/ExtendedSettings.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/PostFxRack.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace vanguard_plugin
{

struct ProcessorOptions
{
    bool disableLastSession = false;
    juce::File isolatedDataDir;
};

struct UiTelemetrySnapshot
{
    vanguard::VanguardEngine::Telemetry engine{};
    uint64_t heldNotesLo = 0u;
    uint64_t heldNotesHi = 0u;
    int pitchBend14 = 8192;
    int modWheel7 = 0;
    float limiterPeakL = 0.0f;
    float limiterPeakR = 0.0f;
    float limiterGrDb = 0.0f;
    bool limiterClipped = false;
    float cpuPct = 0.0f;
    double bpm = 138.0;
};

class OpenVanguardProcessor final : public juce::AudioProcessor,
                                    private juce::AudioProcessorValueTreeState::Listener
{
public:
    static ProcessorOptions &globalDefaultOptions() noexcept;

    OpenVanguardProcessor();
    explicit OpenVanguardProcessor(const ProcessorOptions &opts);
    ~OpenVanguardProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages) override;
    void processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages) override;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "openValkyrie"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    // Finite 20.0 s tail covering max ADSR release + delay + lush hall reverb (SUITE-022).
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String &newName) override;

    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

    // Lock-free UI -> Audio performance commands
    void sendUiNoteOn(int midiNote, int velocity7) noexcept;
    void sendUiNoteOff(int midiNote) noexcept;
    void sendUiPitchBend(int value14) noexcept;
    void sendUiModWheel(int value7) noexcept;
    void sendUiSustain(bool down) noexcept;
    void triggerPanic() noexcept;

    // Patch & Bank operations (message thread)
    bool importBankOrPatchFile(const juce::File &file, juce::String &outMessage);
    bool exportCurrentPatchFxp(const juce::File &file) const;
    bool exportCurrentBankFxb(const juce::File &file) const;
    bool exportBankByIdFxb(const juce::String &bankId, const juce::File &file) const;
    bool exportUserBanksZip(const juce::File &zipFile) const;
    void selectBankPatch(const juce::String &bankId, int slotIndex);
    void stepPatch(int delta);
    void loadInitPatch();
    void loadMutatedPatch(float amount01);
    void revertCurrentPatch();
    void saveUserPatchAs(const juce::String &patchName, const juce::String &category);
    void savePatchToUserBank(const juce::String &patchName, const juce::String &category,
                             bool saveAsNew, const juce::String &preferredBankId = {});
    void createUserBank(const juce::String &bankName);
    void renameUserBank(const juce::String &bankId, const juce::String &newName);
    void duplicateUserBank(const juce::String &bankId);
    void deleteUserBank(const juce::String &bankId);
    void renameUserPatch(const juce::String &bankId, int slotIndex, const juce::String &newName);
    void duplicateUserPatch(const juce::String &bankId, int slotIndex);
    void deleteUserPatch(const juce::String &bankId, int slotIndex);
    void copyPatchToClipboard();
    void pastePatchFromClipboard();
    void rescanUserBanks();

    // Toolbar Drag WAV & Drag MIDI (SUITE-040)
    juce::File renderPreviewWavFile();
    juce::File renderPatternMidiFile();

    // Undo / Redo / A-B Compare / Extended Settings
    void selectAbSlot(int slot);
    void copyAbSlot();
    int activeAbSlot() const noexcept { return abSlots_.activeSlot(); }
    void undoEdit();
    void redoEdit();
    bool canUndo() const noexcept { return undo_.canUndo(); }
    bool canRedo() const noexcept { return undo_.canRedo(); }
    void pushUndoSnapshot(const juce::String &tag = {});

    void applyExtendedSettings(const suite::ExtendedSettings &s, bool persistDefaults = false);
    void saveDefaultSettings();
    void setMasterVolumeDbFromUi(float db);
    float masterVolumeDb() const noexcept;

    void setKeyboardVisible(bool visible) noexcept;
    bool isKeyboardVisible() const noexcept { return keyboardVisible_.load(std::memory_order_acquire); }
    bool isPatchDirty() const noexcept { return patchDirty_.load(std::memory_order_acquire); }

    juce::String currentPatchName() const;
    juce::String currentBankId() const;
    int currentPatchIndex() const noexcept { return currentPatchIdx_; }

    // Wait-free telemetry read + showcase helper for deterministic screenshot tool
    const UiTelemetrySnapshot &readTelemetry() noexcept { return telemetryBuf_.read(); }
    vanguard::VanguardPatch snapshotCurrentPatchFromApvts() const noexcept;
    void setShowcaseTelemetry(uint64_t heldLo, uint64_t heldHi, int bend14, int mod7,
                              const std::array<float, 256> &scopeWave, int gateStep, int activeVoices) noexcept;

    juce::AudioProcessorValueTreeState &apvts() noexcept { return apvts_; }
    MidiCcMapping &midiCc() noexcept { return midiCc_; }
    suite::ExtendedSettings &extendedSettings() noexcept { return settings_; }
    const suite::ExtendedSettings &extendedSettings() const noexcept { return settings_; }
    suite::PatchBankManager &patchManager() noexcept { return patchManager_; }
    const suite::MtsEspClient &mtsClient() const noexcept { return mtsClient_; }

    void syncPendingMidiProgramOnMessageThread();

private:
    struct UiCmd
    {
        enum class Type : uint8_t { NoteOn = 0, NoteOff, PitchBend, ModWheel, Sustain, Panic };
        Type type = Type::Panic;
        uint8_t a = 0u;
        uint8_t b = 0u;
        int16_t v16 = 0;
    };

    struct StoredBank
    {
        juce::String id;
        juce::String name;
        suite::BankKind kind = suite::BankKind::Factory;
        bool readOnly = true;
        bool fromDiskScan = false;
        juce::File folderPath;
        std::vector<vanguard::VanguardPatch> patches;
        std::vector<juce::File> patchFiles;
    };

    struct FastParamRef
    {
        std::atomic<float> *raw = nullptr;
        const MidiCcMapping::Entry *ccEntry = nullptr;

        void bind(juce::AudioProcessorValueTreeState &state, const MidiCcMapping &cc, const char *id) noexcept
        {
            raw = state.getRawParameterValue(id);
            ccEntry = cc.findEntry(raw);
        }

        float read() const noexcept
        {
            return MidiCcMapping::valueForEntry(ccEntry, raw);
        }

        int readInt() const noexcept
        {
            return static_cast<int>(std::lround(read()));
        }

        bool readBool() const noexcept
        {
            return read() >= 0.5f;
        }
    };

    struct AllParamRefs
    {
        std::array<FastParamRef, 3> oscWave, oscSemi, oscFine, oscPw, oscLevel, oscMute;
        FastParamRef oscFatness, oscVcs, oscFreePhase, oscCharacter;
        FastParamRef voiceMode, glideTime, glideOffset, maxPoly, bendRange;
        FastParamRef fltType, fltCutoff, fltReso, fltKeytrack, fltDrive;
        FastParamRef env1A, env1D, env1S, env1R, env1Vel, env1Cutoff, env1Pitch, env1Pwm;
        FastParamRef env2A, env2D, env2S, env2R, env2Pitch, env2Pwm, env2Cutoff, env2Reso;
        std::array<FastParamRef, 3> lfoWave, lfoRate, lfoSync, lfoPitch, lfoPwm, lfoCutoff, lfoRetrig;
        FastParamRef arpOn, arpHold, arpMode, arpOctaves, arpSync, arpGate;
        FastParamRef gateOn, gateSpeed, gateStereo, gateSteps, gateMaskL, gateMaskR, gateExtL, gateExtR;
        FastParamRef gateContour, gateMix, gateWet, gateVel;
        FastParamRef ampDrive, ampVol, ampPan, ampSpread, ampVel;
        FastParamRef dlyOn, dlyMode, dlyLeft, dlyRight, dlyFb, dlyWiden, dlyDamp, dlyMix;
        FastParamRef revOn, revLush, revPreDelay, revSize, revDamp, revWidth, revMix;
        FastParamRef masterVolDb;
        std::array<FastParamRef, 8> macros;
    };

    void bindAllParams() noexcept;
    void parameterChanged(const juce::String &parameterID, float newValue) override;
    vanguard::VanguardPatch readPatchRt() const noexcept;
    void applyPatchToApvts(const vanguard::VanguardPatch &patch, bool respectLocks);
    juce::MemoryBlock captureCompactState();
    void restoreCompactState(const juce::MemoryBlock &mb);

    juce::File settingsFile() const;
    juce::File userBanksRoot() const;
    void loadFactoryBanks();
    void scanDiskUserBanks();
    void rebuildPatchManager();
    const StoredBank *findBank(const juce::String &id) const noexcept;
    StoredBank *findBankMut(const juce::String &id) noexcept;
    std::vector<vanguard::VanguardPatch> loadPatchesFromFile(const juce::File &file) const;

    void drainUiCommandsRt() noexcept;
    void handleMidiEventRt(const juce::MidiMessage &msg) noexcept;
    void updateHeldBitmaskRt(int note, bool down) noexcept;
    void updateReportedLatency();
    static void arpMidiOutTrampoline(void *ctx, int sampleOffset, int midiNote, float vel01, bool isNoteOn) noexcept;

    ProcessorOptions opts_;
    juce::AudioProcessorValueTreeState apvts_;
    MidiCcMapping midiCc_;
    AllParamRefs refs_{};
    suite::AnalogUnisonParamRefs unisonRefs_{};
    suite::ExtendedSettings settings_;
    suite::TuningTable tuningTable_;
    suite::MtsEspClient mtsClient_;
    suite::PatchBankManager patchManager_;
    suite::AbCompareSlots abSlots_;
    suite::StateUndoManager undo_;
    std::unique_ptr<suite::LastSessionState> lastSession_;

    vanguard::VanguardEngine engine_;
    suite::PostFxRack postFx_;
    suite::SafetyLimiter limiter_;
    juce::MidiBuffer arpMidiOutScratch_;

    suite::SpscRing<UiCmd, 256> uiQueue_;
    suite::TripleBuffer<UiTelemetrySnapshot> telemetryBuf_;
    suite::TripleBuffer<suite::RtSettings> rtSettingsBuf_;
    suite::TripleBuffer<std::array<float, 128>> tuningBuf_;

    mutable std::mutex bankMutex_;
    std::vector<StoredBank> banks_;
    juce::String currentBankId_{"vanguard_alan_m"};
    int currentPatchIdx_ = 0;
    vanguard::VanguardPatch loadedBasePatch_;
    vanguard::VanguardPatch clipboardPatch_;
    bool hasClipboardPatch_ = false;

    std::atomic<bool> suppressListener_{false};
    std::atomic<bool> patchDirty_{false};
    std::atomic<bool> keyboardVisible_{true};
    std::atomic<bool> showcaseFrozen_{false};
    std::atomic<int> pendingMidiBankMsb_{-1};
    std::atomic<int> pendingMidiBankLsb_{-1};
    std::atomic<int> pendingMidiProgram_{-1};

    // Audio-thread state
    double sampleRate_ = 48000.0;
    uint64_t rtHeldLo_ = 0u;
    uint64_t rtHeldHi_ = 0u;
    std::array<std::array<int8_t, 128>, 16> rtActiveNoteMap_{};
    bool bypassReleased_ = false;
    int rtPitchBend14_ = 8192;
    int rtModWheel7_ = 0;
    int rtBankMsb_ = 0;
    int rtBankLsb_ = 0;
    float rtCpuSmoothed_ = 0.0f;
    bool rtMidiOutEnabled_ = false;
    std::array<float, vanguard::kNumVgrdParams> rtRawVgrd_{};
    bool rtHasRawVgrd_ = false;

    void clearActiveNoteMapRt() noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenVanguardProcessor)
};

} // namespace vanguard_plugin
