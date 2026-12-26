#include "PluginEditor.h"

namespace
{
constexpr float reductionRange = 12.0f; // dB shown by the reduction bars
constexpr double lowestHz = 30.0, highestHz = 18000.0;
constexpr double spectrumTop = 14.0, spectrumRange = 42.0; // dB
constexpr auto presetExtension = ".endstage";

double pointFrequency (size_t i, size_t count)
{
    return lowestHz * std::pow (highestHz / lowestHz, static_cast<double> (i) / static_cast<double> (count - 1));
}
} // namespace

EndstageEditor::Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterID, const char* name,
                            const char* tip, Size size, bool fromMiddle)
    : label ({}, name),
      slider (size == Size::big ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearBar,
              size == Size::big ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxLeft),
      attachment (state, parameterID, slider)
{
    const auto* parameter = state.getParameter (parameterID);

    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions { size == Size::big ? 15.0f : 13.0f });
    label.setColour (juce::Label::textColourId, size == Size::big ? Look::text : Look::quietText);
    label.setInterceptsMouseClicks (false, false);

    slider.setTitle (name);
    slider.setTooltip (tip);
    slider.setTextBoxStyle (slider.getTextBoxPosition(), false, 76, 20);
    if (parameter->getLabel().isNotEmpty())
        slider.setTextValueSuffix (" " + parameter->getLabel());
    slider.setDoubleClickReturnValue (true, state.getParameterRange (parameterID).convertFrom0to1 (parameter->getDefaultValue()));

    if (fromMiddle)
        slider.getProperties().set (Look::origin, 0.5);
}

