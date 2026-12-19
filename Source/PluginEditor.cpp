#include "PluginEditor.h"

using namespace juce;
using namespace sfui;

namespace
{
// Moves `module` to position `toSlot`, shifting the modules in between by one place.
void moveInOrder (ShiftForgeProcessor::ChainOrder& o, int module, int toSlot)
{
    const int cur = (int) (std::find (o.begin(), o.end(), module) - o.begin());
    if (cur >= (int) o.size()) return;
    toSlot = jlimit (0, (int) o.size() - 1, toSlot);
    if (cur < toSlot) std::rotate (o.begin() + cur, o.begin() + cur + 1, o.begin() + toSlot + 1);
    else if (cur > toSlot) std::rotate (o.begin() + toSlot, o.begin() + cur, o.begin() + cur + 1);
}
}

//==============================================================================
// Control creation
//==============================================================================
Panel* MainPanel::makePanel (Component& parent)
{
    auto p = std::make_unique<Panel>();
    parent.addAndMakeVisible (*p);
    panels.push_back (std::move (p));
    return panels.back().get();
}

void MainPanel::registerCtl (Component& c, const String& id)
{
    byId[id] = &c;
    const int idx = processor.getParamIndex (id);
    jassert (idx >= 0);
    ctls.push_back ({ &c, idx });
    c.addMouseListener (this, true);           // right-click -> MIDI learn menu
}

void MainPanel::addKnob (Component& parent, const String& id, const String& text)
{
    auto k = std::make_unique<Knob>();
    const int idx = processor.getParamIndex (id);
    k->slider.paramIdx = idx;
    k->slider.acceptsMod = processor.isModTarget (idx);
    k->slider.onModDropped = [this, idx] (int src) { sourceDropped (src, idx); };
    k->slider.drawMods = [this, s = &k->slider] (Graphics& g, Point<float> c, float r, float a0, float a1) { drawKnobMods (*s, g, c, r, a0, a1); };
    k->slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (Slider::TextBoxBelow, false, 62, 14);
    k->slider.setColour (Slider::rotarySliderFillColourId, kAccent);
    k->slider.setColour (Slider::thumbColourId, kAccent);
    k->slider.setColour (Slider::textBoxTextColourId, kText);
    k->slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    k->label.setText (text, dontSendNotification);
    k->label.setJustificationType (Justification::centred);
    k->label.setColour (Label::textColourId, kText.withAlpha (0.75f));
    k->label.setFont (FontOptions (11.5f));
    k->label.setInterceptsMouseClicks (false, false);
    k->att = std::make_unique<SliderAtt> (processor.apvts, id, k->slider);
    parent.addAndMakeVisible (k->slider);
    parent.addAndMakeVisible (k->label);
    registerCtl (k->slider, id);
    knobById[id] = k.get();
    knobs.push_back (std::move (k));
}

void MainPanel::addCombo (Component& parent, const String& id)
{
    auto c = std::make_unique<Combo>();
    if (auto* choice = dynamic_cast<AudioParameterChoice*> (processor.apvts.getParameter (id)))
        c->box.addItemList (choice->choices, 1);
    c->box.setColour (ComboBox::backgroundColourId, kPanel.brighter (0.12f));
    c->box.setColour (ComboBox::textColourId, kText);
    c->box.setColour (ComboBox::outlineColourId, kAccent.withAlpha (0.35f));
    c->box.setColour (ComboBox::arrowColourId, kAccent);
    c->att = std::make_unique<ComboAtt> (processor.apvts, id, c->box);
    parent.addAndMakeVisible (c->box);
    registerCtl (c->box, id);
    combos.push_back (std::move (c));
}

void MainPanel::addToggle (Component& parent, const String& id, const String& text)
{
    auto t = std::make_unique<Toggle>();
    t->button.setButtonText (text);
    if (id == "bypass") t->button.onColour = kWarn;
    t->att = std::make_unique<ButtonAtt> (processor.apvts, id, t->button);
    parent.addAndMakeVisible (t->button);
    registerCtl (t->button, id);
    toggles.push_back (std::move (t));
}

void MainPanel::addBar (Component& parent, const String& id)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle (Slider::LinearBar);
    k->slider.setTextBoxStyle (Slider::TextBoxLeft, true, 60, 18);
    k->slider.setColour (Slider::trackColourId, kAccent.withAlpha (0.35f));
    k->slider.setColour (Slider::backgroundColourId, kInset);
    k->slider.setColour (Slider::textBoxTextColourId, kText);
    k->slider.setColour (Slider::textBoxOutlineColourId, kAccent.withAlpha (0.25f));
    k->att = std::make_unique<SliderAtt> (processor.apvts, id, k->slider);
    parent.addAndMakeVisible (k->slider);
    registerCtl (k->slider, id);
    knobs.push_back (std::move (k));          // (its label is never shown)
}

