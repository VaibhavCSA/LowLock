// FENIX LowLock - GUI building blocks (dark + orange theme).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"

namespace ui
{
struct Theme
{
    static inline juce::Colour bg { 0xff121110 }, panel { 0xff1b1917 }, panel2 { 0xff23201d }, line { 0xff34302b },
                               bone { 0xffece3d3 }, dim { 0xff8a8076 }, ok { 0xff7fd18b }, warn { 0xffffc04d }, well { 0xff0e0d0c };
    static inline juce::Colour accent { 0xffff6a13 };
    static juce::Colour accentLight() { return accent.brighter (0.45f); }
    static juce::Colour accentDark() { return accent.darker (0.35f); }
    static juce::Colour swatch (int i)
    {
        static const juce::uint32 c[] { 0xffff6a13, 0xffe0480a, 0xffff9a2e, 0xffd4c6ae };
        return juce::Colour (c[juce::jlimit (0, 3, i)]);
    }
    static juce::Font font (float size, bool bold = false, float kern = 0.0f)
    {
        return juce::Font (juce::FontOptions (size).withStyle (bold ? "Bold" : "Regular").withKerningFactor (kern));
    }
    static juce::Font label (float size = 10.5f) { return font (size, true, 0.18f); }
};

void drawCard (juce::Graphics& g, juce::Rectangle<float> r);
void drawHeading (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r);

class LnF : public juce::LookAndFeel_V4
{
public:
    LnF();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
};

// Rotary knob with value + caption underneath.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& caption,
          std::function<juce::String (float)> fmt = {});
    void resized() override;
    void paint (juce::Graphics& g) override;
    juce::Slider slider;
private:
    juce::String caption;
    std::function<juce::String (float)> format;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Horizontal slider with caption + value on top.
class HSlider : public juce::Component
{
public:
    HSlider (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& caption,
             std::function<juce::String (float)> fmt);
    void resized() override;
    void paint (juce::Graphics& g) override;
    juce::Slider slider;
private:
    juce::String caption;
    std::function<juce::String (float)> format;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

// Flat "key" button (lit when on).
class Key : public juce::Component
{
public:
    explicit Key (const juce::String& t, const juce::String& s = {}) : text (t), sub (s) {}
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void setOn (bool b) { if (b != on) { on = b; repaint(); } }
    std::function<void()> onClick;
    juce::String text, sub;
    float fontSize = 11.0f;
private:
    bool on = false, hover = false;
};

// Row/grid of keys bound to a choice parameter.
class ChoiceKeys : public juce::Component
{
public:
    ChoiceKeys (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, int columns,
                juce::StringArray subs = {}, std::function<void (int)> onPick = {});
    void resized() override;
    int columns;
    juce::OwnedArray<Key> keys;
private:
    std::unique_ptr<juce::ParameterAttachment> att;
    std::function<void (int)> onPick;
};

// Bool parameter bound to a key.
class ToggleKey : public Key
{
public:
    ToggleKey (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& text);
private:
    std::unique_ptr<juce::ParameterAttachment> att;
    bool value = false;
};

// Settings row: title, description, switch.
class SwitchRow : public juce::Component
{
public:
    SwitchRow (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& title, const juce::String& desc);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::String title, desc;
    bool value = false;
    std::unique_ptr<juce::ParameterAttachment> att;
};

// Draggable % chip (multi band depth).
class BandChip : public juce::Component
{
public:
    BandChip (juce::AudioProcessorValueTreeState& s, const juce::String& paramId, const juce::String& name, const juce::String& range);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    juce::String name, range;
    float value = 0, startValue = 0;
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> att;
};

//==============================================================================
class AutoMixRing : public juce::Component
{
public:
    explicit AutoMixRing (LowLockProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override { proc.startJob (LowLockProcessor::Job::AutoMix); }
    float pulse = 0;
private:
    LowLockProcessor& proc;
};

class StatusList : public juce::Component
{
public:
    explicit StatusList (LowLockProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override;
private:
    LowLockProcessor& proc;
};

class VerdictPanel : public juce::Component
{
public:
    explicit VerdictPanel (LowLockProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override;
private:
    LowLockProcessor& proc;
};

class OverlayGraph : public juce::Component
{
public:
    void paint (juce::Graphics& g) override;
    lowlock::ScopeFrame frame;
    bool lowView = true;
    bool split = false;      // kick lane on top, bass lane below, each auto-scaled
    bool misrouted = false;  // sidechain is a copy of the main input
};

class ClashMap : public juce::Component
{
public:
    explicit ClashMap (LowLockProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override;
private:
    LowLockProcessor& proc;
};

class CurveEditor : public juce::Component
{
public:
    explicit CurveEditor (LowLockProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    lowlock::ScopeFrame frame;
private:
    juce::Point<float> toScreen (float x, float y) const;
    int hitPoint (juce::Point<float> p) const;
    LowLockProcessor& proc;
    int dragging = -1;
};

class Readout : public juce::Component
{
public:
    void paint (juce::Graphics& g) override;
    juce::String title, value, sub;
    juce::Colour colour = Theme::accent;
};
} // namespace ui
