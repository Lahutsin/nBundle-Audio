#include "EditorComponents.h"

using namespace nsynth;
using namespace nSynth::ui;

namespace
{
juce::String shortCaption (const juce::String& name)
{
    for (auto prefix : { "DDS Mod ", "DDS1 ", "DDS2 ", "VCF ", "VCA ", "ENV1 ", "ENV2 ", "LFO1 ", "LFO2 " })
        if (name.startsWith (prefix))
            return name.substring ((int) std::strlen (prefix));
    if (name == "Bender/LFO2 Osc Destination") return "Bend/LFO2 Dest";
    if (name == "Mod Lever (Bender Up)") return "Mod Lever";
    if (name == "Clock Sync (LFO1/Delay)") return "Clock Sync";
    if (name == "Lower Layer Detune") return "Lower Detune";
    if (name == "Performance Detune") return "Perf Detune";
    if (name == "Single Mode Layer") return "Single Layer";
    if (name == "Chorus") return "Mode";
    if (name == "Delay Division") return "Time";
    if (name == "Binaural Detune") return "Bin Detune";
    if (name == "Velocity Mode") return "Vel Mode";
    if (name == "Static Velocity") return "Static Vel";
    if (name == "Velocity Curve") return "Vel Curve";
    if (name == "Velocity Sensitivity") return "Vel Sens";
    if (name == "Comp Key") return "Key";
    if (name == "Delay Ping-Pong") return "Ping-Pong";
    if (name == "Reverb High Cut") return "High Cut";
    for (auto prefix : { "Chorus ", "Delay ", "Reverb ", "Filter 2 ", "Distortion ", "Comp ", "Phaser ", "Flanger ", "EQ " })
        if (name.startsWith (prefix))
            return name.substring ((int) std::strlen (prefix));
    // "MSEG<n> Time" -> "Time"
    if (name.startsWith ("MSEG") && name.fromFirstOccurrenceOf ("MSEG", false, false).upToFirstOccurrenceOf (" ", false, false).containsOnly ("0123456789"))
        return name.fromFirstOccurrenceOf (" ", false, false);
    return name;
}

juce::String shortChoiceText (const juce::String& choice)
{
    if (choice == "Norm / Sub Off") return "Norm";
    if (choice == "Ring / Sub Square") return "Ring";
    if (choice == "Sync / Sub Sine") return "Sync";
    if (choice == "ENV 2") return "ENV2";
    if (choice == "Fixed 1 (Gate)") return "Gate";
    if (choice == "Fixed 2 (Gate+Rel)") return "G+Rel";
    if (choice == "Normal") return "Norm";
    if (choice == "Inverted") return "Inv";
    if (choice == "Free / Norm") return "Free";
    if (choice == "Once / DDS 1") return "Once";
    if (choice == "Reset / DDS 2") return "Reset";
    if (choice == "Manual") return "Man";
    if (choice == "LFO 1") return "LFO1";
    if (choice == "ENV 1") return "ENV1";
    if (choice == "DDS 1") return "DDS1";
    if (choice == "1 + 2") return "1+2";
    if (choice == "DDS 2") return "DDS2";
    if (choice == "AT + Trig") return "AT+Tr";
    if (choice == "On (AT->Bend)") return "On";
    if (choice == "Serial") return "Ser";
    if (choice == "Parallel") return "Par";
    return choice;
}
} // namespace

