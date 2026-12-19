#pragma once
#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Dsp.h"

// Modulation sources that own a 3-slot routing matrix (LFO 1/2/3, envelope follower, curve envelope).
constexpr int kNumSrc = 5;
constexpr int kSlotsPerSrc = 3;

// Every automatable parameter, in a fixed order (used for MIDI learn and the modulation target menus).
// The order of the entries that have a target label is the order of the slot target menus, so new targets are appended.
enum ParamIdx
{
    pPitchOn, pSemis, pCents, pGrain,
    pFormantOn, pFormantShift, pCharAmount,
    pFreqOn, pFreqHz, pSpread,
    pLfo1Shape, pLfo1Rate, pLfo1ToPitch, pLfo1ToFreq,
    pLfo2Shape, pLfo2Rate, pLfo2ToPitch, pLfo2ToFreq,
    pEnvAttack, pEnvRelease, pEnvSens, pEnvToPitch, pEnvToFreq,
    pEchoOn, pDelay, pFeedback, pEcho,
    pMix, pWidth, pOut,
    pLfo3Shape, pLfo3Rate,
    pCurveMode, pCurveTime, pCurveThresh, pCurveToPitch, pCurveToFreq, pCurveToFormant,
    pBypass, pLfo1On, pLfo2On, pLfo3On, pEnvOn, pCurveOn,
    // --- added in v0.3 (targets first, then the rest)
    pPitchMix, pFormantMix, pGrit, pFreqMix, pLowCut, pHighCut, pFilterMix,
    pFilterOn, pLowSlope, pHighSlope, pCharProfile, pDelayMode, pDelayDiv, pLfo3Delay,
    pSlotBase,                                              // then kNumSrc x kSlotsPerSrc x { target, depth, polarity }
    kNumParams = pSlotBase + kNumSrc * kSlotsPerSrc * 3
};

// Source order: 0 LFO 1, 1 LFO 2, 2 LFO 3, 3 envelope follower, 4 curve envelope. field: 0 target, 1 depth, 2 polarity.
constexpr int slotParam (int src, int slot, int field) { return pSlotBase + (src * kSlotsPerSrc + slot) * 3 + field; }
extern const char* const kSrcIds[kNumSrc];          // "lfo1", "lfo2", "lfo3", "env", "crv"
extern const char* const kSrcNames[kNumSrc];        // "LFO 1", ... for the UI

struct ParamInfo { const char* id; const char* targetLabel; };   // targetLabel == nullptr: not a modulation target
extern const ParamInfo kParamInfo[kNumParams];

// Parameters that belong to each chain module (used by the randomiser).
extern const char* const kModuleNames[sf::kNumChain];            // "PITCH SHIFT", ...
extern const int kModuleOnParam[sf::kNumChain];                  // the module's On switch

// One modulation route as the UI shows it on a knob: the swing the source can add to the (normalised) knob value.
struct ModRoute
{
    int src = 0;                 // 0..4
    float lo = 0, hi = 0;        // extent of the swing, as an offset of the normalised value
    float live = 0;              // current offset of the normalised value caused by this source
    bool viaSlot = true;         // false: the source's own "> Pitch" style amount knob
};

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
    bool acceptsMidi() const override { return true; }      // CC messages drive MIDI-learn mappings, note-ons restart LFO 3's delay
    juce::AudioProcessorParameter* getBypassParameter() const override { return ranged[(size_t) pBypass]; }
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { processBlock (b, m); }   // bypass is handled (and crossfaded) inside the engine
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 11.0; }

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

    // --- module chain order, locks, randomiser (message thread)
    using ChainOrder = std::array<int, sf::kNumChain>;
    ChainOrder getChainOrder() const;
    void setChainOrder (const ChainOrder&);                          // must be a permutation of 0..kNumChain-1
    unsigned getOrderVersion() const  { return orderVersion.load(); }
    bool isLocked (int module) const  { return (lockMask.load() >> module) & 1; }
    void setLocked (int module, bool locked);
    std::atomic<bool> shuffleOrderOnRandom { false };
    void randomise();                                                // randomises every unlocked module (never the output section)

    // --- modulation routing helpers (drag & drop of a source onto a knob, rings on the knobs)
    bool isModTarget (int paramIndex) const;
    int  assignModulation (int src, int paramIndex);                 // slot used (0..2), or -1 when the source has no free slot / the knob is no target
    void removeModulation (int src, int paramIndex);
    std::vector<ModRoute> getRoutes (int paramIndex) const;          // active routes (their source section is on) for the knob's ring
    float getSourceValue (int src) const;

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
    juce::String orderToString() const;
    void orderFromString (const juce::String&);

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    sf::Engine engine;
    sf::Lfo lfo3;
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> monoScratch;
    int currentProgram = 0;

    std::array<std::atomic<float>*, kNumParams> raw {};
    std::array<juce::RangedAudioParameter*, kNumParams> ranged {};
    std::vector<int> targetParams;                 // slot menu entry (index - 1) -> ParamIdx

    std::array<std::atomic<int>, 128> ccToParam;
    std::array<std::atomic<float>, kNumParams> pending;
    std::atomic<int> learnIndex { -1 };
    std::atomic<bool> mapDirty { false };
    std::atomic<unsigned> mapVersion { 0 };

    std::array<std::atomic<int>, sf::kNumChain> chainOrder;
    std::atomic<unsigned> orderVersion { 0 };
    std::atomic<int> lockMask { 0 };

    // LFO 3 delay: after a retrigger (signal onset after silence, MIDI note-on, transport start) LFO 3 stays neutral for the delay time
    std::atomic<double> hostBpm { 120.0 };
    int lfo3DelayLeft = 0, lfo3Age = 1 << 30, lfo3Silent = 1 << 30;
    bool lfo3Armed = true, wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShiftForgeProcessor)
};
