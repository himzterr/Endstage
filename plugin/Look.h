#pragma once

#include <BinaryData.h>
#include <juce_gui_basics/juce_gui_basics.h>

/** Endstage's colours, type and control drawing: a landscape at dusk. */
class Look final : public juce::LookAndFeel_V4
{
public:
    static inline const juce::Colour ground { 0xff0b2631 }, raised { 0xff1b3d49 }, track { 0xff40616c }, accent { 0xffffcf8f }, sun { 0xffffe2b0 },
                                     text { 0xfff4efe6 }, quietText { 0xffb9c8c8 }, skyTop { 0xff0f3a4b }, skyMiddle { 0xff3f7780 }, skyLow { 0xfff3b98b };

    /** The far ridges, furthest first. */
    static inline const std::array<juce::Colour, 4> haze { juce::Colour { 0xffd79f86 }, juce::Colour { 0xffa88482 }, juce::Colour { 0xff73707a }, juce::Colour { 0xff3f5666 } };

    /** Where a knob's coloured arc starts, from 0 to 1; stored on the slider. */
    static inline const juce::Identifier origin { "origin" };

    /** Set on a bar slider that sits on the sky and needs its own background. */
    static inline const juce::Identifier pill { "pill" };

    enum class Weight { regular, medium, semibold };

    /** Instrument Sans, with digits of equal width so that readings do not jitter. */
    static juce::FontOptions font (float size, Weight weight = Weight::regular)
    {
        const juce::SharedResourcePointer<Faces> faces;
        return juce::FontOptions { faces->all[static_cast<size_t> (weight)] }.withPointHeight (size).withFeatureEnabled (juce::FontFeatureTag { "tnum" });
    }

