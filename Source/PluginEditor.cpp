#include "PluginEditor.h"

using namespace juce;
using ui::Theme;

namespace
{
struct Painter : Component
{
    std::function<void (Graphics&)> fn;
    explicit Painter (std::function<void (Graphics&)> f) : fn (std::move (f)) { setInterceptsMouseClicks (false, false); }
    void paint (Graphics& g) override { if (fn) fn (g); }
};

void legend (Graphics& g, Rectangle<int> r, std::initializer_list<std::pair<String, int>> items) // 0 kick 1 bass 2 adds 3 cancels 4 curve
{
    int x = r.getRight();
    g.setFont (Theme::label (10.5f));
    for (auto it = std::rbegin (items); it != std::rend (items); ++it)
    {
        const int tw = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), it->first) + 6;
        x -= tw;
        g.setColour (Theme::dim); g.drawText (it->first, x, r.getY(), tw, r.getHeight(), Justification::centredLeft);
        x -= 20;
        const auto sw = Rectangle<float> ((float) x, r.getCentreY() - 1.5f, 15, 3);
        switch (it->second)
        {
            case 0: g.setColour (Theme::accent); g.fillRect (sw); break;
            case 1: g.setColour (Theme::bone); g.fillRect (sw); break;
            case 2: g.setColour (Theme::bone.withAlpha (0.35f)); g.fillRect (sw); break;
            case 3: g.setColour (Theme::accent); for (int i = 0; i < 4; ++i) g.drawLine (sw.getX() + i * 4.0f, sw.getBottom() + 1, sw.getX() + i * 4.0f + 3, sw.getY() - 1, 1.2f); break;
            default: g.setColour (Theme::accentLight()); g.fillRect (sw); break;
        }
        x -= 14;
    }
}

String ms (float v) { return (v >= 0 ? "+" : "") + String (v, 2) + " ms"; }
String deg (float v) { return (v >= 0 ? "+" : "") + String (roundToInt (v)) + String::fromUTF8 ("\xc2\xb0"); }
String pct (float v) { return String ((int) std::lround (v)) + "%"; }
String dB (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; }
String hz (float v) { return String ((int) std::lround (v)) + " Hz"; }
} // namespace

//==============================================================================
LowLockEditor::LowLockEditor (LowLockProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    Theme::accent = Theme::swatch (proc.getTheme());
    setLookAndFeel (&lnf);
    const char* names[] { "ALIGN", "PHASE", "SIDECHAIN", "SETTINGS" };
    for (int i = 0; i < 4; ++i)
    {
        auto* t = tabs.add (new ui::Key (names[i]));
        t->fontSize = 12.0f;
        t->onClick = [this, i] { showPage (i); };
        addAndMakeVisible (t);
    }
    gear.onClick = [this] { showPage (3); };
    gear.fontSize = 10.0f;
    addAndMakeVisible (gear);
    for (auto& pg : pages) { pg = std::make_unique<Page>(); addChildComponent (*pg); }
    buildAlign(); buildPhase(); buildSidechain(); buildSettings();
    setSize (1000, 640);
    showPage (0);
    refresh();
    startTimerHz (30);
}

LowLockEditor::~LowLockEditor() { stopTimer(); setLookAndFeel (nullptr); }

void LowLockEditor::resized()
{
    for (int i = 0; i < 4; ++i) tabs[i]->setBounds (232 + i * 110, 11, 104, 32);
    latencyPill = { 686, 13, 140, 28 };
    scPill = { 834, 13, 108, 28 };
    gear.setBounds (950, 13, 34, 28);
    for (auto& pg : pages) pg->setBounds (0, 54, 1000, 560);
}

void LowLockEditor::showPage (int index)
{
    page = index;
    for (int i = 0; i < 4; ++i) { pages[(size_t) i]->setVisible (i == index); tabs[i]->setOn (i == index); }
    repaint();
}

void LowLockEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    g.setGradientFill (ColourGradient (Theme::accent.withAlpha (0.10f), 500, -120, Colours::transparentBlack, 500, 300, true));
    g.fillRect (getLocalBounds());
    // header
    g.setGradientFill (ColourGradient (Colour (0xff1d1a17), 0, 0, Colour (0xff151311), 0, 54, false));
    g.fillRect (0, 0, getWidth(), 54);
    g.setColour (Theme::line); g.drawHorizontalLine (54, 0, (float) getWidth());
    {
        GlyphArrangement ga;
        const auto f = Theme::font (19.0f, true, 0.12f);
        float x = 18;
        for (auto [txt, col] : { std::pair<String, Colour> { "FEN", Theme::bone }, { "!", Theme::accent }, { "X LOWLOCK", Theme::bone } })
        {
            g.setFont (f); g.setColour (col);
            g.drawText (txt, (int) x, 0, 200, 54, Justification::centredLeft);
            x += GlyphArrangement::getStringWidth (f, txt);
        }
    }
    auto pill = [&] (Rectangle<int> r, const String& s, bool hot)
    {
        g.setColour (hot ? Theme::accentDark() : Theme::line);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 14, 1.2f);
        g.setColour (hot ? Theme::accentLight() : Theme::dim);
        g.setFont (Theme::label (11.0f));
        g.drawText (s, r, Justification::centred);
    };
    const char* lm[] { "NORMAL", "SHORT", "LIVE" };
    const auto mode = proc.engine.getLatencyMode();
    pill (latencyPill, String (lm[(int) mode]) + String::fromUTF8 (" \xc2\xb7 ") + String (lowlock::Engine::latencyMs (mode)) + " ms", false);
    const bool sc = proc.engine.sidechainPresent.load();
    if (sc && misrouted())
    {
        g.setColour (Theme::warn); g.drawRoundedRectangle (scPill.toFloat().reduced (0.5f), 14, 1.2f);
        g.setFont (Theme::label (11.0f)); g.drawText ("SC: = BASS !", scPill, Justification::centred);
    }
    else pill (scPill, sc ? String::fromUTF8 ("SC: KICK \xe2\x97\x8f") : String::fromUTF8 ("SC: NONE \xe2\x97\x8b"), sc);

    // footer
    auto f = Rectangle<int> (0, 614, getWidth(), 26);
    g.setColour (Colour (0xff0f0e0d)); g.fillRect (f);
    g.setColour (Theme::line); g.drawHorizontalLine (614, 0, (float) getWidth());
    auto v = [this] (const String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
    g.setFont (Theme::label (10.5f));
    int x = 16;
    auto item = [&] (const String& a, const String& b)
    {
        g.setColour (Theme::dim); g.drawText (a, x, 614, 200, 26, Justification::centredLeft);
        x += GlyphArrangement::getStringWidthInt (g.getCurrentFont(), a) + 6;
        g.setColour (Theme::accentLight()); g.drawText (b, x, 614, 200, 26, Justification::centredLeft);
        x += GlyphArrangement::getStringWidthInt (g.getCurrentFont(), b) + 22;
    };
    item ("IN", String (proc.engine.getSampleRate() / 1000.0, 1) + " kHz");
    item ("LATENCY", String (proc.engine.getLatencySamples()) + " smp");
    item ("SUB MONO", v (ids::subMono) > 0.5f ? "<100 Hz" : "OFF");
    item ("VIEW", v (ids::lowView) > 0.5f ? "<200 Hz" : "FULL");
    item ("HITS", String (proc.engine.hits.load()));
    g.setColour (Theme::dim);
    g.drawText ("v" LOWLOCK_VERSION "  FEN!X", f.withTrimmedRight (16), Justification::centredRight);
}

void LowLockEditor::paintOverChildren (Graphics&) {}

//==============================================================================
void LowLockEditor::refresh()
{
    lowlock::ScopeFrame f;
    if (proc.engine.readScope (f)) frame = f;
    auto& e = proc.engine;  // NOLINT
    if (overlay)
    {
        overlay->frame = frame;
        overlay->lowView = proc.apvts.getRawParameterValue (ids::lowView)->load() > 0.5f;
        overlay->split = proc.apvts.getRawParameterValue (ids::splitView)->load() > 0.5f;
        overlay->misrouted = e.sidechainPresent.load() && misrouted();
    }
    if (curveEd) curveEd->frame = frame;
    const bool live = e.hits.load() > 0 && ! frame.freeRun; // no kick right now: don't show stale meters
    if (phaseMatch)
    {
        const float m = e.phaseMatch.load();
        phaseMatch->value = live ? (m >= 80 ? "IN PHASE " : m >= 50 ? "PARTIAL " : "CANCELLING ") + pct (m) : "--";
        phaseMatch->colour = ! live || m >= 80 ? Theme::accent : Theme::warn;
    }
    if (together)
    {
        together->value = live ? dB (e.togetherDb.load()) : "--";
        together->sub = live ? "low end sums " + pct (e.sumPct.load()) : "waiting for kick";
    }
    if (kickRoom)
    {
        const float r = e.kickRoomDb.load();
        kickRoom->value = live ? (r >= 6 ? "CLEAR" : r >= 0 ? "TIGHT" : "MASKED") : "--";
        kickRoom->colour = ! live ? Theme::dim : r >= 6 ? Theme::ok : Theme::warn;
        kickRoom->sub = live ? "bass " + String (r, 1) + " dB under kick" : "waiting for kick";
    }
    if (keptApart)
    {
        const bool ok = live && e.kickRoomDb.load() >= 6;
        keptApart->setText (live ? (ok ? String::fromUTF8 ("KEPT APART \xe2\x9c\x93") : "OVERLAPPING") : "NO KICK", dontSendNotification);
        keptApart->setColour (Label::textColourId, ok ? Theme::ok : Theme::warn);
        keptApart->setColour (Label::outlineColourId, ok ? Theme::ok : Theme::warn.withAlpha (0.6f));
    }
    if (autoAlign) autoAlign->setOn (proc.getLastJob() == LowLockProcessor::Job::AutoAlign
                                     && proc.getAmState() != LowLockProcessor::AmState::Idle);
    pages[(size_t) page]->repaint();
    repaint (0, 0, getWidth(), 54);
    repaint (0, 614, getWidth(), 26);
}

