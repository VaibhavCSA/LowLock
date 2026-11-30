#include "Components.h"

namespace ui
{
using namespace juce;
using lowlock::ScopeFrame;

void drawCard (Graphics& g, Rectangle<float> r)
{
    ColourGradient grad (Theme::panel2, r.getX(), r.getY(), Theme::panel, r.getX(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (Theme::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
}

void drawHeading (Graphics& g, const String& text, Rectangle<int> r)
{
    g.setColour (Theme::dim);
    g.setFont (Theme::label (11.0f));
    g.drawText (text, r, Justification::centredLeft);
}

//==============================================================================
LnF::LnF()
{
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (PopupMenu::backgroundColourId, Theme::panel2);
    setColour (PopupMenu::highlightedBackgroundColourId, Theme::accentDark());
    setColour (TooltipWindow::backgroundColourId, Theme::panel2);
}

void LnF::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider&)
{
    const auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
    const float size = jmin (b.getWidth(), b.getHeight());
    const auto c = b.getCentre();
    const float r = size / 2 - 3.0f;
    const float ang = a0 + pos * (a1 - a0);

    Path track; track.addCentredArc (c.x, c.y, r, r, 0, a0, a1, true);
    g.setColour (Theme::well);
    g.strokePath (track, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
    Path val; val.addCentredArc (c.x, c.y, r, r, 0, a0, ang, true);
    g.setColour (Theme::accent);
    g.strokePath (val, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));

    const float br = r - 7.0f;
    ColourGradient body (Colour (0xff3b3530), c.x - br * 0.3f, c.y - br * 0.4f, Colour (0xff1a1715), c.x + br, c.y + br, true);
    g.setGradientFill (body);
    g.fillEllipse (c.x - br, c.y - br, br * 2, br * 2);
    g.setColour (Colour (0xff3a342e));
    g.drawEllipse (c.x - br, c.y - br, br * 2, br * 2, 1.0f);
    const Point<float> tip (c.x + (br - 4) * std::sin (ang), c.y - (br - 4) * std::cos (ang));
    const Point<float> mid (c.x + br * 0.15f * std::sin (ang), c.y - br * 0.15f * std::cos (ang));
    g.setColour (Theme::bone);
    g.drawLine ({ mid, tip }, 2.6f);
}

void LnF::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider&)
{
    const float cy = y + h * 0.5f;
    const auto track = Rectangle<float> ((float) x, cy - 3, (float) w, 6);
    g.setColour (Theme::well); g.fillRoundedRectangle (track, 3);
    g.setColour (Theme::line); g.drawRoundedRectangle (track, 3, 1);
    g.setGradientFill (ColourGradient (Theme::accentDark(), (float) x, cy, Theme::accent, pos, cy, false));
    g.fillRoundedRectangle (track.withRight (pos), 3);
    g.setColour (Theme::bone); g.fillEllipse (pos - 8, cy - 8, 16, 16);
    g.setColour (Theme::accent); g.drawEllipse (pos - 6.5f, cy - 6.5f, 13, 13, 3);
}

//==============================================================================
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& cap, std::function<String (float)> fmt)
    : caption (cap), format (std::move (fmt))
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
    slider.setMouseDragSensitivity (220);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    if (auto* p = s.getParameter (id)) slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}
void Knob::resized() { slider.setBounds (getLocalBounds().withTrimmedBottom (34)); }
void Knob::paint (Graphics& g)
{
    auto r = getLocalBounds().removeFromBottom (34);
    const auto v = (float) slider.getValue();
    g.setColour (Theme::bone); g.setFont (Theme::font (13.0f, true));
    g.drawText (format ? format (v) : String (v, 1), r.removeFromTop (17), Justification::centred);
    g.setColour (Theme::dim); g.setFont (Theme::label (10.5f));
    g.drawText (caption, r, Justification::centred);
}

HSlider::HSlider (AudioProcessorValueTreeState& s, const String& id, const String& cap, std::function<String (float)> fmt)
    : caption (cap), format (std::move (fmt))
{
    slider.setSliderStyle (Slider::LinearHorizontal);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
    att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    slider.setDoubleClickReturnValue (true, 0.0);
}
void HSlider::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (18)); }
void HSlider::paint (Graphics& g)
{
    auto r = getLocalBounds().removeFromTop (16);
    g.setFont (Theme::label (10.5f)); g.setColour (Theme::dim);
    g.drawText (caption, r, Justification::centredLeft);
    g.setColour (Theme::bone);
    g.drawText (format ((float) slider.getValue()), r, Justification::centredRight);
}

