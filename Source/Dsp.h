// ShiftForge DSP core -- plain C++17, no JUCE dependency, so it can be unit-tested on its own.
#pragma once
#include <algorithm>
#include <initializer_list>
#include <array>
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
// One-pole parameter smoother. State and coefficient are doubles: with a float state the update stalls a few samples short of
// large targets (e.g. a delay time of 24000 samples) because the step falls below the float resolution.
struct Smoother
{
    double v = 0.0, coeff = 0.01;
    void setTime (double ms, double sr) { coeff = 1.0 - std::exp (-1.0 / (ms * 0.001 * sr)); }
    void snap (float x) { v = (double) x; }
    float next (float target) { v += coeff * ((double) target - v); return (float) v; }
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
// "Character" profiles: zero-phase spectral colourations (target magnitude curves built from a few resonant
// peaks, a tilt, band limits and an optional comb). They are applied inside the formant shifter's STFT, so they
// add no latency and no phase distortion, and cost one multiply per FFT bin.
constexpr int kNumCharCats = 8, kProfPerCat = 6, kNumProfiles = kNumCharCats * kProfPerCat;
struct ProfPeak { float hz, db, q; };
struct CharProfile
{
    const char* name;
    ProfPeak pk[4];
    float tilt = 0, lowCut = 0, highCut = 0, combHz = 0, combDb = 0;     // tilt: dB/oct around 1 kHz; cuts: Hz (0 = off)
};
inline const char* const kCharCatNames[kNumCharCats] = { "Creatures", "Robots", "Animals", "Devices", "Vehicles", "Sci-Fi", "Spaces", "Materials" };
inline const CharProfile kProfiles[kNumProfiles] = {
    // Creatures
    { "Ogre",         { { 180, 9, 1.5f }, { 520, 7, 1.8f }, { 1100, 4, 2.0f }, { 2400, -4, 1.5f } }, -3.0f },
    { "Troll",        { { 250, 8, 1.6f }, { 700, 6, 2.0f }, { 1500, 5, 2.2f } }, -2.0f },
    { "Goblin",       { { 900, 7, 2.5f }, { 2200, 8, 3.0f }, { 3600, 4, 3.0f } }, 1.5f, 150 },
    { "Demon",        { { 120, 8, 1.2f }, { 450, 6, 2.0f }, { 2800, 7, 3.0f }, { 5200, 4, 3.0f } }, -1.0f },
    { "Dragon",       { { 70, 9, 1.0f }, { 300, 6, 1.5f }, { 1800, 6, 2.0f }, { 4200, -4, 2.0f } }, -2.0f },
    { "Ghoul",        { { 400, 8, 4.0f }, { 1400, 9, 5.0f }, { 2600, 5, 5.0f } }, -1.0f, 0, 9000 },
    // Robots
    { "Vocoder",      { { 500, 8, 6 }, { 1500, 8, 6 }, { 2500, 8, 6 }, { 3500, 6, 6 } } },
    { "Metal Tube",   { }, 0, 0, 8000, 220, 8 },
    { "Android",      { { 800, 4, 2 }, { 2200, 6, 3 }, { 3800, 5, 3 } }, 2.0f },
    { "Servo",        { { 1200, 9, 5 }, { 2400, 7, 5 }, { 4800, 6, 5 } } },
    { "Mech Suit",    { { 150, 6, 1.5f }, { 600, 7, 2.5f }, { 2500, 6, 3 } }, 0, 0, 0, 400, 3 },
    { "Tin Bot",      { { 1000, 8, 3 }, { 2000, 6, 4 } }, 0, 400, 6500 },
    // Animals
    { "Bird",         { { 3200, 9, 3 }, { 5200, 8, 3 }, { 7500, 5, 3 } }, 0, 700 },
    { "Cat",          { { 800, 6, 3 }, { 2400, 8, 3 }, { 3800, 5, 3 } } },
    { "Dog",          { { 500, 6, 2 }, { 1400, 7, 3 }, { 2600, 4, 3 } } },
    { "Frog",         { { 200, 9, 2.5f }, { 1500, 8, 4 }, { 3000, -3, 2 } } },
    { "Whale",        { { 90, 9, 1.5f }, { 300, 6, 2 }, { 900, 4, 2 } }, -4.0f, 0, 3000 },
    { "Insect",       { { 5500, 9, 5 }, { 8500, 8, 5 }, { 2500, 3, 4 } }, 0, 1500 },
    // Devices
    { "Telephone",    { { 1000, 5, 2 } }, 0, 300, 3400 },
    { "Radio",        { { 1800, 5, 1.5f } }, 0, 150, 5000 },
    { "Walkie",       { { 1500, 8, 3 } }, 0, 500, 3000 },
    { "Megaphone",    { { 1200, 9, 2 }, { 2500, 7, 2 } }, 0, 400, 5500 },
    { "Old TV",       { { 2400, 4, 2 }, { 15750, 12, 15 } }, 0, 80 },
    { "Tiny Speaker", { { 1800, 7, 2 }, { 3500, 5, 3 } }, 0, 700, 8000 },
    // Vehicles
    { "Engine",       { { 60, 9, 2 }, { 120, 8, 2 }, { 240, 6, 2 }, { 480, 4, 2 } } },
    { "Diesel",       { { 45, 9, 2 }, { 90, 8, 2 }, { 180, 7, 2 }, { 700, 4, 1.5f } }, -2.0f },
    { "Motorbike",    { { 110, 7, 3 }, { 220, 8, 3 }, { 440, 7, 3 }, { 880, 5, 3 } } },
    { "Jet",          { { 800, 5, 0.8f }, { 2500, 8, 1 }, { 6000, 6, 1 } }, 1.0f },
    { "Helicopter",   { { 35, 9, 2 }, { 70, 8, 2 }, { 140, 5, 2 } }, -3.0f },
    { "Train",        { { 90, 7, 2 }, { 380, 6, 3 }, { 1500, 5, 3 }, { 3200, 4, 3 } } },
    // Sci-Fi
    { "Plasma",       { { 1800, 8, 4 }, { 5400, 9, 4 } }, 0, 0, 0, 1800, 3 },
    { "Force Field",  { { 300, 6, 3 }, { 900, 8, 4 }, { 2700, 7, 4 } }, 0, 0, 0, 900, 4 },
    { "Alien",        { { 600, 9, 3 }, { 1900, 9, 3 }, { 3300, 7, 3 } }, 1.0f },
    { "Hologram",     { { 2200, 6, 2 }, { 6500, 7, 3 } }, 0, 500, 12000, 1100, 5 },
    { "Warp Core",    { { 80, 9, 1.5f }, { 160, 8, 2 }, { 960, 7, 4 } }, -1.0f },
    { "Laser",        { { 3800, 9, 5 }, { 7600, 8, 5 }, { 1900, 5, 5 } } },
    // Spaces
    { "Small Tube",   { }, 0, 0, 0, 850, 8 },
    { "Long Pipe",    { }, 0, 0, 0, 220, 9 },
    { "Bottle",       { { 320, 12, 8 }, { 640, 5, 6 } } },
    { "Barrel",       { { 110, 8, 3 }, { 330, 7, 3 }, { 990, 4, 3 } } },
    { "Tunnel",       { }, 0, 0, 6000, 140, 7 },
    { "Cave",         { { 90, 6, 1.5f }, { 250, 5, 2 }, { 800, 4, 2 } }, 0, 0, 5000, 60, 3 },
    // Materials
    { "Metal Plate",  { { 1700, 10, 8 }, { 2950, 9, 8 }, { 4400, 8, 8 }, { 6800, 7, 8 } } },
    { "Glass",        { { 2800, 9, 10 }, { 4100, 10, 10 }, { 6300, 9, 10 }, { 9800, 6, 10 } } },
    { "Wood",         { { 350, 8, 4 }, { 900, 6, 4 }, { 1900, 3, 3 } }, 0, 0, 7000 },
    { "Stone",        { { 160, 7, 2 }, { 500, 5, 2 } }, -4.0f, 0, 4500 },
    { "Plastic",      { { 1200, 6, 2 }, { 2800, 5, 2 }, { 5200, 4, 2 } } },
    { "Ice",          { { 4000, 8, 6 }, { 6200, 9, 6 }, { 9000, 7, 6 } }, 0, 1500 },
};

// Magnitude response of a profile in dB for FFT bins 0..N/2 (loudness-normalised so a profile re-colours rather than boosts).
inline void profileResponseDb (const CharProfile& pr, int N, double sampleRate, float* db)
{
    const int half = N / 2;
    for (int k = 1; k <= half; ++k)
    {
        const double f = (double) k * sampleRate / (double) N;
        double d = pr.tilt * std::log2 (f / 1000.0);
        for (auto& p : pr.pk)
            if (p.hz > 0.0f) { const double z = std::log (f / p.hz) / (0.8 / p.q); d += p.db * std::exp (-0.5 * z * z); }
        if (pr.lowCut > 0.0f && f < pr.lowCut)   d -= 18.0 * std::log2 (pr.lowCut / f);
        if (pr.highCut > 0.0f && f > pr.highCut) d -= 18.0 * std::log2 (f / pr.highCut);
        if (pr.combHz > 0.0f) d += pr.combDb * std::cos (kTwoPi * f / pr.combHz);
        db[k] = (float) d;
    }
    db[0] = db[1];
    double sum = 0.0, wsum = 0.0;                                   // mean over log frequency, 100 Hz .. 10 kHz
    for (int k = 1; k <= half; ++k)
    {
        const double f = (double) k * sampleRate / (double) N;
        if (f < 100.0 || f > 10000.0) continue;
        sum += db[k] / f; wsum += 1.0 / f;
    }
    const float mean = wsum > 0.0 ? (float) (sum / wsum) : 0.0f;
    for (int k = 0; k <= half; ++k) db[k] = std::clamp (db[k] - 0.6f * mean, -30.0f, 18.0f);
}

//==============================================================================
// Formant shifter: STFT with cepstral spectral-envelope estimation. The spectral envelope is warped
// along the frequency axis while the fine structure (harmonics, i.e. the pitch) is left untouched.
// An optional "character" profile is applied to the same spectrum. Always adds a fixed latency
// (latencySamples()); with shift == 0 and no profile it is a pure delay.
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
        profDb_.assign ((size_t) N_ / 2 + 1, 0.0f); gain_.assign ((size_t) N_ / 2 + 1, 1.0f);
        profId_ = -1; pos_ = 0; count_ = 0;
        return N_ - 1;
    }

    int latencySamples() const { return N_ - 1; }

    void reset()
    {
        for (auto& v : in_)  std::fill (v.begin(), v.end(), 0.0f);
        for (auto& v : acc_) std::fill (v.begin(), v.end(), 0.0f);
        pos_ = 0; count_ = 0;
    }

    void process (float inL, float inR, float shiftSemis, float detailMs, int profile, float profileAmount, float& outL, float& outR)
    {
        in_[0][(size_t) pos_] = inL; in_[1][(size_t) pos_] = inR;
        pos_ = (pos_ + 1) & mask_;
        if (++count_ >= H_)
        {
            count_ = 0;
            const float a = std::exp2 (shiftSemis * (1.0f / 12.0f));
            const int Q = std::clamp ((int) std::lround (detailMs * 0.001 * sr_), 8, N_ / 8);
            const bool useProfile = profileAmount > 0.002f;
            if (useProfile) updateGain (profile, profileAmount);
            frame (0, a, Q, useProfile);
            frame (1, a, Q, useProfile);
        }
        outL = acc_[0][(size_t) pos_]; outR = acc_[1][(size_t) pos_];
        acc_[0][(size_t) pos_] = 0.0f;  acc_[1][(size_t) pos_] = 0.0f;
    }

