#include "PluginEditor.h"

namespace
{
constexpr double lowestHz = 30.0, highestHz = 18000.0;

// The landscape. The far ridges start higher up; the front one is the live spectrum.
constexpr int sceneBottom = 360;
constexpr std::array farTops { 158.0f, 173.0f, 188.0f, 203.0f };
constexpr float frontTop = 212.0f, lowestGround = 350.0f;
constexpr double topLevel = 12.0, pixelsPerDecibel = 5.5, restingLevel = -8.0;
const juce::Rectangle<int> ridgeBounds { 0, 158, 960, sceneBottom - 158 };

// The sun is the integrated loudness: it sits on the line when the master is on target.
constexpr float sunX = 790.0f, targetY = 172.0f, sunRadius = 58.0f, sunTravel = 22.0f, sunPixelsPerDecibel = 4.0f;
const juce::Rectangle<int> sunBounds { 730, 90, 120, 164 };

constexpr auto presetExtension = ".endstage";

double pointFrequency (size_t i, size_t count)
{
    return lowestHz * std::pow (highestHz / lowestHz, static_cast<double> (i) / static_cast<double> (count - 1));
}

float xOf (double frequency)
{
    return static_cast<float> (ridgeBounds.getWidth() * std::log (frequency / lowestHz) / std::log (highestHz / lowestHz));
}

float ridgeY (double level, float top)
{
    return std::min (lowestGround, top + static_cast<float> (pixelsPerDecibel * std::max (0.0, topLevel - level)));
}

/** With a proper minus sign, which is as wide as a plus. */
juce::String reading (const juce::String& s) { return s == "--" ? s : s.replaceCharacter ('-', 0x2212); }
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
    label.setFont (size == Size::big ? Look::font (15.0f, Look::Weight::semibold) : Look::font (13.0f));
    label.setBorderSize ({});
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

EndstageEditor::Handle::Handle (juce::AudioProcessorValueTreeState& state, const char* gainID, const char* frequencyID, double fixedFrequency, const char* tip)
    : gain (*state.getParameter (gainID)),
      pitch (frequencyID != nullptr ? state.getParameter (frequencyID) : nullptr),
      gainAttachment (gain, [this] (float v) { decibels = v; }),
      hertz (fixedFrequency)
{
    gainAttachment.sendInitialUpdate();
    if (pitch != nullptr)
    {
        pitchAttachment = std::make_unique<juce::ParameterAttachment> (*pitch, [this] (float v)
        {
            hertz = v;
            if (onMove != nullptr)
                onMove();
        });
        pitchAttachment->sendInitialUpdate();
    }

    setTooltip (tip);
    setSize (28, 28);
    setMouseCursor (pitch != nullptr ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::UpDownResizeCursor);
    setAccessible (false); // the knobs below do the same job, with names and keyboard control
}

void EndstageEditor::Handle::paint (juce::Graphics& g)
{
    const auto circle = getLocalBounds().toFloat().reduced (isMouseOverOrDragging() ? 4.0f : 5.5f);
    g.setColour (Look::ground);
    g.fillEllipse (circle);
    g.setColour (Look::accent);
    g.drawEllipse (circle, 3.0f);
}

void EndstageEditor::Handle::mouseDown (const juce::MouseEvent&)
{
    startDecibels = decibels;
    startHertz = hertz;
    gainAttachment.beginGesture();
    if (pitchAttachment != nullptr)
        pitchAttachment->beginGesture();
}

void EndstageEditor::Handle::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown())
        return;

    const auto& gains = gain.getNormalisableRange();
    gainAttachment.setValueAsPartOfGesture (gains.snapToLegalValue (startDecibels - 0.08f * static_cast<float> (e.getDistanceFromDragStartY())));

    if (pitch != nullptr)
    {
        const auto octaves = e.getDistanceFromDragStartX() * std::log2 (highestHz / lowestHz) / ridgeBounds.getWidth();
        pitchAttachment->setValueAsPartOfGesture (pitch->getNormalisableRange().snapToLegalValue (static_cast<float> (startHertz * std::exp2 (octaves))));
    }
}