//==============================================================================
void LowLockEditor::buildAlign()
{
    auto& p = *pages[0];
    auto& s = proc.apvts;
    p.cards = { { 16, 16, 250, 370 }, { 278, 16, 444, 370 }, { 734, 16, 250, 370 }, { 16, 398, 968, 140 } };
    add<Painter> (p, { 0, 0, 1000, 560 }, [] (Graphics& g)
    {
        ui::drawHeading (g, "AUTO MIX STATUS", { 30, 26, 220, 20 });
        ui::drawHeading (g, "KICK & BASS VERDICT", { 748, 26, 220, 20 });
        ui::drawHeading (g, "BASS TYPE", { 596, 410, 200, 20 });
    })->toBack();
    add<ui::StatusList> (p, { 30, 56, 222, 230 }, proc);
    ring = add<ui::AutoMixRing> (p, { 380, 30, 240, 240 }, proc);
    ring->setMouseCursor (MouseCursor::PointingHandCursor);
    phaseMatch = add<ui::Readout> (p, { 290, 282, 420, 90 });
    phaseMatch->title = "PHASE MATCH";
    add<ui::VerdictPanel> (p, { 748, 50, 222, 320 }, proc);
    const int kx[] { 34, 168, 302, 436 };
    add<ui::Knob> (p, { kx[0], 408, 110, 122 }, s, ids::amount, "SC AMOUNT", pct);
    add<ui::Knob> (p, { kx[1], 408, 110, 122 }, s, ids::bassLevel, "BASS LEVEL", dB);
    add<ui::Knob> (p, { kx[2], 408, 110, 122 }, s, ids::tone, "BASS TONE", dB);
    add<ui::Knob> (p, { kx[3], 408, 110, 122 }, s, ids::mix, "MIX", pct);
    add<ui::ChoiceKeys> (p, { 596, 436, 372, 88 }, s, ids::bassType, 3, StringArray(),
                         [this] (int i) { proc.loadBassTypePreset ((lowlock::BassType) i); });
}