// Three routing slots for one modulation source: target menu, depth, polarity.
void MainPanel::addSlots (Component& parent, int src)
{
    for (int k = 1; k <= kSlotsPerSrc; ++k)
    {
        const String base = String (kSrcIds[src]), n = String (k);
        addCombo (parent, base + "T" + n);
        addBar   (parent, base + "D" + n);
        addCombo (parent, base + "P" + n);
    }
}

//==============================================================================
MainPanel::MainPanel (ShiftForgeProcessor& p) : processor (p)
{
    setLookAndFeel (&look);
    order = processor.getChainOrder();
    lastOrderVersion = processor.getOrderVersion();

    // ---------------------------------------------------------------- the five re-orderable modules
    const char* onIds[sf::kNumChain] = { "pitchOn", "formantOn", "freqOn", "echoOn", "filterOn" };
    for (int m = 0; m < sf::kNumChain; ++m)
    {
        auto* pn = makePanel (*this);
        modPanels[(size_t) m] = pn;
        const char* onId = onIds[m];
        pn->isOn   = [this, onId] { return raw (onId)->load() > 0.5f; };
        pn->isGrey = [this] { return bypassed; };
        pn->onLayout = [this, m] { layoutModule (m); };

        auto h = std::make_unique<DragHandle>();
        h->text = kModuleNames[m];
        h->setTooltip ("Click and hold the name, then drag left or right to change the processing order");
        h->onDown = [this, m] (const MouseEvent& e)
        {
            order = processor.getChainOrder();      // start from the processor's current order and layout
            layoutModules (false);
            dragModule = m;
            grabOffsetX = e.getEventRelativeTo (this).x - modPanels[(size_t) m]->getX();
            animator.cancelAnimation (modPanels[(size_t) m], false);
            modPanels[(size_t) m]->lifted = true;
            modPanels[(size_t) m]->toFront (false);
            modPanels[(size_t) m]->repaint();
        };
        h->onDrag = [this, m] (const MouseEvent& e)
        {
            if (dragModule != m) return;
            auto* panel = modPanels[(size_t) m];
            const int minX = kMargin, maxX = kMargin + (sf::kNumChain - 1) * (kModW + kModGap);
            panel->setTopLeftPosition (jlimit (minX, maxX, e.getEventRelativeTo (this).x - grabOffsetX), kRowY);
            const int newSlot = jlimit (0, sf::kNumChain - 1, (panel->getX() + kModW / 2 - kMargin) / (kModW + kModGap));
            const int cur = (int) (std::find (order.begin(), order.end(), m) - order.begin());
            if (newSlot != cur)
            {
                moveInOrder (order, m, newSlot);
                layoutModules (true);               // the other boxes slide out of the way
            }
        };
        h->onUp = [this, m] (const MouseEvent&)
        {
            if (dragModule != m) return;
            dragModule = -1;
            modPanels[(size_t) m]->lifted = false;
            layoutModules (true);
            processor.setChainOrder (order);
            lastOrderVersion = processor.getOrderVersion();
        };
        pn->addAndMakeVisible (*h);
        modHandles[(size_t) m] = h.get();
        handles.push_back (std::move (h));

        addToggle (*pn, onId, "On");

        auto lk = std::make_unique<LockButton>();
        lk->setToggleState (processor.isLocked (m), dontSendNotification);
        lk->setTooltip ("Lock: the RANDOMISE button leaves this module alone");
        lk->onClick = [this, m] { processor.setLocked (m, lockButtons[(size_t) m]->getToggleState()); };
        pn->addAndMakeVisible (*lk);
        lockButtons[(size_t) m] = std::move (lk);
    }

    // controls of each module
    {
        auto& pitch = *modPanels[sf::ModPitch];
        addKnob (pitch, "semis", "Pitch"); addKnob (pitch, "cents", "Fine"); addKnob (pitch, "grainMs", "Grain"); addKnob (pitch, "pitchMix", "Mix");

        auto& formant = *modPanels[sf::ModFormant];
        profileButton = std::make_unique<ProfileButton> (*processor.apvts.getParameter ("charProfile"));
        profileButton->setTooltip ("Character profile (48): click to choose, or use the mouse wheel");
        formant.addAndMakeVisible (*profileButton);
        registerCtl (*profileButton, "charProfile");
        addKnob (formant, "formantShift", "Shift"); addKnob (formant, "charAmount", "Character"); addKnob (formant, "grit", "Grit"); addKnob (formant, "formantMix", "Mix");

        auto& freq = *modPanels[sf::ModFreq];
        addKnob (freq, "freqHz", "Shift"); addKnob (freq, "spread", "Spread"); addKnob (freq, "freqMix", "Mix");

        auto& delay = *modPanels[sf::ModDelay];
        addCombo (delay, "delayMode"); addCombo (delay, "delayDiv");
        addKnob (delay, "delayMs", "Time"); addKnob (delay, "feedback", "Feedback"); addKnob (delay, "echo", "Mix");

        auto& filter = *modPanels[sf::ModFilter];
        addCombo (filter, "lowCutSlope"); addCombo (filter, "highCutSlope");
        addKnob (filter, "lowCutHz", "Low Cut"); addKnob (filter, "highCutHz", "High Cut"); addKnob (filter, "filterMix", "Mix");
    }

    // ---------------------------------------------------------------- output (always last)
    outPanel = makePanel (*this);
    outPanel->title = "OUTPUT";
    outPanel->drawTitle = true;
    outPanel->onLayout = [this] { layoutOutput(); };
    addToggle (*outPanel, "bypass", "BYPASS");
    addKnob (*outPanel, "outDb", "Gain"); addKnob (*outPanel, "width", "Width"); addKnob (*outPanel, "mix", "Mix");

    // ---------------------------------------------------------------- modulation sources
    const char* srcOnIds[kNumSrc]  = { "lfo1On", "lfo2On", "lfo3On", "envOn", "curveOn" };
    const char* srcTitles[kNumSrc] = { "LFO 1", "LFO 2", "LFO 3", "ENVELOPE", "CURVE" };
    for (int s = 0; s < kNumSrc; ++s)
    {
        auto* pn = makePanel (*this);
        srcPanels[(size_t) s] = pn;
        const char* onId = srcOnIds[s];
        pn->isOn   = [this, onId] { return raw (onId)->load() > 0.5f; };
        pn->isGrey = [this] { return bypassed; };
        pn->onLayout = [this, s] { layoutSource (s); };

        auto h = std::make_unique<DragHandle>();
        h->chip = true;
        h->colour = kSrcColours[s];
        h->text = srcTitles[s];
        h->setTooltip ("Drag this onto any knob to modulate it. The ring on the knob shows the range and the live movement.");
        h->onDrag = [this, s, hp = h.get()] (const MouseEvent& e)
        {
            if (e.getDistanceFromDragStart() > 5 && ! isDragAndDropActive())
                startDragging ("sfsrc:" + String (s), hp, ScaledImage (makeChipImage (s), 2.0));
        };
        pn->addAndMakeVisible (*h);
        srcHandles[(size_t) s] = h.get();
        handles.push_back (std::move (h));
        addToggle (*pn, onId, "On");
    }

    addKnob (*srcPanels[0], "lfo1Rate", "Rate"); addKnob (*srcPanels[0], "lfo1ToPitch", "> Pitch"); addKnob (*srcPanels[0], "lfo1ToFreq", "> Freq");
    addKnob (*srcPanels[1], "lfo2Rate", "Rate"); addKnob (*srcPanels[1], "lfo2ToPitch", "> Pitch"); addKnob (*srcPanels[1], "lfo2ToFreq", "> Freq");
    addKnob (*srcPanels[2], "lfo3Rate", "Rate"); addKnob (*srcPanels[2], "lfo3Delay", "Delay");
    addCombo (*srcPanels[0], "lfo1Shape"); addCombo (*srcPanels[1], "lfo2Shape"); addCombo (*srcPanels[2], "lfo3Shape");
    addKnob (*srcPanels[3], "envAttack", "Attack"); addKnob (*srcPanels[3], "envRelease", "Release"); addKnob (*srcPanels[3], "envSens", "Sensitivity");
    addKnob (*srcPanels[3], "envToPitch", "> Pitch"); addKnob (*srcPanels[3], "envToFreq", "> Freq");
    addCombo (*srcPanels[4], "curveMode");
    addKnob (*srcPanels[4], "curveTime", "Time"); addKnob (*srcPanels[4], "curveThresh", "Trigger Level");
    addKnob (*srcPanels[4], "curveToPitch", "> Pitch"); addKnob (*srcPanels[4], "curveToFreq", "> Freq"); addKnob (*srcPanels[4], "curveToFormant", "> Formant");
    for (int s = 0; s < kNumSrc; ++s) addSlots (*srcPanels[(size_t) s], s);

    auto rawp = [this] (const char* id) { return processor.apvts.getRawParameterValue (id); };
    const auto& d = processor.getDisplay();
    lfo1View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) rawp ("lfo1Shape")->load(); }, [&d] { return d.lfo1.load(); }, [&d] { return d.lfo1Phase.load(); }, nullptr });
    lfo2View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) rawp ("lfo2Shape")->load(); }, [&d] { return d.lfo2.load(); }, [&d] { return d.lfo2Phase.load(); }, nullptr });
    lfo3View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) rawp ("lfo3Shape")->load(); },
        [this] { return processor.lfo3Value.load(); }, [this] { return processor.lfo3Phase.load(); }, nullptr });
    envView = std::make_unique<ModView> (ModView::Kind::Env, ModView::Source { nullptr, [&d] { return d.env.load(); }, nullptr, nullptr });
    srcPanels[0]->addAndMakeVisible (*lfo1View); srcPanels[1]->addAndMakeVisible (*lfo2View);
    srcPanels[2]->addAndMakeVisible (*lfo3View); srcPanels[3]->addAndMakeVisible (*envView);

    curveEditor = std::make_unique<CurveEditor> (processor.curveTable, [&d] { return d.curvePos.load(); }, [this] { processor.curveEdited(); });
    srcPanels[4]->addAndMakeVisible (*curveEditor);
    shapesButton.onClick = [this] { curveEditor->showMenu(); };
    srcPanels[4]->addAndMakeVisible (shapesButton);

    // ---------------------------------------------------------------- header: presets (factory + user), save, UI scale, randomiser
    rebuildPresetMenu();
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id >= 1000) { if (id - 1000 < userPresetFiles.size()) processor.loadUserPreset (userPresetFiles[id - 1000]); }
        else if (id >= 1) processor.setCurrentProgram (id - 1);
    };
    saveButton.onClick   = [this] { showSaveDialog(); };
    folderButton.onClick = [this] { auto dir = processor.getUserPresetDir(); dir.createDirectory(); dir.revealToUser(); };
    addAndMakeVisible (saveButton);
    addAndMakeVisible (folderButton);

    randomButton.setColour (TextButton::buttonColourId, kAccent.withAlpha (0.2f));
    randomButton.setColour (TextButton::textColourOffId, kAccent);
    randomButton.setTooltip ("Randomise every module that is not locked (the output section is never touched)");
    randomButton.onClick = [this] { processor.randomise(); };
    addAndMakeVisible (randomButton);
    shuffleToggle.setButtonText ("Shuffle order");
    shuffleToggle.setToggleState (processor.shuffleOrderOnRandom.load(), dontSendNotification);
    shuffleToggle.setTooltip ("When on, RANDOMISE also shuffles the order of the unlocked modules");
    shuffleToggle.onClick = [this] { processor.shuffleOrderOnRandom.store (shuffleToggle.getToggleState()); };
    addAndMakeVisible (shuffleToggle);
    statusLabel.setColour (Label::textColourId, kWarn);
    statusLabel.setFont (FontOptions (12.0f));
    statusLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (statusLabel);

    for (int i = 0; i < 5; ++i) scaleBox.addItem (String (100 + 25 * i) + "%", i + 1);
    scaleBox.onChange = [this] { if (onScale) onScale (1.0f + 0.25f * (float) (scaleBox.getSelectedId() - 1)); };
    for (auto* b : { &presetBox, &scaleBox })
    {
        b->setColour (ComboBox::backgroundColourId, kPanel.brighter (0.12f));
        b->setColour (ComboBox::textColourId, kText);
        b->setColour (ComboBox::outlineColourId, kAccent.withAlpha (0.35f));
        b->setColour (ComboBox::arrowColourId, kAccent);
        addAndMakeVisible (b);
    }
    for (auto* l : { &presetLabel, &scaleLabel }) { l->setColour (Label::textColourId, kText); addAndMakeVisible (l); }

    setSize (kBaseW, kBaseH);
    layoutModules (false);
    startTimerHz (30);
}

