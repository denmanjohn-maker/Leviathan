// Headless check: every preset / routing / oversampling setting must produce finite,
// sensibly-levelled audio, silence must stay silent, and state must round-trip.
// Usage: LeviathanSmokeTest [output-dir-for-ui-screenshots]
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}

struct Stats { float peak = 0.0f, rms = 0.0f; bool finite = true; };

// Palm-muted-ish test tone: decaying sawtooth bursts at low E.
Stats run (juce::AudioProcessor& p, bool silent, double fs = 48000.0, int block = 512, double seconds = 1.5)
{
    p.setRateAndBufferSizeDetails (fs, block);
    p.prepareToPlay (fs, block);
    juce::Thread::sleep (150);   // let the cabinet IRs load on their background thread

    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    Stats s;
    double phase = 0.0, sum = 0.0;
    long count = 0;
    const int blocks = (int) (seconds * fs / block);

    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            const double t = (b * block + i) / fs;
            const float env = (float) std::exp (-4.0 * std::fmod (t, 0.5));
            phase = std::fmod (phase + 82.41 / fs, 1.0);
            const float x = silent ? 0.0f : 0.25f * env * (float) (2.0 * phase - 1.0);
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);

        if (b < blocks / 4)
            continue;   // skip warm-up
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                const float v = buf.getSample (ch, i);
                if (! std::isfinite (v)) s.finite = false;
                s.peak = juce::jmax (s.peak, std::abs (v));
                sum += (double) v * v;
                ++count;
            }
    }
    s.rms = (float) std::sqrt (sum / (double) juce::jmax (1L, count));
    return s;
}

void setParam (juce::AudioProcessor& p, const char* id, float real)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* param = proc.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (real));
}

//==============================================================================
// Measured checks on the pedals, run directly on the DSP classes.
float db (float gain) { return juce::Decibels::gainToDecibels (gain, -200.0f); }

// Amplitude of one frequency in a signal (Goertzel).
float tone (const std::vector<float>& x, double hz, double fs)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * hz / fs, c = 2.0 * std::cos (w);
    double s1 = 0.0, s2 = 0.0;
    for (auto v : x) { const double s0 = v + c * s1 - s2; s2 = s1; s1 = s0; }
    return (float) (2.0 * std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / (double) x.size());
}

void suppressorTests()
{
    const float fs = 48000.0f;
    const int n = 96000;
    juce::Random rnd (1);

    for (int mode = 0; mode < 2; ++mode)
    {
        lev::Suppressor::Params prm;
        prm.threshold = 0.6f;   // -50 dB
        prm.expander = mode == 1;
        const juce::String name = mode == 0 ? "suppressor (gate)" : "suppressor (suppress)";

        // Hiss at -66 dB must be shut out.
        lev::Suppressor sup;
        sup.prepare (fs, n);
        std::vector<float> x ((size_t) n);
        for (auto& v : x) v = 0.0005f * (rnd.nextFloat() * 2.0f - 1.0f);
        sup.process (x.data(), n, prm);
        float tail = 0.0f;
        for (int i = n / 2; i < n; ++i) tail = juce::jmax (tail, std::abs (x[(size_t) i]));
        std::cout << name << ": hiss residual " << juce::String (db (tail), 1) << " dB" << std::endl;
        check (db (tail) < -90.0f, name + ": hiss not suppressed");

        // A note ringing out: stays open while it is above the threshold, then closes once without chatter.
        sup.prepare (fs, n);
        const float openThresh = lev::dbToGain (-80.0f + 50.0f * prm.threshold);
        int closings = 0, reopenings = 0;
        bool wasOpen = true, cutEarly = false;
        for (int i = 0; i < n; ++i)
        {
            const float level = 0.3f * std::exp (-(float) i / (0.25f * fs));
            x[(size_t) i] = level * std::sin (2.0f * lev::kPi * 220.0f * (float) i / fs);
        }
        sup.process (x.data(), n, prm);
        for (int i = 2000; i < n; ++i)
        {
            const float level = 0.3f * std::exp (-(float) i / (0.25f * fs)), g = sup.gain[(size_t) i];
            if (level > openThresh * 2.0f && g < 0.9f) cutEarly = true;
            const bool isOpen = g > 0.5f;
            if (wasOpen && ! isOpen) ++closings;
            if (! wasOpen && isOpen) ++reopenings;
            wasOpen = isOpen;
        }
        check (! cutEarly, name + ": cut a sustaining note early");
        check (closings == 1 && reopenings == 0, name + ": chatter (" + juce::String (closings) + " closings)");
    }
}

