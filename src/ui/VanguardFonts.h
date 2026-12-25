/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "VanguardBinaryData.h"
#include <juce_graphics/juce_graphics.h>

namespace vanguard_ui
{

struct VanguardFonts
{
    static juce::Typeface::Ptr brandItalic()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor(
            VanguardBinaryData::ArchivoBoldItalic_ttf, VanguardBinaryData::ArchivoBoldItalic_ttfSize);
        return tf;
    }

    static juce::Typeface::Ptr headerCond()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor(
            VanguardBinaryData::ArchivoSemiCondensedBold_ttf, VanguardBinaryData::ArchivoSemiCondensedBold_ttfSize);
        return tf;
    }

    static juce::Typeface::Ptr condensedBold()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor(
            VanguardBinaryData::ArchivoCondensedBold_ttf, VanguardBinaryData::ArchivoCondensedBold_ttfSize);
        return tf;
    }

    static juce::Typeface::Ptr uiSans()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor(
            VanguardBinaryData::JostSemiBold_ttf, VanguardBinaryData::JostSemiBold_ttfSize);
        return tf;
    }

    static juce::Typeface::Ptr mono()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor(
            VanguardBinaryData::JetBrainsMonoMedium_ttf, VanguardBinaryData::JetBrainsMonoMedium_ttfSize);
        return tf;
    }

    static juce::Font make(const juce::Typeface::Ptr &tf, float heightPx, float kerning = 0.0f)
    {
        juce::Font f(juce::FontOptions(tf).withPointHeight(heightPx));
        if (kerning != 0.0f)
            f.setExtraKerningFactor(kerning);
        return f;
    }
};

// 2000s Brushed Titanium-Cobalt Hardware Trance Rack Color Palette
namespace pal
{
inline const juce::Colour kChassisTop   {0xff222936};
inline const juce::Colour kChassisMid   {0xff181e29};
inline const juce::Colour kChassisBot   {0xff11161f};
inline const juce::Colour kRackEar      {0xff2a3242};
inline const juce::Colour kCardTop      {0xff232b3a};
inline const juce::Colour kCardBot      {0xff171d28};
inline const juce::Colour kCardCobaltTop{0xff1e2a3f};
inline const juce::Colour kCardCobaltBot{0xff131c2c};
inline const juce::Colour kCardBorder   {0xff364359};
inline const juce::Colour kCardHiLine   {0x3898bdff};
inline const juce::Colour kHeaderBar    {0xff131924};
inline const juce::Colour kOledGlassTop {0xff070d16};
inline const juce::Colour kOledGlassBot {0xff04080f};
inline const juce::Colour kOledGrid     {0x2438d4ff};
inline const juce::Colour kCyan         {0xff29e3ff};
inline const juce::Colour kCyanBright   {0xffb8f6ff};
inline const juce::Colour kCobaltIce    {0xff4f9cff};
inline const juce::Colour kVioletIce    {0xff7b8cff};
inline const juce::Colour kAmber        {0xffffb838};
inline const juce::Colour kInk          {0xffe9eff8};
inline const juce::Colour kInkMuted     {0xff94a3b8};
inline const juce::Colour kInkDim       {0xff64748b};
} // namespace pal

} // namespace vanguard_ui