void MainPanel::rebuildPresetMenu()
{
    presetBox.clear (dontSendNotification);
    presetBox.addSectionHeading ("Factory");
    for (int i = 0; i < processor.getNumPrograms(); ++i) presetBox.addItem (processor.getProgramName (i), i + 1);
    userPresetFiles = processor.getUserPresetFiles();
    if (! userPresetFiles.isEmpty())
    {
        presetBox.addSeparator();
        presetBox.addSectionHeading ("User");
        for (int i = 0; i < userPresetFiles.size(); ++i) presetBox.addItem (userPresetFiles[i].getFileNameWithoutExtension(), 1000 + i);
    }
    presetBox.setText (processor.presetName, dontSendNotification);
    lastPresetName = processor.presetName;
}

void MainPanel::showSaveDialog()
{
    auto* w = new AlertWindow ("Save preset", "Name for your preset (an existing name is overwritten):", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", processor.presetName == "Init" || processor.presetName == "Random" ? String ("My Preset") : processor.presetName);
    w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<MainPanel> safe (this);
    w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int result)
    {
        if (safe == nullptr || result != 1) return;
        if (safe->processor.saveUserPreset (w->getTextEditorContents ("name"))) safe->rebuildPresetMenu();
        else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save failed", "The preset file could not be written.");
    }), true);
}

