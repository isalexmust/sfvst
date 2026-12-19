#pragma once
#include <array>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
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

// One colour per modulation source (LFO 1, LFO 2, LFO 3, envelope, curve): used on the drag chips and on the knob rings.
const juce::Colour kSrcColours[5] = { juce::Colour (0xffff7a90), juce::Colour (0xffffc857), juce::Colour (0xff6ec1ff),
                                      juce::Colour (0xffb78cff), juce::Colour (0xff8aff7a) };

//==============================================================================
// Pill-shaped on/off switch. Ignores right-clicks (those open the MIDI-learn menu instead of flipping the button).
// `shownOff` draws it disengaged without touching the parameter (used while the plugin is bypassed).
class LearnToggle : public juce::ToggleButton
{
public:
    bool shownOff = false;
    juce::Colour onColour = kAccent;

    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) ToggleButton::mouseDown (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) ToggleButton::mouseUp (e); }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool on = getToggleState() && ! shownOff;
        g.setColour (on ? onColour.withAlpha (over ? 1.0f : 0.88f) : kInset.brighter (over ? 0.15f : 0.0f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (on ? onColour : kText.withAlpha (0.3f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.2f);
        g.setColour (on ? kBg : kText.withAlpha (shownOff ? 0.35f : 0.7f));
        g.setFont (juce::FontOptions (juce::jmin (12.0f, r.getHeight() * 0.62f), juce::Font::bold));
        g.drawText (getButtonText(), r, juce::Justification::centred);
    }
};

// Little padlock: locked modules are skipped by the randomiser.
class LockButton : public juce::ToggleButton
{
public:
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        const bool locked = getToggleState();
        const auto col = locked ? kWarn : kText.withAlpha (over ? 0.8f : 0.45f);
        const float cx = r.getCentreX(), w = r.getWidth() * 0.62f;
        const float bodyTop = r.getY() + r.getHeight() * 0.45f;
        const auto body = juce::Rectangle<float> (cx - w * 0.5f, bodyTop, w, r.getBottom() - bodyTop);

        juce::Path shackle;
        const float sw = w * 0.32f, sh = r.getHeight() * 0.34f;
        if (locked) shackle.addCentredArc (cx, bodyTop, sw, sh, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        else        shackle.addCentredArc (cx + sw * 0.9f, bodyTop - 1.5f, sw, sh, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi * 0.55f, true);
        if (locked) { shackle.startNewSubPath (cx - sw, bodyTop); shackle.lineTo (cx - sw, bodyTop + 1.0f); shackle.startNewSubPath (cx + sw, bodyTop); shackle.lineTo (cx + sw, bodyTop + 1.0f); }
        else        { shackle.startNewSubPath (cx - sw + sw * 0.9f, bodyTop - 1.5f); shackle.lineTo (cx - sw + sw * 0.9f, bodyTop + 1.0f); }
        g.setColour (col);
        g.strokePath (shackle, juce::PathStrokeType (1.6f));
        g.fillRoundedRectangle (body, 2.0f);
        g.setColour (kBg);
        g.fillEllipse (body.getCentreX() - 1.3f, body.getCentreY() - 1.8f, 2.6f, 2.6f);
    }
};

//==============================================================================
// Header strip: the module's name (drag to re-order) or a modulation source chip (drag onto a knob).
class DragHandle : public juce::Component, public juce::SettableTooltipClient
{
public:
    juce::String text;
    juce::Colour colour = kAccent;
    bool chip = false;                       // chip: filled pill in the source's colour
    std::function<void (const juce::MouseEvent&)> onDown, onDrag, onUp;

    DragHandle() { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        if (chip)
        {
            g.setColour (colour.withAlpha (0.2f));
            g.fillRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f);
            g.setColour (colour);
            g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.3f);
        }
        const float gx = r.getX() + (chip ? 9.0f : 3.0f), gy = r.getCentreY();
        g.setColour ((chip ? colour : kText).withAlpha (0.65f));
        for (int c = 0; c < 2; ++c)
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (gx + (float) c * 4.0f - 1.1f, gy + (float) i * 4.0f - 1.1f, 2.2f, 2.2f);
        g.setColour (chip ? colour : kAccent.withAlpha (0.85f));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (text, r.withTrimmedLeft (chip ? 22.0f : 14.0f), juce::Justification::centredLeft);
    }

    void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (onUp) onUp (e); }
};

// A module / section box. Draws its own background; fades when its On switch is off and greys out when the plugin is bypassed.
class Panel : public juce::Component
{
public:
    juce::String title;                           // drawn only when there is no handle
    bool drawTitle = false;
    int chainIndex = -1;                          // 1-based position badge for chain modules
    bool lifted = false;                          // being dragged
    std::function<bool()> isOn, isGrey;
    std::function<void()> onLayout;
    bool hasSlots = false;
    juce::Rectangle<int> capTarget, capDepth, capPolarity;