void LowLockEditor::buildPhase()
{
    auto& p = *pages[1];
    auto& s = proc.apvts;
    p.cards = { { 16, 16, 716, 410 }, { 744, 16, 240, 410 }, { 16, 438, 968, 110 } };
    add<Painter> (p, { 0, 0, 1000, 560 }, [this] (Graphics& g)
    {
        const bool low = proc.apvts.getRawParameterValue (ids::lowView)->load() > 0.5f;
        ui::drawHeading (g, String ("KICK / BASS OVERLAY") + (low ? String::fromUTF8 (" \xc2\xb7 <200 Hz") : String()), { 30, 24, 400, 20 });
        legend (g, { 370, 24, 348, 20 }, { { "KICK", 0 }, { "BASS", 1 }, { "ADDS", 2 }, { "CANCELS", 3 } });
        ui::drawHeading (g, String::fromUTF8 ("CLASH MAP \xc2\xb7 4 BEATS"), { 30, 306, 300, 20 });
        ui::drawHeading (g, "ALIGNMENT", { 758, 26, 200, 20 });
        if (proc.engine.getLatencyMode() == lowlock::LatencyMode::Live)
        {
            g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
            g.drawFittedText ("LIVE mode: delay can only move the bass later; PER HIT needs NORMAL or SHORT.", { 758, 248, 214, 44 }, Justification::topLeft, 3);
        }
    })->toBack();
    overlay = add<ui::OverlayGraph> (p, { 29, 48, 690, 250 });
    auto* sv = add<ui::ToggleKey> (p, { 300, 20, 62, 26 }, s, ids::splitView, "SPLIT");
    sv->fontSize = 9.5f;
    add<ui::ClashMap> (p, { 29, 330, 690, 82 }, proc);
    add<ui::HSlider> (p, { 758, 54, 212, 38 }, s, ids::delay, "DELAY", ms);
    add<ui::HSlider> (p, { 758, 104, 212, 38 }, s, ids::phase, "PHASE", deg);
    autoAlign = add<ui::Key> (p, { 758, 156, 103, 40 }, "AUTO ALIGN");
    autoAlign->onClick = [this] { proc.startJob (LowLockProcessor::Job::AutoAlign); };
    add<ui::ToggleKey> (p, { 867, 156, 103, 40 }, s, ids::follow, "FOLLOW");
    add<ui::ToggleKey> (p, { 758, 204, 103, 40 }, s, ids::perHit, "PER HIT");
    add<ui::ToggleKey> (p, { 867, 204, 103, 40 }, s, ids::invert, String::fromUTF8 ("\xc3\x98 INVERT"));
    together = add<ui::Readout> (p, { 758, 318, 212, 90 });
    together->title = "TOGETHER";
    const char* spd[] { "SLOW", "MED", "FAST" };
    const int kw = 150, k0 = 60;
    add<ui::Knob> (p, { k0 + 0 * 180, 444, kw, 100 }, s, ids::delay, "FINE DELAY", [] (float v) { return String (v, 2); });
    add<ui::Knob> (p, { k0 + 1 * 180, 444, kw, 100 }, s, ids::phase, "PHASE ROT", deg);
    add<ui::Knob> (p, { k0 + 2 * 180, 444, kw, 100 }, s, ids::band, "ALIGN BAND", hz);
    add<ui::Knob> (p, { k0 + 3 * 180, 444, kw, 100 }, s, ids::smooth, "SMOOTH", pct);
    add<ui::Knob> (p, { k0 + 4 * 180, 444, kw, 100 }, s, ids::followSpeed, "FOLLOW SPD", [spd] (float v) { return String (spd[jlimit (0, 2, (int) std::lround (v))]); });
}

void LowLockEditor::curveFromLastKick()
{
    const int n = jmin (frame.len, lowlock::ScopeFrame::kPoints);
    if (n < 16) return;
    const double fs = proc.engine.getSampleRate();
    const double spp = std::ceil (0.5 * fs / lowlock::ScopeFrame::kPoints) / fs;
    const double bpm = proc.engine.bpm.load() > 0 ? proc.engine.bpm.load() : 120.0;
    const double lenSec = LowLockProcessor::lengthToBeats ((int) proc.apvts.getRawParameterValue (ids::length)->load()) * 60.0 / bpm;
    std::vector<float> env ((size_t) n);
    float e = 0, pk = 1e-6f;
    const float rel = (float) std::exp (-spp / 0.012);
    for (int i = 0; i < n; ++i) { const float a = std::abs (frame.kick[(size_t) i]); e = a > e ? a : a + (e - a) * rel; env[(size_t) i] = e; pk = jmax (pk, e); }
    lowlock::Curve c; c.add (0, 0);
    int i = 0;
    for (float lv : { 0.7f, 0.4f, 0.15f, 0.05f })
    {
        while (i < n - 1 && env[(size_t) i] / pk > lv) ++i;
        const float x = (float) jmin (1.0, i * spp / lenSec);
        if (x > c.x[(size_t) c.n - 1] + 0.01f && x < 0.99f) c.add (x, 1.0f - lv);
    }
    c.add (jmin (1.0f, c.x[(size_t) c.n - 1] + 0.08f), 1.0f);
    if (c.x[(size_t) c.n - 1] < 1.0f) c.add (1.0f, 1.0f);
    proc.setCurve (c);
}

