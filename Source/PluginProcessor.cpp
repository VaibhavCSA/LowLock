#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace lowlock;
using APF = juce::AudioParameterFloat;
using APB = juce::AudioParameterBool;
using APC = juce::AudioParameterChoice;
using NR = juce::NormalisableRange<float>;

juce::AudioProcessorValueTreeState::ParameterLayout LowLockProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pf = [&] (const juce::String& id, const juce::String& name, NR r, float def, const juce::String& unit)
    { l.add (std::make_unique<APF> (juce::ParameterID { id, 1 }, name, r, def, juce::AudioParameterFloatAttributes().withLabel (unit))); };
    auto pb = [&] (const juce::String& id, const juce::String& name, bool def) { l.add (std::make_unique<APB> (juce::ParameterID { id, 1 }, name, def)); };
    auto pc = [&] (const juce::String& id, const juce::String& name, juce::StringArray c, int def) { l.add (std::make_unique<APC> (juce::ParameterID { id, 1 }, name, c, def)); };

    pf (ids::delay, "Delay", NR (-10.0f, 10.0f, 0.01f), 0.0f, "ms");
    pf (ids::phase, "Phase", NR (-180.0f, 180.0f, 0.1f), 0.0f, "deg");
    pf (ids::band, "Align Band", NR (30.0f, 200.0f, 0.1f, 0.5f), 55.0f, "Hz");
    pb (ids::invert, "Polarity Invert", false);
    pb (ids::follow, "Follow", false);
    pc (ids::followSpeed, "Follow Speed", { "SLOW", "MED", "FAST" }, 1);
    pf (ids::smooth, "Smooth", NR (0.0f, 100.0f, 1.0f), 40.0f, "%");
    pb (ids::perHit, "Per Hit", false);
    pc (ids::mode, "Sidechain Mode", { "CLASSIC", "MULTI", "SPECTRAL" }, 0);
    pc (ids::trigger, "Trigger", { "BEAT", "KICK", "MIDI" }, 1);
    pc (ids::length, "Length", { "1/16", "1/8", "1/4", "1/2", "1 BAR" }, 2);
    pb (ids::duck, "Sidechain Duck", true);
    pf (ids::amount, "Sidechain Amount", NR (0.0f, 100.0f, 0.1f), 70.0f, "%");
    pf (ids::curve, "Curve", NR (-1.0f, 1.0f, 0.01f), 0.0f, "");
    pf (ids::crossover, "Crossover", NR (40.0f, 400.0f, 1.0f, 0.5f), 140.0f, "Hz");
    pf (ids::attack, "Attack", NR (0.1f, 20.0f, 0.1f, 0.5f), 2.0f, "ms");
    pf (ids::lookahead, "Lookahead", NR (0.0f, 20.0f, 0.1f), 5.0f, "ms");
    pc (ids::bassType, "Bass Type", { "FREE", "ROLLING", "OFFBEAT", "REVERSE", "SUSTAIN", "808" }, 1);
    pf (ids::bassLevel, "Bass Level", NR (-24.0f, 12.0f, 0.1f), 0.0f, "dB");
    pf (ids::tone, "Bass Tone", NR (-6.0f, 6.0f, 0.1f), 0.0f, "dB");
    pf (ids::mix, "Mix", NR (0.0f, 100.0f, 0.1f), 100.0f, "%");
    pf (ids::bandLow, "Band Low", NR (0.0f, 100.0f, 1.0f), 90.0f, "%");
    pf (ids::bandMid, "Band Mid", NR (0.0f, 100.0f, 1.0f), 40.0f, "%");
    pf (ids::bandHigh, "Band High", NR (0.0f, 100.0f, 1.0f), 10.0f, "%");
    pb (ids::subMono, "Sub Mono", true);
    pb (ids::linearPhase, "Linear Phase Split", true);
    pb (ids::lowView, "Low-End View", true);
    pb (ids::splitView, "Split View", false);
    pc (ids::latency, "Latency Mode", { "NORMAL", "SHORT", "LIVE" }, 0);
    pb (ids::amPhase, "AutoMix: Phase", true);
    pb (ids::amSidechain, "AutoMix: Sidechain", true);
    pb (ids::amLevel, "AutoMix: Level", true);
    pb (ids::amType, "AutoMix: Bass Type", true);
    pb (ids::amSubMono, "AutoMix: Sub Mono", true);
    pb (ids::amFollow, "AutoMix: Follow After", false);
    return l;
}