void overdriveTests()
{
    static const char* const names[] = { "Mid Hump", "Tight", "Chainsaw", "Rodent" };
    const double fs = 48000.0;
    juce::dsp::Oversampling<float> os (1, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
    const int n = 48000 * 2;
    os.initProcessing ((size_t) n);

    for (int voice = 0; voice < 4; ++voice)
    {
        lev::Overdrive::Params prm;
        prm.voice = voice;

        // Small-signal frequency response (the clipper is linear down here)
        auto gainAt = [&] (float hz)
        {
            lev::Overdrive od;
            od.prepare ((float) fs);
            od.update (prm);
            std::vector<float> y (24000);
            for (size_t i = 0; i < y.size(); ++i)
                y[i] = od.process (1.0e-5f * std::sin (2.0f * lev::kPi * hz * (float) i / (float) fs));
            std::vector<float> settled (y.begin() + 12000, y.end());
            return db (tone (settled, hz, fs) / 1.0e-5f);
        };
        const float g100 = gainAt (100.0f), g300 = gainAt (300.0f), g1k = gainAt (1000.0f), g6k = gainAt (6000.0f);
        std::cout << juce::String (names[voice]).paddedRight (' ', 9) << " gain dB @100 " << juce::String (g100, 1) << "  @300 "
                  << juce::String (g300, 1) << "  @1k " << juce::String (g1k, 1) << "  @6k " << juce::String (g6k, 1);
        if (voice == lev::Overdrive::midHump)  check (g1k > g100 + 10.0f, "Mid Hump: no mid hump");
        if (voice == lev::Overdrive::tight)    check (g300 > g100 + 8.0f && std::abs (g1k - g300) < 9.0f, "Tight: low cut or flat mids missing");
        if (voice == lev::Overdrive::chainsaw) check (g1k > g300 + 6.0f && g100 > g300 + 3.0f, "Chainsaw: EQ shape wrong");
        if (voice == lev::Overdrive::rodent)   check (g6k < g1k - 3.0f, "Rodent: filter not darkening");

        // Aliasing at 4x oversampling: 5 kHz in, anything that is not a harmonic of 5 kHz has folded back.
        lev::Overdrive od;
        od.prepare ((float) fs * 4.0f);
        od.update (prm);
        os.reset();
        juce::AudioBuffer<float> buf (1, n);
        for (int i = 0; i < n; ++i)
            buf.setSample (0, i, 0.3f * std::sin (2.0f * lev::kPi * 5000.0f * (float) i / (float) fs));
        juce::dsp::AudioBlock<float> block (buf);
        auto up = os.processSamplesUp (block);
        for (size_t i = 0; i < up.getNumSamples(); ++i)
            up.setSample (0, (int) i, od.process (up.getSample (0, (int) i)));
        os.processSamplesDown (block);
        std::vector<float> y (buf.getReadPointer (0) + n / 2, buf.getReadPointer (0) + n);
        const float fundamental = tone (y, 5000.0, fs);
        float alias = 0.0f;
        for (int k = 1; k < 20; ++k)
            if (k % 5 != 0)
                alias = juce::jmax (alias, tone (y, 1000.0 * k, fs));
        const float rel = db (alias / fundamental);
        std::cout << "  aliasing " << juce::String (rel, 1) << " dB" << std::endl;
        check (std::isfinite (rel) && rel < -40.0f, juce::String (names[voice]) + ": aliasing too high");
    }
}

void phaserTests()
{
    const float fs = 48000.0f;
    for (int stages : { 4, 8 })
    {
        lev::Phaser::Params prm;
        prm.stages = stages; prm.depth = 0.0f; prm.feedback = 0.0f; prm.mix = 1.0f;   // frozen sweep
        int notches = 0;
        float prev2 = 0.0f, prev = 0.0f;
        for (int k = 0; k <= 400; ++k)
        {
            const float hz = 40.0f * std::pow (400.0f, (float) k / 400.0f);
            lev::Phaser ph;
            ph.prepare (fs);
            std::vector<float> y (9600);
            for (size_t i = 0; i < y.size(); ++i)
                y[i] = ph.process (std::sin (2.0f * lev::kPi * hz * (float) i / fs), prm);
            std::vector<float> settled (y.begin() + 4800, y.end());
            const float g = db (tone (settled, hz, fs));
            if (k >= 2 && prev < prev2 && prev < g && prev < -15.0f) ++notches;
            prev2 = prev; prev = g;
        }
        std::cout << "phaser " << stages << " stages: " << notches << " notches" << std::endl;
        check (notches == stages / 2, "phaser: wrong notch count for " + juce::String (stages) + " stages");
    }

    lev::Phaser ph;
    ph.prepare (fs);
    lev::Phaser::Params prm;
    prm.mix = 0.0f;
    juce::Random rnd (2);
    bool transparent = true;
    for (int i = 0; i < 20000; ++i)
    {
        const float x = rnd.nextFloat() - 0.5f;
        if (std::abs (ph.process (x, prm) - x) > 0.0f) transparent = false;
    }
    check (transparent, "phaser: mix 0 is not transparent");

    prm.mix = 1.0f; prm.feedback = 1.0f; prm.stages = 8; prm.depth = 1.0f; prm.rateHz = 8.0f;
    float peak = 0.0f;
    for (int i = 0; i < 480000; ++i)
        peak = juce::jmax (peak, std::abs (ph.process (rnd.nextFloat() * 2.0f - 1.0f, prm)));
    check (std::isfinite (peak) && peak < 8.0f, "phaser: unstable at full feedback");
}

void reverbTests()
{
    static const char* const names[] = { "Room", "Plate", "Hall", "Cathedral" };
    const float fs = 48000.0f;
    juce::Random rnd (3);

    // Time for the tail to fall 60 dB, extrapolated from the -5..-25 dB stretch.
    auto measure = [&] (int type, float decay)
    {
        lev::Reverb rv;
        rv.prepare (fs);
        lev::Reverb::Params prm;
        prm.type = type; prm.decay = decay; prm.mix = 1.0f; prm.preDelay = 0.0f; prm.tone = 1.0f;
        const int block = 480, blocks = (int) (lev::Reverb::decaySeconds (type, decay) * 1.2f * fs / (float) block) + 60;
        std::vector<float> l ((size_t) block), r ((size_t) block), level;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i)
                l[(size_t) i] = r[(size_t) i] = b < 5 ? rnd.nextFloat() * 2.0f - 1.0f : 0.0f;
            rv.process (l.data(), r.data(), block, prm);
            double e = 0.0;
            for (auto v : l) e += (double) v * v;
            level.push_back (10.0f * (float) std::log10 (e / block + 1.0e-30));
        }
        // Schroeder backward integration
        std::vector<double> edc (level.size());
        double acc = 0.0;
        for (size_t i = level.size(); i-- > 0;) { acc += std::pow (10.0, level[i] / 10.0); edc[i] = acc; }
        int t5 = -1, t25 = -1;
        for (size_t i = 5; i < edc.size(); ++i)
        {
            const double d = 10.0 * std::log10 (edc[i] / edc[5]);
            if (t5 < 0 && d <= -5.0) t5 = (int) i;
            if (t25 < 0 && d <= -25.0) { t25 = (int) i; break; }
        }
        return t25 > t5 && t5 >= 0 ? 3.0f * (float) (t25 - t5) * (float) block / fs : -1.0f;
    };

    for (int type = 0; type < 4; ++type)
    {
        const float lo = measure (type, 0.25f), hi = measure (type, 0.75f);
        const float wantLo = lev::Reverb::decaySeconds (type, 0.25f), wantHi = lev::Reverb::decaySeconds (type, 0.75f);
        std::cout << juce::String (names[type]).paddedRight (' ', 10) << " decay 0.25: " << juce::String (lo, 2) << " s (target "
                  << juce::String (wantLo, 2) << ")   0.75: " << juce::String (hi, 2) << " s (target " << juce::String (wantHi, 2) << ")" << std::endl;
        check (lo > wantLo * 0.5f && lo < wantLo * 1.3f, juce::String (names[type]) + ": short decay off target");
        check (hi > wantHi * 0.5f && hi < wantHi * 1.3f, juce::String (names[type]) + ": long decay off target");
    }

    // Longest setting stays bounded; mix 0 passes the dry signal untouched once settled.
    lev::Reverb rv;
    rv.prepare (fs);
    lev::Reverb::Params prm;
    prm.type = lev::Reverb::cathedral; prm.decay = 1.0f; prm.mix = 1.0f; prm.tone = 1.0f;
    std::vector<float> l (480), r (480);
    float peak = 0.0f;
    for (int b = 0; b < 1500; ++b)
    {
        for (size_t i = 0; i < 480; ++i) l[i] = r[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
        rv.process (l.data(), r.data(), 480, prm);
        for (auto v : l) peak = juce::jmax (peak, std::abs (v));
    }
    std::cout << "reverb max-decay peak " << juce::String (peak, 2) << std::endl;
    check (std::isfinite (peak) && peak < 6.0f, "reverb: unbounded at maximum decay");

    rv.prepare (fs);
    prm.mix = 0.0f;
    float diff = 0.0f;
    for (int b = 0; b < 200; ++b)
    {
        for (size_t i = 0; i < 480; ++i) l[i] = r[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
        const auto dry = l;
        rv.process (l.data(), r.data(), 480, prm);
        for (size_t i = 0; i < 480; ++i) diff = juce::jmax (diff, std::abs (l[i] - dry[i]));
    }
    check (diff < 1.0e-6f, "reverb: mix 0 colours the dry signal");
}

//==============================================================================
// Total harmonic distortion and level of one amp channel for a 220 Hz sine at guitar level.
struct ChannelReading { float thd, level; };

ChannelReading measureChannel (int channel, float gain)
{
    const float fs = 96000.0f;
    lev::AmpCore core;
    core.prepare (fs);
    lev::AmpParams p;
    p.channel = channel;
    p.gain = gain;
    core.update (p);
    std::vector<float> y (96000);
    for (size_t i = 0; i < y.size(); ++i)
        y[i] = core.process (0.1f * std::sin (2.0f * lev::kPi * 220.0f * (float) i / fs));
    std::vector<float> settled (y.begin() + 48000, y.end());
    const float fundamental = tone (settled, 220.0, fs);
    double harmonics = 0.0;
    for (int k = 2; k <= 12; ++k)
    {
        const float h = tone (settled, 220.0 * k, fs);
        harmonics += (double) h * h;
    }
    return { (float) std::sqrt (harmonics) / fundamental, fundamental };
}

void channelTests()
{
    static const char* const names[] = { "Clean", "Crunch", "Lead" };
    ChannelReading mid[3];
    for (int ch = 0; ch < 3; ++ch)
    {
        const auto lo = measureChannel (ch, 0.2f), hi = measureChannel (ch, 1.0f);
        mid[ch] = measureChannel (ch, 0.55f);
        std::cout << juce::String (names[ch]).paddedRight (' ', 7) << " THD at gain 2 / 6 / 11: " << juce::String (100.0f * lo.thd, 1) << "% / "
                  << juce::String (100.0f * mid[ch].thd, 1) << "% / " << juce::String (100.0f * hi.thd, 1) << "%   level at 6: "
                  << juce::String (db (mid[ch].level), 1) << " dB" << std::endl;
        check (hi.thd > lo.thd, juce::String (names[ch]) + ": gain does not add drive");
    }
    check (mid[0].thd < 0.08f, "Clean: not clean at half gain");
    check (mid[1].thd > mid[0].thd * 2.0f && mid[2].thd > mid[1].thd, "channels are not ordered clean < crunch < lead");
    check (std::abs (db (mid[0].level / mid[2].level)) < 3.5f && std::abs (db (mid[1].level / mid[2].level)) < 3.5f,
           "channel levels are more than 3.5 dB apart");
}

void compressorTests()
{
    const float fs = 48000.0f;
    auto levelOut = [&] (float in, float blend)
    {
        lev::Compressor c;
        c.prepare (fs);
        lev::Compressor::Params p;
        p.sustain = 0.6f; p.blend = blend;
        std::vector<float> x (48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = in * std::sin (2.0f * lev::kPi * 220.0f * (float) i / fs);
        c.process (x.data(), (int) x.size(), p);
        std::vector<float> settled (x.begin() + 24000, x.end());
        return db (tone (settled, 220.0, fs));
    };
    const float quiet = levelOut (0.01f, 1.0f), loud = levelOut (0.5f, 1.0f);
    std::cout << "compressor: 34 dB of input range comes out as " << juce::String (loud - quiet, 1) << " dB" << std::endl;
    check (loud - quiet > 6.0f && loud - quiet < 20.0f, "compressor: not compressing about 4:1");
    check (quiet > db (0.01f) + 3.0f, "compressor: no make-up gain on quiet playing");
    check (std::abs (levelOut (0.5f, 0.0f) - db (0.5f)) < 0.1f, "compressor: blend 0 is not dry");
}

void graphicEqTests()
{
    const float fs = 48000.0f;
    auto gainAt = [&] (const float* bands, float hz)
    {
        lev::GraphicEq eq;
        eq.prepare (fs);
        eq.update (bands, 0.0f);
        std::vector<float> y (24000);
        for (size_t i = 0; i < y.size(); ++i) y[i] = eq.process (std::sin (2.0f * lev::kPi * hz * (float) i / fs));
        std::vector<float> settled (y.begin() + 12000, y.end());
        return db (tone (settled, hz, fs));
    };
    float flat[lev::GraphicEq::numBands] = {};
    check (std::abs (gainAt (flat, 1000.0f)) < 0.01f, "graphic EQ: flat is not unity");
    for (int band = 0; band < lev::GraphicEq::numBands; ++band)
    {
        float bands[lev::GraphicEq::numBands] = {};
        bands[band] = 12.0f;
        const float hz = lev::GraphicEq::bandHz (band);
        const float at = gainAt (bands, hz), away = gainAt (bands, band < 5 ? hz * 8.0f : hz / 8.0f);
        check (std::abs (at - 12.0f) < 1.0f && std::abs (away) < 1.5f,
               "graphic EQ: band " + juce::String (juce::roundToInt (hz)) + " Hz gives " + juce::String (at, 1) + " dB, " + juce::String (away, 1) + " dB three octaves away");
    }
}

void chorusDelayTests()
{
    const float fs = 48000.0f;
    juce::Random rnd (5);

    // Chorus: transparent at mix 0, bounded and audibly different at mix 1.
    for (int mode = 0; mode < 2; ++mode)
    {
        lev::Chorus ch;
        ch.prepare (fs);
        lev::Chorus::Params p;
        p.mode = mode; p.mix = 0.0f;
        float diff = 0.0f, peak = 0.0f, change = 0.0f;
        std::vector<float> l (480), r (480);
        for (int b = 0; b < 100; ++b)
        {
            for (size_t i = 0; i < 480; ++i) l[i] = r[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
            const auto dry = l;
            ch.process (l.data(), r.data(), 480, p);
            for (size_t i = 0; i < 480; ++i) diff = juce::jmax (diff, std::abs (l[i] - dry[i]));
        }
        p.mix = 1.0f; p.depth = 1.0f; p.rateHz = 6.0f;
        for (int b = 0; b < 300; ++b)
        {
            for (size_t i = 0; i < 480; ++i) l[i] = r[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
            const auto dry = l;
            ch.process (l.data(), r.data(), 480, p);
            for (size_t i = 0; i < 480; ++i)
            {
                peak = juce::jmax (peak, std::abs (l[i]));
                change = juce::jmax (change, std::abs (l[i] - dry[i]), std::abs (l[i] - r[i]));
            }
        }
        check (diff < 1.0e-6f, "chorus: mix 0 colours the dry signal");
        check (std::isfinite (peak) && peak < 2.0f && change > 0.05f, "chorus: mix 1 is silent, unstable or mono");
    }

    // Delay: the first repeat lands on the set time at the mix level, later ones fall by the feedback.
    for (int mode = 0; mode < 3; ++mode)
    {
        static const char* const names[] = { "Digital", "Tape", "Ping Pong" };
        lev::Delay d;
        d.prepare (fs);
        lev::Delay::Params p;
        p.mode = mode; p.timeMs = 250.0f; p.feedback = 0.5f; p.mix = 0.5f; p.tone = 1.0f;
        const int n = 96000;
        std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f);
        for (int i = 0; i < 480; ++i)   // a 10 ms burst of 1 kHz
            l[(size_t) i] = r[(size_t) i] = 0.5f * std::sin (2.0f * lev::kPi * 1000.0f * (float) i / fs);
        std::vector<float> first (l.begin(), l.begin() + 480);
        for (int pos = 0; pos < n; pos += 480)   // settle the mix, then process
            d.process (l.data() + pos, r.data() + pos, 480, p);

        auto burst = [&] (const std::vector<float>& x, int at)
        {
            double e = 0.0;
            for (int i = at; i < at + 480; ++i) e += (double) x[(size_t) i] * x[(size_t) i];
            return (float) std::sqrt (e / 480.0);
        };
        const int t = 12000;   // 250 ms
        const float e1 = juce::jmax (burst (l, t), burst (r, t)), e2 = juce::jmax (burst (l, 2 * t), burst (r, 2 * t));
        const float gap = juce::jmax (burst (l, t / 2), burst (r, t / 2));
        std::cout << "delay " << juce::String (names[mode]).paddedRight (' ', 9) << " repeats " << juce::String (db (e1), 1) << " dB, "
                  << juce::String (db (e2), 1) << " dB; between them " << juce::String (db (gap), 1) << " dB" << std::endl;
        check (e1 > 0.02f && gap < e1 * 0.05f, juce::String (names[mode]) + " delay: first repeat is not on the set time");
        check (e2 < e1 * 0.95f && e2 > e1 * 0.15f, juce::String (names[mode]) + " delay: repeats do not decay with the feedback");
        if (mode == lev::Delay::pingPong)
            check (burst (l, t) > 4.0f * burst (r, t) && burst (r, 2 * t) > 4.0f * burst (l, 2 * t), "ping pong delay: repeats do not alternate sides");

        // Maximum feedback with a loud input stays bounded.
        d.prepare (fs);
        p.feedback = 1.0f; p.mix = 1.0f; p.timeMs = 60.0f;
        float peak = 0.0f;
        std::vector<float> a (480), b (480);
        for (int blk = 0; blk < 2000; ++blk)
        {
            for (size_t i = 0; i < 480; ++i) a[i] = b[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
            d.process (a.data(), b.data(), 480, p);
            for (auto v : a) peak = juce::jmax (peak, std::abs (v));
        }
        check (std::isfinite (peak) && peak < 12.0f, juce::String (names[mode]) + " delay: unbounded at full feedback (" + juce::String (peak, 1) + ")");
    }
    check (std::abs (lev::Delay::syncBeats (2) - 0.75f) < 1.0e-6f && std::abs (lev::Delay::syncBeats (5) - 0.25f) < 1.0e-6f, "delay: sync note lengths");
}

// A plucked-string-like test note: fundamental plus strong harmonics.
float stringTone (double hz, int i, double fs)
{
    const double ph = 2.0 * juce::MathConstants<double>::pi * hz * i / fs;
    return (float) (0.2 * (std::sin (ph) + 0.8 * std::sin (2.0 * ph + 0.5) + 0.5 * std::sin (3.0 * ph + 1.1) + 0.3 * std::sin (5.0 * ph)));
}

void tunerTests()
{
    float worst = 0.0f;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (double hz : { 30.87, 41.20, 61.74, 82.41, 110.0, 146.83, 196.0, 246.94, 329.63, 440.0, 659.26, 987.77 })   // B0 .. B5
        {
            lev::Tuner tuner;
            tuner.prepare (fs);
            std::vector<float> x ((size_t) (fs * 0.4));
            const double played = hz * std::pow (2.0, 7.0 / 1200.0);   // 7 cents sharp
            for (size_t i = 0; i < x.size(); ++i) x[i] = stringTone (played, (int) i, fs);
            for (size_t pos = 0; pos < x.size(); pos += 512)
            {
                tuner.push (x.data() + pos, (int) juce::jmin ((size_t) 512, x.size() - pos));
                lev::PitchResult ignore;
                tuner.poll (ignore);
            }
            const auto r = tuner.analyseNow();
            const float error = r.valid ? 1200.0f * std::log2 (r.hz / (float) played) : 1000.0f;
            worst = juce::jmax (worst, std::abs (error));
            check (r.valid && std::abs (error) < 2.0f,
                   "tuner: " + juce::String (hz, 2) + " Hz at " + juce::String (juce::roundToInt (fs)) + " read as " + juce::String (r.hz, 2));
            check (! r.valid || std::abs (r.cents() - 7.0f) < 2.0f, "tuner: cents offset wrong at " + juce::String (hz, 2) + " Hz");
        }
    std::cout << "tuner: worst error " << juce::String (worst, 2) << " cents over B0..B5 at 44.1 / 48 / 96 kHz" << std::endl;

    lev::Tuner tuner;
    tuner.prepare (48000.0);
    std::vector<float> silence (24000, 0.0f);
    tuner.push (silence.data(), 24000);
    check (! tuner.analyseNow().valid, "tuner: reads a pitch from silence");
}

void transposeTests()
{
    const float fs = 48000.0f;
    for (int semis : { -12, -7, -5, -2, -1, 1, 2, 5, 7, 12 })
        for (double hz : { 82.41, 196.0, 329.63 })
        {
            lev::Transposer tr;
            tr.prepare (fs);
            tr.setSemitones (semis);
            lev::Tuner tuner;
            tuner.prepare (fs);
            const int n = 72000;
            std::vector<float> y ((size_t) n);
            for (int i = 0; i < n; ++i) y[(size_t) i] = tr.process (stringTone (hz, i, fs));
            const double want = hz * std::pow (2.0, semis / 12.0);

            // Pitch, and how much of the output is the shifted note rather than splice noise
            tuner.push (y.data() + 24000, n - 24000);
            const auto r = tuner.analyseNow();
            const float error = r.valid ? 1200.0f * std::log2 (r.hz / (float) want) : 1000.0f;
            std::vector<float> settled (y.begin() + 24000, y.end());
            double total = 0.0, partials = 0.0;
            for (auto v : settled) total += (double) v * v;
            total = std::sqrt (total / (double) settled.size());
            for (int k : { 1, 2, 3, 5 })
            {
                float best = 0.0f;   // the detector's pitch can sit a hair off: search around each partial
                for (double off = -0.6; off <= 0.6; off += 0.05)
                    best = juce::jmax (best, tone (settled, want * k * (1.0 + off / 100.0), fs));
                partials += 0.5 * (double) best * best;
            }
            const float purity = (float) (std::sqrt (partials) / total);
            if (hz < 100.0)
                std::cout << "transpose " << juce::String (semis).paddedLeft (' ', 3) << ": low E reads " << juce::String (error, 1)
                          << " cents off, " << juce::roundToInt (100.0f * purity) << "% of the output is the shifted note" << std::endl;
            check (r.valid && std::abs (error) < 8.0f, "transpose " + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz: pitch off by " + juce::String (error, 1) + " cents");
            check (purity > 0.8f, "transpose " + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz: splices audible (" + juce::String (purity, 2) + ")");
        }

    lev::Transposer tr;
    tr.prepare (fs);
    tr.setSemitones (0);
    bool wire = true;
    juce::Random rnd (6);
    for (int i = 0; i < 10000; ++i)
    {
        const float x = rnd.nextFloat() - 0.5f;
        if (! juce::exactlyEqual (tr.process (x), x)) wire = false;
    }
    check (wire, "transpose 0 is not a straight wire");
}

// Audio Unit hosts order parameters by version hint: the ones 0.1.0 shipped must keep 1 and later ones be higher.
void versionHintTests (juce::AudioProcessor& p)
{
    static const juce::StringArray released {
        "amplitude", "bass", "bias", "boost", "bypass", "cabA", "cabB", "cabMix", "depth", "feedback", "gain", "gate",
        "gateDecay", "gateMode", "gateOn", "input", "irBypass", "low", "master", "mid", "mod", "odDrive", "odLevel",
        "odTone", "odVoice", "os", "output", "phaserDepth", "phaserFb", "phaserMix", "phaserOn", "phaserPos",
        "phaserRate", "phaserStages", "poweramp", "presence", "punch", "punish", "resA", "resB", "reverbDecay",
        "reverbMix", "reverbOn", "reverbPre", "reverbTone", "reverbType", "routing", "sag", "snarl", "treble", "tube" };
    int found = 0;
    for (auto* param : p.getParameters())
    {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param);
        const bool old = released.contains (rp->getParameterID());
        found += old ? 1 : 0;
        check (old ? rp->getVersionHint() == 1 : rp->getVersionHint() > 1,
               "version hint of " + rp->getParameterID() + " is " + juce::String (rp->getVersionHint()));
    }
    check (found == released.size(), "a parameter released in 0.1.0 is missing");
}

void userPresetTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-preset-test");
    dir.deleteRecursively();
    LeviathanProcessor::setUserPresetDir (dir);

    p.setCurrentProgram (5);
    setParam (p, "channel", 1.0f);
    setParam (p, "delayOn", 1.0f);
    setParam (p, "eq3", -7.5f);
    setParam (p, "transpose", 10.0f);   // global: must not be stored or recalled
    std::vector<float> saved;
    for (auto* param : p.getParameters()) saved.push_back (param->getValue());
    check (proc.saveUserPreset ("Test: Riff/One"), "user preset: save failed");
    check (LeviathanProcessor::getUserPresetNames().size() == 1, "user preset: not listed after saving");
    const auto name = LeviathanProcessor::getUserPresetNames()[0];

    p.setCurrentProgram (12);
    setParam (p, "transpose", 14.0f);
    check (proc.getCurrentUserPreset().isEmpty(), "user preset: still current after choosing a factory preset");
    check (proc.loadUserPreset (name), "user preset: load failed");
    check (proc.getCurrentUserPreset() == name, "user preset: not current after loading");
    for (int i = 0; i < p.getParameters().size(); ++i)
    {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p.getParameters()[i]);
        if (rp->getParameterID() == "transpose")
            check (std::abs (rp->convertFrom0to1 (rp->getValue()) - 14.0f) < 0.01f, "user preset: changed the transpose setting");
        else
            check (std::abs (rp->getValue() - saved[(size_t) i]) < 1.0e-5f, "user preset round trip: " + rp->getName (64));
    }
    check (! proc.loadUserPreset ("no such preset"), "user preset: loaded a missing file");
    check (proc.deleteUserPreset (name) && LeviathanProcessor::getUserPresetNames().isEmpty(), "user preset: delete failed");
    setParam (p, "transpose", 12.0f);
    dir.deleteRecursively();
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());

    for (int prog = 0; prog < p->getNumPrograms(); ++prog)
    {
        p->setCurrentProgram (prog);
        const auto s = run (*p, false);
        std::cout << juce::String (p->getProgramName (prog)).paddedRight (' ', 18)
                  << " peak " << juce::String (s.peak, 3) << "  rms " << juce::String (s.rms, 3) << std::endl;
        check (s.finite, p->getProgramName (prog) + ": non-finite output");
        check (s.rms > 0.01f, p->getProgramName (prog) + ": output too quiet");
        check (s.peak < 4.0f, p->getProgramName (prog) + ": output too hot");
    }

    p->setCurrentProgram (1);
    for (int os = 0; os < 4; ++os)
        for (int routing = 0; routing < 3; ++routing)
        {
            setParam (*p, "os", (float) os);
            setParam (*p, "routing", (float) routing);
            const auto s = run (*p, false, os % 2 ? 44100.0 : 96000.0, os % 2 ? 64 : 1024, 0.6);
            check (s.finite && s.rms > 0.01f && s.peak < 4.0f,
                   "os " + juce::String (os) + " routing " + juce::String (routing));
        }

    // Toggle every switch / tube type once.
    for (auto* id : { "punish", "boost", "low", "mod", "punch", "irBypass", "phaserOn", "reverbOn", "gateMode", "phaserPos", "phaserStages",
                      "compOn", "eqOn", "chorusOn", "chorusMode", "delayOn" })
    {
        setParam (*p, id, 1.0f);
        check (run (*p, false, 48000.0, 256, 0.4).finite, juce::String (id) + " on");
    }
    for (int tube = 0; tube < 3; ++tube)
    {
        setParam (*p, "tube", (float) tube);
        check (run (*p, false, 48000.0, 256, 0.4).finite, "tube " + juce::String (tube));
    }
    for (int voice = 0; voice < 4; ++voice)
        for (int type = 0; type < 4; ++type)
        {
            setParam (*p, "odVoice", (float) voice);
            setParam (*p, "reverbType", (float) type);
            const auto s = run (*p, false, 48000.0, 256, 0.4);
            check (s.finite && s.peak < 6.0f, "voice " + juce::String (voice) + " reverb " + juce::String (type));
        }
    for (int mode = 0; mode < 3; ++mode)
        for (int sync = 0; sync < 6; sync += 5)
        {
            setParam (*p, "delayMode", (float) mode);
            setParam (*p, "delaySync", (float) sync);
            const auto s = run (*p, false, 48000.0, 256, 0.4);
            check (s.finite && s.peak < 6.0f, "delay mode " + juce::String (mode) + " sync " + juce::String (sync));
        }
    for (int channel = 0; channel < 3; ++channel)
        for (int semis : { 0, 7, 12, 24 })   // transpose -12, -5, 0, +12
        {
            setParam (*p, "channel", (float) channel);
            setParam (*p, "transpose", (float) semis);
            const auto s = run (*p, false, channel == 1 ? 44100.0 : 48000.0, 256, 0.4);
            check (s.finite && s.peak < 6.0f && s.rms > 0.003f, "channel " + juce::String (channel) + " transpose " + juce::String (semis - 12));
        }
    setParam (*p, "transpose", 12.0f);
    setParam (*p, "poweramp", 0.0f);
    check (run (*p, false, 48000.0, 256, 0.4).finite, "power amp off");

    // Tuner: muted output while it is open, and it hears the guitar through the plug-in.
    {
        auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
        p->setCurrentProgram (1);
        proc.tunerOn = true;
        check (juce::exactlyEqual (run (*p, false).peak, 0.0f), "tuner does not mute the output");
        run (*p, false);   // time for the meter to fall back from the level before the mute
        check (proc.meterOut.load() < 0.004f, "output meter still lit while the tuner mutes the output");   // under its lowest lamp
        const auto r = proc.tuner.analyseNow();
        check (r.valid && std::abs (1200.0f * std::log2 (r.hz / 82.41f)) < 5.0f, "tuner in the plug-in: low E read as " + juce::String (r.hz, 2));
        proc.tunerMute = false;
        check (run (*p, false).rms > 0.01f, "tuner with mute off silences the output");
        proc.tunerMute = true;
        proc.tunerOn = false;
    }

    // Gate keeps silence silent even at full gain.
    p->setCurrentProgram (2);
    const auto quiet = run (*p, true);
    std::cout << "silence in -> peak " << quiet.peak << std::endl;
    check (quiet.peak < 1.0e-4f, "silence is not silent");

    versionHintTests (*p);
    channelTests();
    compressorTests();
    graphicEqTests();
    chorusDelayTests();
    tunerTests();
    transposeTests();
    userPresetTests (*p);
    suppressorTests();
    overdriveTests();
    phaserTests();
    reverbTests();

    // CPU cost with every pedal on, 4x oversampling, 48 kHz, 256-sample blocks.
    {
        p->setCurrentProgram (p->getNumPrograms() - 1);
        for (auto* id : { "punish", "phaserOn", "compOn", "eqOn", "chorusOn", "delayOn", "reverbOn" })
            setParam (*p, id, 1.0f);
        setParam (*p, "channel", 2.0f);
        setParam (*p, "transpose", 7.0f);
        setParam (*p, "os", 2.0f);
        run (*p, false, 48000.0, 256, 0.3);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const double seconds = 10.0;
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        juce::Random rnd (4);
        for (int b = 0; b < (int) (seconds * 48000.0 / 256.0); ++b)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float x = 0.2f * (rnd.nextFloat() * 2.0f - 1.0f);
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            p->processBlock (buf, midi);
        }
        const double elapsed = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        std::cout << "CPU: " << juce::String (100.0 * elapsed / seconds, 1) << "% of one core (all eight pedals on, transposed, 4x)" << std::endl;
        setParam (*p, "transpose", 12.0f);
    }

    // State round trip.
    p->setCurrentProgram (4);
    juce::MemoryBlock state;
    p->getStateInformation (state);
    std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
    q->setStateInformation (state.getData(), (int) state.getSize());
    for (int i = 0; i < p->getParameters().size(); ++i)
        check (std::abs (p->getParameters()[i]->getValue() - q->getParameters()[i]->getValue()) < 1.0e-5f,
               "state round trip: " + p->getParameters()[i]->getName (64));

    // Optional UI render.
    if (argc > 1)
    {
        const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
        dir.createDirectory();
        p->setCurrentProgram (0);
        setParam (*p, "os", 2.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        auto* editor = dynamic_cast<LeviathanEditor*> (ed.get());
        auto save = [&dir] (const juce::Image& img, const char* name)
        {
            const auto file = dir.getChildFile (name);
            file.deleteFile();
            juce::FileOutputStream out (file);
            check (juce::PNGImageFormat().writeImageToStream (img, out), juce::String ("write ") + name);
        };

        static const char* const files[] = { "front.png", "rear.png", "pedals.png", "pedals2.png" };
        for (int v = 0; v < 4; ++v)
        {
            editor->showView (v);
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), files[v]);
        }

        // Tuner over the amp face, reading a low E that is a few cents flat.
        {
            auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
            editor->showView (0);
            proc.tunerOn = true;
            p->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            for (int b = 0; b < 240; ++b)   // long enough for the output meter to fall back under the mute
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float x = stringTone (82.41 * std::pow (2.0, -6.0 / 1200.0), b * 512 + i, 48000.0);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                p->processBlock (buf, midi);
            }
            for (int tick = 0; tick < 3; ++tick)
                editor->refreshNow();   // the editor's timer polls the tuner
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "tuner.png");
            proc.tunerOn = false;
            editor->refreshNow();
        }

        // Fill-the-screen toggle (the path a plug-in host gets): grows with the aspect kept, then restores.
        editor->showView (0);
        editor->toggleFullScreen();
        check (editor->isFilling() && editor->getWidth() > AmpPanel::designW
                   && std::abs (editor->getWidth() * AmpPanel::designH - editor->getHeight() * AmpPanel::designW) <= AmpPanel::designW,
               "fill screen grows and keeps the aspect");
        std::cout << "fill screen size: " << editor->getWidth() << " x " << editor->getHeight() << std::endl;
        editor->toggleFullScreen();
        check (! editor->isFilling() && editor->getWidth() == AmpPanel::designW && editor->getHeight() == AmpPanel::designH,
               "fill screen restores the previous size");

        // True full screen on a 16:10 laptop display: the amp is letterboxed on black and re-rendered sharp.
        editor->toggleFullScreen();
        editor->setAspectLocked (false);
        editor->setSize (1728, 1117);
        check (editor->getWidth() == 1728 && editor->getHeight() == 1117, "editor fills a 16:10 screen");
        editor->refreshArt (2.0f);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto full = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        std::cout << "full screen first paint (renders artwork at 3x): "
                  << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0) << " ms" << std::endl;
        save (full, "fullscreen.png");
        for (auto corner : { juce::Point<int> (4, 4), juce::Point<int> (4, full.getHeight() - 5),   // letterbox bars (the resize grip sits bottom right)
                             juce::Point<int> (8, full.getHeight() / 2) })                                          // beside the amp
            check (full.getPixelAt (corner.x, corner.y) == juce::Colours::black, "full screen backdrop is black");
        for (int v = 1; v < 4; ++v)
        {
            editor->showView (v);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            std::cout << "page switch at 3x: " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t1) << " ms" << std::endl;
        }

        // App icon (commit as Resources/icon.png).
        juce::Image icon (juce::Image::ARGB, 1024, 1024, true);
        {
            juce::Graphics g (icon);
            art::drawAppIcon (g, 1024.0f);
        }
        save (icon, "icon.png");
    }

    std::cout << (failures == 0 ? "ALL OK" : "FAILURES: " + juce::String (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
