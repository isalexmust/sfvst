// ShiftForge DSP core -- plain C++17, no JUCE dependency, so it can be unit-tested on its own.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sf
{
constexpr double kTwoPi = 6.283185307179586476925286766559;

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }

inline float hermite (float xm1, float x0, float x1, float x2, float t)
{
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

//==============================================================================
struct Smoother
{
    float v = 0.0f, coeff = 0.01f;
    void setTime (double ms, double sr) { coeff = 1.0f - std::exp (-1.0f / (float) (ms * 0.001 * sr)); }
    void snap (float x) { v = x; }
    float next (float target) { v += coeff * (target - v); return v; }
};

//==============================================================================
// Niemitalo-style IIR Hilbert pair: two chains of 4 first-order allpasses in z^-2.
// Outputs i and q are ~90 degrees apart over roughly 20 Hz .. 0.45*Nyquist.
class HilbertIIR
{
public:
    HilbertIIR()
    {
        static const double ai[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        static const double aq[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        for (int k = 0; k < 4; ++k) { a_[k].c = (float) (ai[k] * ai[k]); b_[k].c = (float) (aq[k] * aq[k]); }
    }

    void reset() { for (auto& s : a_) s.reset(); for (auto& s : b_) s.reset(); delay_ = 0.0f; }

    // i: in-phase (delayed) branch, q: quadrature branch (leads i by 90 degrees)
    void process (float x, float& i, float& q)
    {
        float a = x;
        for (auto& s : a_) a = s.process (a);
        float b = x;
        for (auto& s : b_) b = s.process (b);
        i = delay_;      // one-sample delay on the I branch aligns the pair
        delay_ = a;
        q = b;
    }

private:
    struct Section
    {
        float c = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void reset() { x1 = x2 = y1 = y2 = 0; }
        float process (float x)
        {
            const float y = c * (x + y2) - x2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };
    Section a_[4], b_[4];
    float delay_ = 0.0f;
};

//==============================================================================
// Single-sideband frequency shifter. Positive Hz shifts every partial UP by Hz.
class FreqShifter
{
public:
    void reset() { hilbert_.reset(); phase_ = 0.0; }

    float process (float x, double hz, double sampleRate)
    {
        float i, q;
        hilbert_.process (x, i, q);
        phase_ += hz / sampleRate;
        phase_ -= std::floor (phase_);
        const float c = (float) std::cos (kTwoPi * phase_);
        const float s = (float) std::sin (kTwoPi * phase_);
        return i * c + q * s;
    }

private:
    HilbertIIR hilbert_;
    double phase_ = 0.0;
};

//==============================================================================
// Two-tap crossfaded delay-line pitch shifter (classic "rotating tape head" granular design).
// Stereo-linked: both channels share the same grain phase so the image stays coherent.
class GrainPitchShifter
{
public:
    void prepare (double sampleRate)
    {
        int n = 1;
        while (n < (int) (0.5 * sampleRate)) n <<= 1;
        for (auto& b : buf_) b.assign ((size_t) n, 0.0f);
        mask_ = n - 1;
        maxGrain_ = (float) (0.2 * sampleRate);
        reset();
    }

    void reset()
    {
        for (auto& b : buf_) std::fill (b.begin(), b.end(), 0.0f);
        w_ = 0; phase_ = 0.0;
    }

    void process (float inL, float inR, float ratio, float grainSamples, float& outL, float& outR)
    {
        buf_[0][(size_t) w_] = inL;
        buf_[1][(size_t) w_] = inR;

        const float G = std::clamp (grainSamples, 64.0f, maxGrain_);
        phase_ += (1.0 - (double) ratio) / (double) G;
        phase_ -= std::floor (phase_);

        float l = 0.0f, r = 0.0f;
        for (int tap = 0; tap < 2; ++tap)
        {
            double ph = phase_ + 0.5 * tap;
            ph -= std::floor (ph);
            const float win = 0.5f - 0.5f * (float) std::cos (kTwoPi * ph);   // sums to 1 for the two taps
            const float d = 3.0f + (float) ph * G;
            l += win * read (0, d);
            r += win * read (1, d);
        }
        outL = l; outR = r;
        w_ = (w_ + 1) & mask_;
    }

private:
    float read (int ch, float d) const
    {
        const int di = (int) d;
        const float t = 1.0f - (d - (float) di);       // position measured from the older sample
        const auto& b = buf_[ch];
        const int base = w_ - di;
        return hermite (b[(size_t) ((base - 2) & mask_)], b[(size_t) ((base - 1) & mask_)],
                        b[(size_t) (base & mask_)],       b[(size_t) ((base + 1) & mask_)], t);
    }

    std::vector<float> buf_[2];
    int mask_ = 0, w_ = 0;
    float maxGrain_ = 1000.0f;
    double phase_ = 0.0;
};

//==============================================================================
class StereoDelay
{
public:
    void prepare (double sampleRate, float maxSeconds)
    {
        int n = 1;
        while (n < (int) (maxSeconds * sampleRate) + 4) n <<= 1;
        for (auto& b : buf_) b.assign ((size_t) n, 0.0f);
        mask_ = n - 1; w_ = 0;
    }
    void reset() { for (auto& b : buf_) std::fill (b.begin(), b.end(), 0.0f); w_ = 0; }

    void write (float l, float r) { buf_[0][(size_t) w_] = l; buf_[1][(size_t) w_] = r; }

    void read (float delaySamples, float& l, float& r) const
    {
        const float d = std::max (delaySamples, 1.0f);
        const int di = (int) d;
        const float fr = d - (float) di;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float a = buf_[ch][(size_t) ((w_ - di) & mask_)];
            const float b = buf_[ch][(size_t) ((w_ - di - 1) & mask_)];
            (ch == 0 ? l : r) = a + fr * (b - a);
        }
    }
    void advance() { w_ = (w_ + 1) & mask_; }

private:
    std::vector<float> buf_[2];
    int mask_ = 0, w_ = 0;
};

//==============================================================================
class Lfo
{
public:
    enum Shape { Sine = 0, Triangle, SawUp, SawDown, Square, SampleHold, SmoothRandom, NumShapes };

    void reset() { phase_ = 0.0; held_ = 0.0f; glide_ = 0.0f; }
    float phase() const { return (float) phase_; }

    // Waveform for the periodic shapes (used by the UI to draw one cycle). Random shapes return 0.
    static float shapeAt (int shape, float p)
    {
        switch (shape)
        {
            case Sine:     return std::sin ((float) kTwoPi * p);
            case Triangle: return 1.0f - 4.0f * std::abs (p - 0.5f);
            case SawUp:    return 2.0f * p - 1.0f;
            case SawDown:  return 1.0f - 2.0f * p;
            case Square:   return p < 0.5f ? 1.0f : -1.0f;
            default:       return 0.0f;
        }
    }
    static bool isPeriodic (int shape) { return shape <= Square; }

    float next (int shape, float rateHz, double sampleRate)
    {
        phase_ += (double) rateHz / sampleRate;
        bool wrapped = false;
        if (phase_ >= 1.0) { phase_ -= std::floor (phase_); wrapped = true; }
        const float p = (float) phase_;
        switch (shape)
        {
            case Sine:         return (float) std::sin (kTwoPi * phase_);
            case Triangle:     return 1.0f - 4.0f * std::abs (p - 0.5f);
            case SawUp:        return 2.0f * p - 1.0f;
            case SawDown:      return 1.0f - 2.0f * p;
            case Square:       return p < 0.5f ? 1.0f : -1.0f;
            case SampleHold:   if (wrapped) held_ = rnd(); return held_;
            case SmoothRandom: if (wrapped) held_ = rnd();
                               glide_ += (held_ - glide_) * (float) std::min (1.0, 8.0 * (double) rateHz / sampleRate);
                               return glide_;
            default:           return 0.0f;
        }
    }

private:
    float rnd() { seed_ = seed_ * 1664525u + 1013904223u; return (float) (seed_ >> 8) * (2.0f / 16777216.0f) - 1.0f; }
    double phase_ = 0.0;
    float held_ = 0.0f, glide_ = 0.0f;
    uint32_t seed_ = 0x1234abcdu;
};

//==============================================================================
// Radix-2 complex FFT (in place). inverse() includes the 1/N scale.
class FFT
{
public:
    void prepare (int n)
    {
        n_ = n;
        int bits = 0; while ((1 << bits) < n) ++bits;
        rev_.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev_[(size_t) i] = r;
        }
        cos_.resize ((size_t) n / 2); sin_.resize ((size_t) n / 2);
        for (int k = 0; k < n / 2; ++k)
        {
            cos_[(size_t) k] = (float) std::cos (kTwoPi * k / n);
            sin_[(size_t) k] = (float) std::sin (kTwoPi * k / n);
        }
    }

    void forward (float* re, float* im) const { transform (re, im, -1.0f); }
    void inverse (float* re, float* im) const
    {
        transform (re, im, 1.0f);
        const float s = 1.0f / (float) n_;
        for (int i = 0; i < n_; ++i) { re[i] *= s; im[i] *= s; }
    }

private:
    void transform (float* re, float* im, float sign) const
    {
        for (int i = 0; i < n_; ++i)
        {
            const int j = rev_[(size_t) i];
            if (j > i) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        }
        for (int len = 2; len <= n_; len <<= 1)
        {
            const int half = len >> 1, step = n_ / len;
            for (int i = 0; i < n_; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const float wr = cos_[(size_t) (k * step)], wi = sign * sin_[(size_t) (k * step)];
                    const int a = i + k, b = a + half;
                    const float vr = re[b] * wr - im[b] * wi, vi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - vr; im[b] = im[a] - vi;
                    re[a] += vr;        im[a] += vi;
                }
        }
    }
    int n_ = 0;
    std::vector<int> rev_;
    std::vector<float> cos_, sin_;
};

//==============================================================================
// Formant shifter: STFT with cepstral spectral-envelope estimation. The spectral envelope is warped
// along the frequency axis while the fine structure (harmonics, i.e. the pitch) is left untouched.
// Always adds a fixed latency (latencySamples()); with shift == 0 it is a pure delay.
class FormantShifter
{
public:
    int prepare (double sampleRate)
    {
        sr_ = sampleRate;
        N_ = sampleRate < 50000.0 ? 2048 : 4096;
        H_ = N_ / 4;
        mask_ = N_ - 1;
        fft_.prepare (N_);
        win_.resize ((size_t) N_);
        for (int n = 0; n < N_; ++n) win_[(size_t) n] = 0.5f - 0.5f * (float) std::cos (kTwoPi * n / N_);
        norm_ = 1.0f / 1.5f;                       // sum of squared Hann windows at 75 % overlap
        for (auto& v : in_)  v.assign ((size_t) N_, 0.0f);
        for (auto& v : acc_) v.assign ((size_t) N_, 0.0f);
        re_.assign ((size_t) N_, 0.0f); im_.assign ((size_t) N_, 0.0f);
        lm_.assign ((size_t) N_, 0.0f); cim_.assign ((size_t) N_, 0.0f);
        env_.assign ((size_t) N_ / 2 + 1, 0.0f);
        pos_ = 0; count_ = 0;
        return N_ - 1;
    }

    int latencySamples() const { return N_ - 1; }

    void reset()
    {
        for (auto& v : in_)  std::fill (v.begin(), v.end(), 0.0f);
        for (auto& v : acc_) std::fill (v.begin(), v.end(), 0.0f);
        pos_ = 0; count_ = 0;
    }

    void process (float inL, float inR, float shiftSemis, float detailMs, float& outL, float& outR)
    {
        in_[0][(size_t) pos_] = inL; in_[1][(size_t) pos_] = inR;
        pos_ = (pos_ + 1) & mask_;
        if (++count_ >= H_)
        {
            count_ = 0;
            const float a = std::exp2 (shiftSemis * (1.0f / 12.0f));
            const int Q = std::clamp ((int) std::lround (detailMs * 0.001 * sr_), 8, N_ / 8);
            frame (0, a, Q);
            frame (1, a, Q);
        }
        outL = acc_[0][(size_t) pos_]; outR = acc_[1][(size_t) pos_];
        acc_[0][(size_t) pos_] = 0.0f;  acc_[1][(size_t) pos_] = 0.0f;
    }

private:
    void frame (int ch, float a, int Q)
    {
        float* re = re_.data(); float* im = im_.data();
        for (int j = 0; j < N_; ++j)
        {
            re[j] = in_[ch][(size_t) ((pos_ + j) & mask_)] * win_[(size_t) j];
            im[j] = 0.0f;
        }
        if (std::abs (a - 1.0f) > 1e-4f) spectral (re, im, a, Q);
        for (int j = 0; j < N_; ++j)
            acc_[ch][(size_t) ((pos_ + j) & mask_)] += re[j] * win_[(size_t) j] * norm_;
    }

    void spectral (float* re, float* im, float a, int Q)
    {
        const int half = N_ / 2;
        fft_.forward (re, im);

        float* lm = lm_.data(); float* cre = lm_.data(); float* cim = cim_.data();
        for (int k = 0; k <= half; ++k) lm[k] = 0.5f * std::log (re[k] * re[k] + im[k] * im[k] + 1e-12f);
        for (int k = 1; k < half; ++k) lm[N_ - k] = lm[k];
        std::fill (cim_.begin(), cim_.end(), 0.0f);

        fft_.inverse (cre, cim);                                // real cepstrum
        const float taperStart = 0.75f * (float) Q;
        for (int n = 0; n < N_; ++n)
        {
            const int q = std::min (n, N_ - n);
            float w = 0.0f;
            if (q < Q) w = q < taperStart ? 1.0f : 0.5f + 0.5f * std::cos ((float) kPiF * ((float) q - taperStart) / ((float) Q - taperStart));
            cre[n] *= w; cim[n] = 0.0f;
        }
        fft_.forward (cre, cim);                                // smoothed log-magnitude (the envelope)
        for (int k = 0; k <= half; ++k) env_[(size_t) k] = cre[k];

        for (int k = 0; k <= half; ++k)
        {
            const float src = (float) k / a;
            const int i0 = (int) src;
            float v;
            if (i0 >= half) v = env_[(size_t) half];
            else { const float fr = src - (float) i0; v = env_[(size_t) i0] + fr * (env_[(size_t) i0 + 1] - env_[(size_t) i0]); }
            const float g = std::exp (std::clamp (v - env_[(size_t) k], -3.0f, 3.0f));
            re[k] *= g; im[k] *= g;
            if (k > 0 && k < half) { re[N_ - k] *= g; im[N_ - k] *= g; }
        }
        fft_.inverse (re, im);
    }

    static constexpr double kPiF = 3.14159265358979323846;
    double sr_ = 48000.0;
    int N_ = 2048, H_ = 512, mask_ = 2047, pos_ = 0, count_ = 0;
    float norm_ = 1.0f;
    FFT fft_;
    std::vector<float> win_, in_[2], acc_[2], re_, im_, lm_, cim_, env_;
};

//==============================================================================
// Drawable-curve helpers (curve values are bipolar, -1 .. +1, over x = 0 .. 1)
constexpr int kCurvePoints = 128;
inline const char* const* curveShapeNames()
{
    static const char* const n[] = { "Flat", "Ramp Up", "Ramp Down", "Fall", "Rise", "Triangle", "Sine", "Doppler", "Hill", "Stairs Down", nullptr };
    return n;
}
inline float curveShape (int id, float x)
{
    switch (id)
    {
        case 1:  return 2.0f * x - 1.0f;
        case 2:  return 1.0f - 2.0f * x;
        case 3:  return std::exp (-4.0f * x);
        case 4:  return 1.0f - std::exp (-4.0f * x);
        case 5:  return 1.0f - 4.0f * std::abs (x - 0.5f);
        case 6:  return std::sin ((float) kTwoPi * x);
        case 7:  return -std::tanh (6.0f * (x - 0.5f)) / std::tanh (3.0f);
        case 8:  return std::sin (3.14159265f * x);
        case 9:  return 1.0f - 2.0f * std::floor (x * 8.0f) / 7.0f;
        default: return 0.0f;
    }
}

//==============================================================================
// Modulation slots: a source value is mapped to a signed multiplier according to the slot's polarity.
//   Bipolar : swings +/- around the knob value          Unipolar + : only pushes the value up
//   Unipolar -: only pushes the value down
// LFOs and the curve are bipolar sources (-1..+1); the envelope follower is unipolar (0..1).
enum Polarity { PolBipolar = 0, PolUniPos = 1, PolUniNeg = 2 };

inline float modMap (float s, bool sourceIsBipolar, int polarity)
{
    if (sourceIsBipolar)
    {
        switch (polarity) { case PolUniPos: return 0.5f * (s + 1.0f); case PolUniNeg: return -0.5f * (s + 1.0f); default: return s; }
    }
    switch (polarity) { case PolUniPos: return s; case PolUniNeg: return -s; default: return 2.0f * s - 1.0f; }
}

struct Params
{
    bool  bypass = false;
    bool  lfo1On = true, lfo2On = true, envOn = true, curveOn = true;   // section on/off (off = source outputs 0)
    bool  pitchOn = false, freqOn = false, formantOn = false, echoOn = true;
    float semis = 0, cents = 0, grainMs = 50;
    float formantShift = 0, formantDetailMs = 2.0f;
    float freqHz = 0, spread = 0;

    int   lfo1Shape = 0, lfo2Shape = 0;
    float lfo1Rate = 1, lfo1ToPitch = 0, lfo1ToFreq = 0;
    float lfo2Rate = 1, lfo2ToPitch = 0, lfo2ToFreq = 0;

    float envAttackMs = 5, envReleaseMs = 150, envSensDb = 0, envToPitch = 0, envToFreq = 0;

    // drawable curve envelope (mode 0 = loop, 1 = one-shot retriggered by the input level)
    int   curveMode = 0;
    float curveTimeMs = 1000, curveThreshDb = -30, curveToPitch = 0, curveToFreq = 0, curveToFormant = 0;
    const std::atomic<float>* curve = nullptr;          // kCurvePoints values, may be null

    float delayMs = 250, feedback = 0, echo = 0;
    float mix = 1, width = 1, outDb = 0;
};

// Values the UI reads to draw live modulation (written by the audio thread, relaxed atomics).
struct Display
{
    std::atomic<float> lfo1 { 0 }, lfo1Phase { 0 }, lfo2 { 0 }, lfo2Phase { 0 }, env { 0 }, curveVal { 0 }, curvePos { -1 };
};

class Engine
{
public:
    void prepare (double sampleRate)
    {
        sr_ = sampleRate;
        pitch_.prepare (sr_);
        latency_ = formant_.prepare (sr_);
        delay_.prepare (sr_, 1.1f);
        dryDelay_.prepare (sr_, 0.2f);
        for (auto* s : { &smSemis_, &smHz_, &smSpread_, &smPitchOn_, &smFreqOn_, &smMix_, &smOut_, &smGrain_,
                         &smFormant_, &smEchoOn_, &smWidth_ })
            s->setTime (6.0, sr_);
        smBypass_.setTime (15.0, sr_);
        smDelay_.setTime (60.0, sr_);
        smCurve_.setTime (3.0, sr_);
        reset();
    }

    int latencySamples() const { return latency_; }

    void reset()
    {
        pitch_.reset(); formant_.reset(); delay_.reset(); dryDelay_.reset();
        fsL_.reset(); fsR_.reset(); lfo1_.reset(); lfo2_.reset();
        env_ = 0.0f; fbL_ = fbR_ = 0.0f; dcInL_ = dcInR_ = dcOutL_ = dcOutR_ = 0.0f;
        curvePos_ = 0.0; curveRunning_ = false; det_ = 0.0f; armed_ = true; holdoff_ = 0;
        smSemis_.snap (0); smHz_.snap (0); smSpread_.snap (0); smPitchOn_.snap (0); smFreqOn_.snap (0);
        smFormant_.snap (0); smEchoOn_.snap (1); smWidth_.snap (1); smCurve_.snap (0); smBypass_.snap (0);
        smMix_.snap (1); smOut_.snap (1); smDelay_.snap (250.0f * (float) sr_ * 0.001f); smGrain_.snap (50.0f * (float) sr_ * 0.001f);
        firstBlock_ = true;
    }

    void process (float* l, float* r, int numSamples, const Params& p)
    {
        if (firstBlock_)
        {
            smSemis_.snap (p.semis + p.cents * 0.01f); smHz_.snap (p.freqHz); smSpread_.snap (p.spread);
            smPitchOn_.snap (p.pitchOn ? 1.0f : 0.0f); smFreqOn_.snap (p.freqOn ? 1.0f : 0.0f);
            smFormant_.snap (p.formantOn ? p.formantShift : 0.0f); smEchoOn_.snap (p.echoOn ? 1.0f : 0.0f);
            smWidth_.snap (p.width); smBypass_.snap (p.bypass ? 1.0f : 0.0f);
            smMix_.snap (p.mix); smOut_.snap (dbToGain (p.outDb));
            smDelay_.snap (p.delayMs * (float) sr_ * 0.001f); smGrain_.snap (p.grainMs * (float) sr_ * 0.001f);
            firstBlock_ = false;
        }

        const float aAtt = std::exp (-1.0f / (std::max (0.05f, p.envAttackMs)  * 0.001f * (float) sr_));
        const float aRel = std::exp (-1.0f / (std::max (0.5f,  p.envReleaseMs) * 0.001f * (float) sr_));
        const float sens = dbToGain (p.envSensDb);
        const float fb   = std::min (p.feedback, 0.97f);
        const float curveStep = (float) (1.0 / std::max (1.0, (double) p.curveTimeMs * 0.001 * sr_));
        const float trigThr   = dbToGain (p.curveThreshDb);
        const float detRel    = std::exp (-1.0f / (0.02f * (float) sr_));
        float m1 = 0, m2 = 0, e = 0, curveVal = 0;

        for (int n = 0; n < numSamples; ++n)
        {
            const float inL = l[n], inR = r[n];

            // --- modulation sources
            const float level = 0.5f * (std::abs (inL) + std::abs (inR)) * sens;
            env_ = level > env_ ? aAtt * env_ + (1.0f - aAtt) * level : aRel * env_ + (1.0f - aRel) * level;
            e  = p.envOn ? std::min (env_, 1.0f) : 0.0f;
            m1 = p.lfo1On ? lfo1_.next (p.lfo1Shape, p.lfo1Rate, sr_) : 0.0f;
            m2 = p.lfo2On ? lfo2_.next (p.lfo2Shape, p.lfo2Rate, sr_) : 0.0f;

            // drawable curve (loop, or one-shot retriggered when the input crosses the threshold)
            if (p.curve != nullptr && p.curveOn)
            {
                float raw = 0.0f;
                if (p.curveMode == 0)
                {
                    curveRunning_ = true;
                    curvePos_ += curveStep; if (curvePos_ >= 1.0) curvePos_ -= 1.0;
                }
                else
                {
                    const float pk = std::max (std::abs (inL), std::abs (inR));
                    det_ = pk > det_ ? pk : det_ * detRel;
                    if (holdoff_ > 0) --holdoff_;
                    if (armed_ && det_ > trigThr && holdoff_ == 0)
                    {
                        curveRunning_ = true; curvePos_ = 0.0; armed_ = false; holdoff_ = (int) (0.03 * sr_);
                    }
                    if (! armed_ && det_ < trigThr * 0.5f) armed_ = true;
                    if (curveRunning_) { curvePos_ += curveStep; if (curvePos_ >= 1.0) { curveRunning_ = false; curvePos_ = 1.0; } }
                }
                if (curveRunning_)
                {
                    const float x = (float) curvePos_ * (float) (kCurvePoints - 1);
                    const int i0 = std::min ((int) x, kCurvePoints - 2);
                    const float fr = x - (float) i0;
                    const float a0 = p.curve[i0].load (std::memory_order_relaxed), a1 = p.curve[i0 + 1].load (std::memory_order_relaxed);
                    raw = a0 + fr * (a1 - a0);
                }
                curveVal = smCurve_.next (raw);
            }
            else
            {
                curveRunning_ = false;
                curveVal = smCurve_.next (0.0f);
            }

            const float baseSemis = smSemis_.next (p.semis + p.cents * 0.01f);
            const float baseHz    = smHz_.next (p.freqHz);
            const float st = std::clamp (baseSemis + m1 * p.lfo1ToPitch + m2 * p.lfo2ToPitch + e * p.envToPitch + curveVal * p.curveToPitch, -48.0f, 48.0f);
            const float hz = std::clamp (baseHz + m1 * p.lfo1ToFreq + m2 * p.lfo2ToFreq + e * p.envToFreq + curveVal * p.curveToFreq, -5000.0f, 5000.0f);
            const float ratio = std::exp2 (st * (1.0f / 12.0f));
            const float fShift = smFormant_.next (p.formantOn ? std::clamp (p.formantShift + curveVal * p.curveToFormant, -24.0f, 24.0f) : 0.0f);

            const float pitchAmt = smPitchOn_.next (p.pitchOn ? 1.0f : 0.0f);
            const float freqAmt  = smFreqOn_.next (p.freqOn ? 1.0f : 0.0f);
            const float spread   = smSpread_.next (p.spread);
            const float grain    = smGrain_.next (p.grainMs * (float) sr_ * 0.001f);
            const float echoAmt  = smEchoOn_.next (p.echoOn ? 1.0f : 0.0f);

            // --- shifter chain (with feedback from the echo line, so repeats get shifted again)
            const float xL = inL + fbL_, xR = inR + fbR_;

            float pL, pR;
            pitch_.process (xL, xR, ratio, grain, pL, pR);          // always runs so its buffer stays warm
            pL = xL + pitchAmt * (pL - xL);
            pR = xR + pitchAmt * (pR - xR);

            float qL, qR;
            formant_.process (pL, pR, fShift, p.formantDetailMs, qL, qR);   // fixed latency; shift 0 = pure delay

            const float fL = fsL_.process (qL, (double) hz, sr_);
            const float fR = fsR_.process (qR, (double) (hz * (1.0f - 2.0f * spread)), sr_);
            const float sL = qL + freqAmt * (fL - qL);
            const float sR = qR + freqAmt * (fR - qR);

            // --- echo / feedback line
            delay_.write (sL, sR);
            float dL, dR;
            delay_.read (smDelay_.next (p.delayMs * (float) sr_ * 0.001f), dL, dR);
            delay_.advance();

            float wetL = sL + echoAmt * p.echo * dL;
            float wetR = sR + echoAmt * p.echo * dR;

            fbL_ = dcBlock (std::tanh (dL * fb), dcInL_, dcOutL_) * echoAmt;
            fbR_ = dcBlock (std::tanh (dR * fb), dcInR_, dcOutR_) * echoAmt;

            // --- stereo width of the processed signal (mid/side)
            const float w = smWidth_.next (p.width);
            const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * w;
            wetL = mid + side; wetR = mid - side;

            // --- dry path is delayed to line up with the (latent) wet path
            dryDelay_.write (inL, inR);
            float dryL, dryR;
            dryDelay_.read ((float) latency_, dryL, dryR);
            dryDelay_.advance();

            const float mix = smMix_.next (p.mix);
            const float g   = smOut_.next (dbToGain (p.outDb));
            const float bp = smBypass_.next (p.bypass ? 1.0f : 0.0f);
            const float outL = (dryL + mix * (wetL - dryL)) * g, outR = (dryR + mix * (wetR - dryR)) * g;
            l[n] = sanitize (outL + bp * (dryL - outL));
            r[n] = sanitize (outR + bp * (dryR - outR));
        }

        display.lfo1.store (m1, std::memory_order_relaxed);  display.lfo1Phase.store (lfo1_.phase(), std::memory_order_relaxed);
        display.lfo2.store (m2, std::memory_order_relaxed);  display.lfo2Phase.store (lfo2_.phase(), std::memory_order_relaxed);
        display.env.store (e, std::memory_order_relaxed);
        display.curveVal.store (curveVal, std::memory_order_relaxed);
        display.curvePos.store (curveRunning_ && p.curve != nullptr && p.curveOn ? (float) curvePos_ : -1.0f, std::memory_order_relaxed);
    }

    Display display;

private:
    static float dcBlock (float x, float& x1, float& y1)
    {
        const float y = x - x1 + 0.995f * y1;
        x1 = x; y1 = y;
        return y;
    }
    static float sanitize (float x) { return std::isfinite (x) ? std::clamp (x, -8.0f, 8.0f) : 0.0f; }

    double sr_ = 44100.0;
    int latency_ = 0;
    GrainPitchShifter pitch_;
    FormantShifter formant_;
    StereoDelay delay_, dryDelay_;
    FreqShifter fsL_, fsR_;
    Lfo lfo1_, lfo2_;
    Smoother smSemis_, smHz_, smSpread_, smPitchOn_, smFreqOn_, smMix_, smOut_, smDelay_, smGrain_, smFormant_, smEchoOn_, smWidth_, smCurve_, smBypass_;
    float env_ = 0, fbL_ = 0, fbR_ = 0, dcInL_ = 0, dcInR_ = 0, dcOutL_ = 0, dcOutR_ = 0;
    double curvePos_ = 0.0; bool curveRunning_ = false; float det_ = 0.0f; bool armed_ = true; int holdoff_ = 0;
    bool firstBlock_ = true;
};
} // namespace sf
