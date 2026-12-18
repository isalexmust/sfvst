#include "PluginEditor.h"

using namespace juce;
using namespace sfui;

//==============================================================================
// Control creation
//==============================================================================
void MainPanel::registerCtl (Component& c, const String& id)
{
    byId[id] = &c;
    const int idx = processor.getParamIndex (id);
    jassert (idx >= 0);
    ctls.push_back ({ &c, idx });
    c.addMouseListener (this, true);           // right-click -> MIDI learn menu
}

void MainPanel::addKnob (const String& id, const String& text)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (Slider::TextBoxBelow, false, 62, 14);
    k->slider.setColour (Slider::rotarySliderFillColourId, kAccent);
    k->slider.setColour (Slider::thumbColourId, kAccent);
    k->slider.setColour (Slider::textBoxTextColourId, kText);
    k->slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    k->label.setText (text, dontSendNotification);
    k->label.setJustificationType (Justification::centred);
    k->label.setColour (Label::textColourId, kText.withAlpha (0.75f));
    k->label.setFont (FontOptions (12.0f));
    k->label.setInterceptsMouseClicks (false, false);
    k->att = std::make_unique<SliderAtt> (processor.apvts, id, k->slider);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    registerCtl (k->slider, id);
    knobs.push_back (std::move (k));
}

void MainPanel::addCombo (const String& id)
{
    auto c = std::make_unique<Combo>();
    if (auto* choice = dynamic_cast<AudioParameterChoice*> (processor.apvts.getParameter (id)))
        c->box.addItemList (choice->choices, 1);
    c->box.setColour (ComboBox::backgroundColourId, kPanel.brighter (0.12f));
    c->box.setColour (ComboBox::textColourId, kText);
    c->box.setColour (ComboBox::outlineColourId, kAccent.withAlpha (0.35f));
    c->box.setColour (ComboBox::arrowColourId, kAccent);
    c->att = std::make_unique<ComboAtt> (processor.apvts, id, c->box);
    addAndMakeVisible (c->box);
    registerCtl (c->box, id);
    combos.push_back (std::move (c));
}

void MainPanel::addToggle (const String& id, const String& text)
{
    auto t = std::make_unique<Toggle>();
    t->button.setButtonText (text);
    t->button.setColour (ToggleButton::textColourId, kText);
    t->button.setColour (ToggleButton::tickColourId, kAccent);
    t->att = std::make_unique<ButtonAtt> (processor.apvts, id, t->button);
    addAndMakeVisible (t->button);
    registerCtl (t->button, id);
    toggles.push_back (std::move (t));
}

void MainPanel::addBar (const String& id)
{
    auto k = std::make_unique<Knob>();
    k->slider.setSliderStyle (Slider::LinearBar);
    k->slider.setTextBoxStyle (Slider::TextBoxLeft, true, 60, 18);
    k->slider.setColour (Slider::trackColourId, kAccent.withAlpha (0.35f));
    k->slider.setColour (Slider::backgroundColourId, kInset);
    k->slider.setColour (Slider::textBoxTextColourId, kText);
    k->slider.setColour (Slider::textBoxOutlineColourId, kAccent.withAlpha (0.25f));
    k->att = std::make_unique<SliderAtt> (processor.apvts, id, k->slider);
    addAndMakeVisible (k->slider);
    registerCtl (k->slider, id);
    knobs.push_back (std::move (k));          // (its label is never shown)
}

// Three routing slots for one modulation source: target menu, depth, polarity.
void MainPanel::addSlots (int src)
{
    for (int k = 1; k <= kSlotsPerSrc; ++k)
    {
        const String base = String (kSrcIds[src]), n = String (k);
        addCombo (base + "T" + n);
        addBar   (base + "D" + n);
        addCombo (base + "P" + n);
    }
}

