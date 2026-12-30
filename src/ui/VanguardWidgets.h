/* SPDX-License-Identifier: MPL-2.0 */
#pragma once

#include "dsp/VanguardEngine.h"
#include "dsp/VanguardFilter.h"
#include "dsp/VanguardOscillator.h"
#include "plugin/PluginProcessor.h"
#include "ui/VanguardFonts.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace vanguard_ui
{

struct ControlInteractionHooks
{
    std::function<void(const juce::String &paramId, juce::Point<int> screenPos)> onContextMenu;
    std::function<void(const juce::String &paramId, const juce::String &helpText)> onHoverParam;
    std::function<void()> onHoverClear;
    std::function<void(const juce::String &tag)> onUndoPush;
};

// Custom LookAndFeel for ComboBoxes & PopupMenus matching the Titanium-Cobalt hardware aesthetic.
class VanguardLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    VanguardLookAndFeel()
    {
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff121822));
        setColour(juce::PopupMenu::textColourId, pal::kInk);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff1f4f78));
        setColour(juce::PopupMenu::highlightedTextColourId, pal::kCyanBright);
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff0d131d));
        setColour(juce::ComboBox::textColourId, pal::kCyanBright);
        setColour(juce::ComboBox::outlineColourId, pal::kCardBorder);
        setColour(juce::ComboBox::arrowColourId, pal::kCyan);
        setColour(juce::TooltipWindow::backgroundColourId, juce::Colour(0xf20e141e));
        setColour(juce::TooltipWindow::textColourId, pal::kInk);
        setColour(juce::TooltipWindow::outlineColourId, pal::kCyan.withAlpha(0.55f));
    }

    void drawComboBox(juce::Graphics &g, int w, int h, bool isDown,
                      int, int, int, int, juce::ComboBox &box) override
    {
        const juce::Rectangle<float> r(0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
        juce::ColourGradient grad(juce::Colour(0xff0f1622), 0.0f, 0.0f,
                                  juce::Colour(0xff090e16), 0.0f, static_cast<float>(h), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, 3.0f);

        g.setColour(isDown ? pal::kCyan : box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(r, 3.0f, 1.0f);

        const float cx = static_cast<float>(w) - 10.0f;
        const float cy = static_cast<float>(h) * 0.5f;
        juce::Path tri;
        tri.startNewSubPath(cx - 3.6f, cy - 1.6f);
        tri.lineTo(cx + 3.6f, cy - 1.6f);
        tri.lineTo(cx, cy + 2.6f);
        tri.closeSubPath();
        g.setColour(pal::kCyan);
        g.fillPath(tri);
    }

    juce::Font getComboBoxFont(juce::ComboBox &) override
    {
        return VanguardFonts::make(VanguardFonts::uiSans(), 11.0f);
    }

    juce::Font getPopupMenuFont() override
    {
        return VanguardFonts::make(VanguardFonts::uiSans(), 12.0f);
    }
};

// Machined Titanium-Aluminum Rotary Knob with glowing Cyan/Cobalt LED arc, silkscreen title & live readout.
// Full SUITE-039 hygiene: right-click/Alt-click opens CC/Lock/Exact Value menu; double-click resets default.
class RackKnob final : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    RackKnob(vanguard_plugin::OpenVanguardProcessor &proc,
             const juce::String &paramId,
             const juce::String &label,
             const juce::String &helpTooltip,
             ControlInteractionHooks hooks,
             bool bipolar = false,
             bool heroLarge = false)
        : proc_(proc),
          hooks_(std::move(hooks)),
          label_(label),
          bipolar_(bipolar),
          hero_(heroLarge)
    {
        setWantsKeyboardFocus(false);
        bindParam(paramId, helpTooltip);
    }

    void bindParam(const juce::String &paramId, const juce::String &newTooltip = {})
    {
        if (dragging_ && param_ != nullptr) {
            param_->endChangeGesture();
            dragging_ = false;
        }
        paramId_ = paramId;
        param_ = dynamic_cast<juce::RangedAudioParameter *>(proc_.apvts().getParameter(paramId_));
        if (newTooltip.isNotEmpty())
            helpText_ = newTooltip;
        setTooltip(helpText_);
        setTitle(label_);
        setDescription(helpText_);
        syncFromParam();
    }

    const juce::String &paramId() const noexcept { return paramId_; }

    void setScrollWheelEnabled(bool enabled) noexcept { scrollEnabled_ = enabled; }

    void syncFromParam()
    {
        if (param_ == nullptr)
            return;
        const float n = std::clamp(param_->convertTo0to1(proc_.midiCc().valueFor(paramId_)), 0.0f, 1.0f);
        const juce::String txt = proc_.midiCc().formattedValueFor(paramId_);
        const int cc = proc_.midiCc().assignment(paramId_);
        const bool lck = proc_.midiCc().isLocked(paramId_);
        if (std::abs(n - norm_) > 0.0005f || txt != valueText_ || cc != assignedCc_ || lck != locked_) {
            norm_ = n;
            valueText_ = txt;
            assignedCc_ = cc;
            locked_ = lck;
            repaint();
        }
    }

    void paint(juce::Graphics &g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float titleH = 12.0f;
        const float valH = 12.0f;
        const float availH = std::max(20.0f, b.getHeight() - titleH - valH);
        const float maxDia = hero_ ? 56.0f : 36.0f;
        const float dia = std::min({b.getWidth() - 10.0f, availH - 4.0f, maxDia});
        const float cx = b.getCentreX();
        const float cy = titleH + availH * 0.5f;
        const float rad = dia * 0.5f;

        // Top silkscreen title
        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), hero_ ? 10.5f : 9.4f, 0.04f));
        g.setColour(hovered_ ? pal::kCyanBright : pal::kInkMuted);
        g.drawText(label_, juce::Rectangle<float>(0.0f, 0.0f, b.getWidth(), titleH),
                   juce::Justification::centred, false);

        // Outer LED value track & active glowing arc (-135 deg .. +135 deg)
        constexpr float kStartAng = -2.35619449f; // -135 deg
        constexpr float kEndAng   =  2.35619449f; // +135 deg
        const float valAng = kStartAng + std::clamp(norm_, 0.0f, 1.0f) * (kEndAng - kStartAng);
        const float arcRad = rad + (hero_ ? 4.2f : 3.2f);

        juce::Path bgTrack;
        bgTrack.addCentredArc(cx, cy, arcRad, arcRad, 0.0f, kStartAng, kEndAng, true);
        g.setColour(juce::Colour(0xff0b1018));
        g.strokePath(bgTrack, juce::PathStrokeType(hero_ ? 3.2f : 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float anchorAng = bipolar_ ? 0.0f : kStartAng;
        if (std::abs(valAng - anchorAng) > 0.015f) {
            const float a0 = std::min(anchorAng, valAng);
            const float a1 = std::max(anchorAng, valAng);
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, arcRad, arcRad, 0.0f, a0, a1, true);

            const juce::Colour arcCol = locked_ ? pal::kAmber : (bipolar_ ? pal::kCobaltIce : pal::kCyan);
            g.setColour(arcCol.withAlpha(0.28f));
            g.strokePath(valArc, juce::PathStrokeType(hero_ ? 5.6f : 4.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(arcCol);
            g.strokePath(valArc, juce::PathStrokeType(hero_ ? 2.6f : 2.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Drop shadow
        g.setColour(juce::Colour(0x88000000));
        g.fillEllipse(cx - rad + 0.8f, cy - rad + 1.8f, dia, dia);

        // Outer machined metallic bevel skirt
        juce::ColourGradient skirtGrad(juce::Colour(0xff4a5870), cx - rad, cy - rad,
                                       juce::Colour(0xff19202c), cx + rad, cy + rad, false);
        g.setGradientFill(skirtGrad);
        g.fillEllipse(cx - rad, cy - rad, dia, dia);

        // Inner brushed dark titanium cap
        const float capR = rad * 0.82f;
        juce::ColourGradient capGrad(juce::Colour(0xff2c3648), cx, cy - capR,
                                     juce::Colour(0xff151b25), cx, cy + capR, false);
        g.setGradientFill(capGrad);
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        g.setColour(hovered_ || dragging_ ? pal::kCyan.withAlpha(0.65f) : juce::Colour(0x55758aa8));
        g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 0.9f);

        // Illuminated pointer line (JUCE 0 rad = 12 o'clock -> sin(a), -cos(a))
        const float sinA = std::sin(valAng);
        const float cosA = -std::cos(valAng);
        const float p0x = cx + sinA * (capR * 0.25f);
        const float p0y = cy + cosA * (capR * 0.25f);
        const float p1x = cx + sinA * (capR * 0.88f);
        const float p1y = cy + cosA * (capR * 0.88f);
        g.setColour(pal::kCyanBright);
        g.drawLine(p0x, p0y, p1x, p1y, hero_ ? 2.3f : 1.8f);

        // Bottom live value readout
        g.setFont(VanguardFonts::make(VanguardFonts::mono(), hero_ ? 9.6f : 8.6f));
        g.setColour(dragging_ || hovered_ ? pal::kCyanBright : pal::kCyan.withAlpha(0.86f));
        g.drawText(valueText_, juce::Rectangle<float>(0.0f, b.getHeight() - valH, b.getWidth(), valH),
                   juce::Justification::centred, false);

        // Optional CC badge dot
        if (assignedCc_ >= 0) {
            g.setColour(juce::Colour(0xff38e292));
            g.fillEllipse(b.getRight() - 6.5f, titleH + 1.0f, 4.5f, 4.5f);
        }
    }

    void mouseEnter(const juce::MouseEvent &) override
    {
        hovered_ = true;
        emitHover();
        repaint();
    }

    void mouseMove(const juce::MouseEvent &) override
    {
        emitHover();
    }

    void mouseExit(const juce::MouseEvent &) override
    {
        hovered_ = false;
        if (hooks_.onHoverClear)
            hooks_.onHoverClear();
        repaint();
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        if (param_ == nullptr)
            return;
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            if (hooks_.onContextMenu)
                hooks_.onContextMenu(paramId_, e.getScreenPosition());
            return;
        }
        if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
            resetToDefault();
            return;
        }
        if (!e.mods.isLeftButtonDown() || proc_.midiCc().isLocked(paramId_))
            return;

        dragging_ = true;
        dragStartY_ = e.position.y;
        dragStartNorm_ = param_->getValue();
        lastShift_ = e.mods.isShiftDown();
        param_->beginChangeGesture();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!dragging_ || param_ == nullptr)
            return;
        const bool shift = e.mods.isShiftDown();
        if (shift != lastShift_) {
            dragStartY_ = e.position.y;
            dragStartNorm_ = param_->getValue();
            lastShift_ = shift;
        }
        const float sens = shift ? (1.0f / 650.0f) : (1.0f / 155.0f);
        const float next = std::clamp(dragStartNorm_ + (dragStartY_ - e.position.y) * sens, 0.0f, 1.0f);
        param_->setValueNotifyingHost(next);
        syncFromParam();
        emitHover();
    }

    void mouseUp(const juce::MouseEvent &) override
    {
        if (dragging_ && param_ != nullptr) {
            param_->endChangeGesture();
            dragging_ = false;
            if (hooks_.onUndoPush)
                hooks_.onUndoPush(paramId_);
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown())
            return;
        resetToDefault();
    }

    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel) override
    {
        if (!scrollEnabled_ || param_ == nullptr || proc_.midiCc().isLocked(paramId_) || std::abs(wheel.deltaY) < 1e-4f)
            return;
        const float step = (e.mods.isShiftDown() ? 0.008f : 0.032f) * (wheel.deltaY > 0.0f ? 1.0f : -1.0f);
        const float next = std::clamp(param_->getValue() + step, 0.0f, 1.0f);
        param_->beginChangeGesture();
        param_->setValueNotifyingHost(next);
        param_->endChangeGesture();
        if (hooks_.onUndoPush)
            hooks_.onUndoPush(paramId_);
        syncFromParam();
        emitHover();
    }

