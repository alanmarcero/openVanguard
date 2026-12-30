/* SPDX-License-Identifier: MPL-2.0 */
#include "plugin/PluginProcessor.h"
#include "plugin/PluginEditor.h"
#include "VanguardBinaryData.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace vanguard_plugin
{

namespace
{

constexpr int64_t kMaxFxbBytes = 16LL * 1024LL * 1024LL;

void extractRarWithSystemTar(const juce::File &rarFile, const juce::File &destDir, std::vector<juce::File> &outFxb)
{
    if (!rarFile.existsAsFile() || rarFile.getSize() <= 0 || rarFile.getSize() > kMaxFxbBytes)
        return;
    const juce::File bsdtar("/usr/bin/bsdtar");
    const juce::File tarExe = bsdtar.existsAsFile() ? bsdtar : juce::File("/usr/bin/tar");
    if (!tarExe.existsAsFile())
        return;

    destDir.createDirectory();
    juce::ChildProcess proc;
    juce::StringArray args;
    args.add(tarExe.getFullPathName());
    args.add("-xf");
    args.add(rarFile.getFullPathName());
    args.add("-C");
    args.add(destDir.getFullPathName());
    if (proc.start(args)) {
        proc.waitForProcessToFinish(4000);
        for (const auto &f : destDir.findChildFiles(juce::File::findFiles, true)) {
            const auto ext = f.getFileExtension().toLowerCase();
            if (ext == ".fxb" || ext == ".fxp")
                outFxb.push_back(f);
        }
    }
}

} // namespace

ProcessorOptions &OpenVanguardProcessor::globalDefaultOptions() noexcept
{
    static ProcessorOptions opts;
    return opts;
}

OpenVanguardProcessor::OpenVanguardProcessor()
    : OpenVanguardProcessor(globalDefaultOptions())
{
}

OpenVanguardProcessor::OpenVanguardProcessor(const ProcessorOptions &opts)
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      opts_(opts),
      apvts_(*this, nullptr, "OpenVanguardParams", createParameterLayout()),
      midiCc_(apvts_),
      patchManager_("openValkyrie")
{
    bindAllParams();
    unisonRefs_.bind(apvts_);

    for (auto *param : getParameters()) {
        if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(param))
            apvts_.addParameterListener(ranged->paramID, this);
    }

    if (opts_.isolatedDataDir != juce::File()) {
        opts_.isolatedDataDir.createDirectory();
        patchManager_.setDatabaseFile(opts_.isolatedDataDir.getChildFile("patch-db.json"));
    } else if (wrapperType != wrapperType_Undefined) {
        patchManager_.loadDatabase();
    }

    settings_.qwertyCaptureEnabled = (wrapperType == wrapperType_Standalone);
    settings_.loadDefaults("openValkyrie", settingsFile());
    if (wrapperType != wrapperType_Standalone && !settings_.qwertyCaptureEnabled)
        settings_.qwertyCaptureEnabled = false;

    keyboardVisible_.store(settings_.keyboardVisible, std::memory_order_release);
    engine_.setMidiOutCallback(&OpenVanguardProcessor::arpMidiOutTrampoline, this);
    limiter_.prepare(48000.0);
    postFx_.prepare(48000.0);

    applyExtendedSettings(settings_, false);

    // Load bundled 128-patch Alan M Vanguard Bank A immediately in constructor (SUITE-035)
    loadFactoryBanks();
    selectBankPatch("vanguard_alan_m", 0);

    const auto defUri = patchManager_.defaultPatchUri();
    if (defUri.isNotEmpty()) {
        if (const auto *rec = patchManager_.findByUri(defUri))
            selectBankPatch(rec->bankId, rec->slotIndex);
    }

    const auto initBlock = captureCompactState();
    abSlots_.captureCurrentIntoActive(initBlock);
    undo_.reset(initBlock);

    // Publish initial clean telemetry snapshot so UI constructor reads valid patch & waveform state immediately
    UiTelemetrySnapshot snap{};
    snap.bpm = 138.0;
    vanguard::VanguardOscillator::renderWavePreview(loadedBasePatch_.osc[0].wave, loadedBasePatch_.osc[0].pw,
                                                    snap.engine.scope.data(), vanguard::VanguardEngine::kScopeSize);
    telemetryBuf_.publish(snap);

    if (!opts_.disableLastSession && opts_.isolatedDataDir == juce::File()) {
        lastSession_ = std::make_unique<suite::LastSessionState>(*this, "openValkyrie");
        lastSession_->initialize();
    }
}

OpenVanguardProcessor::~OpenVanguardProcessor()
{
    if (lastSession_ != nullptr)
        lastSession_->shutdown();
    for (auto *param : getParameters()) {
        if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(param))
            apvts_.removeParameterListener(ranged->paramID, this);
    }
}

void OpenVanguardProcessor::bindAllParams() noexcept
{
    for (int i = 0; i < 3; ++i) {
        refs_.oscWave[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscWave[i]);
        refs_.oscSemi[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscSemi[i]);
        refs_.oscFine[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscFine[i]);
        refs_.oscPw[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscPw[i]);
        refs_.oscLevel[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscLevel[i]);
        refs_.oscMute[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kOscMute[i]);

        refs_.lfoWave[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoWave[i]);
        refs_.lfoRate[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoRate[i]);
        refs_.lfoSync[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoSync[i]);
        refs_.lfoPitch[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoPitch[i]);
        refs_.lfoPwm[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoPwm[i]);
        refs_.lfoCutoff[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoCutoff[i]);
        refs_.lfoRetrig[static_cast<size_t>(i)].bind(apvts_, midiCc_, pid::kLfoRetrig[i]);
    }

    refs_.oscFatness.bind(apvts_, midiCc_, pid::kOscFatness);
    refs_.oscVcs.bind(apvts_, midiCc_, pid::kOscVcs);
    refs_.oscFreePhase.bind(apvts_, midiCc_, pid::kOscFreePhase);
    refs_.oscCharacter.bind(apvts_, midiCc_, pid::kOscCharacter);
    refs_.voiceMode.bind(apvts_, midiCc_, pid::kVoiceMode);
    refs_.glideTime.bind(apvts_, midiCc_, pid::kGlideTime);
    refs_.glideOffset.bind(apvts_, midiCc_, pid::kGlideOffset);
    refs_.maxPoly.bind(apvts_, midiCc_, pid::kMaxPoly);
    refs_.bendRange.bind(apvts_, midiCc_, pid::kBendRange);

    refs_.fltType.bind(apvts_, midiCc_, pid::kFltType);
    refs_.fltCutoff.bind(apvts_, midiCc_, pid::kFltCutoff);
    refs_.fltReso.bind(apvts_, midiCc_, pid::kFltReso);
    refs_.fltKeytrack.bind(apvts_, midiCc_, pid::kFltKeytrack);
    refs_.fltDrive.bind(apvts_, midiCc_, pid::kFltDrive);

    refs_.env1A.bind(apvts_, midiCc_, pid::kEnv1A);
    refs_.env1D.bind(apvts_, midiCc_, pid::kEnv1D);
    refs_.env1S.bind(apvts_, midiCc_, pid::kEnv1S);
    refs_.env1R.bind(apvts_, midiCc_, pid::kEnv1R);
    refs_.env1Vel.bind(apvts_, midiCc_, pid::kEnv1Vel);
    refs_.env1Cutoff.bind(apvts_, midiCc_, pid::kEnv1Cutoff);
    refs_.env1Pitch.bind(apvts_, midiCc_, pid::kEnv1Pitch);
    refs_.env1Pwm.bind(apvts_, midiCc_, pid::kEnv1Pwm);

    refs_.env2A.bind(apvts_, midiCc_, pid::kEnv2A);
    refs_.env2D.bind(apvts_, midiCc_, pid::kEnv2D);
    refs_.env2S.bind(apvts_, midiCc_, pid::kEnv2S);
    refs_.env2R.bind(apvts_, midiCc_, pid::kEnv2R);
    refs_.env2Pitch.bind(apvts_, midiCc_, pid::kEnv2Pitch);
    refs_.env2Pwm.bind(apvts_, midiCc_, pid::kEnv2Pwm);
    refs_.env2Cutoff.bind(apvts_, midiCc_, pid::kEnv2Cutoff);
    refs_.env2Reso.bind(apvts_, midiCc_, pid::kEnv2Reso);

    refs_.arpOn.bind(apvts_, midiCc_, pid::kArpOn);
    refs_.arpHold.bind(apvts_, midiCc_, pid::kArpHold);
    refs_.arpMode.bind(apvts_, midiCc_, pid::kArpMode);
    refs_.arpOctaves.bind(apvts_, midiCc_, pid::kArpOctaves);
    refs_.arpSync.bind(apvts_, midiCc_, pid::kArpSync);
    refs_.arpGate.bind(apvts_, midiCc_, pid::kArpGate);

    refs_.gateOn.bind(apvts_, midiCc_, pid::kGateOn);
    refs_.gateSpeed.bind(apvts_, midiCc_, pid::kGateSpeed);
    refs_.gateStereo.bind(apvts_, midiCc_, pid::kGateStereo);
    refs_.gateSteps.bind(apvts_, midiCc_, pid::kGateSteps);
    refs_.gateMaskL.bind(apvts_, midiCc_, pid::kGateMaskL);
    refs_.gateMaskR.bind(apvts_, midiCc_, pid::kGateMaskR);
    refs_.gateExtL.bind(apvts_, midiCc_, pid::kGateExtL);
    refs_.gateExtR.bind(apvts_, midiCc_, pid::kGateExtR);
    refs_.gateContour.bind(apvts_, midiCc_, pid::kGateContour);
    refs_.gateMix.bind(apvts_, midiCc_, pid::kGateMix);
    refs_.gateWet.bind(apvts_, midiCc_, pid::kGateWet);
    refs_.gateVel.bind(apvts_, midiCc_, pid::kGateVel);

    refs_.ampDrive.bind(apvts_, midiCc_, pid::kAmpDrive);
    refs_.ampVol.bind(apvts_, midiCc_, pid::kAmpVol);
    refs_.ampPan.bind(apvts_, midiCc_, pid::kAmpPan);
    refs_.ampSpread.bind(apvts_, midiCc_, pid::kAmpSpread);
    refs_.ampVel.bind(apvts_, midiCc_, pid::kAmpVel);

    refs_.dlyOn.bind(apvts_, midiCc_, pid::kDlyOn);
    refs_.dlyMode.bind(apvts_, midiCc_, pid::kDlyMode);
    refs_.dlyLeft.bind(apvts_, midiCc_, pid::kDlyLeft);
    refs_.dlyRight.bind(apvts_, midiCc_, pid::kDlyRight);
    refs_.dlyFb.bind(apvts_, midiCc_, pid::kDlyFb);
    refs_.dlyWiden.bind(apvts_, midiCc_, pid::kDlyWiden);
    refs_.dlyDamp.bind(apvts_, midiCc_, pid::kDlyDamp);
    refs_.dlyMix.bind(apvts_, midiCc_, pid::kDlyMix);

    refs_.revOn.bind(apvts_, midiCc_, pid::kRevOn);
    refs_.revLush.bind(apvts_, midiCc_, pid::kRevLush);
    refs_.revPreDelay.bind(apvts_, midiCc_, pid::kRevPreDelay);
    refs_.revSize.bind(apvts_, midiCc_, pid::kRevSize);
    refs_.revDamp.bind(apvts_, midiCc_, pid::kRevDamp);
    refs_.revWidth.bind(apvts_, midiCc_, pid::kRevWidth);
    refs_.revMix.bind(apvts_, midiCc_, pid::kRevMix);

    refs_.masterVolDb.bind(apvts_, midiCc_, pid::kMasterVolDb);
    for (int m = 0; m < 8; ++m)
        refs_.macros[static_cast<size_t>(m)].bind(apvts_, midiCc_, macroParamId(m).toRawUTF8());
}