    Look()
    {
        using namespace juce;
        const auto clear = Colours::transparentBlack;
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, Colour>> {
                 { ComboBox::backgroundColourId, ground }, { ComboBox::textColourId, text }, { ComboBox::arrowColourId, text },
                 { ComboBox::outlineColourId, clear }, { ComboBox::focusedOutlineColourId, accent },
                 { PopupMenu::backgroundColourId, ground }, { PopupMenu::textColourId, text },
                 { PopupMenu::highlightedBackgroundColourId, raised }, { PopupMenu::highlightedTextColourId, text },
                 { TextButton::buttonColourId, ground }, { TextButton::textColourOffId, text }, { TextButton::textColourOnId, text },
                 { ToggleButton::textColourId, text }, { Label::textColourId, text },
                 { Slider::textBoxTextColourId, text }, { Slider::textBoxOutlineColourId, clear }, { Slider::textBoxBackgroundColourId, clear },
                 { Slider::textBoxHighlightColourId, accent.withAlpha (0.4f) },
                 { TextEditor::focusedOutlineColourId, accent }, { CaretComponent::caretColourId, accent } })
            setColour (id, colour);
    }

    juce::Font getTextButtonFont (juce::TextButton& b, int) override { return font (b.getHeight() < 30 ? 13.0f : 15.0f, Weight::semibold); }
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return font (b.getHeight() < 34 ? 14.0f : 15.0f, Weight::medium); }
    juce::Font getPopupMenuFont() override { return font (15.0f); }

    juce::Label* createSliderTextBox (juce::Slider& slider) override
    {
        auto* label = LookAndFeel_V4::createSliderTextBox (slider);
        label->setFont (font (slider.isBar() ? 14.0f : 15.0f, slider.isBar() ? Weight::medium : Weight::semibold));
        label->setBorderSize ({});
        return label;
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour, bool over, bool down) override
    {
        drawPill (g, button.getLocalBounds().toFloat(), colour.withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f).brighter (down ? 0.25f : over ? 0.12f : 0.0f),
                  button.hasKeyboardFocus (false));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool over, bool) override
    {
        const auto on = button.getToggleState();
        auto area = button.getLocalBounds().toFloat();
        const auto body = area.removeFromLeft (28.0f).withSizeKeepingCentre (26.0f, 14.0f);

        g.setColour (on ? accent : ground);
        g.fillRoundedRectangle (body, 7.0f);
        g.setColour (over || button.hasKeyboardFocus (false) ? juce::Colours::white : on ? accent : text);
        g.drawRoundedRectangle (body, 7.0f, 1.4f);
        g.setColour (on ? ground : text);
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ on ? body.getRight() - 7.0f : body.getX() + 7.0f, body.getCentreY() }));

        g.setColour (text);
        g.setFont (font (15.0f));
        g.drawText (button.getButtonText(), area.withTrimmedLeft (8.0f), juce::Justification::centredLeft, false);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        drawPill (g, box.getLocalBounds().toFloat(), box.findColour (juce::ComboBox::backgroundColourId).brighter (box.isMouseOver (true) ? 0.12f : 0.0f),
                  box.hasKeyboardFocus (true));

        const auto x = static_cast<float> (width) - 0.62f * static_cast<float> (height), y = 0.5f * static_cast<float> (height);
        juce::Path chevron;
        chevron.startNewSubPath (x - 5.0f, y - 2.5f);
        chevron.lineTo (x, y + 2.5f);
        chevron.lineTo (x + 5.0f, y - 2.5f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId));
        g.strokePath (chevron, juce::PathStrokeType (1.8f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        const auto height = box.getHeight();
        label.setBounds (box.getLocalBounds().withTrimmedLeft (height * 2 / 5).withTrimmedRight (height * 9 / 10));
        label.setBorderSize ({});
        label.setFont (getComboBoxFont (box));
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
        const auto radius = 0.5f * std::min (area.getWidth(), area.getHeight());
        const auto centre = area.getCentre();
        const auto angleAt = [&] (float p) { return startAngle + p * (endAngle - startAngle); };

        const auto arc = [&] (float from, float to, juce::Colour colour, float thickness)
        {
            juce::Path path;
            path.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, angleAt (from), angleAt (to), true);
            g.setColour (colour);
            g.strokePath (path, { thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        };

        const auto active = slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (true);
        arc (0.0f, 1.0f, active ? track.brighter (0.4f) : track, 2.0f);
        const auto from = static_cast<float> (slider.getProperties().getWithDefault (origin, 0.0));
        if (std::abs (position - from) > 0.002f)
            arc (std::min (from, position), std::max (from, position), accent, 3.5f);

        juce::Path pointer;
        pointer.startNewSubPath (centre.getPointOnCircumference (radius - 14.0f, angleAt (position)));
        pointer.lineTo (centre.getPointOnCircumference (radius - 6.0f, angleAt (position)));
        g.setColour (text);
        g.strokePath (pointer, { 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float lowest, float highest,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (! slider.isBar())
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, lowest, highest, style, slider);
            return;
        }

        auto line = slider.getLocalBounds().toFloat();
        const auto active = slider.isMouseOverOrDragging (true) || slider.hasKeyboardFocus (true);

        if (slider.getProperties().contains (pill))
        {
            drawPill (g, line, ground.brighter (active ? 0.12f : 0.0f), slider.hasKeyboardFocus (true));
            line = line.reduced (18.0f, 5.0f);
        }

        line = line.removeFromBottom (3.0f);
        const auto part = (position - static_cast<float> (x)) / static_cast<float> (std::max (1, width));
        g.setColour (active ? track.brighter (0.4f) : track);
        g.fillRoundedRectangle (line, 1.5f);
        g.setColour (accent);
        g.fillRoundedRectangle (line.withWidth (juce::jlimit (0.0f, 1.0f, part) * line.getWidth()), 1.5f);
    }

    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> pointer, juce::Rectangle<int> parent) override
    {
        const auto layout = layOutTip (tip);
        const auto w = static_cast<int> (std::ceil (layout.getWidth())) + 24, h = static_cast<int> (std::ceil (layout.getHeight())) + 14;
        return juce::Rectangle<int> (pointer.x > parent.getCentreX() ? pointer.x - w - 12 : pointer.x + 20,
                                     pointer.y > parent.getCentreY() ? pointer.y - h - 6 : pointer.y + 14, w, h).constrainedWithin (parent);
    }

    void drawTooltip (juce::Graphics& g, const juce::String& tip, int width, int height) override
    {
        const juce::Rectangle<int> area (width, height);
        g.fillAll (raised);
        g.setColour (track);
        g.drawRect (area);
        layOutTip (tip).draw (g, area.toFloat().reduced (12.0f, 7.0f));
    }

private:
    struct Faces
    {
        std::array<juce::Typeface::Ptr, 3> all {
            juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansRegular_ttf, BinaryData::InstrumentSansRegular_ttfSize),
            juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansMedium_ttf, BinaryData::InstrumentSansMedium_ttfSize),
            juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansSemiBold_ttf, BinaryData::InstrumentSansSemiBold_ttfSize)
        };
    };

    static void drawPill (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, bool focused)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (area, 0.5f * area.getHeight());
        if (focused)
        {
            g.setColour (text);
            g.drawRoundedRectangle (area.reduced (1.0f), 0.5f * area.getHeight() - 1.0f, 1.5f);
        }
    }

    static juce::TextLayout layOutTip (const juce::String& tip)
    {
        juce::AttributedString s;
        s.append (tip, font (13.0f), text);
        juce::TextLayout layout;
        layout.createLayout (s, 340.0f);
        return layout;
    }

    juce::SharedResourcePointer<Faces> loadedFaces; // keeps them loaded while a window is open
};
