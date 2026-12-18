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