void OpenVanguardProcessor::parameterChanged(const juce::String &parameterID, float newValue)
{
    if (parameterID == pid::kMasterVolDb) {
        limiter_.setMasterVolumeDb(newValue);
        return;
    }
    if (suppressListener_.load(std::memory_order_acquire))
        return;
    patchDirty_.store(true, std::memory_order_release);
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

vanguard::VanguardPatch OpenVanguardProcessor::readPatchRt() const noexcept
{
    vanguard::VanguardPatch p;
    p.rawVgrd = rtRawVgrd_;
    p.hasRawVgrd = rtHasRawVgrd_;

    for (int o = 0; o < 3; ++o) {
        const size_t i = static_cast<size_t>(o);
        p.osc[i].wave = std::clamp(refs_.oscWave[i].readInt(), 0, vanguard::kNumTotalWaves - 1);
        p.osc[i].semitone = std::clamp(refs_.oscSemi[i].readInt(), -36, 36);
        p.osc[i].fineCents = std::clamp(refs_.oscFine[i].read(), -50.0f, 50.0f);
        p.osc[i].pw = std::clamp(refs_.oscPw[i].read(), 0.0f, 1.0f);
        p.osc[i].level = std::clamp(refs_.oscLevel[i].read(), 0.0f, 1.0f);
        p.osc[i].mute = refs_.oscMute[i].readBool();
    }

    p.fatness = std::clamp(refs_.oscFatness.read(), 0.0f, 1.0f);
    p.vcsVoices = std::clamp(refs_.oscVcs.readInt(), 1, 10);
    p.freePhase = refs_.oscFreePhase.readBool();
    p.characterMode = std::clamp(refs_.oscCharacter.readInt(), 0, 1);
    p.voiceMode = std::clamp(refs_.voiceMode.readInt(), 0, 2);
    p.glideTime = std::clamp(refs_.glideTime.read(), 0.0f, 1.0f);
    p.glideOffset = std::clamp(refs_.glideOffset.readInt(), 0, 12);
    p.maxPolyphony = std::clamp(refs_.maxPoly.readInt(), 1, 32);
    p.bendRange = std::clamp(refs_.bendRange.readInt(), 1, 24);

    p.filter.type = std::clamp(refs_.fltType.readInt(), 0, vanguard::kNumFilterTypes - 1);
    p.filter.cutoffHz = std::clamp(refs_.fltCutoff.read(), 20.0f, 20000.0f);
    p.filter.resonance = std::clamp(refs_.fltReso.read(), 0.0f, 1.0f);
    p.filter.keytrack = std::clamp(refs_.fltKeytrack.read(), 0.0f, 1.0f);
    p.filter.drive = std::clamp(refs_.fltDrive.read(), 0.0f, 1.0f);

    p.env1.attack = std::clamp(refs_.env1A.read(), 0.0f, 1.0f);
    p.env1.decay = std::clamp(refs_.env1D.read(), 0.0f, 1.0f);
    p.env1.sustain = std::clamp(refs_.env1S.read(), 0.0f, 1.0f);
    p.env1.release = std::clamp(refs_.env1R.read(), 0.0f, 1.0f);
    p.env1.velSens = std::clamp(refs_.env1Vel.read(), 0.0f, 1.0f);
    p.env1.toCutoff = std::clamp(refs_.env1Cutoff.read(), -1.0f, 1.0f);
    p.env1.toPitch = std::clamp(refs_.env1Pitch.read(), -1.0f, 1.0f);
    p.env1.toPwm = std::clamp(refs_.env1Pwm.read(), -1.0f, 1.0f);

    p.env2.attack = std::clamp(refs_.env2A.read(), 0.0f, 1.0f);
    p.env2.decay = std::clamp(refs_.env2D.read(), 0.0f, 1.0f);
    p.env2.sustain = std::clamp(refs_.env2S.read(), 0.0f, 1.0f);
    p.env2.release = std::clamp(refs_.env2R.read(), 0.0f, 1.0f);
    p.env2.toPitch = std::clamp(refs_.env2Pitch.read(), -1.0f, 1.0f);
    p.env2.toPwm = std::clamp(refs_.env2Pwm.read(), -1.0f, 1.0f);
    p.env2.toCutoff = std::clamp(refs_.env2Cutoff.read(), -1.0f, 1.0f);
    p.env2.toReso = std::clamp(refs_.env2Reso.read(), -1.0f, 1.0f);

    for (int l = 0; l < 3; ++l) {
        const size_t i = static_cast<size_t>(l);
        p.lfo[i].wave = std::clamp(refs_.lfoWave[i].readInt(), 0, 4);
        p.lfo[i].rate = std::clamp(refs_.lfoRate[i].read(), 0.0f, 1.0f);
        p.lfo[i].syncDiv = std::clamp(refs_.lfoSync[i].readInt(), 0, 13);
        p.lfo[i].toPitch = std::clamp(refs_.lfoPitch[i].read(), -1.0f, 1.0f);
        p.lfo[i].toPwm = std::clamp(refs_.lfoPwm[i].read(), -1.0f, 1.0f);
        p.lfo[i].toCutoff = std::clamp(refs_.lfoCutoff[i].read(), -1.0f, 1.0f);
        p.lfo[i].retrig = refs_.lfoRetrig[i].readBool();
    }

    p.arp.on = refs_.arpOn.readBool();
    p.arp.hold = refs_.arpHold.readBool();
    p.arp.mode = std::clamp(refs_.arpMode.readInt(), 0, 4);
    p.arp.octaves = std::clamp(refs_.arpOctaves.readInt(), 1, 5);
    p.arp.syncDiv = std::clamp(refs_.arpSync.readInt(), 1, 13);
    p.arp.gate = std::clamp(refs_.arpGate.read(), 0.25f, 1.0f);

    p.gate.on = refs_.gateOn.readBool();
    p.gate.speedDiv = std::clamp(refs_.gateSpeed.readInt(), 0, 3);
    p.gate.stereo = refs_.gateStereo.readBool();
    p.gate.numSteps = (refs_.gateSteps.readInt() > 0) ? 32 : 16;
    p.gate.maskL16 = static_cast<uint16_t>(std::clamp(refs_.gateMaskL.readInt(), 0, 65535));
    p.gate.maskR16 = static_cast<uint16_t>(std::clamp(refs_.gateMaskR.readInt(), 0, 65535));
    p.gate.extL16 = static_cast<uint16_t>(std::clamp(refs_.gateExtL.readInt(), 0, 65535));
    p.gate.extR16 = static_cast<uint16_t>(std::clamp(refs_.gateExtR.readInt(), 0, 65535));
    p.gate.contour = std::clamp(refs_.gateContour.read(), 0.0f, 1.0f);
    p.gate.mix = std::clamp(refs_.gateMix.read(), 0.0f, 1.0f);
    p.gate.wetLevel = std::clamp(refs_.gateWet.read(), 0.0f, 1.0f);
    p.gate.velSens = std::clamp(refs_.gateVel.read(), 0.0f, 1.0f);

    p.amp.drive = std::clamp(refs_.ampDrive.read(), 0.0f, 1.0f);
    p.amp.volume = std::clamp(refs_.ampVol.read(), 0.0f, 1.0f);
    p.amp.pan = std::clamp(refs_.ampPan.read(), 0.0f, 1.0f);
    p.amp.spread = std::clamp(refs_.ampSpread.read(), 0.0f, 1.0f);
    p.amp.velSens = std::clamp(refs_.ampVel.read(), 0.0f, 1.0f);

    p.delay.on = refs_.dlyOn.readBool();
    p.delay.mode = std::clamp(refs_.dlyMode.readInt(), 0, 3);
    p.delay.leftSync = std::clamp(refs_.dlyLeft.readInt(), 1, 13);
    p.delay.rightSync = std::clamp(refs_.dlyRight.readInt(), 1, 13);
    p.delay.feedback = std::clamp(refs_.dlyFb.read(), 0.0f, 0.92f);
    p.delay.widen = std::clamp(refs_.dlyWiden.read(), 0.0f, 1.0f);
    p.delay.damp = std::clamp(refs_.dlyDamp.read(), 0.0f, 1.0f);
    p.delay.mix = std::clamp(refs_.dlyMix.read(), 0.0f, 1.0f);

    p.reverb.on = refs_.revOn.readBool();
    p.reverb.lushHall = refs_.revLush.readBool();
    p.reverb.preDelay = std::clamp(refs_.revPreDelay.read(), 0.0f, 1.0f);
    p.reverb.roomSize = std::clamp(refs_.revSize.read(), 0.0f, 1.0f);
    p.reverb.damp = std::clamp(refs_.revDamp.read(), 0.0f, 1.0f);
    p.reverb.width = std::clamp(refs_.revWidth.read(), 0.0f, 1.0f);
    p.reverb.mix = std::clamp(refs_.revMix.read(), 0.0f, 1.0f);

    // Performance Macros 1..8 (additive offsets when non-zero; 0.0 preserves exact patch state)
    const float mCut   = std::clamp(refs_.macros[0].read(), 0.0f, 1.0f);
    const float mRes   = std::clamp(refs_.macros[1].read(), 0.0f, 1.0f);
    const float mFat   = std::clamp(refs_.macros[2].read(), 0.0f, 1.0f);
    const float mEnv   = std::clamp(refs_.macros[3].read(), 0.0f, 1.0f);
    const float mDrv   = std::clamp(refs_.macros[4].read(), 0.0f, 1.0f);
    const float mGate  = std::clamp(refs_.macros[5].read(), 0.0f, 1.0f);
    const float mDly   = std::clamp(refs_.macros[6].read(), 0.0f, 1.0f);
    const float mRev   = std::clamp(refs_.macros[7].read(), 0.0f, 1.0f);
    if (mCut > 0.0005f)  p.filter.cutoffHz = std::clamp(p.filter.cutoffHz * std::exp2(mCut * 4.0f), 20.0f, 20000.0f);
    if (mRes > 0.0005f)  p.filter.resonance = std::clamp(p.filter.resonance + mRes * 0.65f, 0.0f, 1.0f);
    if (mFat > 0.0005f) {
        p.fatness = std::clamp(p.fatness + mFat * 0.85f, 0.0f, 1.0f);
        p.vcsVoices = std::max(p.vcsVoices, 2 + static_cast<int>(std::lround(mFat * 6.0f)));
    }
    if (mEnv > 0.0005f) {
        p.env1.toCutoff = std::clamp(p.env1.toCutoff + mEnv * 0.35f, -1.0f, 1.0f);
        p.env2.toCutoff = std::clamp(p.env2.toCutoff + mEnv * 0.55f, -1.0f, 1.0f);
    }
    if (mDrv > 0.0005f) {
        p.filter.drive = std::clamp(p.filter.drive + mDrv * 0.60f, 0.0f, 1.0f);
        p.amp.drive = std::clamp(p.amp.drive + mDrv * 0.55f, 0.0f, 1.0f);
    }
    if (mGate > 0.0005f) {
        p.gate.on = true;
        p.gate.mix = std::clamp(std::max(p.gate.mix, mGate), 0.0f, 1.0f);
    }
    if (mDly > 0.0005f) {
        p.delay.on = true;
        p.delay.mix = std::clamp(p.delay.mix + mDly * 0.60f, 0.0f, 1.0f);
    }
    if (mRev > 0.0005f) {
        p.reverb.on = true;
        p.reverb.mix = std::clamp(p.reverb.mix + mRev * 0.65f, 0.0f, 1.0f);
    }

    return p;
}

vanguard::VanguardPatch OpenVanguardProcessor::snapshotCurrentPatchFromApvts() const noexcept
{
    auto p = readPatchRt();
    p.name = currentPatchName().toStdString();
    return p;
}

void OpenVanguardProcessor::applyPatchToApvts(const vanguard::VanguardPatch &p, bool respectLocks)
{
    suppressListener_.store(true, std::memory_order_release);

    auto setPlain = [&](const char *id, float plainVal) {
        if (respectLocks && midiCc_.isLocked(id))
            return;
        if (auto *param = apvts_.getParameter(id)) {
            const float norm = std::clamp(param->convertTo0to1(plainVal), 0.0f, 1.0f);
            param->setValueNotifyingHost(norm);
        }
    };

    for (int o = 0; o < 3; ++o) {
        const size_t i = static_cast<size_t>(o);
        setPlain(pid::kOscWave[o], static_cast<float>(p.osc[i].wave));
        setPlain(pid::kOscSemi[o], static_cast<float>(p.osc[i].semitone));
        setPlain(pid::kOscFine[o], p.osc[i].fineCents);
        setPlain(pid::kOscPw[o], p.osc[i].pw);
        setPlain(pid::kOscLevel[o], p.osc[i].level);
        setPlain(pid::kOscMute[o], p.osc[i].mute ? 1.0f : 0.0f);
    }

    setPlain(pid::kOscFatness, p.fatness);
    setPlain(pid::kOscVcs, static_cast<float>(p.vcsVoices));
    setPlain(pid::kOscFreePhase, p.freePhase ? 1.0f : 0.0f);
    setPlain(pid::kOscCharacter, static_cast<float>(p.characterMode));
    setPlain(pid::kVoiceMode, static_cast<float>(p.voiceMode));
    setPlain(pid::kGlideTime, p.glideTime);
    setPlain(pid::kGlideOffset, static_cast<float>(p.glideOffset));
    setPlain(pid::kMaxPoly, static_cast<float>(p.maxPolyphony));
    setPlain(pid::kBendRange, static_cast<float>(p.bendRange));

    setPlain(pid::kFltType, static_cast<float>(p.filter.type));
    setPlain(pid::kFltCutoff, p.filter.cutoffHz);
    setPlain(pid::kFltReso, p.filter.resonance);
    setPlain(pid::kFltKeytrack, p.filter.keytrack);
    setPlain(pid::kFltDrive, p.filter.drive);

    setPlain(pid::kEnv1A, p.env1.attack);
    setPlain(pid::kEnv1D, p.env1.decay);
    setPlain(pid::kEnv1S, p.env1.sustain);
    setPlain(pid::kEnv1R, p.env1.release);
    setPlain(pid::kEnv1Vel, p.env1.velSens);
    setPlain(pid::kEnv1Cutoff, p.env1.toCutoff);
    setPlain(pid::kEnv1Pitch, p.env1.toPitch);
    setPlain(pid::kEnv1Pwm, p.env1.toPwm);

    setPlain(pid::kEnv2A, p.env2.attack);
    setPlain(pid::kEnv2D, p.env2.decay);
    setPlain(pid::kEnv2S, p.env2.sustain);
    setPlain(pid::kEnv2R, p.env2.release);
    setPlain(pid::kEnv2Pitch, p.env2.toPitch);
    setPlain(pid::kEnv2Pwm, p.env2.toPwm);
    setPlain(pid::kEnv2Cutoff, p.env2.toCutoff);
    setPlain(pid::kEnv2Reso, p.env2.toReso);

    for (int l = 0; l < 3; ++l) {
        const size_t i = static_cast<size_t>(l);
        setPlain(pid::kLfoWave[l], static_cast<float>(p.lfo[i].wave));
        setPlain(pid::kLfoRate[l], p.lfo[i].rate);
        setPlain(pid::kLfoSync[l], static_cast<float>(p.lfo[i].syncDiv));
        setPlain(pid::kLfoPitch[l], p.lfo[i].toPitch);
        setPlain(pid::kLfoPwm[l], p.lfo[i].toPwm);
        setPlain(pid::kLfoCutoff[l], p.lfo[i].toCutoff);
        setPlain(pid::kLfoRetrig[l], p.lfo[i].retrig ? 1.0f : 0.0f);
    }

    setPlain(pid::kArpOn, p.arp.on ? 1.0f : 0.0f);
    setPlain(pid::kArpHold, p.arp.hold ? 1.0f : 0.0f);
    setPlain(pid::kArpMode, static_cast<float>(p.arp.mode));
    setPlain(pid::kArpOctaves, static_cast<float>(p.arp.octaves));
    setPlain(pid::kArpSync, static_cast<float>(p.arp.syncDiv));
    setPlain(pid::kArpGate, p.arp.gate);

    setPlain(pid::kGateOn, p.gate.on ? 1.0f : 0.0f);
    setPlain(pid::kGateSpeed, static_cast<float>(p.gate.speedDiv));
    setPlain(pid::kGateStereo, p.gate.stereo ? 1.0f : 0.0f);
    setPlain(pid::kGateSteps, (p.gate.numSteps >= 32) ? 1.0f : 0.0f);
    setPlain(pid::kGateMaskL, static_cast<float>(p.gate.maskL16));
    setPlain(pid::kGateMaskR, static_cast<float>(p.gate.maskR16));
    setPlain(pid::kGateExtL, static_cast<float>(p.gate.extL16));
    setPlain(pid::kGateExtR, static_cast<float>(p.gate.extR16));
    setPlain(pid::kGateContour, p.gate.contour);
    setPlain(pid::kGateMix, p.gate.mix);
    setPlain(pid::kGateWet, p.gate.wetLevel);
    setPlain(pid::kGateVel, p.gate.velSens);

    setPlain(pid::kAmpDrive, p.amp.drive);
    setPlain(pid::kAmpVol, p.amp.volume);
    setPlain(pid::kAmpPan, p.amp.pan);
    setPlain(pid::kAmpSpread, p.amp.spread);
    setPlain(pid::kAmpVel, p.amp.velSens);

    setPlain(pid::kDlyOn, p.delay.on ? 1.0f : 0.0f);
    setPlain(pid::kDlyMode, static_cast<float>(p.delay.mode));
    setPlain(pid::kDlyLeft, static_cast<float>(p.delay.leftSync));
    setPlain(pid::kDlyRight, static_cast<float>(p.delay.rightSync));
    setPlain(pid::kDlyFb, p.delay.feedback);
    setPlain(pid::kDlyWiden, p.delay.widen);
    setPlain(pid::kDlyDamp, p.delay.damp);
    setPlain(pid::kDlyMix, p.delay.mix);

    setPlain(pid::kRevOn, p.reverb.on ? 1.0f : 0.0f);
    setPlain(pid::kRevLush, p.reverb.lushHall ? 1.0f : 0.0f);
    setPlain(pid::kRevPreDelay, p.reverb.preDelay);
    setPlain(pid::kRevSize, p.reverb.roomSize);
    setPlain(pid::kRevDamp, p.reverb.damp);
    setPlain(pid::kRevWidth, p.reverb.width);
    setPlain(pid::kRevMix, p.reverb.mix);

    rtRawVgrd_ = p.rawVgrd;
    rtHasRawVgrd_ = p.hasRawVgrd;

    suppressListener_.store(false, std::memory_order_release);
}

void OpenVanguardProcessor::clearActiveNoteMapRt() noexcept
{
    for (auto &ch : rtActiveNoteMap_)
        ch.fill(-1);
}

void OpenVanguardProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sampleRate_ = (std::isfinite(sampleRate) && sampleRate >= 8000.0) ? sampleRate : 48000.0;
    clearActiveNoteMapRt();
    bypassReleased_ = false;
    engine_.prepare(sampleRate_, std::max(64, samplesPerBlock));
    postFx_.prepare(sampleRate_);
    limiter_.prepare(sampleRate_);
    limiter_.setMasterVolumeDb(masterVolumeDb());
    updateReportedLatency();
}

