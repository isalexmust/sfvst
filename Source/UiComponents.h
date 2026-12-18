#pragma once
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Dsp.h"

namespace sfui
{
const juce::Colour kBg     { 0xff14161c };
const juce::Colour kPanel  { 0xff1d2029 };
const juce::Colour kInset  { 0xff10121a };
const juce::Colour kAccent { 0xff7fe3c3 };
const juce::Colour kWarn   { 0xffff9e5e };
const juce::Colour kText   { 0xffcfd6e4 };

// A toggle that ignores right-clicks (those open the MIDI-learn menu instead of flipping the button).
class LearnToggle : public juce::ToggleButton
{
public:
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) ToggleButton::mouseDown (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) ToggleButton::mouseUp (e); }
};

//==============================================================================
// Live modulation display. LFOs with a periodic shape show one cycle with a moving dot; random LFOs and
// the envelope follower show a scrolling history of the last few seconds.
class ModView : public juce::Component
{
public:
    enum class Kind { Lfo, Env };
    struct Source
    {
        std::function<int()> shape;           // LFO only
        std::function<float()> value;
        std::function<float()> phase;         // LFO only
        std::function<juce::String()> caption;
    };

    ModView (Kind k, Source s) : kind (k), src (std::move (s)) {}

    void tick()
    {
        hist[(size_t) histPos] = src.value();
        histPos = (histPos + 1) % kHist;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (kInset);
        g.fillRoundedRectangle (r, 5.0f);
        const auto area = r.reduced (4.0f, 5.0f);
        const float mid = area.getCentreY(), amp = area.getHeight() * 0.5f;

        g.setColour (juce::Colours::white.withAlpha (0.08f));
        if (kind == Kind::Lfo) g.drawHorizontalLine ((int) mid, area.getX(), area.getRight());
        else                   g.drawHorizontalLine ((int) area.getBottom(), area.getX(), area.getRight());

        const float v = hist[(size_t) ((histPos + kHist - 1) % kHist)];
        const int shape = kind == Kind::Lfo ? src.shape() : 0;

        if (kind == Kind::Lfo && sf::Lfo::isPeriodic (shape))
        {
            juce::Path p;
            for (float x = 0.0f; x <= area.getWidth(); x += 2.0f)
            {
                const float y = mid - sf::Lfo::shapeAt (shape, x / area.getWidth()) * amp;
                if (x == 0.0f) p.startNewSubPath (area.getX(), y); else p.lineTo (area.getX() + x, y);
            }
            g.setColour (kAccent.withAlpha (0.45f));
            g.strokePath (p, juce::PathStrokeType (1.4f));

            const float px = area.getX() + juce::jlimit (0.0f, 1.0f, src.phase()) * area.getWidth();
            g.setColour (kWarn.withAlpha (0.35f));
            g.drawVerticalLine ((int) px, area.getY(), area.getBottom());
            g.setColour (kWarn);
            g.fillEllipse (px - 3.5f, mid - v * amp - 3.5f, 7.0f, 7.0f);
        }
        else
        {
            juce::Path p;
            for (int i = 0; i < kHist; ++i)
            {
                const float x = area.getX() + area.getWidth() * (float) i / (float) (kHist - 1);
                const float val = hist[(size_t) ((histPos + i) % kHist)];
                const float y = kind == Kind::Lfo ? mid - val * amp : area.getBottom() - juce::jlimit (0.0f, 1.0f, val) * area.getHeight();
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            if (kind == Kind::Env)
            {
                juce::Path fill (p);
                fill.lineTo (area.getRight(), area.getBottom());
                fill.lineTo (area.getX(), area.getBottom());
                fill.closeSubPath();
                g.setColour (kAccent.withAlpha (0.18f));
                g.fillPath (fill);
            }
            g.setColour (kAccent);
            g.strokePath (p, juce::PathStrokeType (1.5f));
            g.setColour (kWarn);
            const float y = kind == Kind::Lfo ? mid - v * amp : area.getBottom() - juce::jlimit (0.0f, 1.0f, v) * area.getHeight();
            g.fillEllipse (area.getRight() - 3.5f, y - 3.5f, 7.0f, 7.0f);
        }

        g.setFont (juce::FontOptions (10.5f));
        g.setColour (kText.withAlpha (0.7f));
        g.drawText (kind == Kind::Env ? juce::String (juce::roundToInt (v * 100.0f)) + " %" : juce::String (v, 2),
                    getLocalBounds().reduced (7, 2), juce::Justification::topRight);
        if (src.caption)
            g.drawText (src.caption(), getLocalBounds().reduced (7, 2), juce::Justification::topLeft);
    }

private:
    static constexpr int kHist = 96;
    Kind kind;
    Source src;
    std::array<float, kHist> hist {};
    int histPos = 0;
};

//==============================================================================
// Drawable curve table: click and drag to draw, right-click for shapes/tools.
class CurveEditor : public juce::Component
{
public:
    using Table = std::array<std::atomic<float>, sf::kCurvePoints>;

    CurveEditor (Table& t, std::function<float()> playPosFn, std::function<void()> editedFn)
        : table (t), playPos (std::move (playPosFn)), edited (std::move (editedFn)) {}