//==============================================================================
ParamControl::ParamControl (juce::AudioProcessorValueTreeState& state, const juce::String& id,
                            const ParamSpec& spec, juce::Colour accent, const juce::String& captionOverride)
    : paramId (id),
      parameter (*state.getParameter (id)),
      captionText (captionOverride.isNotEmpty() ? captionOverride : shortCaption (spec.name)),
      baseTooltip (juce::String (spec.name) + (spec.notes[0] != 0 ? " - " + juce::String (spec.notes) : juce::String()))
{
    caption.setText (captionText, juce::dontSendNotification);
    caption.setJustificationType (juce::Justification::centred);
    caption.setColour (juce::Label::textColourId, kTextDim);
    caption.setMinimumHorizontalScale (0.55f);
    caption.setFont (juce::Font (juce::FontOptions (11.0f)));
    addAndMakeVisible (caption);

    setTooltip (baseTooltip);
    addMouseListener (&contextMenuTrigger, true);

    switch (spec.kind)
    {
        case Kind::choiceParam:
            combo = std::make_unique<juce::ComboBox>();
            combo->addItemList (spec.choices, 1);
            combo->getProperties().set ("accent", (juce::int64) accent.getARGB());
            addChildComponent (*combo);
            comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, id, *combo);
            // Three-way switches, and two-way switches with short labels, are segmented buttons
            // (a radio group: clicking the active one keeps it on).
            if (spec.choices.size() == 3
                || (spec.choices.size() == 2 && spec.choices[0].length() <= 7 && spec.choices[1].length() <= 7))
            {
                for (int i = 0; i < spec.choices.size(); ++i)
                {
                    auto button = std::make_unique<juce::TextButton> (shortChoiceText (spec.choices[i]));
                    button->setTooltip (spec.choices[i]);
                    button->setClickingTogglesState (true);
                    button->setRadioGroupId (kChoiceRadioGroup);
                    button->setColour (juce::TextButton::buttonOnColourId, accent);
                    int edges = 0;
                    if (i > 0) edges |= juce::Button::ConnectedOnLeft;
                    if (i + 1 < spec.choices.size()) edges |= juce::Button::ConnectedOnRight;
                    button->setConnectedEdges (edges);
                    button->onClick = [this, i]
                    {
                        combo->setSelectedId (i + 1, juce::sendNotificationSync);
                    };
                    choiceButtons.push_back (std::move (button));
                    addAndMakeVisible (*choiceButtons.back());
                }
            }
            else
            {
                combo->setVisible (true);
            }
            break;

        case Kind::boolParam:
            toggle = std::make_unique<juce::ToggleButton> ("");
            toggle->setColour (juce::ToggleButton::tickColourId, accent);
            addAndMakeVisible (*toggle);
            buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, id, *toggle);
            break;

        case Kind::intParam:
        case Kind::floatParam:
        {
            const bool ribbonLike = juce::String (spec.suffix) == pid::ribbon;
            slider = std::make_unique<juce::Slider> (ribbonLike ? juce::Slider::LinearHorizontal : juce::Slider::RotaryHorizontalVerticalDrag,
                                                     juce::Slider::TextBoxBelow);
            slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 14);
            slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            slider->setColour (juce::Slider::textBoxTextColourId, kText);
            slider->getProperties().set ("accent", (juce::int64) accent.getARGB());
            addAndMakeVisible (*slider);
            sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id, *slider);
            slider->setDoubleClickReturnValue (true, spec.defaultValue);
            // A click on the knob focuses the control, which handles the arrow keys.
            setWantsKeyboardFocus (true);

            // The ribbon is relative: it springs back to the centre on release (its own gesture,
            // the drag's gesture has ended by now).
            if (ribbonLike)
                slider->onDragEnd = [this] { setValueAsGesture (0.0f); };
            break;
        }
    }
    if (combo != nullptr && ! choiceButtons.empty())
    {
        const int selected = combo->getSelectedId() - 1;
        for (int i = 0; i < (int) choiceButtons.size(); ++i)
            choiceButtons[(size_t) i]->setToggleState (i == selected, juce::dontSendNotification);
    }
}

ParamControl::~ParamControl()
{
    removeMouseListener (&contextMenuTrigger);
}

void ParamControl::setMidiLearnHandlers (std::function<bool()> learn, std::function<void()> clear,
                                         std::function<int()> assignedCC)
{
    learnMidiCC = std::move (learn);
    clearMidiCC = std::move (clear);
    getAssignedMidiCC = std::move (assignedCC);
    midiLearnShown = false;
}

void ParamControl::ContextMenuTrigger::mouseDown (const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        owner.showContextMenu();
}