    void resized() override { if (onLayout) onLayout(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (kPanel);
        g.fillRoundedRectangle (r, 8.0f);
        if (lifted) { g.setColour (kAccent.withAlpha (0.9f)); g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f); }

        if (chainIndex > 0)
        {
            const auto b = juce::Rectangle<float> (9.0f, 9.0f, 18.0f, 18.0f);
            g.setColour (kAccent.withAlpha (0.18f)); g.fillEllipse (b);
            g.setColour (kAccent); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (juce::String (chainIndex), b, juce::Justification::centred);
        }
        if (drawTitle)
        {
            g.setColour (kAccent.withAlpha (0.85f)); g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (title, 12, 8, getWidth() - 24, 18, juce::Justification::centredLeft);
        }
        if (hasSlots)
        {
            g.setColour (kText.withAlpha (0.5f));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("MODULATION TARGET", capTarget,   juce::Justification::centredLeft);
            g.drawText ("DEPTH",             capDepth,    juce::Justification::centred);
            g.drawText ("POLARITY",          capPolarity, juce::Justification::centredLeft);
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        if (isGrey && isGrey())
        {
            g.setColour (juce::Colour (0xff2a2c32).withAlpha (0.8f));
            g.fillRoundedRectangle (r, 8.0f);
        }
        else if (isOn && ! isOn())
        {
            g.setColour (kBg.withAlpha (0.55f));
            g.fillRoundedRectangle (r.withTrimmedTop (36.0f), 6.0f);
        }
    }
};

//==============================================================================
// Rotary knob that can receive a dropped modulation source and draws that source's range / live position as a ring.
class ModSlider : public juce::Slider, public juce::DragAndDropTarget
{
public:
    int paramIdx = -1;
    bool acceptsMod = false;
    bool dragOver = false;
    std::function<void (juce::Graphics&, juce::Point<float> centre, float radius, float startAngle, float endAngle)> drawMods;
    std::function<void (int src)> onModDropped;

    bool isInterestedInDragSource (const SourceDetails& d) override { return acceptsMod && d.description.toString().startsWith ("sfsrc:"); }
    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit  (const SourceDetails&) override { dragOver = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dragOver = false; repaint();
        if (onModDropped) onModDropped (d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue());
    }
};

class SfLook : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (1.0f);
        const float radius = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float alpha = s.isEnabled() ? 1.0f : 0.35f;
        const float arcR = radius - 8.0f, lw = 3.4f;

        juce::Path track;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, a0, a1, true);
        g.setColour (kInset.brighter (0.3f).withAlpha (alpha));
        g.strokePath (track, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float angle = a0 + pos * (a1 - a0);
        float origin = a0;
        if (s.getMinimum() < 0.0 && s.getMaximum() > 0.0) origin = a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0);
        if (std::abs (angle - origin) > 0.01f)
        {
            juce::Path v;
            v.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, std::min (origin, angle), std::max (origin, angle), true);
            g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId).withAlpha (alpha));
            g.strokePath (v, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float bodyR = arcR - lw - 1.0f;
        g.setColour (kPanel.brighter (0.2f).withAlpha (alpha));
        g.fillEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);
        g.setColour (kText.withAlpha (0.85f * alpha));
        g.drawLine (c.x + bodyR * 0.3f * std::sin (angle), c.y - bodyR * 0.3f * std::cos (angle),
                    c.x + bodyR * 0.92f * std::sin (angle), c.y - bodyR * 0.92f * std::cos (angle), 2.0f);

        if (auto* ms = dynamic_cast<ModSlider*> (&s))
            if (ms->drawMods) ms->drawMods (g, c, radius - 1.8f, a0, a1);
    }
};

// Parameter-attached button that opens a two-level menu (category > profile) for the 48 "Character" profiles.
class ProfileButton : public juce::TextButton
{
public:
    explicit ProfileButton (juce::RangedAudioParameter& p)
        : param (p), att (p, [this] (float v) { setIndex ((int) std::lround (v)); })
    {
        setColour (juce::TextButton::buttonColourId, kPanel.brighter (0.12f));
        setColour (juce::TextButton::textColourOffId, kText);
        setColour (juce::TextButton::textColourOnId, kText);
        att.sendInitialUpdate();
    }

    int getIndex() const { return index; }

    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) TextButton::mouseDown (e); }
    void mouseUp   (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) TextButton::mouseUp (e); }

    using juce::Button::clicked;
    void clicked() override
    {
        juce::PopupMenu m;
        for (int c = 0; c < sf::kNumCharCats; ++c)
        {
            juce::PopupMenu sub;
            for (int i = 0; i < sf::kProfPerCat; ++i)
                sub.addItem (1 + c * sf::kProfPerCat + i, sf::kProfiles[c * sf::kProfPerCat + i].name, true, c * sf::kProfPerCat + i == index);
            m.addSubMenu (sf::kCharCatNames[c], sub, true, nullptr, index / sf::kProfPerCat == c);
        }
        juce::Component::SafePointer<ProfileButton> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
        {
            if (safe != nullptr && r > 0) safe->att.setValueAsCompleteGesture ((float) (r - 1));
        });
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const int step = w.deltaY > 0 ? 1 : (w.deltaY < 0 ? -1 : 0);
        if (step != 0) att.setValueAsCompleteGesture ((float) ((index + step + sf::kNumProfiles) % sf::kNumProfiles));
    }

private:
    void setIndex (int i)
    {
        index = juce::jlimit (0, sf::kNumProfiles - 1, i);
        setButtonText (juce::String (sf::kCharCatNames[index / sf::kProfPerCat]) + "  >  " + sf::kProfiles[index].name);
    }

    juce::RangedAudioParameter& param;
    juce::ParameterAttachment att;
    int index = 0;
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