//==============================================================================
MainPanel::MainPanel (ShiftForgeProcessor& p) : processor (p)
{
    // Row 1
    addToggle ("pitchOn", "On");   addKnob ("semis", "Pitch"); addKnob ("cents", "Fine"); addKnob ("grainMs", "Grain");
    addToggle ("formantOn", "On"); addKnob ("formantShift", "Shift"); addKnob ("formantDetail", "Detail");
    addToggle ("freqOn", "On");    addKnob ("freqHz", "Shift"); addKnob ("spread", "Stereo Spread");
    addToggle ("echoOn", "On");    addKnob ("delayMs", "Time"); addKnob ("feedback", "Feedback"); addKnob ("echo", "Mix");
    addKnob ("mix", "Mix"); addKnob ("width", "Width"); addKnob ("outDb", "Output");

    // Row 2: modulation sources, each with an on/off switch and a 3-slot routing matrix
    addToggle ("lfo1On", "On"); addCombo ("lfo1Shape"); addKnob ("lfo1Rate", "Rate"); addKnob ("lfo1ToPitch", "> Pitch"); addKnob ("lfo1ToFreq", "> Freq");
    addToggle ("lfo2On", "On"); addCombo ("lfo2Shape"); addKnob ("lfo2Rate", "Rate"); addKnob ("lfo2ToPitch", "> Pitch"); addKnob ("lfo2ToFreq", "> Freq");
    addToggle ("lfo3On", "On"); addCombo ("lfo3Shape"); addKnob ("lfo3Rate", "Rate");
    addToggle ("envOn", "On");
    addKnob ("envAttack", "Attack"); addKnob ("envRelease", "Release"); addKnob ("envSens", "Sensitivity");
    addKnob ("envToPitch", "> Pitch"); addKnob ("envToFreq", "> Freq");
    addToggle ("bypass", "Bypass");
    for (int src = 0; src < kNumSrc; ++src) if (src != 4) addSlots (src);

    // Row 3
    addToggle ("curveOn", "On");
    addCombo ("curveMode"); addKnob ("curveTime", "Time"); addKnob ("curveThresh", "Trigger Level");
    addKnob ("curveToPitch", "> Pitch"); addKnob ("curveToFreq", "> Freq"); addKnob ("curveToFormant", "> Formant");
    addSlots (4);

    auto raw = [this] (const char* id) { return processor.apvts.getRawParameterValue (id); };
    const auto& d = processor.getDisplay();
    lfo1View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) raw ("lfo1Shape")->load(); }, [&d] { return d.lfo1.load(); }, [&d] { return d.lfo1Phase.load(); }, nullptr });
    lfo2View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) raw ("lfo2Shape")->load(); }, [&d] { return d.lfo2.load(); }, [&d] { return d.lfo2Phase.load(); }, nullptr });
    lfo3View = std::make_unique<ModView> (ModView::Kind::Lfo, ModView::Source {
        [=] { return (int) raw ("lfo3Shape")->load(); },
        [this] { return processor.lfo3Value.load(); }, [this] { return processor.lfo3Phase.load(); }, nullptr });
    envView = std::make_unique<ModView> (ModView::Kind::Env, ModView::Source { nullptr, [&d] { return d.env.load(); }, nullptr, nullptr });
    for (auto* v : { lfo1View.get(), lfo2View.get(), lfo3View.get(), envView.get() }) addAndMakeVisible (v);

    curveEditor = std::make_unique<CurveEditor> (processor.curveTable, [&d] { return d.curvePos.load(); }, [this] { processor.curveEdited(); });
    addAndMakeVisible (*curveEditor);
    shapesButton.onClick = [this] { curveEditor->showMenu(); };
    addAndMakeVisible (shapesButton);

    // Header: presets (factory + user), save, UI scale
    rebuildPresetMenu();
    presetBox.onChange = [this]
    {
        const int id = presetBox.getSelectedId();
        if (id >= 1000) { if (id - 1000 < userPresetFiles.size()) processor.loadUserPreset (userPresetFiles[id - 1000]); }
        else if (id >= 1) processor.setCurrentProgram (id - 1);
    };
    saveButton.onClick   = [this] { showSaveDialog(); };
    folderButton.onClick = [this] { auto d = processor.getUserPresetDir(); d.createDirectory(); d.revealToUser(); };
    addAndMakeVisible (saveButton);
    addAndMakeVisible (folderButton);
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
}

void MainPanel::showSaveDialog()
{
    auto* w = new AlertWindow ("Save preset", "Name for your preset (an existing name is overwritten):", MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", processor.presetName == "Init" ? String ("My Preset") : processor.presetName);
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

//==============================================================================
// MIDI learn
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

    Component::SafePointer<MainPanel> safe (this);
    const int idx = c.paramIdx;
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (c.comp), [safe, idx, learning] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) { if (learning) safe->processor.cancelLearn(); else safe->processor.startLearn (idx); }
        else if (r == 2) safe->processor.clearMapping (idx);
        safe->repaint();
    });
}