LowLockProcessor::LowLockProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain (Kick)", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "LowLock", createLayout())
{
    curve = Curve::preset (BassType::Rolling);
    apvts.addParameterListener (ids::latency, this);
    midiOnsets.reserve (256);
    worker.startThread();
    startTimerHz (20);
}

LowLockProcessor::~LowLockProcessor()
{
    stopTimer();
    apvts.removeParameterListener (ids::latency, this);
    worker.stopThread (2000);
}

bool LowLockProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void LowLockProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate; blockSize = samplesPerBlock;
    const auto mode = (LatencyMode) (int) apvts.getRawParameterValue (ids::latency)->load();
    engine.prepare (sr, samplesPerBlock, mode);
    engine.setCurve (curve);
    setLatencySamples (engine.getLatencySamples());
}

void LowLockProcessor::parameterChanged (const juce::String& id, float)
{
    if (id == ids::latency) triggerAsyncUpdate();
}

void LowLockProcessor::handleAsyncUpdate()
{
    const auto mode = (LatencyMode) (int) apvts.getRawParameterValue (ids::latency)->load();
    if (mode == engine.getLatencyMode() && engine.getSampleRate() == sr) return;
    suspendProcessing (true);
    engine.prepare (sr, blockSize, mode);
    engine.setCurve (curve);
    setLatencySamples (engine.getLatencySamples());
    suspendProcessing (false);
}

EngineParams LowLockProcessor::readParams() const
{
    auto v = [this] (const juce::String& id) { return apvts.getRawParameterValue (id)->load(); };
    EngineParams p;
    p.delayMs = v (ids::delay); p.phaseDeg = v (ids::phase); p.bandHz = v (ids::band);
    p.invert = v (ids::invert) > 0.5f; p.perHit = v (ids::perHit) > 0.5f;
    p.mode = (ScMode) (int) v (ids::mode); p.trigger = (Trigger) (int) v (ids::trigger);
    p.lengthBeats = lengthToBeats ((int) v (ids::length));
    p.amount = v (ids::amount) / 100.0f; p.tension = v (ids::curve);
    p.crossoverHz = v (ids::crossover); p.attackMs = v (ids::attack); p.lookaheadMs = v (ids::lookahead);
    p.bassType = (BassType) (int) v (ids::bassType);
    p.bassLevelDb = v (ids::bassLevel); p.toneDb = v (ids::tone); p.mix = v (ids::mix) / 100.0f;
    p.bandAmt = { v (ids::bandLow) / 100.0f, v (ids::bandMid) / 100.0f, v (ids::bandHigh) / 100.0f };
    p.subMono = v (ids::subMono) > 0.5f; p.linearPhase = v (ids::linearPhase) > 0.5f; p.lowView = v (ids::lowView) > 0.5f;
    p.duck = v (ids::duck) > 0.5f;
    return p;
}

void LowLockProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    auto mainBuf = getBusBuffer (buffer, false, 0);
    const int n = buffer.getNumSamples();
    // clear any output channels that have no input
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);

    const float* kickPtrs[2] { nullptr, nullptr };
    int kickCh = 0;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        kickCh = std::min (2, sc.getNumChannels());
        for (int c = 0; c < kickCh; ++c) kickPtrs[c] = sc.getReadPointer (c);
    }

    TransportInfo tr;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            tr.playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) tr.bpm = *b;
            if (auto q = pos->getPpqPosition()) { tr.ppq = *q; tr.hasPpq = true; }
        }
    hostBpm.store (tr.bpm);

    midiOnsets.clear();
    for (const auto m : midi)
        if (m.getMessage().isNoteOn() && midiOnsets.size() < midiOnsets.capacity()) midiOnsets.push_back (m.samplePosition);

    engine.process (mainBuf.getArrayOfWritePointers(), mainBuf.getNumChannels(),
                    kickCh > 0 ? kickPtrs : nullptr, kickCh, n, readParams(), tr,
                    midiOnsets.data(), (int) midiOnsets.size());
}