void EndstageEditor::Handle::mouseUp (const juce::MouseEvent&)
{
    gainAttachment.endGesture();
    if (pitchAttachment != nullptr)
        pitchAttachment->endGesture();
}

void EndstageEditor::Handle::mouseDoubleClick (const juce::MouseEvent&)
{
    gainAttachment.setValueAsPartOfGesture (gain.convertFrom0to1 (gain.getDefaultValue()));
    if (pitch != nullptr)
        pitchAttachment->setValueAsPartOfGesture (pitch->convertFrom0to1 (pitch->getDefaultValue()));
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
      lowHandle (p.state, ParamID::low, nullptr, 62.0, "Low: drag up or down. Double-click to reset."),
      midHandle (p.state, ParamID::mid, ParamID::midFreq, 1000.0, "Mid: drag up or down for level, sideways for frequency. Double-click to reset."),
      highHandle (p.state, ParamID::high, nullptr, 9000.0, "High: drag up or down. Double-click to reset."),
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
    customLufs.getProperties().set (Look::pill, true);
    customLufs.setRange (-24.0, -6.0, 0.5);
    customLufs.setTextValueSuffix (" LUFS");
    customLufs.setTitle ("Custom loudness");
    customLufs.setChangeNotificationOnlyOnRelease (true);
    customLufs.onValueChange = [this] { assistant.setCustomLufs (static_cast<float> (customLufs.getValue())); };

    analyse.setTooltip ("Listens to 10 seconds, then suggests EQ and loudness. You can change or undo everything it does.");
    analyse.onClick = [this] { assistant.toggleListening(); };
    analyse.setColour (juce::TextButton::buttonColourId, Look::accent);
    analyse.setColour (juce::TextButton::textColourOffId, Look::ground);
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
    warmthType.setColour (juce::ComboBox::backgroundColourId, Look::raised);
    warmthType.setTooltip ("Tape: fuller lows, softer highs. Tube: richer and a little brighter.");

    for (auto* c : std::initializer_list<juce::Component*> { &genre, &target, &customLufs, &analyse, &presets, &undo, &match, &bypass, &resetMeters })
        addAndMakeVisible (c);

    setUpSection (inputSection, "Input", nullptr, { &input.label, &input.slider });
    setUpSection (eqSection, "EQ", ParamID::eqOn, { &tone.label, &tone.slider, &low.label, &low.slider, &mid.label, &mid.slider, &high.label, &high.slider,
                                                    &lowCut.label, &lowCut.slider, &midFreq.label, &midFreq.slider, &lowHandle, &midHandle, &highHandle });
    setUpSection (glueSection, "Glue", ParamID::glueOn, { &glue.label, &glue.slider, &glueMix.label, &glueMix.slider });
    setUpSection (warmthSection, "Warmth", ParamID::warmthOn, { &warmth.label, &warmth.slider, &warmthType });
    setUpSection (widthSection, "Width", ParamID::widthOn, { &width.label, &width.slider, &monoBass.label, &monoBass.slider });
    setUpSection (loudnessSection, "Loudness", nullptr, { &loudness.label, &loudness.slider, &softClip.label, &softClip.slider, &ceiling.label, &ceiling.slider });
    eqSection.power.setButtonText ("EQ"); // the only switch that covers several knobs

    for (auto& levels : history)
        levels.fill (restingLevel);
    midHandle.onMove = [this] { placeHandles(); };

    setLookAndFeel (&look); // after adding everything, so that every control picks it up
    setOpaque (true);
    setSize (960, 600);
    showChoices();
    placeHandles();
    timerCallback();
    p.output.wanted = true;
    startTimerHz (30); // stops with the editor, so a closed window costs nothing
}

EndstageEditor::~EndstageEditor()
{
    endstageProcessor.output.wanted = false;
    setLookAndFeel (nullptr);
}