private:
    void updateGain (int profile, float amount)
    {
        profile = std::clamp (profile, 0, kNumProfiles - 1);
        if (profile != profId_) { profileResponseDb (kProfiles[profile], N_, sr_, profDb_.data()); profId_ = profile; }
        const float k = 0.11512925f * amount;                      // ln(10)/20
        for (size_t i = 0; i < gain_.size(); ++i) gain_[i] = std::exp (profDb_[i] * k);
    }

    void frame (int ch, float a, int Q, bool useProfile)
    {
        float* re = re_.data(); float* im = im_.data();
        for (int j = 0; j < N_; ++j)
        {
            re[j] = in_[ch][(size_t) ((pos_ + j) & mask_)] * win_[(size_t) j];
            im[j] = 0.0f;
        }
        const bool warp = std::abs (a - 1.0f) > 1e-4f;
        if (warp || useProfile) spectral (re, im, a, Q, warp, useProfile);
        for (int j = 0; j < N_; ++j)
            acc_[ch][(size_t) ((pos_ + j) & mask_)] += re[j] * win_[(size_t) j] * norm_;
    }

    void spectral (float* re, float* im, float a, int Q, bool warp, bool useProfile)
    {
        const int half = N_ / 2;
        fft_.forward (re, im);

        if (warp)
        {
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
        }
        if (useProfile)
            for (int k = 0; k <= half; ++k)
            {
                const float g = gain_[(size_t) k];
                re[k] *= g; im[k] *= g;
                if (k > 0 && k < half) { re[N_ - k] *= g; im[N_ - k] *= g; }
            }
        fft_.inverse (re, im);
    }

    static constexpr double kPiF = 3.14159265358979323846;
    double sr_ = 48000.0;
    int N_ = 2048, H_ = 512, mask_ = 2047, pos_ = 0, count_ = 0, profId_ = -1;
    float norm_ = 1.0f;
    FFT fft_;
    std::vector<float> win_, in_[2], acc_[2], re_, im_, lm_, cim_, env_, profDb_, gain_;
};

