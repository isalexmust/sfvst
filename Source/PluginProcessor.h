#pragma once
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Dsp.h"

// Modulation sources that own a 3-slot routing matrix (LFO 1/2/3, envelope follower, curve envelope).
constexpr int kNumSrc = 5;
constexpr int kSlotsPerSrc = 3;

// Every automatable parameter, in a fixed order (used for MIDI learn and the modulation target menus).
enum ParamIdx
{
    pPitchOn, pSemis, pCents, pGrain,
    pFormantOn, pFormantShift, pFormantDetail,
    pFreqOn, pFreqHz, pSpread,
    pLfo1Shape, pLfo1Rate, pLfo1ToPitch, pLfo1ToFreq,
    pLfo2Shape, pLfo2Rate, pLfo2ToPitch, pLfo2ToFreq,
    pEnvAttack, pEnvRelease, pEnvSens, pEnvToPitch, pEnvToFreq,
    pEchoOn, pDelay, pFeedback, pEcho,
    pMix, pWidth, pOut,
    pLfo3Shape, pLfo3Rate,
    pCurveMode, pCurveTime, pCurveThresh, pCurveToPitch, pCurveToFreq, pCurveToFormant,
    pBypass, pLfo1On, pLfo2On, pLfo3On, pEnvOn, pCurveOn,
    pSlotBase,                                              // then kNumSrc x kSlotsPerSrc x { target, depth, polarity }
    kNumParams = pSlotBase + kNumSrc * kSlotsPerSrc * 3
};

// Source order: 0 LFO 1, 1 LFO 2, 2 LFO 3, 3 envelope follower, 4 curve envelope. field: 0 target, 1 depth, 2 polarity.
constexpr int slotParam (int src, int slot, int field) { return pSlotBase + (src * kSlotsPerSrc + slot) * 3 + field; }
extern const char* const kSrcIds[kNumSrc];          // "lfo1", "lfo2", "lfo3", "env", "crv"

struct ParamInfo { const char* id; const char* targetLabel; };   // targetLabel == nullptr: not a LFO 3 target
extern const ParamInfo kParamInfo[kNumParams];

class ShiftForgeProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    ShiftForgeProcessor();
    ~ShiftForgeProcessor() override { cancelPendingUpdate(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "ShiftForge"; }
    bool acceptsMidi() const override { return true; }      // CC messages drive MIDI-learn mappings
    juce::AudioProcessorParameter* getBypassParameter() const override { return ranged[(size_t) pBypass]; }
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { processBlock (b, m); }   // bypass is handled (and crossfaded) inside the engine
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // --- user presets (saved as .sfpreset files in the user's application-data folder)
    juce::File getUserPresetDir() const;
    juce::Array<juce::File> getUserPresetFiles() const;
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    juce::String presetName;                     // shown in the header (factory or user preset last loaded)

    // --- MIDI learn (used by the editor)
    int  getParamIndex (const juce::String& id) const;
    void startLearn (int paramIndex)  { learnIndex.store (paramIndex); }
    void cancelLearn()                { learnIndex.store (-1); }
    int  getLearnIndex() const        { return learnIndex.load(); }
    int  getCcForParam (int paramIndex) const;
    void clearMapping (int paramIndex);
    unsigned getMapVersion() const    { return mapVersion.load(); }

    // --- drawable curve + live displays
    std::array<std::atomic<float>, sf::kCurvePoints> curveTable;
    void curveEdited() { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
    const sf::Display& getDisplay() const { return engine.display; }
    std::atomic<float> lfo3Value { 0.0f }, lfo3Phase { 0.0f };

    float uiScale = 1.0f;
    juce::AudioProcessorValueTreeState apvts;

private:
    void handleAsyncUpdate() override;
    void handleMidi (const juce::MidiBuffer&);
    void setCurveShape (int shapeId);
    sf::Params toParams (const float* v) const;
    juce::String curveToString() const;
    void curveFromString (const juce::String&);
    juce::String serialiseMidiMap() const;
    void parseMidiMap (const juce::String&);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    sf::Engine engine;
    sf::Lfo lfo3;
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> monoScratch;
    int currentProgram = 0;

    std::array<std::atomic<float>*, kNumParams> raw {};
    std::array<juce::RangedAudioParameter*, kNumParams> ranged {};
    std::vector<int> targetParams;                 // LFO 3 menu entry (index - 1) -> ParamIdx

    std::array<std::atomic<int>, 128> ccToParam;
    std::array<std::atomic<float>, kNumParams> pending;
    std::atomic<int> learnIndex { -1 };
    std::atomic<bool> mapDirty { false };
    std::atomic<unsigned> mapVersion { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShiftForgeProcessor)
};