private:
    void resetToDefault()
    {
        if (param_ == nullptr || proc_.midiCc().isLocked(paramId_))
            return;
        proc_.midiCc().resetParamToDefault(paramId_);
        if (hooks_.onUndoPush)
            hooks_.onUndoPush(paramId_ + "_rst");
        syncFromParam();
        emitHover();
    }

    void emitHover()
    {
        if (hooks_.onHoverParam && paramId_.isNotEmpty())
            hooks_.onHoverParam(paramId_, helpText_);
    }

    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;
    juce::String paramId_;
    juce::String label_;
    juce::String helpText_;
    juce::RangedAudioParameter *param_ = nullptr;
    bool bipolar_ = false;
    bool hero_ = false;
    bool scrollEnabled_ = true;

    float norm_ = 0.5f;
    juce::String valueText_;
    int assignedCc_ = -1;
    bool locked_ = false;
    bool hovered_ = false;
    bool dragging_ = false;
    float dragStartY_ = 0.0f;
    float dragStartNorm_ = 0.5f;
    bool lastShift_ = false;
};

// Illuminated Hardware Rack Push-Button with SUITE-039 right-click / Alt-click menu guard.
class RackToggle final : public juce::TextButton
{
public:
    RackToggle(vanguard_plugin::OpenVanguardProcessor &proc,
               const juce::String &paramId,
               const juce::String &text,
               const juce::String &tooltipText,
               ControlInteractionHooks hooks,
               bool dangerAccent = false)
        : juce::TextButton(text),
          proc_(proc),
          hooks_(std::move(hooks)),
          danger_(dangerAccent)
    {
        setWantsKeyboardFocus(false);
        setClickingTogglesState(paramId.isNotEmpty());
        bindParam(paramId, tooltipText);
    }

    void bindParam(const juce::String &paramId, const juce::String &tooltipText = {})
    {
        paramId_ = paramId;
        param_ = paramId_.isNotEmpty()
            ? dynamic_cast<juce::RangedAudioParameter *>(proc_.apvts().getParameter(paramId_))
            : nullptr;
        if (tooltipText.isNotEmpty())
            helpText_ = tooltipText;
        setTooltip(helpText_);
        setTitle(getButtonText());
        setDescription(helpText_);
        syncFromParam();
    }

    void setContextMenuParamId(const juce::String &paramId) { menuParamId_ = paramId; }

    void syncFromParam()
    {
        if (param_ == nullptr)
            return;
        const bool on = proc_.midiCc().valueFor(paramId_) >= 0.5f;
        if (getToggleState() != on)
            setToggleState(on, juce::dontSendNotification);
    }