void MainPanel::setScaleDisplay (float s)
{
    const int step = roundToInt ((s - 1.0f) / 0.25f);
    if (std::abs (s - (1.0f + 0.25f * (float) step)) < 0.01f && step >= 0 && step < 5) scaleBox.setSelectedId (step + 1, dontSendNotification);
    else scaleBox.setText (String (roundToInt (s * 100.0f)) + "%", dontSendNotification);
}

void MainPanel::say (const String& message)
{
    statusLabel.setText (message, dontSendNotification);
    statusTicks = 120;
}

//==============================================================================
// Module order (drag by the name) and modulation drag & drop
//==============================================================================
void MainPanel::layoutModules (bool animate)
{
    for (int slot = 0; slot < sf::kNumChain; ++slot)
    {
        const int m = order[(size_t) slot];
        auto* pn = modPanels[(size_t) m];
        if (pn->chainIndex != slot + 1) { pn->chainIndex = slot + 1; pn->repaint(); }
        if (m == dragModule) continue;
        const auto target = slotRect (slot);
        if (animate && pn->getWidth() > 0 && pn->getBounds() != target)
            animator.animateComponent (pn, target, 1.0f, 140, false, 1.0, 1.0);
        else
        {
            animator.cancelAnimation (pn, false);
            pn->setBounds (target);
        }
    }
}