void OpenVanguardProcessor::releaseResources()
{
    clearActiveNoteMapRt();
    rtHeldLo_ = 0u;
    rtHeldHi_ = 0u;
    engine_.allSoundOff();
    postFx_.reset();
    limiter_.reset();
}

bool OpenVanguardProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void OpenVanguardProcessor::arpMidiOutTrampoline(void *ctx, int sampleOffset, int midiNote, float vel01, bool isNoteOn) noexcept
{
    auto *self = static_cast<OpenVanguardProcessor *>(ctx);
    if (self == nullptr || !self->rtMidiOutEnabled_)
        return;
    const uint8_t note = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    const uint8_t vel = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(vel01 * 127.0f)), isNoteOn ? 1 : 0, 127));
    const auto msg = isNoteOn ? juce::MidiMessage::noteOn(1, note, vel) : juce::MidiMessage::noteOff(1, note);
    self->arpMidiOutScratch_.addEvent(msg, std::max(0, sampleOffset));
}

void OpenVanguardProcessor::updateHeldBitmaskRt(int note, bool down) noexcept
{
    if (note < 0 || note > 127)
        return;
    uint64_t &word = (note < 64) ? rtHeldLo_ : rtHeldHi_;
    const uint64_t bit = 1ULL << (note & 63);
    if (down)
        word |= bit;
    else
        word &= ~bit;
}

void OpenVanguardProcessor::drainUiCommandsRt() noexcept
{
    UiCmd cmd;
    while (uiQueue_.pop(cmd)) {
        switch (cmd.type) {
            case UiCmd::Type::NoteOn:
                updateHeldBitmaskRt(cmd.a, true);
                engine_.noteOn(cmd.a, static_cast<float>(std::max<uint8_t>(1u, cmd.b)) / 127.0f);
                break;
            case UiCmd::Type::NoteOff:
                updateHeldBitmaskRt(cmd.a, false);
                engine_.noteOff(cmd.a);
                break;
            case UiCmd::Type::PitchBend:
                rtPitchBend14_ = std::clamp(static_cast<int>(cmd.v16), 0, 16383);
                engine_.setPitchBend((static_cast<float>(rtPitchBend14_) - 8192.0f) / 8192.0f);
                break;
            case UiCmd::Type::ModWheel:
                rtModWheel7_ = std::clamp(static_cast<int>(cmd.a), 0, 127);
                engine_.setModWheel(static_cast<float>(rtModWheel7_) / 127.0f);
                break;
            case UiCmd::Type::Sustain:
                engine_.setSustainPedal(cmd.a != 0u);
                break;
            case UiCmd::Type::Panic:
                rtHeldLo_ = 0u;
                rtHeldHi_ = 0u;
                clearActiveNoteMapRt();
                engine_.allSoundOff();
                postFx_.reset();
                limiter_.reset();
                break;
        }
    }
}