//==============================================================================
// "Grit": drive + saturation with a crunchy high-frequency pre-emphasis, asymmetric bias for even harmonics,
// and (above ~50 %) bit/sample-rate crushing. Antiderivative anti-aliasing keeps the saturator clean.
class GritChannel
{
public:
    void reset() { lp_ = v1_ = dcX_ = dcY_ = tone_ = held_ = 0.0f; holdCount_ = 0; }

    float process (float x, float amount, float lpCoef, float toneCoef)
    {
        const float a = amount;
        lp_ += lpCoef * (x - lp_);
        const float u = x + 2.2f * a * (x - lp_);                       // crunch: push highs into the clipper
        const float g = 1.0f + 30.0f * a * a;
        const float v = g * u + 0.25f * a;                              // bias -> even harmonics
        const float d = v - v1_;
        float y = std::abs (d) < 1e-4f ? std::tanh (0.5f * (v + v1_)) : (logCosh (v) - logCosh (v1_)) / d;
        v1_ = v;
        const float dc = y - dcX_ + 0.995f * dcY_; dcX_ = y; dcY_ = dc; y = dc;
        y /= std::pow (g, 0.35f);
        tone_ += toneCoef * (y - tone_); y = a > 0.5f ? tone_ : y;      // tame fizz when it gets heavy

        if (a > 0.5f)                                                   // crush: fewer bits, lower sample rate
        {
            const float c = (a - 0.5f) * 2.0f;
            const float levels = std::exp2 (15.0f - 10.0f * c);
            const int hold = 1 + (int) (c * 3.0f);
            if (holdCount_ == 0) held_ = std::round (y * levels) / levels;
            holdCount_ = (holdCount_ + 1) % hold;
            y += 0.65f * c * (held_ - y);
        }
        return y;
    }

private:
    static float logCosh (float x) { const float ax = std::abs (x); return ax + std::log1p (std::exp (-2.0f * ax)) - 0.6931472f; }
    float lp_ = 0, v1_ = 0, dcX_ = 0, dcY_ = 0, tone_ = 0, held_ = 0; int holdCount_ = 0;
};