void ParamControl::showContextMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Learn MIDI CC");
    const int assigned = getAssignedMidiCC != nullptr ? getAssignedMidiCC() : -1;
    menu.addItem (2, assigned >= 0 ? "Clear MIDI CC " + juce::String (assigned) : "Clear MIDI CC", assigned >= 0);
    if (modulationHost != nullptr && parameterIndex >= 0 && modulationHost->canModulate (layer, parameterIndex))
    {
        menu.addSeparator();
        modulationHost->addModulationMenuItems (menu, layer, parameterIndex);
    }
    juce::Component::SafePointer<ParamControl> safeThis (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safeThis] (int result)
    {
        if (safeThis == nullptr)
            return;
        if (result == 1 && safeThis->learnMidiCC != nullptr)
        {
            // Until a controller moves; refresh() restores the tooltip once the assignment changed.
            if (safeThis->learnMidiCC())
                safeThis->setTooltip ("Move a MIDI controller to assign it to " + safeThis->paramId + ".");
        }
        else if (result == 2 && safeThis->clearMidiCC != nullptr)
            safeThis->clearMidiCC();
        else if (result >= ModulationHost::kModulationMenuBase && safeThis->modulationHost != nullptr)
            safeThis->modulationHost->handleModulationMenu (result, safeThis->layer, safeThis->parameterIndex);
    });
}

void ParamControl::setValueAsGesture (float newValue)
{
    parameter.beginChangeGesture();
    slider->setValue (newValue, juce::sendNotificationSync);
    parameter.endChangeGesture();
}

bool ParamControl::keyPressed (const juce::KeyPress& key)
{
    // Plain (or Shift for fine) arrow and page keys; shortcuts with other modifiers go to the editor.
    const auto mods = key.getModifiers();
    if (slider == nullptr || mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;
    const int code = key.getKeyCode();
    const int steps = code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey ? 1
                    : code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey ? -1
                    : code == juce::KeyPress::pageUpKey ? 10
                    : code == juce::KeyPress::pageDownKey ? -10 : 0;
    if (steps == 0)
        return false;

    // Stepped parameters move by whole steps, continuous ones by 1 % (Shift: 0.1 %) of their range.
    const auto& range = parameter.getNormalisableRange();
    float target;
    if (range.interval > 0.0f)
        target = range.snapToLegalValue (juce::jlimit (range.start, range.end, (float) slider->getValue() + range.interval * (float) steps));
    else
        target = range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, parameter.getValue() + (mods.isShiftDown() ? 0.001f : 0.01f) * (float) steps));
    setValueAsGesture (target);
    return true;
}
void ParamControl::setModulationTarget (ModulationHost* host, Layer targetLayer, int index)
{
    modulationHost = host;
    layer = targetLayer;
    parameterIndex = index;
}

void ParamControl::setModulationDisplay (bool modulated, float rangeLow, float rangeHigh, float live)
{
    if (slider == nullptr || slider->getSliderStyle() != juce::Slider::RotaryHorizontalVerticalDrag)
        return;
    auto& props = slider->getProperties();
    const bool was = props.getWithDefault ("modOn", false);
    if (! modulated && ! was)
        return;
    const float oldLow = props.getWithDefault ("modLow", 0.0f), oldHigh = props.getWithDefault ("modHigh", 0.0f),
                oldLive = props.getWithDefault ("modLive", 0.0f);
    if (was == modulated && std::abs (oldLow - rangeLow) < 1.0e-4f && std::abs (oldHigh - rangeHigh) < 1.0e-4f
        && std::abs (oldLive - live) < 2.0e-3f)
        return;
    props.set ("modOn", modulated);
    props.set ("modLow", rangeLow);
    props.set ("modHigh", rangeHigh);
    props.set ("modLive", live);
    slider->repaint();
}

void ParamControl::setModulationTooltip (const juce::String& routesText)
{
    if (routesText == modTooltip)
        return;
    modTooltip = routesText;
    updateTooltip();
}

void ParamControl::updateTooltip()
{
    juce::String tip = baseTooltip;
    if (shownMidiCC >= 0)
        tip << " [MIDI CC " << shownMidiCC << "]";
    if (modTooltip.isNotEmpty())
        tip << "\nMod: " << modTooltip;
    setTooltip (tip);
}
void ParamControl::setCaptionVisible (bool shouldShow)
{
    captionVisible = shouldShow;
    caption.setVisible (shouldShow);
    resized();
}

