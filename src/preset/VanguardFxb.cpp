/* SPDX-License-Identifier: MPL-2.0 */
#include "preset/VanguardFxb.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vanguard
{

namespace
{

uint32_t readBE32(const uint8_t *p) noexcept
{
    return (static_cast<uint32_t>(p[0]) << 24)
         | (static_cast<uint32_t>(p[1]) << 16)
         | (static_cast<uint32_t>(p[2]) << 8)
         | static_cast<uint32_t>(p[3]);
}

float readBEFloat(const uint8_t *p) noexcept
{
    const uint32_t bits = readBE32(p);
    float val = 0.0f;
    std::memcpy(&val, &bits, sizeof(float));
    if (!std::isfinite(val))
        return 0.0f;
    return val;
}

void writeBE32(std::vector<uint8_t> &out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void writeBEFloat(std::vector<uint8_t> &out, float f)
{
    const float safe = std::isfinite(f) ? f : 0.0f;
    uint32_t bits = 0u;
    std::memcpy(&bits, &safe, sizeof(uint32_t));
    writeBE32(out, bits);
}

std::string decodeLatin1Name(const uint8_t *p, size_t maxLen)
{
    std::string out;
    out.reserve(maxLen);
    for (size_t i = 0; i < maxLen; ++i) {
        const uint8_t c = p[i];
        if (c == 0u)
            break;
        if (c >= 0x20u && c < 0x7Fu) {
            out.push_back(static_cast<char>(c));
        } else if (c >= 0x80u) {
            // Convert Latin-1 high byte to valid UTF-8 so JUCE String never rejects or drops characters.
            out.push_back(static_cast<char>(0xC0u | (c >> 6)));
            out.push_back(static_cast<char>(0x80u | (c & 0x3Fu)));
        }
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

void writeAsciiName28(std::vector<uint8_t> &out, const std::string &name)
{
    uint8_t buf[28]{};
    size_t dst = 0;
    for (size_t i = 0; i < name.size() && dst < 27; ++i) {
        const auto c = static_cast<uint8_t>(name[i]);
        if (c >= 0x20u && c < 0x7Fu) {
            buf[dst++] = c;
        } else if ((c & 0xE0u) == 0xC0u && i + 1 < name.size()) {
            const auto c2 = static_cast<uint8_t>(name[i + 1]);
            if ((c2 & 0xC0u) == 0x80u) {
                const uint32_t cp = ((static_cast<uint32_t>(c & 0x1Fu) << 6) | static_cast<uint32_t>(c2 & 0x3Fu));
                if (cp <= 0xFFu)
                    buf[dst++] = static_cast<uint8_t>(cp);
                ++i;
            }
        }
    }
    out.insert(out.end(), buf, buf + 28);
}

bool parseSingleFxCk(const uint8_t *ptr, size_t avail, VanguardPatch &outPatch, size_t &bytesConsumed, std::string &err)
{
    if (avail < 56u) {
        err = "Truncated FxCk record header.";
        return false;
    }
    const uint32_t magic = readBE32(ptr + 0);
    // ptr + 4 is byteSize: intentionally ignored when 0 (host export quirk).
    const uint32_t fxMagic = readBE32(ptr + 8);
    const uint32_t fxID = readBE32(ptr + 16);
    const uint32_t numParams = readBE32(ptr + 24);

    if (magic != kFourCC_CcnK || fxMagic != kFourCC_FxCk) {
        err = "Expected 'CcnK' / 'FxCk' program record.";
        return false;
    }
    if (fxID != kFourCC_VGRD) {
        err = "Unsupported fxID (expected 'VGRD').";
        return false;
    }
    if (numParams < static_cast<uint32_t>(kNumVgrdParams) || numParams > 512u) {
        err = "Unexpected parameter count in 'VGRD' record.";
        return false;
    }
    const size_t needed = 56u + static_cast<size_t>(numParams) * 4u;
    if (avail < needed) {
        err = "Truncated 'VGRD' float parameter array.";
        return false;
    }

    const std::string name = decodeLatin1Name(ptr + 28, 28u);
    float params[kNumVgrdParams]{};
    for (int i = 0; i < kNumVgrdParams; ++i)
        params[i] = readBEFloat(ptr + 56u + static_cast<size_t>(i) * 4u);

    outPatch = VanguardPatch::fromVgrdFloats(name, params);
    bytesConsumed = needed;
    return true;
}

void appendFxCkRecord(std::vector<uint8_t> &out, const VanguardPatch &patch)
{
    float params[kNumVgrdParams]{};
    patch.toVgrdFloats(params);

    writeBE32(out, kFourCC_CcnK);
    writeBE32(out, static_cast<uint32_t>(kVgrdFxpBytes - 8u)); // 432
    writeBE32(out, kFourCC_FxCk);
    writeBE32(out, 1u); // format version
    writeBE32(out, kFourCC_VGRD);
    writeBE32(out, 1u); // fxVersion
    writeBE32(out, static_cast<uint32_t>(kNumVgrdParams)); // 96
    writeAsciiName28(out, patch.name);
    for (int i = 0; i < kNumVgrdParams; ++i)
        writeBEFloat(out, params[i]);
}

} // namespace

FxbParseResult parseVanguardFxbOrFxp(const uint8_t *data, size_t size)
{
    FxbParseResult res;
    if (data == nullptr || size < 56u) {
        res.error = "Buffer too small for VST2 preset/bank.";
        return res;
    }

    const uint32_t magic = readBE32(data + 0);
    // data + 4 is byteSize (must tolerate 0!)
    const uint32_t fxMagic = readBE32(data + 8);
    const uint32_t fxID = readBE32(data + 16);

    if (magic != kFourCC_CcnK) {
        res.error = "Missing 'CcnK' chunk magic.";
        return res;
    }
    if (fxID != kFourCC_VGRD) {
        res.error = "Invalid plugin FourCC (expected 'VGRD').";
        return res;
    }

    if (fxMagic == kFourCC_FxCk) {
        VanguardPatch patch;
        size_t consumed = 0u;
        if (!parseSingleFxCk(data, size, patch, consumed, res.error))
            return res;
        res.ok = true;
        res.isBank = false;
        res.patches.push_back(std::move(patch));
        return res;
    }

    if (fxMagic == kFourCC_FxBk) {
        if (size < kVgrdFxbHeaderBytes) {
            res.error = "Truncated 'FxBk' bank header.";
            return res;
        }
        const uint32_t numPrograms = readBE32(data + 24);
        if (numPrograms == 0u || numPrograms > 1024u) {
            res.error = "Invalid numPrograms in 'FxBk' header.";
            return res;
        }
        res.patches.reserve(numPrograms);
        size_t offset = kVgrdFxbHeaderBytes;
        for (uint32_t i = 0; i < numPrograms; ++i) {
            if (offset >= size) {
                res.error = "Truncated 'FxBk' program table.";
                res.patches.clear();
                return res;
            }
            VanguardPatch patch;
            size_t consumed = 0u;
            if (!parseSingleFxCk(data + offset, size - offset, patch, consumed, res.error)) {
                res.patches.clear();
                return res;
            }
            res.patches.push_back(std::move(patch));
            offset += consumed;
        }
        res.ok = true;
        res.isBank = true;
        return res;
    }

    res.error = "Unsupported chunk format (expected 'FxBk' or 'FxCk').";
    return res;
}

std::vector<uint8_t> writeVanguardFxp(const VanguardPatch &patch)
{
    std::vector<uint8_t> out;
    out.reserve(kVgrdFxpBytes);
    appendFxCkRecord(out, patch);
    return out;
}

std::vector<uint8_t> writeVanguardFxb(const std::vector<VanguardPatch> &patches)
{
    const uint32_t count = patches.empty() ? 1u : static_cast<uint32_t>(std::min<size_t>(patches.size(), 1024u));
    const size_t totalSize = kVgrdFxbHeaderBytes + static_cast<size_t>(count) * kVgrdFxpBytes;

    std::vector<uint8_t> out;
    out.reserve(totalSize);

    writeBE32(out, kFourCC_CcnK);
    writeBE32(out, static_cast<uint32_t>(totalSize - 8u));
    writeBE32(out, kFourCC_FxBk);
    writeBE32(out, 1u); // version
    writeBE32(out, kFourCC_VGRD);
    writeBE32(out, 1u); // fxVersion
    writeBE32(out, count);
    out.insert(out.end(), 128u, 0u); // future[128]

    if (patches.empty()) {
        appendFxCkRecord(out, VanguardPatch::makeInit());
    } else {
        for (uint32_t i = 0; i < count; ++i)
            appendFxCkRecord(out, patches[i]);
    }
    return out;
}

} // namespace vanguard