//==============================================================================
// Low cut / high cut: cascades of 2nd-order Butterworth sections (double precision).
// 1 section = 12 dB/oct ... 16 sections = 192 dB/oct ("brickwall").
inline int cutSections (int slope)
{
    static const int s[7] = { 1, 2, 3, 4, 6, 8, 16 };
    return s[std::clamp (slope, 0, 6)];
}

class CutFilter
{
public:
    void reset() { for (auto& ch : lp_) for (auto& b : ch) b.z1 = b.z2 = 0.0; for (auto& ch : hp_) for (auto& b : ch) b.z1 = b.z2 = 0.0; }

    // sections == 0 switches that filter off
    void setLowCut  (double hz, int sections, double sr) { configure (hp_, hpSections_, hpActive_, hz, sections, sr, true); }
    void setHighCut (double hz, int sections, double sr) { configure (lp_, lpSections_, lpActive_, hz, sections, sr, false); }

    void process (float& l, float& r)
    {
        double a = l, b = r;
        for (int k = 0; k < hpSections_; ++k) { a = hp_[0][(size_t) k].run (a); b = hp_[1][(size_t) k].run (b); }
        for (int k = 0; k < lpSections_; ++k) { a = lp_[0][(size_t) k].run (a); b = lp_[1][(size_t) k].run (b); }
        l = (float) a; r = (float) b;
    }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };
    using Cascade = std::array<std::array<Biquad, 16>, 2>;

    static void configure (Cascade& c, int& activeSections, bool& wasActive, double hz, int sections, double sr, bool highpass)
    {
        if (sections <= 0) { activeSections = 0; wasActive = false; return; }
        if (! wasActive) for (auto& ch : c) for (auto& b : ch) b.z1 = b.z2 = 0.0;      // fresh state when a filter switches on
        wasActive = true; activeSections = std::min (sections, 16);
        const double fc = std::clamp (hz, 10.0, 0.45 * sr);
        const double w0 = kTwoPi * fc / sr, cw = std::cos (w0), sw = std::sin (w0);
        const int n = 2 * activeSections;
        for (int k = 0; k < activeSections; ++k)
        {
            const double q = 1.0 / (2.0 * std::sin (3.14159265358979323846 * (2 * k + 1) / (2.0 * n)));
            const double alpha = sw / (2.0 * q), a0 = 1.0 + alpha;
            Biquad bq;
            bq.a1 = -2.0 * cw / a0; bq.a2 = (1.0 - alpha) / a0;
            if (highpass) { bq.b0 = (1.0 + cw) * 0.5 / a0; bq.b1 = -(1.0 + cw) / a0; bq.b2 = bq.b0; }
            else          { bq.b0 = (1.0 - cw) * 0.5 / a0; bq.b1 = (1.0 - cw) / a0;  bq.b2 = bq.b0; }
            for (int ch = 0; ch < 2; ++ch) { bq.z1 = c[(size_t) ch][(size_t) k].z1; bq.z2 = c[(size_t) ch][(size_t) k].z2; c[(size_t) ch][(size_t) k] = bq; }
        }
    }

    Cascade hp_, lp_;
    int hpSections_ = 0, lpSections_ = 0; bool hpActive_ = false, lpActive_ = false;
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

