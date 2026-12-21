#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

void addKnob (Layout& l, const char* id, const char* name, float def)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                        juce::NormalisableRange<float> (0.0f, 11.0f, 0.01f), def));
}

void addUnit (Layout& l, const char* id, const char* name, float def)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), def));
}

void addDb (Layout& l, const char* id, const char* name)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
                                                        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                                        juce::AudioParameterFloatAttributes().withLabel ("dB")));
}

void addSwitch (Layout& l, const char* id, const char* name, bool def)
{
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
}

void addChoice (Layout& l, const char* id, const char* name, const juce::StringArray& choices, int def)
{
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, choices, def));
}

juce::StringArray cabNames()
{
    juce::StringArray names;
    for (auto& v : lev::cabVoicings())
        names.add (v.name);
    names.add ("User IR");
    return names;
}

struct Preset
{
    const char* genre;
    const char* name;
    std::vector<std::pair<const char*, float>> values;   // real-world values; everything else resets to default
};

// Cabinets: 0 Modern, 1 Vintage, 2 Scooped, 3 Dark, 4 Mid Forward, 5 2x12 Open, 6 1x12 Tight, 7 8x10 Deep.
// Tubes: 0 6L6, 1 EL34, 2 KT88.  Routing: 0 Mono, 1 Stereo, 2 Wide.
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> p {
        { "", "Default", {} },

        // --- Black metal
        { "Black Metal", "Northern Frost",      // raw, thin second-wave buzz
          { { "gain", 7.5f }, { "bass", 3.0f }, { "mid", 3.5f }, { "treble", 8.5f }, { "presence", 8.0f }, { "depth", 3.0f },
            { "feedback", 0.2f }, { "sag", 0.5f }, { "snarl", 0.5f }, { "cabA", 6 }, { "gate", 0.15f }, { "routing", 2 } } },
        { "Black Metal", "Blizzard Tremolo",    // tight, scooped, icy
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 4.5f }, { "mid", 3.0f }, { "treble", 7.5f }, { "presence", 7.0f },
            { "feedback", 0.55f }, { "cabA", 2 }, { "gate", 0.4f }, { "routing", 2 } } },
        { "Black Metal", "Imperial Night",      // fuller, polished symphonic rhythm
          { { "punish", 1 }, { "gain", 7.0f }, { "bass", 5.0f }, { "mid", 6.0f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "tube", 1 }, { "cabA", 0 }, { "cabB", 1 }, { "cabMix", 0.4f }, { "gate", 0.4f }, { "routing", 2 } } },
        { "Black Metal", "Cascadian Haze",      // dark, saggy atmospheric wash
          { { "mod", 1 }, { "gain", 8.0f }, { "bass", 6.5f }, { "mid", 5.5f }, { "treble", 5.0f }, { "presence", 4.5f },
            { "sag", 0.8f }, { "bias", 0.65f }, { "feedback", 0.3f }, { "cabA", 3 }, { "cabB", 5 }, { "cabMix", 0.3f },
            { "gate", 0.1f }, { "routing", 2 } } },

        // --- Thrash metal
        { "Thrash Metal", "Bay Area Crunch",    // scooped, tight palm mutes
          { { "punish", 1 }, { "gain", 6.0f }, { "bass", 6.5f }, { "mid", 2.5f }, { "treble", 7.0f }, { "presence", 6.5f },
            { "depth", 7.5f }, { "feedback", 0.6f }, { "cabA", 2 }, { "gate", 0.4f } } },
        { "Thrash Metal", "Reign Attack",       // mid-forward bite
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 5.0f }, { "mid", 6.5f }, { "treble", 7.0f }, { "presence", 7.0f },
            { "tube", 1 }, { "snarl", 0.75f }, { "feedback", 0.4f }, { "cabA", 1 }, { "gate", 0.35f } } },
        { "Thrash Metal", "Rust Precision",     // dry, articulate, upper-mid focus
          { { "punish", 1 }, { "gain", 5.0f }, { "bass", 4.5f }, { "mid", 5.5f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "snarl", 0.6f }, { "feedback", 0.8f }, { "sag", 0.15f }, { "cabA", 4 }, { "gate", 0.4f } } },
        { "Thrash Metal", "Teutonic Saw",       // harsher top, more gain
          { { "punish", 1 }, { "boost", 1 }, { "gain", 6.0f }, { "bass", 5.0f }, { "mid", 4.0f }, { "treble", 8.0f },
            { "presence", 7.5f }, { "tube", 1 }, { "snarl", 0.65f }, { "cabA", 0 }, { "gate", 0.5f } } },

        // --- Metalcore
        { "Metalcore", "Massachusetts Chug",    // boosted, tight, mids present
          { { "punish", 1 }, { "boost", 1 }, { "gain", 5.0f }, { "bass", 5.0f }, { "mid", 6.0f }, { "treble", 6.5f },
            { "presence", 6.0f }, { "depth", 6.5f }, { "tube", 1 }, { "feedback", 0.65f }, { "punch", 1 },
            { "cabA", 0 }, { "gate", 0.6f } } },
        { "Metalcore", "Parkway Breakdown",     // huge low end for breakdowns
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 6.5f }, { "mid", 4.5f }, { "treble", 6.5f }, { "depth", 8.5f },
            { "tube", 2 }, { "feedback", 0.6f }, { "punch", 1 }, { "cabA", 0 }, { "cabB", 7 }, { "cabMix", 0.25f },
            { "gate", 0.55f } } },
        { "Metalcore", "Lamb Groove",           // dry mid-heavy groove, less gain than it sounds
          { { "punish", 1 }, { "gain", 4.5f }, { "bass", 5.0f }, { "mid", 7.0f }, { "treble", 6.0f }, { "presence", 5.0f },
            { "snarl", 0.5f }, { "feedback", 0.7f }, { "sag", 0.15f }, { "cabA", 4 }, { "gate", 0.4f } } },
        { "Metalcore", "Modern Djentle",        // very tight low-tuned staccato
          { { "punish", 1 }, { "boost", 1 }, { "gain", 4.0f }, { "bass", 4.0f }, { "mid", 6.0f }, { "treble", 7.0f },
            { "presence", 7.0f }, { "depth", 6.0f }, { "tube", 2 }, { "feedback", 0.85f }, { "sag", 0.05f },
            { "punch", 1 }, { "cabA", 0 }, { "gate", 0.7f }, { "routing", 1 } } },

        // --- Death metal
        { "Death Metal", "Swedish Chainsaw",    // everything dimed into a boosted overdrive
          { { "punish", 1 }, { "boost", 1 }, { "low", 1 }, { "mod", 1 }, { "gain", 9.5f }, { "bass", 7.0f },
            { "mid", 10.0f }, { "treble", 10.0f }, { "presence", 7.0f }, { "snarl", 1.0f }, { "sag", 0.5f },
            { "feedback", 0.3f }, { "cabA", 1 }, { "gate", 0.5f } } },
        { "Death Metal", "Florida Scoop",       // scooped, saggy old-school
          { { "punish", 1 }, { "gain", 7.5f }, { "bass", 6.5f }, { "mid", 2.0f }, { "treble", 7.0f }, { "presence", 6.0f },
            { "sag", 0.65f }, { "cabA", 2 }, { "gate", 0.45f } } },
        { "Death Metal", "Cannibal Grind",      // thick low-mid brutality
          { { "punish", 1 }, { "boost", 1 }, { "gain", 7.5f }, { "bass", 7.0f }, { "mid", 5.5f }, { "treble", 6.0f },
            { "depth", 7.5f }, { "tube", 2 }, { "snarl", 0.45f }, { "cabA", 0 }, { "cabB", 7 }, { "cabMix", 0.35f },
            { "gate", 0.55f } } },
        { "Death Metal", "Technical Precision", // tight and articulate for fast riffing
          { { "punish", 1 }, { "gain", 5.0f }, { "bass", 4.5f }, { "mid", 6.0f }, { "treble", 6.5f }, { "presence", 6.5f },
            { "tube", 1 }, { "snarl", 0.4f }, { "feedback", 0.85f }, { "sag", 0.1f }, { "cabA", 4 }, { "gate", 0.55f } } },
    };
    return p;
}
} // namespace