EndstageEditor::EndstageEditor (EndstageProcessor& p)
    : AudioProcessorEditor (p),
      endstageProcessor (p),
      assistant (p.assistant),
      bypassAttachment (p.state, ParamID::bypass, bypass),
      input (p.state, ParamID::input, "Input", "Level going in. Analyse sets this so Glue and Warmth work as intended.", Size::big, true),
      tone (p.state, ParamID::tone, "Tone", "Left is darker and fuller, right is brighter and thinner.", Size::big, true),
      low (p.state, ParamID::low, "Low", "Bass and kick, below about 100 Hz.", Size::big, true),
      mid (p.state, ParamID::mid, "Mid", "The body of the mix, around the frequency set below.", Size::big, true),
      high (p.state, ParamID::high, "High", "Air and sparkle, above about 8 kHz.", Size::big, true),
      glue (p.state, ParamID::glue, "Glue", "Gentle compression that holds the mix together.", Size::big, false),
      warmth (p.state, ParamID::warmth, "Warmth", "Analogue-style colour. Pick Tape or Tube below.", Size::big, false),
      width (p.state, ParamID::width, "Width", "100% leaves the stereo image as it is.", Size::big, true),
      loudness (p.state, ParamID::loudness, "Loudness", "Pushes the track into the limiter to make it louder.", Size::big, false),
      lowCut (p.state, ParamID::lowCut, "Low Cut", "Removes rumble below this frequency.", Size::small, false),
      midFreq (p.state, ParamID::midFreq, "Mid Freq", "Where the Mid knob works. 300 Hz is mud, 3 kHz is presence.", Size::small, false),
      glueMix (p.state, ParamID::glueMix, "Mix", "Lower values blend the uncompressed sound back in.", Size::small, false),
      monoBass (p.state, ParamID::monoBass, "Mono Bass", "Keeps everything below this frequency in the centre.", Size::small, false),
      softClip (p.state, ParamID::softClip, "Soft Clip", "Rounds off short peaks so the limiter works less.", Size::small, false),
      ceiling (p.state, ParamID::ceiling, "Ceiling", "The highest peak allowed out.", Size::small, false),
      readings { { { "Integrated", p.getMeters().integrated },
                   { "Short-term", p.getMeters().shortTerm },
                   { "Momentary", p.getMeters().momentary },
                   { "True peak", p.getMeters().truePeak } } }
{
    for (size_t i = 0; i < endstage::templates.size(); ++i)
        genre.addItem (endstage::templates[i].name, static_cast<int> (i) + 1);
    for (size_t i = 0; i < endstage::targets.size(); ++i)
    {
        const auto& t = endstage::targets[i];
        target.addItem (i == endstage::customTarget ? juce::String (t.name) : juce::String (t.name) + "  " + juce::String (juce::roundToInt (t.lufs)) + " LUFS",
                        static_cast<int> (i) + 1);
    }

    genre.setTitle ("Genre");
    genre.setTooltip ("Sets a starting point, and the tone Analyse aims for.");
    genre.onChange = [this] { assistant.chooseTemplate (static_cast<size_t> (genre.getSelectedItemIndex())); };
    target.setTitle ("Target");
    target.setTooltip ("Where the master is going: its loudness and highest peak.");
    target.onChange = [this] { assistant.chooseTarget (static_cast<size_t> (target.getSelectedItemIndex())); };

    customLufs.setSliderStyle (juce::Slider::LinearBar);
    customLufs.setRange (-24.0, -6.0, 0.5);
    customLufs.setTextValueSuffix (" LUFS");
    customLufs.setTitle ("Custom loudness");
    customLufs.setChangeNotificationOnlyOnRelease (true);
    customLufs.onValueChange = [this] { assistant.setCustomLufs (static_cast<float> (customLufs.getValue())); };

    analyse.setTooltip ("Listens to 10 seconds, then suggests EQ and loudness. You can change or undo everything it does.");
    analyse.onClick = [this] { assistant.toggleListening(); };
    analyse.setColour (juce::TextButton::buttonColourId, Look::accent);
    analyse.setColour (juce::TextButton::textColourOffId, Look::background);
    presets.onClick = [this] { showPresets(); };
    undo.setTooltip ("Goes back to the settings before the last genre, target, preset or Analyse. Press again to redo.");
    undo.onClick = [this] { assistant.undo(); };
    resetMeters.setTooltip ("Starts the loudness reading again.");
    resetMeters.onClick = [this] { endstageProcessor.requestMeterReset(); };

    match.setTooltip ("Plays the original and the master equally loud, so Bypass compares quality. Exports ignore this.");
    match.setToggleState (p.matchVolume, juce::dontSendNotification);
    match.onClick = [this] { endstageProcessor.matchVolume = match.getToggleState(); };
    bypass.setTooltip ("Hear the original.");

    warmthType.addItemList ({ "Tape", "Tube" }, 1); // must be filled before it is attached
    warmthTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.state, ParamID::warmthType, warmthType);
    warmthType.setTitle ("Warmth type");
    warmthType.setTooltip ("Tape: fuller lows, softer highs. Tube: richer and a little brighter.");

    for (auto* c : std::initializer_list<juce::Component*> { &genre, &target, &customLufs, &analyse, &presets, &undo, &match, &bypass, &resetMeters })
        addAndMakeVisible (c);

    setUpSection (inputSection, "Input", nullptr, { &input.slider });
    setUpSection (eqSection, "EQ", ParamID::eqOn, { &tone.label, &tone.slider, &low.label, &low.slider, &mid.label, &mid.slider, &high.label,
                                                    &high.slider, &lowCut.label, &lowCut.slider, &midFreq.label, &midFreq.slider });
    setUpSection (glueSection, "Glue", ParamID::glueOn, { &glue.slider, &glueMix.label, &glueMix.slider });
    setUpSection (warmthSection, "Warmth", ParamID::warmthOn, { &warmth.slider, &warmthType });
    setUpSection (widthSection, "Width", ParamID::widthOn, { &width.slider, &monoBass.label, &monoBass.slider });
    setUpSection (loudnessSection, "Loudness", nullptr, { &loudness.slider, &softClip.label, &softClip.slider, &ceiling.label, &ceiling.slider });

    setLookAndFeel (&look); // after adding everything, so that every control picks it up
    setOpaque (true);
    setSize (960, 600);
    showChoices();
    timerCallback();
    p.output.wanted = true;
    startTimerHz (30); // stops with the editor, so a closed window costs nothing
}

EndstageEditor::~EndstageEditor()
{
    endstageProcessor.output.wanted = false;
    setLookAndFeel (nullptr);
}

void EndstageEditor::setUpSection (Section& s, const char* title, const char* powerID, std::initializer_list<juce::Component*> contents)
{
    s.title = title;
    s.contents = contents;
    for (auto* c : contents)
        addAndMakeVisible (c);

    if (powerID == nullptr)
        return;

    s.power.setTitle (s.title + " on");
    s.power.setTooltip ("Turns " + s.title + " on or off.");
    addAndMakeVisible (s.power);
    s.power.onStateChange = [&s]
    {
        for (auto* c : s.contents)
            c->setAlpha (s.power.getToggleState() ? 1.0f : 0.4f);
    };
    s.powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (endstageProcessor.state, powerID, s.power);
}

