#include <cstring>
#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

const ParamInfo kParamInfo[kNumParams] = {
    { "pitchOn", "Pitch: On" }, { "semis", "Pitch: Pitch" }, { "cents", "Pitch: Fine" }, { "grainMs", "Pitch: Grain" },
    { "formantOn", "Formant: On" }, { "formantShift", "Formant: Shift" }, { "charAmount", "Formant: Character" },
    { "freqOn", "Freq Shift: On" }, { "freqHz", "Freq Shift: Shift" }, { "spread", "Freq Shift: Spread" },
    { "lfo1Shape", "LFO 1: Shape" }, { "lfo1Rate", "LFO 1: Rate" }, { "lfo1ToPitch", "LFO 1: > Pitch" }, { "lfo1ToFreq", "LFO 1: > Freq" },
    { "lfo2Shape", "LFO 2: Shape" }, { "lfo2Rate", "LFO 2: Rate" }, { "lfo2ToPitch", "LFO 2: > Pitch" }, { "lfo2ToFreq", "LFO 2: > Freq" },
    { "envAttack", "Envelope: Attack" }, { "envRelease", "Envelope: Release" }, { "envSens", "Envelope: Sensitivity" },
    { "envToPitch", "Envelope: > Pitch" }, { "envToFreq", "Envelope: > Freq" },
    { "echoOn", "Delay: On" }, { "delayMs", "Delay: Time" }, { "feedback", "Delay: Feedback" }, { "echo", "Delay: Mix" },
    { "mix", "Output: Mix" }, { "width", "Output: Width" }, { "outDb", "Output: Gain" },
    { "lfo3Shape", nullptr }, { "lfo3Rate", nullptr },
    { "curveMode", "Curve: Mode" }, { "curveTime", "Curve: Time" }, { "curveThresh", "Curve: Threshold" },
    { "curveToPitch", "Curve: > Pitch" }, { "curveToFreq", "Curve: > Freq" }, { "curveToFormant", "Curve: > Formant" },
    { "bypass", nullptr }, { "lfo1On", nullptr }, { "lfo2On", nullptr }, { "lfo3On", nullptr }, { "envOn", nullptr }, { "curveOn", nullptr },
    // v0.3
    { "pitchMix", "Pitch: Mix" }, { "formantMix", "Formant: Mix" }, { "grit", "Formant: Grit" }, { "freqMix", "Freq Shift: Mix" },
    { "lowCutHz", "Filter: Low Cut" }, { "highCutHz", "Filter: High Cut" }, { "filterMix", "Filter: Mix" },
    { "filterOn", nullptr }, { "lowCutSlope", nullptr }, { "highCutSlope", nullptr }, { "charProfile", nullptr },
    { "delayMode", nullptr }, { "delayDiv", nullptr }, { "lfo3Delay", nullptr },
    // modulation slots: target / depth / polarity, 3 per source
    { "lfo1T1", nullptr }, { "lfo1D1", nullptr }, { "lfo1P1", nullptr },
    { "lfo1T2", nullptr }, { "lfo1D2", nullptr }, { "lfo1P2", nullptr },
    { "lfo1T3", nullptr }, { "lfo1D3", nullptr }, { "lfo1P3", nullptr },
    { "lfo2T1", nullptr }, { "lfo2D1", nullptr }, { "lfo2P1", nullptr },
    { "lfo2T2", nullptr }, { "lfo2D2", nullptr }, { "lfo2P2", nullptr },
    { "lfo2T3", nullptr }, { "lfo2D3", nullptr }, { "lfo2P3", nullptr },
    { "lfo3T1", nullptr }, { "lfo3D1", nullptr }, { "lfo3P1", nullptr },
    { "lfo3T2", nullptr }, { "lfo3D2", nullptr }, { "lfo3P2", nullptr },
    { "lfo3T3", nullptr }, { "lfo3D3", nullptr }, { "lfo3P3", nullptr },
    { "envT1", nullptr }, { "envD1", nullptr }, { "envP1", nullptr },
    { "envT2", nullptr }, { "envD2", nullptr }, { "envP2", nullptr },
    { "envT3", nullptr }, { "envD3", nullptr }, { "envP3", nullptr },
    { "crvT1", nullptr }, { "crvD1", nullptr }, { "crvP1", nullptr },
    { "crvT2", nullptr }, { "crvD2", nullptr }, { "crvP2", nullptr },
    { "crvT3", nullptr }, { "crvD3", nullptr }, { "crvP3", nullptr },
};
const char* const kSrcIds[kNumSrc] = { "lfo1", "lfo2", "lfo3", "env", "crv" };
const char* const kSrcNames[kNumSrc] = { "LFO 1", "LFO 2", "LFO 3", "Envelope", "Curve" };
const char* const kModuleNames[sf::kNumChain] = { "PITCH SHIFT", "FORMANT", "FREQ SHIFT", "DELAY", "FILTER CUT" };
const int kModuleOnParam[sf::kNumChain] = { pPitchOn, pFormantOn, pFreqOn, pEchoOn, pFilterOn };

//==============================================================================
// Parameter layout
//==============================================================================
namespace
{
// Symmetric range with a cubic response so small values (a few Hz) are easy to dial in.
NormalisableRange<float> symmetricCubic (float maxAbs)
{
    return NormalisableRange<float> (
        -maxAbs, maxAbs,
        [] (float, float e, float n) { const float t = 2.0f * n - 1.0f; return e * std::copysign (t * t * std::abs (t), t); },
        [] (float, float e, float v) { const float t = std::copysign (std::cbrt (std::abs (v / e)), v); return 0.5f * (t + 1.0f); },
        [] (float s, float e, float v) { return jlimit (s, e, std::round (v * 100.0f) / 100.0f); });
}

String hzText (float v, int) { return String (v, std::abs (v) < 10.0f ? 2 : 1) + " Hz"; }
String stText (float v, int) { return String (v, 2) + " st"; }
String msText (float v, int) { return String (v, 1) + " ms"; }
String dbText (float v, int) { return String (v, 1) + " dB"; }
String pctText (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; }
String ctText (float v, int) { return String (v, 1) + " ct"; }
String freqText (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (v, v < 100.0f ? 1 : 0) + " Hz"; }
String longMsText (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " s" : String (roundToInt (v)) + " ms"; }

NormalisableRange<float> logFreqRange()
{
    NormalisableRange<float> r (20.0f, 20000.0f, 0.1f);
    r.setSkewForCentre (1000.0f);
    return r;
}
}

