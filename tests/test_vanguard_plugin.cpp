/* SPDX-License-Identifier: MPL-2.0 */
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <thread>

namespace
{

int gFailures = 0;

void check(bool cond, const std::string &msg)
{
    if (cond)
        return;
    std::cerr << "[FAIL] " << msg << "\n";
    ++gFailures;
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    const juce::File tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("openvanguard_plugintest_" + juce::String(juce::Random::getSystemRandom().nextInt(999999)));
    tmpDir.createDirectory();

    {
        vanguard_plugin::ProcessorOptions opts;
        opts.disableLastSession = true;
        opts.isolatedDataDir = tmpDir;
        vanguard_plugin::OpenVanguardProcessor::globalDefaultOptions() = opts;

        auto proc = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
        proc->prepareToPlay(48000.0, 512);

        // 1. Startup invariants (SUITE-022, SUITE-035, PostFx bypassed, Analog Unison model = 1 default)
        check(std::abs(proc->getTailLengthSeconds() - 20.0) < 1e-6, "getTailLengthSeconds() == 20.0 (SUITE-022)");
        check(!proc->extendedSettings().rt.postFx.enabled, "PostFxRack bypassed by default");
        check(proc->getNumPrograms() == 128, "Startup Alan M Bank A has 128 programs");
        check(proc->currentPatchName() == "LD 01A 3-01 Uni", "Startup patch name immediately available in constructor (SUITE-035)");
        {
            auto *uModel = proc->apvts().getRawParameterValue(suite::kParamUnisonModel);
            check(uModel != nullptr && juce::roundToInt(uModel->load()) == 1,
                  "Analog Unison default model == 1 (Analog 60%)");
            auto *maxPoly = proc->apvts().getRawParameterValue(vanguard_plugin::pid::kMaxPoly);
            check(maxPoly != nullptr && juce::roundToInt(maxPoly->load()) >= 24,
                  "Startup polyphonic patch max_poly >= 24");
            check(suite::LastSessionState::isPluginHelperProcessName("python")
                      && suite::LastSessionState::isPluginHelperProcessName("python3")
                      && suite::LastSessionState::isPluginHelperProcessName("pythonw"),
                  "LastSessionState excludes python helper processes");
        }

        // 2. SUITE-007: Zero-sample processBlock processes MIDI NoteOn and CC 120!
        {
            juce::AudioBuffer<float> emptyBuf(2, 0);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(110)), 0);
            proc->processBlock(emptyBuf, midi);

            juce::AudioBuffer<float> audioBuf(2, 256);
            juce::MidiBuffer noMidi;
            proc->processBlock(audioBuf, noMidi);
            const float magAfterZeroBlockNoteOn = audioBuf.getMagnitude(0, 256);
            check(magAfterZeroBlockNoteOn > 0.005f, "SUITE-007: NoteOn inside 0-sample processBlock triggers voice");

            // Now send CC 120 inside a 0-sample processBlock and verify immediate silence
            midi.clear();
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
            proc->processBlock(emptyBuf, midi);
            audioBuf.clear();
            proc->processBlock(audioBuf, noMidi);
            check(audioBuf.getMagnitude(0, 256) < 1e-6f, "SUITE-007: CC 120 inside 0-sample processBlock silences audio");
        }