    void paintButton(juce::Graphics &g, bool hover, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        const bool on = getToggleState();
        const juce::Colour accent = danger_ ? pal::kAmber : pal::kCyan;

        juce::Colour top = on ? accent.withMultipliedBrightness(0.42f) : juce::Colour(0xff232c3b);
        juce::Colour bot = on ? accent.withMultipliedBrightness(0.24f) : juce::Colour(0xff151c27);
        if (hover) {
            top = top.brighter(0.12f);
            bot = bot.brighter(0.12f);
        }
        if (down) {
            top = top.darker(0.15f);
            bot = bot.darker(0.15f);
        }

        juce::ColourGradient grad(top, 0.0f, 0.0f, bot, 0.0f, r.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(r, 2.8f);

        g.setColour(on ? accent.withAlpha(0.90f) : pal::kCardBorder);
        g.drawRoundedRectangle(r, 2.8f, 1.0f);

        // Top LED indicator slit on toggle buttons
        if (getClickingTogglesState()) {
            const juce::Rectangle<float> led(r.getCentreX() - 6.0f, r.getY() + 2.0f, 12.0f, 2.2f);
            g.setColour(on ? accent : juce::Colour(0xff0b0f16));
            g.fillRoundedRectangle(led, 1.0f);
        }

        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), 9.6f, 0.03f));
        g.setColour(on ? pal::kCyanBright : pal::kInk);
        const auto textRect = getClickingTogglesState() ? r.withTrimmedTop(3.0f) : r;
        g.drawText(getButtonText(), textRect, juce::Justification::centred, false);
    }

    void mouseEnter(const juce::MouseEvent &e) override
    {
        const auto &activeId = paramId_.isNotEmpty() ? paramId_ : menuParamId_;
        if (hooks_.onHoverParam && activeId.isNotEmpty())
            hooks_.onHoverParam(activeId, helpText_);
        juce::TextButton::mouseEnter(e);
    }

    void mouseExit(const juce::MouseEvent &e) override
    {
        if (hooks_.onHoverClear)
            hooks_.onHoverClear();
        juce::TextButton::mouseExit(e);
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        menuGesture_ = e.mods.isPopupMenu() || e.mods.isAltDown();
        if (menuGesture_) {
            const auto &activeId = paramId_.isNotEmpty() ? paramId_ : menuParamId_;
            if (activeId.isNotEmpty() && hooks_.onContextMenu)
                hooks_.onContextMenu(activeId, e.getScreenPosition());
            return;
        }
        if (param_ != nullptr) {
            if (proc_.midiCc().isLocked(paramId_))
                return;
            const float next = (param_->getValue() >= 0.5f) ? 0.0f : 1.0f;
            param_->beginChangeGesture();
            param_->setValueNotifyingHost(next);
            param_->endChangeGesture();
            syncFromParam();
            if (hooks_.onUndoPush)
                hooks_.onUndoPush(paramId_);
            return;
        }
        juce::TextButton::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!menuGesture_ && param_ == nullptr)
            juce::TextButton::mouseDrag(e);
    }

    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!menuGesture_ && param_ == nullptr)
            juce::TextButton::mouseUp(e);
    }

private:
    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;
    juce::String paramId_;
    juce::String menuParamId_;
    juce::String helpText_;
    juce::RangedAudioParameter *param_ = nullptr;
    bool danger_ = false;
    bool menuGesture_ = false;
};

// Parameter-bound ComboBox with right-click CC/Lock context menu and dynamic rebinding.
class RackCombo final : public juce::ComboBox
{
public:
    RackCombo(vanguard_plugin::OpenVanguardProcessor &proc,
              const juce::String &paramId,
              const juce::StringArray &items,
              const juce::String &tooltipText,
              ControlInteractionHooks hooks,
              int indexOffset = 0)
        : proc_(proc),
          hooks_(std::move(hooks)),
          indexOffset_(indexOffset)
    {
        setWantsKeyboardFocus(false);
        for (int i = 0; i < items.size(); ++i)
            addItem(items[i], i + 1);
        onChange = [this]() {
            if (suppressChange_ || param_ == nullptr || proc_.midiCc().isLocked(paramId_))
                return;
            const int plain = (getSelectedId() - 1) + indexOffset_;
            param_->beginChangeGesture();
            param_->setValueNotifyingHost(std::clamp(param_->convertTo0to1(static_cast<float>(plain)), 0.0f, 1.0f));
            param_->endChangeGesture();
            if (hooks_.onUndoPush)
                hooks_.onUndoPush(paramId_);
        };
        bindParam(paramId, tooltipText);
    }

    void bindParam(const juce::String &paramId, const juce::String &tooltipText = {})
    {
        paramId_ = paramId;
        param_ = paramId_.isNotEmpty()
            ? dynamic_cast<juce::RangedAudioParameter *>(proc_.apvts().getParameter(paramId_))
            : nullptr;
        if (tooltipText.isNotEmpty())
            helpText_ = tooltipText;
        setTooltip(helpText_);
        setTitle(paramId_);
        setDescription(helpText_);
        syncFromParam();
    }

    void syncFromParam()
    {
        if (param_ == nullptr)
            return;
        const int plain = juce::roundToInt(proc_.midiCc().valueFor(paramId_));
        const int targetId = (plain - indexOffset_) + 1;
        if (getSelectedId() != targetId) {
            suppressChange_ = true;
            setSelectedId(targetId, juce::dontSendNotification);
            suppressChange_ = false;
        }
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            if (paramId_.isNotEmpty() && hooks_.onContextMenu)
                hooks_.onContextMenu(paramId_, e.getScreenPosition());
            return;
        }
        juce::ComboBox::mouseDown(e);
    }

    void mouseEnter(const juce::MouseEvent &e) override
    {
        if (hooks_.onHoverParam && paramId_.isNotEmpty())
            hooks_.onHoverParam(paramId_, helpText_);
        juce::ComboBox::mouseEnter(e);
    }

    void mouseExit(const juce::MouseEvent &e) override
    {
        if (hooks_.onHoverClear)
            hooks_.onHoverClear();
        juce::ComboBox::mouseExit(e);
    }

private:
    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;
    juce::String paramId_;
    juce::String helpText_;
    juce::RangedAudioParameter *param_ = nullptr;
    int indexOffset_ = 0;
    bool suppressChange_ = false;
};

// Live single-cycle Oscillator Mini Waveform Icon next to each 42-wave ComboBox.
class MiniWavePreview final : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    MiniWavePreview(vanguard_plugin::OpenVanguardProcessor &proc, int oscIndex, ControlInteractionHooks hooks)
        : proc_(proc), oscIdx_(std::clamp(oscIndex, 0, 2)), hooks_(std::move(hooks))
    {
        setWantsKeyboardFocus(false);
        const juce::String tip = "Osc " + juce::String(oscIdx_ + 1)
                               + " Live Waveform Icon - Click to step through all 42 waveforms";
        setTooltip(tip);
        setTitle("Osc " + juce::String(oscIdx_ + 1) + " Wave Icon");
        setDescription(tip);
        refreshWave();
    }

    void refreshWave()
    {
        const auto p = proc_.snapshotCurrentPatchFromApvts();
        const int w = p.osc[static_cast<size_t>(oscIdx_)].wave;
        const float pw = p.osc[static_cast<size_t>(oscIdx_)].pw;
        const bool muted = p.osc[static_cast<size_t>(oscIdx_)].mute;
        if (w != wave_ || std::abs(pw - pw_) > 0.01f || muted != muted_) {
            wave_ = w;
            pw_ = pw;
            muted_ = muted;
            vanguard::VanguardOscillator::renderWavePreview(wave_, pw_, samples_.data(), static_cast<int>(samples_.size()));
            repaint();
        }
    }

    void paint(juce::Graphics &g) override
    {
        const auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour(0xff080d14));
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(pal::kCardBorder);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);

        g.setColour(pal::kOledGrid);
        g.drawHorizontalLine(static_cast<int>(r.getCentreY()), r.getX() + 2.0f, r.getRight() - 2.0f);

        juce::Path path;
        const float x0 = r.getX() + 3.5f;
        const float w = std::max(4.0f, r.getWidth() - 7.0f);
        const float cy = r.getCentreY();
        const float amp = r.getHeight() * 0.36f;
        for (size_t i = 0; i < samples_.size(); ++i) {
            const float px = x0 + (static_cast<float>(i) / static_cast<float>(samples_.size() - 1)) * w;
            const float py = cy - std::clamp(samples_[i], -1.1f, 1.1f) * amp;
            if (i == 0)
                path.startNewSubPath(px, py);
            else
                path.lineTo(px, py);
        }
        const juce::Colour traceCol = (muted_ || wave_ == 0) ? pal::kInkDim : pal::kCyan;
        g.setColour(traceCol.withAlpha(0.32f));
        g.strokePath(path, juce::PathStrokeType(2.8f));
        g.setColour(traceCol);
        g.strokePath(path, juce::PathStrokeType(1.3f));
    }

    void mouseEnter(const juce::MouseEvent &) override
    {
        if (hooks_.onHoverParam)
            hooks_.onHoverParam(vanguard_plugin::pid::kOscWave[oscIdx_], getTooltip());
    }

    void mouseExit(const juce::MouseEvent &) override
    {
        if (hooks_.onHoverClear)
            hooks_.onHoverClear();
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        const char *id = vanguard_plugin::pid::kOscWave[oscIdx_];
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            if (hooks_.onContextMenu)
                hooks_.onContextMenu(id, e.getScreenPosition());
            return;
        }
        if (auto *p = proc_.apvts().getParameter(id)) {
            if (proc_.midiCc().isLocked(id))
                return;
            const int next = (wave_ + 1) % vanguard::kNumTotalWaves;
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(next)));
            p->endChangeGesture();
            if (hooks_.onUndoPush)
                hooks_.onUndoPush(id);
            refreshWave();
        }
    }

