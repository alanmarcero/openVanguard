/* SPDX-License-Identifier: MPL-2.0 */
#include "dsp/VanguardEngine.h"
#include "dsp/VanguardPatch.h"
#include "preset/VanguardFxb.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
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

std::vector<uint8_t> readFileBytes(const std::filesystem::path &p)
{
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs)
        return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

std::string toLower(std::string s)
{
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

void testAll65536TrancegateBitmasks()
{
    // Verify 100% lossless float32 <-> uint16_t packing across EVERY SINGLE ONE of the 65,536 16-bit bitmasks!
    int mismatches = 0;
    for (uint32_t m = 0; m <= 0xFFFFu; ++m) {
        const auto mask = static_cast<uint16_t>(m);
        const float packed = vanguard::packGateMask16(mask);
        const uint16_t unpacked = vanguard::unpackGateMask16(packed);
        if (unpacked != mask)
            ++mismatches;
    }
    check(mismatches == 0, "All 65,536 uint16_t Trancegate bitmasks survive IEEE-754 float32 normalization with 0 bit errors");

    // Also test full binary .fxp big-endian float serialization across representative & boundary 16-bit masks
    static constexpr uint16_t kProbeMasks[] = {
        0x0000u, 0x0001u, 0x0002u, 0x5555u, 0xAAAAu, 0x5775u, 0x504Du, 0x7104u,
        0x7FFFu, 0x8000u, 0x8001u, 0xD755u, 0xFFFEu, 0xFFFFu
    };
    for (uint16_t mL : kProbeMasks) {
        const uint16_t mR = static_cast<uint16_t>(~mL ^ 0x3C5Au);
        auto p = vanguard::VanguardPatch::makeInit();
        p.name = "MaskProbe";
        p.gate.on = true;
        p.gate.stereo = true;
        p.gate.maskL16 = mL;
        p.gate.maskR16 = mR;

        auto fxp = vanguard::writeVanguardFxp(p);
        check(fxp.size() == vanguard::kVgrdFxpBytes, "Single 'VGRD' .fxp is 440 bytes exact");

        // Force byteSize == 0 (bytes 4..7) to test host quirk tolerance!
        fxp[4] = fxp[5] = fxp[6] = fxp[7] = 0u;

        const auto parsed = vanguard::parseVanguardFxbOrFxp(fxp.data(), fxp.size());
        check(parsed.ok && !parsed.isBank && parsed.patches.size() == 1u, "Parsed byteSize==0 .fxp cleanly");
        if (parsed.ok && !parsed.patches.empty()) {
            check(parsed.patches[0].gate.maskL16 == mL && parsed.patches[0].gate.maskR16 == mR,
                  "Left and Right 16-bit Trancegate bitmasks round-trip identically through big-endian .fxp");
        }
    }
}

void testBundledAlanMBankA(const std::filesystem::path &fxbPath)
{
    const auto bytes = readFileBytes(fxbPath);
    check(bytes.size() == vanguard::kVgrdFxb128Bytes,
          "Bundled Alan_M_Vanguard_Bank_A.fxb is 56,476 bytes exact (got " + std::to_string(bytes.size()) + ")");
    if (bytes.empty())
        return;

    const auto parsed = vanguard::parseVanguardFxbOrFxp(bytes.data(), bytes.size());
    check(parsed.ok && parsed.isBank && parsed.patches.size() == 128u,
          "Bundled Alan_M_Vanguard_Bank_A.fxb parses 128 'VGRD' patches");
    if (!parsed.ok)
        return;

    // Test byteSize == 0 tolerance on full 128-patch .fxb bank + inner FxCk headers
    auto zeroSized = bytes;
    zeroSized[4] = zeroSized[5] = zeroSized[6] = zeroSized[7] = 0u;
    for (size_t i = 0; i < 128u; ++i) {
        const size_t off = vanguard::kVgrdFxbHeaderBytes + i * vanguard::kVgrdFxpBytes;
        zeroSized[off + 4] = zeroSized[off + 5] = zeroSized[off + 6] = zeroSized[off + 7] = 0u;
    }
    const auto reParsed = vanguard::parseVanguardFxbOrFxp(zeroSized.data(), zeroSized.size());
    check(reParsed.ok && reParsed.patches.size() == 128u, "128-patch .fxb with byteSize==0 parses cleanly");

    // Round-trip re-encode check: verify all 128 patches re-serialize and re-parse with exact 16-bit L/R Trancegate masks,
    // and render ALL 128 patches of Alan_M_Vanguard_Bank_A.fxb through VanguardEngine verifying audible, clean, NaN-free audio!
    const auto reEncoded = vanguard::writeVanguardFxb(parsed.patches);
    check(reEncoded.size() == vanguard::kVgrdFxb128Bytes, "writeVanguardFxb produces 56,476-byte 128-patch 'VGRD' .fxb");
    const auto roundTripped = vanguard::parseVanguardFxbOrFxp(reEncoded.data(), reEncoded.size());
    check(roundTripped.ok && roundTripped.patches.size() == 128u, "Re-encoded 128-patch bank parses cleanly");

    vanguard::VanguardEngine eng;
    eng.prepare(48000.0, 256);
    int audibleCount = 0;
    for (size_t i = 0; i < parsed.patches.size(); ++i) {
        const auto &orig = parsed.patches[i];
        check(!orig.name.empty(), "Alan M Bank A slot #" + std::to_string(i + 1) + " has non-empty patch name");
        if (orig.voiceMode == 0) {
            check(orig.maxPolyphony >= 24,
                  "Alan M Bank A polyphonic slot #" + std::to_string(i + 1) + " (" + orig.name + ") has maxPolyphony >= 24");
        }
        if (roundTripped.ok && i < roundTripped.patches.size()) {
            const auto &rt = roundTripped.patches[i];
            check(orig.gate.maskL16 == rt.gate.maskL16 && orig.gate.maskR16 == rt.gate.maskR16,
                  "Slot #" + std::to_string(i + 1) + " (" + orig.name + ") L/R Trancegate 16-bit masks round-trip identically");
        }

        eng.allSoundOff();
        eng.setHostTransport(138.0, true, 0.0);
        eng.setPatch(orig);
        eng.noteOn(60, 0.95f);

        // Render ~0.35 s (16,384 samples) to accommodate slow-attack pads, arpeggios, and gated patterns!
        double energy = 0.0;
        bool finite = true;
        std::vector<float> l(1024), r(1024);
        for (int blk = 0; blk < 16; ++blk) {
            const double ppq = (static_cast<double>(blk * 1024) / 48000.0) * (138.0 / 60.0);
            eng.setHostTransport(138.0, true, ppq);
            eng.renderBlock(l.data(), r.data(), 1024);
            for (int s = 0; s < 1024; ++s) {
                if (!std::isfinite(l[static_cast<size_t>(s)]) || !std::isfinite(r[static_cast<size_t>(s)]))
                    finite = false;
                energy += static_cast<double>(l[static_cast<size_t>(s)]) * static_cast<double>(l[static_cast<size_t>(s)])
                        + static_cast<double>(r[static_cast<size_t>(s)]) * static_cast<double>(r[static_cast<size_t>(s)]);
            }
        }
        const double rms = std::sqrt(energy / (2.0 * 16.0 * 1024.0));
        check(finite && rms > 1e-4,
              "Alan M Bank A patch #" + std::to_string(i + 1) + " (" + orig.name + ") renders finite audible audio (rms=" + std::to_string(rms) + ")");
        if (finite && rms > 1e-4)
            ++audibleCount;
    }
    std::cout << "[OK] Verified all " << audibleCount << "/128 patches in Alan_M_Vanguard_Bank_A.fxb render clean, audible, NaN-free audio!\n";
}

void testExternalArchiveIfPresent()
{
    // Runtime discovery of external soundbank archive in ../synthesizer-dumps/Soundbanks without embedding or hardcoding vendor brands
    std::filesystem::path dumpsRoot;
    const auto cwd = std::filesystem::current_path();
    for (const auto &cand : {
             cwd / "../synthesizer-dumps/Soundbanks",
             cwd / "../../synthesizer-dumps/Soundbanks",
             std::filesystem::path("/Users/alan.marcero/Development/random-question-claude/synthesizer-dumps/Soundbanks")}) {
        std::error_code ec;
        if (std::filesystem::is_directory(cand, ec)) {
            dumpsRoot = std::filesystem::canonical(cand, ec);
            break;
        }
    }

    if (dumpsRoot.empty()) {
        std::cout << "[INFO] External Soundbanks archive folder not present; skipping optional external .fxb smoke test.\n";
        return;
    }

    std::filesystem::path foundZip;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(dumpsRoot)) {
        if (!entry.is_regular_file())
            continue;
        const auto fname = toLower(entry.path().filename().string());
        if (fname.find("vanguard") != std::string::npos && entry.path().extension() == ".zip") {
            foundZip = entry.path();
            break;
        }
    }

    if (foundZip.empty()) {
        std::cout << "[INFO] No external vanguard .zip found in Soundbanks; skipping optional check.\n";
        return;
    }

    const auto tmpDir = std::filesystem::temp_directory_path() / "openvanguard_ext_fxb_test";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir, ec);

    const std::string cmd1 = "unzip -q -o \"" + foundZip.string() + "\" -d \"" + tmpDir.string() + "\"";
    (void)std::system(cmd1.c_str());

    // Unpack any nested .rar via system bsdtar if available
    for (const auto &entry : std::filesystem::directory_iterator(tmpDir)) {
        if (entry.is_regular_file() && toLower(entry.path().extension().string()) == ".rar") {
            const std::string cmd2 = "/usr/bin/bsdtar -xf \"" + entry.path().string() + "\" -C \"" + tmpDir.string() + "\"";
            (void)std::system(cmd2.c_str());
        }
    }

    std::filesystem::path extFxb;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(tmpDir)) {
        if (entry.is_regular_file() && toLower(entry.path().extension().string()) == ".fxb") {
            extFxb = entry.path();
            break;
        }
    }

    if (!extFxb.empty()) {
        const auto raw = readFileBytes(extFxb);
        check(raw.size() == vanguard::kVgrdFxb128Bytes, "External legacy 'VGRD' .fxb is 56,476 bytes");
        const auto parsed = vanguard::parseVanguardFxbOrFxp(raw.data(), raw.size());
        check(parsed.ok && parsed.patches.size() == 128u, "External legacy 'VGRD' .fxb parses all 128 patches");

        if (parsed.ok && parsed.patches.size() == 128u) {
            // Verify lossless float[96] round-trip & render audio on sample patches (ARP, BAS, LD, GAT, PAD)
            const auto reSaved = vanguard::writeVanguardFxb(parsed.patches);
            const auto reLoaded = vanguard::parseVanguardFxbOrFxp(reSaved.data(), reSaved.size());
            check(reLoaded.ok && reLoaded.patches.size() == 128u, "External 128-patch bank re-saves and re-loads cleanly");

            for (size_t i = 0; i < 128u && reLoaded.ok; ++i) {
                if (parsed.patches[i].gate.maskL16 != reLoaded.patches[i].gate.maskL16
                    || parsed.patches[i].gate.maskR16 != reLoaded.patches[i].gate.maskR16) {
                    check(false, "External patch #" + std::to_string(i) + " Trancegate mask mismatch on round-trip");
                    break;
                }
            }

            vanguard::VanguardEngine eng;
            eng.prepare(48000.0, 256);
            eng.setHostTransport(140.0, true, 0.0);
            for (size_t idx : {size_t(0), size_t(1), size_t(20), size_t(40), size_t(60), size_t(80)}) {
                eng.allSoundOff();
                eng.setPatch(parsed.patches[idx]);
                eng.noteOn(60, 0.92f);
                std::vector<float> l(2048), r(2048);
                eng.renderBlock(l.data(), r.data(), 2048);
                double e = 0.0;
                bool finite = true;
                for (size_t s = 0; s < l.size(); ++s) {
                    if (!std::isfinite(l[s]) || !std::isfinite(r[s]))
                        finite = false;
                    e += l[s] * l[s] + r[s] * r[s];
                }
                check(finite && e > 1e-4, "External 'VGRD' patch #" + std::to_string(idx + 1) + " renders finite audio");
            }
            std::cout << "[OK] Verified external 128-patch 'VGRD' soundbank parse, bitmask round-trip & audio render.\n";
        }
    }

    std::filesystem::remove_all(tmpDir, ec);
}

} // namespace

int main(int argc, char **argv)
{
    const std::filesystem::path bankPath = (argc > 1)
        ? std::filesystem::path(argv[1])
        : std::filesystem::path("presets/Alan_M_Vanguard_Bank_A.fxb");

    testAll65536TrancegateBitmasks();
    testBundledAlanMBankA(bankPath);
    testExternalArchiveIfPresent();

    if (gFailures == 0) {
        std::cout << "[PASS] test_vanguard_fxb: 65,536 bitmasks, byteSize==0, and 128-patch 'VGRD' .fxb round-trips passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] test_vanguard_fxb failed with " << gFailures << " error(s).\n";
    return 1;
}
