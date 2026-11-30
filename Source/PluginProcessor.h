#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Dsp/Engine.h"
#include "Dsp/Analysis.h"

namespace ids
{
    #define LL_ID(x) static const juce::String x { #x };
    LL_ID (delay) LL_ID (phase) LL_ID (band) LL_ID (invert) LL_ID (follow) LL_ID (followSpeed) LL_ID (smooth) LL_ID (perHit)
    LL_ID (mode) LL_ID (trigger) LL_ID (length) LL_ID (amount) LL_ID (curve) LL_ID (crossover) LL_ID (attack) LL_ID (lookahead)
    LL_ID (bassType) LL_ID (bassLevel) LL_ID (tone) LL_ID (mix) LL_ID (bandLow) LL_ID (bandMid) LL_ID (bandHigh)
    LL_ID (subMono) LL_ID (linearPhase) LL_ID (lowView) LL_ID (latency)
    LL_ID (amPhase) LL_ID (amSidechain) LL_ID (amLevel) LL_ID (amType) LL_ID (amSubMono) LL_ID (amFollow)
    LL_ID (duck) LL_ID (splitView)
    #undef LL_ID
}

class LowLockProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AsyncUpdater,
                         private juce::Timer
{
public:
    enum class AmState { Idle = 0, Listening, Analyzing, Done, Failed };
    enum class Job { AutoMix = 0, AutoAlign };

    LowLockProcessor();
    ~LowLockProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FENIX LowLock"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- used by the editor (message thread)
    void startJob (Job j);
    AmState getAmState() const { return (AmState) amState.load(); }
    float getAmProgress() const { return amProgress.load(); }
    Job getLastJob() const { return lastJob; }
    const lowlock::AutoMixResult& getLastResult() const { return lastResult; }
    lowlock::Curve getCurve() const { return curve; }
    void setCurve (const lowlock::Curve& c, bool storeInState = true);
    void loadBassTypePreset (lowlock::BassType t);
    int getTheme() const { return (int) apvts.state.getProperty ("theme", 0); }
    void setTheme (int t) { apvts.state.setProperty ("theme", t, nullptr); }
    void applyPendingResults(); // also called by the timer

    lowlock::Engine engine;
    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static float lengthToBeats (int idx) { static const float b[] { 0.25f, 0.5f, 1.0f, 2.0f, 4.0f }; return b[juce::jlimit (0, 4, idx)]; }

private:
    void parameterChanged (const juce::String& id, float v) override;
    void handleAsyncUpdate() override;
    void timerCallback() override { applyPendingResults(); }
    void workerLoop();
    void setParam (const juce::String& id, float plainValue);
    lowlock::EngineParams readParams() const;

    struct Worker : juce::Thread
    {
        LowLockProcessor& p;
        explicit Worker (LowLockProcessor& o) : juce::Thread ("LowLock analysis"), p (o) {}
        void run() override { p.workerLoop(); }
    } worker { *this };

    std::atomic<int> amState { 0 };
    std::atomic<float> amProgress { 0 };
    std::atomic<int> requestedJob { -1 };
    Job lastJob = Job::AutoMix;
    lowlock::AutoMixResult lastResult;

    juce::SpinLock resultLock;
    lowlock::AutoMixResult pendingResult;
    std::atomic<bool> resultReady { false };
    std::atomic<bool> followReady { false };
    lowlock::AlignResult pendingFollow;
    std::atomic<double> hostBpm { 0 };

    lowlock::Curve curve;
    double sr = 48000;
    int blockSize = 512;
    std::vector<int> midiOnsets;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LowLockProcessor)
};
