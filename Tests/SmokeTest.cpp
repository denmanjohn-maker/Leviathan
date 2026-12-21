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
    for (auto* id : { "punish", "boost", "low", "mod", "punch", "irBypass", "phaserOn", "reverbOn", "gateMode", "phaserPos", "phaserStages" })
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
    setParam (*p, "poweramp", 0.0f);
    check (run (*p, false, 48000.0, 256, 0.4).finite, "power amp off");

    // Gate keeps silence silent even at full gain.
    p->setCurrentProgram (2);
    const auto quiet = run (*p, true);
    std::cout << "silence in -> peak " << quiet.peak << std::endl;
    check (quiet.peak < 1.0e-4f, "silence is not silent");

    suppressorTests();
    overdriveTests();
    phaserTests();
    reverbTests();

    // CPU cost with every pedal on, 4x oversampling, 48 kHz, 256-sample blocks.
    {
        p->setCurrentProgram (p->getNumPrograms() - 1);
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
        std::cout << "CPU: " << juce::String (100.0 * elapsed / seconds, 1) << "% of one core (all pedals on, 4x)" << std::endl;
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

        static const char* const files[] = { "front.png", "rear.png", "pedals.png" };
        for (int v = 0; v < 3; ++v)
        {
            editor->showView (v);
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), files[v]);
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
                  << juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) << " ms" << std::endl;
        save (full, "fullscreen.png");
        for (auto corner : { juce::Point<int> (4, 4), juce::Point<int> (4, full.getHeight() - 5),   // letterbox bars (the resize grip sits bottom right)
                             juce::Point<int> (8, full.getHeight() / 2) })                                          // beside the amp
            check (full.getPixelAt (corner.x, corner.y) == juce::Colours::black, "full screen backdrop is black");
        for (int v = 1; v < 3; ++v)
        {
            editor->showView (v);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            std::cout << "page switch at 3x: " << juce::String (juce::Time::getMillisecondCounterHiRes() - t1, 0) << " ms" << std::endl;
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