void ParamControl::setEditableCaption (std::function<juce::String()> getText, std::function<void (const juce::String&)> setText)
{
    getCaptionText = std::move (getText);
    caption.setEditable (false, true, false);
    caption.setTooltip ("Double-click to rename");
    // The editor shows (and commits) only the name, never the " [CC n]" suffix of the caption.
    caption.onEditorShow = [this]
    {
        if (auto* editor = caption.getCurrentTextEditor())
        {
            editor->setText (captionText, false);
            editor->selectAll();
        }
    };
    caption.onTextChange = [this, setText = std::move (setText)]
    {
        setText (caption.getText());
        captionText = getCaptionText();
        updateCaption();
    };
    captionText = getCaptionText();
    updateCaption();
}

bool ParamControl::isInterestedInDragSource (const SourceDetails& details)
{
    return modulationHost != nullptr && parameterIndex >= 0
        && ModulationHost::sourceFromDrag (details.description) != ModSource::count
        && modulationHost->canModulate (layer, parameterIndex);
}

void ParamControl::itemDropped (const SourceDetails& details)
{
    dragHover = false;
    repaint();
    modulationHost->dropModulationSource (ModulationHost::sourceFromDrag (details.description), layer, parameterIndex);
}

void ParamControl::paintOverChildren (juce::Graphics& g)
{
    if (! dragHover)
        return;
    g.setColour (kModAccent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, 2.0f);
}

void ParamControl::resized()
{
    auto r = getLocalBounds();
    if (captionVisible)
        caption.setBounds (r.removeFromTop (13));
    if (slider != nullptr)
    {
        // A gap under the value text, so it never runs into the caption of the control below.
        if (captionVisible && slider->getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag)
            r.removeFromBottom (juce::jlimit (2, 7, r.getHeight() / 9));
        slider->setBounds (r);
    }
    else if (! choiceButtons.empty())
    {
        const int buttonWidth = r.getWidth() / (int) choiceButtons.size();
        for (int i = 0; i < (int) choiceButtons.size(); ++i)
            choiceButtons[(size_t) i]->setBounds (r.getX() + i * buttonWidth, r.getY() + 1,
                                                  i == (int) choiceButtons.size() - 1 ? r.getRight() - (r.getX() + i * buttonWidth) : buttonWidth,
                                                  juce::jmin (22, r.getHeight() - 2));
    }
    else if (combo != nullptr)
        combo->setBounds (r.withSizeKeepingCentre (r.getWidth() - 4, juce::jmin (22, r.getHeight())));
    else if (toggle != nullptr)
        toggle->setBounds (r.withSizeKeepingCentre (20, juce::jmin (20, r.getHeight())));
}

void ParamControl::refresh (uint32_t midiLearnGeneration)
{
    if (combo != nullptr && ! choiceButtons.empty())
    {
        const int selected = combo->getSelectedId() - 1;
        for (int i = 0; i < (int) choiceButtons.size(); ++i)
            if (choiceButtons[(size_t) i]->getToggleState() != (i == selected))
                choiceButtons[(size_t) i]->setToggleState (i == selected, juce::dontSendNotification);
    }

    bool captionChanged = false;
    if (! midiLearnShown || midiLearnGeneration != shownMidiLearnGeneration)
    {
        midiLearnShown = true;
        shownMidiLearnGeneration = midiLearnGeneration;
        shownMidiCC = getAssignedMidiCC != nullptr ? getAssignedMidiCC() : -1;
        updateTooltip();
        captionChanged = true;
    }
    if (getCaptionText != nullptr && ! caption.isBeingEdited())
    {
        const auto text = getCaptionText();
        captionChanged |= text != captionText;
        captionText = text;
    }
    if (captionChanged)
        updateCaption();
}

void ParamControl::updateCaption()
{
    if (! caption.isBeingEdited())
        caption.setText (captionText + (shownMidiCC >= 0 ? " [CC " + juce::String (shownMidiCC) + "]" : ""),
                         juce::dontSendNotification);
}

