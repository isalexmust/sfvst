// Offline test of the real ShiftForgeProcessor (parameters, modulation slots, presets, MIDI learn, bypass).
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>
#include <cmath>
using namespace juce;
using sfui::DragHandle;

static int failures = 0;
static void check (const char* name, bool ok, const String& info = {})
{
    std::printf ("%s %s  %s\n", ok ? "PASS" : "FAIL", name, info.toRawUTF8());
    if (! ok) ++failures;
}

static void setParam (ShiftForgeProcessor& p, const char* id, float value)
{
    auto* rp = p.apvts.getParameter (id);
    jassert (rp != nullptr);
    rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

static int targetIndex (ShiftForgeProcessor& p, int paramIdx)      // position of a parameter in the slot target menu
{
    auto* c = dynamic_cast<AudioParameterChoice*> (p.apvts.getParameter ("lfo1T1"));
    return c->choices.indexOf (String (kParamInfo[paramIdx].targetLabel));
}

static void setSlot (ShiftForgeProcessor& p, const char* src, int slot, int paramIdx, float depth, int polarity)
{
    const String base = String (src), n = String (slot);
    setParam (p, (base + "T" + n).toRawUTF8(), (float) targetIndex (p, paramIdx));
    setParam (p, (base + "D" + n).toRawUTF8(), depth);
    setParam (p, (base + "P" + n).toRawUTF8(), (float) polarity);
}

// Renders `seconds` of a stereo sine through the processor; returns the left channel.
static std::vector<float> render (ShiftForgeProcessor& p, double hz, double seconds, double sr = 48000.0, float amp = 0.5f, MidiBuffer* firstMidi = nullptr)
{
    const int block = 512, total = (int) (seconds * sr);
    std::vector<float> out;
    AudioBuffer<float> buf (2, block);
    int pos = 0;
    while (pos < total)
    {
        for (int i = 0; i < block; ++i)
        {
            const float v = amp * (float) std::sin (2.0 * MathConstants<double>::pi * hz * (double) (pos + i) / sr);
            buf.setSample (0, i, v); buf.setSample (1, i, v);
        }
        MidiBuffer midi;
        if (pos == 0 && firstMidi != nullptr) midi = *firstMidi;
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i) out.push_back (buf.getSample (0, i));
        pos += block;
    }
    return out;
}

// power of the signal at `hz` (Hann-windowed single-bin DFT over the last `seconds` seconds)
static double powerAt (const std::vector<float>& x, double hz, double sr = 48000.0, double seconds = 1.5)
{
    const int n = (int) (seconds * sr), start = (int) x.size() - n;
    double re = 0, im = 0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * MathConstants<double>::pi * i / n);
        const double ph = 2.0 * MathConstants<double>::pi * hz * i / sr;
        re += x[(size_t) (start + i)] * w * std::cos (ph); im -= x[(size_t) (start + i)] * w * std::sin (ph);
    }
    return re * re + im * im;
}

static void freshSetup (ShiftForgeProcessor& p)
{
    p.setCurrentProgram (0);                    // Init
    setParam (p, "pitchOn", 0); setParam (p, "freqOn", 1); setParam (p, "freqHz", 0);
    setParam (p, "lfo1Shape", 4); setParam (p, "lfo1Rate", 2);          // square LFO at 2 Hz
}