//==============================================================================
void Key::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (on ? Theme::accent.withAlpha (0.16f) : Colour (0xff181614));
    g.fillRoundedRectangle (r, 6);
    if (on) { g.setColour (Theme::accent.withAlpha (0.15f)); g.drawRoundedRectangle (r.reduced (2), 5, 3); }
    g.setColour (on ? Theme::accent : (hover ? Theme::dim : Theme::line));
    g.drawRoundedRectangle (r, 6, 1.2f);
    g.setColour (on ? Theme::accentLight() : Theme::dim);
    g.setFont (Theme::label (fontSize));
    if (sub.isEmpty()) g.drawText (text, getLocalBounds(), Justification::centred);
    else
    {
        auto b = getLocalBounds().reduced (0, 6);
        g.drawText (text, b.removeFromTop (b.getHeight() / 2), Justification::centredBottom);
        g.setFont (Theme::font (10.5f, false, 0.1f));
        g.drawText (sub, b, Justification::centredTop);
    }
}

ChoiceKeys::ChoiceKeys (AudioProcessorValueTreeState& s, const String& id, int cols, StringArray subs, std::function<void (int)> pick)
    : columns (cols), onPick (std::move (pick))
{
    auto* p = dynamic_cast<AudioParameterChoice*> (s.getParameter (id));
    jassert (p != nullptr);
    for (int i = 0; i < p->choices.size(); ++i)
    {
        auto* k = keys.add (new Key (p->choices[i], i < subs.size() ? subs[i] : String()));
        k->onClick = [this, i]
        {
            if (onPick) onPick (i);
            else att->setValueAsCompleteGesture ((float) i);
        };
        addAndMakeVisible (k);
    }
    att = std::make_unique<ParameterAttachment> (*p, [this] (float v)
    {
        for (int i = 0; i < keys.size(); ++i) keys[i]->setOn (i == (int) std::lround (v));
    });
    att->sendInitialUpdate();
}
void ChoiceKeys::resized()
{
    const int rows = (keys.size() + columns - 1) / columns, gap = 6;
    const float w = (getWidth() - gap * (columns - 1)) / (float) columns, h = (getHeight() - gap * (rows - 1)) / (float) rows;
    for (int i = 0; i < keys.size(); ++i)
        keys[i]->setBounds ((int) ((i % columns) * (w + gap)), (int) ((i / columns) * (h + gap)), (int) w, (int) h);
}

ToggleKey::ToggleKey (AudioProcessorValueTreeState& s, const String& id, const String& t) : Key (t)
{
    att = std::make_unique<ParameterAttachment> (*s.getParameter (id), [this] (float v) { value = v > 0.5f; setOn (value); });
    att->sendInitialUpdate();
    onClick = [this] { att->setValueAsCompleteGesture (value ? 0.0f : 1.0f); };
}

SwitchRow::SwitchRow (AudioProcessorValueTreeState& s, const String& id, const String& t, const String& d) : title (t), desc (d)
{
    att = std::make_unique<ParameterAttachment> (*s.getParameter (id), [this] (float v) { value = v > 0.5f; repaint(); });
    att->sendInitialUpdate();
}
void SwitchRow::mouseDown (const MouseEvent&) { att->setValueAsCompleteGesture (value ? 0.0f : 1.0f); }
void SwitchRow::paint (Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Colour (0xff26231f)); g.fillRect (r.removeFromBottom (1));
    auto sw = r.removeFromRight (36).withSizeKeepingCentre (34, 18).toFloat();
    g.setColour (value ? Theme::accentDark() : Theme::well); g.fillRoundedRectangle (sw, 9);
    g.setColour (value ? Theme::accent : Theme::line); g.drawRoundedRectangle (sw, 9, 1);
    g.setColour (value ? Colours::white : Theme::dim);
    g.fillEllipse (value ? sw.getRight() - 16 : sw.getX() + 2, sw.getY() + 2, 14, 14);
    auto t = r.reduced (0, 6);
    g.setColour (Theme::bone); g.setFont (Theme::font (13.0f));
    g.drawText (title, t.removeFromTop (t.getHeight() / 2), Justification::bottomLeft);
    g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
    g.drawText (desc, t, Justification::topLeft);
}

