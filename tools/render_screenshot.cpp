/* SPDX-License-Identifier: MPL-2.0 */
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{

bool savePng(const juce::Image &img, const juce::File &file)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream os(file);
    if (!os.openedOk())
        return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream(img, os);
}

juce::Image renderComponent(juce::Component &comp, float scale = 1.0f)
{
    const int pw = std::max(1, static_cast<int>(std::lround(static_cast<float>(comp.getWidth()) * scale)));
    const int ph = std::max(1, static_cast<int>(std::lround(static_cast<float>(comp.getHeight()) * scale)));
    juce::Image img(juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        comp.paintEntireComponent(g, false);
    }
    return img;
}

} // namespace

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI guiInit;

    juce::String outArg = "docs/screenshots";
    juce::String bashDirArg;
    bool selfTestOnly = false;
    for (int i = 1; i < argc; ++i) {
        const juce::String a(argv[i]);
        if (a == "--self-test") {
            selfTestOnly = true;
            continue;
        }
        if (a == "--out" && i + 1 < argc) {
            outArg = argv[++i];
            continue;
        }
        if (a == "--bash-dir" && i + 1 < argc) {
            bashDirArg = argv[++i];
            continue;
        }
    }

    const juce::File tmpDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("openvanguard_shot_" + juce::String(juce::Random::getSystemRandom().nextInt(999999)));
    tmpDir.createDirectory();

    int exitCode = 0;
    {
        vanguard_plugin::ProcessorOptions opts;
        opts.disableLastSession = true;
        opts.isolatedDataDir = tmpDir;
        vanguard_plugin::OpenVanguardProcessor::globalDefaultOptions() = opts;

        auto proc = std::make_unique<vanguard_plugin::OpenVanguardProcessor>(opts);
        proc->prepareToPlay(48000.0, 256);

        auto editor = std::make_unique<vanguard_plugin::OpenVanguardEditor>(*proc);

        // 1. Audit collapsed 1180 x 760 layout
        editor->setKeyboardVisible(false);
        editor->setSize(vanguard_plugin::OpenVanguardEditor::kLogicalW,
                        vanguard_plugin::OpenVanguardEditor::kCollapsedLogicalH);
        editor->resized();
        editor->refreshFromProcessorNow();
        const auto errCollapsed = editor->runFullEditorAudit();
        if (errCollapsed.isNotEmpty()) {
            std::cerr << "[FAIL] Collapsed 1180x760 UI audit: " << errCollapsed << "\n";
            exitCode = 1;
        }

        // 2. Audit expanded 1180 x 880 layout
        editor->setKeyboardVisible(true);
        editor->setSize(vanguard_plugin::OpenVanguardEditor::kLogicalW,
                        vanguard_plugin::OpenVanguardEditor::kExpandedLogicalH);
        editor->resized();
        editor->refreshFromProcessorNow();
        const auto errExpanded = editor->runFullEditorAudit();
        if (errExpanded.isNotEmpty()) {
            std::cerr << "[FAIL] Expanded 1180x880 UI audit: " << errExpanded << "\n";
            exitCode = 1;
        }

        if (!selfTestOnly && exitCode == 0) {
            const juce::File outDir(outArg);
            outDir.createDirectory();

            // Enable Analog Unison (4 voices, Analog 60%) before patch selection so patch dirty '*' stays clean
            if (auto *uOn = proc->apvts().getParameter(suite::kParamUnisonOn))
                uOn->setValueNotifyingHost(1.0f);

            // Render real DSP audio blocks on patch #19 ("GAT Lead 37" — expressive Stereo Trancegate lead!) to capture authentic live scope!
            proc->selectBankPatch("vanguard_alan_m", 19);
            std::array<float, 256> liveScope{};
            {
                juce::AudioBuffer<float> buf(2, 256);
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::noteOn(1, 57, static_cast<juce::uint8>(108)), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(104)), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(106)), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 72, static_cast<juce::uint8>(102)), 0);
                for (int b = 0; b < 16; ++b) {
                    proc->processBlock(buf, midi);
                    midi.clear();
                }
                liveScope = proc->readTelemetry().engine.scope;
            }

            const uint64_t heldChordLo = (1ULL << 45) | (1ULL << 52) | (1ULL << 57) | (1ULL << 60);
            const uint64_t heldChordHi = (1ULL << (64 - 64)) | (1ULL << (69 - 64)) | (1ULL << (72 - 64));
            proc->setShowcaseTelemetry(heldChordLo, heldChordHi, 10200, 74, liveScope, 4, 16);

            // Shot 1: docs/screenshots/preview.png — 1180 x 760 crisp main hardware rack view
            editor->setKeyboardVisible(false);
            editor->setSize(vanguard_plugin::OpenVanguardEditor::kLogicalW,
                            vanguard_plugin::OpenVanguardEditor::kCollapsedLogicalH);
            editor->resized();
            editor->refreshFromProcessorNow();
            if (!savePng(renderComponent(*editor, 1.0f), outDir.getChildFile("preview.png"))) {
                std::cerr << "[FAIL] Failed to write preview.png\n";
                exitCode = 1;
            }

            // Shot 2: docs/screenshots/trancegate_arp.png — 1180 x 880 expanded performance view with Ladder LP 24 dB + Stereo Trancegate + 61-key MIDI deck
            proc->selectBankPatch("vanguard_alan_m", 70); // "GAT Dark Break" (Ladder LP 24 dB + Stereo Gate!)
            proc->setShowcaseTelemetry(heldChordLo, heldChordHi, 11400, 92, liveScope, 6, 12);

            editor->setKeyboardVisible(true);
            editor->setSize(vanguard_plugin::OpenVanguardEditor::kLogicalW,
                            vanguard_plugin::OpenVanguardEditor::kExpandedLogicalH);
            editor->resized();
            editor->refreshFromProcessorNow();
            if (!savePng(renderComponent(*editor, 1.0f), outDir.getChildFile("trancegate_arp.png"))) {
                std::cerr << "[FAIL] Failed to write trancegate_arp.png\n";
                exitCode = 1;
            }

            if (bashDirArg.isNotEmpty()) {
                const juce::File bDir(bashDirArg);
                bDir.createDirectory();

                editor->setZoomScale(1.0f);
                editor->setKeyboardVisible(false);
                editor->refreshFromProcessorNow();
                savePng(renderComponent(*editor, 1.0f), bDir.getChildFile("vanguard_collapsed_100.png"));

                editor->setKeyboardVisible(true);
                editor->refreshFromProcessorNow();
                savePng(renderComponent(*editor, 1.0f), bDir.getChildFile("vanguard_expanded_100.png"));

                editor->openPatchBrowser();
                savePng(renderComponent(*editor, 1.0f), bDir.getChildFile("vanguard_patch_browser_100.png"));
                editor->closePatchBrowser();

                editor->openSettingsDialog();
                static constexpr const char *kTabNames[6] = {"audio", "midi", "tuning", "interface", "postfx", "guide"};
                for (int t = 0; t < 6; ++t) {
                    editor->setSettingsTabIndex(t);
                    savePng(renderComponent(*editor, 1.0f), bDir.getChildFile("vanguard_settings_" + juce::String(kTabNames[t]) + "_100.png"));
                }
                editor->closeSettingsDialog();

                editor->setZoomScale(0.75f);
                editor->refreshFromProcessorNow();
                savePng(renderComponent(*editor, 1.0f), bDir.getChildFile("vanguard_expanded_075.png"));
            }

            std::cout << "[OK] Audited UI (0 overlaps, 100% tooltips) and rendered preview.png + trancegate_arp.png to "
                      << outDir.getFullPathName() << "\n";
        }
    }

    tmpDir.deleteRecursively();
    return exitCode;
}