private:
    vanguard_plugin::OpenVanguardProcessor &proc_;
    int oscIdx_ = 0;
    ControlInteractionHooks hooks_;
    int wave_ = -1;
    float pw_ = 0.5f;
    bool muted_ = false;
    std::array<float, 64> samples_{};
};

// Center-Top Glass OLED Display Bay: Real-time 3-Oscillator Summing Waveform Scope + Filter Frequency Response Curve.
class OledDisplayBay final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    OledDisplayBay(vanguard_plugin::OpenVanguardProcessor &proc, ControlInteractionHooks hooks)
        : proc_(proc), hooks_(std::move(hooks))
    {
        setWantsKeyboardFocus(false);
        const juce::String tip =
            "OLED Glass Display - Left: Live 3-Oscillator Summing Scope | Right: Multimode ZDF Filter Response (Drag to sweep Cutoff & Resonance)";
        setTooltip(tip);
        setTitle("OLED Scope & Filter Display");
        setDescription(tip);
        refreshDisplay(proc_.readTelemetry());
    }

    void refreshDisplay(const vanguard_plugin::UiTelemetrySnapshot &tele)
    {
        const auto patch = proc_.snapshotCurrentPatchFromApvts();
        patchName_ = proc_.currentPatchName();
        filterName_ = vanguard::filterTypeName(patch.filter.type);
        voices_ = tele.engine.activeVoices;
        bpm_ = static_cast<int>(std::lround(tele.bpm));
        arpOn_ = patch.arp.on;
        gateOn_ = patch.gate.on;
        vintageMode_ = (patch.characterMode == 0);

        // 1. Scope trace: use live engine output when voices are sounding, otherwise render clean 3-Osc summing composite!
        float livePeak = 0.0f;
        for (float s : tele.engine.scope)
            livePeak = std::max(livePeak, std::abs(s));

        if (livePeak > 0.015f) {
            // Find rising zero-crossing for rock-solid scope trigger
            int trig = 0;
            for (int i = 1; i < 128; ++i) {
                if (tele.engine.scope[static_cast<size_t>(i - 1)] <= 0.0f
                    && tele.engine.scope[static_cast<size_t>(i)] > 0.0f) {
                    trig = i;
                    break;
                }
            }
            float windowPeak = 0.22f;
            for (int i = 0; i < 128; ++i)
                windowPeak = std::max(windowPeak, std::abs(tele.engine.scope[static_cast<size_t>((trig + i) & 255)]));
            const float normScale = 0.88f / windowPeak;
            for (int i = 0; i < 128; ++i)
                scopePts_[static_cast<size_t>(i)] = std::clamp(tele.engine.scope[static_cast<size_t>((trig + i) & 255)] * normScale, -1.0f, 1.0f);
        } else {
            scopePts_.fill(0.0f);
            std::array<float, 128> tmp{};
            float sumPeak = 1e-4f;
            for (int o = 0; o < 3; ++o) {
                const auto &op = patch.osc[static_cast<size_t>(o)];
                if (op.mute || op.wave <= 0 || op.level <= 0.001f)
                    continue;
                vanguard::VanguardOscillator::renderWavePreview(op.wave, op.pw, tmp.data(), 128);
                for (int i = 0; i < 128; ++i)
                    scopePts_[static_cast<size_t>(i)] += tmp[static_cast<size_t>(i)] * op.level;
            }
            for (float v : scopePts_)
                sumPeak = std::max(sumPeak, std::abs(v));
            if (sumPeak > 1e-3f) {
                const float inv = 0.88f / sumPeak;
                for (float &v : scopePts_)
                    v *= inv;
            }
        }

        // 2. Recompute Filter Bode Magnitude Response only when filter parameters change
        if (patch.filter.type != cachedFltType_
            || std::abs(patch.filter.cutoffHz - cachedCutHz_) > 0.8f
            || std::abs(patch.filter.resonance - cachedReso_) > 0.003f
            || std::abs(patch.filter.drive - cachedDrive_) > 0.005f) {
            cachedFltType_ = patch.filter.type;
            cachedCutHz_ = patch.filter.cutoffHz;
            cachedReso_ = patch.filter.resonance;
            cachedDrive_ = patch.filter.drive;
            vanguard::VanguardFilter::computeMagnitudeResponse(
                cachedFltType_, cachedCutHz_, cachedReso_, cachedDrive_, 48000.0,
                fltDb_.data(), static_cast<int>(fltDb_.size()));
        }

        repaint();
    }

    void paint(juce::Graphics &g) override
    {
        const auto b = getLocalBounds().toFloat();

        // Outer machined bezel & deep curved glass OLED screen
        g.setColour(juce::Colour(0x90000000));
        g.fillRoundedRectangle(b.expanded(0.8f), 6.0f);

        juce::ColourGradient glass(pal::kOledGlassTop, b.getX(), b.getY(),
                                   pal::kOledGlassBot, b.getX(), b.getBottom(), false);
        g.setGradientFill(glass);
        g.fillRoundedRectangle(b, 5.5f);

        // Top glass specular reflection band
        juce::ColourGradient sheen(juce::Colour(0x18a6dcff), b.getX(), b.getY(),
                                   juce::Colour(0x00a6dcff), b.getX(), b.getY() + 26.0f, false);
        g.setGradientFill(sheen);
        g.fillRoundedRectangle(b.withHeight(26.0f), 5.5f);

        g.setColour(pal::kCyan.withAlpha(0.42f));
        g.drawRoundedRectangle(b.reduced(0.6f), 5.5f, 1.2f);

        // Header telemetry bar (top 20 px)
        const juce::Rectangle<float> hdr(b.getX() + 10.0f, b.getY() + 4.0f, b.getWidth() - 20.0f, 16.0f);
        g.setFont(VanguardFonts::make(VanguardFonts::mono(), 10.2f));
        g.setColour(pal::kCyanBright);
        g.drawText(patchName_.toUpperCase(), hdr.withWidth(220.0f), juce::Justification::centredLeft, true);

        const juce::String rightTele = filterName_.toUpperCase()
                                     + "  |  V:" + juce::String(voices_)
                                     + "  |  " + juce::String(bpm_) + " BPM"
                                     + (arpOn_ ? "  [ARP]" : "")
                                     + (gateOn_ ? "  [GATE]" : "");
        g.setFont(VanguardFonts::make(VanguardFonts::mono(), 8.8f));
        g.setColour(pal::kCyan.withAlpha(0.85f));
        g.drawText(rightTele, hdr.withTrimmedLeft(210.0f), juce::Justification::centredRight, true);

        g.setColour(pal::kOledGrid);
        g.drawHorizontalLine(static_cast<int>(b.getY() + 22.0f), b.getX() + 6.0f, b.getRight() - 6.0f);

        // Split plotting panes
        const auto plotArea = b.reduced(8.0f, 4.0f).withTrimmedTop(21.0f);
        const float midX = plotArea.getCentreX();
        scopeRect_ = plotArea.withRight(midX - 5.0f);
        filterRect_ = plotArea.withLeft(midX + 5.0f);

        g.setColour(pal::kOledGrid);
        g.drawVerticalLine(static_cast<int>(midX), plotArea.getY(), plotArea.getBottom());

        // --- LEFT PANE: 3-Oscillator Summing Scope ---
        drawGraticule(g, scopeRect_, "3-OSC SUMMING SCOPE");
        const auto scopePlot = scopeRect_.withTrimmedTop(11.0f).reduced(1.5f, 2.5f);
        juce::Path scopePath;
        for (size_t i = 0; i < scopePts_.size(); ++i) {
            const float px = scopePlot.getX()
                           + (static_cast<float>(i) / static_cast<float>(scopePts_.size() - 1)) * scopePlot.getWidth();
            const float py = scopePlot.getCentreY() - scopePts_[i] * (scopePlot.getHeight() * 0.44f);
            if (i == 0)
                scopePath.startNewSubPath(px, py);
            else
                scopePath.lineTo(px, py);
        }
        g.setColour(pal::kCyan.withAlpha(0.22f));
        g.strokePath(scopePath, juce::PathStrokeType(4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(pal::kCyanBright);
        g.strokePath(scopePath, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // --- RIGHT PANE: Filter Bode Frequency Response ---
        drawGraticule(g, filterRect_, "ZDF FILTER RESPONSE");
        juce::Path fltLine;
        juce::Path fltFill;
        const float fyBot = filterRect_.getBottom() - 2.0f;
        for (size_t i = 0; i < fltDb_.size(); ++i) {
            const float nx = static_cast<float>(i) / static_cast<float>(fltDb_.size() - 1);
            const float px = filterRect_.getX() + nx * filterRect_.getWidth();
            // Map [-36..+20 dB] -> bottom..top
            const float ny = std::clamp((fltDb_[i] + 36.0f) / 56.0f, 0.0f, 1.0f);
            const float py = fyBot - ny * (filterRect_.getHeight() - 12.0f);
            if (i == 0) {
                fltLine.startNewSubPath(px, py);
                fltFill.startNewSubPath(px, fyBot);
                fltFill.lineTo(px, py);
            } else {
                fltLine.lineTo(px, py);
                fltFill.lineTo(px, py);
            }
        }
        fltFill.lineTo(filterRect_.getRight(), fyBot);
        fltFill.closeSubPath();

        juce::ColourGradient fillGrad(pal::kCobaltIce.withAlpha(0.32f), filterRect_.getX(), filterRect_.getY(),
                                      pal::kCobaltIce.withAlpha(0.03f), filterRect_.getX(), fyBot, false);
        g.setGradientFill(fillGrad);
        g.fillPath(fltFill);

        g.setColour(pal::kCobaltIce.withAlpha(0.35f));
        g.strokePath(fltLine, juce::PathStrokeType(3.6f));
        g.setColour(pal::kCyan);
        g.strokePath(fltLine, juce::PathStrokeType(1.6f));

        // Cutoff / Resonance glowing reticle dot
        const float cutLogNorm = std::clamp(std::log10(std::max(20.0f, cachedCutHz_) / 20.0f) / 3.0f, 0.0f, 1.0f);
        const float dotX = filterRect_.getX() + cutLogNorm * filterRect_.getWidth();
        const int binIdx = std::clamp(static_cast<int>(std::lround(cutLogNorm * static_cast<float>(fltDb_.size() - 1))),
                                      0, static_cast<int>(fltDb_.size()) - 1);
        const float dotNy = std::clamp((fltDb_[static_cast<size_t>(binIdx)] + 36.0f) / 56.0f, 0.0f, 1.0f);
        const float dotY = fyBot - dotNy * (filterRect_.getHeight() - 12.0f);
        g.setColour(pal::kCyan.withAlpha(0.35f));
        g.fillEllipse(dotX - 6.0f, dotY - 6.0f, 12.0f, 12.0f);
        g.setColour(pal::kCyanBright);
        g.fillEllipse(dotX - 2.8f, dotY - 2.8f, 5.6f, 5.6f);
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        if (!filterRect_.contains(e.position))
            return;
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            const auto sp = e.getScreenPosition();
            proc_.midiCc().showMenu({vanguard_plugin::pid::kFltCutoff, vanguard_plugin::pid::kFltReso},
                                    *this, juce::Rectangle<int>(sp.x, sp.y, 1, 1));
            return;
        }
        draggingFilter_ = true;
        if (auto *pCut = proc_.apvts().getParameter(vanguard_plugin::pid::kFltCutoff))
            pCut->beginChangeGesture();
        if (auto *pRes = proc_.apvts().getParameter(vanguard_plugin::pid::kFltReso))
            pRes->beginChangeGesture();
        applyFilterDrag(e.position);
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (draggingFilter_)
            applyFilterDrag(e.position);
    }

    void mouseUp(const juce::MouseEvent &) override
    {
        if (!draggingFilter_)
            return;
        draggingFilter_ = false;
        if (auto *pCut = proc_.apvts().getParameter(vanguard_plugin::pid::kFltCutoff))
            pCut->endChangeGesture();
        if (auto *pRes = proc_.apvts().getParameter(vanguard_plugin::pid::kFltReso))
            pRes->endChangeGesture();
        if (hooks_.onUndoPush)
            hooks_.onUndoPush("oled_flt");
    }

private:
    static void drawGraticule(juce::Graphics &g, juce::Rectangle<float> r, const char *caption)
    {
        g.setColour(pal::kOledGrid);
        for (int i = 1; i < 4; ++i) {
            const float x = r.getX() + (static_cast<float>(i) * 0.25f) * r.getWidth();
            g.drawVerticalLine(static_cast<int>(x), r.getY(), r.getBottom());
        }
        g.drawHorizontalLine(static_cast<int>(r.getCentreY()), r.getX(), r.getRight());

        g.setFont(VanguardFonts::make(VanguardFonts::mono(), 7.8f));
        g.setColour(pal::kInkDim);
        g.drawText(caption, r.withHeight(10.0f).reduced(2.0f, 0.0f), juce::Justification::topLeft, false);
    }

    void applyFilterDrag(juce::Point<float> pt)
    {
        const float nx = std::clamp((pt.x - filterRect_.getX()) / std::max(1.0f, filterRect_.getWidth()), 0.0f, 1.0f);
        const float ny = std::clamp(1.0f - (pt.y - filterRect_.getY()) / std::max(1.0f, filterRect_.getHeight()), 0.0f, 1.0f);
        const float hz = 20.0f * std::pow(1000.0f, nx);

        if (!proc_.midiCc().isLocked(vanguard_plugin::pid::kFltCutoff)) {
            if (auto *pCut = proc_.apvts().getParameter(vanguard_plugin::pid::kFltCutoff))
                pCut->setValueNotifyingHost(pCut->convertTo0to1(hz));
        }
        if (!proc_.midiCc().isLocked(vanguard_plugin::pid::kFltReso)) {
            if (auto *pRes = proc_.apvts().getParameter(vanguard_plugin::pid::kFltReso))
                pRes->setValueNotifyingHost(ny);
        }
    }

    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;

    juce::String patchName_{"GAT Cobalt Anthem AM"};
    juce::String filterName_{"Ladder LP 24 dB"};
    int voices_ = 0;
    int bpm_ = 138;
    bool arpOn_ = false;
    bool gateOn_ = true;
    bool vintageMode_ = false;

    std::array<float, 128> scopePts_{};
    std::array<float, 96> fltDb_{};
    int cachedFltType_ = -1;
    float cachedCutHz_ = -1.0f;
    float cachedReso_ = -1.0f;
    float cachedDrive_ = -1.0f;

    juce::Rectangle<float> scopeRect_;
    juce::Rectangle<float> filterRect_;
    bool draggingFilter_ = false;
};

// Interactive 16-Step Dual-Row L/R Stereo Audio Trancegate Step Matrix (with Page 1..16 / 17..32 support).
class TrancegateMatrix final : public juce::Component,
                               public juce::TooltipClient
{
public:
    TrancegateMatrix(vanguard_plugin::OpenVanguardProcessor &proc, ControlInteractionHooks hooks)
        : proc_(proc), hooks_(std::move(hooks))
    {
        setWantsKeyboardFocus(false);
        setTitle("16-Step Stereo Trancegate Matrix");
        setDescription("Click or drag across Left and Right step pads to sculpt stereo rhythmic trancegate patterns");
        syncFromProcessor(0, false);
    }

    void setPage(int page01)
    {
        page_ = std::clamp(page01, 0, 1);
        repaint();
    }
    int page() const noexcept { return page_; }

    void syncFromProcessor(int liveStep, bool gateActive)
    {
        const auto p = proc_.snapshotCurrentPatchFromApvts();
        const uint16_t mL = (page_ == 0) ? p.gate.maskL16 : p.gate.extL16;
        const uint16_t mR = (page_ == 0) ? p.gate.maskR16 : p.gate.extR16;
        if (mL != maskL_ || mR != maskR_ || p.gate.stereo != stereo_
            || liveStep != playheadStep_ || gateActive != gateOn_) {
            maskL_ = mL;
            maskR_ = mR;
            stereo_ = p.gate.stereo;
            playheadStep_ = liveStep;
            gateOn_ = gateActive;
            repaint();
        }
    }

    void applyPatternOperation(int op)
    {
        // op: 0=ALL, 1=CLR, 2=INV, 3=ALT (offbeat trance), 4=RND
        uint16_t nextL = maskL_;
        uint16_t nextR = maskR_;
        switch (op) {
            case 0: nextL = 0xFFFFu; nextR = 0xFFFFu; break;
            case 1: nextL = 0x0000u; nextR = 0x0000u; break;
            case 2: nextL = static_cast<uint16_t>(~maskL_); nextR = static_cast<uint16_t>(~maskR_); break;
            case 3: nextL = 0xD755u; nextR = 0x75D7u; break; // Classic stereo ping-pong trance gallop
            case 4: {
                auto &rng = juce::Random::getSystemRandom();
                nextL = static_cast<uint16_t>(rng.nextInt(65536) | 0x0101u);
                nextR = static_cast<uint16_t>(rng.nextInt(65536) | 0x1010u);
                break;
            }
            default: break;
        }
        commitMask(false, nextL);
        commitMask(true, nextR);
        if (hooks_.onUndoPush)
            hooks_.onUndoPush("gate_pat");
    }

    juce::String getTooltip() override
    {
        if (hoverRow_ >= 0 && hoverCol_ >= 0) {
            const int stepNum = page_ * 16 + hoverCol_ + 1;
            const juce::String ch = (hoverRow_ == 0) ? "Left" : "Right";
            return "Trancegate " + ch + " Step " + juce::String(stepNum) + " - Click or drag to toggle gate step";
        }
        return "16-Step Dual-Row L/R Stereo Trancegate Matrix - Click or drag steps to toggle rhythmic gating";
    }

    void paint(juce::Graphics &g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float labelW = 18.0f;
        const float headerH = 11.0f;
        const float rowGap = 4.0f;
        const float gridW = b.getWidth() - labelW;
        const float cellW = gridW / 16.0f;
        const float rowH = (b.getHeight() - headerH - rowGap) * 0.5f;

        // L / R channel badges
        g.setFont(VanguardFonts::make(VanguardFonts::mono(), 9.5f));
        g.setColour(pal::kCyan);
        g.drawText("L", juce::Rectangle<float>(0.0f, headerH, labelW - 3.0f, rowH), juce::Justification::centred, false);
        g.setColour(stereo_ ? pal::kCobaltIce : pal::kInkDim);
        g.drawText("R", juce::Rectangle<float>(0.0f, headerH + rowH + rowGap, labelW - 3.0f, rowH), juce::Justification::centred, false);

        for (int col = 0; col < 16; ++col) {
            const float cx = labelW + static_cast<float>(col) * cellW;
            const int absStep = page_ * 16 + col;
            const bool isPlayhead = gateOn_ && (playheadStep_ == absStep);
            const bool isBeat = (col % 4) == 0;

            // Step number 1..16
            g.setFont(VanguardFonts::make(VanguardFonts::mono(), 7.8f));
            g.setColour(isPlayhead ? pal::kCyanBright : (isBeat ? pal::kInk : pal::kInkDim));
            g.drawText(juce::String(absStep + 1), juce::Rectangle<float>(cx, 0.0f, cellW, headerH),
                       juce::Justification::centred, false);

            for (int row = 0; row < 2; ++row) {
                const float ry = headerH + static_cast<float>(row) * (rowH + rowGap);
                const auto pad = juce::Rectangle<float>(cx + 1.4f, ry + 0.5f, cellW - 2.8f, rowH - 1.0f);
                const uint16_t effMask = (row == 0 || !stereo_) ? maskL_ : maskR_;
                const bool stepOn = ((effMask >> col) & 1u) != 0u;
                const juce::Colour baseCol = (row == 0) ? pal::kCyan : pal::kCobaltIce;
                const float alphaScale = (row == 1 && !stereo_) ? 0.52f : 1.0f;

                if (stepOn) {
                    juce::ColourGradient pg(baseCol.withAlpha(0.82f * alphaScale), pad.getX(), pad.getY(),
                                            baseCol.withMultipliedBrightness(0.50f).withAlpha(0.85f * alphaScale),
                                            pad.getX(), pad.getBottom(), false);
                    g.setGradientFill(pg);
                    g.fillRoundedRectangle(pad, 2.5f);
                    g.setColour(pal::kCyanBright.withAlpha(0.80f * alphaScale));
                    g.drawRoundedRectangle(pad, 2.5f, 1.0f);
                } else {
                    g.setColour(isBeat ? juce::Colour(0xff141c28) : juce::Colour(0xff0c1119));
                    g.fillRoundedRectangle(pad, 2.5f);
                    g.setColour(pal::kCardBorder.withAlpha(0.75f));
                    g.drawRoundedRectangle(pad, 2.5f, 0.9f);
                }

                if (isPlayhead) {
                    g.setColour(juce::Colours::white.withAlpha(0.75f));
                    g.drawRoundedRectangle(pad.expanded(0.6f), 2.8f, 1.4f);
                }
            }
        }
    }

    void mouseMove(const juce::MouseEvent &e) override
    {
        hitStep(e.position, hoverRow_, hoverCol_);
        if (hooks_.onHoverParam && hoverRow_ >= 0) {
            const char *id = (hoverRow_ == 0)
                ? (page_ == 0 ? vanguard_plugin::pid::kGateMaskL : vanguard_plugin::pid::kGateExtL)
                : (page_ == 0 ? vanguard_plugin::pid::kGateMaskR : vanguard_plugin::pid::kGateExtR);
            hooks_.onHoverParam(id, getTooltip());
        }
    }

    void mouseExit(const juce::MouseEvent &) override
    {
        hoverRow_ = -1;
        hoverCol_ = -1;
        if (hooks_.onHoverClear)
            hooks_.onHoverClear();
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        int row = -1, col = -1;
        if (!hitStep(e.position, row, col))
            return;
        if (e.mods.isPopupMenu() || e.mods.isAltDown()) {
            const char *id = (row == 0)
                ? (page_ == 0 ? vanguard_plugin::pid::kGateMaskL : vanguard_plugin::pid::kGateExtL)
                : (page_ == 0 ? vanguard_plugin::pid::kGateMaskR : vanguard_plugin::pid::kGateExtR);
            if (hooks_.onContextMenu)
                hooks_.onContextMenu(id, e.getScreenPosition());
            return;
        }
        if (!e.mods.isLeftButtonDown())
            return;

        // If clicking row 1 while Mono is active, automatically switch to Stereo L/R so R edits are audible!
        if (row == 1 && !stereo_ && !proc_.midiCc().isLocked(vanguard_plugin::pid::kGateStereo)) {
            if (auto *stParam = proc_.apvts().getParameter(vanguard_plugin::pid::kGateStereo)) {
                stParam->beginChangeGesture();
                stParam->setValueNotifyingHost(1.0f);
                stParam->endChangeGesture();
                stereo_ = true;
            }
        }

        paintRow_ = row;
        const uint16_t curMask = (row == 0) ? maskL_ : maskR_;
        const bool curOn = ((curMask >> col) & 1u) != 0u;
        paintVal_ = !curOn;
        painting_ = true;
        paintStepCell(row, col, paintVal_);
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!painting_)
            return;
        int row = -1, col = -1;
        if (hitStep(e.position, row, col))
            paintStepCell(paintRow_, col, paintVal_);
    }

    void mouseUp(const juce::MouseEvent &) override
    {
        if (painting_) {
            painting_ = false;
            if (hooks_.onUndoPush)
                hooks_.onUndoPush("gate_step");
        }
    }

private:
    bool hitStep(juce::Point<float> pt, int &outRow, int &outCol) const noexcept
    {
        const auto b = getLocalBounds().toFloat();
        const float labelW = 18.0f;
        const float headerH = 11.0f;
        if (pt.x < labelW || pt.x >= b.getWidth() || pt.y < headerH || pt.y >= b.getHeight()) {
            outRow = -1;
            outCol = -1;
            return false;
        }
        const float cellW = (b.getWidth() - labelW) / 16.0f;
        const float midY = headerH + (b.getHeight() - headerH) * 0.5f;
        outCol = std::clamp(static_cast<int>((pt.x - labelW) / cellW), 0, 15);
        outRow = (pt.y < midY) ? 0 : 1;
        return true;
    }

    void paintStepCell(int row, int col, bool turnOn)
    {
        uint16_t cur = (row == 0) ? maskL_ : maskR_;
        const uint16_t bit = static_cast<uint16_t>(1u << col);
        const uint16_t next = turnOn ? static_cast<uint16_t>(cur | bit) : static_cast<uint16_t>(cur & ~bit);
        if (next == cur)
            return;
        commitMask(row == 1, next);
    }

    void commitMask(bool rightRow, uint16_t mask)
    {
        const char *id = rightRow
            ? (page_ == 0 ? vanguard_plugin::pid::kGateMaskR : vanguard_plugin::pid::kGateExtR)
            : (page_ == 0 ? vanguard_plugin::pid::kGateMaskL : vanguard_plugin::pid::kGateExtL);
        if (proc_.midiCc().isLocked(id))
            return;
        if (auto *p = proc_.apvts().getParameter(id)) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(mask)));
            p->endChangeGesture();
        }
        if (rightRow)
            maskR_ = mask;
        else
            maskL_ = mask;
        repaint();
    }

    vanguard_plugin::OpenVanguardProcessor &proc_;
    ControlInteractionHooks hooks_;
    uint16_t maskL_ = 0xD755u;
    uint16_t maskR_ = 0x75D7u;
    bool stereo_ = true;
    bool gateOn_ = false;
    int playheadStep_ = 0;
    int page_ = 0;

    int hoverRow_ = -1;
    int hoverCol_ = -1;
    bool painting_ = false;
    int paintRow_ = 0;
    bool paintVal_ = true;
};