//==============================================================================
ModSource ModulationHost::sourceFromDrag (const juce::var& description)
{
    const auto text = description.toString();
    if (! text.startsWith ("modsrc:"))
        return ModSource::count;
    const int index = text.fromFirstOccurrenceOf (":", false, false).getIntValue();
    return index >= 0 && index < (int) ModSource::count ? (ModSource) index : ModSource::count;
}

bool ModulationHost::isCentredSource (ModSource source) noexcept
{
    return source == ModSource::lfo1 || source == ModSource::lfo2 || source == ModSource::dds2
        || source == ModSource::perNotePitch || source == ModSource::ribbon;
}

juce::String ModulationHost::sourceName (const ModMatrix& matrix, int source)
{
    return source >= (int) ModSource::macro1 && source <= (int) ModSource::macro8
               ? matrix.getMacroName (source - (int) ModSource::macro1)
               : juce::String (ModMatrix::getSourceName ((ModSource) source));
}

int ModulationHost::findEmptySlot (const ModMatrix& matrix) noexcept
{
    for (int i = 0; i < ModMatrixData::kMaxSlots; ++i)
    {
        const auto slot = matrix.getSlot (i);
        if (slot.source < 0 && slot.destination < 0)
            return i;
    }
    return -1;
}

ModSourceChip::ModSourceChip (ModSource s, juce::Colour a)
    : source (s), accent (a), label (ModMatrix::getSourceShortName (s))
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    setTooltip (juce::String (ModMatrix::getSourceName (s)) + ": drag onto a knob to modulate it");
}

int ModSourceChip::getPreferredWidth() const
{
    return juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (10.5f)).boldened(), label) + 19;
}

void ModSourceChip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool hot = isMouseOver() || dragging;
    const float radius = r.getHeight() * 0.5f;
    if (inUse)
    {
        g.setGradientFill (juce::ColourGradient (kModAccent.withAlpha (hot ? 0.38f : 0.24f), r.getX(), r.getY(),
                                                 kModAccent.withAlpha (hot ? 0.22f : 0.12f), r.getX(), r.getBottom(), false));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient ((hot ? kPanelRaised : kSurfaceWell.brighter (0.04f)), r.getX(), r.getY(),
                                                 kSurfaceWell, r.getX(), r.getBottom(), false));
    }
    g.fillRoundedRectangle (r, radius);
    g.setColour (inUse ? kModAccent.withAlpha (hot ? 1.0f : 0.85f) : hot ? kOutlineLight : kOutline);
    g.drawRoundedRectangle (r, radius, 1.0f);
    // Grip dots: this is something to drag.
    g.setColour (inUse ? kModAccent : hot ? kText : kTextDim);
    for (int i = 0; i < 3; ++i)
        g.fillEllipse (r.getX() + 7.0f, r.getCentreY() - 4.5f + 3.5f * (float) i, 2.0f, 2.0f);
    g.setColour (inUse || hot ? kText : kTextDim);
    g.setFont (juce::Font (juce::FontOptions (10.5f)).boldened());
    g.drawText (label, r.withTrimmedLeft (13.0f), juce::Justification::centred);
}

void ModSourceChip::mouseDown (const juce::MouseEvent&)
{
    dragging = false;
}

void ModSourceChip::mouseDrag (const juce::MouseEvent& event)
{
    if (dragging || event.getDistanceFromDragStart() < 4)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragging = true;
        container->startDragging (ModulationHost::dragDescription (source), this);
        repaint();
    }
}

void ModSourceChip::mouseUp (const juce::MouseEvent& event)
{
    if (! dragging && ! event.mouseWasDraggedSinceMouseDown() && onClick != nullptr)
        onClick();
    dragging = false;
    repaint();
}