//==============================================================================
Layout LeviathanProcessor::createLayout()
{
    Layout l;
    addDb (l, "input", "Input");
    addDb (l, "output", "Output");

    addKnob (l, "gain", "Preamp Gain", 6.5f);
    addKnob (l, "bass", "Bass", 5.5f);
    addKnob (l, "mid", "Middle", 5.0f);
    addKnob (l, "treble", "Treble", 6.0f);
    addKnob (l, "master", "Master Volume", 5.0f);
    addKnob (l, "presence", "Presence", 5.5f);
    addKnob (l, "depth", "Depth", 5.5f);

    addSwitch (l, "punish", "Punish", false);
    addSwitch (l, "boost", "+10dB", false);
    addSwitch (l, "low", "+Low", false);
    addUnit (l, "gate", "Gate", 0.3f);
    addSwitch (l, "mod", "Mod", false);

    addChoice (l, "tube", "Power Tubes", { "6L6", "EL34", "KT88" }, 0);
    addUnit (l, "bias", "Bias", 0.5f);
    addUnit (l, "sag", "Sag", 0.3f);
    addUnit (l, "feedback", "Feedback", 0.5f);
    addUnit (l, "snarl", "Snarl", 0.3f);
    addSwitch (l, "poweramp", "Power Amp", true);

    addUnit (l, "amplitude", "Amplitude", 0.5f);
    addChoice (l, "cabA", "Cabinet A", cabNames(), 0);
    addChoice (l, "cabB", "Cabinet B", cabNames(), 1);
    addUnit (l, "cabMix", "Cabinet Mix", 0.0f);
    addUnit (l, "resA", "Resonance A", 0.5f);
    addUnit (l, "resB", "Resonance B", 0.5f);
    addSwitch (l, "irBypass", "IR Bypass", false);

    addSwitch (l, "punch", "Punch", false);
    addChoice (l, "routing", "Routing", { "Mono", "Stereo", "Wide" }, 0);
    addChoice (l, "os", "Oversampling", { "1x", "2x", "4x", "8x" }, 2);
    addSwitch (l, "bypass", "Bypass", false);
    return l;
}