void EndstageEditor::setUpSection (Section& s, const char* name, const char* powerID, std::initializer_list<juce::Component*> contents)
{
    s.contents = contents;
    for (auto* c : contents)
        addAndMakeVisible (c);

    if (powerID == nullptr)
        return;

    s.power.setTitle (juce::String (name) + " on");
    s.power.setTooltip ("Turns " + juce::String (name) + " on or off.");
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

        Levels aim {};
        double average = 0.0;
        for (size_t i = 0; i < numPoints; ++i)
            average += (aim[i] = endstage::toneTarget (endstage::templates[assistant.currentTemplate()], pointFrequency (i, numPoints))) / numPoints;
        for (auto& level : aim)
            level -= average;

        juce::Path line;
        for (size_t i = 0; i < numPoints; ++i)
        {
            const juce::Point point (xOf (pointFrequency (i, numPoints)), ridgeY (aim[i], frontTop));
            i == 0 ? line.startNewSubPath (point) : line.lineTo (point);
        }
        aimDots.clear();
        const float pattern[] { 0.1f, 7.0f };
        juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke (aimDots, line, pattern, 2);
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
    updateSun();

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

    Levels levels {};
    double average = 0.0, highest = -200.0;
    for (size_t i = 0; i < numPoints; ++i)
    {
        levels[i] = 10.0 * std::log10 (pointPower[i] + 1.0e-20);
        average += levels[i] / numPoints;
        highest = std::max (highest, levels[i]);
    }

    const auto audible = highest > -70.0;
    quietFrames = audible ? 0 : quietFrames + 1;
    if (quietFrames > 2 * history.size())
        return; // every ridge already lies flat

    // Lift or lower the music to the same average as the target: only the shape matters.
    // In silence the ridges sink, and they rise again when the music does.
    presence += 0.2 * ((audible ? 1.0 : 0.0) - presence);
    for (auto& level : levels)
        level = restingLevel + presence * (juce::jlimit (restingLevel - 6.0, topLevel, level - average) - restingLevel);

    newest = (newest + 1) % history.size();
    history[newest] = levels;
    placeHandles();
    repaint (ridgeBounds);
}

/** Moves the sun towards where the loudness puts it, and in front of any ridge that would hide the reading. */
void EndstageEditor::updateSun()
{
    const auto integrated = readings[0].source.load (std::memory_order_relaxed);
    const auto wanted = integrated <= endstage::LoudnessMeter::silence
                            ? sunTravel
                            : juce::jlimit (-sunTravel, sunTravel, sunPixelsPerDecibel * (assistant.targetLufs() - integrated));

    auto highestGround = lowestGround;
    const auto lookAt = [&] (const Levels& levels, float top)
    {
        for (size_t i = 0; i < numPoints; ++i)
            if (std::abs (xOf (pointFrequency (i, numPoints)) - sunX) < 50.0f)
                highestGround = std::min (highestGround, ridgeY (levels[i], top));
    };
    for (size_t r = 0; r < farTops.size(); ++r)
        lookAt (levelsAgo ((farTops.size() - r) * framesPerRidge), farTops[r]);
    lookAt (levelsAgo (0), frontTop);

    const auto front = highestGround < targetY + wanted + 32.0f ? 1.0f : 0.0f;
    if (std::abs (wanted - sunOffset) < 0.05f && std::abs (front - sunInFront) < 0.01f)
        return;

    sunOffset += 0.12f * (wanted - sunOffset);
    sunInFront += 0.12f * (front - sunInFront);
    repaint (sunBounds);
}

void EndstageEditor::placeHandles()
{
    const auto& levels = levelsAgo (0);
    for (auto* h : { &lowHandle, &midHandle, &highHandle })
    {
        const auto x = xOf (h->frequency());
        const auto position = juce::jlimit (0.0, numPoints - 1.001, static_cast<double> (x) / ridgeBounds.getWidth() * (numPoints - 1));
        const auto i = static_cast<size_t> (position);
        const auto level = levels[i] + (position - static_cast<double> (i)) * (levels[i + 1] - levels[i]);
        h->setCentrePosition (juce::roundToInt (x), juce::roundToInt (ridgeY (level, frontTop)));
    }
}

/** The crest of a ridge, whose highest possible point is at `top`. */
juce::Path EndstageEditor::ridge (const Levels& levels, float top) const
{
    juce::Path path;
    path.preallocateSpace (3 * static_cast<int> (numPoints) + 12);
    for (size_t i = 0; i < numPoints; ++i)
    {
        const juce::Point point (xOf (pointFrequency (i, numPoints)), ridgeY (levels[i], top));
        i == 0 ? path.startNewSubPath (point) : path.lineTo (point);
    }
    return path;
}