void MainPanel::moveModule (int module, int toSlot)
{
    toSlot = jlimit (0, sf::kNumChain - 1, toSlot);
    order = processor.getChainOrder();
    moveInOrder (order, module, toSlot);
    layoutModules (false);
    processor.setChainOrder (order);
    lastOrderVersion = processor.getOrderVersion();
}

bool MainPanel::dropSource (int src, const String& paramId)
{
    const int idx = processor.getParamIndex (paramId);
    sourceDropped (src, idx);
    return idx >= 0 && processor.isModTarget (idx);
}

void MainPanel::sourceDropped (int src, int paramIdx)
{
    const int slot = processor.assignModulation (src, paramIdx);
    if (slot >= 0)
        say (String (kSrcNames[src]) + "  >  " + kParamInfo[paramIdx].targetLabel + "   (slot " + String (slot + 1) + ")");
    else if (! processor.isModTarget (paramIdx))
        say ("This control cannot be modulated");
    else
        say (String (kSrcNames[src]) + " has no free slot: set one of its targets to None first");
}

Image MainPanel::makeChipImage (int src) const
{
    Image img (Image::ARGB, 2 * 92, 2 * 24, true);
    Graphics g (img);
    g.addTransform (AffineTransform::scale (2.0f));
    const auto r = Rectangle<float> (0.5f, 0.5f, 91.0f, 23.0f);
    g.setColour (kBg.withAlpha (0.9f));
    g.fillRoundedRectangle (r, 11.5f);
    g.setColour (kSrcColours[src].withAlpha (0.35f));
    g.fillRoundedRectangle (r, 11.5f);
    g.setColour (kSrcColours[src]);
    g.drawRoundedRectangle (r, 11.5f, 1.5f);
    g.setFont (FontOptions (12.0f, Font::bold));
    g.drawText (kSrcNames[src], r, Justification::centred);
    return img;
}

void MainPanel::dragOperationStarted (const DragAndDropTarget::SourceDetails& d)
{
    dragSrc = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue();
    for (auto& k : knobs) k->slider.repaint();
}

void MainPanel::dragOperationEnded (const DragAndDropTarget::SourceDetails&)
{
    dragSrc = -1;
    for (auto& k : knobs) k->slider.repaint();
}

// Rings around a knob: for each active source a coloured arc showing how far (and in which direction) it can move the
// value, and a dot showing where the modulated value is right now. While a source is being dragged, valid knobs glow.
void MainPanel::drawKnobMods (ModSlider& ms, Graphics& g, Point<float> c, float r, float a0, float a1)
{
    if (ms.paramIdx < 0) return;
    const auto routes = processor.getRoutes (ms.paramIdx);

    if (dragSrc >= 0 && ms.acceptsMod)
    {
        g.setColour (kSrcColours[dragSrc].withAlpha (ms.dragOver ? 0.95f : 0.45f));
        g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, ms.dragOver ? 2.6f : 1.4f);
    }

    const float norm = (float) ms.valueToProportionOfLength (ms.getValue());
    int lane = 0;
    for (const auto& rt : routes)
    {
        const float rr = r - 2.5f * (float) std::min (lane, 2);
        ++lane;
        const auto col = kSrcColours[rt.src];
        const float n0 = jlimit (0.0f, 1.0f, norm + rt.lo), n1 = jlimit (0.0f, 1.0f, norm + rt.hi);
        if (n1 - n0 > 0.002f)
        {
            Path arc;
            arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, a0 + n0 * (a1 - a0), a0 + n1 * (a1 - a0), true);
            g.setColour (col.withAlpha (0.6f));
            g.strokePath (arc, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::butt));
        }
        const float nl = jlimit (0.0f, 1.0f, norm + rt.live);
        const float ang = a0 + nl * (a1 - a0);
        const float px = c.x + rr * std::sin (ang), py = c.y - rr * std::cos (ang);
        g.setColour (Colours::white.withAlpha (0.9f));
        g.fillEllipse (px - 3.4f, py - 3.4f, 6.8f, 6.8f);
        g.setColour (col);
        g.fillEllipse (px - 2.4f, py - 2.4f, 4.8f, 4.8f);
    }
}

//==============================================================================
// MIDI learn + modulation menu
//==============================================================================
void MainPanel::mouseDown (const MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    for (auto& c : ctls)
        if (e.eventComponent == c.comp || c.comp->isParentOf (e.eventComponent)) { showLearnMenu (c); return; }
}