// Machined Pitch Bend / Mod Wheel control for the collapsible Performance Deck.
class PerformanceWheel final : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    PerformanceWheel(vanguard_plugin::OpenVanguardProcessor &proc, bool isPitchWheel)
        : proc_(proc), isPitch_(isPitchWheel), norm_(isPitchWheel ? 0.5f : 0.0f)
    {
        setWantsKeyboardFocus(false);
        const juce::String tip = isPitch_
            ? "Pitch Bend Wheel - Drag vertically to bend pitch; springs back to center on release"
            : "Modulation Wheel (CC 1) - Drag vertically to add expressive vibrato and filter brightness";
        setTooltip(tip);
        setTitle(isPitch_ ? "Pitch Wheel" : "Mod Wheel");
        setDescription(tip);
    }

    void syncFromTelemetry(int pitchBend14, int modWheel7)
    {
        if (dragging_)
            return;
        const float target = isPitch_
            ? std::clamp(static_cast<float>(pitchBend14) / 16383.0f, 0.0f, 1.0f)
            : std::clamp(static_cast<float>(modWheel7) / 127.0f, 0.0f, 1.0f);
        if (std::abs(target - norm_) > 0.004f) {
            norm_ = target;
            repaint();
        }
    }

    void releaseInput()
    {
        if (dragging_ && isPitch_) {
            norm_ = 0.5f;
            proc_.sendUiPitchBend(8192);
        }
        dragging_ = false;
        repaint();
    }

    void paint(juce::Graphics &g) override
    {
        const auto b = getLocalBounds().toFloat();
        const float lblH = 13.0f;
        g.setFont(VanguardFonts::make(VanguardFonts::headerCond(), 9.0f, 0.04f));
        g.setColour(pal::kInkMuted);
        g.drawText(isPitch_ ? "PITCH" : "MOD", juce::Rectangle<float>(0.0f, b.getHeight() - lblH, b.getWidth(), lblH),
                   juce::Justification::centred, false);

        const auto well = b.withTrimmedBottom(lblH + 2.0f).reduced(5.0f, 2.0f);
        g.setColour(juce::Colour(0xff080c12));
        g.fillRoundedRectangle(well, 4.0f);
        g.setColour(pal::kCardBorder);
        g.drawRoundedRectangle(well, 4.0f, 1.0f);

        const auto track = well.reduced(3.5f, 4.0f);
        juce::ColourGradient cyl(juce::Colour(0xff141a24), track.getX(), track.getY(),
                                 juce::Colour(0xff2c3648), track.getX(), track.getCentreY(), false);
        g.setGradientFill(cyl);
        g.fillRoundedRectangle(track, 2.5f);

        // Grip ribs
        g.setColour(juce::Colour(0x28ffffff));
        for (float y = track.getY() + 6.0f; y < track.getBottom() - 4.0f; y += 5.5f)
            g.drawHorizontalLine(static_cast<int>(y), track.getX() + 2.0f, track.getRight() - 2.0f);

        // Glowing cyan thumb groove
        const float thumbY = track.getBottom() - 6.0f - norm_ * (track.getHeight() - 12.0f);
        g.setColour(pal::kCyan.withAlpha(0.35f));
        g.fillRoundedRectangle(track.getX() + 1.0f, thumbY - 4.0f, track.getWidth() - 2.0f, 8.0f, 2.0f);
        g.setColour(pal::kCyanBright);
        g.fillRoundedRectangle(track.getX() + 2.0f, thumbY - 1.5f, track.getWidth() - 4.0f, 3.0f, 1.2f);
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown() || !e.mods.isLeftButtonDown())
            return;
        dragging_ = true;
        updateFromY(e.position.y);
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (dragging_ && !(e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()))
            updateFromY(e.position.y);
    }

    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!dragging_ || (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()))
            return;
        releaseInput();
    }

    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown())
            return;
        norm_ = isPitch_ ? 0.5f : 0.0f;
        if (isPitch_)
            proc_.sendUiPitchBend(8192);
        else
            proc_.sendUiModWheel(0);
        repaint();
    }