//==============================================================================
void LowLockProcessor::startJob (Job j)
{
    lastJob = j;
    amProgress = 0;
    amState = (int) AmState::Listening;
    engine.streaming = true;
    requestedJob = (int) j;
}

void LowLockProcessor::workerLoop()
{
    std::vector<float> hK, hB;
    hK.reserve ((size_t) (8 * 192000)); hB.reserve ((size_t) (8 * 192000));
    int job = -1;
    double lastFollow = juce::Time::getMillisecondCounterHiRes();

    while (! worker.threadShouldExit())
    {
        worker.wait (25);
        const double fs = engine.getSampleRate();
        // drain finished chunks from the audio thread
        for (;;)
        {
            int s1, n1, s2, n2;
            engine.chunkFifo.prepareToRead (1, s1, n1, s2, n2);
            if (n1 < 1) break;
            const auto& ch = engine.chunks[(size_t) s1];
            hK.insert (hK.end(), ch.kick.begin(), ch.kick.end());
            hB.insert (hB.end(), ch.bass.begin(), ch.bass.end());
            engine.chunkFifo.finishedRead (1);
        }
        const size_t keep = (size_t) (6 * fs);
        if (hK.size() > keep) { hK.erase (hK.begin(), hK.end() - (long) keep); hB.erase (hB.begin(), hB.end() - (long) keep); }

        const int req = requestedJob.exchange (-1);
        if (req >= 0) { job = req; hK.clear(); hB.clear(); }

        const bool follow = apvts.getRawParameterValue (ids::follow)->load() > 0.5f;
        if (amState.load() == (int) AmState::Listening && job >= 0)
        {
            const size_t need = (size_t) ((job == (int) Job::AutoMix ? 4.0 : 2.5) * fs);
            amProgress = (float) std::min (1.0, (double) hK.size() / (double) need);
            if (hK.size() >= need)
            {
                amState = (int) AmState::Analyzing;
                AutoMixSettings s;
                auto on = [this] (const juce::String& id) { return apvts.getRawParameterValue (id)->load() > 0.5f; };
                const bool autoAlign = job == (int) Job::AutoAlign;
                s.phase = autoAlign || on (ids::amPhase);
                s.sidechain = ! autoAlign && on (ids::amSidechain);
                s.level = ! autoAlign && on (ids::amLevel);
                s.bassType = ! autoAlign && on (ids::amType);
                s.maxAdvanceSamples = engine.maxAdvanceSamples();
                s.maxDelaySamples = engine.maxDelaySamples();
                s.bandHz = apvts.getRawParameterValue (ids::band)->load();
                const size_t off = hK.size() - need;
                auto r = analyseAutoMix (hK.data() + off, hB.data() + off, (int) need, fs, s, hostBpm.load());
                {
                    const juce::SpinLock::ScopedLockType l (resultLock);
                    pendingResult = r;
                }
                resultReady = true;
                job = -1;
            }
        }
        else if (follow && fs > 0)
        {
            const int spd = (int) apvts.getRawParameterValue (ids::followSpeed)->load();
            const double interval = spd == 0 ? 2000 : spd == 1 ? 1000 : 500;
            const size_t win = (size_t) (2.0 * fs);
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (hK.size() >= win && now - lastFollow >= interval)
            {
                lastFollow = now;
                const size_t off = hK.size() - win;
                if (detectOnsets (hK.data() + off, (int) win, fs).size() >= 2)
                {
                    auto a = estimateAlignment (hK.data() + off, hB.data() + off, (int) win, fs,
                                                apvts.getRawParameterValue (ids::band)->load(),
                                                engine.maxAdvanceSamples(), engine.maxDelaySamples());
                    {
                        const juce::SpinLock::ScopedLockType l (resultLock);
                        pendingFollow = a;
                    }
                    followReady = true;
                }
            }
        }
        engine.streaming = amState.load() == (int) AmState::Listening || follow;
        if (! engine.streaming.load()) { hK.clear(); hB.clear(); }
    }
}

void LowLockProcessor::setParam (const juce::String& id, float plain)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
        p->endChangeGesture();
    }
}