BandChip::BandChip (AudioProcessorValueTreeState& s, const String& id, const String& n, const String& rg) : name (n), range (rg)
{
    param = s.getParameter (id);
    att = std::make_unique<ParameterAttachment> (*param, [this] (float v) { value = v; repaint(); });
    att->sendInitialUpdate();
    setMouseCursor (MouseCursor::UpDownResizeCursor);
}
void BandChip::mouseDown (const MouseEvent&) { startValue = value; att->beginGesture(); }
void BandChip::mouseDrag (const MouseEvent& e) { att->setValueAsPartOfGesture (jlimit (0.0f, 100.0f, startValue - e.getDistanceFromDragStartY() * 0.5f)); }
void BandChip::mouseUp (const MouseEvent&) { att->endGesture(); }
void BandChip::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Theme::well); g.fillRoundedRectangle (r, 6);
    g.setColour (Theme::accent.withAlpha (0.18f));
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * value / 100.0f), 6);
    g.setColour (Theme::line); g.drawRoundedRectangle (r, 6, 1);
    auto t = getLocalBounds().reduced (10, 0);
    g.setFont (Theme::font (12.0f, true)); g.setColour (Theme::accent);
    g.drawText (name, t, Justification::centredLeft);
    g.setFont (Theme::font (11.5f)); g.setColour (Theme::dim);
    g.drawText (range, t, Justification::centred);
    g.setColour (Theme::bone);
    g.drawText (String ((int) std::lround (value)) + "%", t, Justification::centredRight);
}