void LowLockEditor::buildSidechain()
{
    auto& p = *pages[2];
    auto& s = proc.apvts;
    p.cards = { { 16, 16, 716, 410 }, { 744, 16, 240, 410 }, { 16, 438, 968, 110 } };
    add<Painter> (p, { 0, 0, 1000, 560 }, [this] (Graphics& g)
    {
        auto* lp = dynamic_cast<AudioParameterChoice*> (proc.apvts.getParameter (ids::length));
        ui::drawHeading (g, String::fromUTF8 ("VOLUME CURVE \xc2\xb7 ") + lp->getCurrentChoiceName(), { 30, 24, 300, 20 });
        legend (g, { 300, 24, 418, 20 }, { { "KICK", 0 }, { "BASS", 1 }, { "CURVE", 4 } });
        ui::drawHeading (g, "PRESETS", { 162, 306, 80, 32 });
        ui::drawHeading (g, "MULTI BANDS", { 30, 352, 120, 30 });
        ui::drawHeading (g, "MODE", { 758, 26, 200, 20 });
        ui::drawHeading (g, "TRIGGER", { 758, 108, 200, 20 });
        g.setColour (Theme::dim); g.setFont (Theme::font (11.0f));
        const int mode = (int) proc.apvts.getRawParameterValue (ids::mode)->load();
        const bool live = proc.engine.getLatencyMode() == lowlock::LatencyMode::Live;
        String hint = mode == 0 ? "One curve ducks everything under CROSSOVER."
                    : mode == 1 ? (live || proc.apvts.getRawParameterValue (ids::linearPhase)->load() < 0.5f
                                   ? "3 bands (120 Hz / 1 kHz), zero-latency split." : "3 bands split at 120 Hz / 1 kHz, linear phase.")
                    : (live ? "SPECTRAL needs NORMAL/SHORT latency: running MULTI." : "Ducks only the frequencies the kick plays.");
        g.drawFittedText (hint, { 758, 190, 214, 44 }, Justification::topLeft, 3);
        g.drawFittedText ("Drag points. Double-click adds, right-click removes.", { 758, 278, 214, 34 }, Justification::topLeft, 2);
    })->toBack();
    curveEd = add<ui::CurveEditor> (p, { 29, 48, 690, 250 }, proc);
    auto* fk = add<ui::Key> (p, { 29, 306, 120, 32 }, "FROM KICK");
    fk->onClick = [this] { curveFromLastKick(); };
    const char* pn[] { "PUMP", "SOFT", "TIGHT", "LONG" };
    for (int i = 0; i < 4; ++i)
    {
        auto* k = add<ui::Key> (p, { 236 + i * 78, 306, 70, 32 }, pn[i]);
        k->onClick = [this, i] { proc.setCurve (lowlock::Curve::named (i)); };
    }
    keptApart = add<Label> (p, { 570, 306, 149, 32 });
    keptApart->setJustificationType (Justification::centred);
    keptApart->setFont (Theme::label (11.5f));
    add<ui::BandChip> (p, { 150, 352, 183, 32 }, s, ids::bandLow, "LOW", "<120 Hz");
    add<ui::BandChip> (p, { 343, 352, 183, 32 }, s, ids::bandMid, "MID", String::fromUTF8 ("120\xe2\x80\x93") + "1k");
    add<ui::BandChip> (p, { 536, 352, 183, 32 }, s, ids::bandHigh, "HIGH", ">1 kHz");
    auto* mk = add<ui::ChoiceKeys> (p, { 758, 52, 212, 40 }, s, ids::mode, 3);
    for (auto* k : mk->keys) k->fontSize = 10.0f;
    auto* tk = add<ui::ChoiceKeys> (p, { 758, 132, 212, 40 }, s, ids::trigger, 3);
    for (auto* k : tk->keys) k->fontSize = 10.0f;
    add<ui::ToggleKey> (p, { 758, 236, 212, 36 }, s, ids::duck, "SIDECHAIN DUCK");
    kickRoom = add<ui::Readout> (p, { 758, 318, 212, 90 });
    kickRoom->title = "KICK ROOM";
    const char* lens[] { "1/16", "1/8", "1/4", "1/2", "1 BAR" };
    const int k0 = 40, kd = 155, kw = 130;
    add<ui::Knob> (p, { k0 + 0 * kd, 444, kw, 100 }, s, ids::length, "LENGTH", [lens] (float v) { return String (lens[jlimit (0, 4, (int) std::lround (v))]); });
    add<ui::Knob> (p, { k0 + 1 * kd, 444, kw, 100 }, s, ids::amount, "AMOUNT", pct);
    add<ui::Knob> (p, { k0 + 2 * kd, 444, kw, 100 }, s, ids::curve, "CURVE", [] (float v) { return std::abs (v) < 0.05f ? String ("LINEAR") : v > 0 ? "EXP " + String (v, 2) : "LOG " + String (-v, 2); });
    add<ui::Knob> (p, { k0 + 3 * kd, 444, kw, 100 }, s, ids::crossover, "CROSSOVER", hz);
    add<ui::Knob> (p, { k0 + 4 * kd, 444, kw, 100 }, s, ids::attack, "ATTACK", [] (float v) { return String (v, 1) + " ms"; });
    add<ui::Knob> (p, { k0 + 5 * kd, 444, kw, 100 }, s, ids::lookahead, "LOOKAHEAD", [] (float v) { return String (v, 1) + " ms"; });
}