        // 3. Sample-accurate MIDI offset (noteOn at sample 300 of 512 starts at sample 300)
        {
            auto p2 = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
            p2->prepareToPlay(48000.0, 512);
            p2->loadInitPatch(); // non-gated clean saw patch
            p2->apvts().getParameter(vanguard_plugin::pid::kDlyOn)->setValueNotifyingHost(0.0f);
            p2->apvts().getParameter(vanguard_plugin::pid::kRevOn)->setValueNotifyingHost(0.0f);

            juce::AudioBuffer<float> buf(2, 512);
            juce::MidiBuffer midi;
            p2->processBlock(buf, midi);
            midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(115)), 300);
            p2->processBlock(buf, midi);
            const float before = buf.getMagnitude(0, 0, 300);
            const float after = buf.getMagnitude(0, 300, 212);
            check(before < 1e-6f && after > 1e-3f, "Sample-accurate NoteOn at sample 300 starts at sample 300");
        }

        // 4. CC 64 Sustain Pedal, CC 123 All Notes Off (releases latched Arp), CC 120 All Sound Off (clears FX tails)
        {
            auto p3 = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
            p3->prepareToPlay(48000.0, 256);
            p3->selectBankPatch("vanguard_alan_m", 96); // "ARP Detuned" (Arp ON patch in Alan M Bank A)
            p3->apvts().getParameter(vanguard_plugin::pid::kArpOn)->setValueNotifyingHost(1.0f);
            p3->apvts().getParameter(vanguard_plugin::pid::kArpHold)->setValueNotifyingHost(1.0f);

            juce::AudioBuffer<float> buf(2, 256);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 0);
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 120);
            for (int b = 0; b < 16; ++b) {
                p3->processBlock(buf, midi);
                midi.clear();
            }
            check(buf.getMagnitude(0, 256) > 0.005f, "Latched Arp continues playing after physical key release");

            // CC 123 releases latched Arp; CC 120 cuts delay/reverb tail to 0 immediately
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 0);
            p3->processBlock(buf, midi);
            midi.clear();
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
            p3->processBlock(buf, midi);
            midi.clear();
            p3->processBlock(buf, midi);
            check(buf.getMagnitude(0, 256) < 1e-6f, "CC 123 + CC 120 clears latched Arp and FX tail immediately");
        }

        // 5. State save / restore (including 16-bit Left/Right Trancegate bitmasks & Analog Unison)
        {
            proc->selectBankPatch("vanguard_alan_m", 5);
            auto *pMaskL = proc->apvts().getParameter(vanguard_plugin::pid::kGateMaskL);
            auto *pMaskR = proc->apvts().getParameter(vanguard_plugin::pid::kGateMaskR);
            auto *pUniOn = proc->apvts().getParameter(suite::kParamUnisonOn);
            pMaskL->setValueNotifyingHost(pMaskL->convertTo0to1(0xA5C3));
            pMaskR->setValueNotifyingHost(pMaskR->convertTo0to1(0x3C5A));
            pUniOn->setValueNotifyingHost(1.0f);

            juce::MemoryBlock state;
            proc->getStateInformation(state);

            auto restored = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
            restored->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
            const auto snap = restored->snapshotCurrentPatchFromApvts();
            check(restored->currentPatchIndex() == 5, "setStateInformation restores patch slot index");
            check(snap.gate.maskL16 == 0xA5C3u && snap.gate.maskR16 == 0x3C5Au,
                  "setStateInformation losslessly restores 16-bit Left & Right Trancegate bitmasks");
            check(restored->apvts().getRawParameterValue(suite::kParamUnisonOn)->load() >= 0.5f,
                  "setStateInformation restores Analog Unison state");
        }

        // 6. SUITE-040: Drag WAV & Drag MIDI rendering
        {
            const auto wavFile = proc->renderPreviewWavFile();
            check(wavFile.existsAsFile() && wavFile.getSize() > 4096, "renderPreviewWavFile produces valid non-empty .wav (SUITE-040)");
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatReader> rdr(fmt.createReaderFor(wavFile.createInputStream().release(), true));
            check(rdr != nullptr && rdr->lengthInSamples > 44100, "Rendered preview .wav decodes cleanly");
            wavFile.deleteFile();

            const auto midFile = proc->renderPatternMidiFile();
            check(midFile.existsAsFile() && midFile.getSize() > 32, "renderPatternMidiFile produces valid .mid");
            midFile.deleteFile();
        }

        // 7. Editor UI Audit: 1180x760 collapsed & 1180x880 expanded, 0 overlaps, 100% tooltips, SUITE-035 & SUITE-039
        {
            proc->selectBankPatch("vanguard_alan_m", 0);
            auto editor = std::make_unique<vanguard_plugin::OpenVanguardEditor>(*proc);

            // SUITE-035: patch button in toolbar must NOT say "Init  v" when patch 0 is "LD 01A 3-01 Uni"
            bool foundToolbarPatchTitle = false;
            for (const auto *c : editor->toolbar().getChildren()) {
                if (const auto *tb = dynamic_cast<const juce::TextButton *>(c)) {
                    if (tb->getButtonText().contains("LD 01A 3-01 Uni"))
                        foundToolbarPatchTitle = true;
                }
            }
            check(foundToolbarPatchTitle, "SUITE-035: SuiteToolbar patch title initialized immediately on editor creation");

            editor->setKeyboardVisible(false);
            check(editor->getWidth() == 1180 && editor->getHeight() == 760,
                  "Collapsed editor dimensions == 1180 x 760");
            const auto errCol = editor->runFullEditorAudit();
            if (errCol.isNotEmpty())
                std::cerr << "  collapsed audit error: " << errCol << "\n";
            check(errCol.isEmpty(), "Collapsed 1180x760 UI audit: 0 overlaps and 100% controls have tooltips");

            editor->setKeyboardVisible(true);
            check(editor->getWidth() == 1180 && editor->getHeight() == 880,
                  "Expanded editor dimensions == 1180 x 880");
            const auto errExp = editor->runFullEditorAudit();
            if (errExp.isNotEmpty())
                std::cerr << "  expanded audit error: " << errExp << "\n";
            check(errExp.isEmpty(), "Expanded 1180x880 UI audit: 0 overlaps and 100% controls have tooltips");

            // SUITE-039: Right-click and Alt-click (including 2 px drag before mouseUp) on buttons must NOT toggle or trigger click actions
            const int patchBefore = proc->currentPatchIndex();
            for (auto *c : editor->toolbar().getChildren()) {
                if (auto *tb = dynamic_cast<juce::TextButton *>(c)) {
                    if (tb->getTitle() == "Next Patch") {
                        auto *comp = static_cast<juce::Component *>(tb);
                        const auto now = juce::Time::getCurrentTime();
                        const juce::Point<float> pt(4.0f, 4.0f);
                        const juce::Point<float> dragPt(6.0f, 5.0f);
                        comp->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pt,
                                                         juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                        comp->mouseDrag(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), dragPt,
                                                         juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                        comp->mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), dragPt,
                                                       juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                                       1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                        comp->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pt,
                                                         juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                        comp->mouseDrag(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), dragPt,
                                                         juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                        comp->mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), dragPt,
                                                       juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier),
                                                       1.0f, 0.0f, 0.0f, 0.0f, 0.0f, comp, comp, now, pt, now, 1, false));
                    }
                }
            }
            juce::PopupMenu::dismissAllActiveMenus();
            check(proc->currentPatchIndex() == patchBefore, "SUITE-039: Right-click and Alt-click (with drag) do not fire toolbar buttons");

            // Multi-scale audit (75%, 100%, 125%, 150%, 200%) including overlays inside logical stage
            editor->openSettingsDialog();
            for (float sc : {0.75f, 1.0f, 1.25f, 1.5f, 2.0f}) {
                editor->setZoomScale(sc);
                check(editor->getWidth() == static_cast<int>(std::lround(1180.0f * sc)),
                      "Scaled width matches zoom scale");
                check(editor->runFullEditorAudit().isEmpty(), "Full editor audit passes at zoom scale");
            }
            editor->closeSettingsDialog();
            editor->setZoomScale(1.0f);

            suite::HoverInfoBar verBar;
            check(verBar.versionText() == juce::String("v") + JucePlugin_VersionString,
                  "HoverInfoBar defaults versionText to v<JucePlugin_VersionString>");
            verBar.setSize(400, suite::HoverInfoBar::kBarHeight);
            verBar.setInfo({}, {}, -1, false, false, {});
            juce::Image withVer(juce::Image::ARGB, 400, suite::HoverInfoBar::kBarHeight, true, juce::SoftwareImageType());
            {
                juce::Graphics g(withVer);
                verBar.paint(g);
            }
            verBar.setVersionText({});
            juce::Image withoutVer(juce::Image::ARGB, 400, suite::HoverInfoBar::kBarHeight, true, juce::SoftwareImageType());
            {
                juce::Graphics g(withoutVer);
                verBar.paint(g);
            }
            const auto verA = withVer.getClippedImage({314, 1, 60, 18}).createCopy();
            const auto verB = withoutVer.getClippedImage({314, 1, 60, 18}).createCopy();
            const juce::Image::BitmapData daVer(verA, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData dbVer(verB, juce::Image::BitmapData::readOnly);
            check(std::memcmp(daVer.data, dbVer.data, static_cast<size_t>(daVer.lineStride) * static_cast<size_t>(daVer.height)) != 0,
                  "HoverInfoBar paints versionText in bottom-right zone");
            const auto gripA = withVer.getClippedImage({382, 1, 18, 18}).createCopy();
            const auto gripB = withoutVer.getClippedImage({382, 1, 18, 18}).createCopy();
            const juce::Image::BitmapData daGrip(gripA, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData dbGrip(gripB, juce::Image::BitmapData::readOnly);
            check(std::memcmp(daGrip.data, dbGrip.data, static_cast<size_t>(daGrip.lineStride) * static_cast<size_t>(daGrip.height)) == 0,
                  "HoverInfoBar leaves 18x18 bottom-right resize grip zone clear");
        }

        // 7b. MidiCcMapping "Enter Value..." dB / Hz / Pan text parsing & bipolar Center/Zero preset
        {
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kMasterVolDb, "0"),
                  "applyTextValue accepts '0' on master_vol_db");
            check(std::abs(proc->masterVolumeDb() - 0.0f) < 0.05f,
                  "Typing '0' on master_vol_db sets 0.0 dB (not -36 dB mute!)");
            check(proc->midiCc().formattedValueFor(vanguard_plugin::pid::kMasterVolDb) == "0.0 dB",
                  "formattedValueFor returns '0.0 dB'");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kMasterVolDb, "-6 dB")
                  && std::abs(proc->masterVolumeDb() - (-6.0f)) < 0.05f,
                  "Typing '-6 dB' on master_vol_db sets -6.0 dB");
            proc->midiCc().applyTextValue(vanguard_plugin::pid::kMasterVolDb, "0 dB");

            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kAmpPan, "0")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kAmpPan) == "C",
                  "Typing '0' on amp_pan sets Center ('C') rather than hard-left 100L");

            juce::PopupMenu valMenu;
            std::vector<float> valNorms;
            proc->midiCc().addValueMenuItems(valMenu, vanguard_plugin::pid::kMasterVolDb, valNorms);
            const float expectedZeroNorm = proc->apvts().getParameter(vanguard_plugin::pid::kMasterVolDb)->convertTo0to1(0.0f);
            bool hasZeroDbPreset = false;
            for (float n : valNorms) {
                if (std::abs(n - expectedZeroNorm) < 1e-4f)
                    hasZeroDbPreset = true;
            }
            check(hasZeroDbPreset, "Bipolar/dB Value submenu includes exact 0.0 dB quick-value preset");

            // DM12-NEW-2: Keybed secondary right-button mouseUp must not release held left-click note,
            // and dragging off-bounds must immediately send Note-Off before mouseUp!
            vanguard_ui::VanguardKeybed kb(*proc);
            kb.setBounds(0, 0, 800, 100);
            juce::AudioBuffer<float> kbBuf(2, 128);
            juce::MidiBuffer kbMidi;
            const auto ms = juce::Desktop::getInstance().getMainMouseSource();

            const juce::MouseEvent leftDown(ms, {120.0f, 75.0f}, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, juce::Time::getCurrentTime(),
                                            {120.0f, 75.0f}, juce::Time::getCurrentTime(), 1, false);
            kb.mouseDown(leftDown);
            proc->processBlock(kbBuf, kbMidi);
            check(proc->readTelemetry().heldNotesLo != 0u || proc->readTelemetry().heldNotesHi != 0u,
                  "DM12-NEW-2: Left-click on VanguardKeybed triggers Note-On");

            const juce::MouseEvent rightDown2(ms, {120.0f, 75.0f}, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                                              1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, juce::Time::getCurrentTime(),
                                              {120.0f, 75.0f}, juce::Time::getCurrentTime(), 1, false);
            kb.mouseDown(rightDown2);
            kb.mouseUp(rightDown2);
            proc->processBlock(kbBuf, kbMidi);
            check(proc->readTelemetry().heldNotesLo != 0u || proc->readTelemetry().heldNotesHi != 0u,
                  "DM12-NEW-2: Right-button mouseUp does not prematurely release held left-click keybed note");

            const juce::MouseEvent dragOff(ms, {-15.0f, -15.0f}, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                           1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &kb, &kb, juce::Time::getCurrentTime(),
                                           {120.0f, 75.0f}, juce::Time::getCurrentTime(), 1, true);
            kb.mouseDrag(dragOff);
            proc->processBlock(kbBuf, kbMidi);
            check(proc->readTelemetry().heldNotesLo == 0u && proc->readTelemetry().heldNotesHi == 0u,
                  "DM12-NEW-2: Dragging held keybed note off-bounds immediately sends Note-Off");
            kb.mouseUp(dragOff);

            // Cmd+Z must not undo synth parameters while Patch Browser overlay is open
            if (auto *cutP = proc->apvts().getParameter(vanguard_plugin::pid::kFltCutoff)) {
                auto edGuard = std::make_unique<vanguard_plugin::OpenVanguardEditor>(*proc);
                proc->pushUndoSnapshot("pre_cut");
                cutP->setValueNotifyingHost(0.22f);
                proc->pushUndoSnapshot("post_cut");
                edGuard->openPatchBrowser();
                const bool handled = edGuard->keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 'z'));
                check(!handled && std::abs(cutP->getValue() - 0.22f) < 0.01f,
                      "Cmd+Z does not trigger synth parameter undo while Patch Browser is open");
                edGuard->closePatchBrowser();
            }
        }

        // 8. Parameter StringFromValue / ValueFromString round-trip, Scale Lock note-off tracking, Mono bus & Bypass
        {
            int badFormatCount = 0;
            for (auto *rawP : proc->getParameters()) {
                auto *rp = dynamic_cast<juce::RangedAudioParameter *>(rawP);
                if (rp == nullptr)
                    continue;
                for (float n : {0.0f, 0.5f, 1.0f}) {
                    const juce::String txt = rp->getText(n, 64);
                    if (txt.isEmpty() || txt.contains("-0.0") || txt.contains("-0 "))
                        ++badFormatCount;
                    const float parsed = rp->getValueForText(txt);
                    if (!std::isfinite(parsed) || parsed < -0.001f || parsed > 1.001f)
                        ++badFormatCount;
                }
            }
            check(badFormatCount == 0, "All openValkyrie parameters format cleanly (no -0.0) and parse ValueFromString");

            // Scale Lock mid-hold change must release the originally triggered mapped note (zero stuck voices)
            auto pScale = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
            pScale->prepareToPlay(48000.0, 256);
            pScale->loadInitPatch();
            auto s = pScale->extendedSettings();
            s.rt.scaleLockRoot = 0; // C
            s.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::Major);
            pScale->applyExtendedSettings(s);

            juce::AudioBuffer<float> buf(2, 256);
            juce::MidiBuffer m;
            m.addEvent(juce::MidiMessage::noteOn(1, 61, static_cast<juce::uint8>(110)), 0); // C#4 snaps to C4/D4
            pScale->processBlock(buf, m);
            check(buf.getMagnitude(0, 256) > 0.005f, "Scale-locked NoteOn renders audio");

            // Change scale root mid-hold before NoteOff
            s.rt.scaleLockRoot = 1;
            s.rt.scaleLockType = static_cast<int>(suite::ScaleLockType::MinorPentatonic);
            pScale->applyExtendedSettings(s);

            m.clear();
            m.addEvent(juce::MidiMessage::noteOff(1, 61), 0);
            buf.clear();
            pScale->processBlock(buf, m);
            check(pScale->readTelemetry().heldNotesLo == 0u, "Scale Lock mid-hold change clears held note immediately");
            m.clear();
            for (int b = 0; b < 180; ++b) {
                buf.clear();
                pScale->processBlock(buf, m);
            }
            check(pScale->readTelemetry().engine.activeVoices == 0, "Scale Lock mid-hold change releases voice with 0 stuck notes");

            // Mono-bus (1-channel) rendering & processBlockBypassed reset
            juce::AudioBuffer<float> monoBuf(1, 256);
            m.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(112)), 0);
            pScale->processBlock(monoBuf, m);
            check(monoBuf.getMagnitude(0, 256) > 0.005f, "Mono 1-channel bus folddown renders audible audio");

            m.clear();
            monoBuf.clear();
            pScale->processBlockBypassed(monoBuf, m);
            check(monoBuf.getMagnitude(0, 256) == 0.0f && pScale->readTelemetry().heldNotesLo == 0u,
                  "processBlockBypassed clears output, silences voices, and clears heldNotesMask");

            // 9. Patch & Bank Management CRUD (Create/Rename/Duplicate/Delete Bank, Patch Save/Rename/Duplicate/Delete, Copy/Paste, Zip Pack)
            proc->createUserBank("Trance Vault");
            const auto createdBankId = proc->currentBankId();
            check(createdBankId != "vanguard_alan_m", "createUserBank creates and selects new user bank");
            proc->savePatchToUserBank("LD Euphoria", "Lead", true, createdBankId);
            check(proc->currentPatchName() == "LD Euphoria", "savePatchToUserBank stores patch in selected user bank");
            proc->renameUserPatch(createdBankId, proc->currentPatchIndex(), "LD Euphoria V2");
            check(proc->currentPatchName() == "LD Euphoria V2", "renameUserPatch updates patch name on disk and memory");
            proc->copyPatchToClipboard();
            proc->loadInitPatch();
            proc->pastePatchFromClipboard();
            check(proc->currentPatchName() == "LD Euphoria V2", "copyPatchToClipboard / pastePatchFromClipboard round-trips patch");
            proc->duplicateUserPatch(createdBankId, 1);
            proc->duplicateUserBank(createdBankId);
            const auto zipOut = tmpDir.getChildFile("vanguard_pack.zip");
            check(proc->exportUserBanksZip(zipOut) && zipOut.existsAsFile() && zipOut.getSize() > 128,
                  "exportUserBanksZip packages user banks and patch-db.json");
            proc->renameUserBank(createdBankId, "Trance Vault Renamed");
            proc->deleteUserBank(proc->currentBankId());
        }

        // 10. Wave 3: 100% All-Parameter getValueForText(getText(norm)) 1-Step Round-Trip + Bare Unitless Inputs
        {
            int roundTripFailures = 0;
            for (auto *rawP : proc->getParameters()) {
                auto *rp = dynamic_cast<juce::RangedAudioParameter *>(rawP);
                if (rp == nullptr)
                    continue;
                const auto rng = rp->getNormalisableRange();
                const float zeroOrUnityNorm = (rng.start < 0.0f && rng.end > 0.0f)
                    ? std::clamp(rp->convertTo0to1(0.0f), 0.0f, 1.0f)
                    : 0.5f;
                const float probes[5] = {0.0f, rp->getDefaultValue(), 0.5f, zeroOrUnityNorm, 1.0f};

                float stepTolNorm = 0.0015f;
                if (dynamic_cast<juce::AudioParameterBool *>(rp) != nullptr) {
                    stepTolNorm = 0.01f;
                } else if (auto *ch = dynamic_cast<juce::AudioParameterChoice *>(rp)) {
                    stepTolNorm = 0.5f / static_cast<float>(std::max(1, ch->choices.size() - 1));
                } else if (auto *ip = dynamic_cast<juce::AudioParameterInt *>(rp)) {
                    const auto ir = ip->getRange();
                    stepTolNorm = 1.001f / static_cast<float>(std::max(1, ir.getEnd() - ir.getStart()));
                } else if (rng.interval > 0.0f && rng.skew == 1.0f) {
                    const float steps = std::round((rng.end - rng.start) / rng.interval);
                    if (steps >= 1.0f && steps <= 2500.0f)
                        stepTolNorm = 1.001f / steps;
                }

                for (float probe : probes) {
                    const float snappedPlain = rng.snapToLegalValue(rng.convertFrom0to1(std::clamp(probe, 0.0f, 1.0f)));
                    const float snappedNorm = std::clamp(rng.convertTo0to1(snappedPlain), 0.0f, 1.0f);
                    const juce::String txt = rp->getText(snappedNorm, 64);
                    const float parsedNorm = MidiCcMapping::parseParameterTextToNormalized(*rp, txt);
                    const float parsedSnapped = std::clamp(
                        rng.convertTo0to1(rng.snapToLegalValue(rng.convertFrom0to1(parsedNorm))), 0.0f, 1.0f);
                    if (!std::isfinite(parsedNorm) || std::abs(parsedSnapped - snappedNorm) > stepTolNorm + 1e-5f) {
                        std::cerr << "  round-trip mismatch on " << rp->paramID
                                  << " probe=" << snappedNorm << " txt='" << txt
                                  << "' parsed=" << parsedSnapped << " tol=" << stepTolNorm << "\n";
                        ++roundTripFailures;
                    }
                }
            }
            check(roundTripFailures == 0, "Wave 3: 100% of openValkyrie parameters round-trip within 1 quantized step");

            // Bare unitless musical inputs ("0", "-6", "+12", "50", "C", "440", "1")
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kMasterVolDb, "-6")
                  && std::abs(proc->masterVolumeDb() - (-6.0f)) < 0.05f,
                  "Bare '-6' on master_vol_db sets -6.0 dB");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kMasterVolDb, "0")
                  && std::abs(proc->masterVolumeDb() - 0.0f) < 0.05f,
                  "Bare '0' on master_vol_db sets 0.0 dB unity");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kOscSemi[0], "+12")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kOscSemi[0]) == "+12 st",
                  "Bare '+12' on osc1_semi sets +12 st");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kOscSemi[0], "0")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kOscSemi[0]) == "0 st",
                  "Bare '0' on osc1_semi sets 0 st");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kEnv1Cutoff, "0")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kEnv1Cutoff) == "0%",
                  "Bare '0' on bipolar env1_cutoff sets center 0%");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kFltReso, "50")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kFltReso) == "50%",
                  "Bare '50' on flt_reso sets 50%");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kFltReso, "1")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kFltReso) == "1%",
                  "Bare '1' on flt_reso sets 1% (never 100%)");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kAmpPan, "C")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kAmpPan) == "C",
                  "Bare 'C' on amp_pan sets Center");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kFltCutoff, "440")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kFltCutoff) == "440 Hz",
                  "Bare '440' on flt_cutoff sets 440 Hz");
            check(proc->midiCc().applyTextValue(vanguard_plugin::pid::kRevPreDelay, "1")
                  && proc->midiCc().formattedValueFor(vanguard_plugin::pid::kRevPreDelay) == "1 ms",
                  "Bare '1' on rev_predelay sets 1 ms (never 110 ms)");

            // 11. Wave 3: "Reset to Default" clears active MIDI CC override even when host parameter == default
            auto *cutParam = dynamic_cast<juce::RangedAudioParameter *>(
                proc->apvts().getParameter(vanguard_plugin::pid::kFltCutoff));
            check(cutParam != nullptr, "flt_cutoff ranged parameter exists");
            if (cutParam != nullptr) {
                const float defNorm = cutParam->getDefaultValue();
                const float defPlain = cutParam->convertFrom0to1(defNorm);
                cutParam->setValueNotifyingHost(defNorm);
                proc->midiCc().assignCc(vanguard_plugin::pid::kFltCutoff, 74);
                proc->midiCc().applyCc(74, 127);
                check(std::abs(proc->midiCc().valueFor(vanguard_plugin::pid::kFltCutoff) - defPlain) > 100.0f,
                      "CC 74 overrides flt_cutoff while host value remains at default");
                const auto revBefore = proc->midiCc().revision();
                proc->midiCc().resetParamToDefault(vanguard_plugin::pid::kFltCutoff);
                check(std::abs(proc->midiCc().valueFor(vanguard_plugin::pid::kFltCutoff) - defPlain) < 0.5f
                      && proc->midiCc().revision() != revBefore,
                      "resetParamToDefault clears live MIDI CC override even when host value already equals default");

                // Also verify RackKnob double-click clears active MIDI CC override when host == default
                proc->midiCc().applyCc(74, 5);
                check(std::abs(proc->midiCc().valueFor(vanguard_plugin::pid::kFltCutoff) - defPlain) > 100.0f,
                      "CC 74 re-overrides flt_cutoff before RackKnob double-click");
                vanguard_ui::RackKnob testKnob(*proc, vanguard_plugin::pid::kFltCutoff, "CUTOFF", "Cutoff", {});
                testKnob.setBounds(0, 0, 56, 68);
                const auto ms = juce::Desktop::getInstance().getMainMouseSource();
                const juce::MouseEvent dblEv(ms, {28.0f, 34.0f}, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                                             1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &testKnob, &testKnob,
                                             juce::Time::getCurrentTime(), {28.0f, 34.0f}, juce::Time::getCurrentTime(), 2, false);
                testKnob.mouseDoubleClick(dblEv);
                check(std::abs(proc->midiCc().valueFor(vanguard_plugin::pid::kFltCutoff) - defPlain) < 0.5f,
                      "RackKnob double-click clears live MIDI CC override when host value already equals default");
                proc->midiCc().assignCc(vanguard_plugin::pid::kFltCutoff, -1);
            }

            // 12. Wave 3: Adversarial Patch/Bank Names, Filename Sanitization & PatchBrowser 0-result + Esc Clear
            proc->createUserBank(": * ? \" /");
            const auto advBankId = proc->currentBankId();
            check(advBankId != "vanguard_alan_m", "Punctuation-only bank name sanitizes to valid non-empty .fxb file");
            proc->savePatchToUserBank("   ", "Lead", false, advBankId);
            check(proc->currentPatchName().trim().isNotEmpty(), "Whitespace-only patch save preserves non-empty patch name");
            const juce::String longAdvName = "Lead / Bass : * ? \"A>B\" 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_64CH";
            proc->savePatchToUserBank(longAdvName, "Lead", true, advBankId);
            check(proc->currentPatchName().length() <= 27 && proc->currentPatchName().isNotEmpty(),
                  "64-char punctuation-heavy patch name truncates cleanly to Vanguard 27-char limit");
            const auto stemCheck = suite::WavDragButton::sanitizeExportStem(": * ? \" / ... ", "Fallback_Stem");
            check(stemCheck == "Fallback_Stem", "sanitizeExportStem falls back cleanly on punctuation/dot-only input");
            juce::AudioBuffer<float> tinyWav(2, 64);
            tinyWav.clear();
            const auto sanitizedWav = suite::WavDragButton::writeTempWav(longAdvName, tinyWav, 48000.0);
            check(sanitizedWav.existsAsFile() && !sanitizedWav.getFileName().startsWithChar('.'),
                  "WavDragButton::writeTempWav sanitizes punctuation-heavy patch name");
            sanitizedWav.deleteFile();
            proc->deleteUserBank(advBankId);

            auto edWave3 = std::make_unique<vanguard_plugin::OpenVanguardEditor>(*proc);
            edWave3->openPatchBrowser();
            auto *pb = edWave3->patchBrowser();
            check(pb != nullptr && edWave3->isPatchBrowserOpen(), "PatchBrowser opens for search & Esc test");
            if (pb != nullptr) {
                pb->setSearchText("__no_such_vanguard_patch_xyz__");
                check(pb->filteredPatches().empty(), "Adversarial search query yields 0 matching patches cleanly");
                check(pb->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),
                      "First Esc keyPressed handled by PatchBrowserComponent");
                check(edWave3->isPatchBrowserOpen() && pb->searchText().isEmpty() && !pb->filteredPatches().empty(),
                      "First Esc clears non-empty search query and restores patch list without closing browser");
                check(pb->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !edWave3->isPatchBrowserOpen(),
                      "Second Esc with empty search query closes PatchBrowserComponent");
            }

            // 13. Wave 3: Concurrent processBlock + MIDI Note/CC Automation + Rapid 0.5x..2.0x Resize & Overlay Stress
            std::atomic<bool> stopAudio{false};
            std::atomic<bool> audioFinite{true};
            std::thread audioThread([&]() {
                juce::AudioBuffer<float> abuf(2, 128);
                int step = 0;
                while (!stopAudio.load(std::memory_order_relaxed)) {
                    juce::MidiBuffer midi;
                    if (step % 6 == 0)
                        midi.addEvent(juce::MidiMessage::noteOn(1, 48 + (step % 24), static_cast<juce::uint8>(100)), 0);
                    if (step % 6 == 3)
                        midi.addEvent(juce::MidiMessage::noteOff(1, 48 + ((step - 3) % 24)), 64);
                    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, (step * 11) & 127), 16);
                    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, (step * 17) & 127), 32);
                    abuf.clear();
                    proc->processBlock(abuf, midi);
                    for (int ch = 0; ch < 2; ++ch) {
                        const float *d = abuf.getReadPointer(ch);
                        for (int i = 0; i < 128; ++i) {
                            if (!std::isfinite(d[i]))
                                audioFinite.store(false, std::memory_order_relaxed);
                        }
                    }
                    ++step;
                }
            });

            static constexpr float kScales[] = {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 0.85f, 1.0f};
            for (int iter = 0; iter < 3; ++iter) {
                for (float sc : kScales) {
                    edWave3->setZoomScale(sc);
                    edWave3->setKeyboardVisible((iter % 2) == 0);
                    edWave3->openPatchBrowser();
                    edWave3->refreshFromProcessorNow();
                    edWave3->closePatchBrowser();
                    edWave3->openSettingsDialog();
                    edWave3->setSettingsTabIndex(iter % 4);
                    edWave3->closeSettingsDialog();
                }
            }
            stopAudio.store(true, std::memory_order_relaxed);
            audioThread.join();
            check(audioFinite.load(), "Concurrent processBlock + MIDI/CC + rapid 0.5x..2.0x resize/overlay stress produces 100% finite audio");
        }

        // 14. Interactive MIDI Learn: CC 120/121/123 guard, CC 0-119 capture, immediate apply, flushHostNotification, unlearn
        {
            auto pLearn = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
            pLearn->prepareToPlay(48000.0, 256);
            pLearn->loadInitPatch();
            auto &ccMap = pLearn->midiCc();
            juce::AudioBuffer<float> buf(2, 256);

            const float beforeHz = pLearn->snapshotCurrentPatchFromApvts().filter.cutoffHz;
            ccMap.startLearn(vanguard_plugin::pid::kFltCutoff);
            check(ccMap.isLearning(vanguard_plugin::pid::kFltCutoff) && ccMap.learningDisplayName() == "Filter Cutoff",
                  "MIDI Learn arms flt_cutoff with display name");

            juce::MidiBuffer modeMidi;
            modeMidi.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(110)), 0);
            modeMidi.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 32);
            modeMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 64);
            modeMidi.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 96);
            pLearn->processBlock(buf, modeMidi);
            check(ccMap.isLearning(vanguard_plugin::pid::kFltCutoff) && ccMap.assignment(vanguard_plugin::pid::kFltCutoff) == -1,
                  "CC 120/121/123 never hijack armed MIDI Learn");
            check(pLearn->readTelemetry().engine.activeVoices == 0,
                  "CC 120/123 still silence notes while MIDI Learn is armed");

            // Capture CC 0 (Bank Select MSB) cleanly and apply immediately without swallowing it
            juce::MidiBuffer learnMidi;
            learnMidi.addEvent(juce::MidiMessage::controllerEvent(1, 0, 12), 0);
            pLearn->processBlock(buf, learnMidi);
            check(!ccMap.isLearning() && ccMap.assignment(vanguard_plugin::pid::kFltCutoff) == 0,
                  "MIDI Learn captures CC 0 through processBlock");
            const float afterHz = pLearn->snapshotCurrentPatchFromApvts().filter.cutoffHz;
            check(afterHz < beforeHz * 0.5f,
                  "Captured CC 0 value (12) immediately updates flt_cutoff in processBlock");
            check(ccMap.flushHostNotification() && !ccMap.flushHostNotification(),
                  "flushHostNotification fires once after MIDI Learn capture");

            // Capture CC 1 (Mod Wheel) without double-triggering rtModWheel7_
            ccMap.startLearn(vanguard_plugin::pid::kFltReso);
            juce::MidiBuffer modLearnMidi;
            modLearnMidi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 100), 0);
            pLearn->processBlock(buf, modLearnMidi);
            check(ccMap.assignment(vanguard_plugin::pid::kFltReso) == 1 && pLearn->readTelemetry().modWheel7 == 0,
                  "Learning CC 1 binds flt_reso without double-triggering Mod Wheel");

            // Unlearn removes CC 0 binding
            ccMap.assignCc(vanguard_plugin::pid::kFltCutoff, -1);
            ccMap.assignCc(vanguard_plugin::pid::kFltReso, -1);
            juce::MidiBuffer postUnlearn;
            postUnlearn.addEvent(juce::MidiMessage::controllerEvent(1, 0, 127), 0);
            pLearn->processBlock(buf, postUnlearn);
            check(ccMap.assignment(vanguard_plugin::pid::kFltCutoff) == -1
                  && std::abs(pLearn->snapshotCurrentPatchFromApvts().filter.cutoffHz - beforeHz) < 1.0f,
                  "Unlearn clears CC 0 binding and restores host cutoff");
        }
    }

    tmpDir.deleteRecursively();

    if (gFailures == 0) {
        std::cout << "[PASS] test_vanguard_plugin: all SUITE-* invariants, MIDI, state save/restore, WAV/MIDI drag, and 1180x760/880 UI audits passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] test_vanguard_plugin failed with " << gFailures << " error(s).\n";
    return 1;
}