void LowLockProcessor::setCurve (const Curve& c, bool storeInState)
{
    curve = c;
    engine.setCurve (c);
    if (storeInState)
    {
        auto t = apvts.state.getOrCreateChildWithName ("Curve", nullptr);
        t.removeAllChildren (nullptr);
        for (int i = 0; i < c.n; ++i)
        {
            juce::ValueTree pt ("P");
            pt.setProperty ("x", c.x[(size_t) i], nullptr).setProperty ("y", c.y[(size_t) i], nullptr);
            t.appendChild (pt, nullptr);
        }
    }
}

void LowLockProcessor::loadBassTypePreset (BassType t)
{
    setParam (ids::bassType, (float) (int) t);
    if (t == BassType::Eight08) { setParam (ids::follow, 0.0f); return; } // 808: phase only, curve untouched
    setCurve (Curve::preset (t));
}

void LowLockProcessor::applyPendingResults()
{
    if (resultReady.exchange (false))
    {
        AutoMixResult r;
        { const juce::SpinLock::ScopedLockType l (resultLock); r = pendingResult; }
        lastResult = r;
        if (! r.valid) { amState = (int) AmState::Failed; return; }
        auto on = [this] (const juce::String& id) { return apvts.getRawParameterValue (id)->load() > 0.5f; };
        const double fs = engine.getSampleRate();
        const bool autoAlign = lastJob == Job::AutoAlign;
        if (autoAlign || on (ids::amPhase))
        {
            setParam (ids::delay, (float) (r.align.delaySamples / fs * 1000.0));
            const double ph = r.align.phaseLagDeg > 180 ? r.align.phaseLagDeg - 360 : r.align.phaseLagDeg;
            setParam (ids::phase, (float) ph);
        }
        if (! autoAlign)
        {
            if (on (ids::amType)) setParam (ids::bassType, (float) (int) r.type);
            if (on (ids::amSidechain) && r.type != BassType::Eight08)
            {
                setCurve (r.curve);
                setParam (ids::duck, 1.0f);
                setParam (ids::amount, r.amount * 100.0f);
                setParam (ids::bandLow, r.bandLow * 100.0f);
                setParam (ids::bandMid, r.bandMid * 100.0f);
                setParam (ids::bandHigh, r.bandHigh * 100.0f);
                setParam (ids::length, 2.0f); // 1/4
            }
            if (on (ids::amLevel)) setParam (ids::bassLevel, r.bassLevelDb);
            if (on (ids::amSubMono)) setParam (ids::subMono, 1.0f);
            setParam (ids::follow, (on (ids::amFollow) && r.type != BassType::Eight08) ? 1.0f : 0.0f);
        }
        amState = (int) AmState::Done;
    }
    if (followReady.exchange (false))
    {
        AlignResult a;
        { const juce::SpinLock::ScopedLockType l (resultLock); a = pendingFollow; }
        if (a.matchAfter > a.matchBefore - 0.02) // only move when the estimate is an improvement
        {
            const float f = 1.0f - 0.9f * apvts.getRawParameterValue (ids::smooth)->load() / 100.0f;
            const float curD = apvts.getRawParameterValue (ids::delay)->load();
            const float curP = apvts.getRawParameterValue (ids::phase)->load();
            const float tD = (float) (a.delaySamples / engine.getSampleRate() * 1000.0);
            float tP = (float) a.phaseLagDeg; if (tP > 180) tP -= 360;
            float dP = tP - curP; while (dP > 180) dP -= 360; while (dP < -180) dP += 360;
            float np = curP + dP * f; if (np > 180) np -= 360; if (np < -180) np += 360;
            setParam (ids::delay, curD + (tD - curD) * f);
            setParam (ids::phase, np);
        }
    }
}

//==============================================================================
void LowLockProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void LowLockProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            auto t = apvts.state.getChildWithName ("Curve");
            if (t.isValid() && t.getNumChildren() >= 2)
            {
                Curve c;
                for (auto pt : t) c.add ((float) pt.getProperty ("x"), (float) pt.getProperty ("y"));
                setCurve (c, false);
            }
            triggerAsyncUpdate();
        }
}

juce::AudioProcessorEditor* LowLockProcessor::createEditor() { return new LowLockEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LowLockProcessor(); }
