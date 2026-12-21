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
    for (auto* id : { "punish", "boost", "low", "mod", "punch", "irBypass" })
    {
        setParam (*p, id, 1.0f);
        check (run (*p, false, 48000.0, 256, 0.4).finite, juce::String (id) + " on");
    }
    for (int tube = 0; tube < 3; ++tube)
    {
        setParam (*p, "tube", (float) tube);
        check (run (*p, false, 48000.0, 256, 0.4).finite, "tube " + juce::String (tube));
    }
    setParam (*p, "poweramp", 0.0f);
    check (run (*p, false, 48000.0, 256, 0.4).finite, "power amp off");

    // Gate keeps silence silent even at full gain.
    p->setCurrentProgram (2);
    const auto quiet = run (*p, true);
    std::cout << "silence in -> peak " << quiet.peak << std::endl;
    check (quiet.peak < 1.0e-4f, "silence is not silent");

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
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        auto* editor = dynamic_cast<LeviathanEditor*> (ed.get());
        for (int rear = 0; rear < 2; ++rear)
        {
            editor->showRear (rear == 1);
            const auto img = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
            const auto file = dir.getChildFile (rear ? "rear.png" : "front.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            check (juce::PNGImageFormat().writeImageToStream (img, out), "write " + file.getFileName());
        }

        auto save = [&dir] (const juce::Image& img, const char* name)
        {
            const auto file = dir.getChildFile (name);
            file.deleteFile();
            juce::FileOutputStream out (file);
            check (juce::PNGImageFormat().writeImageToStream (img, out), juce::String ("write ") + name);
        };

        // A later animation frame, to confirm the flames move.
        editor->showRear (false);
        editor->setAnimationTime (0.8f);
        save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "front-later.png");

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