    void showMenu()
    {
        juce::PopupMenu m, shapes;
        const char* const* names = sf::curveShapeNames();
        for (int i = 0; names[i] != nullptr; ++i) shapes.addItem (100 + i, names[i]);
        m.addSubMenu ("Shapes", shapes);
        m.addSeparator();
        m.addItem (1, "Invert");
        m.addItem (2, "Reverse");
        m.addItem (3, "Smooth");
        m.addItem (4, "Randomise (stepped)");
        juce::Component::SafePointer<CurveEditor> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r) { if (safe != nullptr && r != 0) safe->apply (r); });
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (kInset);
        g.fillRoundedRectangle (r, 5.0f);
        const auto a = r.reduced (4.0f);

        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (int i = 1; i < 8; ++i) g.drawVerticalLine ((int) (a.getX() + a.getWidth() * (float) i / 8.0f), a.getY(), a.getBottom());
        for (int i = 1; i < 4; ++i) g.drawHorizontalLine ((int) (a.getY() + a.getHeight() * (float) i / 4.0f), a.getX(), a.getRight());
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.drawHorizontalLine ((int) a.getCentreY(), a.getX(), a.getRight());

        juce::Path line, fill;
        for (int i = 0; i < sf::kCurvePoints; ++i)
        {
            const float x = a.getX() + a.getWidth() * (float) i / (float) (sf::kCurvePoints - 1);
            const float y = a.getCentreY() - table[(size_t) i].load (std::memory_order_relaxed) * a.getHeight() * 0.5f;
            if (i == 0) { line.startNewSubPath (x, y); fill.startNewSubPath (x, a.getCentreY()); fill.lineTo (x, y); }
            else        { line.lineTo (x, y); fill.lineTo (x, y); }
        }
        fill.lineTo (a.getRight(), a.getCentreY());
        fill.closeSubPath();
        g.setColour (kAccent.withAlpha (0.16f));
        g.fillPath (fill);
        g.setColour (kAccent);
        g.strokePath (line, juce::PathStrokeType (1.8f));

        const float pos = playPos();
        if (pos >= 0.0f)
        {
            const float x = a.getX() + juce::jlimit (0.0f, 1.0f, pos) * a.getWidth();
            g.setColour (kWarn);
            g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        }

        g.setFont (juce::FontOptions (10.5f));
        g.setColour (kText.withAlpha (0.45f));
        g.drawText ("Draw with the mouse  |  right-click: shapes & tools  |  centre = neutral (unipolar slots: bottom = neutral)",
                    getLocalBounds().reduced (8, 4), juce::Justification::bottomLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showMenu(); return; }
        lastIdx = -1;
        paintAt (e.position);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) paintAt (e.position); }
    void mouseUp (const juce::MouseEvent&) override { lastIdx = -1; if (edited) edited(); }

private:
    void paintAt (juce::Point<float> pt)
    {
        const auto a = getLocalBounds().toFloat().reduced (4.0f);
        const int idx = juce::jlimit (0, sf::kCurvePoints - 1, juce::roundToInt ((pt.x - a.getX()) / a.getWidth() * (float) (sf::kCurvePoints - 1)));
        float v = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * (pt.y - a.getY()) / a.getHeight());
        if (std::abs (v) < 0.03f) v = 0.0f;                       // magnetic centre line

        if (lastIdx < 0) table[(size_t) idx].store (v);
        else
        {
            const int lo = std::min (lastIdx, idx), hi = std::max (lastIdx, idx);
            for (int i = lo; i <= hi; ++i)
            {
                const float t = hi == lo ? 1.0f : (float) (i - lastIdx) / (float) (idx - lastIdx);
                table[(size_t) i].store (lastVal + t * (v - lastVal));
            }
        }
        lastIdx = idx; lastVal = v;
        repaint();
    }

    void apply (int id)
    {
        std::array<float, sf::kCurvePoints> v;
        for (int i = 0; i < sf::kCurvePoints; ++i) v[(size_t) i] = table[(size_t) i].load();

        if (id >= 100) for (int i = 0; i < sf::kCurvePoints; ++i) v[(size_t) i] = sf::curveShape (id - 100, (float) i / (float) (sf::kCurvePoints - 1));
        else if (id == 1) for (auto& x : v) x = -x;
        else if (id == 2) std::reverse (v.begin(), v.end());
        else if (id == 3)
        {
            auto o = v;
            for (int i = 0; i < sf::kCurvePoints; ++i)
            {
                float s = 0; int c = 0;
                for (int k = -3; k <= 3; ++k) { const int j = i + k; if (j >= 0 && j < sf::kCurvePoints) { s += o[(size_t) j]; ++c; } }
                v[(size_t) i] = s / (float) c;
            }
        }
        else if (id == 4)
        {
            juce::Random rnd;
            const int step = sf::kCurvePoints / 8;
            for (int i = 0; i < sf::kCurvePoints; i += step)
            {
                const float val = rnd.nextFloat() * 2.0f - 1.0f;
                for (int k = 0; k < step && i + k < sf::kCurvePoints; ++k) v[(size_t) (i + k)] = val;
            }
        }
        for (int i = 0; i < sf::kCurvePoints; ++i) table[(size_t) i].store (juce::jlimit (-1.0f, 1.0f, v[(size_t) i]));
        repaint();
        if (edited) edited();
    }

    Table& table;
    std::function<float()> playPos;
    std::function<void()> edited;
    int lastIdx = -1;
    float lastVal = 0.0f;
};
} // namespace sfui
