/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardEffects.h"
#include "dsp/VanguardEngine.h"
#include "dsp/VanguardFilter.h"
#include "dsp/VanguardOscillator.h"
#include "dsp/VanguardPatch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numeric>
#include <vector>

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

double computeRms(const std::vector<float> &x)
{
    if (x.empty())
        return 0.0;
    double sum = 0.0;
    for (float v : x)
        sum += static_cast<double>(v) * static_cast<double>(v);
    return std::sqrt(sum / static_cast<double>(x.size()));
}

bool allFinite(const std::vector<float> &x)
{
    for (float v : x) {
        if (!std::isfinite(v))
            return false;
    }
    return true;
}

// Measures energy at targetHz via Goertzel/DFT projection
double bandAmplitudeAt(const std::vector<float> &x, double sr, double targetHz)
{
    if (x.empty())
        return 0.0;
    const double w = 2.0 * 3.14159265358979323846 * targetHz / sr;
    double re = 0.0, im = 0.0;
    for (size_t n = 0; n < x.size(); ++n) {
        const double ang = w * static_cast<double>(n);
        re += static_cast<double>(x[n]) * std::cos(ang);
        im -= static_cast<double>(x[n]) * std::sin(ang);
    }
    return (2.0 * std::sqrt(re * re + im * im)) / static_cast<double>(x.size());
}

void testAll42Waveforms()
{
    static constexpr double kRates[4] = {44100.0, 48000.0, 96000.0, 192000.0};
    for (double sr : kRates) {
        vanguard::VanguardOscillator osc;
        osc.prepare(sr);

        // Wave 0 must be silent
        {
            osc.reset(12345u, false);
            float maxAbs = 0.0f;
            for (int i = 0; i < 512; ++i) {
                float l = 0.0f, r = 0.0f;
                osc.processSample(0, 440.0f, 0.5f, 0.0f, 1, 1, l, r);
                maxAbs = std::max({maxAbs, std::abs(l), std::abs(r)});
            }
            check(maxAbs == 0.0f, "Wave 0 (Off) must output silence at sr=" + std::to_string(static_cast<int>(sr)));
        }

        std::vector<std::vector<float>> captures(vanguard::kNumTotalWaves);
        for (int w = 1; w < vanguard::kNumTotalWaves; ++w) {
            for (int charMode : {0, 1}) {
                osc.reset(0x55AA1234u, false);
                std::vector<float> bufL(2048), bufR(2048);
                for (size_t i = 0; i < bufL.size(); ++i)
                    osc.processSample(w, 220.0f, 0.42f, 0.0f, 1, charMode, bufL[i], bufR[i]);

                check(allFinite(bufL) && allFinite(bufR),
                      std::string("Wave ") + std::to_string(w) + " (" + vanguard::waveformName(w)
                          + ") finite at sr=" + std::to_string(static_cast<int>(sr)));
                const double rms = computeRms(bufL);
                check(rms > 0.02 && rms < 2.0,
                      std::string("Wave ") + std::to_string(w) + " (" + vanguard::waveformName(w)
                          + ") audible RMS=" + std::to_string(rms));
                if (charMode == 1)
                    captures[static_cast<size_t>(w)] = std::move(bufL);
            }
        }

        // Verify adjacent waveforms at 48 kHz produce distinct signal trajectories
        if (sr == 48000.0) {
            for (int w = 1; w + 1 < vanguard::kNumTotalWaves; ++w) {
                const auto &a = captures[static_cast<size_t>(w)];
                const auto &b = captures[static_cast<size_t>(w + 1)];
                double diffSq = 0.0;
                for (size_t i = 0; i < a.size(); ++i) {
                    const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
                    diffSq += d * d;
                }
                const double diffRms = std::sqrt(diffSq / static_cast<double>(a.size()));
                check(diffRms > 0.01, "Wave " + std::to_string(w) + " vs " + std::to_string(w + 1) + " must be distinct");
            }
        }
    }

    // Verify Vintage 2004 vs Modern HQ character modes produce measurably distinct waveforms
    {
        vanguard::VanguardOscillator osc0, osc1;
        osc0.prepare(48000.0);
        osc1.prepare(48000.0);
        osc0.reset(999u, false);
        osc1.reset(999u, false);
        double diff = 0.0;
        for (int i = 0; i < 1024; ++i) {
            float l0 = 0.0f, r0 = 0.0f, l1 = 0.0f, r1 = 0.0f;
            osc0.processSample(3, 880.0f, 0.5f, 0.0f, 1, 0, l0, r0);
            osc1.processSample(3, 880.0f, 0.5f, 0.0f, 1, 1, l1, r1);
            diff += std::abs(l0 - l1);
        }
        check(diff > 1.0, "Character mode Vintage 2004 vs Modern HQ produces distinct spectral output");
    }

    // Verify Fatness + VCS stereo spread
    {
        vanguard::VanguardOscillator osc;
        osc.prepare(48000.0);
        osc.reset(42u, true);
        double sideEnergy = 0.0;
        for (int i = 0; i < 2048; ++i) {
            float l = 0.0f, r = 0.0f;
            osc.processSample(22, 220.0f, 0.5f, 0.85f, 7, 1, l, r);
            sideEnergy += (l - r) * (l - r);
        }
        check(sideEnergy > 1.0, "VCS 7x + Fatness creates wide stereo decorrelation");
    }
}