// Processing modules that can be put in any order. The Output section (gain / width / mix / bypass) always comes last.
enum ChainModule { ModPitch = 0, ModFormant, ModFreq, ModDelay, ModFilter, kNumChain };

struct Params
{
    bool  bypass = false;
    bool  lfo1On = true, lfo2On = true, envOn = true, curveOn = true;   // section on/off (off = source outputs 0)
    bool  pitchOn = false, freqOn = false, formantOn = false, echoOn = true, filterOn = false;
    int   order[kNumChain] = { ModPitch, ModFormant, ModFreq, ModDelay, ModFilter };   // processing order (a permutation)

    float semis = 0, cents = 0, grainMs = 50, pitchMix = 1;
    float formantShift = 0, formantDetailMs = 2.0f, formantMix = 1, charAmount = 0, grit = 0;
    int   charProfile = 0;
    float freqHz = 0, spread = 0, freqMix = 1;
    float lowCutHz = 20, highCutHz = 20000, filterMix = 1;
    int   lowCutSlope = 0, highCutSlope = 0;

    int   lfo1Shape = 0, lfo2Shape = 0;
    float lfo1Rate = 1, lfo1ToPitch = 0, lfo1ToFreq = 0;
    float lfo2Rate = 1, lfo2ToPitch = 0, lfo2ToFreq = 0;

    float envAttackMs = 5, envReleaseMs = 150, envSensDb = 0, envToPitch = 0, envToFreq = 0;

    // drawable curve envelope (mode 0 = loop, 1 = one-shot retriggered by the input level)
    int   curveMode = 0;
    float curveTimeMs = 1000, curveThreshDb = -30, curveToPitch = 0, curveToFreq = 0, curveToFormant = 0;
    const std::atomic<float>* curve = nullptr;          // kCurvePoints values, may be null

    // delay: mode 0 = milliseconds, 1 = note, 2 = dotted, 3 = triplet (division 0..6 = 1/1 .. 1/64, tempo from bpm)
    float delayMs = 250, feedback = 0, echo = 0;
    int   delayMode = 0, delayDiv = 2;
    double bpm = 120.0;

    float mix = 1, width = 1, outDb = 0;
};

// Delay time in milliseconds for the current mode / division / tempo.
inline float delayTimeMs (const Params& p)
{
    if (p.delayMode == 0) return p.delayMs;
    static const double beats[7] = { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 0.0625 };       // 1/1 .. 1/64 note, in quarter-note beats
    double ms = 60000.0 / std::max (20.0, p.bpm) * beats[std::clamp (p.delayDiv, 0, 6)];
    if (p.delayMode == 2) ms *= 1.5;
    else if (p.delayMode == 3) ms *= 2.0 / 3.0;
    return (float) ms;
}