int main()
{
    ScopedJuceInitialiser_GUI init;
    ShiftForgeProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);

    // ------------------------------------------------------------------ slot polarity on a real parameter
    // Frequency shifter fixed at 0 Hz; an LFO slot to "Freq Shift: Shift" with depth 0.15 moves it by +-54 Hz (cubic knob law).
    const char* polName[] = { "bipolar", "unipolar +", "unipolar -" };
    for (int pol = 0; pol < 3; ++pol)
    {
        freshSetup (p);
        setSlot (p, "lfo1", 1, pFreqHz, 0.15f, pol);
        auto x = render (p, 1000.0, 4.0);
        const double lo = powerAt (x, 946), mid = powerAt (x, 1000), hi = powerAt (x, 1054), tot = lo + mid + hi;
        bool ok = false;
        if (pol == 0) ok = lo / tot > 0.25 && hi / tot > 0.25 && mid / tot < 0.15;
        if (pol == 1) ok = mid / tot > 0.25 && hi / tot > 0.25 && lo / tot < 0.05;
        if (pol == 2) ok = mid / tot > 0.25 && lo / tot > 0.25 && hi / tot < 0.05;
        check (("slot " + String (polName[pol]) + ": LFO -> freq shift").toRawUTF8(), ok,
               String::formatted ("946 Hz %.2f | 1000 Hz %.2f | 1054 Hz %.2f", lo / tot, mid / tot, hi / tot));
    }

    // ------------------------------------------------------------------ LFO section switch silences its slots
    freshSetup (p); setSlot (p, "lfo1", 1, pFreqHz, 0.15f, 0); setParam (p, "lfo1On", 0);
    { auto x = render (p, 1000.0, 3.0); const double lo = powerAt (x, 946), mid = powerAt (x, 1000), hi = powerAt (x, 1054);
      check ("LFO 1 switched off: slots do nothing", mid / (lo + mid + hi) > 0.9, String::formatted ("1000 Hz share %.2f", mid / (lo + mid + hi))); }

    // ------------------------------------------------------------------ three slots on one source hit three different parameters
    freshSetup (p); setParam (p, "lfo1On", 1);
    setSlot (p, "lfo1", 1, pFreqHz, 0.15f, 0); setSlot (p, "lfo1", 2, pSpread, 0.5f, 1); setSlot (p, "lfo1", 3, pWidth, 0.2f, 0);
    { auto x = render (p, 1000.0, 3.0); bool finite = true; for (float v : x) finite &= std::isfinite (v);
      check ("three slots on one LFO run together (output finite)", finite && powerAt (x, 1000) + powerAt (x, 946) + powerAt (x, 1054) > 0.0); }

    // ------------------------------------------------------------------ envelope follower slot + its section switch
    freshSetup (p); setParam (p, "lfo1On", 0);
    setSlot (p, "env", 1, pFreqHz, 0.3f, 1);                 // louder input -> shift upwards
    auto peakHz = [&] (const std::vector<float>& x) { double best = 0, bp = 0; for (double f = 990; f <= 1100; f += 1.0) { const double pw = powerAt (x, f); if (pw > bp) { bp = pw; best = f; } } return best; };
    { auto x = render (p, 1000.0, 3.0); const double f = peakHz (x); check ("envelope slot (unipolar +): tone pushed up", f > 1010 && f < 1060, String::formatted ("peak %.0f Hz", f)); }
    setParam (p, "envOn", 0);
    { auto x = render (p, 1000.0, 3.0); const double f = peakHz (x); check ("envelope section off: no shift", std::abs (f - 1000.0) < 4.0, String::formatted ("peak %.0f Hz", f)); }

    // ------------------------------------------------------------------ bypass
    p.setCurrentProgram (0);
    setParam (p, "pitchOn", 1); setParam (p, "semis", 7); setParam (p, "freqOn", 1); setParam (p, "freqHz", 200);
    setParam (p, "echoOn", 1); setParam (p, "echo", 1); setParam (p, "feedback", 0.5f); setParam (p, "formantOn", 1); setParam (p, "formantShift", 5);
    setParam (p, "bypass", 1);
    { auto x = render (p, 440.0, 2.0); const int lat = p.getLatencySamples(); double err = 0;
      for (size_t i = 24000; i < x.size(); ++i) err = std::max (err, (double) std::abs (x[i] - 0.5f * (float) std::sin (2.0 * MathConstants<double>::pi * 440.0 * ((double) i - lat) / 48000.0)));
      check ("bypass: latency-aligned dry signal", err < 1e-3, String::formatted ("latency %d samples, max err %.2e", lat, err)); }
    check ("bypass parameter exposed to the host", p.getBypassParameter() == p.apvts.getParameter ("bypass"));
    setParam (p, "bypass", 0);

    // ------------------------------------------------------------------ width
    p.setCurrentProgram (0); setParam (p, "pitchOn", 0); setParam (p, "formantOn", 0);
    {
        auto renderStereo = [&] (float width)
        {
            setParam (p, "width", width);
            AudioBuffer<float> buf (2, 512); double side = 0, mid = 0;
            for (int b = 0; b < 200; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const double t = (double) (b * 512 + i) / 48000.0;
                    buf.setSample (0, i, 0.4f * (float) std::sin (2 * MathConstants<double>::pi * 440 * t));
                    buf.setSample (1, i, 0.4f * (float) std::sin (2 * MathConstants<double>::pi * 660 * t));
                }
                MidiBuffer m; p.processBlock (buf, m);
                if (b >= 100) for (int i = 0; i < 512; ++i) { const double l = buf.getSample (0, i), r = buf.getSample (1, i); side += (l - r) * (l - r) * 0.25; mid += (l + r) * (l + r) * 0.25; }
            }
            return std::make_pair (std::sqrt (side), std::sqrt (mid));
        };
        const auto w0 = renderStereo (0.0f), w1 = renderStereo (1.0f), w2 = renderStereo (2.0f);
        check ("width 0%: mono (no side signal)", w0.first < 1e-3 * w1.first, String::formatted ("side %.4f vs %.2f", w0.first, w1.first));
        check ("width 200%: side doubled, mid unchanged", std::abs (w2.first / w1.first - 2.0) < 0.05 && std::abs (w2.second / w1.second - 1.0) < 0.02,
               String::formatted ("side x%.2f, mid x%.2f", w2.first / w1.first, w2.second / w1.second));
        setParam (p, "width", 1.0f);
    }

    // ------------------------------------------------------------------ factory presets (all of them load and stay finite)
    {
        bool allOk = true; String bad;
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            p.setCurrentProgram (i);
            std::vector<float> x;
            MidiBuffer note; note.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0);
            x = render (p, 300.0, 1.5, 48000.0, 0.5f, &note);
            for (float v : x) if (! std::isfinite (v) || std::abs (v) > 8.0f) { allOk = false; bad = p.getProgramName (i); break; }
        }
        check ("all factory presets render finite audio", allOk, bad);
        p.setCurrentProgram (0);
        for (int i = 0; i < p.getNumPrograms(); ++i) if (p.getProgramName (i) == "Alien Wobble") p.setCurrentProgram (i);
        auto* t = dynamic_cast<AudioParameterChoice*> (p.apvts.getParameter ("lfo1T1"));
        check ("preset fills modulation slots", t->getIndex() == targetIndex (p, pFormantShift) && std::abs (p.apvts.getRawParameterValue ("lfo1D1")->load() - 0.35f) < 1e-3f,
               "slot target: " + t->getCurrentChoiceName());
    }

    // ------------------------------------------------------------------ user presets
    {
        p.setCurrentProgram (0);
        setParam (p, "semis", 5.0f); setSlot (p, "crv", 2, pEcho, 0.7f, 2); p.curveTable[10].store (0.75f);
        const bool saved = p.saveUserPreset ("sf_selftest_preset");
        setParam (p, "semis", -3.0f); setSlot (p, "crv", 2, pEcho, 0.1f, 0); p.curveTable[10].store (-0.5f);
        const auto file = p.getUserPresetDir().getChildFile ("sf_selftest_preset.sfpreset");
        const bool loaded = saved && p.loadUserPreset (file);
        check ("user preset save + load round trip",
               loaded && std::abs (p.apvts.getRawParameterValue ("semis")->load() - 5.0f) < 1e-3f
                      && std::abs (p.apvts.getRawParameterValue ("crvD2")->load() - 0.7f) < 1e-3f
                      && std::abs (p.apvts.getRawParameterValue ("crvP2")->load() - 2.0f) < 1e-3f
                      && std::abs (p.curveTable[10].load() - 0.75f) < 1e-3f && p.presetName == "sf_selftest_preset",
               file.getFullPathName());
        check ("saved preset is listed", p.getUserPresetFiles().contains (file));
        file.deleteFile();
    }

    // ------------------------------------------------------------------ state round trip
    {
        setParam (p, "semis", 9.0f); setSlot (p, "lfo3", 3, pOut, 0.4f, 1);
        MemoryBlock mb; p.getStateInformation (mb);
        setParam (p, "semis", 0.0f); setSlot (p, "lfo3", 3, pOut, 0.0f, 0);
        p.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("plugin state round trip", std::abs (p.apvts.getRawParameterValue ("semis")->load() - 9.0f) < 1e-3f
                                          && std::abs (p.apvts.getRawParameterValue ("lfo3D3")->load() - 0.4f) < 1e-3f);
    }

    // ------------------------------------------------------------------ MIDI learn on a slot-depth knob and a section switch
    {
        p.setCurrentProgram (0);
        const int depthIdx = p.getParamIndex ("lfo2D1"), onIdx = p.getParamIndex ("curveOn");
        auto pump = [] { MessageManager::getInstance()->runDispatchLoopUntil (60); };
        AudioBuffer<float> buf (2, 512); buf.clear();
        auto send = [&] (int cc, int value) { MidiBuffer m; m.addEvent (MidiMessage::controllerEvent (1, cc, value), 0); p.processBlock (buf, m); pump(); };

        p.startLearn (depthIdx); send (21, 64);
        check ("MIDI learn assigns a CC to a slot depth", p.getCcForParam (depthIdx) == 21);
        send (21, 127);  check ("CC drives the slot depth (max)", std::abs (p.apvts.getRawParameterValue ("lfo2D1")->load() - 1.0f) < 1e-3f);
        send (21, 0);    check ("CC drives the slot depth (min)", std::abs (p.apvts.getRawParameterValue ("lfo2D1")->load()) < 1e-3f);

        p.startLearn (onIdx); send (22, 10);
        send (22, 0);   const bool off = p.apvts.getRawParameterValue ("curveOn")->load() < 0.5f;
        send (22, 127); const bool on  = p.apvts.getRawParameterValue ("curveOn")->load() > 0.5f;
        check ("MIDI learn works on section on/off switches", off && on);

        MemoryBlock mb; p.getStateInformation (mb);
        p.clearMapping (depthIdx); pump();
        p.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("MIDI mappings are saved with the state", p.getCcForParam (depthIdx) == 21 && p.getCcForParam (onIdx) == 22);
    }


    // ================================================================== v0.3 =====================================================
    // ------------------------------------------------------------------ every parameter id resolves; target menu contains the new targets
    {
        bool allThere = true; String bad;
        for (int i = 0; i < kNumParams; ++i) if (p.apvts.getParameter (kParamInfo[i].id) == nullptr) { allThere = false; bad = kParamInfo[i].id; }
        auto* menu = dynamic_cast<AudioParameterChoice*> (p.apvts.getParameter ("lfo1T1"));
        check ("all parameter ids exist", allThere, bad);
        check ("slot menu offers the new v0.3 targets", menu != nullptr && menu->choices.contains ("Formant: Grit") && menu->choices.contains ("Filter: Low Cut")
                                                      && menu->choices.contains ("Formant: Character") && menu->choices.contains ("Pitch: Mix"), String (menu != nullptr ? menu->choices.size() : 0) + " entries");
    }

    // ------------------------------------------------------------------ module order changes the sound (pitch +12 st then +160 Hz = 1040 Hz; reversed = 1200 Hz)
    {
        p.setCurrentProgram (0);
        setParam (p, "pitchOn", 1); setParam (p, "semis", 12); setParam (p, "freqOn", 1); setParam (p, "freqHz", 160);
        auto domHz = [&] (const std::vector<float>& x) { double best = 0, bp = 0; for (double f = 900; f <= 1300; f += 2.0) { const double pw = powerAt (x, f); if (pw > bp) { bp = pw; best = f; } } return best; };
        const auto a = render (p, 440.0, 3.0);
        p.setChainOrder ({ sf::ModFreq, sf::ModPitch, sf::ModFormant, sf::ModDelay, sf::ModFilter });
        const auto b = render (p, 440.0, 3.0);
        const double fa = domHz (a), fb = domHz (b);
        check ("chain order Pitch > Freq = 1040 Hz", std::abs (fa - 1040.0) < 10.0, String::formatted ("%.0f Hz", fa));
        check ("chain order Freq > Pitch = 1200 Hz", std::abs (fb - 1200.0) < 10.0, String::formatted ("%.0f Hz", fb));

        p.setChainOrder ({ 0, 0, 1, 2, 3 });     // not a permutation: ignored
        check ("invalid chain order is ignored", p.getChainOrder()[0] == sf::ModFreq && p.getChainOrder()[1] == sf::ModPitch);

        MemoryBlock mb; p.getStateInformation (mb);
        p.setChainOrder ({ sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter });
        p.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("chain order is saved in the plugin state", p.getChainOrder()[0] == sf::ModFreq && p.getChainOrder()[1] == sf::ModPitch);

        p.saveUserPreset ("sf_selftest_order");
        p.setChainOrder ({ sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter });
        const auto f = p.getUserPresetDir().getChildFile ("sf_selftest_order.sfpreset");
        p.loadUserPreset (f); f.deleteFile();
        check ("chain order is saved in user presets", p.getChainOrder()[0] == sf::ModFreq && p.getChainOrder()[1] == sf::ModPitch);

        for (int i = 0; i < p.getNumPrograms(); ++i) if (p.getProgramName (i).startsWith ("Chain:")) p.setCurrentProgram (i);
        const auto o = p.getChainOrder();
        check ("factory preset sets Formant > Delay > Freq > Pitch", o[0] == sf::ModFormant && o[1] == sf::ModDelay && o[2] == sf::ModFreq && o[3] == sf::ModPitch);
        p.setCurrentProgram (0);
        check ("loading another preset restores the default order", p.getChainOrder()[0] == sf::ModPitch && p.getChainOrder()[4] == sf::ModFilter);
    }

    // ------------------------------------------------------------------ tempo-synced delay (host tempo defaults to 120 bpm): 1/4 note = 500 ms, dotted 750, triplet 333.3
    {
        auto echoSpacing = [&] (int mode)
        {
            p.setCurrentProgram (0);
            setParam (p, "pitchOn", 0); setParam (p, "echoOn", 1); setParam (p, "echo", 1); setParam (p, "feedback", 0); setParam (p, "delayMode", (float) mode); setParam (p, "delayDiv", 2);
            AudioBuffer<float> buf (2, 512); std::vector<float> out;
            for (int b = 0; b < 100 + 160; ++b)               // 100 silent blocks first so the delay-time smoother has settled
            {
                buf.clear(); if (b == 100) { buf.setSample (0, 100, 1.0f); buf.setSample (1, 100, 1.0f); }
                MidiBuffer m; p.processBlock (buf, m);
                if (b >= 100) for (int i = 0; i < 512; ++i) out.push_back (buf.getSample (0, i));
            }
            const int lat = p.getLatencySamples();
            auto peakNear = [&] (int centre, int radius) { int best = centre; float bv = 0; for (int i = centre - radius; i <= centre + radius; ++i) if (std::abs (out[(size_t) i]) > bv) { bv = std::abs (out[(size_t) i]); best = i; } return best; };
            const int c2 = 100 + lat + (mode == 1 ? 24000 : mode == 2 ? 36000 : 16000);
            if (SystemStats::getEnvironmentVariable ("SF_DEBUG", {}).isNotEmpty())
            {
                for (int c : { 100 + lat, c2 }) { std::printf ("mode %d around %d:", mode, c); for (int i = c - 8; i <= c + 8; ++i) if (std::abs (out[(size_t) i]) > 0.01f) std::printf (" [%d]=%.3f", i, out[(size_t) i]); std::printf ("\n"); }
            }
            return peakNear (c2, 40) - peakNear (100 + lat, 40);
        };
        const int n = echoSpacing (1), d = echoSpacing (2), t = echoSpacing (3);
        check ("delay Note 1/4 = 500 ms", std::abs (n - 24000) <= 2, String (n) + " samples");
        check ("delay Dotted 1/4 = 750 ms", std::abs (d - 36000) <= 2, String (d) + " samples");
        check ("delay Triplet 1/4 = 333 ms", std::abs (t - 16000) <= 2, String (t) + " samples");
    }

    // ------------------------------------------------------------------ LFO 3 delay (note-on restarts it; neutral until the delay has passed)
    {
        auto runLfo3 = [&] (float delayMs)
        {
            p.setCurrentProgram (0);
            setParam (p, "lfo3Shape", 0); setParam (p, "lfo3Rate", 5); setParam (p, "lfo3Delay", delayMs);
            setSlot (p, "lfo3", 1, pSemis, 0.2f, 0);
            AudioBuffer<float> buf (2, 512);
            // a few silent blocks first so the detector is armed, then a note-on with a click of input
            double tNeutral = 0, tFirstMove = -1;
            for (int b = 0; b < 200; ++b)
            {
                buf.clear(); MidiBuffer m;
                if (b == 4) { m.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 0); }
                p.processBlock (buf, m);
                const double t = (double) (b - 4) * 512.0 / 48000.0;
                if (b >= 4 && std::abs (p.lfo3Value.load()) > 0.05f && tFirstMove < 0) tFirstMove = t;
                if (b >= 4 && std::abs (p.lfo3Value.load()) <= 0.05f) tNeutral = t;
            }
            return std::make_pair (tFirstMove, tNeutral);
        };
        const auto fr = runLfo3 (0.0f);
        const auto dl = runLfo3 (1000.0f);
        check ("LFO 3 delay 0: LFO runs immediately", fr.first >= 0 && fr.first < 0.2, String::formatted ("first movement at %.2f s", fr.first));
        check ("LFO 3 delay 1000 ms: neutral for about a second", dl.first > 0.95 && dl.first < 1.35, String::formatted ("first movement at %.2f s", dl.first));
    }

    // ------------------------------------------------------------------ randomiser + locks
    {
        p.setCurrentProgram (0);
        setParam (p, "mix", 0.77f); setParam (p, "width", 1.3f); setParam (p, "outDb", -2.0f); setParam (p, "bypass", 0);
        setParam (p, "semis", 5.0f); setParam (p, "pitchMix", 0.9f); setParam (p, "formantShift", -7.0f); setParam (p, "charAmount", 0.3f);
        p.shuffleOrderOnRandom.store (true);
        p.setLocked (sf::ModPitch, true); p.setLocked (sf::ModFormant, true);
        const auto before = p.getChainOrder();
        auto posOf = [] (const ShiftForgeProcessor::ChainOrder& o, int m) { return (int) (std::find (o.begin(), o.end(), m) - o.begin()); };

        bool lockedOk = true, outOk = true, changed = false, orderMoved = false, lockedPosOk = true, validRange = true;
        for (int it = 0; it < 40; ++it)
        {
            p.randomise();
            auto v = [&] (const char* id) { return p.apvts.getRawParameterValue (id)->load(); };
            lockedOk &= v ("semis") == 5.0f && v ("pitchOn") > 0.5f && std::abs (v ("pitchMix") - 0.9f) < 1e-3f && v ("formantShift") == -7.0f && std::abs (v ("charAmount") - 0.3f) < 1e-3f && v ("formantOn") < 0.5f;
            outOk &= std::abs (v ("mix") - 0.77f) < 1e-3f && std::abs (v ("width") - 1.3f) < 1e-3f && std::abs (v ("outDb") + 2.0f) < 1e-3f && v ("bypass") < 0.5f;
            changed |= v ("freqHz") != 0.0f || v ("lowCutHz") != 20.0f || v ("feedback") != 0.0f;
            const auto o = p.getChainOrder();
            orderMoved |= o != before;
            lockedPosOk &= posOf (o, sf::ModPitch) == posOf (before, sf::ModPitch) && posOf (o, sf::ModFormant) == posOf (before, sf::ModFormant);
            validRange &= v ("lowCutHz") < v ("highCutHz") && v ("feedback") <= 0.65f + 1e-3f;
        }
        check ("randomiser leaves locked modules untouched", lockedOk);
        check ("randomiser never touches the output section / bypass", outOk);
        check ("randomiser changes the unlocked modules", changed);
        check ("randomiser: shuffle order moves only unlocked modules", orderMoved && lockedPosOk);
        check ("randomiser values stay in sensible ranges", validRange);

        MemoryBlock mb; p.getStateInformation (mb);
        p.setLocked (sf::ModPitch, false); p.setLocked (sf::ModFormant, false);
        p.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("lock state is saved with the plugin state", p.isLocked (sf::ModPitch) && p.isLocked (sf::ModFormant) && ! p.isLocked (sf::ModDelay) && p.shuffleOrderOnRandom.load());

        for (int m = 0; m < sf::kNumChain; ++m) p.setLocked (m, true);
        float snap[kNumParams]; for (int i = 0; i < kNumParams; ++i) snap[i] = p.apvts.getRawParameterValue (kParamInfo[i].id)->load();
        p.randomise();
        bool same = true; for (int i = 0; i < kNumParams; ++i) same &= snap[i] == p.apvts.getRawParameterValue (kParamInfo[i].id)->load();
        check ("everything locked: randomise changes nothing", same);
        for (int m = 0; m < sf::kNumChain; ++m) p.setLocked (m, false);
        p.shuffleOrderOnRandom.store (false);
        p.setChainOrder ({ sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter });
    }

    // ------------------------------------------------------------------ drag & drop routing: assignModulation / routes shown as rings
    {
        p.setCurrentProgram (0);
        check ("drop LFO 1 on Pitch -> slot 1", p.assignModulation (0, pSemis) == 0);
        check ("dropping the same source again keeps the slot", p.assignModulation (0, pSemis) == 0);
        check ("second target -> slot 2", p.assignModulation (0, pFreqHz) == 1);
        check ("third target -> slot 3", p.assignModulation (0, pWidth) == 2);
        check ("fourth target: no free slot", p.assignModulation (0, pOut) == -1);
        check ("a non-target control is refused", p.assignModulation (1, pLfo3Shape) == -1 && ! p.isModTarget (pBypass));

        auto routes = p.getRoutes (pSemis);
        check ("ring: bipolar slot spans both sides", routes.size() == 1 && routes[0].src == 0 && std::abs (routes[0].lo + 0.35f) < 1e-3f && std::abs (routes[0].hi - 0.35f) < 1e-3f);
        setParam (p, "lfo1P1", 1);
        routes = p.getRoutes (pSemis);
        check ("ring: uni (+) spans upwards only", routes.size() == 1 && routes[0].lo == 0.0f && routes[0].hi > 0.3f);
        setParam (p, "lfo1P1", 2);
        routes = p.getRoutes (pSemis);
        check ("ring: uni (-) spans downwards only", routes.size() == 1 && routes[0].hi == 0.0f && routes[0].lo < -0.3f);

        setParam (p, "lfo1ToPitch", 6.0f);
        routes = p.getRoutes (pSemis);
        bool haveDirect = false; for (auto& r : routes) if (! r.viaSlot) haveDirect = std::abs (r.hi - 0.125f) < 1e-3f && std::abs (r.lo + 0.125f) < 1e-3f;
        check ("ring: the LFO's own '> Pitch' amount shows on the Pitch knob (+-6 st of 48)", haveDirect);

        setParam (p, "lfo1On", 0);
        check ("ring disappears when the source is switched off", p.getRoutes (pSemis).empty());
        setParam (p, "lfo1On", 1);
        p.removeModulation (0, pSemis); setParam (p, "lfo1ToPitch", 0.0f);
        check ("removing the modulation clears the ring", p.getRoutes (pSemis).empty() && p.getRoutes (pFreqHz).size() == 1);
        check ("a freed slot can be used again", p.assignModulation (0, pOut) == 0);
        p.setCurrentProgram (0);
    }

    // ------------------------------------------------------------------ the editor: module boxes move with the order; drop; bypass greying
    {
        p.setCurrentProgram (0);
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        auto& ui = static_cast<ShiftForgeEditor*> (ed.get())->getPanel();
        MessageManager::getInstance()->runDispatchLoopUntil (100);

        check ("modules start in the default order", ui.getModulePanel (sf::ModPitch)->getX() == MainPanel::kMargin
                                                   && ui.getModulePanel (sf::ModFilter)->getX() == MainPanel::kMargin + 4 * (MainPanel::kModW + MainPanel::kModGap));
        ui.moveModule (sf::ModFormant, 0);
        check ("moveModule: Formant to the front", p.getChainOrder()[0] == sf::ModFormant && p.getChainOrder()[1] == sf::ModPitch);
        check ("boxes follow the order", ui.getModulePanel (sf::ModFormant)->getX() == MainPanel::kMargin
                                       && ui.getModulePanel (sf::ModPitch)->getX() == MainPanel::kMargin + MainPanel::kModW + MainPanel::kModGap);
        ui.moveModule (sf::ModFormant, 4);
        check ("moveModule: to the end", p.getChainOrder()[4] == sf::ModFormant && p.getChainOrder()[0] == sf::ModPitch);

        p.setChainOrder ({ sf::ModDelay, sf::ModFilter, sf::ModFreq, sf::ModFormant, sf::ModPitch });      // e.g. a preset or the randomiser changes it
        MessageManager::getInstance()->runDispatchLoopUntil (400);
        check ("UI follows an order change made elsewhere", ui.getModulePanel (sf::ModDelay)->getX() == MainPanel::kMargin
                                                          && ui.getModulePanel (sf::ModPitch)->getX() == MainPanel::kMargin + 4 * (MainPanel::kModW + MainPanel::kModGap));
        p.setChainOrder ({ sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter });

        MessageManager::getInstance()->runDispatchLoopUntil (300);        // let the boxes settle after the order changes above
        // a real press / drag / release sequence on the module's name strip (Pitch, box 1 -> dragged over box 4)
        {
            DragHandle* handle = nullptr;
            auto* pitchBox = ui.getModulePanel (sf::ModPitch);
            for (int i = 0; i < pitchBox->getNumChildComponents(); ++i) if (auto* h = dynamic_cast<DragHandle*> (pitchBox->getChildComponent (i))) handle = h;
            check ("module boxes have a draggable name strip", handle != nullptr);
            if (handle != nullptr)
            {
                auto mouse = Desktop::getInstance().getMainMouseSource();
                auto ev = [&] (Point<float> inPanel, Point<float> downInPanel)
                {
                    const auto pos = handle->getLocalPoint (&ui, inPanel), down = handle->getLocalPoint (&ui, downInPanel);
                    return MouseEvent (mouse, pos, ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, handle, handle, Time::getCurrentTime(), down, Time::getCurrentTime(), 1, true);
                };
                const float y = (float) MainPanel::kRowY + 14.0f, startX = (float) MainPanel::kMargin + 70.0f;
                const float slot3X = startX + 3.0f * (float) (MainPanel::kModW + MainPanel::kModGap);
                handle->mouseDown (ev ({ startX, y }, { startX, y }));
                handle->mouseDrag (ev ({ startX + 100.0f, y }, { startX, y }));
                check ("while dragging, the next box slides left to make room", p.getChainOrder()[0] == sf::ModPitch);          // not committed yet
                handle->mouseDrag (ev ({ slot3X, y }, { startX, y }));
                handle->mouseUp   (ev ({ slot3X, y }, { startX, y }));
                const auto o = p.getChainOrder();
                if (SystemStats::getEnvironmentVariable ("SF_DEBUG", {}).isNotEmpty())
                    std::printf ("order after drag: %d %d %d %d %d, pitch box x=%d\n", o[0], o[1], o[2], o[3], o[4], pitchBox->getX());
                check ("dragging a module by its name changes the chain order", o[3] == sf::ModPitch && o[0] == sf::ModFormant && o[1] == sf::ModFreq && o[2] == sf::ModDelay && o[4] == sf::ModFilter);
                MessageManager::getInstance()->runDispatchLoopUntil (300);
                check ("the dragged box settles in its new slot", pitchBox->getX() == MainPanel::kMargin + 3 * (MainPanel::kModW + MainPanel::kModGap));
                p.setChainOrder ({ sf::ModPitch, sf::ModFormant, sf::ModFreq, sf::ModDelay, sf::ModFilter });
                MessageManager::getInstance()->runDispatchLoopUntil (300);
            }
        }

        check ("drop on a knob assigns the slot", ui.dropSource (2, "cents") && p.getRoutes (pCents).size() == 1 && p.getRoutes (pCents)[0].src == 2);
        check ("drop on a non-target is refused", ! ui.dropSource (0, "bypass"));

        check ("modules are not grey while running", ! ui.getModulePanel (sf::ModPitch)->isGrey());
        setParam (p, "bypass", 1);
        MessageManager::getInstance()->runDispatchLoopUntil (200);
        check ("bypass greys every module", ui.getModulePanel (sf::ModPitch)->isGrey() && ui.getModulePanel (sf::ModFilter)->isGrey());
        setParam (p, "bypass", 0);
        MessageManager::getInstance()->runDispatchLoopUntil (200);
        check ("leaving bypass restores the modules", ! ui.getModulePanel (sf::ModPitch)->isGrey());
        ed.reset();
        p.setCurrentProgram (0);
    }

    // Optional: render the editor to a PNG (SF_SNAPSHOT=/path/out.png) to eyeball the layout headlessly.
    if (const auto path = SystemStats::getEnvironmentVariable ("SF_SNAPSHOT", {}); path.isNotEmpty())
    {
        for (int i = 0; i < p.getNumPrograms(); ++i) if (p.getProgramName (i) == "Chain: Formant > Delay > Freq > Pitch") p.setCurrentProgram (i);
        p.assignModulation (0, pSemis); setParam (p, "lfo1Shape", 1); setParam (p, "lfo1Rate", 1.0f);
        p.assignModulation (3, pCharAmount); setParam (p, "envD1", 0.4f); setParam (p, "envP1", 1);
        p.assignModulation (2, pFreqHz); setParam (p, "lfo3Delay", 600);
        p.setLocked (sf::ModDelay, true);
        render (p, 220.0, 2.0);
        auto snap = [&] (const File& out)
        {
            std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
            MessageManager::getInstance()->runDispatchLoopUntil (400);
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            out.deleteFile();
            FileOutputStream fo (out); PNGImageFormat png; png.writeImageToStream (img, fo);
            std::printf ("snapshot %dx%d -> %s\n", img.getWidth(), img.getHeight(), out.getFullPathName().toRawUTF8());
        };
        File out (path);
        snap (out);
        setParam (p, "bypass", 1);
        snap (out.getSiblingFile (out.getFileNameWithoutExtension() + "_bypass.png"));
    }

    std::printf (failures == 0 ? "ALL PASS\n" : "SOME FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