void testAll27Filters()
{
    constexpr double kSr = 48000.0;
    for (int t = 0; t < vanguard::kNumFilterTypes; ++t) {
        vanguard::VanguardFilter flt;
        flt.prepare(kSr);

        // 1. High-resonance fast cutoff sweep stability check (zero NaN, bounded peak)
        bool ok = true;
        float maxPeak = 0.0f;
        double sumSq = 0.0;
        uint32_t rng = 0x12345678u;
        for (int i = 0; i < 4096; ++i) {
            rng = rng * 1664525u + 1013904223u;
            const float noise = (static_cast<float>(rng >> 8) * (1.0f / 8388608.0f) - 1.0f) * 0.5f;
            float l = noise, r = noise;
            const float sweepCut = 40.0f * std::pow(400.0f, 0.5f + 0.5f * std::sin(static_cast<float>(i) * 0.015f));
            flt.processSampleStereo(t, sweepCut, 0.94f, 0.65f, l, r);
            if (!std::isfinite(l) || !std::isfinite(r) || std::abs(l) > 8.0f || std::abs(r) > 8.0f) {
                ok = false;
                break;
            }
            maxPeak = std::max(maxPeak, std::abs(l));
            sumSq += static_cast<double>(l) * static_cast<double>(l);
        }
        check(ok && maxPeak > 0.01f && sumSq > 0.01,
              std::string("Filter slot ") + std::to_string(t) + " (" + vanguard::filterTypeName(t) + ") stable & audible");

        // 2. OLED Bode response finite check
        std::array<float, 64> db{};
        vanguard::VanguardFilter::computeMagnitudeResponse(t, 1200.0f, 0.6f, 0.2f, kSr, db.data(), 64);
        bool dbFinite = true;
        for (float v : db) {
            if (!std::isfinite(v))
                dbFinite = false;
        }
        check(dbFinite, "Filter magnitude response finite for slot " + std::to_string(t));
    }

    // 3. Directional frequency slope checks (LP 24 dB Classic #3, Ladder LP 24 dB #20, HP 24 dB #5, BP 24 dB #7, Notch #9)
    auto measureToneGain = [](int fltType, float cutoffHz, double probeHz) {
        constexpr double sr = 48000.0;
        vanguard::VanguardFilter f;
        f.prepare(sr);
        std::vector<float> out;
        out.reserve(2048);
        for (int n = 0; n < 3072; ++n) {
            float s = 0.35f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * probeHz * n / sr));
            float r = s;
            f.processSampleStereo(fltType, cutoffHz, 0.20f, 0.0f, s, r);
            if (n >= 1024)
                out.push_back(s);
        }
        return bandAmplitudeAt(out, sr, probeHz);
    };

    const double lp24Low  = measureToneGain(3, 1000.0f, 150.0);
    const double lp24High = measureToneGain(3, 1000.0f, 6000.0);
    check(lp24Low > lp24High * 12.0, "LP 24 dB (#3) strongly attenuates 6 kHz relative to 150 Hz");

    const double lad24Low  = measureToneGain(20, 1000.0f, 150.0);
    const double lad24High = measureToneGain(20, 1000.0f, 6000.0);
    const double lp12High  = measureToneGain(2, 1000.0f, 6000.0);
    check(lad24Low > lad24High * 12.0 && lad24High < lp12High,
          "ZDF Ladder LP 24 dB (#20) passes bass and rolls off steeper than LP 12 dB (#2)");

    const double hp24Low  = measureToneGain(5, 1500.0f, 180.0);
    const double hp24High = measureToneGain(5, 1500.0f, 8000.0);
    check(hp24High > hp24Low * 12.0, "HP 24 dB (#5) strongly attenuates 180 Hz relative to 8 kHz");

    const double bpCenter = measureToneGain(7, 1200.0f, 1200.0);
    const double bpLow    = measureToneGain(7, 1200.0f, 150.0);
    const double bpHigh   = measureToneGain(7, 1200.0f, 8000.0);
    check(bpCenter > bpLow * 5.0 && bpCenter > bpHigh * 5.0, "BP 24 dB (#7) peaks at center and rejects extremes");

    const double notchCenter = measureToneGain(9, 1200.0f, 1200.0);
    const double notchLow    = measureToneGain(9, 1200.0f, 200.0);
    const double notchHigh   = measureToneGain(9, 1200.0f, 6000.0);
    check(notchCenter < notchLow * 0.25 && notchCenter < notchHigh * 0.25, "Notch (#9) rejects center frequency");
}