void MainPanel::showLearnMenu (const Ctl& c)
{
    const int cc = processor.getCcForParam (c.paramIdx);
    const bool learning = processor.getLearnIndex() == c.paramIdx;

    PopupMenu m;
    m.addItem (1, learning ? "Cancel MIDI Learn" : "MIDI Learn  (then move a knob/fader on your controller)");
    if (cc >= 0) m.addItem (2, "Clear MIDI Mapping  (currently CC " + String (cc) + ")");
    else         m.addItem (3, "No MIDI mapping", false, false);

    if (processor.isModTarget (c.paramIdx))
    {
        m.addSeparator();
        PopupMenu add;
        for (int s = 0; s < kNumSrc; ++s) add.addItem (10 + s, kSrcNames[s]);
        m.addSubMenu ("Modulate with", add);
        for (const auto& rt : processor.getRoutes (c.paramIdx))
            if (rt.viaSlot) m.addItem (20 + rt.src, "Remove " + String (kSrcNames[rt.src]) + " modulation");
    }

    Component::SafePointer<MainPanel> safe (this);
    const int idx = c.paramIdx;
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (c.comp), [safe, idx, learning] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) { if (learning) safe->processor.cancelLearn(); else safe->processor.startLearn (idx); }
        else if (r == 2) safe->processor.clearMapping (idx);
        else if (r >= 10 && r < 15) safe->sourceDropped (r - 10, idx);
        else if (r >= 20 && r < 25) safe->processor.removeModulation (r - 20, idx);
        safe->repaint();
    });
}

void MainPanel::timerCallback()
{
    for (auto* v : { lfo1View.get(), lfo2View.get(), lfo3View.get(), envView.get() }) v->tick();
    curveEditor->repaint();

    // bypass: every module goes grey and its On switch is shown disengaged (the real settings are untouched)
    const bool byp = raw ("bypass")->load() > 0.5f;
    if (byp != bypassed)
    {
        bypassed = byp;
        for (auto& t : toggles)
            if (&t->button != byId.at ("bypass")) { t->button.shownOff = bypassed; t->button.repaint(); }
        for (auto& p : panels) p->repaint();
    }

    unsigned onMask = 0;
    for (size_t i = 0; i < panels.size(); ++i)
        if (panels[i]->isOn && panels[i]->isOn()) onMask |= 1u << i;
    if (onMask != lastOnMask) { lastOnMask = onMask; for (auto& p : panels) p->repaint(); }

    // knobs with a modulation ring animate
    for (auto& k : knobs)
        if (k->slider.acceptsMod && ! processor.getRoutes (k->slider.paramIdx).empty()) k->slider.repaint();

    // chain order changed from outside (preset, host state, randomiser)
    if (dragModule < 0 && processor.getOrderVersion() != lastOrderVersion)
    {
        lastOrderVersion = processor.getOrderVersion();
        order = processor.getChainOrder();
        layoutModules (true);
    }
    for (int m = 0; m < sf::kNumChain; ++m)
        if (lockButtons[(size_t) m]->getToggleState() != processor.isLocked (m))
            lockButtons[(size_t) m]->setToggleState (processor.isLocked (m), dontSendNotification);
    if (shuffleToggle.getToggleState() != processor.shuffleOrderOnRandom.load())
        shuffleToggle.setToggleState (processor.shuffleOrderOnRandom.load(), dontSendNotification);

    // delay: the millisecond knob applies in Msec mode, the note value in the three tempo modes
    const int dm = roundToInt (raw ("delayMode")->load());
    if (dm != lastDelayMode)
    {
        lastDelayMode = dm;
        at ("delayMs").setEnabled (dm == 0);
        at ("delayDiv").setEnabled (dm != 0);
    }

    if (processor.presetName != lastPresetName) { lastPresetName = processor.presetName; presetBox.setText (lastPresetName, dontSendNotification); }
    if (statusTicks > 0 && --statusTicks == 0) statusLabel.setText ({}, dontSendNotification);

    if (processor.getMapVersion() != lastMapVersion || processor.getLearnIndex() != lastLearn)
    {
        lastMapVersion = processor.getMapVersion();
        lastLearn = processor.getLearnIndex();
        repaint();
    }
}

//==============================================================================
// Drawing and layout
//==============================================================================
void MainPanel::paint (Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kAccent);
    g.setFont (FontOptions (22.0f, Font::bold));
    g.drawText ("SHIFTFORGE", 20, 12, 170, 30, Justification::centredLeft);
    g.setColour (kText.withAlpha (0.4f));
    g.setFont (FontOptions (11.0f));
    g.drawText ("v0.3", 148, 20, 40, 16, Justification::centredLeft);

    // signal-flow arrows between the module boxes (and into the output)
    g.setColour (kAccent.withAlpha (0.55f));
    for (int i = 0; i < sf::kNumChain; ++i)
    {
        const float cx = (float) (kMargin + i * (kModW + kModGap) + kModW) + (float) kModGap * 0.5f, cy = (float) kRowY + (float) kModH * 0.5f;
        Path tri;
        tri.addTriangle (cx - 3.0f, cy - 6.0f, cx - 3.0f, cy + 6.0f, cx + 4.0f, cy);
        g.fillPath (tri);
    }
}