void LowLockEditor::buildSettings()
{
    auto& p = *pages[3];
    auto& s = proc.apvts;
    p.cards = { { 16, 16, 478, 528 }, { 506, 16, 478, 528 } };
    add<Painter> (p, { 0, 0, 1000, 560 }, [] (Graphics& g)
    {
        ui::drawHeading (g, "AUTO MIX MAY CHANGE", { 30, 26, 300, 20 });
        ui::drawHeading (g, "ENGINE", { 520, 26, 300, 20 });
        ui::drawHeading (g, "LATENCY MODE", { 520, 52, 300, 20 });
        ui::drawHeading (g, "THEME", { 520, 392, 300, 20 });
        ui::drawHeading (g, "HOW TO USE", { 30, 400, 300, 20 });
        g.setColour (Theme::dim); g.setFont (Theme::font (12.0f));
        g.drawFittedText (String::fromUTF8 ("1. Put LowLock on the bass.\n2. Route the kick to its sidechain input.\n"
                                            "3. Play a loop with both and press AUTO MIX (4 s).\n4. Fine-tune on PHASE and SIDECHAIN."),
                          { 30, 424, 450, 100 }, Justification::topLeft, 6);
    })->toBack();
    struct R { const String* id; const char* t; const char* d; };
    const R left[] { { &ids::amPhase, "Phase & delay", "Align bass to kick automatically" },
                     { &ids::amSidechain, "Sidechain curve", "Fit curve, depth and band amounts" },
                     { &ids::amLevel, "Bass level", "Balance bass against kick" },
                     { &ids::amType, "Bass type", "Detect rolling / offbeat / sustain / 808" },
                     { &ids::amSubMono, "SUB MONO", "Fold sub below 100 Hz to mono" },
                     { &ids::amFollow, "FOLLOW after Auto Mix", "Keep alignment updating live" } };
    for (int i = 0; i < 6; ++i) add<ui::SwitchRow> (p, { 30, 50 + i * 56, 450, 56 }, s, *left[i].id, left[i].t, left[i].d);
    add<ui::ChoiceKeys> (p, { 520, 76, 450, 52 }, s, ids::latency, 3, StringArray { "90 ms", "38 ms", "0 ms" });
    const R right[] { { &ids::linearPhase, "Linear-phase band split", "Phase-safe MULTI bands (uses latency)" },
                      { &ids::lowView, "Low-end view", "Graphs show <200 Hz only" },
                      { &ids::subMono, "Sub mono (now)", "Mono below 100 Hz, stereo above" },
                      { &ids::invert, "Polarity invert", "Flip the bass polarity" } };
    for (int i = 0; i < 4; ++i) add<ui::SwitchRow> (p, { 520, 140 + i * 56, 450, 56 }, s, *right[i].id, right[i].t, right[i].d);
    for (int i = 0; i < 4; ++i)
    {
        auto* sw = add<Painter> (p, { 520 + i * 46, 418, 36, 36 }, [this, i] (Graphics& g)
        {
            g.setColour (Theme::swatch (i)); g.fillRoundedRectangle (1, 1, 34, 34, 8);
            if (proc.getTheme() == i) { g.setColour (Colours::white); g.drawRoundedRectangle (1, 1, 34, 34, 8, 2); }
        });
        sw->setInterceptsMouseClicks (true, false);
        sw->addMouseListener (this, false);
        sw->getProperties().set ("swatch", i);
    }
}

// Theme swatch clicks (swatch components forward mouse events to the editor)
void LowLockEditor::mouseDown (const MouseEvent& e)
{
    if (e.eventComponent != nullptr && e.eventComponent->getProperties().contains ("swatch"))
    {
        const int i = (int) e.eventComponent->getProperties()["swatch"];
        proc.setTheme (i);
        Theme::accent = Theme::swatch (i);
        repaint();
        for (auto& pg : pages) pg->repaint();
    }
}