private:
    void updateFromY(float y)
    {
        const float usableH = std::max(16.0f, static_cast<float>(getHeight()) - 25.0f);
        norm_ = std::clamp(1.0f - (y - 6.0f) / usableH, 0.0f, 1.0f);
        if (isPitch_)
            proc_.sendUiPitchBend(static_cast<int>(std::lround(norm_ * 16383.0f)));
        else
            proc_.sendUiModWheel(static_cast<int>(std::lround(norm_ * 127.0f)));
        repaint();
    }

    vanguard_plugin::OpenVanguardProcessor &proc_;
    bool isPitch_ = true;
    float norm_ = 0.5f;
    bool dragging_ = false;
};

// 61-Key Interactive Velocity-Sensitive MIDI Keyboard (C2..C7, notes 36..96).
class VanguardKeybed final : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    static constexpr int kFirstNote = 36; // C2
    static constexpr int kLastNote  = 96; // C7 (61 keys, 36 white keys)

    explicit VanguardKeybed(vanguard_plugin::OpenVanguardProcessor &proc)
        : proc_(proc)
    {
        setWantsKeyboardFocus(false);
        const juce::String tip =
            "61-Key Interactive MIDI Keyboard (C2-C7) - Click or drag horizontally to audition notes; vertical position sets velocity";
        setTooltip(tip);
        setTitle("61-Key MIDI Keyboard");
        setDescription(tip);
    }

    void syncHeldMask(uint64_t lo, uint64_t hi, int arpNote)
    {
        if (lo != heldLo_ || hi != heldHi_ || arpNote != arpNote_) {
            heldLo_ = lo;
            heldHi_ = hi;
            arpNote_ = arpNote;
            repaint();
        }
    }

    void releaseMouseNote()
    {
        leftDragging_ = false;
        if (mouseNote_ >= 0) {
            proc_.sendUiNoteOff(mouseNote_);
            mouseNote_ = -1;
            repaint();
        }
    }

    void paint(juce::Graphics &g) override
    {
        const auto b = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(juce::Colour(0xff090d14));
        g.fillRoundedRectangle(b, 3.0f);

        const float whiteW = b.getWidth() / 36.0f;
        const float whiteH = b.getHeight() - 3.0f;
        const float blackW = whiteW * 0.62f;
        const float blackH = whiteH * 0.61f;

        // 1. White keys
        int whiteIdx = 0;
        for (int note = kFirstNote; note <= kLastNote; ++note) {
            if (isBlackKey(note))
                continue;
            const float x = b.getX() + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> kr(x + 0.5f, b.getY() + 2.0f, whiteW - 1.0f, whiteH);
            const bool down = isNoteLit(note);

            if (down) {
                juce::ColourGradient kg(pal::kCyanBright, kr.getX(), kr.getY(),
                                        pal::kCyan, kr.getX(), kr.getBottom(), false);
                g.setGradientFill(kg);
            } else {
                juce::ColourGradient kg(juce::Colour(0xffdce4f0), kr.getX(), kr.getY(),
                                        juce::Colour(0xfff4f7fc), kr.getX(), kr.getBottom(), false);
                g.setGradientFill(kg);
            }
            g.fillRoundedRectangle(kr, 2.0f);
            g.setColour(juce::Colour(0xff252e3d));
            g.drawRoundedRectangle(kr, 2.0f, 0.8f);

            if (note % 12 == 0) {
                g.setFont(VanguardFonts::make(VanguardFonts::mono(), 8.0f));
                g.setColour(down ? juce::Colour(0xff09131c) : juce::Colour(0xff526075));
                g.drawText("C" + juce::String(note / 12 - 1),
                           kr.withTop(kr.getBottom() - 13.0f), juce::Justification::centred, false);
            }
            ++whiteIdx;
        }

        // 2. Black keys
        whiteIdx = 0;
        for (int note = kFirstNote; note <= kLastNote; ++note) {
            if (!isBlackKey(note)) {
                ++whiteIdx;
                continue;
            }
            const float x = b.getX() + static_cast<float>(whiteIdx) * whiteW - blackW * 0.5f;
            const juce::Rectangle<float> kr(x, b.getY() + 2.0f, blackW, blackH);
            const bool down = isNoteLit(note);

            juce::ColourGradient kg(down ? pal::kCyan : juce::Colour(0xff2b3444), kr.getX(), kr.getY(),
                                    down ? pal::kCobaltIce : juce::Colour(0xff10151e), kr.getX(), kr.getBottom(), false);
            g.setGradientFill(kg);
            g.fillRoundedRectangle(kr, 1.8f);
            g.setColour(down ? pal::kCyanBright : juce::Colour(0xff06080d));
            g.drawRoundedRectangle(kr, 1.8f, 0.9f);
        }

        // Top red/cyan felt shadow strip
        g.setColour(pal::kCyan.withAlpha(0.55f));
        g.fillRect(b.getX() + 1.0f, b.getY() + 0.5f, b.getWidth() - 2.0f, 2.0f);
    }

    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || e.mods.isAltDown() || !e.mods.isLeftButtonDown())
            return;
        leftDragging_ = true;
        int vel = 100;
        const int note = hitNote(e.position, vel);
        if (note >= 0) {
            mouseNote_ = note;
            proc_.sendUiNoteOn(mouseNote_, vel);
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!leftDragging_ || (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()))
            return;
        int vel = 100;
        const int next = hitNote(e.position, vel);
        if (next != mouseNote_) {
            if (mouseNote_ >= 0)
                proc_.sendUiNoteOff(mouseNote_);
            mouseNote_ = next;
            if (mouseNote_ >= 0)
                proc_.sendUiNoteOn(mouseNote_, vel);
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!leftDragging_ || (e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown()))
            return;
        releaseMouseNote();
    }