/** The sky never changes, so it is drawn once. */
void EndstageEditor::renderSky (float scale)
{
    skyScale = scale;
    sky = juce::Image (juce::Image::RGB, juce::roundToInt (scale * static_cast<float> (getWidth())), juce::roundToInt (scale * static_cast<float> (sceneBottom)), false);
    juce::Graphics g (sky);
    juce::ColourGradient gradient (Look::skyTop, 0.0f, 0.0f, Look::skyLow, 0.0f, static_cast<float> (sky.getHeight()), false);
    gradient.addColour (0.55, Look::skyMiddle);
    g.setGradientFill (gradient);
    g.fillAll();
}

void EndstageEditor::paintLandscape (juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (sky.isNull() || ! juce::approximatelyEqual (scale, skyScale))
        renderSky (scale);
    g.drawImage (sky, juce::Rectangle<int> (getWidth(), sceneBottom).toFloat());

    const auto disc = juce::Rectangle<float> (2.0f * sunRadius, 2.0f * sunRadius).withCentre ({ sunX, targetY + sunOffset });
    const auto sunVisible = clip.intersects (sunBounds);
    if (sunVisible)
    {
        g.setColour (Look::sun);
        g.fillEllipse (disc);
    }

    if (clip.intersects (ridgeBounds))
    {
        const auto fill = [&] (juce::Path crest, juce::Colour colour)
        {
            crest.lineTo (ridgeBounds.getBottomRight().toFloat());
            crest.lineTo (ridgeBounds.getBottomLeft().toFloat());
            crest.closeSubPath();
            g.setColour (colour);
            g.fillPath (crest);
        };

        for (size_t r = 0; r < farTops.size(); ++r)
            fill (ridge (levelsAgo ((farTops.size() - r) * framesPerRidge), farTops[r]), Look::haze[r]);

        const auto crest = ridge (levelsAgo (0), frontTop);
        fill (crest, Look::ground);
        g.setColour (Look::accent);
        g.strokePath (crest, juce::PathStrokeType (2.0f));
        g.setColour (Look::text);
        g.fillPath (aimDots);
    }

    if (sunVisible)
    {
        if (sunInFront > 0.01f)
        {
            g.setColour (Look::sun.withAlpha (sunInFront));
            g.fillEllipse (disc);
        }

        const auto middle = disc.getCentre();
        g.setColour (Look::ground);
        g.setFont (Look::font (35.0f, Look::Weight::semibold));
        g.drawText (reading (readings[0].text), juce::Rectangle<float> (110.0f, 44.0f).withCentre (middle.translated (0.0f, -9.0f)), juce::Justification::centred, false);
        g.setFont (Look::font (13.0f, Look::Weight::semibold));
        g.drawText ("LUFS so far", juce::Rectangle<float> (100.0f, 18.0f).withCentre (middle.translated (0.0f, 20.0f)), juce::Justification::centred, false);
    }
}

void EndstageEditor::paintReadings (juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    const auto show = [&] (juce::Rectangle<int> area, const char* name, const juce::String& value)
    {
        if (! clip.intersects (area))
            return;

        g.setColour (Look::text);
        g.setFont (Look::font (13.0f));
        g.drawText (name, area.removeFromTop (18), juce::Justification::centredLeft, false);
        g.setFont (Look::font (20.0f, Look::Weight::semibold));
        g.drawText (value, area, juce::Justification::centredLeft, false);
    };

    for (size_t i = 1; i < readings.size(); ++i)
        show (readings[i].bounds, readings[i].name, reading (readings[i].text) + (i == 3 ? " dB" : ""));
    for (const auto* r : { &glueReduction, &limiting })
        show (r->bounds, r->name, reading ((r->decibels < 0.05f ? "" : "-") + juce::String (r->decibels, 1)) + " dB");
}

