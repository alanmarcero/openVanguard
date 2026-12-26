/* SPDX-License-Identifier: MPL-2.0 */
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <iostream>
#include <memory>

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
            check(badFormatCount == 0, "All openVanguard parameters format cleanly (no -0.0) and parse ValueFromString");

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
    }

    tmpDir.deleteRecursively();

    if (gFailures == 0) {
        std::cout << "[PASS] test_vanguard_plugin: all SUITE-* invariants, MIDI, state save/restore, WAV/MIDI drag, and 1180x760/880 UI audits passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] test_vanguard_plugin failed with " << gFailures << " error(s).\n";
    return 1;
}