void OpenVanguardProcessor::handleMidiEventRt(const juce::MidiMessage &msg) noexcept
{
    const auto &rtCfg = rtSettingsBuf_.read();
    if (rtCfg.midiChannelFilter > 0 && msg.getChannel() > 0 && msg.getChannel() != rtCfg.midiChannelFilter)
        return;

    const int ch = std::clamp(msg.getChannel() - 1, 0, 15);
    const auto scaleType = static_cast<suite::ScaleLockType>(std::clamp(rtCfg.scaleLockType, 0, 11));

    if (msg.isNoteOn()) {
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        const int prevMapped = rtActiveNoteMap_[static_cast<size_t>(ch)][static_cast<size_t>(rawNote)];
        if (prevMapped >= 0) {
            updateHeldBitmaskRt(prevMapped, false);
            engine_.noteOff(prevMapped, ch);
        }
        const int note = suite::applyScaleLock(rawNote, rtCfg.scaleLockRoot, scaleType);
        rtActiveNoteMap_[static_cast<size_t>(ch)][static_cast<size_t>(rawNote)] = static_cast<int8_t>(note);
        const float rawVel = static_cast<float>(msg.getVelocity()) / 127.0f;
        const float shapedVel = suite::shapeCurve01(rawVel, rtCfg.velocityCurve);
        updateHeldBitmaskRt(note, true);
        engine_.noteOn(note, std::max(0.01f, shapedVel), ch);
        return;
    }
    if (msg.isNoteOff()) {
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        const int prevMapped = rtActiveNoteMap_[static_cast<size_t>(ch)][static_cast<size_t>(rawNote)];
        const int note = (prevMapped >= 0) ? prevMapped : suite::applyScaleLock(rawNote, rtCfg.scaleLockRoot, scaleType);
        rtActiveNoteMap_[static_cast<size_t>(ch)][static_cast<size_t>(rawNote)] = -1;
        updateHeldBitmaskRt(note, false);
        engine_.noteOff(note, ch);
        return;
    }
    if (msg.isPitchWheel()) {
        rtPitchBend14_ = msg.getPitchWheelValue();
        engine_.setPitchBend((static_cast<float>(rtPitchBend14_) - 8192.0f) / 8192.0f);
        return;
    }
    if (msg.isChannelPressure()) {
        const float rawAt = static_cast<float>(msg.getChannelPressureValue()) / 127.0f;
        engine_.setAftertouch(suite::shapeCurve01(rawAt, rtCfg.aftertouchCurve));
        return;
    }
    if (msg.isAftertouch()) {
        const float rawAt = static_cast<float>(msg.getAfterTouchValue()) / 127.0f;
        engine_.setAftertouch(suite::shapeCurve01(rawAt, rtCfg.aftertouchCurve));
        return;
    }
    if (msg.isProgramChange()) {
        if (!rtCfg.ignoreProgramChange) {
            pendingMidiBankMsb_.store(rtBankMsb_, std::memory_order_relaxed);
            pendingMidiBankLsb_.store(rtBankLsb_, std::memory_order_relaxed);
            pendingMidiProgram_.store(msg.getProgramChangeNumber(), std::memory_order_release);
        }
        return;
    }
    if (msg.isController()) {
        const int cc = msg.getControllerNumber();
        const int val = msg.getControllerValue();
        if (cc == 120) {
            rtHeldLo_ = 0u;
            rtHeldHi_ = 0u;
            clearActiveNoteMapRt();
            engine_.allSoundOff();
            postFx_.reset();
            limiter_.reset();
            return;
        }
        if (cc == 121) {
            rtPitchBend14_ = 8192;
            rtModWheel7_ = 0;
            engine_.setPitchBend(0.0f);
            engine_.setModWheel(0.0f);
            engine_.setSustainPedal(false);
            midiCc_.clearPerformance();
            return;
        }
        if (cc == 123) {
            rtHeldLo_ = 0u;
            rtHeldHi_ = 0u;
            clearActiveNoteMapRt();
            engine_.allNotesOff();
            return;
        }
        if (cc >= 120)
            return;

        if (midiCc_.applyCc(cc, val)) {
            if (cc == 64) {
                const bool down = rtCfg.sustainInverted ? (val < 64) : (val >= 64);
                if (!down)
                    engine_.setSustainPedal(false);
            }
            return;
        }

        if (cc == 0) {
            rtBankMsb_ = val;
            return;
        }
        if (cc == 32) {
            rtBankLsb_ = val;
            return;
        }
        if (cc == 64) {
            const bool down = rtCfg.sustainInverted ? (val < 64) : (val >= 64);
            engine_.setSustainPedal(down);
            return;
        }
        if (cc == 1)
            rtModWheel7_ = val;

        engine_.handleMidiCc(cc, val, msg.getChannel() - 1);
    }
}

void OpenVanguardProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    bypassReleased_ = false;
    const double t0 = juce::Time::getMillisecondCounterHiRes();

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    const auto &rtCfg = rtSettingsBuf_.read();
    rtMidiOutEnabled_ = (wrapperType != wrapperType_Standalone) && rtCfg.midiOutEnabled;
    arpMidiOutScratch_.clear();

    // Host transport sync
    double bpm = 138.0;
    bool playing = false;
    double ppq = 0.0;
    if (auto *ph = getPlayHead()) {
        if (const auto pos = ph->getPosition()) {
            if (const auto hostBpm = pos->getBpm())
                bpm = *hostBpm;
            playing = pos->getIsPlaying();
            if (const auto hostPpq = pos->getPpqPosition())
                ppq = *hostPpq;
        }
    }
    engine_.setHostTransport(bpm, playing, ppq);
    engine_.setTuningTable(tuningBuf_.read());
    engine_.setVoicePriorityParams(rtCfg.voiceStealPriority, rtCfg.notePriority, rtCfg.vintageDrift);

    // Sync patch + Built-in Analog Unison params into engine
    auto syncEngineParams = [&]() noexcept {
        auto activePatch = readPatchRt();
        if (rtCfg.pitchBendRangeOverride > 0)
            activePatch.bendRange = rtCfg.pitchBendRangeOverride;
        if (rtCfg.polyphonyLimit > 0)
            activePatch.maxPolyphony = std::clamp(rtCfg.polyphonyLimit, 1, vanguard::VanguardEngine::kMaxVoices);
        if (rtCfg.voiceSpread > 0.001f)
            activePatch.amp.spread = std::clamp(activePatch.amp.spread + rtCfg.voiceSpread * 0.5f, 0.0f, 1.0f);
        engine_.setPatch(activePatch);

        const auto uniSuite = unisonRefs_.readWithCc(midiCc_);
        vanguard::VanguardEngine::UnisonParams engUni;
        engUni.enabled = uniSuite.enabled;
        engUni.model = uniSuite.model;
        engUni.voices = std::clamp(uniSuite.voices, 2, 12);
        engUni.detuneCents = uniSuite.detuneCents;
        engUni.spread = uniSuite.spread;
        engUni.body = uniSuite.body;
        engUni.vintage = uniSuite.vintage;
        engine_.setUnisonParams(engUni);
    };
    syncEngineParams();

    drainUiCommandsRt();

    // Zero-sample block invariant (SUITE-007): process all MIDI events & sample-0 Arp state cleanly!
    if (numSamples <= 0 || numChannels < 1) {
        const auto ccRevBefore = midiCc_.revision();
        for (const auto meta : midiMessages)
            handleMidiEventRt(meta.getMessage());
        if (midiCc_.revision() != ccRevBefore)
            syncEngineParams();
        midiMessages.clear();
        engine_.renderBlock(nullptr, nullptr, 0);
        if (!arpMidiOutScratch_.isEmpty())
            midiMessages.swapWith(arpMidiOutScratch_);
        return;
    }

    buffer.clear();
    float *outL = buffer.getWritePointer(0);
    float *outR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    // Sample-accurate MIDI chunking (with zero-allocation mono folddown when numChannels == 1)
    auto renderSpan = [&](int start, int len) noexcept {
        if (len <= 0)
            return;
        if (outR != nullptr) {
            engine_.renderBlock(outL + start, outR + start, len);
            return;
        }
        std::array<float, 256> tmpL{}, tmpR{};
        int done = 0;
        while (done < len) {
            const int chunk = std::min(256, len - done);
            engine_.renderBlock(tmpL.data(), tmpR.data(), chunk);
            for (int i = 0; i < chunk; ++i)
                outL[start + done + i] = 0.5f * (tmpL[static_cast<size_t>(i)] + tmpR[static_cast<size_t>(i)]);
            done += chunk;
        }
    };

    int cursor = 0;
    for (const auto meta : midiMessages) {
        const int evSample = std::clamp(meta.samplePosition, 0, numSamples);
        if (evSample > cursor) {
            renderSpan(cursor, evSample - cursor);
            cursor = evSample;
        }
        const auto ccRevBefore = midiCc_.revision();
        handleMidiEventRt(meta.getMessage());
        if (midiCc_.revision() != ccRevBefore)
            syncEngineParams();
    }
    if (cursor < numSamples)
        renderSpan(cursor, numSamples - cursor);

    midiMessages.clear();
    if (!arpMidiOutScratch_.isEmpty())
        midiMessages.swapWith(arpMidiOutScratch_);

    float *fxR = (outR != nullptr) ? outR : outL;
    if (rtCfg.postFx.enabled)
        postFx_.process(outL, fxR, numSamples, rtCfg.postFx, bpm);

    const auto effLimMode = suite::SafetyLimiter::effectiveMode(rtCfg.limiterMode, rtCfg.zeroLatencyMode);
    limiter_.setMode(effLimMode);
    limiter_.setMasterVolumeDb(refs_.masterVolDb.read());
    limiter_.setCeilingDb(rtCfg.limiterCeilingDb);
    limiter_.process(outL, fxR, numSamples);

    auto &bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(outL, fxR, numSamples, sampleRate_);
    const float *tapChans[2] = {outL, fxR};
    bridge.tapAudioBlock(tapChans, (outR != nullptr) ? 2 : 1, numSamples);

    const double dtMs = std::max(0.0, juce::Time::getMillisecondCounterHiRes() - t0);
    const double budgetMs = (static_cast<double>(numSamples) * 1000.0) / std::max(8000.0, sampleRate_);
    const float instCpu = (budgetMs > 0.0) ? static_cast<float>(std::clamp((dtMs / budgetMs) * 100.0, 0.0, 100.0)) : 0.0f;
    rtCpuSmoothed_ = 0.90f * rtCpuSmoothed_ + 0.10f * instCpu;

    if (!showcaseFrozen_.load(std::memory_order_relaxed)) {
        UiTelemetrySnapshot snap{};
        snap.engine = engine_.telemetry();
        snap.heldNotesLo = rtHeldLo_;
        snap.heldNotesHi = rtHeldHi_;
        snap.pitchBend14 = rtPitchBend14_;
        snap.modWheel7 = rtModWheel7_;
        snap.limiterPeakL = limiter_.peakL();
        snap.limiterPeakR = limiter_.peakR();
        snap.limiterGrDb = limiter_.gainReductionDb();
        snap.limiterClipped = limiter_.clipped();
        snap.cpuPct = rtCpuSmoothed_;
        snap.bpm = bpm;
        telemetryBuf_.publish(snap);
    }
}

void OpenVanguardProcessor::processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused(midiMessages);
    buffer.clear();

    UiCmd cmd;
    bool stateChanged = !bypassReleased_;
    while (uiQueue_.pop(cmd)) {
        if (cmd.type == UiCmd::Type::PitchBend) {
            rtPitchBend14_ = std::clamp(static_cast<int>(cmd.v16), 0, 16383);
            engine_.setPitchBend((static_cast<float>(rtPitchBend14_) - 8192.0f) / 8192.0f);
            stateChanged = true;
        } else if (cmd.type == UiCmd::Type::ModWheel) {
            rtModWheel7_ = std::clamp(static_cast<int>(cmd.a), 0, 127);
            engine_.setModWheel(static_cast<float>(rtModWheel7_) / 127.0f);
            stateChanged = true;
        }
    }

    if (!bypassReleased_) {
        bypassReleased_ = true;
        rtHeldLo_ = 0u;
        rtHeldHi_ = 0u;
        clearActiveNoteMapRt();
        engine_.allSoundOff();
        postFx_.reset();
        limiter_.reset();
    }

    if (stateChanged && !showcaseFrozen_.load(std::memory_order_relaxed)) {
        UiTelemetrySnapshot snap{};
        snap.engine = engine_.telemetry();
        snap.pitchBend14 = rtPitchBend14_;
        snap.modWheel7 = rtModWheel7_;
        telemetryBuf_.publish(snap);
    }
}