AudioProcessorValueTreeState::ParameterLayout ShiftForgeProcessor::createLayout()
{
    using P = AudioParameterFloat;
    using B = AudioParameterBool;
    using C = AudioParameterChoice;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto flt = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, String (*fn) (float, int))
    {
        p.push_back (std::make_unique<P> (ParameterID { id, 1 }, name, r, def,
                                          AudioParameterFloatAttributes().withStringFromValueFunction (fn)));
    };
    auto tog = [&] (const char* id, const char* name, bool def) { p.push_back (std::make_unique<B> (ParameterID { id, 1 }, name, def)); };
    auto cho = [&] (const char* id, const char* name, StringArray items, int def) { p.push_back (std::make_unique<C> (ParameterID { id, 1 }, name, items, def)); };

    const StringArray shapes { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Sample & Hold", "Smooth Random" };

    // Pitch
    tog ("pitchOn", "Pitch On", true);
    flt ("semis",   "Pitch",  { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("pitchMix", "Pitch Mix", { 0.0f, 1.0f, 0.001f }, 1.0f, pctText);
    flt ("cents",   "Fine",   { -100.0f, 100.0f, 0.1f }, 0.0f, ctText);
    flt ("grainMs", "Grain",  { 10.0f, 200.0f, 0.1f, 0.5f }, 50.0f, msText);

    // Formant
    tog ("formantOn",     "Formant On", false);
    flt ("formantShift",  "Formant Shift",  { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("charAmount",    "Character",      { 0.0f, 1.0f, 0.001f }, 0.0f, pctText);
    flt ("grit",          "Grit",           { 0.0f, 1.0f, 0.001f }, 0.0f, pctText);
    flt ("formantMix",    "Formant Mix",    { 0.0f, 1.0f, 0.001f }, 1.0f, pctText);
    {
        StringArray profiles;                                       // "Creatures: Ogre", ... (48 entries, category-major)
        for (int c = 0; c < sf::kNumCharCats; ++c)
            for (int i = 0; i < sf::kProfPerCat; ++i)
                profiles.add (String (sf::kCharCatNames[c]) + ": " + sf::kProfiles[c * sf::kProfPerCat + i].name);
        cho ("charProfile", "Character Profile", profiles, 0);
    }

    // Frequency shift
    tog ("freqOn", "Freq Shift On", false);
    flt ("freqHz", "Shift",         symmetricCubic (2000.0f), 0.0f, hzText);
    flt ("spread", "Stereo Spread", { 0.0f, 1.0f, 0.001f }, 0.0f, pctText);
    flt ("freqMix", "Freq Shift Mix", { 0.0f, 1.0f, 0.001f }, 1.0f, pctText);

    // LFO 1 / 2
    cho ("lfo1Shape", "LFO 1 Shape", shapes, 0);
    flt ("lfo1Rate",    "LFO 1 Rate",    { 0.01f, 200.0f, 0.01f, 0.3f }, 5.0f, hzText);
    flt ("lfo1ToPitch", "LFO 1 > Pitch", { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("lfo1ToFreq",  "LFO 1 > Freq",  symmetricCubic (2000.0f), 0.0f, hzText);

    cho ("lfo2Shape", "LFO 2 Shape", shapes, 6);
    flt ("lfo2Rate",    "LFO 2 Rate",    { 0.01f, 200.0f, 0.01f, 0.3f }, 0.5f, hzText);
    flt ("lfo2ToPitch", "LFO 2 > Pitch", { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("lfo2ToFreq",  "LFO 2 > Freq",  symmetricCubic (2000.0f), 0.0f, hzText);

    // Envelope follower
    flt ("envAttack",  "Env Attack",  { 0.1f, 200.0f, 0.1f, 0.4f }, 5.0f, msText);
    flt ("envRelease", "Env Release", { 5.0f, 2000.0f, 1.0f, 0.4f }, 150.0f, msText);
    flt ("envSens",    "Env Sens",    { -12.0f, 36.0f, 0.1f }, 0.0f, dbText);
    flt ("envToPitch", "Env > Pitch", { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("envToFreq",  "Env > Freq",  symmetricCubic (2000.0f), 0.0f, hzText);

    // Delay (the module chain sits inside its feedback loop; parameter ids keep their v0.1 names so old projects still load)
    tog ("echoOn",   "Delay On", true);
    cho ("delayMode", "Delay Time Mode", StringArray { "Msec", "Note", "Dotted", "Triplet" }, 0);
    cho ("delayDiv",  "Delay Note", StringArray { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" }, 2);
    flt ("delayMs",  "Delay Time",     { 1.0f, 2000.0f, 0.1f, 0.4f }, 250.0f, longMsText);
    flt ("feedback", "Delay Feedback", { 0.0f, 0.95f, 0.001f }, 0.0f, pctText);
    flt ("echo",     "Delay Mix",      { 0.0f, 1.0f, 0.001f }, 0.0f, pctText);

    // Filter Cut: low cut + high cut, 12 dB/oct up to a brickwall, with its own mix
    tog ("filterOn", "Filter Cut On", false);
    flt ("lowCutHz",  "Low Cut",  logFreqRange(), 20.0f, freqText);
    flt ("highCutHz", "High Cut", logFreqRange(), 20000.0f, freqText);
    cho ("lowCutSlope",  "Low Cut Slope",  StringArray { "Low 12 dB", "Low 24 dB", "Low 36 dB", "Low 48 dB", "Low 72 dB", "Low 96 dB", "Low Brickwall" }, 0);
    cho ("highCutSlope", "High Cut Slope", StringArray { "High 12 dB", "High 24 dB", "High 36 dB", "High 48 dB", "High 72 dB", "High 96 dB", "High Brickwall" }, 0);
    flt ("filterMix", "Filter Mix", { 0.0f, 1.0f, 0.001f }, 1.0f, pctText);

    // Output
    flt ("mix",   "Mix",    { 0.0f, 1.0f, 0.001f }, 1.0f, pctText);
    flt ("width", "Width",  { 0.0f, 2.0f, 0.001f }, 1.0f, pctText);
    flt ("outDb", "Gain",   { -24.0f, 12.0f, 0.1f }, 0.0f, dbText);

    // LFO 3: shape + rate here, its routing lives in the slot matrix below
    cho ("lfo3Shape", "LFO 3 Shape", shapes, 0);
    flt ("lfo3Rate",  "LFO 3 Rate",  { 0.01f, 200.0f, 0.01f, 0.3f }, 1.0f, hzText);
    flt ("lfo3Delay", "LFO 3 Delay", { 0.0f, 5000.0f, 1.0f, 0.5f }, 0.0f, longMsText);

    // Drawable curve envelope
    cho ("curveMode", "Curve Mode", StringArray { "Loop", "Trigger (one-shot)" }, 0);
    flt ("curveTime",     "Curve Time",      { 20.0f, 10000.0f, 1.0f, 0.4f }, 1000.0f, msText);
    flt ("curveThresh",   "Curve Threshold", { -60.0f, 0.0f, 0.1f }, -30.0f, dbText);
    flt ("curveToPitch",  "Curve > Pitch",   { -24.0f, 24.0f, 0.01f }, 0.0f, stText);
    flt ("curveToFreq",   "Curve > Freq",    symmetricCubic (2000.0f), 0.0f, hzText);
    flt ("curveToFormant","Curve > Formant", { -24.0f, 24.0f, 0.01f }, 0.0f, stText);

    // Section on/off switches and the global bypass
    tog ("bypass",  "Bypass",     false);
    tog ("lfo1On",  "LFO 1 On",   true);
    tog ("lfo2On",  "LFO 2 On",   true);
    tog ("lfo3On",  "LFO 3 On",   true);
    tog ("envOn",   "Envelope On", true);
    tog ("curveOn", "Curve On",   true);

    // Modulation slots: every source can drive up to 3 parameters, each with its own depth and polarity.
    // Target menu = "None" + every parameter that has a target label. Depth is a fraction of the target's full range.
    StringArray targets { "None" };
    for (auto& info : kParamInfo) if (info.targetLabel != nullptr) targets.add (info.targetLabel);
    const StringArray polarities { "Bipolar", "Uni (+)", "Uni (-)" };
    const char* const srcNames[kNumSrc] = { "LFO 1", "LFO 2", "LFO 3", "Env", "Curve" };
    for (int src = 0; src < kNumSrc; ++src)
        for (int k = 0; k < kSlotsPerSrc; ++k)
        {
            const String id = String (kSrcIds[src]), n = String (k + 1), nm = String (srcNames[src]) + " Slot " + n;
            p.push_back (std::make_unique<C> (ParameterID { id + "T" + n, 1 }, nm + " Target", targets, 0));
            p.push_back (std::make_unique<P> (ParameterID { id + "D" + n, 1 }, nm + " Depth", NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.5f,
                                              AudioParameterFloatAttributes().withStringFromValueFunction (pctText)));
            p.push_back (std::make_unique<C> (ParameterID { id + "P" + n, 1 }, nm + " Polarity", polarities, 0));
        }

    return { p.begin(), p.end() };
}

//==============================================================================
// Factory presets (starting points -- tweak by ear)
//==============================================================================
namespace
{
// A preset may also fill modulation slots: source id ("lfo1".."crv"), slot 0..2, target parameter id, depth, polarity (0 bi, 1 uni+, 2 uni-)
struct SlotSpec { const char* src; int slot; const char* target; float depth; int polarity; };
struct Preset { const char* name; std::vector<std::pair<const char*, float>> values; int curveShape; std::vector<SlotSpec> slots = {}; std::vector<int> order = {}; };
enum { Pi = sf::ModPitch, Fo = sf::ModFormant, Fr = sf::ModFreq, De = sf::ModDelay, Fi = sf::ModFilter };

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list = {
        { "Init", {}, 3 },
        { "Monster Growl",   { { "semis", -7 }, { "grainMs", 45 }, { "lfo1Shape", 0 }, { "lfo1Rate", 35 }, { "lfo1ToPitch", 1.5f },
                               { "lfo2Shape", 6 }, { "lfo2Rate", 6 }, { "lfo2ToPitch", 0.8f },
                               { "envSens", 6 }, { "envToPitch", -3 } }, 3 },
        { "Creature Formant",{ { "semis", -6 }, { "grainMs", 55 }, { "formantOn", 1 }, { "formantShift", -5 }, { "lfo1Shape", 6 }, { "lfo1Rate", 3 },
                               { "lfo1ToPitch", 0.6f }, { "envSens", 6 }, { "envToPitch", -2 }, { "width", 1.2f } }, 3 },
        { "Giant Rumble",    { { "semis", -14 }, { "grainMs", 90 }, { "lfo1Rate", 4 }, { "lfo1ToPitch", 0.4f } }, 3 },
        { "Magic Shimmer",   { { "semis", 12 }, { "grainMs", 70 }, { "delayMs", 380 }, { "feedback", 0.55f }, { "echo", 0.7f },
                               { "lfo1Shape", 6 }, { "lfo1Rate", 0.4f }, { "lfo1ToPitch", 0.15f }, { "mix", 0.6f }, { "width", 1.3f } }, 3 },
        { "Ghost Choir",     { { "pitchOn", 0 }, { "freqOn", 1 }, { "freqHz", 4.5f }, { "spread", 1 },
                               { "delayMs", 120 }, { "feedback", 0.35f }, { "echo", 0.5f }, { "mix", 0.5f } }, 3 },
        { "Laser Zap",       { { "pitchOn", 0 }, { "freqOn", 1 }, { "lfo1Shape", 3 }, { "lfo1Rate", 4 }, { "lfo1ToFreq", 1500 } }, 3 },
        { "Robot Voice",     { { "semis", -2 }, { "grainMs", 25 }, { "freqOn", 1 }, { "freqHz", 55 }, { "spread", 0.3f } }, 3 },
        { "Servo Whine",     { { "pitchOn", 0 }, { "freqOn", 1 }, { "freqHz", 120 }, { "lfo1Shape", 5 }, { "lfo1Rate", 9 },
                               { "lfo1ToFreq", 120 }, { "envSens", 12 }, { "envToFreq", 300 } }, 3 },
        { "UI Chirp",        { { "grainMs", 20 }, { "envAttack", 0.5f }, { "envRelease", 80 }, { "envSens", 12 }, { "envToPitch", 12 } }, 3 },
        { "Flyby Sweep",     { { "grainMs", 60 }, { "lfo1Shape", 3 }, { "lfo1Rate", 0.4f }, { "lfo1ToPitch", 8 } }, 3 },
        { "Doppler Pass",    { { "grainMs", 60 }, { "curveMode", 1 }, { "curveTime", 2500 }, { "curveThresh", -35 }, { "curveToPitch", 10 } }, 7 },
        { "Power Down",      { { "grainMs", 50 }, { "curveMode", 1 }, { "curveTime", 1400 }, { "curveThresh", -35 }, { "curveToPitch", -24 } }, 4 },
        { "Alien Wobble",    { { "formantOn", 1 }, { "formantShift", 2 }, { "freqOn", 1 }, { "freqHz", 30 }, { "lfo1Shape", 0 }, { "lfo1Rate", 5 },
                               { "lfo2Shape", 6 }, { "lfo2Rate", 0.8f }, { "pitchOn", 0 } }, 3,
                             { { "lfo1", 0, "formantShift", 0.35f, 0 }, { "lfo2", 0, "spread", 0.8f, 1 }, { "lfo2", 1, "freqHz", 0.15f, 0 } } },
        { "Breathing Creature", { { "semis", -5 }, { "grainMs", 60 }, { "formantOn", 1 }, { "formantShift", -3 }, { "lfo1Shape", 1 }, { "lfo1Rate", 0.35f },
                               { "lfo2Shape", 6 }, { "lfo2Rate", 1.2f } }, 3,
                             { { "lfo1", 0, "formantShift", 0.25f, 0 }, { "lfo1", 1, "outDb", 0.15f, 2 }, { "lfo2", 0, "semis", 0.04f, 0 } } },
        { "Tape Stop",       { { "grainMs", 60 }, { "curveMode", 1 }, { "curveTime", 900 }, { "curveThresh", -35 } }, 1,
                             { { "crv", 0, "semis", 0.5f, 2 }, { "crv", 1, "outDb", 0.25f, 2 } } },
        { "Engine Wobble",   { { "semis", -5 }, { "grainMs", 40 }, { "freqOn", 1 }, { "freqHz", 15 }, { "lfo1Shape", 1 },
                               { "lfo1Rate", 8 }, { "lfo1ToPitch", 2 }, { "lfo2Shape", 6 }, { "lfo2Rate", 1.5f }, { "lfo2ToPitch", 1.2f } }, 3 },

        // --- v0.3: character profiles, grit, filter cut, tempo delay and re-ordered chains
        // (charProfile index = category * 6 + n: Creatures 0-5, Robots 6-11, Animals 12-17, Devices 18-23, Vehicles 24-29, Sci-Fi 30-35, Spaces 36-41, Materials 42-47)
        { "Ogre Voice",      { { "semis", -6 }, { "grainMs", 55 }, { "formantOn", 1 }, { "formantShift", -4 }, { "charProfile", 0 }, { "charAmount", 0.85f },
                               { "grit", 0.35f }, { "lfo2Shape", 6 }, { "lfo2Rate", 0.7f } }, 3,
                             { { "lfo2", 0, "semis", 0.03f, 0 } } },
        { "Telephone Call",  { { "pitchOn", 0 }, { "formantOn", 1 }, { "charProfile", 18 }, { "charAmount", 1 }, { "grit", 0.15f },
                               { "filterOn", 1 }, { "lowCutHz", 300 }, { "highCutHz", 3400 }, { "lowCutSlope", 3 }, { "highCutSlope", 3 } }, 3 },
        { "Lo-Fi Radio",     { { "pitchOn", 0 }, { "formantOn", 1 }, { "charProfile", 19 }, { "charAmount", 0.9f }, { "grit", 0.45f },
                               { "filterOn", 1 }, { "lowCutHz", 400 }, { "highCutHz", 5000 }, { "lowCutSlope", 1 }, { "highCutSlope", 2 } }, 3 },
        { "Engine Growl",    { { "semis", -9 }, { "grainMs", 45 }, { "formantOn", 1 }, { "formantShift", -2 }, { "charProfile", 24 }, { "charAmount", 0.9f },
                               { "grit", 0.55f }, { "freqOn", 1 }, { "freqHz", 7 }, { "lfo1Shape", 1 }, { "lfo1Rate", 9 }, { "lfo1ToPitch", 1.2f } }, 3 },
        { "Robot Tube",      { { "semis", -2 }, { "grainMs", 25 }, { "freqOn", 1 }, { "freqHz", 45 }, { "spread", 0.3f },
                               { "formantOn", 1 }, { "charProfile", 7 }, { "charAmount", 0.8f }, { "grit", 0.2f } }, 3 },
        { "Dragon Roar",     { { "semis", -10 }, { "grainMs", 65 }, { "formantOn", 1 }, { "formantShift", -6 }, { "charProfile", 4 }, { "charAmount", 0.9f },
                               { "grit", 0.6f }, { "lfo1Shape", 6 }, { "lfo1Rate", 12 }, { "envSens", 6 } }, 3,
                             { { "lfo1", 0, "semis", 0.03f, 0 }, { "env", 0, "grit", 0.3f, 1 } } },
        { "Alien Transmission", { { "pitchOn", 0 }, { "formantOn", 1 }, { "formantShift", 5 }, { "charProfile", 32 }, { "charAmount", 0.85f }, { "grit", 0.25f },
                               { "freqOn", 1 }, { "freqHz", 80 }, { "spread", 0.6f }, { "lfo1Shape", 6 }, { "lfo1Rate", 1.5f },
                               { "echo", 0.4f }, { "feedback", 0.4f }, { "delayMode", 2 }, { "delayDiv", 3 } }, 3,
                             { { "lfo1", 0, "formantShift", 0.2f, 0 } } },
        { "Chain: Formant > Delay > Freq > Pitch", { { "formantOn", 1 }, { "formantShift", -3 }, { "charProfile", 3 }, { "charAmount", 0.6f },
                               { "echo", 0.55f }, { "feedback", 0.45f }, { "delayMode", 2 }, { "delayDiv", 3 },
                               { "freqOn", 1 }, { "freqHz", 40 }, { "semis", -5 }, { "grainMs", 50 } }, 3, {}, { Fo, De, Fr, Pi, Fi } },
        { "Filtered Sweep",  { { "semis", 7 }, { "grainMs", 50 }, { "filterOn", 1 }, { "lowCutHz", 120 }, { "highCutHz", 6000 }, { "lowCutSlope", 2 }, { "highCutSlope", 4 },
                               { "lfo1Shape", 1 }, { "lfo1Rate", 0.25f }, { "echo", 0.4f }, { "feedback", 0.4f }, { "delayMode", 3 }, { "delayDiv", 3 } }, 3,
                             { { "lfo1", 0, "highCutHz", 0.3f, 1 } }, { Pi, De, Fi, Fo, Fr } },
        { "Delayed Wobble",  { { "semis", -3 }, { "grainMs", 45 }, { "lfo3Shape", 0 }, { "lfo3Rate", 6 }, { "lfo3Delay", 800 } }, 3,
                             { { "lfo3", 0, "semis", 0.06f, 0 } } },
    };
    return list;
}
}

int ShiftForgeProcessor::getNumPrograms() { return (int) presets().size(); }
const String ShiftForgeProcessor::getProgramName (int i) { return presets()[(size_t) jlimit (0, getNumPrograms() - 1, i)].name; }

void ShiftForgeProcessor::setCurveShape (int shapeId)
{
    for (int i = 0; i < sf::kCurvePoints; ++i)
        curveTable[(size_t) i].store (sf::curveShape (shapeId, (float) i / (float) (sf::kCurvePoints - 1)));
}

void ShiftForgeProcessor::setCurrentProgram (int index)
{
    index = jlimit (0, getNumPrograms() - 1, index);
    currentProgram = index;

    // Reset everything to defaults, then apply the preset's values.
    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (param))
            if (rp != ranged[(size_t) pBypass])                   // bypass is not part of a preset
                rp->setValueNotifyingHost (rp->getDefaultValue());

    const auto& preset = presets()[(size_t) index];
    presetName = preset.name;

    ChainOrder order { sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter };
    if (preset.order.size() == (size_t) sf::kNumChain) for (int i = 0; i < sf::kNumChain; ++i) order[(size_t) i] = preset.order[(size_t) i];
    setChainOrder (order);
    for (auto& kv : preset.values)
        if (auto* rp = apvts.getParameter (kv.first))
            rp->setValueNotifyingHost (rp->convertTo0to1 (kv.second));

    for (auto& sl : preset.slots)
    {
        int src = -1;
        for (int i = 0; i < kNumSrc; ++i) if (String (sl.src) == kSrcIds[i]) src = i;
        const int pi = getParamIndex (sl.target);
        const auto tgt = std::find (targetParams.begin(), targetParams.end(), pi);
        if (src < 0 || tgt == targetParams.end()) { jassertfalse; continue; }
        auto set = [this] (int idx, float value) { ranged[(size_t) idx]->setValueNotifyingHost (ranged[(size_t) idx]->convertTo0to1 (value)); };
        set (slotParam (src, sl.slot, 0), (float) (tgt - targetParams.begin()) + 1.0f);
        set (slotParam (src, sl.slot, 1), sl.depth);
        set (slotParam (src, sl.slot, 2), (float) sl.polarity);
    }

    setCurveShape (preset.curveShape);
    curveEdited();
}

//==============================================================================
ShiftForgeProcessor::ShiftForgeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (int i = 0; i < kNumParams; ++i)
    {
        raw[(size_t) i]    = apvts.getRawParameterValue (kParamInfo[i].id);
        ranged[(size_t) i] = apvts.getParameter (kParamInfo[i].id);
        jassert (raw[(size_t) i] != nullptr && ranged[(size_t) i] != nullptr);
        pending[(size_t) i].store (-1.0f);
        if (kParamInfo[i].targetLabel != nullptr) targetParams.push_back (i);
    }
    for (auto& c : ccToParam) c.store (-1);
    for (int i = 0; i < sf::kNumChain; ++i) chainOrder[(size_t) i].store (i);
    setCurveShape (3);
    presetName = presets()[0].name;
}

bool ShiftForgeProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void ShiftForgeProcessor::prepareToPlay (double sr, int samplesPerBlock)
{
    sampleRate = sr;
    engine.prepare (sr);
    lfo3.reset();
    lfo3DelayLeft = 0; lfo3Age = 1 << 30; lfo3Silent = 1 << 30; lfo3Armed = true; wasPlaying = false;
    monoScratch.setSize (1, samplesPerBlock);
    setLatencySamples (engine.latencySamples());      // formant stage latency; the dry path is aligned internally
}

//==============================================================================
// MIDI learn
//==============================================================================
int ShiftForgeProcessor::getParamIndex (const String& id) const
{
    for (int i = 0; i < kNumParams; ++i) if (id == kParamInfo[i].id) return i;
    return -1;
}

int ShiftForgeProcessor::getCcForParam (int idx) const
{
    for (int c = 0; c < 128; ++c) if (ccToParam[(size_t) c].load() == idx) return c;
    return -1;
}

void ShiftForgeProcessor::clearMapping (int idx)
{
    for (int c = 0; c < 128; ++c) if (ccToParam[(size_t) c].load() == idx) ccToParam[(size_t) c].store (-1);
    mapDirty.store (true);
    triggerAsyncUpdate();
}

void ShiftForgeProcessor::handleMidi (const MidiBuffer& midi)
{
    bool wake = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (! m.isController()) continue;
        const int cc = m.getControllerNumber();
        const float norm = (float) m.getControllerValue() / 127.0f;

        const int learn = learnIndex.load();
        if (learn >= 0)
        {
            if (cc >= 120) continue;                                   // channel-mode messages (all notes off, ...)
            for (int c = 0; c < 128; ++c) if (ccToParam[(size_t) c].load() == learn) ccToParam[(size_t) c].store (-1);
            ccToParam[(size_t) cc].store (learn);
            learnIndex.store (-1);
            mapDirty.store (true);
            wake = true;
            continue;
        }

        const int idx = ccToParam[(size_t) cc].load();
        if (idx >= 0)
        {
            pending[(size_t) idx].store (ranged[(size_t) idx]->isBoolean() ? (norm >= 0.5f ? 1.0f : 0.0f) : norm);
            wake = true;
        }
    }
    if (wake) triggerAsyncUpdate();
}

// Runs on the message thread: applies incoming CC values as normal parameter changes (so the knobs move
// and the host can record automation), and tells the host the state changed after a learn/clear.
void ShiftForgeProcessor::handleAsyncUpdate()
{
    for (int i = 0; i < kNumParams; ++i)
    {
        const float v = pending[(size_t) i].exchange (-1.0f);
        if (v >= 0.0f)
        {
            ranged[(size_t) i]->beginChangeGesture();
            ranged[(size_t) i]->setValueNotifyingHost (v);
            ranged[(size_t) i]->endChangeGesture();
        }
    }
    if (mapDirty.exchange (false))
    {
        mapVersion.fetch_add (1);
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
}

String ShiftForgeProcessor::serialiseMidiMap() const
{
    StringArray parts;
    for (int c = 0; c < 128; ++c)
    {
        const int idx = ccToParam[(size_t) c].load();
        if (idx >= 0) parts.add (String (c) + ":" + kParamInfo[idx].id);
    }
    return parts.joinIntoString (",");
}

void ShiftForgeProcessor::parseMidiMap (const String& s)
{
    for (auto& c : ccToParam) c.store (-1);
    for (auto& part : StringArray::fromTokens (s, ",", ""))
    {
        const int colon = part.indexOfChar (':');
        if (colon < 1) continue;
        const int cc = part.substring (0, colon).getIntValue();
        const int idx = getParamIndex (part.substring (colon + 1));
        if (cc >= 0 && cc < 128 && idx >= 0) ccToParam[(size_t) cc].store (idx);
    }
    mapDirty.store (true);
    triggerAsyncUpdate();
}

//==============================================================================
sf::Params ShiftForgeProcessor::toParams (const float* v) const
{
    sf::Params p;
    p.pitchOn = v[pPitchOn] > 0.5f; p.freqOn = v[pFreqOn] > 0.5f; p.formantOn = v[pFormantOn] > 0.5f; p.echoOn = v[pEchoOn] > 0.5f;
    p.filterOn = v[pFilterOn] > 0.5f;
    for (int i = 0; i < sf::kNumChain; ++i) p.order[i] = chainOrder[(size_t) i].load();
    p.semis = v[pSemis]; p.cents = v[pCents]; p.grainMs = v[pGrain]; p.pitchMix = v[pPitchMix];
    p.formantShift = v[pFormantShift]; p.charAmount = v[pCharAmount]; p.grit = v[pGrit]; p.formantMix = v[pFormantMix];
    p.charProfile = jlimit (0, sf::kNumProfiles - 1, roundToInt (v[pCharProfile]));
    p.formantDetailMs = 2.0f;
    p.freqHz = v[pFreqHz]; p.spread = v[pSpread]; p.freqMix = v[pFreqMix];
    p.lowCutHz = v[pLowCut]; p.highCutHz = v[pHighCut]; p.filterMix = v[pFilterMix];
    p.lowCutSlope = jlimit (0, 6, roundToInt (v[pLowSlope])); p.highCutSlope = jlimit (0, 6, roundToInt (v[pHighSlope]));
    p.lfo1Shape = roundToInt (v[pLfo1Shape]); p.lfo1Rate = v[pLfo1Rate]; p.lfo1ToPitch = v[pLfo1ToPitch]; p.lfo1ToFreq = v[pLfo1ToFreq];
    p.lfo2Shape = roundToInt (v[pLfo2Shape]); p.lfo2Rate = v[pLfo2Rate]; p.lfo2ToPitch = v[pLfo2ToPitch]; p.lfo2ToFreq = v[pLfo2ToFreq];
    p.envAttackMs = v[pEnvAttack]; p.envReleaseMs = v[pEnvRelease]; p.envSensDb = v[pEnvSens];
    p.envToPitch = v[pEnvToPitch]; p.envToFreq = v[pEnvToFreq];
    p.delayMs = v[pDelay]; p.feedback = v[pFeedback]; p.echo = v[pEcho];
    p.delayMode = jlimit (0, 3, roundToInt (v[pDelayMode])); p.delayDiv = jlimit (0, 6, roundToInt (v[pDelayDiv]));
    p.bpm = hostBpm.load();
    p.mix = v[pMix]; p.width = v[pWidth]; p.outDb = v[pOut];
    p.curveMode = roundToInt (v[pCurveMode]); p.curveTimeMs = v[pCurveTime]; p.curveThreshDb = v[pCurveThresh];
    p.curveToPitch = v[pCurveToPitch]; p.curveToFreq = v[pCurveToFreq]; p.curveToFormant = v[pCurveToFormant];
    p.bypass = v[pBypass] > 0.5f;
    p.lfo1On = v[pLfo1On] > 0.5f; p.lfo2On = v[pLfo2On] > 0.5f; p.envOn = v[pEnvOn] > 0.5f; p.curveOn = v[pCurveOn] > 0.5f;
    p.curve = curveTable.data();
    return p;
}

void ShiftForgeProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    handleMidi (midi);

    const int n = buffer.getNumSamples();
    float* left = buffer.getWritePointer (0);
    float* right = nullptr;
    if (buffer.getNumChannels() >= 2) right = buffer.getWritePointer (1);
    else
    {
        if (monoScratch.getNumSamples() < n) monoScratch.setSize (1, n, false, false, true);
        monoScratch.copyFrom (0, 0, buffer, 0, 0, n);
        right = monoScratch.getWritePointer (0);                   // right channel is discarded for mono tracks
    }

    float base[kNumParams], v[kNumParams];
    for (int i = 0; i < kNumParams; ++i) base[i] = raw[(size_t) i]->load();

    // --- LFO 3 delay: decide whether this block restarts the delay (MIDI note-on, transport start, signal onset after silence)
    const float lfo3DelayMs = base[pLfo3Delay];
    const bool lfo3Delayed = lfo3DelayMs >= 1.0f;
    {
        bool retrigger = false;
        for (const auto meta : midi) if (meta.getMessage().isNoteOn()) retrigger = true;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto bpm = pos->getBpm()) hostBpm.store (*bpm);
                const bool playing = pos->getIsPlaying();
                if (playing && ! wasPlaying) retrigger = true;
                wasPlaying = playing;
            }
        float peak = 0.0f;
        for (int ch = 0; ch < jmin (2, buffer.getNumChannels()); ++ch) peak = jmax (peak, buffer.getMagnitude (ch, 0, n));
        if (peak < 0.001f) { lfo3Silent += n; if (lfo3Silent > (int) (0.15 * sampleRate)) lfo3Armed = true; }
        else
        {
            lfo3Silent = 0;
            if (peak > 0.0056f && lfo3Armed) { retrigger = true; lfo3Armed = false; }
        }
        if (retrigger && lfo3Delayed)
        {
            lfo3DelayLeft = (int) (lfo3DelayMs * 0.001 * sampleRate);
            lfo3Age = 0;
            lfo3.reset();
        }
    }

    // Collect the active modulation slots once per block: a slot is active when its source section is on,
    // it has a target and a non-zero depth.
    struct ActiveSlot { int src, param, polarity; float depth; };
    ActiveSlot slots[kNumSrc * kSlotsPerSrc];
    int numSlots = 0;
    const int onIdx[kNumSrc] = { pLfo1On, pLfo2On, pLfo3On, pEnvOn, pCurveOn };
    for (int src = 0; src < kNumSrc; ++src)
    {
        if (base[onIdx[src]] <= 0.5f) continue;
        for (int k = 0; k < kSlotsPerSrc; ++k)
        {
            const int t = roundToInt (base[slotParam (src, k, 0)]);
            const float depth = base[slotParam (src, k, 1)];
            if (t <= 0 || t > (int) targetParams.size() || depth <= 0.0f) continue;
            slots[numSlots++] = { src, targetParams[(size_t) (t - 1)], roundToInt (base[slotParam (src, k, 2)]), depth };
        }
    }

    // Process in short sub-blocks so the slot matrix runs at ~1.5 kHz control rate.
    constexpr int kSub = 32;
    constexpr bool srcBipolar[kNumSrc] = { true, true, true, false, true };     // the envelope follower is 0..1, the rest -1..+1
    const int lfo3Shape = roundToInt (base[pLfo3Shape]);
    const bool lfo3On = base[pLfo3On] > 0.5f;
    const auto& dsp = engine.display;

    for (int start = 0; start < n; start += kSub)
    {
        const int len = jmin (kSub, n - start);
        std::memcpy (v, base, sizeof (base));

        float l3 = 0.0f;
        if (lfo3On)
        {
            if (! lfo3Delayed) l3 = lfo3.next (lfo3Shape, base[pLfo3Rate] * (float) len, sampleRate);        // free-running; advance by `len` samples
            else if (lfo3DelayLeft > 0) lfo3DelayLeft -= len;                                                // still waiting: neutral output, phase parked at 0
            else
            {
                const float fade = jmin (1.0f, (float) lfo3Age / (float) (0.03 * sampleRate));               // short fade-in after the delay
                l3 = lfo3.next (lfo3Shape, base[pLfo3Rate] * (float) len, sampleRate) * fade;
                lfo3Age = (int) jmin ((int64) (1 << 30), (int64) lfo3Age + len);
            }
        }
        lfo3Value.store (l3, std::memory_order_relaxed);
        lfo3Phase.store (lfo3.phase(), std::memory_order_relaxed);

        if (numSlots > 0)
        {
            // sources as of the end of the previous sub-block (the engine publishes them in `display`)
            const float srcVal[kNumSrc] = { dsp.lfo1.load (std::memory_order_relaxed), dsp.lfo2.load (std::memory_order_relaxed), l3,
                                            dsp.env.load (std::memory_order_relaxed), dsp.curveVal.load (std::memory_order_relaxed) };
            float offset[kNumParams] = {};
            bool applied[kNumParams] = {};
            for (int i = 0; i < numSlots; ++i)
                offset[slots[i].param] += slots[i].depth * sf::modMap (srcVal[slots[i].src], srcBipolar[slots[i].src], slots[i].polarity);

            for (int i = 0; i < numSlots; ++i)
            {
                const int pi = slots[i].param;
                if (applied[pi]) continue;
                applied[pi] = true;
                auto* rp = ranged[(size_t) pi];
                const float norm = jlimit (0.0f, 1.0f, rp->convertTo0to1 (v[pi]) + offset[pi]);   // depth = fraction of the full range
                v[pi] = rp->convertFrom0to1 (norm);
                if (rp->isDiscrete()) v[pi] = std::round (v[pi]);
            }
        }

        engine.process (left + start, right + start, len, toParams (v));
    }
}

//==============================================================================
// Curve (de)serialisation and user presets
//==============================================================================
String ShiftForgeProcessor::curveToString() const
{
    StringArray pts;
    for (auto& c : curveTable) pts.add (String (c.load(), 4));
    return pts.joinIntoString (",");
}

void ShiftForgeProcessor::curveFromString (const String& str)
{
    const auto pts = StringArray::fromTokens (str, ",", "");
    if (pts.size() == sf::kCurvePoints)
        for (int i = 0; i < sf::kCurvePoints; ++i) curveTable[(size_t) i].store (jlimit (-1.0f, 1.0f, pts[i].getFloatValue()));
}

File ShiftForgeProcessor::getUserPresetDir() const
{
    auto dir = File::getSpecialLocation (File::userApplicationDataDirectory);
   #if JUCE_MAC
    dir = dir.getChildFile ("Application Support");
   #endif
    return dir.getChildFile ("ShiftForge").getChildFile ("Presets");
}

Array<File> ShiftForgeProcessor::getUserPresetFiles() const
{
    auto files = getUserPresetDir().findChildFiles (File::findFiles, false, "*.sfpreset");
    files.sort();
    return files;
}

bool ShiftForgeProcessor::saveUserPreset (const String& name)
{
    const auto clean = File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    auto dir = getUserPresetDir();
    if (! dir.createDirectory().wasOk()) return false;

    auto state = apvts.copyState();
    for (auto* key : { "program", "uiScale", "midiMap", "curve", "presetName", "locks", "shuffleOrder" }) state.removeProperty (key, nullptr);
    state.setProperty ("curve", curveToString(), nullptr);
    state.setProperty ("order", orderToString(), nullptr);

    if (auto xml = state.createXml())
        if (xml->writeTo (dir.getChildFile (clean + ".sfpreset")))
        {
            presetName = clean;
            return true;
        }
    return false;
}

bool ShiftForgeProcessor::loadUserPreset (const File& file)
{
    auto xml = parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;

    const float bypassBefore = ranged[(size_t) pBypass]->getValue();         // bypass is not part of a preset
    auto tree = ValueTree::fromXml (*xml);
    curveFromString (tree.getProperty ("curve", "").toString());
    orderFromString (tree.getProperty ("order", "").toString());
    apvts.replaceState (tree);
    ranged[(size_t) pBypass]->setValueNotifyingHost (bypassBefore);

    presetName = file.getFileNameWithoutExtension();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    return true;
}

//==============================================================================
// Module chain order, locks and the randomiser
//==============================================================================
ShiftForgeProcessor::ChainOrder ShiftForgeProcessor::getChainOrder() const
{
    ChainOrder o;
    for (int i = 0; i < sf::kNumChain; ++i) o[(size_t) i] = chainOrder[(size_t) i].load();
    return o;
}

void ShiftForgeProcessor::setChainOrder (const ChainOrder& o)
{
    unsigned seen = 0;
    for (int m : o) { if (m < 0 || m >= sf::kNumChain) return; seen |= 1u << m; }
    if (seen != (1u << sf::kNumChain) - 1u) return;                       // not a permutation: ignore

    bool changed = false;
    for (int i = 0; i < sf::kNumChain; ++i)
        if (chainOrder[(size_t) i].exchange (o[(size_t) i]) != o[(size_t) i]) changed = true;
    if (changed)
    {
        orderVersion.fetch_add (1);
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
}

String ShiftForgeProcessor::orderToString() const
{
    StringArray s;
    for (int m : getChainOrder()) s.add (String (m));
    return s.joinIntoString (",");
}

void ShiftForgeProcessor::orderFromString (const String& s)
{
    ChainOrder o { sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter };
    const auto parts = StringArray::fromTokens (s, ",", "");
    if (parts.size() == sf::kNumChain) for (int i = 0; i < sf::kNumChain; ++i) o[(size_t) i] = parts[i].getIntValue();
    // a state that was saved before a module existed (or is damaged) falls back to the default order
    unsigned seen = 0;
    for (int m : o) if (m >= 0 && m < sf::kNumChain) seen |= 1u << m;
    if (seen != (1u << sf::kNumChain) - 1u) o = { sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter };
    setChainOrder (o);
}

void ShiftForgeProcessor::setLocked (int module, bool locked)
{
    if (module < 0 || module >= sf::kNumChain) return;
    if (locked) lockMask.fetch_or (1 << module); else lockMask.fetch_and (~(1 << module));
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void ShiftForgeProcessor::randomise()
{
    Random rnd (Time::currentTimeMillis());
    auto setPlain = [this] (int idx, float plain)
    {
        auto* rp = ranged[(size_t) idx];
        rp->beginChangeGesture();
        rp->setValueNotifyingHost (rp->convertTo0to1 (plain));
        rp->endChangeGesture();
    };
    auto uni  = [&] (float lo, float hi) { return lo + (hi - lo) * rnd.nextFloat(); };
    auto tri  = [&] (float range) { return (rnd.nextFloat() + rnd.nextFloat() - 1.0f) * range; };       // centred, small values likelier
    auto logu = [&] (float lo, float hi) { return lo * std::pow (hi / lo, rnd.nextFloat()); };
    auto chance = [&] (float p) { return rnd.nextFloat() < p; };
    auto mixAmt = [&] { return chance (0.6f) ? 1.0f : uni (0.55f, 1.0f); };

    const int locks = lockMask.load();
    bool anyOn = false;
    std::vector<int> free;
    for (int m = 0; m < sf::kNumChain; ++m)
    {
        if ((locks >> m) & 1) { if (ranged[(size_t) kModuleOnParam[m]]->getValue() > 0.5f) anyOn = true; continue; }
        free.push_back (m);

        const bool on = chance (0.7f);
        anyOn |= on;
        setPlain (kModuleOnParam[m], on ? 1.0f : 0.0f);

        switch (m)
        {
            case sf::ModPitch:
                setPlain (pSemis, jlimit (-24.0f, 24.0f, tri (30.0f)));
                setPlain (pCents, chance (0.3f) ? tri (40.0f) : 0.0f);
                setPlain (pGrain, logu (20.0f, 120.0f));
                setPlain (pPitchMix, mixAmt());
                break;
            case sf::ModFormant:
                setPlain (pFormantShift, jlimit (-24.0f, 24.0f, tri (24.0f)));
                setPlain (pCharProfile, (float) rnd.nextInt (sf::kNumProfiles));
                setPlain (pCharAmount, chance (0.85f) ? uni (0.35f, 1.0f) : 0.0f);
                setPlain (pGrit, chance (0.5f) ? 0.0f : uni (0.1f, 0.7f));
                setPlain (pFormantMix, mixAmt());
                break;
            case sf::ModFreq:
                setPlain (pFreqHz, (chance (0.5f) ? 1.0f : -1.0f) * logu (3.0f, 900.0f));
                setPlain (pSpread, chance (0.5f) ? 0.0f : uni (0.0f, 1.0f));
                setPlain (pFreqMix, mixAmt());
                break;
            case sf::ModDelay:
                setPlain (pDelayMode, (float) rnd.nextInt (4));
                setPlain (pDelay, logu (30.0f, 800.0f));
                setPlain (pDelayDiv, (float) (1 + rnd.nextInt (5)));            // 1/2 .. 1/32
                setPlain (pFeedback, uni (0.0f, 0.65f));
                setPlain (pEcho, uni (0.2f, 0.7f));
                break;
            case sf::ModFilter:
            {
                const float low  = chance (0.4f) ? 20.0f : logu (40.0f, 800.0f);
                const float high = chance (0.4f) ? 20000.0f : logu (2000.0f, 12000.0f);
                setPlain (pLowCut, low); setPlain (pHighCut, high);
                setPlain (pLowSlope, (float) rnd.nextInt (7)); setPlain (pHighSlope, (float) rnd.nextInt (7));
                setPlain (pFilterMix, mixAmt());
                break;
            }
            default: break;
        }
    }

    if (! anyOn && ! free.empty())                                           // never leave the chain completely silent-by-switch
        setPlain (kModuleOnParam[free[(size_t) rnd.nextInt ((int) free.size())]], 1.0f);

    if (shuffleOrderOnRandom.load() && free.size() > 1)
    {
        // locked modules keep their position; the free ones are shuffled among the free positions
        auto order = getChainOrder();
        std::vector<int> positions, modules;
        for (int i = 0; i < sf::kNumChain; ++i) if (! ((locks >> order[(size_t) i]) & 1)) { positions.push_back (i); modules.push_back (order[(size_t) i]); }
        for (int i = (int) modules.size() - 1; i > 0; --i) std::swap (modules[(size_t) i], modules[(size_t) rnd.nextInt (i + 1)]);
        for (size_t i = 0; i < positions.size(); ++i) order[(size_t) positions[i]] = modules[i];
        setChainOrder (order);
    }
    presetName = "Random";
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

//==============================================================================
// Modulation routing helpers
//==============================================================================
namespace
{
constexpr bool kSrcBipolar[kNumSrc] = { true, true, true, false, true };      // the envelope follower is 0..1, the rest -1..+1
constexpr int kSrcOnParam[kNumSrc] = { pLfo1On, pLfo2On, pLfo3On, pEnvOn, pCurveOn };
struct DirectRoute { int target, src, amount; };                              // a source's own "> Pitch" style amount knob
constexpr DirectRoute kDirect[] = {
    { pSemis, 0, pLfo1ToPitch }, { pSemis, 1, pLfo2ToPitch }, { pSemis, 3, pEnvToPitch }, { pSemis, 4, pCurveToPitch },
    { pFreqHz, 0, pLfo1ToFreq }, { pFreqHz, 1, pLfo2ToFreq }, { pFreqHz, 3, pEnvToFreq }, { pFreqHz, 4, pCurveToFreq },
    { pFormantShift, 4, pCurveToFormant } };
}

bool ShiftForgeProcessor::isModTarget (int paramIndex) const
{
    return std::find (targetParams.begin(), targetParams.end(), paramIndex) != targetParams.end();
}

int ShiftForgeProcessor::assignModulation (int src, int paramIndex)
{
    const auto it = std::find (targetParams.begin(), targetParams.end(), paramIndex);
    if (src < 0 || src >= kNumSrc || it == targetParams.end()) return -1;
    const float menuIndex = (float) (it - targetParams.begin()) + 1.0f;

    auto setPlain = [this] (int idx, float plain)
    {
        auto* rp = ranged[(size_t) idx];
        rp->beginChangeGesture(); rp->setValueNotifyingHost (rp->convertTo0to1 (plain)); rp->endChangeGesture();
    };

    for (int k = 0; k < kSlotsPerSrc; ++k)                                   // already routed: just make sure it is audible
        if (roundToInt (raw[(size_t) slotParam (src, k, 0)]->load()) == (int) menuIndex)
        {
            if (raw[(size_t) slotParam (src, k, 1)]->load() <= 0.0f) setPlain (slotParam (src, k, 1), 0.35f);
            return k;
        }
    for (int k = 0; k < kSlotsPerSrc; ++k)
        if (roundToInt (raw[(size_t) slotParam (src, k, 0)]->load()) == 0)
        {
            setPlain (slotParam (src, k, 0), menuIndex);
            setPlain (slotParam (src, k, 1), 0.35f);
            setPlain (slotParam (src, k, 2), 0.0f);
            return k;
        }
    return -1;
}

void ShiftForgeProcessor::removeModulation (int src, int paramIndex)
{
    const auto it = std::find (targetParams.begin(), targetParams.end(), paramIndex);
    if (src < 0 || src >= kNumSrc || it == targetParams.end()) return;
    const int menuIndex = (int) (it - targetParams.begin()) + 1;
    for (int k = 0; k < kSlotsPerSrc; ++k)
        if (roundToInt (raw[(size_t) slotParam (src, k, 0)]->load()) == menuIndex)
        {
            auto* rp = ranged[(size_t) slotParam (src, k, 0)];
            rp->beginChangeGesture(); rp->setValueNotifyingHost (rp->convertTo0to1 (0.0f)); rp->endChangeGesture();
        }
}

float ShiftForgeProcessor::getSourceValue (int src) const
{
    const auto& d = engine.display;
    switch (src)
    {
        case 0:  return d.lfo1.load (std::memory_order_relaxed);
        case 1:  return d.lfo2.load (std::memory_order_relaxed);
        case 2:  return lfo3Value.load (std::memory_order_relaxed);
        case 3:  return d.env.load (std::memory_order_relaxed);
        default: return d.curveVal.load (std::memory_order_relaxed);
    }
}

std::vector<ModRoute> ShiftForgeProcessor::getRoutes (int pi) const
{
    std::vector<ModRoute> out;
    if (pi < 0 || pi >= kNumParams) return out;
    const auto* rp = ranged[(size_t) pi];
    const float baseValue = raw[(size_t) pi]->load();
    const float baseNorm = rp->convertTo0to1 (baseValue);

    for (int src = 0; src < kNumSrc; ++src)
    {
        if (raw[(size_t) kSrcOnParam[src]]->load() <= 0.5f) continue;
        const float sv = getSourceValue (src);

        for (int k = 0; k < kSlotsPerSrc; ++k)                               // routes made with the slot matrix (normalised offsets)
        {
            const int t = roundToInt (raw[(size_t) slotParam (src, k, 0)]->load());
            const float depth = raw[(size_t) slotParam (src, k, 1)]->load();
            if (t <= 0 || t > (int) targetParams.size() || targetParams[(size_t) (t - 1)] != pi || depth <= 0.0f) continue;
            const int pol = roundToInt (raw[(size_t) slotParam (src, k, 2)]->load());
            ModRoute r; r.src = src; r.viaSlot = true;
            r.lo = pol == sf::PolUniPos ? 0.0f : -depth;
            r.hi = pol == sf::PolUniNeg ? 0.0f : depth;
            r.live = depth * sf::modMap (sv, kSrcBipolar[src], pol);
            out.push_back (r);
        }

        for (const auto& d : kDirect)                                        // the source's own amount knob (in the parameter's units)
        {
            if (d.target != pi || d.src != src) continue;
            const float a = raw[(size_t) d.amount]->load();
            if (std::abs (a) < 1e-4f) continue;
            auto off = [&] (float units) { return rp->convertTo0to1 (baseValue + units) - baseNorm; };
            ModRoute r; r.src = src; r.viaSlot = false;
            if (kSrcBipolar[src]) { r.lo = off (-std::abs (a)); r.hi = off (std::abs (a)); }
            else                  { r.lo = off (std::min (0.0f, a)); r.hi = off (std::max (0.0f, a)); }
            r.live = off (a * sv);
            out.push_back (r);
        }
    }
    return out;
}

//==============================================================================
AudioProcessorEditor* ShiftForgeProcessor::createEditor() { return new ShiftForgeEditor (*this); }

void ShiftForgeProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("presetName", presetName, nullptr);
    state.setProperty ("uiScale", uiScale, nullptr);
    state.setProperty ("midiMap", serialiseMidiMap(), nullptr);

    state.setProperty ("curve", curveToString(), nullptr);
    state.setProperty ("order", orderToString(), nullptr);
    state.setProperty ("locks", lockMask.load(), nullptr);
    state.setProperty ("shuffleOrder", shuffleOrderOnRandom.load(), nullptr);

    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void ShiftForgeProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = ValueTree::fromXml (*xml);
            currentProgram = (int) tree.getProperty ("program", 0);
            presetName = tree.getProperty ("presetName", getProgramName (currentProgram)).toString();
            uiScale = jlimit (1.0f, 2.0f, (float) tree.getProperty ("uiScale", 1.0));

            curveFromString (tree.getProperty ("curve", "").toString());
            orderFromString (tree.getProperty ("order", "").toString());
            lockMask.store ((int) tree.getProperty ("locks", 0) & ((1 << sf::kNumChain) - 1));
            shuffleOrderOnRandom.store ((bool) tree.getProperty ("shuffleOrder", false));

            apvts.replaceState (tree);
            parseMidiMap (tree.getProperty ("midiMap", "").toString());
        }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ShiftForgeProcessor(); }