//==============================================================================
HeaderMiniView::HeaderMiniView (juce::AudioProcessorValueTreeState& state, Layer layer, Mode m, juce::Colour a)
    : mode (m), accent (a)
{
    auto watch = [&] (const char* suffix)
    {
        watched.push_back (state.getRawParameterValue (layerParamId (layer, suffix)));
    };
    switch (mode)
    {
        case Mode::dds1:
            watch (pid::dds1Wave);
            watch (pid::pwmWave);
            break;
        case Mode::filter:
            watch (pid::hpf);
            watch (pid::lpf);
            watch (pid::res);
            watch (pid::vcfType);
            break;
        case Mode::env1:
            watch (pid::env1AttackHold);
            watch (pid::env1Attack);
            watch (pid::env1DecayHold);
            watch (pid::env1Decay);
            watch (pid::env1Sustain);
            watch (pid::env1Release);
            watch (pid::env1Mode);
            break;
        case Mode::env2:
            watch (pid::env2Attack);
            watch (pid::env2DecayHold);
            watch (pid::env2Decay);
            watch (pid::env2Sustain);
            watch (pid::env2Release);
            break;
    }
    cached.assign (watched.size(), 0.0f);
    refresh();
}

void HeaderMiniView::refresh()
{
    bool dirty = ! initialized;
    for (size_t i = 0; i < watched.size(); ++i)
    {
        const float v = watched[i] != nullptr ? watched[i]->load (std::memory_order_relaxed) : 0.0f;
        if (! initialized || std::abs (v - cached[i]) > 1.0e-4f)
        {
            cached[i] = v;
            dirty = true;
        }
    }
    initialized = true;
    if (dirty)
        repaint();
}