void testTrancegateArpFxAndUnison()
{
    // 1. Stereo Trancegate L/R independent chopping + de-clicked contour smoothness
    {
        vanguard::VanguardTrancegate gate;
        gate.prepare(48000.0);
        vanguard::TrancegateParams gp;
        gp.on = true;
        gp.stereo = true;
        gp.speedDiv = 1; // 1/16
        gp.maskL16 = 0xFFFFu; // Left always ON
        gp.maskR16 = 0x0000u; // Right always GATED OFF
        gp.contour = 0.25f;
        gp.mix = 1.0f;
        gp.wetLevel = 1.0f;
        gp.velSens = 0.0f;

        std::vector<float> sigL(4800, 0.5f), sigR(4800, 0.5f);
        gate.processBlock(gp, sigL.data(), sigR.data(), 4800, 140.0, true, 0.0);

        // Skip initial 400-sample release ramp on Right channel, then measure
        double rmsL = 0.0, rmsR = 0.0;
        for (size_t i = 800; i < sigL.size(); ++i) {
            rmsL += sigL[i] * sigL[i];
            rmsR += sigR[i] * sigR[i];
        }
        check(rmsL > 100.0 && rmsR < 1e-4, "Stereo Trancegate independently gates L and R bitmasks");

        // Verify zero click discontinuity on alternating 0x5555 chop
        gp.maskL16 = 0x5555u;
        gp.maskR16 = 0xAAAAu;
        std::fill(sigL.begin(), sigL.end(), 0.8f);
        std::fill(sigR.begin(), sigR.end(), 0.8f);
        gate.reset();
        gate.processBlock(gp, sigL.data(), sigR.data(), 4800, 140.0, true, 0.0);
        float maxStepDelta = 0.0f;
        for (size_t i = 1; i < sigL.size(); ++i)
            maxStepDelta = std::max(maxStepDelta, std::abs(sigL[i] - sigL[i - 1]));
        check(maxStepDelta < 0.05f, "Trancegate exponential contour prevents sample-step click discontinuities");
    }

    // 2. All 5 Arpeggiator modes + Hold/Latch
    {
        for (int mode = 0; mode < 5; ++mode) {
            vanguard::VanguardArpeggiator arp;
            arp.prepare(48000.0);
            vanguard::ArpParams ap;
            ap.on = true;
            ap.hold = true;
            ap.mode = mode;
            ap.octaves = 2;
            ap.syncDiv = static_cast<int>(vanguard::SyncDiv::Sixteenth);
            ap.gate = 0.5f;

            arp.noteOn(60, 0.9f, true);
            arp.noteOn(64, 0.9f, true);
            arp.noteOn(67, 0.9f, true);
            // Release physical keys while Hold is active: arp must keep running!
            arp.noteOff(60, true, false);
            arp.noteOff(64, true, false);
            arp.noteOff(67, true, false);

            std::vector<int> triggeredNotes;
            std::array<vanguard::VanguardArpeggiator::NoteEvent, 64> evs{};
            for (int b = 0; b < 40; ++b) {
                const int n = arp.processBlock(ap, 1024, 150.0, false, 0.0, evs.data(), 64);
                for (int i = 0; i < n; ++i) {
                    if (evs[static_cast<size_t>(i)].isNoteOn)
                        triggeredNotes.push_back(evs[static_cast<size_t>(i)].midiNote);
                }
            }
            check(triggeredNotes.size() >= 6, "Arp mode " + std::to_string(mode) + " triggers latched sequence");
            if (mode == 0) {
                check(triggeredNotes[0] == 60 && triggeredNotes[1] == 64 && triggeredNotes[2] == 67 && triggeredNotes[3] == 72,
                      "Arp Up mode ascends cleanly across 2 octaves");
            } else if (mode == 1) {
                check(triggeredNotes[0] == 79 && triggeredNotes[1] == 76 && triggeredNotes[2] == 72,
                      "Arp Down mode descends cleanly from top octave");
            }
        }
    }

    // 3. Analog Unison invariants: ±0.70710678f 2-voice equal-power pan, Hermite drift, ZDF ~210 Hz Body center anchor
    {
        const float p0 = vanguard::VanguardEngine::unisonPanForSlot(0, 2);
        const float p1 = vanguard::VanguardEngine::unisonPanForSlot(1, 2);
        check(std::abs(p0 - (-0.70710678f)) < 1e-6f && std::abs(p1 - 0.70710678f) < 1e-6f,
              "2-voice Analog Unison pan equals +/-0.70710678f equal-power law");

        const float wA = vanguard::VanguardEngine::unisonHermiteWander(1u, 1.000);
        const float wB = vanguard::VanguardEngine::unisonHermiteWander(1u, 1.005);
        check(std::isfinite(wA) && std::isfinite(wB) && std::abs(wB - wA) < 0.05f,
              "Hermite drift wander trajectory is continuous and smooth");

        vanguard::VanguardEngine eng;
        eng.prepare(48000.0, 2048);
        auto patch = vanguard::VanguardPatch::makeInit();
        patch.osc[0] = {3, -24, 0.0f, 0.5f, 1.0f, false}; // Sawtooth at C2 (~65.4 Hz, fundamental < 210 Hz!)
        patch.osc[1].wave = 0;
        patch.osc[2].wave = 0;
        patch.fatness = 0.0f;
        patch.vcsVoices = 1;
        patch.amp.spread = 0.5f;
        patch.delay.on = false;
        patch.reverb.on = false;
        patch.filter.cutoffHz = 16000.0f;
        patch.filter.resonance = 0.1f;
        eng.setPatch(patch);

        vanguard::VanguardEngine::UnisonParams uni;
        uni.enabled = true;
        uni.model = 1; // Analog 60% default
        uni.voices = 4;
        uni.detuneCents = 22.0f;
        uni.spread = 1.0f;
        uni.body = 1.0f;
        uni.vintage = 1.0f;
        eng.setUnisonParams(uni);

        eng.noteOn(36, 1.0f); // C2 = 65.41 Hz

        // Test arbitrary block sizes 1, 7, 64, 513, 2048 simultaneously!
        static constexpr int kBlkSizes[5] = {1, 7, 64, 513, 2048};
        std::vector<float> midSig, sideSig;
        for (int iter = 0; iter < 12; ++iter) {
            const int bs = kBlkSizes[iter % 5];
            std::vector<float> l(static_cast<size_t>(bs)), r(static_cast<size_t>(bs));
            eng.renderBlock(l.data(), r.data(), bs);
            check(allFinite(l) && allFinite(r), "Engine finite across arbitrary block size " + std::to_string(bs));
            for (int i = 0; i < bs; ++i) {
                midSig.push_back(0.5f * (l[static_cast<size_t>(i)] + r[static_cast<size_t>(i)]));
                sideSig.push_back(0.5f * (l[static_cast<size_t>(i)] - r[static_cast<size_t>(i)]));
            }
        }

        // Fundamental 65.41 Hz (< 210 Hz ZDF crossover) must stay strongly anchored in Mid relative to Side,
        // while upper harmonics (> 650 Hz) spread into Side!
        const double lowMid  = bandAmplitudeAt(midSig, 48000.0, 65.41);
        const double lowSide = bandAmplitudeAt(sideSig, 48000.0, 65.41);
        const double hiSide  = computeRms(sideSig);
        check(lowMid > lowSide * 4.0 && hiSide > 0.01,
              "ZDF ~210 Hz Body crossover anchors sub-bass fundamental dead-center while spreading upper harmonics");
    }

    // 4. Delay & Reverb tails
    {
        vanguard::VanguardFxChain fx;
        fx.prepare(48000.0);
        for (int dMode = 0; dMode < 4; ++dMode) {
            fx.reset();
            vanguard::DelayParams dp;
            dp.on = true;
            dp.mode = dMode;
            dp.leftSync = static_cast<int>(vanguard::SyncDiv::Sixteenth);
            dp.rightSync = static_cast<int>(vanguard::SyncDiv::Eighth);
            dp.feedback = 0.55f;
            dp.mix = 0.65f;
            std::vector<float> l(12000, 0.0f), r(12000, 0.0f);
            for (int i = 0; i < 400; ++i)
                l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.5f * std::sin(0.1f * static_cast<float>(i));
            fx.processDelay(dp, l.data(), r.data(), 12000, 140.0);
            double tailE = 0.0;
            for (size_t i = 4000; i < 12000; ++i)
                tailE += l[i] * l[i] + r[i] * r[i];
            check(allFinite(l) && allFinite(r) && tailE > 0.05, "Delay mode " + std::to_string(dMode) + " produces clean echo tail");
        }

        for (bool lush : {false, true}) {
            fx.reset();
            vanguard::ReverbParams rp;
            rp.on = true;
            rp.lushHall = lush;
            rp.roomSize = 0.78f;
            rp.mix = 0.60f;
            std::vector<float> l(12000, 0.0f), r(12000, 0.0f);
            for (int i = 0; i < 400; ++i)
                l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.5f * std::sin(0.12f * static_cast<float>(i));
            fx.processReverb(rp, l.data(), r.data(), 12000);
            double tailE = 0.0;
            for (size_t i = 3000; i < 12000; ++i)
                tailE += l[i] * l[i] + r[i] * r[i];
            check(allFinite(l) && allFinite(r) && tailE > 0.02,
                  std::string("Reverb mode ") + (lush ? "Lush Hall" : "Classic") + " produces stereo tail");
        }
    }

    // 5. Default 24-voice and max 32-voice polyphony
    {
        vanguard::VanguardPatch initPatch = vanguard::VanguardPatch::makeInit();
        check(initPatch.maxPolyphony == 24, "Default init patch maxPolyphony == 24");
        check(vanguard::VanguardEngine::kMaxVoices == 32, "Engine kMaxVoices == 32");

        vanguard::VanguardEngine eng;
        eng.prepare(48000.0, 256);
        initPatch.delay.on = false;
        initPatch.reverb.on = false;
        eng.setPatch(initPatch);

        for (int n = 48; n < 72; ++n)
            eng.noteOn(n, 0.85f);
        std::vector<float> l(128), r(128);
        eng.renderBlock(l.data(), r.data(), 128);
        check(allFinite(l) && allFinite(r) && eng.activeVoiceCount() == 24,
              "Default init patch sustains 24 simultaneous voices");

        initPatch.maxPolyphony = vanguard::VanguardEngine::kMaxVoices;
        eng.setPatch(initPatch);
        for (int n = 72; n < 80; ++n)
            eng.noteOn(n, 0.85f);
        eng.renderBlock(l.data(), r.data(), 128);
        check(allFinite(l) && allFinite(r) && eng.activeVoiceCount() == 32,
              "Max polyphony sustains 32 simultaneous voices");
    }
}

} // namespace

int main()
{
    testAll42Waveforms();
    testAll27Filters();
    testTrancegateArpFxAndUnison();

    if (gFailures == 0) {
        std::cout << "[PASS] test_vanguard_dsp: all 42 waves, 27 ZDF filters, Stereo Trancegate, 5-mode Arp, FX, and Analog Unison passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] test_vanguard_dsp failed with " << gFailures << " error(s).\n";
    return 1;
}
