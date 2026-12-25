/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardPatch.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vanguard
{

constexpr uint32_t kFourCC_CcnK = 0x43636E4Bu; // 'CcnK'
constexpr uint32_t kFourCC_FxBk = 0x4678426Bu; // 'FxBk' (regular float parameter bank)
constexpr uint32_t kFourCC_FxCk = 0x4678436Bu; // 'FxCk' (regular float parameter preset)
constexpr uint32_t kFourCC_VGRD = 0x56475244u; // 'VGRD'

constexpr size_t kVgrdFxpBytes = 440u;          // 28 header + 28 name + 96*4 floats
constexpr size_t kVgrdFxbHeaderBytes = 156u;    // 28 header + 128 future
constexpr size_t kVgrdFxb128Bytes = kVgrdFxbHeaderBytes + 128u * kVgrdFxpBytes; // 56,476 B exact

struct FxbParseResult
{
    bool ok = false;
    bool isBank = false;
    std::string error;
    std::vector<VanguardPatch> patches;
};

// Parses either a 'VGRD' .fxb ('FxBk', 1..512 programs) or a 'VGRD' .fxp ('FxCk', 1 program).
// Tolerates byteSize == 0 in both outer 'FxBk' and inner 'FxCk' headers.
FxbParseResult parseVanguardFxbOrFxp(const uint8_t *data, size_t size);

// Encodes a single VanguardPatch as a 440-byte big-endian 'CcnK' / 'FxCk' / 'VGRD' .fxp binary.
std::vector<uint8_t> writeVanguardFxp(const VanguardPatch &patch);

// Encodes a bank of patches (typically 128 -> 56,476 bytes exact) as a 'CcnK' / 'FxBk' / 'VGRD' .fxb binary.
std::vector<uint8_t> writeVanguardFxb(const std::vector<VanguardPatch> &patches);

} // namespace vanguard