LeviathanProcessor::LeviathanProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Leviathan", createLayout())
{
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));

    for (size_t i = 0; i < oversamplers.size(); ++i)
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);

    for (auto& d : cabDirty)
        d = false;

    startTimerHz (15);
}

LeviathanProcessor::~LeviathanProcessor() { stopTimer(); }

bool LeviathanProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk && out.size() >= in.size();
}

//==============================================================================
void LeviathanProcessor::prepareToPlay (double newSampleRate, int samplesPerBlock)
{
    sampleRate = newSampleRate;
    maxBlock = juce::jmax (16, samplesPerBlock);

    for (auto& os : oversamplers)
    {
        os->initProcessing ((size_t) maxBlock);
        os->reset();
    }
    activeFactorIndex = -1;

    for (auto& g : gates)
        g.prepare ((float) sampleRate);

    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlock, 2 };
    for (auto& c : cabs)
    {
        c.prepare (spec);
        c.reset();
    }
    loadCab (0);
    loadCab (1);

    for (auto& slot : cabRes)
        for (auto& b : slot)
            b.reset();
    for (int ch = 0; ch < 2; ++ch)
    {
        punchLow[(size_t) ch].reset();
        punchHigh[(size_t) ch].reset();
        punchLow[(size_t) ch].peak ((float) sampleRate, 105.0f, 1.0f, 3.5f);
        punchHigh[(size_t) ch].peak ((float) sampleRate, 2400.0f, 0.9f, 2.5f);
    }

    widener.prepare (sampleRate);
    work.setSize (2, maxBlock);
    cabB.setSize (2, maxBlock);

    for (auto* s : { &inGain, &outGain, &cabLevel, &cabMix })
        s->reset (sampleRate, 0.03);
    inGain.setCurrentAndTargetValue (lev::dbToGain (raw ("input")));
    outGain.setCurrentAndTargetValue (lev::dbToGain (raw ("output")));
    cabLevel.setCurrentAndTargetValue (lev::dbToGain ((raw ("amplitude") - 0.5f) * 24.0f));
    cabMix.setCurrentAndTargetValue (raw ("cabMix"));

    timerCallback();
}