void EndstageEditor::showPresets()
{
    auto files = Assistant::presetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + presetExtension);
    files.sort();

    juce::PopupMenu menu;
    menu.addItem ("Save preset...", [this]
    {
        Assistant::presetFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save preset", Assistant::presetFolder().getChildFile ("My master"), juce::String ("*") + presetExtension);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& c)
                              {
                                  if (const auto file = c.getResult(); file != juce::File())
                                      if (! assistant.savePreset (file.withFileExtension (presetExtension)))
                                          juce::NativeMessageBox::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset not saved",
                                                                                       "Endstage could not write to that folder. Choose another one.");
                              });
    });
    menu.addItem ("Show presets folder", []
    {
        Assistant::presetFolder().createDirectory();
        Assistant::presetFolder().revealToUser();
    });
    menu.addSeparator();
    for (const auto& file : files)
        menu.addItem (file.getFileNameWithoutExtension(), ! assistant.isBusy(), false, [this, file] { assistant.loadPreset (file); });
    if (files.isEmpty())
        menu.addItem ("No saved presets yet", false, false, nullptr);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presets));
}

/** Keeps the header in step with the assistant, which can also change on undo, preset or project load. */
void EndstageEditor::showChoices()
{
    genre.setSelectedItemIndex (static_cast<int> (assistant.currentTemplate()), juce::dontSendNotification);
    target.setSelectedItemIndex (static_cast<int> (assistant.currentTarget()), juce::dontSendNotification);

    const auto custom = assistant.currentTarget() == endstage::customTarget;
    if (custom && ! customLufs.isMouseButtonDown())
        customLufs.setValue (assistant.targetLufs(), juce::dontSendNotification);
    if (custom != customLufs.isVisible())
    {
        customLufs.setVisible (custom);
        resized();
    }

    analyse.setButtonText (assistant.isListening() ? "Stop" : "Analyse");
    analyse.setEnabled (assistant.isListening() || ! assistant.isBusy());
    undo.setEnabled (assistant.canUndo() && ! assistant.isBusy());

    // The target line and the target number are drawn, not controls, so they need a nudge.
    if (const auto now = juce::String (assistant.currentTemplate()) + "/" + juce::String (assistant.targetLufs()); now != shownChoice)
    {
        shownChoice = now;
        repaint();
    }

    if (const auto now = assistant.message(); now != message)
    {
        message = now;
        repaint (messageBounds);
    }
}

void EndstageEditor::show (Reduction& r, float now)
{
    const auto next = std::max ({ 0.0f, now, r.decibels - 0.5f });

    if (std::abs (next - r.decibels) > 0.01f)
    {
        r.decibels = next;
        repaint (r.bounds);
    }
}

void EndstageEditor::timerCallback()
{
    // Repaint only what changed.
    for (auto& r : readings)
    {
        const auto value = r.source.load (std::memory_order_relaxed);
        const auto shown = value <= endstage::LoudnessMeter::silence ? juce::String ("--") : juce::String (value, 1);

        if (shown != r.text)
        {
            r.text = shown;
            repaint (r.bounds);
        }
    }

    show (glueReduction, endstageProcessor.takeGlueReductionDb());
    show (limiting, -endstage::gainToDecibels (endstageProcessor.takeLimiterGain()));
    showChoices();

    if (++frame % 2 == 0) // 15 frames a second is smooth enough for the spectrum, at half the work
        updateSpectrum();
}