// Values the UI reads to draw live modulation (written by the audio thread, relaxed atomics).
struct Display
{
    std::atomic<float> lfo1 { 0 }, lfo1Phase { 0 }, lfo2 { 0 }, lfo2Phase { 0 }, env { 0 }, curveVal { 0 }, curvePos { -1 };
};

class Engine
{
public:
    static constexpr float kMaxDelaySeconds = 10.5f;

    void prepare (double sampleRate)
    {
        sr_ = sampleRate;
        pitch_.prepare (sr_);
        latency_ = formant_.prepare (sr_);
        delay_.prepare (sr_, kMaxDelaySeconds);
        dryDelay_.prepare (sr_, 0.2f);
        formantDry_.prepare (sr_, 0.2f);
        for (auto* s : { &smSemis_, &smHz_, &smSpread_, &smPitchAmt_, &smFreqAmt_, &smFormAmt_, &smFilterAmt_, &smMix_, &smOut_, &smGrain_,
                         &smFormant_, &smEchoOn_, &smWidth_, &smChar_, &smGrit_ })
            s->setTime (6.0, sr_);
        smBypass_.setTime (15.0, sr_);
        smDelay_.setTime (60.0, sr_);
        smCurve_.setTime (3.0, sr_);
        reset();
    }

    int latencySamples() const { return latency_; }

    void reset()
    {
        pitch_.reset(); formant_.reset(); delay_.reset(); dryDelay_.reset(); formantDry_.reset();
        fsL_.reset(); fsR_.reset(); lfo1_.reset(); lfo2_.reset(); cut_.reset(); gritL_.reset(); gritR_.reset();
        env_ = 0.0f; fbL_ = fbR_ = 0.0f; dcInL_ = dcInR_ = dcOutL_ = dcOutR_ = 0.0f;
        curvePos_ = 0.0; curveRunning_ = false; det_ = 0.0f; armed_ = true; holdoff_ = 0;
        smSemis_.snap (0); smHz_.snap (0); smSpread_.snap (0); smPitchAmt_.snap (0); smFreqAmt_.snap (0); smFormAmt_.snap (0); smFilterAmt_.snap (0);
        smFormant_.snap (0); smEchoOn_.snap (1); smWidth_.snap (1); smCurve_.snap (0); smBypass_.snap (0); smChar_.snap (0); smGrit_.snap (0);
        smMix_.snap (1); smOut_.snap (1); smDelay_.snap (250.0f * (float) sr_ * 0.001f); smGrain_.snap (50.0f * (float) sr_ * 0.001f);
        lowLog_ = std::log2 (20.0f); highLog_ = std::log2 (20000.0f);
        firstBlock_ = true;
    }