void LeviathanProcessor::loadCab (int slot)
{
    const int index = (int) raw (slot == 0 ? "cabA" : "cabB");
    loadedCab[(size_t) slot] = index;
    cabDirty[(size_t) slot] = false;
    auto& conv = cabs[(size_t) slot];
    using C = juce::dsp::Convolution;

    if (index == userCabIndex() && userIR[(size_t) slot].existsAsFile())
        conv.loadImpulseResponse (userIR[(size_t) slot], C::Stereo::no, C::Trim::yes, 0, C::Normalise::yes);
    else
        conv.loadImpulseResponse (lev::makeCabIR (index == userCabIndex() ? 0 : index, sampleRate), sampleRate,
                                  C::Stereo::no, C::Trim::no, C::Normalise::yes);
}

void LeviathanProcessor::setUserIR (int slot, const juce::File& file)
{
    userIR[(size_t) slot] = file;
    cabDirty[(size_t) slot] = true;
}

void LeviathanProcessor::timerCallback()
{
    for (int slot = 0; slot < 2; ++slot)
        if (cabDirty[(size_t) slot].load() || (int) raw (slot == 0 ? "cabA" : "cabB") != loadedCab[(size_t) slot])
            loadCab (slot);

    const int factor = (int) raw ("os");
    const int latency = factor == 0 ? 0 : juce::roundToInt (oversamplers[(size_t) factor - 1]->getLatencyInSamples());
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

//==============================================================================
void LeviathanProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    const int total = buffer.getNumSamples();

    if (numIn == 0 || numOut == 0)
        return;

    if (bypassParam->get())
    {
        if (numIn == 1 && numOut == 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, total);
        outputLevel = 0.0f;
        return;
    }

    for (int offset = 0; offset < total; offset += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - offset);
        work.copyFrom (0, 0, buffer, 0, offset, n);
        work.copyFrom (1, 0, buffer, numIn > 1 ? 1 : 0, offset, n);

        processChunk (work.getArrayOfWritePointers(), numIn, n);

        if (numOut > 1)
        {
            buffer.copyFrom (0, offset, work, 0, 0, n);
            buffer.copyFrom (1, offset, work, 1, 0, n);
        }
        else
        {
            buffer.copyFrom (0, offset, work, 0, 0, n);
            buffer.addFrom (0, offset, work, 1, 0, n);
            buffer.applyGain (0, offset, n, 0.5f);
        }
    }
}