void EndstageEditor::updateSpectrum()
{
    const auto rate = endstageProcessor.getSampleRate();
    if (rate <= 0.0)
        return;

    if (spectrum == nullptr || ! juce::exactlyEqual (rate, spectrumRate))
    {
        spectrumRate = rate;
        spectrum = std::make_unique<endstage::Spectrum> (rate);
    }

    if (! endstageProcessor.output.read (latestLeft, latestRight, spectrum->length(), lastSeen))
        return;

    power.assign (spectrum->numBins(), 0.0);
    spectrum->addTo (power, latestLeft.data(), latestRight.data());

    runningTotal.resize (power.size() + 1);
    for (size_t k = 0; k < power.size(); ++k)
        runningTotal[k + 1] = runningTotal[k] + power[k];

    // Each point covers a third of an octave, like the genre targets, so the two can be compared.
    const auto edge = std::pow (2.0, 1.0 / 6.0), bin = spectrum->frequencyOf (1);
    const auto totalBelow = [&] (double f)
    {
        const auto position = std::min (f / bin + 0.5, static_cast<double> (power.size()) - 0.001);
        const auto k = static_cast<size_t> (position);
        return runningTotal[k] + (position - static_cast<double> (k)) * power[k];
    };

    for (size_t i = 0; i < numPoints; ++i)
    {
        const auto f = pointFrequency (i, numPoints);
        pointPower[i] += 0.2 * (totalBelow (f * edge) - totalBelow (f / edge) - pointPower[i]);
    }

    repaint (spectrumBounds);
}

float EndstageEditor::spectrumX (double frequency) const
{
    const auto part = std::log (frequency / lowestHz) / std::log (highestHz / lowestHz);
    return static_cast<float> (spectrumBounds.getX() + part * spectrumBounds.getWidth());
}

/** A curve through levels given in dB around their own average. */
juce::Path EndstageEditor::spectrumPath (const std::array<double, numPoints>& levels) const
{
    juce::Path path;
    for (size_t i = 0; i < numPoints; ++i)
    {
        const auto part = juce::jlimit (0.0, 1.05, (spectrumTop - levels[i]) / spectrumRange);
        const juce::Point point (spectrumX (pointFrequency (i, numPoints)), static_cast<float> (spectrumBounds.getY() + part * spectrumBounds.getHeight()));
        i == 0 ? path.startNewSubPath (point) : path.lineTo (point);
    }
    return path;
}