juce::AudioProcessorEditor *OpenVanguardProcessor::createEditor()
{
    return new OpenVanguardEditor(*this);
}

int OpenVanguardProcessor::getNumPrograms()
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    if (const auto *b = findBank(currentBankId_))
        return std::max(1, static_cast<int>(b->patches.size()));
    return 1;
}

int OpenVanguardProcessor::getCurrentProgram()
{
    return currentPatchIdx_;
}

void OpenVanguardProcessor::setCurrentProgram(int index)
{
    selectBankPatch(currentBankId(), index);
}

const juce::String OpenVanguardProcessor::getProgramName(int index)
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    if (const auto *b = findBank(currentBankId_)) {
        if (index >= 0 && index < static_cast<int>(b->patches.size()))
            return juce::String(b->patches[static_cast<size_t>(index)].name);
    }
    return "Init Trance Saw";
}

void OpenVanguardProcessor::changeProgramName(int index, const juce::String &newName)
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    if (auto *b = findBankMut(currentBankId_)) {
        if (index >= 0 && index < static_cast<int>(b->patches.size())) {
            b->patches[static_cast<size_t>(index)].name = newName.trim().substring(0, 27).toStdString();
            if (index == currentPatchIdx_)
                loadedBasePatch_.name = b->patches[static_cast<size_t>(index)].name;
        }
    }
}

juce::MemoryBlock OpenVanguardProcessor::captureCompactState()
{
    auto xml = apvts_.copyState().createXml();
    if (xml == nullptr)
        return {};
    xml->setAttribute("patchName", currentPatchName());
    xml->setAttribute("bankId", currentBankId());
    xml->setAttribute("patchIdx", currentPatchIdx_);
    const auto fxpBytes = vanguard::writeVanguardFxp(snapshotCurrentPatchFromApvts());
    xml->setAttribute("vgrdFxpB64", juce::Base64::toBase64(fxpBytes.data(), fxpBytes.size()));

    juce::MemoryBlock mb;
    copyXmlToBinary(*xml, mb);
    return mb;
}

void OpenVanguardProcessor::restoreCompactState(const juce::MemoryBlock &mb)
{
    auto xml = getXmlFromBinary(mb.getData(), static_cast<int>(mb.getSize()));
    if (xml == nullptr)
        return;
    suppressListener_.store(true, std::memory_order_release);
    apvts_.replaceState(juce::ValueTree::fromXml(*xml));
    for (auto *p : getParameters())
        if (auto *b = dynamic_cast<juce::AudioParameterBool *>(p))
            p->setValue(b->get() ? 1.0f : 0.0f);
    suppressListener_.store(false, std::memory_order_release);

    const auto pname = xml->getStringAttribute("patchName");
    if (pname.isNotEmpty())
        loadedBasePatch_.name = pname.toStdString();
}

void OpenVanguardProcessor::getStateInformation(juce::MemoryBlock &destData)
{
    juce::XmlElement root("OpenValkyrieState");
    root.setAttribute("version", 1);
    root.setAttribute("bankId", currentBankId());
    root.setAttribute("patchIdx", currentPatchIdx_);
    root.setAttribute("patchName", currentPatchName());
    root.setAttribute("patchDirty", patchDirty_.load(std::memory_order_acquire));
    root.setAttribute("keyboardVisible", keyboardVisible_.load(std::memory_order_acquire));

    const auto curPatch = snapshotCurrentPatchFromApvts();
    const auto fxpBytes = vanguard::writeVanguardFxp(curPatch);
    root.setAttribute("vgrdFxpB64", juce::Base64::toBase64(fxpBytes.data(), fxpBytes.size()));

    auto stateTree = apvts_.copyState();
    midiCc_.writeState(stateTree);
    if (auto apvtsXml = stateTree.createXml())
        root.addChildElement(apvtsXml.release());
    if (auto abXml = abSlots_.toXml())
        root.addChildElement(abXml.release());
    if (auto extXml = settings_.toXml())
        root.addChildElement(extXml.release());

    copyXmlToBinary(root, destData);
}

void OpenVanguardProcessor::setStateInformation(const void *data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    if (lastSession_ != nullptr && lastSession_->shouldIgnoreIncomingState())
        return;

    bool restored = false;
    {
        std::unique_ptr<suite::LastSessionState::ScopedSuppression> suppressGuard;
        if (lastSession_ != nullptr)
            suppressGuard = std::make_unique<suite::LastSessionState::ScopedSuppression>(lastSession_->suppressMarkingDirty());

        // Also support hosts dropping raw 'VGRD' .fxp / .fxb directly into setStateInformation!
        if (sizeInBytes >= 56 && std::memcmp(data, "CcnK", 4) == 0) {
            const auto parsed = vanguard::parseVanguardFxbOrFxp(static_cast<const uint8_t *>(data),
                                                                static_cast<size_t>(sizeInBytes));
            if (parsed.ok && !parsed.patches.empty()) {
                loadedBasePatch_ = parsed.patches[0];
                applyPatchToApvts(loadedBasePatch_, false);
                patchDirty_.store(false, std::memory_order_release);
                restored = true;
            }
        } else if (auto root = getXmlFromBinary(data, sizeInBytes)) {
            if (root->hasTagName("OpenValkyrieState") || root->hasTagName("OpenVanguardState")) {
                {
                    std::lock_guard<std::mutex> lk(bankMutex_);
                    const auto bid = root->getStringAttribute("bankId");
                    if (bid.isNotEmpty() && findBank(bid) != nullptr)
                        currentBankId_ = bid;
                    currentPatchIdx_ = std::max(0, root->getIntAttribute("patchIdx", 0));
                }

                const auto b64 = root->getStringAttribute("vgrdFxpB64");
                if (b64.isNotEmpty()) {
                    juce::MemoryOutputStream mos;
                    if (juce::Base64::convertFromBase64(mos, b64)) {
                        const auto parsed = vanguard::parseVanguardFxbOrFxp(
                            static_cast<const uint8_t *>(mos.getData()), mos.getDataSize());
                        if (parsed.ok && !parsed.patches.empty()) {
                            loadedBasePatch_ = parsed.patches[0];
                            rtRawVgrd_ = loadedBasePatch_.rawVgrd;
                            rtHasRawVgrd_ = loadedBasePatch_.hasRawVgrd;
                        }
                    }
                }

                const auto pname = root->getStringAttribute("patchName");
                if (pname.isNotEmpty())
                    loadedBasePatch_.name = pname.toStdString();

                if (const auto *apvtsXml = root->getChildByName(apvts_.state.getType())) {
                    suppressListener_.store(true, std::memory_order_release);
                    const auto tree = juce::ValueTree::fromXml(*apvtsXml);
                    apvts_.replaceState(tree);
                    suite::resetMissingUnisonParams(apvts_, apvtsXml);
                    for (auto *p : getParameters())
                        if (auto *b = dynamic_cast<juce::AudioParameterBool *>(p))
                            p->setValue(b->get() ? 1.0f : 0.0f);
                    midiCc_.restoreState(tree);
                    suppressListener_.store(false, std::memory_order_release);
                }

                if (const auto *abXml = root->getChildByName("OpenAMAbCompare"))
                    abSlots_.fromXml(abXml);
                if (const auto *extXml = root->getChildByName("OpenAMExtendedSettings")) {
                    settings_.fromXml(extXml);
                    applyExtendedSettings(settings_, false);
                }

                keyboardVisible_.store(root->getBoolAttribute("keyboardVisible", settings_.keyboardVisible),
                                       std::memory_order_release);
                patchDirty_.store(root->getBoolAttribute("patchDirty", false), std::memory_order_release);
                limiter_.setMasterVolumeDb(masterVolumeDb());
                restored = true;
            }
        }
    }

    if (restored && lastSession_ != nullptr)
        lastSession_->onExternalStateRestored();
}

void OpenVanguardProcessor::sendUiNoteOn(int midiNote, int velocity7) noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::NoteOn;
    c.a = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    c.b = static_cast<uint8_t>(std::clamp(velocity7, 1, 127));
    uiQueue_.push(c);
}

void OpenVanguardProcessor::sendUiNoteOff(int midiNote) noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::NoteOff;
    c.a = static_cast<uint8_t>(std::clamp(midiNote, 0, 127));
    uiQueue_.push(c);
}

void OpenVanguardProcessor::sendUiPitchBend(int value14) noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::PitchBend;
    c.v16 = static_cast<int16_t>(std::clamp(value14, 0, 16383));
    uiQueue_.push(c);
}

void OpenVanguardProcessor::sendUiModWheel(int value7) noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::ModWheel;
    c.a = static_cast<uint8_t>(std::clamp(value7, 0, 127));
    uiQueue_.push(c);
}

void OpenVanguardProcessor::sendUiSustain(bool down) noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::Sustain;
    c.a = down ? 1u : 0u;
    uiQueue_.push(c);
}

void OpenVanguardProcessor::triggerPanic() noexcept
{
    UiCmd c;
    c.type = UiCmd::Type::Panic;
    uiQueue_.push(c);
}

juce::File OpenVanguardProcessor::settingsFile() const
{
    if (opts_.isolatedDataDir != juce::File())
        return opts_.isolatedDataDir.getChildFile("extended-preferences.xml");
    return {};
}

juce::File OpenVanguardProcessor::userBanksRoot() const
{
    if (opts_.isolatedDataDir != juce::File())
        return opts_.isolatedDataDir.getChildFile("UserBanks");
    if (settings_.userLibraryDir.isNotEmpty())
        return juce::File(settings_.userLibraryDir);
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        .getChildFile("openValkyrie")
        .getChildFile("UserBanks");
}

std::vector<vanguard::VanguardPatch> OpenVanguardProcessor::loadPatchesFromFile(const juce::File &file) const
{
    std::vector<vanguard::VanguardPatch> out;
    if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > kMaxFxbBytes)
        return out;

    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".fxb" || ext == ".fxp") {
        juce::MemoryBlock mb;
        if (!file.loadFileAsData(mb) || mb.getSize() == 0u)
            return out;
        const auto parsed = vanguard::parseVanguardFxbOrFxp(
            static_cast<const uint8_t *>(mb.getData()), mb.getSize());
        if (parsed.ok)
            return parsed.patches;
        return out;
    }

    if (ext == ".rar") {
        const auto tmp = patchManager_.zipCacheDirectory().getChildFile(
            "rar_" + juce::String::toHexString(static_cast<juce::int64>(file.getFullPathName().hashCode64())));
        std::vector<juce::File> fxbFiles;
        extractRarWithSystemTar(file, tmp, fxbFiles);
        for (const auto &f : fxbFiles) {
            auto sub = loadPatchesFromFile(f);
            out.insert(out.end(), sub.begin(), sub.end());
        }
        return out;
    }

    if (ext == ".zip") {
        const auto tmp = patchManager_.zipCacheDirectory().getChildFile(
            "zip_" + juce::String::toHexString(static_cast<juce::int64>(file.getFullPathName().hashCode64())));
        std::vector<juce::File> extracted;
        suite::PatchBankManager::extractZipToFolder(file, tmp, extracted, ".fxb;.fxp;.rar");
        for (const auto &f : extracted) {
            auto sub = loadPatchesFromFile(f);
            out.insert(out.end(), sub.begin(), sub.end());
        }
        return out;
    }

    return out;
}