void EndstageEditor::paint (juce::Graphics& g)
{
    // Most redraws are of one small area, so skip everything outside it.
    const auto clip = g.getClipBounds();

    g.setColour (Look::ground);
    g.fillRect (getLocalBounds().withTop (sceneBottom));

    if (clip.getBottom() > sceneBottom)
    {
        g.setFont (Look::font (13.0f));
        g.setColour (Look::quietText);
        for (const auto& [frequency, name] : { std::pair { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
            g.drawText (name, juce::Rectangle<float> (40.0f, 16.0f).withCentre ({ xOf (frequency), 369.0f }), juce::Justification::centred, false);
        g.drawText (juce::String ("Dotted: typical ") + (assistant.currentTemplate() == 0 ? "record" : endstage::templates[assistant.currentTemplate()].name) + " tone",
                    220, 361, 270, 16, juce::Justification::centred, false);
    }
    if (clip.getY() >= sceneBottom)
        return;

    paintLandscape (g);

    g.setFont (Look::font (13.0f));
    g.setColour (Look::text);
    g.drawText ("Target " + reading (juce::String (assistant.targetLufs(), 1)), 856, 152, 90, 18, juce::Justification::centredLeft, false);
    g.fillRect (856.0f, targetY - 0.75f, 80.0f, 1.5f);

    if (clip.getY() >= ridgeBounds.getY())
        return;

    g.setColour (Look::text);
    g.setFont (Look::font (24.0f, Look::Weight::semibold));
    g.drawText ("Endstage", 28, 18, 120, 34, juce::Justification::centredLeft, false);
    g.setFont (Look::font (15.0f));
    g.drawFittedText (message, messageBounds, juce::Justification::centredLeft, 1);
    paintReadings (g);
}

void EndstageEditor::resized()
{
    // Header
    genre.setBounds (150, 17, 164, 36);
    target.setBounds (322, 17, 202, 36);
    const auto custom = assistant.currentTarget() == endstage::customTarget;
    customLufs.setBounds (532, 17, 108, 36);
    analyse.setBounds (custom ? 648 : 532, 17, 96, 36);
    undo.setBounds (756, 17, 76, 36);
    presets.setBounds (840, 17, 92, 36);
    messageBounds = { 28, 62, 650, 26 };
    match.setBounds (690, 62, 140, 26);
    bypass.setBounds (842, 62, 90, 26);

    // Readings
    readings[0].bounds = sunBounds;
    for (int i = 1; i < 4; ++i)
        readings[static_cast<size_t> (i)].bounds = { 28 + 112 * (i - 1), 104, 104, 44 };
    glueReduction.bounds = { 392, 104, 112, 44 };
    limiting.bounds = { 512, 104, 120, 44 };
    resetMeters.setBounds (664, 160, 56, 24);

    // Ten equal columns: Input, four EQ bands, Glue, Warmth, Width, and two for Loudness.
    const auto centreOf = [] (int column) { return 28 + (2 * column + 1) * (960 - 56) / 20; };
    const auto placeBig = [] (Knob& k, int x)
    {
        k.label.setBounds (x - 45, 384, 90, 24);
        k.slider.setBounds (x - 45, 411, 90, 88);
    };
    const auto placeSmall = [] (Knob& k, int x)
    {
        k.label.setBounds (x - 45, 508, 90, 18);
        k.slider.setBounds (x - 32, 526, 64, 27);
    };

    int column = 0;
    for (auto* k : { &input, &tone, &low, &mid, &high, &glue, &warmth, &width })
        placeBig (*k, centreOf (column++));
    placeBig (loudness, (centreOf (8) + centreOf (9)) / 2);

    placeSmall (lowCut, centreOf (2));
    placeSmall (midFreq, centreOf (3));
    placeSmall (glueMix, centreOf (5));
    warmthType.setBounds (centreOf (6) - 40, 517, 80, 30);
    placeSmall (monoBass, centreOf (7));
    placeSmall (softClip, centreOf (8));
    placeSmall (ceiling, centreOf (9));

    eqSection.power.setBounds ((centreOf (2) + centreOf (3)) / 2 - 29, 566, 60, 24);
    glueSection.power.setBounds (centreOf (5) - 14, 566, 28, 24);
    warmthSection.power.setBounds (centreOf (6) - 14, 566, 28, 24);
    widthSection.power.setBounds (centreOf (7) - 14, 566, 28, 24);
}
