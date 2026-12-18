#pragma once
#include <map>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "UiComponents.h"

// The whole UI is laid out at a fixed base size; the editor scales it (100 % .. 200 %).
class MainPanel : public juce::Component, private juce::Timer
{
public:
    static constexpr int kBaseW = 1320, kBaseH = 850;

    explicit MainPanel (ShiftForgeProcessor&);
    ~MainPanel() override { stopTimer(); }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    void setScaleDisplay (float scale);
    std::function<void (float)> onScale;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob   { juce::Slider slider; juce::Label label; std::unique_ptr<SliderAtt> att; };
    struct Combo  { juce::ComboBox box; std::unique_ptr<ComboAtt> att; };
    struct Toggle { sfui::LearnToggle button; std::unique_ptr<ButtonAtt> att; };
    struct Ctl    { juce::Component* comp; int paramIdx; };
    struct Section
    {
        juce::String title; juce::Rectangle<int> area;
        const char* onId = nullptr;                       // section on/off parameter (dims the section when off)
        bool hasSlots = false; juce::Rectangle<int> capTarget, capDepth, capPolarity;   // column captions of the slot rows
    };

    void addKnob   (const juce::String& id, const juce::String& text);
    void addCombo  (const juce::String& id);
    void addToggle (const juce::String& id, const juce::String& text);
    void addBar    (const juce::String& id);
    void addSlots  (int src);
    void rebuildPresetMenu();
    void showSaveDialog();
    void registerCtl (juce::Component&, const juce::String& id);
    juce::Component& at (const juce::String& id) { return *byId.at (id); }
    std::atomic<float>* raw (const char* id) const { return processor.apvts.getRawParameterValue (id); }
    void placeKnobs (juce::Rectangle<int> r, std::initializer_list<const char*> ids, int cols = 0);
    void showLearnMenu (const Ctl&);
    void timerCallback() override;

    ShiftForgeProcessor& processor;
    std::vector<std::unique_ptr<Knob>>   knobs;
    std::vector<std::unique_ptr<Combo>>  combos;
    std::vector<std::unique_ptr<Toggle>> toggles;
    std::vector<Ctl> ctls;
    std::map<juce::String, juce::Component*> byId;
    std::vector<Section> sections;

    std::unique_ptr<sfui::ModView> lfo1View, lfo2View, lfo3View, envView;
    std::unique_ptr<sfui::CurveEditor> curveEditor;
    juce::TextButton shapesButton { "Shapes..." };

    juce::ComboBox presetBox, scaleBox;
    juce::TextButton saveButton { "Save..." }, folderButton { "Folder" };
    juce::Array<juce::File> userPresetFiles;
    unsigned lastOnMask = 0;
    juce::Label presetLabel { {}, "Preset" }, scaleLabel { {}, "Scale" };

    unsigned lastMapVersion = 0;
    int lastLearn = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainPanel)
};

class ShiftForgeEditor : public juce::AudioProcessorEditor
{
public:
    explicit ShiftForgeEditor (ShiftForgeProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ShiftForgeProcessor& processor;
    MainPanel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShiftForgeEditor)
};