void OpenVanguardProcessor::loadFactoryBanks()
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    banks_.clear();

    StoredBank alanM;
    alanM.id = "vanguard_alan_m";
    alanM.name = "Alan M Bank A";
    alanM.kind = suite::BankKind::Factory;
    alanM.readOnly = true;

    const auto parsed = vanguard::parseVanguardFxbOrFxp(
        reinterpret_cast<const uint8_t *>(VanguardBinaryData::Alan_M_Vanguard_Bank_A_fxb),
        static_cast<size_t>(VanguardBinaryData::Alan_M_Vanguard_Bank_A_fxbSize));
    if (parsed.ok && !parsed.patches.empty())
        alanM.patches = parsed.patches;
    else
        alanM.patches = vanguard::generateAlanMBankA();

    banks_.push_back(std::move(alanM));
    scanDiskUserBanks();
    rebuildPatchManager();
}

void OpenVanguardProcessor::scanDiskUserBanks()
{
    banks_.erase(std::remove_if(banks_.begin(), banks_.end(),
                                [](const StoredBank &b) { return b.fromDiskScan; }),
                 banks_.end());

    const auto zipCache = patchManager_.zipCacheDirectory();
    auto scanTarget = [&](const juce::String &bankIdPrefix, const juce::String &fallbackName,
                          const juce::File &target, bool readOnly) {
        auto files = suite::PatchBankManager::collectPatchFiles(target, ".fxb;.fxp;.rar", zipCache, true);
        if (target.existsAsFile() && files.empty())
            files.push_back(target);

        std::vector<vanguard::VanguardPatch> looseFxps;
        std::vector<juce::File> looseFiles;

        for (const auto &f : files) {
            const auto ext = f.getFileExtension().toLowerCase();
            auto loaded = loadPatchesFromFile(f);
            if (loaded.empty())
                continue;
            if (ext == ".fxp" && loaded.size() == 1u) {
                looseFxps.push_back(std::move(loaded[0]));
                looseFiles.push_back(f);
                continue;
            }
            const juce::String bid = bankIdPrefix + "_" + juce::String::toHexString(
                static_cast<juce::int64>(suite::fnv1a64(f.getFullPathName().toRawUTF8(), f.getFullPathName().getNumBytesAsUTF8())));
            if (findBank(bid) != nullptr)
                continue;
            StoredBank sb;
            sb.id = bid;
            sb.name = f.getFileNameWithoutExtension().trim();
            sb.kind = suite::BankKind::User;
            sb.readOnly = readOnly;
            sb.fromDiskScan = true;
            sb.folderPath = f;
            sb.patches = std::move(loaded);
            sb.patchFiles.assign(sb.patches.size(), f);
            banks_.push_back(std::move(sb));
        }

        if (!looseFxps.empty() && findBank(bankIdPrefix + "_fxps") == nullptr) {
            StoredBank sb;
            sb.id = bankIdPrefix + "_fxps";
            sb.name = fallbackName;
            sb.kind = suite::BankKind::User;
            sb.readOnly = readOnly;
            sb.fromDiskScan = true;
            sb.folderPath = target;
            sb.patches = std::move(looseFxps);
            sb.patchFiles = std::move(looseFiles);
            banks_.push_back(std::move(sb));
        }
    };

    const auto root = userBanksRoot();
    if (root.isDirectory())
        scanTarget("user_root", "User Presets", root, false);

    for (const auto &src : patchManager_.externalSources()) {
        if (!src.enabled)
            continue;
        const juce::File target(src.path);
        if (!target.exists())
            continue;
        scanTarget("ext_" + src.id, target.getFileNameWithoutExtension(), target, true);
    }
}

void OpenVanguardProcessor::rescanUserBanks()
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    scanDiskUserBanks();
    rebuildPatchManager();
}

void OpenVanguardProcessor::rebuildPatchManager()
{
    std::vector<suite::BankRecord> recs;
    recs.reserve(banks_.size());
    for (size_t bi = 0; bi < banks_.size(); ++bi) {
        const auto &b = banks_[bi];
        suite::BankRecord br;
        br.id = b.id;
        br.name = b.name;
        br.kind = b.kind;
        br.readOnly = b.readOnly || (b.kind == suite::BankKind::Factory);
        br.originalIndex = static_cast<int>(bi);
        br.folderPath = b.folderPath;
        br.patches.reserve(b.patches.size());

        for (size_t si = 0; si < b.patches.size(); ++si) {
            const auto &p = b.patches[si];
            suite::PatchRecord pr;
            pr.uri = b.id + "::" + juce::String(static_cast<int>(si));
            pr.bankId = b.id;
            pr.bankIndex = static_cast<int>(bi);
            pr.slotIndex = static_cast<int>(si);
            pr.name = juce::String(p.name).trim();
            if (pr.name.startsWithIgnoreCase("GAT "))
                pr.stdCategory = "Arp/Seq";
            else
                pr.stdCategory = suite::mapNativeCategoryToStandard({}, pr.name);

            float rawFloats[vanguard::kNumVgrdParams]{};
            p.toVgrdFloats(rawFloats);
            pr.contentHash = suite::fnv1a64(rawFloats, sizeof(rawFloats));
            pr.readOnly = br.readOnly;
            if (si < b.patchFiles.size())
                pr.sourceFile = b.patchFiles[si];
            br.patches.push_back(std::move(pr));
        }
        recs.push_back(std::move(br));
    }
    patchManager_.setBanks(std::move(recs));
}

const OpenVanguardProcessor::StoredBank *OpenVanguardProcessor::findBank(const juce::String &id) const noexcept
{
    for (const auto &b : banks_) {
        if (b.id == id)
            return &b;
    }
    return nullptr;
}

OpenVanguardProcessor::StoredBank *OpenVanguardProcessor::findBankMut(const juce::String &id) noexcept
{
    for (auto &b : banks_) {
        if (b.id == id)
            return &b;
    }
    return nullptr;
}

bool OpenVanguardProcessor::importBankOrPatchFile(const juce::File &file, juce::String &outMessage)
{
    if (!file.existsAsFile()) {
        outMessage = "File does not exist.";
        return false;
    }
    auto patches = loadPatchesFromFile(file);
    if (patches.empty()) {
        outMessage = "No valid 'VGRD' .fxb or .fxp patches found in " + file.getFileName();
        return false;
    }

    // Persist a copy in UserBanks so it survives restarts
    const auto userDir = userBanksRoot();
    userDir.createDirectory();
    const auto dest = userDir.getChildFile(file.getFileNameWithoutExtension() + ".fxb");
    if (patches.size() > 1u) {
        const auto fxbBytes = vanguard::writeVanguardFxb(patches);
        dest.replaceWithData(fxbBytes.data(), fxbBytes.size());
    } else {
        const auto fxpDest = userDir.getChildFile(file.getFileNameWithoutExtension() + ".fxp");
        const auto fxpBytes = vanguard::writeVanguardFxp(patches[0]);
        fxpDest.replaceWithData(fxpBytes.data(), fxpBytes.size());
    }

    juce::String newBankId;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        scanDiskUserBanks();
        // Ensure directly imported bank is available even if single fxp
        newBankId = "imp_" + juce::String::toHexString(
            static_cast<juce::int64>(suite::fnv1a64(file.getFullPathName().toRawUTF8(), file.getFullPathName().getNumBytesAsUTF8())));
        if (auto *existing = findBankMut(newBankId)) {
            existing->patches = patches;
        } else {
            StoredBank sb;
            sb.id = newBankId;
            sb.name = file.getFileNameWithoutExtension().trim();
            sb.kind = suite::BankKind::User;
            sb.readOnly = false;
            sb.fromDiskScan = false;
            sb.folderPath = file;
            sb.patches = patches;
            banks_.push_back(std::move(sb));
        }
        rebuildPatchManager();
    }

    selectBankPatch(newBankId, 0);
    outMessage = "Loaded " + juce::String(static_cast<int>(patches.size())) + " patch(es) from " + file.getFileName();
    return true;
}

bool OpenVanguardProcessor::exportCurrentPatchFxp(const juce::File &file) const
{
    const auto patch = snapshotCurrentPatchFromApvts();
    const auto bytes = vanguard::writeVanguardFxp(patch);
    file.getParentDirectory().createDirectory();
    return file.replaceWithData(bytes.data(), bytes.size());
}

bool OpenVanguardProcessor::exportCurrentBankFxb(const juce::File &file) const
{
    return exportBankByIdFxb(currentBankId(), file);
}

bool OpenVanguardProcessor::exportBankByIdFxb(const juce::String &bankId, const juce::File &file) const
{
    std::vector<vanguard::VanguardPatch> patches;
    bool isActiveBank = false;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(bankId.isEmpty() ? currentBankId_ : bankId);
        if (b != nullptr) {
            patches = b->patches;
            isActiveBank = (b->id == currentBankId_);
        }
    }
    if (patches.empty())
        patches.push_back(snapshotCurrentPatchFromApvts());
    else if (isActiveBank && currentPatchIdx_ >= 0 && currentPatchIdx_ < static_cast<int>(patches.size()))
        patches[static_cast<size_t>(currentPatchIdx_)] = snapshotCurrentPatchFromApvts();

    const auto bytes = vanguard::writeVanguardFxb(patches);
    file.getParentDirectory().createDirectory();
    return file.replaceWithData(bytes.data(), bytes.size());
}

bool OpenVanguardProcessor::exportUserBanksZip(const juce::File &zipFile) const
{
    std::vector<std::pair<juce::String, juce::File>> diskFiles;
    std::vector<std::pair<juce::String, juce::MemoryBlock>> memFiles;

    if (patchManager_.databaseFile().existsAsFile())
        diskFiles.emplace_back("patch-db.json", patchManager_.databaseFile());

    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        for (const auto &b : banks_) {
            if (b.kind != suite::BankKind::User || b.patches.empty())
                continue;
            const auto bytes = vanguard::writeVanguardFxb(b.patches);
            memFiles.emplace_back("UserBanks/" + suite::WavDragButton::sanitizeExportStem(b.name, "User_Bank") + ".fxb",
                                  juce::MemoryBlock(bytes.data(), bytes.size()));
        }
        if (memFiles.empty()) {
            const auto curPatch = snapshotCurrentPatchFromApvts();
            const auto bytes = vanguard::writeVanguardFxp(curPatch);
            memFiles.emplace_back("UserBanks/" + suite::WavDragButton::sanitizeExportStem(juce::String(curPatch.name), "Vanguard_Patch") + ".fxp",
                                  juce::MemoryBlock(bytes.data(), bytes.size()));
        }
    }
    return suite::PatchBankManager::writeZipPack(zipFile, diskFiles, memFiles);
}

void OpenVanguardProcessor::selectBankPatch(const juce::String &bankId, int slotIndex)
{
    vanguard::VanguardPatch chosen;
    juce::String resolvedBankId;
    int resolvedSlot = 0;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(bankId);
        if (b == nullptr && !banks_.empty())
            b = &banks_[0];
        if (b == nullptr || b->patches.empty())
            return;
        resolvedBankId = b->id;
        resolvedSlot = std::clamp(slotIndex, 0, static_cast<int>(b->patches.size()) - 1);
        chosen = b->patches[static_cast<size_t>(resolvedSlot)];
        currentBankId_ = resolvedBankId;
        currentPatchIdx_ = resolvedSlot;
        loadedBasePatch_ = chosen;
    }

    patchManager_.recordRecent(resolvedBankId + "::" + juce::String(resolvedSlot));
    applyPatchToApvts(chosen, true);
    patchDirty_.store(false, std::memory_order_release);
    pushUndoSnapshot("patch");
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

