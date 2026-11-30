#pragma once
#include "PluginProcessor.h"
#include "Gui/Components.h"

class LowLockEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit LowLockEditor (LowLockProcessor&);
    ~LowLockEditor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void showPage (int index);
    void mouseDown (const juce::MouseEvent&) override;
    void refresh(); // pull meters + scope (also used by the snapshot harness)

    struct Page : juce::Component
    {
        std::vector<juce::Rectangle<int>> cards;
        void paint (juce::Graphics& g) override { for (auto& c : cards) ui::drawCard (g, c.toFloat()); }
    };

private:
    void timerCallback() override { refresh(); }
    void buildAlign();
    void buildPhase();
    void buildSidechain();
    void buildSettings();
    void curveFromLastKick();
    bool misrouted() const { return proc.engine.scSameAsMain.load() > 0.95f; }

    LowLockProcessor& proc;
    ui::LnF lnf;
    int page = 0;
    juce::OwnedArray<ui::Key> tabs;
    ui::Key gear { "SET" };
    std::array<std::unique_ptr<Page>, 4> pages;
    juce::OwnedArray<juce::Component> owned;

    // live widgets
    ui::AutoMixRing* ring = nullptr;
    ui::Readout* phaseMatch = nullptr, *together = nullptr, *kickRoom = nullptr;
    ui::OverlayGraph* overlay = nullptr;
    ui::CurveEditor* curveEd = nullptr;
    ui::Key* autoAlign = nullptr;
    juce::Label* keptApart = nullptr;
    lowlock::ScopeFrame frame;
    juce::Rectangle<int> latencyPill, scPill;

    template <typename T, typename... A> T* add (Page& p, juce::Rectangle<int> b, A&&... args)
    {
        auto* c = new T (std::forward<A> (args)...);
        owned.add (c); p.addAndMakeVisible (c); c->setBounds (b);
        return c;
    }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LowLockEditor)
};