void MainPanel::timerCallback()
{
    for (auto* v : { lfo1View.get(), lfo2View.get(), lfo3View.get(), envView.get() }) v->tick();
    curveEditor->repaint();
    unsigned onMask = 0;
    for (size_t i = 0; i < sections.size(); ++i)
        if (sections[i].onId != nullptr && raw (sections[i].onId)->load() > 0.5f) onMask |= 1u << i;
    if (onMask != lastOnMask) { lastOnMask = onMask; repaint(); }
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
    g.drawText ("SHIFTFORGE", 20, 12, 300, 30, Justification::centredLeft);

    for (auto& s : sections)
    {
        g.setColour (kPanel);
        g.fillRoundedRectangle (s.area.toFloat(), 8.0f);
        g.setColour (kAccent.withAlpha (0.8f));
        g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText (s.title, s.area.getX() + 12, s.area.getY() + 5, s.area.getWidth() - 24, 18, Justification::centredLeft);

        if (s.hasSlots)
        {
            g.setColour (kText.withAlpha (0.5f));
            g.setFont (FontOptions (10.0f));
            g.drawText ("MODULATION TARGET", s.capTarget,   Justification::centredLeft);
            g.drawText ("DEPTH",             s.capDepth,    Justification::centred);
            g.drawText ("POLARITY",          s.capPolarity, Justification::centredLeft);
        }
    }
}