void OpenVanguardProcessor::stepPatch(int delta)
{
    juce::String bid;
    int nextSlot = 0;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(currentBankId_);
        if (b == nullptr || b->patches.empty())
            return;
        const int n = static_cast<int>(b->patches.size());
        bid = b->id;
        nextSlot = ((currentPatchIdx_ + delta) % n + n) % n;
    }
    selectBankPatch(bid, nextSlot);
}

void OpenVanguardProcessor::loadInitPatch()
{
    pushUndoSnapshot("init");
    loadedBasePatch_ = vanguard::VanguardPatch::makeInit();
    applyPatchToApvts(loadedBasePatch_, true);
    patchDirty_.store(true, std::memory_order_release);
    pushUndoSnapshot("init_done");
}

void OpenVanguardProcessor::loadMutatedPatch(float amount01)
{
    pushUndoSnapshot("mutate_before");
    suite::PatchBankManager::mutateApvtsParameters(
        apvts_, amount01,
        [this](const juce::String &id) { return midiCc_.isLocked(id); },
        [](const juce::String &id) {
            return id == pid::kMasterVolDb
                || id == pid::kOscMute[0] || id == pid::kOscMute[1] || id == pid::kOscMute[2]
                || id == pid::kMaxPoly || id == pid::kBendRange
                || id.startsWith("macro_") || id.startsWith("openam_unison_");
        });
    patchDirty_.store(true, std::memory_order_release);
    pushUndoSnapshot("mutate_after");
}

void OpenVanguardProcessor::revertCurrentPatch()
{
    applyPatchToApvts(loadedBasePatch_, true);
    patchDirty_.store(false, std::memory_order_release);
    pushUndoSnapshot("revert");
}

void OpenVanguardProcessor::saveUserPatchAs(const juce::String &patchName, const juce::String &category)
{
    savePatchToUserBank(patchName, category, true, {});
}

void OpenVanguardProcessor::savePatchToUserBank(const juce::String &patchName,
                                                const juce::String &category,
                                                bool saveAsNew,
                                                const juce::String &preferredBankId)
{
    auto p = snapshotCurrentPatchFromApvts();
    const juce::String cleanTitle = patchName.trim().isEmpty() ? currentPatchName() : patchName.trim();
    p.name = cleanTitle.substring(0, 27).toStdString();
    loadedBasePatch_ = p;

    const auto root = userBanksRoot();
    root.createDirectory();

    juce::File targetFile;
    std::vector<vanguard::VanguardPatch> patchesToSave;
    int savedSlot = 0;

    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        StoredBank *target = nullptr;
        if (preferredBankId.isNotEmpty()) {
            if (auto *pref = findBankMut(preferredBankId)) {
                if (pref->kind == suite::BankKind::User && !pref->readOnly)
                    target = pref;
            }
        }
        if (target == nullptr && !saveAsNew) {
            if (auto *cur = findBankMut(currentBankId_)) {
                if (cur->kind == suite::BankKind::User && !cur->readOnly)
                    target = cur;
            }
        }
        if (target == nullptr) {
            for (auto &b : banks_) {
                if (b.kind == suite::BankKind::User && !b.readOnly && b.folderPath.hasFileExtension(".fxb")) {
                    target = &b;
                    break;
                }
            }
        }

        if (target != nullptr && target->folderPath.hasFileExtension(".fxb")) {
            targetFile = target->folderPath;
            if (!saveAsNew && target->id == currentBankId_
                && currentPatchIdx_ >= 0 && currentPatchIdx_ < static_cast<int>(target->patches.size())) {
                target->patches[static_cast<size_t>(currentPatchIdx_)] = p;
                savedSlot = currentPatchIdx_;
            } else {
                target->patches.push_back(p);
                savedSlot = static_cast<int>(target->patches.size()) - 1;
            }
            patchesToSave = target->patches;
        } else {
            targetFile = root.getChildFile("User_Bank.fxb");
            if (targetFile.existsAsFile())
                patchesToSave = loadPatchesFromFile(targetFile);
            patchesToSave.push_back(p);
            savedSlot = static_cast<int>(patchesToSave.size()) - 1;
        }
    }

    if (targetFile != juce::File()) {
        const auto bytes = vanguard::writeVanguardFxb(patchesToSave);
        targetFile.replaceWithData(bytes.data(), bytes.size());
    }

    juce::String savedBankId;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        scanDiskUserBanks();
        for (const auto &b : banks_) {
            if (b.folderPath == targetFile) {
                savedBankId = b.id;
                break;
            }
        }
        if (savedBankId.isNotEmpty()) {
            currentBankId_ = savedBankId;
            currentPatchIdx_ = savedSlot;
        }
        rebuildPatchManager();
    }

    if (savedBankId.isNotEmpty() && category.isNotEmpty() && category != "All") {
        const auto uri = savedBankId + "::" + juce::String(savedSlot);
        auto meta = patchManager_.metadataFor(uri);
        meta.customCategory = category;
        patchManager_.setMetadata(uri, meta);
    }

    patchDirty_.store(false, std::memory_order_release);
}

void OpenVanguardProcessor::createUserBank(const juce::String &bankName)
{
    const auto stem = suite::WavDragButton::sanitizeExportStem(bankName, "User Bank");
    const auto root = userBanksRoot();
    root.createDirectory();
    auto dst = root.getChildFile(stem + ".fxb");
    if (dst.existsAsFile())
        dst = root.getNonexistentChildFile(stem, ".fxb", true);

    std::vector<vanguard::VanguardPatch> starter;
    auto initP = vanguard::VanguardPatch::makeInit();
    initP.name = "01 User Trance Saw";
    starter.push_back(std::move(initP));
    const auto bytes = vanguard::writeVanguardFxb(starter);
    dst.replaceWithData(bytes.data(), bytes.size());

    rescanUserBanks();
    std::lock_guard<std::mutex> lk(bankMutex_);
    for (const auto &b : banks_) {
        if (b.folderPath == dst) {
            currentBankId_ = b.id;
            currentPatchIdx_ = 0;
            break;
        }
    }
}

void OpenVanguardProcessor::renameUserBank(const juce::String &bankId, const juce::String &newName)
{
    const auto clean = newName.trim();
    if (clean.isEmpty())
        return;

    juce::File oldFile;
    std::vector<vanguard::VanguardPatch> patches;
    bool wasCurrent = false;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(bankId);
        if (b == nullptr || b->readOnly || b->kind != suite::BankKind::User)
            return;
        oldFile = b->folderPath;
        patches = b->patches;
        wasCurrent = (currentBankId_ == bankId);
    }

    const auto root = oldFile.existsAsFile() ? oldFile.getParentDirectory() : userBanksRoot();
    root.createDirectory();
    const auto newFile = root.getChildFile(suite::WavDragButton::sanitizeExportStem(clean, "User Bank") + ".fxb");
    const auto bytes = vanguard::writeVanguardFxb(patches);
    if (newFile.replaceWithData(bytes.data(), bytes.size()) && oldFile.existsAsFile() && oldFile != newFile)
        oldFile.deleteFile();

    rescanUserBanks();
    if (wasCurrent) {
        std::lock_guard<std::mutex> lk(bankMutex_);
        for (const auto &b : banks_) {
            if (b.folderPath == newFile) {
                currentBankId_ = b.id;
                break;
            }
        }
    }
}

void OpenVanguardProcessor::duplicateUserBank(const juce::String &bankId)
{
    std::vector<vanguard::VanguardPatch> patches;
    juce::String baseName;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(bankId);
        if (b == nullptr || b->patches.empty())
            return;
        patches = b->patches;
        baseName = b->name + " Copy";
    }

    const auto root = userBanksRoot();
    root.createDirectory();
    const auto stem = suite::WavDragButton::sanitizeExportStem(baseName, "User Bank Copy");
    auto dst = root.getChildFile(stem + ".fxb");
    if (dst.existsAsFile())
        dst = root.getNonexistentChildFile(stem, ".fxb", true);

    const auto bytes = vanguard::writeVanguardFxb(patches);
    dst.replaceWithData(bytes.data(), bytes.size());
    rescanUserBanks();
}

void OpenVanguardProcessor::deleteUserBank(const juce::String &bankId)
{
    juce::File oldFile;
    bool wasCurrent = false;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        const auto *b = findBank(bankId);
        if (b == nullptr || b->readOnly || b->kind != suite::BankKind::User)
            return;
        oldFile = b->folderPath;
        wasCurrent = (currentBankId_ == bankId);
    }

    if (oldFile.existsAsFile())
        oldFile.deleteFile();

    rescanUserBanks();
    if (wasCurrent)
        selectBankPatch("vanguard_alan_m", 0);
}

void OpenVanguardProcessor::renameUserPatch(const juce::String &bankId, int slotIndex, const juce::String &newName)
{
    const auto clean = newName.trim().substring(0, 27);
    if (clean.isEmpty())
        return;

    juce::File fxbFile;
    juce::File singleFxp;
    std::vector<vanguard::VanguardPatch> patches;
    vanguard::VanguardPatch updatedSingle;
    bool hasSingle = false;

    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        auto *b = findBankMut(bankId);
        if (b == nullptr || b->readOnly || slotIndex < 0 || slotIndex >= static_cast<int>(b->patches.size()))
            return;
        b->patches[static_cast<size_t>(slotIndex)].name = clean.toStdString();
        if (currentBankId_ == bankId && currentPatchIdx_ == slotIndex)
            loadedBasePatch_.name = clean.toStdString();
        if (b->folderPath.hasFileExtension(".fxb")) {
            fxbFile = b->folderPath;
            patches = b->patches;
        } else if (slotIndex < static_cast<int>(b->patchFiles.size()) && b->patchFiles[static_cast<size_t>(slotIndex)].hasFileExtension(".fxp")) {
            singleFxp = b->patchFiles[static_cast<size_t>(slotIndex)];
            updatedSingle = b->patches[static_cast<size_t>(slotIndex)];
            hasSingle = true;
        }
        rebuildPatchManager();
    }

    if (fxbFile != juce::File()) {
        const auto bytes = vanguard::writeVanguardFxb(patches);
        fxbFile.replaceWithData(bytes.data(), bytes.size());
    } else if (hasSingle && singleFxp != juce::File()) {
        const auto bytes = vanguard::writeVanguardFxp(updatedSingle);
        singleFxp.replaceWithData(bytes.data(), bytes.size());
    }
}

void OpenVanguardProcessor::duplicateUserPatch(const juce::String &bankId, int slotIndex)
{
    juce::File fxbFile;
    std::vector<vanguard::VanguardPatch> patches;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        auto *b = findBankMut(bankId);
        if (b == nullptr || b->readOnly || slotIndex < 0 || slotIndex >= static_cast<int>(b->patches.size()))
            return;
        auto copy = b->patches[static_cast<size_t>(slotIndex)];
        copy.name = juce::String(copy.name + " Copy").substring(0, 27).toStdString();
        b->patches.insert(b->patches.begin() + slotIndex + 1, std::move(copy));
        if (b->folderPath.hasFileExtension(".fxb")) {
            fxbFile = b->folderPath;
            patches = b->patches;
        }
        rebuildPatchManager();
    }
    if (fxbFile != juce::File()) {
        const auto bytes = vanguard::writeVanguardFxb(patches);
        fxbFile.replaceWithData(bytes.data(), bytes.size());
    }
}

