// Offline DSP tests: renders test signals through sf::Engine and writes raw float32 files for analysis.
#include "../Source/Dsp.h"
#include <array>
#include <cstdio>
#include <random>
#include <string>
using namespace sf;

static std::array<std::atomic<float>, kCurvePoints> gTable;

static int render (const std::string& name, const Params& p, const std::vector<float>& inL, const std::vector<float>& inR, double sr)
{
    Engine e; e.prepare (sr);
    std::vector<float> l = inL, r = inR;
    const int block = 256;
    for (size_t i = 0; i < l.size(); i += block)
        e.process (l.data() + i, r.data() + i, (int) std::min<size_t> (block, l.size() - i), p);
    FILE* f = fopen (("/tmp/" + name + ".f32").c_str(), "wb");
    fwrite (l.data(), 4, l.size(), f); fwrite (r.data(), 4, r.size(), f); fclose (f);
    return e.latencySamples();
}

static std::vector<float> sine (double hz, double sr, int n, float amp = 0.5f)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = amp * (float) std::sin (kTwoPi * hz * i / sr);
    return v;
}

int main()
{
    const double sr = 48000.0; const int N = (int) (sr * 2);
    auto s1k = sine (1000, sr, N), s440 = sine (440, sr, N), s660 = sine (660, sr, N);
    for (auto& v : gTable) v.store (1.0f);

    FILE* lf = fopen ("/tmp/latency.txt", "w");
    { Params p; p.freqOn = true; p.freqHz = 300;  render ("fs_up300", p, s1k, s1k, sr); }
    { Params p; p.freqOn = true; p.freqHz = -300; render ("fs_dn300", p, s1k, s1k, sr); }
    { Params p; p.freqOn = true; p.freqHz = 100; p.spread = 1.0f; render ("fs_spread", p, s1k, s1k, sr); }
    { Params p; p.pitchOn = true; p.semis = 12;  render ("ps_up12", p, s440, s440, sr); }
    { Params p; p.pitchOn = true; p.semis = -12; render ("ps_dn12", p, s440, s440, sr); }
    { Params p; p.pitchOn = true; p.semis = 7;   render ("ps_up7", p, s440, s440, sr); }
    { Params p; p.pitchOn = true; p.semis = 12; p.grainMs = 30; render ("ps_up12_g30", p, s440, s440, sr); }
    { Params p; int L = render ("bypass", p, s440, s660, sr); fprintf (lf, "%d\n", L); }

    // latency / impulse response of the bypassed chain
    { std::vector<float> imp ((size_t) N, 0.0f); imp[1000] = 1.0f; Params p; render ("impulse", p, imp, imp, sr); }

    // echo switched off must equal bypass even with echo + feedback dialled in
    { Params p; p.echoOn = false; p.echo = 1.0f; p.feedback = 0.9f; p.delayMs = 100; render ("echo_off", p, s440, s660, sr); }
    // echo on actually produces repeats (burst then silence)
    {
        std::vector<float> burst ((size_t) N, 0.0f); auto s = sine (440, sr, 4800); std::copy (s.begin(), s.end(), burst.begin());
        Params p; p.echoOn = true; p.echo = 1.0f; p.feedback = 0.5f; p.delayMs = 300; render ("echo_on", p, burst, burst, sr);
    }

    // stereo width of the processed signal
    { Params p; p.width = 0.0f; render ("width0", p, s440, s660, sr); }
    { Params p; p.width = 1.5f; render ("width150", p, s440, s660, sr); }

    // formant shifter on a synthetic "voice": 100 Hz pulse train through an 800 Hz resonator
    {
        const double f0 = 100.0, fc = 800.0, Q = 4.0;
        const int NF = (int) (sr * 3);
        std::vector<float> src ((size_t) NF, 0.0f);
        const double w0 = kTwoPi * fc / sr, alpha = std::sin (w0) / (2 * Q);
        const double b0 = alpha, b2 = -alpha, a0 = 1 + alpha, a1 = -2 * std::cos (w0), a2 = 1 - alpha;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0; const int period = (int) std::lround (sr / f0);
        for (int i = 0; i < NF; ++i)
        {
            const double x = (i % period == 0) ? 1.0 : 0.0;
            const double y = (b0 * x + b2 * x2 - a1 * y1 - a2 * y2) / a0;
            x2 = x1; x1 = x; y2 = y1; y1 = y; src[(size_t) i] = (float) (y * 0.5);
        }
        for (float& v : src) v *= 1.0f;
        { Params p; p.formantOn = true; p.formantShift = 0;   render ("fm_0",   p, src, src, sr); }
        { Params p; p.formantOn = true; p.formantShift = 12;  render ("fm_up",  p, src, src, sr); }
        { Params p; p.formantOn = true; p.formantShift = -12; render ("fm_dn",  p, src, src, sr); }
        { Params p; p.formantOn = true; p.formantShift = 24;  render ("fm_up24", p, src, src, sr); }
        { Params p; p.formantOn = true; p.formantShift = -24; render ("fm_dn24", p, src, src, sr); }
        { Params p; render ("fm_ref", p, src, src, sr); }
        FILE* sf = fopen ("/tmp/fm_src.f32", "wb"); fwrite (src.data(), 4, src.size(), sf); fclose (sf);
    }

    // curve: loop mode with a constant +1 curve and +12 st routing == pitch +12
    { Params p; p.pitchOn = true; p.curve = gTable.data(); p.curveMode = 0; p.curveToPitch = 12; render ("curve_loop", p, s440, s440, sr); }
    // curve: trigger mode -- silence, then a tone; modulation should only be active after the trigger
    {
        const int NT = (int) (sr * 4);
        std::vector<float> in ((size_t) NT, 0.0f); auto s = sine (440, sr, NT - 48000); std::copy (s.begin(), s.end(), in.begin() + 48000);
        Params p; p.pitchOn = true; p.curve = gTable.data(); p.curveMode = 1; p.curveTimeMs = 1500; p.curveToPitch = 12; p.curveThreshDb = -30;
        render ("curve_trig", p, in, in, sr);
    }


    // ---- section on/off flags and global bypass
    { Params p; p.pitchOn = true; p.semis = 7; p.freqOn = true; p.freqHz = 200; p.echo = 1.0f; p.feedback = 0.5f; p.delayMs = 120; p.bypass = true;
      render ("bypass_on", p, s440, s660, sr); }
    // LFO 1 (square, +-300 Hz on the freq shifter): active vs. switched off
    { Params p; p.freqOn = true; p.freqHz = 0; p.lfo1Shape = Lfo::Square; p.lfo1Rate = 2; p.lfo1ToFreq = 300; render ("lfo1_on", p, s1k, s1k, sr);
      p.lfo1On = false; render ("lfo1_off", p, s1k, s1k, sr); }
    // envelope follower -> freq shift: active vs. off
    { Params p; p.freqOn = true; p.freqHz = 0; p.envSensDb = 12; p.envToFreq = 500; p.envAttackMs = 1; render ("env_on", p, s1k, s1k, sr);
      p.envOn = false; render ("env_off", p, s1k, s1k, sr); }
    // curve section switched off (loop, constant +1, +12 st) must not modulate
    { Params p; p.pitchOn = true; p.curve = gTable.data(); p.curveMode = 0; p.curveToPitch = 12; p.curveOn = false; render ("curve_off", p, s440, s440, sr); }

    // ---- slot polarity mapping (used by the processor's modulation matrix)
    {
        FILE* mf = fopen ("/tmp/modmap.txt", "w");
        const float vals[] = { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f };
        for (int bip = 1; bip >= 0; --bip)
            for (int pol = 0; pol < 3; ++pol)
                for (float v : vals) fprintf (mf, "%d %d %.3f %.4f\n", bip, pol, v, modMap (v, bip != 0, pol));
        fclose (mf);
    }


    // ---- reorderable chain: pitch +12 st then freq +160 Hz  vs  freq +160 Hz then pitch +12 st
    {
        Params p; p.pitchOn = true; p.semis = 12; p.freqOn = true; p.freqHz = 160;
        render ("chain_pf", p, s440, s440, sr);                                   // default order: 440 -> 880 -> 1040 Hz
        p.order[0] = ModFreq; p.order[1] = ModFormant; p.order[2] = ModPitch;     // freq first: 440 -> 600 -> 1200 Hz
        render ("chain_fp", p, s440, s440, sr);
    }

    // ---- character profiles (white noise through the formant stage, profile at 100 % vs 0 %)
    {
        std::mt19937 rng (7); std::uniform_real_distribution<float> d (-0.3f, 0.3f);
        std::vector<float> nz ((size_t) N * 2); for (auto& v : nz) v = d (rng);
        { Params p; p.formantOn = true; p.charAmount = 0.0f; render ("char_ref", p, nz, nz, sr); }
        int tel = -1, bottle = -1, ogre = -1;
        for (int i = 0; i < kNumProfiles; ++i) { const std::string n = kProfiles[i].name; if (n == "Telephone") tel = i; if (n == "Bottle") bottle = i; if (n == "Ogre") ogre = i; }
        { Params p; p.formantOn = true; p.charProfile = tel;    p.charAmount = 1.0f; render ("char_tel",    p, nz, nz, sr); }
        { Params p; p.formantOn = true; p.charProfile = bottle; p.charAmount = 1.0f; render ("char_bottle", p, nz, nz, sr); }
        { Params p; p.formantOn = true; p.charProfile = ogre;   p.charAmount = 0.5f; render ("char_ogre",   p, nz, nz, sr); }
        FILE* pf = fopen ("/tmp/profiles.txt", "w");
        std::vector<float> db ((size_t) 1025);
        for (int i = 0; i < kNumProfiles; ++i)
        {
            profileResponseDb (kProfiles[i], 2048, sr, db.data());
            float lo = 1e9f, hi = -1e9f; for (float v : db) { lo = std::min (lo, v); hi = std::max (hi, v); }
            fprintf (pf, "%d %s %.2f %.2f\n", i, kProfiles[i].name, lo, hi);
        }
        fclose (pf);
    }

    // ---- grit: 220 Hz sine through the formant module's saturator
    {
        auto s220 = sine (220, sr, N, 0.3f);
        { Params p; p.formantOn = true; p.grit = 0.0f; render ("grit_0",   p, s220, s220, sr); }
        { Params p; p.formantOn = true; p.grit = 0.3f; render ("grit_30",  p, s220, s220, sr); }
        { Params p; p.formantOn = true; p.grit = 0.6f; render ("grit_60",  p, s220, s220, sr); }
        { Params p; p.formantOn = true; p.grit = 1.0f; render ("grit_100", p, s220, s220, sr); }
    }

    // ---- cut filters: white noise, low cut at 1 kHz / high cut at 8 kHz, each slope
    {
        std::mt19937 rng (11); std::uniform_real_distribution<float> d (-0.3f, 0.3f);
        std::vector<float> nz ((size_t) N * 2); for (auto& v : nz) v = d (rng);
        { Params p; p.filterOn = false; render ("cut_ref", p, nz, nz, sr); }
        for (int sl = 0; sl < 7; ++sl)
        {
            Params p; p.filterOn = true; p.lowCutHz = 1000; p.lowCutSlope = sl; render (("lowcut_" + std::to_string (sl)).c_str(), p, nz, nz, sr);
            Params q; q.filterOn = true; q.highCutHz = 8000; q.highCutSlope = sl; render (("highcut_" + std::to_string (sl)).c_str(), q, nz, nz, sr);
        }
        { Params p; p.filterOn = true; p.lowCutHz = 1000; p.lowCutSlope = 3; p.filterMix = 0.5f; render ("cut_mix50", p, nz, nz, sr); }
        { Params p; p.filterOn = true; p.lowCutHz = 25; p.lowCutSlope = 6; p.highCutHz = 21000; p.highCutSlope = 6; render ("cut_extreme", p, nz, nz, sr); }
    }

    // ---- tempo-synced delay: impulse + echo, notes / dotted / triplet at 120 bpm, and feedback repeats on the grid
    {
        std::vector<float> imp ((size_t) (sr * 6), 0.0f); imp[1000] = 1.0f;
        struct Case { const char* name; int mode, div; };
        const Case cases[] = { { "dly_ms", 0, 2 }, { "dly_note4", 1, 2 }, { "dly_dot4", 2, 2 }, { "dly_trip4", 3, 2 }, { "dly_note8", 1, 3 }, { "dly_note1", 1, 0 } };
        for (auto& c : cases) { Params p; p.echoOn = true; p.echo = 1.0f; p.delayMs = 250; p.delayMode = c.mode; p.delayDiv = c.div; p.bpm = 120.0; render (c.name, p, imp, imp, sr); }
        // delay time changed while running (250 ms -> 1/4 note = 500 ms): the echo must still land exactly on the new time once settled
        {
            Engine e; e.prepare (sr);
            std::vector<float> l = imp, r = imp;
            Params p; p.echoOn = true; p.echo = 1.0f; p.delayMs = 250; p.bpm = 120.0;
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            const size_t change = (size_t) (sr * 1.0), impulseAt = (size_t) (sr * 3.0);
            l[impulseAt] = r[impulseAt] = 1.0f;
            for (size_t i = 0; i < l.size(); i += 256)
            {
                if (i >= change) { p.delayMode = 1; p.delayDiv = 2; }
                e.process (l.data() + i, r.data() + i, (int) std::min<size_t> (256, l.size() - i), p);
            }
            FILE* f = fopen ("/tmp/dly_retime.f32", "wb"); fwrite (l.data(), 4, l.size(), f); fwrite (r.data(), 4, r.size(), f); fclose (f);
        }
        { Params p; p.echoOn = true; p.echo = 1.0f; p.feedback = 0.6f; p.delayMode = 1; p.delayDiv = 2; p.bpm = 120.0; render ("dly_fb", p, imp, imp, sr); }
        { Params p; p.echoOn = true; p.echo = 1.0f; p.feedback = 0.6f; p.delayMode = 1; p.delayDiv = 2; p.bpm = 120.0;
          p.order[0] = ModDelay; p.order[1] = ModPitch; p.order[2] = ModFormant; p.order[3] = ModFreq; p.order[4] = ModFilter;
          render ("dly_fb_first", p, imp, imp, sr); }
    }

    // ---- per-module mix
    { Params p; p.freqOn = true; p.freqHz = 300; p.freqMix = 0.5f; render ("freq_mix50", p, s1k, s1k, sr); }
    { Params p; p.pitchOn = true; p.semis = 12; p.pitchMix = 0.0f; render ("pitch_mix0", p, s440, s440, sr); }
    { Params p; p.formantOn = true; p.formantShift = 12; p.formantMix = 0.0f; p.grit = 1.0f; p.charAmount = 1.0f; render ("form_mix0", p, s440, s440, sr); }

    // ---- everything on, brickwall filters, shuffled order, extreme modulation (noise)
    {
        std::mt19937 rng (3); std::uniform_real_distribution<float> d (-1.0f, 1.0f);
        std::vector<float> nz ((size_t) N * 2, 0.0f); for (size_t i = 0; i < nz.size(); ++i) nz[i] = (i % 24000 < 4800) ? d (rng) : 0.0f;
        Params p; p.pitchOn = p.freqOn = p.formantOn = p.echoOn = p.filterOn = true;
        p.semis = 9; p.freqHz = 80; p.formantShift = -20; p.charProfile = 30; p.charAmount = 1.0f; p.grit = 1.0f;
        p.lowCutHz = 40; p.lowCutSlope = 6; p.highCutHz = 9000; p.highCutSlope = 6; p.delayMode = 3; p.delayDiv = 4; p.feedback = 0.95f; p.echo = 1.0f; p.bpm = 90;
        p.lfo1Shape = Lfo::SampleHold; p.lfo1Rate = 30; p.lfo1ToPitch = 24; p.lfo1ToFreq = 2000; p.envToPitch = 24; p.envSensDb = 30;
        const int orders[3][5] = { { 4, 3, 2, 1, 0 }, { 3, 1, 4, 0, 2 }, { 1, 0, 3, 4, 2 } };
        for (int o = 0; o < 3; ++o) { for (int k = 0; k < 5; ++k) p.order[k] = orders[o][k]; render (("stress_all" + std::to_string (o)).c_str(), p, nz, nz, sr); }
    }

    // Stress: noise bursts, max feedback, shimmer + formant + freq shift + all modulation
    {
        std::mt19937 rng (1); std::uniform_real_distribution<float> d (-1.0f, 1.0f);
        std::vector<float> nz ((size_t) N, 0.0f);
        for (int i = 0; i < (int) (0.2 * sr); ++i) nz[(size_t) i] = d (rng);
        Params p; p.pitchOn = true; p.freqOn = true; p.formantOn = true; p.semis = 12; p.freqHz = 37; p.formantShift = -7; p.delayMs = 120;
        p.feedback = 0.95f; p.echo = 1.0f; p.width = 1.5f;
        p.lfo1Shape = Lfo::SampleHold; p.lfo1Rate = 30; p.lfo1ToPitch = 24; p.lfo1ToFreq = 2000;
        p.lfo2Shape = Lfo::SmoothRandom; p.lfo2Rate = 3; p.lfo2ToPitch = 24; p.lfo2ToFreq = -2000;
        p.envToPitch = 24; p.envToFreq = 2000; p.envSensDb = 36;
        p.curve = gTable.data(); p.curveMode = 0; p.curveTimeMs = 200; p.curveToPitch = 24; p.curveToFreq = 2000; p.curveToFormant = 12;
        render ("stress", p, nz, nz, sr);
    }
    fclose (lf);
    return 0;
}
