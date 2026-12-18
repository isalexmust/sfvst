// Offline test of the real ShiftForgeProcessor (parameters, modulation slots, presets, MIDI learn, bypass).
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <cmath>
using namespace juce;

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

    // Optional: render the editor to a PNG (SF_SNAPSHOT=/path/out.png) to eyeball the layout headlessly.
    if (const auto path = SystemStats::getEnvironmentVariable ("SF_SNAPSHOT", {}); path.isNotEmpty())
    {
        for (int i = 0; i < p.getNumPrograms(); ++i) if (p.getProgramName (i) == "Breathing Creature") p.setCurrentProgram (i);
        setSlot (p, "env", 1, pFormantShift, 0.4f, 1);
        render (p, 220.0, 2.0);
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        MessageManager::getInstance()->runDispatchLoopUntil (300);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File out (path); out.deleteFile();
        FileOutputStream fo (out); PNGImageFormat png; png.writeImageToStream (img, fo);
        std::printf ("snapshot %dx%d -> %s\n", img.getWidth(), img.getHeight(), path.toRawUTF8());
    }

    std::printf (failures == 0 ? "ALL PASS\n" : "SOME FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