void OpenVanguardProcessor::deleteUserPatch(const juce::String &bankId, int slotIndex)
{
    juce::File fxbFile;
    juce::File singleFxp;
    std::vector<vanguard::VanguardPatch> patches;
    {
        std::lock_guard<std::mutex> lk(bankMutex_);
        auto *b = findBankMut(bankId);
        if (b == nullptr || b->readOnly || slotIndex < 0 || slotIndex >= static_cast<int>(b->patches.size()))
            return;
        if (b->folderPath.hasFileExtension(".fxb")) {
            if (b->patches.size() > 1u) {
                b->patches.erase(b->patches.begin() + slotIndex);
            } else {
                auto initP = vanguard::VanguardPatch::makeInit();
                initP.name = "Init Trance Saw";
                b->patches[0] = std::move(initP);
            }
            fxbFile = b->folderPath;
            patches = b->patches;
            if (currentBankId_ == bankId)
                currentPatchIdx_ = std::clamp(currentPatchIdx_, 0, static_cast<int>(b->patches.size()) - 1);
        } else if (slotIndex < static_cast<int>(b->patchFiles.size())) {
            singleFxp = b->patchFiles[static_cast<size_t>(slotIndex)];
        }
        rebuildPatchManager();
    }
    if (fxbFile != juce::File()) {
        const auto bytes = vanguard::writeVanguardFxb(patches);
        fxbFile.replaceWithData(bytes.data(), bytes.size());
    } else if (singleFxp.existsAsFile()) {
        singleFxp.deleteFile();
        rescanUserBanks();
    }
}

void OpenVanguardProcessor::copyPatchToClipboard()
{
    clipboardPatch_ = snapshotCurrentPatchFromApvts();
    hasClipboardPatch_ = true;
}

void OpenVanguardProcessor::pastePatchFromClipboard()
{
    if (!hasClipboardPatch_)
        return;
    pushUndoSnapshot("paste_before");
    loadedBasePatch_ = clipboardPatch_;
    applyPatchToApvts(clipboardPatch_, true);
    patchDirty_.store(true, std::memory_order_release);
    pushUndoSnapshot("paste_after");
}

juce::File OpenVanguardProcessor::renderPreviewWavFile()
{
    const auto outWav = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("openValkyrie_Preview.wav");
    outWav.deleteFile();

    constexpr double kSr = 44100.0;
    constexpr int kTotalFrames = static_cast<int>(kSr * 2.4); // 2.4 s chord preview
    constexpr int kNoteOffFrame = static_cast<int>(kSr * 1.7);

    vanguard::VanguardEngine previewEng;
    previewEng.prepare(kSr, 512);
    previewEng.setHostTransport(138.0, true, 0.0);
    previewEng.setPatch(snapshotCurrentPatchFromApvts());

    const auto uniSuite = unisonRefs_.readWithCc(midiCc_);
    vanguard::VanguardEngine::UnisonParams engUni;
    engUni.enabled = uniSuite.enabled;
    engUni.model = uniSuite.model;
    engUni.voices = std::clamp(uniSuite.voices, 2, 12);
    engUni.detuneCents = uniSuite.detuneCents;
    engUni.spread = uniSuite.spread;
    engUni.body = uniSuite.body;
    engUni.vintage = uniSuite.vintage;
    previewEng.setUnisonParams(engUni);

    // Classic uplifting trance minor-9th chord (A2, A3, E4, B4, C5)
    previewEng.noteOn(45, 0.90f);
    previewEng.noteOn(57, 0.88f);
    previewEng.noteOn(64, 0.86f);
    previewEng.noteOn(71, 0.84f);
    previewEng.noteOn(72, 0.86f);

    juce::AudioBuffer<float> audio(2, kTotalFrames);
    audio.clear();
    bool released = false;
    for (int pos = 0; pos < kTotalFrames; pos += 256) {
        if (!released && pos >= kNoteOffFrame) {
            previewEng.allNotesOff();
            released = true;
        }
        const int n = std::min(256, kTotalFrames - pos);
        const double ppq = (static_cast<double>(pos) / kSr) * (138.0 / 60.0);
        previewEng.setHostTransport(138.0, true, ppq);
        previewEng.renderBlock(audio.getWritePointer(0, pos), audio.getWritePointer(1, pos), n);
    }

    std::unique_ptr<juce::OutputStream> os(outWav.createOutputStream());
    if (os == nullptr)
        return {};
    juce::WavAudioFormat wavFmt;
    const auto opts = juce::AudioFormatWriterOptions().withSampleRate(kSr).withNumChannels(2).withBitsPerSample(24);
    auto writer = wavFmt.createWriterFor(os, opts);
    if (writer == nullptr)
        return {};
    writer->writeFromAudioSampleBuffer(audio, 0, kTotalFrames);
    writer->flush();
    return outWav;
}

juce::File OpenVanguardProcessor::renderPatternMidiFile()
{
    const auto outMid = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("openValkyrie_ArpPattern.mid");
    outMid.deleteFile();

    const auto patch = snapshotCurrentPatchFromApvts();
    juce::MidiMessageSequence seq;
    constexpr int kTpQN = 480;
    const double stepBeats = vanguard::syncDivBeats(patch.arp.on ? patch.arp.syncDiv : 10);
    const int stepTicks = std::max(30, static_cast<int>(std::lround(stepBeats * kTpQN)));
    const int gateTicks = std::max(15, static_cast<int>(std::lround(stepTicks * patch.arp.gate)));

    static constexpr int kTranceNotes[4] = {57, 60, 64, 67}; // Am7
    int tick = 0;
    for (int s = 0; s < 16; ++s) {
        const bool active = !patch.gate.on || vanguard::VanguardTrancegate::isStepEnabled(patch.gate.maskL16, patch.gate.extL16, s);
        if (active) {
            const int note = kTranceNotes[s % 4] + ((s / 4) % std::max(1, patch.arp.octaves)) * 12;
            seq.addEvent(juce::MidiMessage::noteOn(1, std::clamp(note, 0, 127), static_cast<juce::uint8>(104)), tick);
            seq.addEvent(juce::MidiMessage::noteOff(1, std::clamp(note, 0, 127)), tick + gateTicks);
        }
        tick += stepTicks;
    }
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote(kTpQN);
    mf.addTrack(seq);
    juce::FileOutputStream fos(outMid);
    if (!fos.openedOk())
        return {};
    mf.writeTo(fos);
    fos.flush();
    return outMid;
}

void OpenVanguardProcessor::selectAbSlot(int slot)
{
    abSlots_.selectSlot(
        slot,
        [this]() { return captureCompactState(); },
        [this](const juce::MemoryBlock &mb) { restoreCompactState(mb); });
}

void OpenVanguardProcessor::copyAbSlot()
{
    abSlots_.copyActiveToOther([this]() { return captureCompactState(); });
}

void OpenVanguardProcessor::undoEdit()
{
    juce::MemoryBlock mb;
    if (undo_.undo(mb))
        restoreCompactState(mb);
}

void OpenVanguardProcessor::redoEdit()
{
    juce::MemoryBlock mb;
    if (undo_.redo(mb))
        restoreCompactState(mb);
}

void OpenVanguardProcessor::pushUndoSnapshot(const juce::String &tag)
{
    undo_.pushSnapshot(captureCompactState(), tag);
}

void OpenVanguardProcessor::applyExtendedSettings(const suite::ExtendedSettings &s, bool persistDefaults)
{
    settings_ = s;
    keyboardVisible_.store(settings_.keyboardVisible, std::memory_order_release);
    rtSettingsBuf_.publish(settings_.rt);

    tuningTable_.resetTo12Tet(settings_.rt.masterTuneA4Hz, settings_.rt.masterTuneCents);
    if (settings_.tunFilePath.isNotEmpty() && juce::File(settings_.tunFilePath).existsAsFile()) {
        tuningTable_.loadTunText(juce::File(settings_.tunFilePath).loadFileAsString().toStdString());
    } else if (settings_.sclFilePath.isNotEmpty() && juce::File(settings_.sclFilePath).existsAsFile()) {
        const auto kbmTxt = (settings_.kbmFilePath.isNotEmpty() && juce::File(settings_.kbmFilePath).existsAsFile())
            ? juce::File(settings_.kbmFilePath).loadFileAsString().toStdString()
            : std::string{};
        tuningTable_.loadSclText(juce::File(settings_.sclFilePath).loadFileAsString().toStdString(), kbmTxt);
    }
    std::array<float, 128> notes{};
    for (int n = 0; n < 128; ++n)
        notes[static_cast<size_t>(n)] = static_cast<float>(tuningTable_.noteToMidiFloat(n, &mtsClient_));
    tuningBuf_.publish(notes);

    updateReportedLatency();
    if (persistDefaults)
        saveDefaultSettings();
    if (lastSession_ != nullptr)
        lastSession_->markDirty();
}

void OpenVanguardProcessor::saveDefaultSettings()
{
    settings_.saveDefaults("openValkyrie", settingsFile());
}

void OpenVanguardProcessor::setMasterVolumeDbFromUi(float db)
{
    const float clamped = std::clamp(db, -36.0f, 6.0f);
    if (auto *p = apvts_.getParameter(pid::kMasterVolDb)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(clamped));
        p->endChangeGesture();
    }
    limiter_.setMasterVolumeDb(clamped);
}

float OpenVanguardProcessor::masterVolumeDb() const noexcept
{
    return refs_.masterVolDb.read();
}

void OpenVanguardProcessor::setKeyboardVisible(bool visible) noexcept
{
    keyboardVisible_.store(visible, std::memory_order_release);
    settings_.keyboardVisible = visible;
}

juce::String OpenVanguardProcessor::currentPatchName() const
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    return loadedBasePatch_.name.empty() ? juce::String("Init Trance Saw") : juce::String(loadedBasePatch_.name);
}

juce::String OpenVanguardProcessor::currentBankId() const
{
    std::lock_guard<std::mutex> lk(bankMutex_);
    return currentBankId_;
}

void OpenVanguardProcessor::setShowcaseTelemetry(uint64_t heldLo, uint64_t heldHi, int bend14, int mod7,
                                                 const std::array<float, 256> &scopeWave,
                                                 int gateStep, int activeVoices) noexcept
{
    showcaseFrozen_.store(true, std::memory_order_release);
    UiTelemetrySnapshot snap{};
    snap.heldNotesLo = heldLo;
    snap.heldNotesHi = heldHi;
    snap.pitchBend14 = bend14;
    snap.modWheel7 = mod7;
    snap.engine.scope = scopeWave;
    snap.engine.gateStep = gateStep;
    snap.engine.activeVoices = activeVoices;
    snap.engine.gateEnvL = 1.0f;
    snap.engine.gateEnvR = 0.85f;
    snap.limiterPeakL = 0.72f;
    snap.limiterPeakR = 0.76f;
    snap.cpuPct = 2.4f;
    snap.bpm = 138.0;
    telemetryBuf_.publish(snap);
}

void OpenVanguardProcessor::updateReportedLatency()
{
    const auto eff = suite::SafetyLimiter::effectiveMode(settings_.rt.limiterMode, settings_.rt.zeroLatencyMode);
    setLatencySamples(suite::SafetyLimiter::latencyForMode(eff));
}

void OpenVanguardProcessor::syncPendingMidiProgramOnMessageThread()
{
    const int prog = pendingMidiProgram_.exchange(-1, std::memory_order_acq_rel);
    if (prog < 0)
        return;
    const int msb = pendingMidiBankMsb_.load(std::memory_order_relaxed);
    const int lsb = pendingMidiBankLsb_.load(std::memory_order_relaxed);
    juce::String targetBank = currentBankId();
    if (msb >= 0 && lsb >= 0) {
        const auto mapped = patchManager_.resolveMidiBank(msb, lsb);
        if (mapped.isNotEmpty())
            targetBank = mapped;
    }
    selectBankPatch(targetBank, prog);
}

} // namespace vanguard_plugin

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter()
{
    return new vanguard_plugin::OpenVanguardProcessor();
}