void LeviathanProcessor::processChunk (float* const* io, int numIn, int n)
{
    const int routing = (int) raw ("routing");                  // 0 mono, 1 stereo, 2 wide
    const int ampCh = (routing == 1 && numIn == 2) ? 2 : 1;

    if (ampCh == 1 && numIn == 2)
        for (int i = 0; i < n; ++i)
            io[0][i] = 0.5f * (io[0][i] + io[1][i]);

    // --- Input gain + gate (base rate)
    inGain.setTargetValue (lev::dbToGain (raw ("input")));
    for (int i = 0; i < n; ++i)
    {
        const float g = inGain.getNextValue();
        for (int ch = 0; ch < ampCh; ++ch)
            io[ch][i] *= g;
    }

    const float gateAmount = raw ("gate");
    for (int ch = 0; ch < ampCh; ++ch)
    {
        gates[(size_t) ch].setAmount (gateAmount);
        gates[(size_t) ch].process (io[ch], n);
    }

    // --- Amp (oversampled)
    lev::AmpParams p;
    p.gain = raw ("gain") / 11.0f;       p.bass = raw ("bass") / 11.0f;
    p.mid = raw ("mid") / 11.0f;         p.treble = raw ("treble") / 11.0f;
    p.master = raw ("master") / 11.0f;   p.presence = raw ("presence") / 11.0f;
    p.depth = raw ("depth") / 11.0f;
    p.bias = raw ("bias");               p.sag = raw ("sag");
    p.feedback = raw ("feedback");       p.snarl = raw ("snarl");
    p.punish = raw ("punish") > 0.5f;    p.boost = raw ("boost") > 0.5f;
    p.low = raw ("low") > 0.5f;          p.mod = raw ("mod") > 0.5f;
    p.powerAmp = raw ("poweramp") > 0.5f;
    p.tube = (int) raw ("tube");

    const int factorIndex = (int) raw ("os");
    if (factorIndex != activeFactorIndex)
    {
        activeFactorIndex = factorIndex;
        for (auto& c : cores)
            c.prepare ((float) sampleRate * (float) (1 << factorIndex));
        if (factorIndex > 0)
            oversamplers[(size_t) factorIndex - 1]->reset();
    }

    for (int ch = 0; ch < ampCh; ++ch)
        cores[(size_t) ch].update (p);

    juce::dsp::AudioBlock<float> block (io, (size_t) ampCh, (size_t) n);

    if (factorIndex == 0)
    {
        for (int ch = 0; ch < ampCh; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = cores[(size_t) ch].process (io[ch][i]);
    }
    else
    {
        auto& os = *oversamplers[(size_t) factorIndex - 1];
        auto up = os.processSamplesUp (block);
        for (int ch = 0; ch < ampCh; ++ch)
        {
            auto* d = up.getChannelPointer ((size_t) ch);
            auto& core = cores[(size_t) ch];
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = core.process (d[i]);
        }
        os.processSamplesDown (block);
    }

    if (raw ("punch") > 0.5f)
        for (int ch = 0; ch < ampCh; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = punchHigh[(size_t) ch].process (punchLow[(size_t) ch].process (io[ch][i]));

    if (ampCh == 1)
        juce::FloatVectorOperations::copy (io[1], io[0], n);

    // --- Cabinets
    if (raw ("irBypass") < 0.5f)
    {
        const float fs = (float) sampleRate;
        float* const bPtr[2] = { cabB.getWritePointer (0), cabB.getWritePointer (1) };

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& ra = cabRes[0][(size_t) ch];
            auto& rb = cabRes[1][(size_t) ch];
            ra.peak (fs, 110.0f, 1.2f, (raw ("resA") - 0.5f) * 16.0f);
            rb.peak (fs, 110.0f, 1.2f, (raw ("resB") - 0.5f) * 16.0f);
            for (int i = 0; i < n; ++i)
            {
                bPtr[ch][i] = rb.process (io[ch][i]);
                io[ch][i] = ra.process (io[ch][i]);
            }
        }

        juce::dsp::AudioBlock<float> a (io, 2, (size_t) n), b (bPtr, 2, (size_t) n);
        cabs[0].process (juce::dsp::ProcessContextReplacing<float> (a));
        cabs[1].process (juce::dsp::ProcessContextReplacing<float> (b));

        cabMix.setTargetValue (raw ("cabMix"));
        cabLevel.setTargetValue (lev::dbToGain ((raw ("amplitude") - 0.5f) * 24.0f));
        for (int i = 0; i < n; ++i)
        {
            const float m = cabMix.getNextValue(), g = cabLevel.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
                io[ch][i] = g * (io[ch][i] + m * (bPtr[ch][i] - io[ch][i]));
        }
    }

    if (routing == 2)
        widener.process (io[0], io[1], n);

    // --- Output
    outGain.setTargetValue (lev::dbToGain (raw ("output")));
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        io[0][i] *= g;
        io[1][i] *= g;
        peak = juce::jmax (peak, std::abs (io[0][i]));
    }
    outputLevel = juce::jmax (peak, outputLevel.load() * 0.9f);
}

//==============================================================================
int LeviathanProcessor::getNumPrograms() { return (int) presets().size(); }

const juce::String LeviathanProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? presets()[(size_t) index].name : juce::String();
}

juce::String LeviathanProcessor::getProgramGenre (int index) const
{
    return juce::isPositiveAndBelow (index, (int) presets().size()) ? presets()[(size_t) index].genre : juce::String();
}

void LeviathanProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;

    currentProgram = index;
    static const juce::StringArray keep { "input", "output", "os", "bypass" };

    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (! keep.contains (rp->getParameterID()))
                rp->setValueNotifyingHost (rp->getDefaultValue());

    for (auto& [id, value] : presets()[(size_t) index].values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

void LeviathanProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("irA", userIR[0].getFullPathName(), nullptr);
    state.setProperty ("irB", userIR[1].getFullPathName(), nullptr);
    state.setProperty ("program", currentProgram, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void LeviathanProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (! state.isValid())
            return;

        apvts.replaceState (state);
        currentProgram = juce::jlimit (0, getNumPrograms() - 1, (int) state.getProperty ("program", 0));
        for (int slot = 0; slot < 2; ++slot)
        {
            const auto path = state.getProperty (slot == 0 ? "irA" : "irB").toString();
            setUserIR (slot, path.isNotEmpty() ? juce::File (path) : juce::File());
        }
    }
}

juce::AudioProcessorEditor* LeviathanProcessor::createEditor() { return new LeviathanEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LeviathanProcessor(); }