private:
    static bool isBlackKey(int note) noexcept
    {
        const int pc = note % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }

    bool isNoteLit(int note) const noexcept
    {
        if (note == mouseNote_ || note == arpNote_)
            return true;
        if (note < 64)
            return ((heldLo_ >> note) & 1ULL) != 0ULL;
        return ((heldHi_ >> (note - 64)) & 1ULL) != 0ULL;
    }

    int hitNote(juce::Point<float> pt, int &outVel) const noexcept
    {
        const auto b = getLocalBounds().toFloat().reduced(1.0f);
        if (!b.contains(pt))
            return -1;
        const float whiteW = b.getWidth() / 36.0f;
        const float whiteH = b.getHeight() - 3.0f;
        const float blackW = whiteW * 0.62f;
        const float blackH = whiteH * 0.61f;

        // Check black keys first
        int whiteIdx = 0;
        for (int note = kFirstNote; note <= kLastNote; ++note) {
            if (!isBlackKey(note)) {
                ++whiteIdx;
                continue;
            }
            const float x = b.getX() + static_cast<float>(whiteIdx) * whiteW - blackW * 0.5f;
            const juce::Rectangle<float> kr(x, b.getY() + 2.0f, blackW, blackH);
            if (kr.contains(pt)) {
                const float vNorm = std::clamp((pt.y - kr.getY()) / std::max(1.0f, kr.getHeight()), 0.15f, 1.0f);
                outVel = std::clamp(static_cast<int>(std::lround(32.0f + 95.0f * vNorm)), 20, 127);
                return note;
            }
        }

        // White key
        const int targetWhite = std::clamp(static_cast<int>((pt.x - b.getX()) / whiteW), 0, 35);
        whiteIdx = 0;
        for (int note = kFirstNote; note <= kLastNote; ++note) {
            if (isBlackKey(note))
                continue;
            if (whiteIdx == targetWhite) {
                const float vNorm = std::clamp((pt.y - b.getY()) / std::max(1.0f, whiteH), 0.15f, 1.0f);
                outVel = std::clamp(static_cast<int>(std::lround(32.0f + 95.0f * vNorm)), 20, 127);
                return note;
            }
            ++whiteIdx;
        }
        return -1;
    }

    vanguard_plugin::OpenVanguardProcessor &proc_;
    uint64_t heldLo_ = 0ULL;
    uint64_t heldHi_ = 0ULL;
    int arpNote_ = -1;
    int mouseNote_ = -1;
    bool leftDragging_ = false;
};

} // namespace vanguard_ui