void HeaderMiniView::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (kSurfaceWell);
    g.fillRoundedRectangle (r, 3.5f);
    g.setColour (kOutline.withAlpha (0.75f));
    g.drawRoundedRectangle (r, 3.5f, 0.8f);

    const auto plot = r.reduced (3.0f, 2.0f);
    if (plot.getWidth() < 6.0f || plot.getHeight() < 4.0f)
        return;

    juce::Path path;
    if (mode == Mode::dds1)
    {
        const int wave = juce::roundToInt (cached[0]);
        const float morph = juce::jlimit (0.0f, 1.0f, cached[1]);
        auto sampleClassic = [] (int w, float p) noexcept -> float
        {
            switch (w)
            {
                case 0: return std::sin (juce::MathConstants<float>::twoPi * p);
                case 1: return 2.0f * p - 1.0f;
                case 2: return p < 0.5f ? 0.92f : -0.92f;
                case 3: return p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f;
                default: return std::sin (juce::MathConstants<float>::twoPi * p) * 0.7f
                              + std::sin (juce::MathConstants<float>::twoPi * 3.0f * p) * 0.3f;
            }
        };
        const int pts = 40;
        for (int i = 0; i <= pts; ++i)
        {
            const float p = (float) i / (float) pts;
            float y = 0.0f;
            if (wave <= 3)
            {
                const float a = sampleClassic (wave, p);
                const float b = wave < 3 ? sampleClassic (wave + 1, p) : std::sin (p * 37.0f) * 0.75f;
                y = a + (b - a) * morph;
            }
            else if (wave == 4)
            {
                const float n = std::sin (p * 53.0f) * std::cos (p * 19.0f);
                y = n + (sampleClassic (5, p) - n) * morph;
            }
            else
            {
                const float a = sampleClassic (5, p);
                const float b = std::sin (juce::MathConstants<float>::twoPi * 2.0f * p) * 0.65f
                              + std::cos (juce::MathConstants<float>::twoPi * 5.0f * p) * 0.35f;
                y = a + (b - a) * morph;
            }
            const float x = plot.getX() + p * plot.getWidth();
            const float py = plot.getCentreY() - juce::jlimit (-1.0f, 1.0f, y) * (plot.getHeight() * 0.46f);
            if (i == 0) path.startNewSubPath (x, py);
            else        path.lineTo (x, py);
        }
        g.setColour (accent.withAlpha (0.28f));
        g.strokePath (path, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent.brighter (0.15f));
        g.strokePath (path, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    if (mode == Mode::filter)
    {
        const float hpfHz = juce::jmax (10.0f, cached[0]);
        const float lpfHz = juce::jmax (20.0f, cached[1]);
        const float res = juce::jlimit (0.0f, 1.0f, cached[2]);
        const int type = juce::roundToInt (cached[3]);
        const float poles = (type == 0 || type == 2) ? 4.0f : 2.0f;
        const int pts = 48;
        for (int i = 0; i <= pts; ++i)
        {
            const float normX = (float) i / (float) pts;
            const float hz = 20.0f * std::pow (1000.0f, normX); // 20 Hz .. 20 kHz
            // 1-pole HPF magnitude
            const float rh = hpfHz / hz;
            const float hpMag = 1.0f / std::sqrt (1.0f + rh * rh);
            // Lowpass + resonance peak
            const float rl = hz / lpfHz;
            const float rl2 = rl * rl;
            const float q = 0.707f + res * res * 7.0f;
            const float lpDen = std::sqrt (std::pow (1.0f - rl2, 2.0f) + rl2 / (q * q));
            const float lpMag = (poles > 3.0f) ? (1.0f / (lpDen * std::sqrt (1.0f + rl2))) : (1.0f / lpDen);
            const float db = juce::jlimit (-24.0f, 12.0f, 20.0f * std::log10 (juce::jmax (1.0e-4f, hpMag * lpMag)));
            const float normY = (db + 24.0f) / 36.0f;
            const float x = plot.getX() + normX * plot.getWidth();
            const float py = plot.getBottom() - normY * plot.getHeight();
            if (i == 0) path.startNewSubPath (x, py);
            else        path.lineTo (x, py);
        }
    }
    else
    {
        const bool isEnv1 = mode == Mode::env1;
        const float ah = isEnv1 ? cached[0] : 0.0f;
        const float atk = isEnv1 ? cached[1] : cached[0];
        const float dh = isEnv1 ? cached[2] : cached[1];
        const float dec = isEnv1 ? cached[3] : cached[2];
        const float sus = juce::jlimit (0.0f, 1.0f, isEnv1 ? cached[4] : cached[3]);
        const float rel = isEnv1 ? cached[5] : cached[4];
        const bool inv = isEnv1 && juce::roundToInt (cached[6]) == 1;

        auto mapTime = [] (float sec) noexcept { return std::log1p (sec * 25.0f); };
        const float wAh = ah > 1.0e-4f ? mapTime (ah) * 0.4f : 0.0f;
        const float wAtk = juce::jmax (0.15f, mapTime (atk));
        const float wDh = dh > 1.0e-4f ? mapTime (dh) * 0.4f : 0.0f;
        const float wDec = juce::jmax (0.15f, mapTime (dec));
        const float wSus = 0.65f;
        const float wRel = juce::jmax (0.15f, mapTime (rel));
        const float total = wAh + wAtk + wDh + wDec + wSus + wRel;

        auto pt = [&] (float xNorm, float yNorm) -> juce::Point<float>
        {
            const float yVal = inv ? (1.0f - yNorm) : yNorm;
            return { plot.getX() + xNorm * plot.getWidth(), plot.getBottom() - yVal * plot.getHeight() };
        };
        float t = 0.0f;
        path.startNewSubPath (pt (0.0f, 0.0f));
        if (wAh > 0.0f) { t += wAh / total; path.lineTo (pt (t, 0.0f)); }
        t += wAtk / total; path.lineTo (pt (t, 1.0f));
        if (wDh > 0.0f) { t += wDh / total; path.lineTo (pt (t, 1.0f)); }
        t += wDec / total; path.lineTo (pt (t, sus));
        t += wSus / total; path.lineTo (pt (t, sus));
        path.lineTo (pt (1.0f, 0.0f));
    }

    juce::Path fill = path;
    fill.lineTo (plot.getRight(), plot.getBottom());
    fill.lineTo (plot.getX(), plot.getBottom());
    fill.closeSubPath();
    g.setColour (accent.withAlpha (0.20f));
    g.fillPath (fill);
    g.setColour (accent.brighter (0.15f));
    g.strokePath (path, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
SectionPanel::SectionPanel (juce::String t, juce::Colour a, int cols) : title (std::move (t)), accent (a), columns (juce::jmax (1, cols))
{
    // A click on the panel takes the keyboard focus away from the last knob.
    setWantsKeyboardFocus (true);
}

void SectionPanel::add (std::unique_ptr<ParamControl> control, bool sharesPreviousCell)
{
    addAndMakeVisible (*control);
    if (sharesPreviousCell && ! cells.empty())
        cells.back().push_back (control.get());
    else
        cells.push_back ({ control.get() });
    controls.push_back (std::move (control));
}

void SectionPanel::addHeaderComponent (std::unique_ptr<juce::Component> component, int width)
{
    addAndMakeVisible (*component);
    headerComponents.push_back (std::move (component));
    headerWidths.push_back (width);
}

juce::String SectionPanel::titleFor (Section section)
{
    if (section == Section::perfControl) return "LFO 2 / Bend / Glide";
    if (section == Section::ddsMod)      return "Osc Modulation";
    if (section == Section::vcf)         return "Filter";
    if (section == Section::vca)         return "Amp";
    return sectionName (section);
}

void SectionPanel::paintFrame (juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour accent, const juce::String& title)
{
    auto r = bounds.toFloat().reduced (0.5f);
    const float corner = 6.0f;

    // Subtle elevation gradient for anodized chassis depth
    g.setGradientFill (juce::ColourGradient (kPanelTop, r.getX(), r.getY(),
                                             kPanel, r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);

    // Subtle header band tint
    {
        juce::Graphics::ScopedSaveState clipState (g);
        juce::Path clip;
        clip.addRoundedRectangle (r, corner);
        g.reduceClipRegion (clip);

        const auto headerBand = r.withHeight (23.0f);
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.09f), headerBand.getX(), headerBand.getY(),
                                                 juce::Colours::transparentBlack, headerBand.getX(), headerBand.getBottom(), false));
        g.fillRect (headerBand);

        // Luminous top accent rail with soft glow
        g.setColour (accent.withAlpha (0.20f));
        g.fillRect (r.withHeight (4.5f));
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.95f), r.getX(), r.getY(),
                                                 accent.withAlpha (0.55f), r.getRight(), r.getY(), false));
        g.fillRect (r.withHeight (2.0f));

        // Hairline header divider
        g.setColour (kOutline.withAlpha (0.45f));
        g.drawHorizontalLine (juce::roundToInt (r.getY() + 22.0f), r.getX() + 6.0f, r.getRight() - 6.0f);
    }

    // Crisp outer hairline border
    g.setColour (kOutline);
    g.drawRoundedRectangle (r, corner, 1.0f);

    // Section title with subtle accent pip
    auto titleArea = bounds.reduced (8, 3).removeFromTop (16);
    const auto pip = titleArea.removeFromLeft (3).toFloat().withSizeKeepingCentre (3.0f, 9.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (pip, 1.5f);
    titleArea.removeFromLeft (4);
    g.setColour (kText.withAlpha (0.94f));
    g.setFont (juce::Font (juce::FontOptions (11.5f)).boldened());
    g.drawText (title.toUpperCase(), titleArea, juce::Justification::centredLeft);
}

void SectionPanel::paint (juce::Graphics& g)
{
    paintFrame (g, getLocalBounds(), accent, title);
}

void SectionPanel::resized()
{
    auto area = getLocalBounds().reduced (4, 3);
    auto header = area.removeFromTop (kTitleHeight).withTrimmedTop (1).withTrimmedRight (4);
    for (size_t i = headerComponents.size(); i-- > 0;)
    {
        auto* chip = dynamic_cast<ModSourceChip*> (headerComponents[i].get());
        headerComponents[i]->setBounds (header.removeFromRight (chip != nullptr ? chip->getPreferredWidth() : headerWidths[i]));
        header.removeFromRight (3);
    }
    const int n = (int) cells.size();
    const int rows = juce::jmax (1, (n + columns - 1) / columns);
    const int cw = area.getWidth() / columns, rh = area.getHeight() / rows;
    for (int i = 0; i < n; ++i)
        for (auto* control : cells[(size_t) i])
            control->setBounds (area.getX() + (i % columns) * cw, area.getY() + (i / columns) * rh, cw, rh);
}
