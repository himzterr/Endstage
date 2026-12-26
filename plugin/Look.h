#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Endstage's colours and control drawing. */
class Look final : public juce::LookAndFeel_V4
{
public:
    static inline const juce::Colour background { 0xff141517 }, panel { 0xff1d1e21 }, track { 0xff35373c }, accent { 0xffe0a458 },
                                     text { 0xffeceae5 }, quietText { 0xffaaa8a3 };

    /** Where a knob's coloured arc starts, from 0 to 1; stored on the slider. */
    static inline const juce::Identifier origin { "origin" };

    Look()
    {
        setColour (juce::ComboBox::backgroundColourId, track);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, quietText);
        setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::ComboBox::focusedOutlineColourId, accent);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, track);
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::TextButton::buttonColourId, track);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, background);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::ToggleButton::tickDisabledColourId, quietText);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
        setColour (juce::Slider::trackColourId, accent.withAlpha (0.45f));
        setColour (juce::Slider::backgroundColourId, track);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TooltipWindow::backgroundColourId, track);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, juce::Colours::transparentBlack);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (5.0f);
        const auto radius = 0.5f * std::min (area.getWidth(), area.getHeight());
        const auto centre = area.getCentre();
        const auto angleAt = [&] (float p) { return startAngle + p * (endAngle - startAngle); };
        const juce::PathStrokeType stroke (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        const auto arc = [&] (float from, float to, juce::Colour colour)
        {
            juce::Path path;
            path.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, angleAt (from), angleAt (to), true);
            g.setColour (colour);
            g.strokePath (path, stroke);
        };

        arc (0.0f, 1.0f, track);
        const auto from = static_cast<float> (slider.getProperties().getWithDefault (origin, 0.0));
        if (std::abs (position - from) > 0.002f)
            arc (std::min (from, position), std::max (from, position), accent);

        const auto body = juce::Rectangle<float> (2.0f * radius - 16.0f, 2.0f * radius - 16.0f).withCentre (centre);
        g.setColour (slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (true) ? track.brighter (0.15f) : track);
        g.fillEllipse (body);

        const auto tip = centre.getPointOnCircumference (0.5f * body.getWidth() - 5.0f, angleAt (position));
        const auto base = centre.getPointOnCircumference (0.5f * body.getWidth() - 14.0f, angleAt (position));
        g.setColour (text);
        g.drawLine ({ base, tip }, 2.5f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float lowest, float highest,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (! slider.isBar())
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, lowest, highest, style, slider);
            return;
        }

        const auto area = slider.getLocalBounds().toFloat();
        const juce::Graphics::ScopedSaveState saved (g);
        juce::Path shape;
        shape.addRoundedRectangle (area, 4.0f);
        g.reduceClipRegion (shape);
        g.fillAll (track);
        g.setColour (accent.withAlpha (0.4f));
        g.fillRect (area.withRight (position));
    }
};