/** Draws the parts of the spectrum display that never move, once. */
void EndstageEditor::renderBackdrop (float scale)
{
    backdropScale = scale;
    backdropTemplate = assistant.currentTemplate();
    backdrop = juce::Image (juce::Image::RGB, juce::roundToInt (scale * static_cast<float> (spectrumBounds.getWidth())),
                            juce::roundToInt (scale * static_cast<float> (spectrumBounds.getHeight())), false);
    juce::Graphics g (backdrop);
    g.addTransform (juce::AffineTransform::translation (-spectrumBounds.getPosition().toFloat()).scaled (scale));

    g.fillAll (Look::background);
    g.setColour (Look::panel);
    g.fillRoundedRectangle (spectrumBounds.toFloat(), 6.0f);

    g.setFont (juce::FontOptions { 12.0f });
    for (const auto& [frequency, name] : { std::pair { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        const auto x = spectrumX (frequency);
        g.setColour (Look::track.withAlpha (0.6f));
        g.drawVerticalLine (juce::roundToInt (x), static_cast<float> (spectrumBounds.getY()), static_cast<float> (spectrumBounds.getBottom()));
        g.setColour (Look::quietText);
        g.drawText (name, juce::Rectangle<float> (x + 5.0f, static_cast<float> (spectrumBounds.getBottom()) - 20.0f, 40.0f, 16.0f), juce::Justification::centredLeft);
    }

    std::array<double, numPoints> aim {};
    double average = 0.0;
    for (size_t i = 0; i < numPoints; ++i)
        average += (aim[i] = endstage::toneTarget (endstage::templates[backdropTemplate], pointFrequency (i, numPoints))) / numPoints;
    for (auto& level : aim)
        level -= average;

    juce::Path dashes;
    const float pattern[] { 5.0f, 5.0f };
    juce::PathStrokeType (1.4f).createDashedStroke (dashes, spectrumPath (aim), pattern, 2);
    g.setColour (Look::text.withAlpha (0.65f));
    g.fillPath (dashes);

    auto key = spectrumBounds.reduced (12, 10).removeFromTop (16);
    g.setFont (juce::FontOptions { 13.0f });
    g.setColour (Look::quietText);
    g.drawText (juce::String ("Solid: your master.  Dashed: typical ") + (backdropTemplate == 0 ? "record" : endstage::templates[backdropTemplate].name) + " tone.",
                key, juce::Justification::centredRight);
}

void EndstageEditor::paintSpectrum (juce::Graphics& g)
{
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (backdrop.isNull() || ! juce::approximatelyEqual (scale, backdropScale) || backdropTemplate != assistant.currentTemplate())
        renderBackdrop (scale);

    g.drawImage (backdrop, spectrumBounds.toFloat());

    double music = 0.0, highest = -200.0;
    std::array<double, numPoints> levels {};
    for (size_t i = 0; i < numPoints; ++i)
    {
        levels[i] = 10.0 * std::log10 (pointPower[i] + 1.0e-20);
        music += levels[i] / numPoints;
        highest = std::max (highest, levels[i]);
    }

    if (highest < -70.0)
        return;

    // Lift or lower the music to the same average as the target: only the shape matters.
    for (auto& level : levels)
        level -= music;

    const auto line = spectrumPath (levels);
    auto fill = line;
    fill.lineTo (spectrumBounds.getBottomRight().toFloat());
    fill.lineTo (spectrumBounds.getBottomLeft().toFloat());
    fill.closeSubPath();
    g.setColour (Look::accent.withAlpha (0.16f));
    g.fillPath (fill);
    g.setColour (Look::accent);
    g.strokePath (line, juce::PathStrokeType (1.8f));
}

void EndstageEditor::paint (juce::Graphics& g)
{
    // Most redraws are of one small area, so skip everything outside it.
    const auto clip = g.getClipBounds();

    if (spectrumBounds.contains (clip))
    {
        paintSpectrum (g);
        return;
    }

    g.fillAll (Look::background);
    g.setColour (Look::text);
    g.setFont (juce::FontOptions { 24.0f });
    g.drawText ("Endstage", 20, 16, 120, 34, juce::Justification::centredLeft);

    g.setColour (Look::quietText);
    g.setFont (juce::FontOptions { 15.0f });
    g.drawFittedText (message, messageBounds, juce::Justification::centredLeft, 1);

    for (const auto* s : { &inputSection, &eqSection, &glueSection, &warmthSection, &widthSection, &loudnessSection })
    {
        if (! clip.intersects (s->bounds))
            continue;

        g.setColour (Look::panel);
        g.fillRoundedRectangle (s->bounds.toFloat(), 6.0f);
        g.setColour (Look::text);
        g.setFont (juce::FontOptions { 15.0f });
        g.drawText (s->title, s->bounds.reduced (10, 10).removeFromTop (22), juce::Justification::centredLeft);
    }

    if (clip.intersects (spectrumBounds))
        paintSpectrum (g);

    g.setColour (Look::panel);
    g.fillRoundedRectangle (meterBounds.toFloat(), 6.0f);

    for (size_t i = 0; i < readings.size(); ++i)
    {
        const auto& r = readings[i];
        if (! clip.intersects (r.bounds))
            continue;

        auto area = r.bounds;
        g.setColour (Look::quietText);
        g.setFont (juce::FontOptions { 14.0f });

        if (i == 0) // the number that streaming services use
        {
            g.drawText (juce::String (r.name) + ", target " + juce::String (assistant.targetLufs(), 1), area.removeFromTop (18), juce::Justification::centredLeft);
            g.setColour (Look::text);
            g.setFont (juce::FontOptions { 46.0f });
            g.drawText (r.text, area.removeFromLeft (120), juce::Justification::centredLeft);
            g.setColour (Look::quietText);
            g.setFont (juce::FontOptions { 14.0f });
            g.drawText ("LUFS", area.removeFromBottom (24), juce::Justification::topLeft);
        }
        else
        {
            g.drawText (r.name, area.removeFromLeft (76), juce::Justification::centredLeft);
            g.setColour (Look::text);
            g.setFont (juce::FontOptions { 16.0f });
            g.drawText (r.text + (i == 3 ? " dB" : ""), area, juce::Justification::centredRight);
        }
    }

    for (const auto* r : { &glueReduction, &limiting })
    {
        if (! clip.intersects (r->bounds))
            continue;

        auto row = r->bounds;
        g.setFont (juce::FontOptions { 14.0f });
        g.setColour (Look::quietText);
        g.drawText (r->name, row.removeFromLeft (54), juce::Justification::centredLeft);
        g.drawText ((r->decibels < 0.05f ? "" : "-") + juce::String (r->decibels, 1) + " dB", row.removeFromRight (62), juce::Justification::centredRight);

        const auto bar = row.withSizeKeepingCentre (row.getWidth(), 6).toFloat();
        g.setColour (Look::track);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (Look::accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::min (1.0f, r->decibels / reductionRange)), 3.0f);
    }
}

void EndstageEditor::resized()
{
    constexpr int gap = 8;
    auto area = getLocalBounds().reduced (20, 16);

    auto header = area.removeFromTop (34).reduced (0, 2);
    header.removeFromLeft (118);
    genre.setBounds (header.removeFromLeft (150));
    header.removeFromLeft (gap);
    target.setBounds (header.removeFromLeft (180));
    header.removeFromLeft (gap);
    if (assistant.currentTarget() == endstage::customTarget)
    {
        customLufs.setBounds (header.removeFromLeft (92));
        header.removeFromLeft (gap);
    }
    analyse.setBounds (header.removeFromLeft (92));
    presets.setBounds (header.removeFromRight (80));
    header.removeFromRight (gap);
    undo.setBounds (header.removeFromRight (62));

    area.removeFromTop (4);
    auto second = area.removeFromTop (28);
    bypass.setBounds (second.removeFromRight (82));
    match.setBounds (second.removeFromRight (124));
    messageBounds = second;
    area.removeFromTop (8);

    // Ten equal columns: Input, four EQ bands, Glue, Warmth, Width, and two for Loudness.
    auto row = area.removeFromTop (232);
    const auto column = (row.getWidth() - 5 * gap) / 10;

    const auto panel = [&] (Section& s, int columns, bool last = false)
    {
        s.bounds = last ? row : row.removeFromLeft (columns * column);
        if (! last)
            row.removeFromLeft (gap);
        s.power.setBounds (s.bounds.getRight() - 27, s.bounds.getY() + 9, 24, 24);
        return s.bounds.withTrimmedTop (38).withTrimmedBottom (10).reduced (4, 0);
    };
    const auto placeBig = [] (Knob& k, juce::Rectangle<int> cell)
    {
        k.label.setBounds (cell.removeFromTop (20));
        k.slider.setBounds (cell.removeFromTop (104));
    };
    const auto placeSmall = [] (juce::Label* label, juce::Component& control, juce::Rectangle<int> cell)
    {
        auto bottom = cell.removeFromBottom (44);
        if (label != nullptr)
            label->setBounds (bottom.removeFromTop (18));
        control.setBounds (bottom.removeFromBottom (24).reduced (4, 0));
    };

    placeBig (input, panel (inputSection, 1));

    auto eq = panel (eqSection, 4);
    const auto band = eq.getWidth() / 4;
    const auto toneCell = eq.removeFromLeft (band), lowCell = eq.removeFromLeft (band), midCell = eq.removeFromLeft (band);
    placeBig (tone, toneCell);
    placeBig (low, lowCell);
    placeBig (mid, midCell);
    placeBig (high, eq);
    placeSmall (&lowCut.label, lowCut.slider, lowCell);
    placeSmall (&midFreq.label, midFreq.slider, midCell);

    const auto glueCell = panel (glueSection, 1), warmthCell = panel (warmthSection, 1), widthCell = panel (widthSection, 1);
    placeBig (glue, glueCell);
    placeSmall (&glueMix.label, glueMix.slider, glueCell);
    placeBig (warmth, warmthCell);
    placeSmall (nullptr, warmthType, warmthCell);
    placeBig (width, widthCell);
    placeSmall (&monoBass.label, monoBass.slider, widthCell);

    auto loud = panel (loudnessSection, 2, true);
    placeBig (loudness, loud);
    placeSmall (&softClip.label, softClip.slider, loud.removeFromLeft (loud.getWidth() / 2));
    placeSmall (&ceiling.label, ceiling.slider, loud);

    area.removeFromTop (gap);
    meterBounds = area.removeFromRight (290);
    area.removeFromRight (gap);
    spectrumBounds = area;

    auto meters = meterBounds.reduced (16, 12);
    resetMeters.setBounds (meters.getRight() - 60, meters.getY(), 60, 24);
    readings[0].bounds = meters.removeFromTop (72).withTrimmedRight (66);
    meters.removeFromTop (4);
    for (size_t i = 1; i < readings.size(); ++i)
        readings[i].bounds = meters.removeFromTop (22);
    limiting.bounds = meters.removeFromBottom (22);
    glueReduction.bounds = meters.removeFromBottom (22);
}