void MainPanel::paintOverChildren (Graphics& g)
{
    for (auto& c : ctls)
    {
        const auto b = getLocalArea (c.comp->getParentComponent(), c.comp->getBounds());
        if (processor.getLearnIndex() == c.paramIdx)
        {
            g.setColour (Colours::red.withAlpha (0.9f));
            g.drawRoundedRectangle (b.expanded (3).toFloat(), 6.0f, 2.0f);
            g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("LEARN", b.getX(), b.getY() - 14, b.getWidth(), 12, Justification::centredRight);
        }
        else if (const int cc = processor.getCcForParam (c.paramIdx); cc >= 0)
        {
            g.setColour (kWarn);
            g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("CC" + String (cc), b.getX(), b.getY() - 14, b.getWidth(), 12, Justification::centredRight);
        }
    }
}

void MainPanel::placeKnobs (Rectangle<int> r, std::initializer_list<const char*> ids, int cols, int cellW)
{
    if (cols <= 0) cols = (int) ids.size();
    const int cell = cellW > 0 ? cellW : r.getWidth() / cols;
    const int x0 = cellW > 0 ? r.getX() + (r.getWidth() - cell * (int) ids.size()) / 2 : r.getX();
    int i = 0;
    for (auto* id : ids)
    {
        const auto c = Rectangle<int> (x0 + i * cell, r.getY(), cell, r.getHeight());
        auto* k = knobById.at (id);
        k->slider.setBounds (c.withTrimmedTop (14).reduced (1, 0));
        k->label.setBounds (c.getX(), c.getY(), c.getWidth(), 14);
        ++i;
    }
}

// Slot rows: [target menu][depth][polarity] x 3, with a caption row on top.
void MainPanel::placeSlots (Rectangle<int> r, int src, Panel& panel)
{
    auto caption = r.removeFromTop (14);
    const int tgtW = 142, polW = 80, sp = 4;
    panel.hasSlots = true;
    panel.capTarget   = caption.removeFromLeft (tgtW);
    panel.capPolarity = caption.removeFromRight (polW);
    panel.capDepth    = caption.reduced (sp, 0);
    for (int k = 1; k <= kSlotsPerSrc; ++k)
    {
        auto row = r.removeFromTop (28).reduced (0, 2);
        const String id = String (kSrcIds[src]), n = String (k);
        at (id + "T" + n).setBounds (row.removeFromLeft (tgtW));
        at (id + "P" + n).setBounds (row.removeFromRight (polW));
        at (id + "D" + n).setBounds (row.reduced (sp, 0));
    }
}

void MainPanel::layoutModule (int m)
{
    auto* pn = modPanels[(size_t) m];
    const char* onIds[sf::kNumChain] = { "pitchOn", "formantOn", "freqOn", "echoOn", "filterOn" };
    auto r = pn->getLocalBounds().reduced (8, 6);
    auto head = r.removeFromTop (24);
    lockButtons[(size_t) m]->setBounds (head.removeFromRight (24)); head.removeFromRight (4);
    at (onIds[m]).setBounds (head.removeFromRight (44)); head.removeFromRight (4);
    modHandles[(size_t) m]->setBounds (head.withTrimmedLeft (22));
    r.removeFromTop (6);
    auto knobArea = r.removeFromBottom (88);
    auto sel = r.removeFromTop (26);
    const int half = sel.getWidth() / 2;

    switch (m)
    {
        case sf::ModPitch:   placeKnobs (knobArea, { "semis", "cents", "grainMs", "pitchMix" }); break;
        case sf::ModFormant: profileButton->setBounds (sel);
                             placeKnobs (knobArea, { "formantShift", "charAmount", "grit", "formantMix" }); break;
        case sf::ModFreq:    placeKnobs (knobArea, { "freqHz", "spread", "freqMix" }); break;
        case sf::ModDelay:   at ("delayMode").setBounds (sel.removeFromLeft (half - 2)); sel.removeFromLeft (4); at ("delayDiv").setBounds (sel);
                             placeKnobs (knobArea, { "delayMs", "feedback", "echo" }); break;
        case sf::ModFilter:  at ("lowCutSlope").setBounds (sel.removeFromLeft (half - 2)); sel.removeFromLeft (4); at ("highCutSlope").setBounds (sel);
                             placeKnobs (knobArea, { "lowCutHz", "highCutHz", "filterMix" }); break;
        default: break;
    }
}

void MainPanel::layoutOutput()
{
    auto r = outPanel->getLocalBounds().reduced (8, 6);
    r.removeFromTop (24);
    r.removeFromTop (6);
    auto knobArea = r.removeFromBottom (88);
    at ("bypass").setBounds (r.removeFromTop (26));
    placeKnobs (knobArea, { "outDb", "width", "mix" });
}