    void process (float* l, float* r, int numSamples, const Params& p)
    {
        const float delayMsNow = std::clamp (delayTimeMs (p), 1.0f, kMaxDelaySeconds * 1000.0f - 50.0f);
        if (firstBlock_)
        {
            smSemis_.snap (p.semis + p.cents * 0.01f); smHz_.snap (p.freqHz); smSpread_.snap (p.spread);
            smPitchAmt_.snap (p.pitchOn ? p.pitchMix : 0.0f); smFreqAmt_.snap (p.freqOn ? p.freqMix : 0.0f);
            smFormAmt_.snap (p.formantOn ? p.formantMix : 0.0f); smFilterAmt_.snap (p.filterOn ? p.filterMix : 0.0f);
            smFormant_.snap (p.formantOn ? p.formantShift : 0.0f); smEchoOn_.snap (p.echoOn ? 1.0f : 0.0f);
            smChar_.snap (p.formantOn ? p.charAmount : 0.0f); smGrit_.snap (p.formantOn ? p.grit : 0.0f);
            smWidth_.snap (p.width); smBypass_.snap (p.bypass ? 1.0f : 0.0f);
            smMix_.snap (p.mix); smOut_.snap (dbToGain (p.outDb));
            smDelay_.snap (delayMsNow * (float) sr_ * 0.001f); smGrain_.snap (p.grainMs * (float) sr_ * 0.001f);
            lowLog_ = std::log2 (std::max (20.0f, p.lowCutHz)); highLog_ = std::log2 (std::max (20.0f, p.highCutHz));
            firstBlock_ = false;
        }

        // filter cutoffs glide in the log domain; coefficients are refreshed once per call (control rate)
        {
            const float k = 1.0f - std::exp (-(float) numSamples / (0.02f * (float) sr_));
            lowLog_  += k * (std::log2 (std::max (20.0f, p.lowCutHz))  - lowLog_);
            highLog_ += k * (std::log2 (std::max (20.0f, p.highCutHz)) - highLog_);
            const bool lowActive  = p.lowCutHz  > 20.5f;
            const bool highActive = p.highCutHz < 19500.0f;
            cut_.setLowCut  (std::exp2 ((double) lowLog_),  lowActive  ? cutSections (p.lowCutSlope)  : 0, sr_);
            cut_.setHighCut (std::exp2 ((double) highLog_), highActive ? cutSections (p.highCutSlope) : 0, sr_);
        }

        const float aAtt = std::exp (-1.0f / (std::max (0.05f, p.envAttackMs)  * 0.001f * (float) sr_));
        const float aRel = std::exp (-1.0f / (std::max (0.5f,  p.envReleaseMs) * 0.001f * (float) sr_));
        const float sens = dbToGain (p.envSensDb);
        const float fb   = std::min (p.feedback, 0.97f);
        const float curveStep = (float) (1.0 / std::max (1.0, (double) p.curveTimeMs * 0.001 * sr_));
        const float trigThr   = dbToGain (p.curveThreshDb);
        const float detRel    = std::exp (-1.0f / (0.02f * (float) sr_));
        const float gritLp    = 1.0f - std::exp (-6.2831853f * 1500.0f / (float) sr_);
        const float gritTone  = 1.0f - std::exp (-6.2831853f * 9000.0f / (float) sr_);
        const float lat       = (float) latency_;
        // The feedback tap is shortened by the latency the repeat will have accumulated before it reaches the delay again
        // (the formant stage's latency, if it sits ahead of the delay in the chain), so repeats stay on the tempo grid.
        int posFormant = 0, posDelay = 0;
        for (int i = 0; i < kNumChain; ++i) { if (p.order[i] == ModFormant) posFormant = i; if (p.order[i] == ModDelay) posDelay = i; }
        const float latBeforeDelay = posFormant < posDelay ? lat : 0.0f;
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

            // --- per-sample control values
            const float baseSemis = smSemis_.next (p.semis + p.cents * 0.01f);
            const float baseHz    = smHz_.next (p.freqHz);
            const float st = std::clamp (baseSemis + m1 * p.lfo1ToPitch + m2 * p.lfo2ToPitch + e * p.envToPitch + curveVal * p.curveToPitch, -48.0f, 48.0f);
            const float hz = std::clamp (baseHz + m1 * p.lfo1ToFreq + m2 * p.lfo2ToFreq + e * p.envToFreq + curveVal * p.curveToFreq, -5000.0f, 5000.0f);
            const float ratio = std::exp2 (st * (1.0f / 12.0f));
            const float fShift = smFormant_.next (p.formantOn ? std::clamp (p.formantShift + curveVal * p.curveToFormant, -24.0f, 24.0f) : 0.0f);

            const float pitchAmt  = smPitchAmt_.next (p.pitchOn ? p.pitchMix : 0.0f);
            const float freqAmt   = smFreqAmt_.next (p.freqOn ? p.freqMix : 0.0f);
            const float formAmt   = smFormAmt_.next (p.formantOn ? p.formantMix : 0.0f);
            const float filtAmt   = smFilterAmt_.next (p.filterOn ? p.filterMix : 0.0f);
            const float charAmt   = smChar_.next (p.formantOn ? p.charAmount : 0.0f);
            const float gritAmt   = smGrit_.next (p.formantOn ? p.grit : 0.0f);
            const float spread    = smSpread_.next (p.spread);
            const float grain     = smGrain_.next (p.grainMs * (float) sr_ * 0.001f);
            const float echoAmt   = smEchoOn_.next (p.echoOn ? 1.0f : 0.0f);
            const float delaySmp  = smDelay_.next (delayMsNow * (float) sr_ * 0.001f);

            // --- the module chain, in the user's order. Echo repeats return to the chain input (so they get re-processed).
            float xL = inL + fbL_, xR = inR + fbR_;

            for (int slot = 0; slot < kNumChain; ++slot)
            {
                switch (p.order[slot])
                {
                    case ModPitch:
                    {
                        float pL, pR;
                        pitch_.process (xL, xR, ratio, grain, pL, pR);          // always runs so its buffer stays warm
                        xL += pitchAmt * (pL - xL); xR += pitchAmt * (pR - xR);
                        break;
                    }
                    case ModFormant:
                    {
                        float qL, qR;
                        formant_.process (xL, xR, fShift, p.formantDetailMs, p.charProfile, charAmt, qL, qR);   // fixed latency
                        formantDry_.write (xL, xR);
                        float dL, dR;
                        formantDry_.read ((float) latency_, dL, dR);
                        formantDry_.advance();
                        if (gritAmt > 0.001f) { qL = gritL_.process (qL, gritAmt, gritLp, gritTone); qR = gritR_.process (qR, gritAmt, gritLp, gritTone); }
                        xL = dL + formAmt * (qL - dL); xR = dR + formAmt * (qR - dR);
                        break;
                    }
                    case ModFreq:
                    {
                        const float fL = fsL_.process (xL, (double) hz, sr_);
                        const float fR = fsR_.process (xR, (double) (hz * (1.0f - 2.0f * spread)), sr_);
                        xL += freqAmt * (fL - xL); xR += freqAmt * (fR - xR);
                        break;
                    }
                    case ModDelay:
                    {
                        delay_.write (xL, xR);
                        float dL, dR, fL2, fR2;
                        delay_.read (delaySmp, dL, dR);                                          // audible echo: exactly the set time after the dry signal
                        delay_.read (std::max (1.0f, delaySmp - latBeforeDelay), fL2, fR2);      // feedback tap (see above)
                        delay_.advance();
                        xL += echoAmt * p.echo * dL; xR += echoAmt * p.echo * dR;
                        fbL_ = dcBlock (std::tanh (fL2 * fb), dcInL_, dcOutL_) * echoAmt;
                        fbR_ = dcBlock (std::tanh (fR2 * fb), dcInR_, dcOutR_) * echoAmt;
                        break;
                    }
                    case ModFilter:
                    {
                        float fL = xL, fR = xR;
                        cut_.process (fL, fR);
                        xL += filtAmt * (fL - xL); xR += filtAmt * (fR - xR);
                        break;
                    }
                    default: break;
                }
            }

            // --- dry path is delayed to line up with the (latent) wet path
            dryDelay_.write (inL, inR);
            float dryL, dryR;
            dryDelay_.read (lat, dryL, dryR);
            dryDelay_.advance();

            // --- output: mix, stereo width (mid/side), gain, bypass
            const float mix = smMix_.next (p.mix);
            float oL = dryL + mix * (xL - dryL), oR = dryR + mix * (xR - dryR);
            const float w = smWidth_.next (p.width);
            const float mid = 0.5f * (oL + oR), side = 0.5f * (oL - oR) * w;
            const float g = smOut_.next (dbToGain (p.outDb));
            oL = (mid + side) * g; oR = (mid - side) * g;
            const float bp = smBypass_.next (p.bypass ? 1.0f : 0.0f);
            l[n] = sanitize (oL + bp * (dryL - oL));
            r[n] = sanitize (oR + bp * (dryR - oR));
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
    StereoDelay delay_, dryDelay_, formantDry_;
    FreqShifter fsL_, fsR_;
    CutFilter cut_;
    GritChannel gritL_, gritR_;
    Lfo lfo1_, lfo2_;
    Smoother smSemis_, smHz_, smSpread_, smPitchAmt_, smFreqAmt_, smFormAmt_, smFilterAmt_, smMix_, smOut_, smDelay_, smGrain_,
             smFormant_, smEchoOn_, smWidth_, smCurve_, smBypass_, smChar_, smGrit_;
    float env_ = 0, fbL_ = 0, fbR_ = 0, dcInL_ = 0, dcInR_ = 0, dcOutL_ = 0, dcOutR_ = 0, lowLog_ = 4.32f, highLog_ = 14.3f;
    double curvePos_ = 0.0; bool curveRunning_ = false; float det_ = 0.0f; bool armed_ = true; int holdoff_ = 0;
    bool firstBlock_ = true;
};
} // namespace sf