//==============================================================================
void AutoMixRing::paint (Graphics& g)
{
    const auto st = proc.getAmState();
    const auto b = getLocalBounds().toFloat();
    const float size = jmin (b.getWidth(), b.getHeight());
    const auto c = b.getCentre();
    const float R = size / 2 - 14;
    float prog = 0;
    String top = "AUTO MIX", mid = "PRESS";
    switch (st)
    {
        case LowLockProcessor::AmState::Idle: prog = 0; break;
        case LowLockProcessor::AmState::Listening: prog = proc.getAmProgress(); mid = String (prog * (proc.getLastJob() == LowLockProcessor::Job::AutoMix ? 4.0f : 2.5f), 1) + " s"; top = "LISTENING"; break;
        case LowLockProcessor::AmState::Analyzing: prog = 1; mid = "..."; top = "ANALYSING"; break;
        case LowLockProcessor::AmState::Done: prog = 1; mid = "DONE"; if (proc.getLastJob() == LowLockProcessor::Job::AutoAlign) top = "AUTO ALIGN"; break;
        case LowLockProcessor::AmState::Failed: prog = 0; mid = "NO KICK"; top = "CHECK SIDECHAIN"; break;
    }
    g.setColour (Theme::well);
    g.drawEllipse (c.x - R, c.y - R, 2 * R, 2 * R, 16);
    if (prog > 0)
    {
        Path arc; arc.addCentredArc (c.x, c.y, R, R, 0, 0, MathConstants<float>::twoPi * prog, true);
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Theme::accent.withAlpha (0.08f * (4 - i)));
            g.strokePath (arc, PathStrokeType (12.0f + i * 6.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setGradientFill (ColourGradient (Theme::accentLight(), c.x - R, c.y - R, Theme::accentDark(), c.x + R, c.y + R, false));
        g.strokePath (arc, PathStrokeType (12.0f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    const float ir = R - 18;
    g.setColour (Colour (0xff16130f)); g.fillEllipse (c.x - ir, c.y - ir, 2 * ir, 2 * ir);
    g.setColour (Colour (0xff3a2a1d)); g.drawEllipse (c.x - ir, c.y - ir, 2 * ir, 2 * ir, 1);
    g.setColour (Theme::dim); g.setFont (Theme::label (11.5f));
    g.drawText (top, Rectangle<float> (c.x - ir, c.y - 30, 2 * ir, 18), Justification::centred);
    g.setColour (Theme::bone); g.setFont (Theme::font (mid.length() > 5 ? 24.0f : 32.0f, true));
    g.drawText (mid, Rectangle<float> (c.x - ir, c.y - 10, 2 * ir, 40), Justification::centred);
}

void StatusList::paint (Graphics& g)
{
    const auto st = proc.getAmState();
    const auto& r = proc.getLastResult();
    const bool done = st == LowLockProcessor::AmState::Done && proc.getLastJob() == LowLockProcessor::Job::AutoMix;
    const char* typeNames[] { "FREE", "ROLLING", "OFFBEAT", "REVERSE", "SUSTAIN", "808" };
    const double fs = proc.engine.getSampleRate();
    struct Row { String name, value; int state; }; // 0 waiting, 1 active, 2 done
    const bool listening = st == LowLockProcessor::AmState::Listening, analysing = st == LowLockProcessor::AmState::Analyzing;
    Row rows[] {
        { "Listening to loop", listening ? String (proc.getAmProgress() * 4.0f, 1) + " s" : (done ? "4.0 s" : "--"), listening ? 1 : (done || analysing ? 2 : 0) },
        { "Kick detected", done ? String (roundToInt (r.bpm)) + " BPM" : "--", done ? 2 : (analysing ? 1 : 0) },
        { "Phase aligned", done ? String (r.align.delaySamples / fs * 1000.0, 2) + " ms" : "--", done ? 2 : 0 },
        { "Sidechain fitted", done ? String (typeNames[(int) r.type]) : "--", done ? 2 : 0 },
        { "Bass level set", done ? String (r.bassLevelDb, 1) + " dB" : "--", done ? 2 : 0 } };
    int y = 0;
    for (auto& row : rows)
    {
        auto line = Rectangle<int> (0, y, getWidth(), 44);
        auto dot = line.removeFromLeft (26).withSizeKeepingCentre (20, 20).toFloat();
        if (row.state == 2) { g.setColour (Theme::accent); g.fillEllipse (dot); g.setColour (Colour (0xff140a03));
                              Path tick; tick.startNewSubPath (dot.getX() + 5, dot.getCentreY()); tick.lineTo (dot.getX() + 8.5f, dot.getCentreY() + 3.5f); tick.lineTo (dot.getRight() - 5, dot.getY() + 6);
                              g.strokePath (tick, PathStrokeType (2.0f)); }
        else { g.setColour (row.state == 1 ? Theme::accent : Theme::line); g.drawEllipse (dot.reduced (1), 2); }
        line.removeFromLeft (10);
        g.setColour (row.state ? Theme::bone : Theme::dim); g.setFont (Theme::font (13.5f));
        g.drawText (row.name, line, Justification::centredLeft);
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
        g.drawText (row.value, line, Justification::centredRight);
        g.setColour (Colour (0xff2d2924));
        for (int x = 0; x < getWidth(); x += 6) g.drawHorizontalLine (y + 43, (float) x, (float) x + 3);
        y += 44;
    }
}

void VerdictPanel::paint (Graphics& g)
{
    auto& e = proc.engine;
    const bool sc = e.sidechainPresent.load() && e.hits.load() > 0;
    auto v = [this] (const String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float match = e.phaseMatch.load(), room = e.kickRoomDb.load(), bal = e.balanceDb.load();
    const bool phaseOk = match >= 80, roomOk = room >= 6 || v (ids::bassType) == 5, balOk = std::abs (bal + 2.0f) <= 4.0f;
    const bool sub = v (ids::subMono) > 0.5f;
    String head; Colour hc;
    if (! sc) { head = "NO KICK YET"; hc = Theme::dim; }
    else if (phaseOk && roomOk && balOk) { head = String::fromUTF8 ("LOCKED IN \xe2\x9c\x93"); hc = Theme::ok; }
    else if (phaseOk || roomOk) { head = "ALMOST"; hc = Theme::warn; }
    else { head = "NEEDS WORK"; hc = Theme::accent; }
    auto r = getLocalBounds();
    g.setColour (hc); g.setFont (Theme::font (25.0f, true));
    g.drawText (head, r.removeFromTop (44), Justification::centredLeft);
    struct Item { String name, val; bool good; };
    Item items[] { { "Phase", sc ? (phaseOk ? "GOOD" : String ((int) match) + "%") : "--", phaseOk },
                   { "Balance", sc ? (balOk ? "GOOD" : (bal > 2 ? "BASS LOUD" : "BASS QUIET")) : "--", balOk },
                   { "Kick room", sc ? (roomOk ? "GOOD" : "TIGHT") : "--", roomOk },
                   { "Sub mono", sub ? "ON" : "OFF", true } };
    for (auto& it : items)
    {
        auto line = r.removeFromTop (44);
        g.setColour (Theme::bone); g.setFont (Theme::font (13.5f));
        g.drawText (it.name, line, Justification::centredLeft);
        g.setColour (it.val == "--" ? Theme::dim : (it.good ? Theme::ok : Theme::warn)); g.setFont (Theme::font (13.5f, true));
        g.drawText (it.val, line, Justification::centredRight);
        g.setColour (Colour (0xff2d2924));
        for (int x = 0; x < getWidth(); x += 6) g.drawHorizontalLine (line.getBottom() - 1, (float) x, (float) x + 3);
    }
    r.removeFromTop (12);
    g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
    String note = ! sc ? "Route the kick to the sidechain input, play the loop, then press AUTO MIX."
                : phaseOk && roomOk ? "Low end adds up. Kick transient has clear space."
                : ! phaseOk ? "Kick and bass partly cancel. Try AUTO ALIGN or PER HIT."
                : "Bass masks the kick. Raise SC AMOUNT or LENGTH.";
    g.drawFittedText (note, r.removeFromTop (70), Justification::topLeft, 4, 1.0f);
}

//==============================================================================
namespace
{
    Path wavePath (const float* d, int n, Rectangle<float> r, float scale)
    {
        Path p;
        for (int i = 0; i < n; ++i)
        {
            const float x = r.getX() + r.getWidth() * i / (float) jmax (1, n - 1);
            const float y = r.getCentreY() - jlimit (-1.2f, 1.2f, d[i] * scale) * r.getHeight() * 0.42f;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    }
    void grid (Graphics& g, Rectangle<float> r, int cols)
    {
        g.setColour (Colour (0xff2a2622));
        for (int i = 0; i <= cols; ++i) g.drawVerticalLine ((int) (r.getX() + r.getWidth() * i / cols), r.getY(), r.getBottom());
    }
    void emptyNote (Graphics& g, Rectangle<float> r, const String& s)
    {
        g.setColour (Theme::dim); g.setFont (Theme::font (13.0f));
        g.drawText (s, r, Justification::centred);
    }
}

void OverlayGraph::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    grid (g, r, 8);
    const int n = jmin (frame.len, ScopeFrame::kPoints) / 2; // show the first ~250 ms
    if (n < 8)
    {
        g.setColour (Colour (0xff3a342e)); g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        emptyNote (g, r, "Waiting for audio...");
        return;
    }
    auto peakOf = [n] (const float* d) { float pk = 1.0e-4f; for (int i = 0; i < n; ++i) pk = jmax (pk, std::abs (d[i])); return pk; };
    const float pkK = peakOf (frame.kick.data()), pkB = peakOf (frame.bassAligned.data());
    auto tag = [&g] (Rectangle<float> lane, const String& s, Colour c)
    {
        g.setFont (Theme::label (10.0f)); g.setColour (c.withAlpha (0.8f));
        g.drawText (s, lane.reduced (8, 4).toNearestInt(), Justification::topRight);
    };

    if (frame.freeRun)
    {   // no kick trigger: show the bass alone so the graph never looks dead
        g.setColour (Colour (0xff3a342e)); g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        g.setColour (Theme::bone.withAlpha (0.85f));
        g.strokePath (wavePath (frame.bassAligned.data(), n, r, 1.0f / pkB), PathStrokeType (2.0f));
        tag (r, String::fromUTF8 ("NO KICK \xc2\xb7 BASS ONLY"), Theme::dim);
    }
    else if (split)
    {   // two lanes, each scaled to its own peak, so a quiet bass is still readable
        auto top = r.withHeight (r.getHeight() * 0.5f), bot = top.withY (top.getBottom());
        g.setColour (Colour (0xff3a342e));
        g.drawHorizontalLine ((int) top.getCentreY(), r.getX(), r.getRight());
        g.drawHorizontalLine ((int) bot.getCentreY(), r.getX(), r.getRight());
        g.setColour (Theme::line); g.drawHorizontalLine ((int) top.getBottom(), r.getX(), r.getRight());
        g.setColour (Theme::accent); g.strokePath (wavePath (frame.kick.data(), n, top, 1.0f / pkK), PathStrokeType (2.0f));
        g.setColour (Theme::bone);   g.strokePath (wavePath (frame.bassAligned.data(), n, bot, 1.0f / pkB), PathStrokeType (2.0f));
        tag (top, "KICK", Theme::accent);
        tag (bot, "BASS  x" + String (pkK / pkB, pkK / pkB < 10 ? 1 : 0), Theme::bone);
    }
    else
    {
        g.setColour (Colour (0xff3a342e)); g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
        const float sc = 1.0f / jmax (pkK, pkB);
        // only shade where BOTH are actually sounding: a near-silent bass is not "cancelling"
        const float thr = 0.06f;
        Path hatchClip;
        for (int i = 0; i < n; ++i)
        {
            const float k = frame.kick[(size_t) i] * sc, b = frame.bassAligned[(size_t) i] * sc;
            if (std::abs (k) < thr || std::abs (b) < thr) continue;
            const float x = r.getX() + r.getWidth() * i / (float) (n - 1), w = r.getWidth() / (float) (n - 1) + 0.6f;
            const float yk = r.getCentreY() - k * r.getHeight() * 0.42f, yb = r.getCentreY() - b * r.getHeight() * 0.42f;
            auto seg = Rectangle<float> (x, jmin (yk, yb), w, std::abs (yk - yb));
            if (k * b >= 0) { g.setColour (Theme::bone.withAlpha (0.13f)); g.fillRect (seg); }
            else hatchClip.addRectangle (seg);
        }
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (hatchClip);
            g.setColour (Theme::accent.withAlpha (0.10f)); g.fillRect (r);
            g.setColour (Theme::accent.withAlpha (0.7f));
            for (float x = r.getX() - r.getHeight(); x < r.getRight(); x += 6) g.drawLine (x, r.getBottom(), x + r.getHeight(), r.getY(), 1.4f);
        }
        // kick underneath, bass on top: if they coincide the white line stays visible
        g.setColour (Theme::accent); g.strokePath (wavePath (frame.kick.data(), n, r, sc), PathStrokeType (2.6f));
        g.setColour (Theme::bone);   g.strokePath (wavePath (frame.bassAligned.data(), n, r, sc), PathStrokeType (1.6f));
        if (pkB < 0.03f * pkK) tag (r, "BASS SILENT UNDER KICK", Theme::dim);
    }

    if (misrouted)
    {
        auto banner = r.withSizeKeepingCentre (jmin (r.getWidth() - 40, 560.0f), 46);
        g.setColour (Colour (0xf0181513)); g.fillRoundedRectangle (banner, 8);
        g.setColour (Theme::warn); g.drawRoundedRectangle (banner.reduced (0.5f), 8, 1.4f);
        g.setFont (Theme::label (11.5f));
        g.drawFittedText (String::fromUTF8 ("SIDECHAIN = MAIN INPUT \xe2\x80\x94 route the KICK to the sidechain"),
                          banner.reduced (12, 4).toNearestInt(), Justification::centred, 2);
    }
}

void ClashMap::paint (Graphics& g)
{
    const int gap = 6;
    const float w = (getWidth() - 3 * gap) / 4.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float v = jlimit (0.0f, 100.0f, proc.engine.clash[i].load());
        auto r = Rectangle<float> (i * (w + gap), 0, w, (float) getHeight());
        g.setColour (Colour (0xff141210)); g.fillRoundedRectangle (r, 6);
        const bool bad = v > 25;
        g.setColour (bad ? Theme::accent.withAlpha (0.35f) : Theme::bone.withAlpha (0.12f));
        g.fillRoundedRectangle (r.withTop (r.getBottom() - r.getHeight() * jmax (0.04f, v / 60.0f)).reduced (0.5f), 6);
        g.setColour (Theme::line); g.drawRoundedRectangle (r, 6, 1);
        auto t = r.reduced (8, 6).toNearestInt();
        g.setFont (Theme::font (11.5f)); g.setColour (Theme::dim);
        g.drawText ("BEAT " + String (i + 1), t, Justification::bottomLeft);
        g.setColour (bad ? Theme::accentLight() : Theme::bone);
        g.drawText (String ((int) std::lround (v)) + "% clash", t, Justification::bottomRight);
    }
}

//==============================================================================
Point<float> CurveEditor::toScreen (float x, float y) const
{
    const auto r = getLocalBounds().toFloat().reduced (6);
    return { r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight() * 0.9f };
}

int CurveEditor::hitPoint (Point<float> p) const
{
    const auto c = proc.getCurve();
    for (int i = 0; i < c.n; ++i) if (toScreen (c.x[(size_t) i], c.y[(size_t) i]).getDistanceFrom (p) < 10) return i;
    return -1;
}

void CurveEditor::mouseDown (const MouseEvent& e)
{
    dragging = hitPoint (e.position);
    if (e.mods.isPopupMenu() && dragging >= 0)
    {
        auto c = proc.getCurve(); c.remove (dragging); proc.setCurve (c); dragging = -1; repaint();
    }
}

void CurveEditor::mouseDrag (const MouseEvent& e)
{
    if (dragging < 0) return;
    const auto r = getLocalBounds().toFloat().reduced (6);
    auto c = proc.getCurve();
    float x = jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth());
    const float y = jlimit (0.0f, 1.0f, (r.getBottom() - e.position.y) / (r.getHeight() * 0.9f));
    if (dragging == 0) x = 0; else if (dragging == c.n - 1) x = 1;
    else x = jlimit (c.x[(size_t) dragging - 1] + 0.005f, c.x[(size_t) dragging + 1] - 0.005f, x);
    c.x[(size_t) dragging] = x; c.y[(size_t) dragging] = y;
    proc.setCurve (c);
    repaint();
}

void CurveEditor::mouseDoubleClick (const MouseEvent& e)
{
    if (hitPoint (e.position) >= 0) return;
    const auto r = getLocalBounds().toFloat().reduced (6);
    auto c = proc.getCurve();
    c.add ((e.position.x - r.getX()) / r.getWidth(), (r.getBottom() - e.position.y) / (r.getHeight() * 0.9f));
    proc.setCurve (c);
    repaint();
}

void CurveEditor::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    grid (g, r, 8);
    const int n = jmin (frame.len, ScopeFrame::kPoints);
    if (n > 8)
    {
        float pk = 1.0e-4f;
        for (int i = 0; i < n; ++i) pk = jmax (pk, std::abs (frame.kick[(size_t) i]), std::abs (frame.bassOut[(size_t) i]));
        Graphics::ScopedSaveState s (g);
        g.setOpacity (0.6f);
        g.setColour (Theme::bone); g.strokePath (wavePath (frame.bassOut.data(), n, r, 1.0f / pk), PathStrokeType (1.5f));
        g.setColour (Theme::accent); g.strokePath (wavePath (frame.kick.data(), n, r, 1.0f / pk), PathStrokeType (1.5f));
    }
    const auto c = proc.getCurve();
    const float tension = proc.apvts.getRawParameterValue (ids::curve)->load();
    Path curve, area;
    const auto ri = r.reduced (6);
    for (int i = 0; i <= 200; ++i)
    {
        const float t = i / 200.0f;
        const auto p = toScreen (t, c.eval (t, tension));
        if (i == 0) { curve.startNewSubPath (p); area.startNewSubPath (p.x, ri.getBottom()); }
        else curve.lineTo (p);
        area.lineTo (p);
    }
    area.lineTo (ri.getRight(), ri.getBottom()); area.closeSubPath();
    g.setColour (Theme::accent.withAlpha (0.09f)); g.fillPath (area);
    g.setColour (Theme::accentLight()); g.strokePath (curve, PathStrokeType (2.5f));
    for (int i = 0; i < c.n; ++i)
    {
        const auto p = toScreen (c.x[(size_t) i], c.y[(size_t) i]);
        g.setColour (Colour (0xff16130f)); g.fillEllipse (p.x - 6, p.y - 6, 12, 12);
        g.setColour (Theme::accentLight()); g.drawEllipse (p.x - 5.5f, p.y - 5.5f, 11, 11, 2.5f);
    }
}

void Readout::paint (Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Theme::dim); g.setFont (Theme::label (11.5f));
    g.drawText (title, r.removeFromTop (18), Justification::centred);
    g.setColour (colour); g.setFont (Theme::font (34.0f, true));
    g.drawText (value, r.removeFromTop (42), Justification::centred);
    g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
    g.drawText (sub, r.removeFromTop (18), Justification::centred);
}
} // namespace ui