void MainPanel::layoutSource (int s)
{
    auto* pn = srcPanels[(size_t) s];
    const char* onIds[kNumSrc] = { "lfo1On", "lfo2On", "lfo3On", "envOn", "curveOn" };
    auto r = pn->getLocalBounds().reduced (8, 6);
    auto head = r.removeFromTop (24);
    srcHandles[(size_t) s]->setBounds (head.removeFromLeft (s == 3 ? 112 : 86)); head.removeFromLeft (8);
    at (onIds[s]).setBounds (head.removeFromLeft (46));
    r.removeFromTop (4);

    if (s < 4)
    {
        ModView* views[] = { lfo1View.get(), lfo2View.get(), lfo3View.get(), envView.get() };
        views[s]->setBounds (r.removeFromTop (s == 3 ? 82 : 52)); r.removeFromTop (4);
        if (s < 3) { at (String ("lfo") + String (s + 1) + "Shape").setBounds (r.removeFromTop (26)); r.removeFromTop (4); }
        placeSlots (r.removeFromBottom (98), s, *pn);
        switch (s)
        {
            case 0:  placeKnobs (r, { "lfo1Rate", "lfo1ToPitch", "lfo1ToFreq" }); break;
            case 1:  placeKnobs (r, { "lfo2Rate", "lfo2ToPitch", "lfo2ToFreq" }); break;
            case 2:  placeKnobs (r, { "lfo3Rate", "lfo3Delay" }, 3); break;
            default: placeKnobs (r, { "envAttack", "envRelease", "envSens", "envToPitch", "envToFreq" }); break;
        }
    }
    else
    {
        curveEditor->setBounds (r.removeFromLeft (560)); r.removeFromLeft (14);
        auto controls = r.removeFromLeft (380); r.removeFromLeft (14);
        auto strip = controls.removeFromTop (28);
        at ("curveMode").setBounds (strip.removeFromLeft (200));
        shapesButton.setBounds (strip.removeFromLeft (96).withTrimmedLeft (8));
        controls.removeFromTop (6);
        auto rowA = controls.removeFromTop (controls.getHeight() / 2);
        placeKnobs (rowA, { "curveTime", "curveThresh", "curveToPitch" });
        placeKnobs (controls, { "curveToFreq", "curveToFormant" }, 3);
        placeSlots (r.removeFromTop (98), 4, *pn);
    }
}

void MainPanel::resized()
{
    auto area = getLocalBounds().reduced (kMargin);
    auto header = area.removeFromTop (34);
    presetBox.setBounds (header.removeFromRight (230).reduced (0, 4));
    folderButton.setBounds (header.removeFromRight (64).reduced (2, 4));
    saveButton.setBounds (header.removeFromRight (64).reduced (2, 4));
    presetLabel.setBounds (header.removeFromRight (50));
    header.removeFromRight (16);
    scaleBox.setBounds (header.removeFromRight (84).reduced (0, 4));
    scaleLabel.setBounds (header.removeFromRight (44));
    header.removeFromLeft (180);
    randomButton.setBounds (header.removeFromLeft (118).reduced (0, 4));
    header.removeFromLeft (8);
    shuffleToggle.setBounds (header.removeFromLeft (104).reduced (0, 6));
    header.removeFromLeft (12);
    statusLabel.setBounds (header.removeFromLeft (440));

    layoutModules (false);
    outPanel->setBounds (kMargin + sf::kNumChain * (kModW + kModGap), kRowY, kOutW, kModH);

    const int gap = 10, row2Y = kRowY + kModH + gap, row2H = 340, row3Y = row2Y + row2H + gap;
    const int usable = getWidth() - 2 * kMargin - 3 * gap;
    int x = kMargin;
    const int weights[4] = { 4, 4, 4, 5 };
    for (int i = 0; i < 4; ++i)
    {
        const int w = usable * weights[i] / 17;
        srcPanels[(size_t) i]->setBounds (x, row2Y, w, row2H);
        x += w + gap;
    }
    srcPanels[4]->setBounds (kMargin, row3Y, getWidth() - 2 * kMargin, getHeight() - kMargin - row3Y);
}

//==============================================================================
ShiftForgeEditor::ShiftForgeEditor (ShiftForgeProcessor& p) : AudioProcessorEditor (&p), processor (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.onScale = [this] (float s) { setSize (roundToInt ((float) MainPanel::kBaseW * s), roundToInt ((float) MainPanel::kBaseH * s)); };

    setResizable (true, true);
    setResizeLimits (MainPanel::kBaseW, MainPanel::kBaseH, MainPanel::kBaseW * 2, MainPanel::kBaseH * 2);
    getConstrainer()->setFixedAspectRatio ((double) MainPanel::kBaseW / (double) MainPanel::kBaseH);

    const float s = jlimit (1.0f, 2.0f, processor.uiScale);
    setSize (roundToInt ((float) MainPanel::kBaseW * s), roundToInt ((float) MainPanel::kBaseH * s));
}

void ShiftForgeEditor::paint (Graphics& g) { g.fillAll (kBg); }

void ShiftForgeEditor::resized()
{
    const float s = (float) getWidth() / (float) MainPanel::kBaseW;
    panel.setTransform (AffineTransform::scale (s));
    panel.setBounds (0, 0, MainPanel::kBaseW, MainPanel::kBaseH);
    processor.uiScale = s;
    panel.setScaleDisplay (s);
}