void MainPanel::paintOverChildren (Graphics& g)
{
    for (auto& sec : sections)                                   // sections that are switched off fade out (controls stay usable)
        if (sec.onId != nullptr && raw (sec.onId)->load() < 0.5f)
        {
            g.setColour (kBg.withAlpha (0.55f));
            g.fillRoundedRectangle (sec.area.withTrimmedTop (52).toFloat(), 6.0f);
        }

    for (auto& c : ctls)
    {
        const auto b = c.comp->getBounds();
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

void MainPanel::placeKnobs (Rectangle<int> r, std::initializer_list<const char*> ids, int cols)
{
    if (cols <= 0) cols = (int) ids.size();
    const int cell = r.getWidth() / cols;
    int i = 0;
    for (auto* id : ids)
    {
        auto c = Rectangle<int> (r.getX() + i * cell, r.getY(), cell, r.getHeight());
        at (id).setBounds (c.withTrimmedTop (16).reduced (2, 0));
        ++i;
    }
}

void MainPanel::resized()
{
    auto area = getLocalBounds().reduced (14);
    auto header = area.removeFromTop (34);
    presetBox.setBounds (header.removeFromRight (230).reduced (0, 4));
    folderButton.setBounds (header.removeFromRight (64).reduced (2, 4));
    saveButton.setBounds (header.removeFromRight (64).reduced (2, 4));
    presetLabel.setBounds (header.removeFromRight (50));
    header.removeFromRight (16);
    scaleBox.setBounds (header.removeFromRight (84).reduced (0, 4));
    scaleLabel.setBounds (header.removeFromRight (44));
    area.removeFromTop (8);

    const int gap = 10;
    auto row1 = area.removeFromTop (150); area.removeFromTop (gap);
    auto row2 = area.removeFromTop (340); area.removeFromTop (gap);
    auto row3 = area;
    sections.clear();

    auto split = [&] (Rectangle<int> row, std::vector<int> weights, std::vector<String> titles, std::vector<const char*> onIds)
    {
        int total = 0; for (int w : weights) total += w;
        const int usable = row.getWidth() - gap * ((int) weights.size() - 1);
        std::vector<Rectangle<int>> inners;
        for (size_t i = 0; i < weights.size(); ++i)
        {
            auto a = row.removeFromLeft (usable * weights[i] / total);
            row.removeFromLeft (gap);
            Section sec; sec.title = titles[i]; sec.area = a; sec.onId = onIds[i];
            sections.push_back (sec);
            inners.push_back (a.reduced (8).withTrimmedTop (20));
        }
        return inners;
    };

    // Slot rows: [target menu][depth][polarity] x 3, with a caption row on top. Returns nothing; records captions in the section.
    auto placeSlots = [&] (Rectangle<int> r, int src, Section& sec)
    {
        auto caption = r.removeFromTop (14);
        const int tgtW = 125, polW = 84, sp = 4;
        sec.hasSlots = true;
        sec.capTarget   = caption.removeFromLeft (tgtW);
        sec.capPolarity = caption.removeFromRight (polW);
        sec.capDepth    = caption.reduced (sp, 0);
        for (int k = 1; k <= kSlotsPerSrc; ++k)
        {
            auto row = r.removeFromTop (28).reduced (0, 2);
            const String id = String (kSrcIds[src]), n = String (k);
            at (id + "T" + n).setBounds (row.removeFromLeft (tgtW));
            at (id + "P" + n).setBounds (row.removeFromRight (polW));
            at (id + "D" + n).setBounds (row.reduced (sp, 0));
        }
    };

    // ---- Row 1: PITCH | FORMANT | FREQUENCY | ECHO | OUTPUT
    {
        auto in = split (row1, { 3, 2, 2, 3, 3 }, { "PITCH SHIFT", "FORMANT SHIFT", "FREQUENCY SHIFT", "ECHO / FEEDBACK", "OUTPUT" },
                         { "pitchOn", "formantOn", "freqOn", "echoOn", nullptr });
        const char* toggleIds[] = { "pitchOn", "formantOn", "freqOn", "echoOn", "bypass" };
        for (int i = 0; i < 5; ++i)
        {
            auto strip = in[(size_t) i].removeFromTop (24);
            at (toggleIds[i]).setBounds (strip.removeFromLeft (i == 4 ? 90 : 70));
        }
        placeKnobs (in[0], { "semis", "cents", "grainMs" });
        placeKnobs (in[1], { "formantShift", "formantDetail" });
        placeKnobs (in[2], { "freqHz", "spread" });
        placeKnobs (in[3], { "delayMs", "feedback", "echo" });
        placeKnobs (in[4], { "mix", "width", "outDb" });
    }

    // ---- Row 2: LFO 1 | LFO 2 | LFO 3 | ENVELOPE (live display, controls, 3 routing slots each)
    {
        auto in = split (row2, { 4, 4, 4, 5 }, { "LFO 1", "LFO 2", "LFO 3", "ENVELOPE FOLLOWER" },
                         { "lfo1On", "lfo2On", "lfo3On", "envOn" });
        const char* onIds[] = { "lfo1On", "lfo2On", "lfo3On", "envOn" };
        ModView* views[] = { lfo1View.get(), lfo2View.get(), lfo3View.get(), envView.get() };
        const int srcOf[] = { 0, 1, 2, 3 };
        const size_t firstSection = sections.size() - 4;

        for (size_t i = 0; i < 4; ++i)
        {
            auto& r = in[i];
            at (onIds[i]).setBounds (r.removeFromTop (24).removeFromLeft (70));
            views[i]->setBounds (r.removeFromTop (i == 3 ? 82 : 52)); r.removeFromTop (4);
            if (i < 3) { at (String ("lfo") + String ((int) i + 1) + "Shape").setBounds (r.removeFromTop (26)); r.removeFromTop (4); }
            placeSlots (r.removeFromBottom (98), srcOf[i], sections[firstSection + i]);
        }
        placeKnobs (in[0], { "lfo1Rate", "lfo1ToPitch", "lfo1ToFreq" });
        placeKnobs (in[1], { "lfo2Rate", "lfo2ToPitch", "lfo2ToFreq" });
        placeKnobs (in[2], { "lfo3Rate" }, 3);
        placeKnobs (in[3], { "envAttack", "envRelease", "envSens", "envToPitch", "envToFreq" });
    }

    // ---- Row 3: drawable curve envelope (editor | controls | routing slots)
    {
        auto in = split (row3, { 1 }, { "CURVE ENVELOPE  (drawable)" }, { "curveOn" });
        auto a = in[0];
        at ("curveOn").setBounds (a.removeFromTop (24).removeFromLeft (70));
        curveEditor->setBounds (a.removeFromLeft (560)); a.removeFromLeft (14);
        auto controls = a.removeFromLeft (380); a.removeFromLeft (14);
        auto strip = controls.removeFromTop (28);
        at ("curveMode").setBounds (strip.removeFromLeft (200));
        shapesButton.setBounds (strip.removeFromLeft (96).withTrimmedLeft (8));
        controls.removeFromTop (6);
        auto rowA = controls.removeFromTop (controls.getHeight() / 2);
        placeKnobs (rowA, { "curveTime", "curveThresh", "curveToPitch" });
        placeKnobs (controls, { "curveToFreq", "curveToFormant" }, 3);
        placeSlots (a.removeFromTop (98), 4, sections.back());
    }

    for (auto& k : knobs)
        k->label.setBounds (k->slider.getX() - 4, k->slider.getY() - 16, k->slider.getWidth() + 8, 16);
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
