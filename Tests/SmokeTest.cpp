// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio
//
// Headless check: every preset / routing / oversampling setting must produce finite,
// sensibly-levelled audio, silence must stay silent, and state must round-trip.
// Usage: LeviathanSmokeTest [output-dir-for-ui-screenshots]
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <chrono>
#include <iostream>
#include <thread>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    if (! ok) { ++failures; std::cout << "FAIL: " << what << std::endl; }
}

struct Stats { float peak = 0.0f, rms = 0.0f; bool finite = true; };

// Palm-muted-ish test tone: decaying sawtooth bursts at low E.
Stats run (juce::AudioProcessor& p, bool silent, double fs = 48000.0, int block = 512, double seconds = 1.5,
           std::vector<float>* captured = nullptr)   // the left output after warm-up, if wanted
{
    p.setRateAndBufferSizeDetails (fs, block);
    p.prepareToPlay (fs, block);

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
        if (captured != nullptr)
            captured->insert (captured->end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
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

//==============================================================================
// A guitar played straight into the interface: palm-muted chugs, a held chord, then four lead notes, peaking at
// -12 dBFS (where the input calibration puts a hard strum). Plucked strings, so the notes die away as real ones do.
const std::vector<float>& riff()
{
    static const std::vector<float> di = []
    {
        const double fs = 48000.0;
        std::vector<float> x ((size_t) (6.0 * fs), 0.0f);
        juce::Random rnd (1349);
        auto pluck = [&] (double from, double to, double hz, float loss, float brightness)
        {
            const int period = juce::roundToInt (fs / hz);
            std::vector<float> line ((size_t) period);
            float lp = 0.0f;
            for (auto& v : line)
            {
                lp += brightness * (rnd.nextFloat() * 2.0f - 1.0f - lp);
                v = lp;
            }
            const auto first = (size_t) (from * fs), last = juce::jmin (x.size(), (size_t) (to * fs));
            int at = 0;
            for (size_t i = first; i < last; ++i)
            {
                const int next = (at + 1) % period;
                x[i] += line[(size_t) at] * juce::jmin (1.0f, (float) (last - i) / 240.0f);   // lifted off over 5 ms
                line[(size_t) at] = loss * 0.5f * (line[(size_t) at] + line[(size_t) next]);
                at = next;
            }
        };

        for (int chug = 0; chug < 8; ++chug)   // low E power chord, palm muted
            for (double hz : { 82.41, 123.47 })
                pluck (0.25 * chug, 0.25 * chug + 0.25, hz, 0.93f, 0.5f);
        for (double hz : { 110.0, 164.81, 220.0 })   // A power chord, left to ring
            pluck (2.0, 4.0, hz, 0.997f, 0.6f);
        const double lead[] = { 329.63, 392.0, 440.0, 493.88 };
        for (int note = 0; note < 4; ++note)
            pluck (4.0 + 0.5 * note, 4.5 + 0.5 * note, lead[note], 0.998f, 0.7f);

        float peak = 0.0f;
        for (float v : x)
            peak = juce::jmax (peak, std::abs (v));
        for (auto& v : x)
            v *= 0.2512f / peak;
        return x;
    }();
    return di;
}

// Programme loudness of a stereo signal at 48 kHz in LUFS (ITU-R BS.1770: K-weighted, 400 ms blocks, gated).
float loudness (const std::vector<float>& left, const std::vector<float>& right)
{
    struct Stage { double b0, b1, b2, a1, a2; };
    static const Stage stages[] = { { 1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585 },
                                    { 1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621 } };
    auto weighted = [] (const std::vector<float>& x)
    {
        std::vector<double> y (x.begin(), x.end());
        for (const auto& st : stages)
        {
            double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
            for (auto& v : y)
            {
                const double in = v, out = st.b0 * in + st.b1 * x1 + st.b2 * x2 - st.a1 * y1 - st.a2 * y2;
                x2 = x1;    x1 = in;    y2 = y1;    y1 = out;
                v = out;
            }
        }
        return y;
    };
    const auto l = weighted (left), r = weighted (right);
    const size_t block = 19200, hop = 4800;
    std::vector<double> power;
    for (size_t start = 0; start + block <= l.size(); start += hop)
    {
        double sum = 0.0;
        for (size_t i = start; i < start + block; ++i)
            sum += l[i] * l[i] + r[i] * r[i];
        power.push_back (sum / (double) block);
    }
    auto mean = [&power] (double above)
    {
        double sum = 0.0;
        int n = 0;
        for (double pw : power)
            if (pw > above) { sum += pw; ++n; }
        return n > 0 ? sum / n : 0.0;
    };
    const double absolute = std::pow (10.0, (-70.0 + 0.691) / 10.0);
    const double relative = 0.1 * mean (absolute);   // 10 LU under what passed the first gate
    return (float) (-0.691 + 10.0 * std::log10 (juce::jmax (1.0e-12, mean (juce::jmax (absolute, relative)))));
}

struct PresetLevel { float lufs = -100.0f, peakDb = -100.0f; bool finite = true; };

// Plays the riff through a factory preset with the session-wide controls as they stand.
PresetLevel presetLevel (juce::AudioProcessor& p, int program)
{
    const double fs = 48000.0;
    const int block = 512;
    p.setCurrentProgram (program);
    p.setRateAndBufferSizeDetails (fs, block);
    p.prepareToPlay (fs, block);

    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    for (int b = 0; b < 24; ++b)   // a quarter of a second for the cabinets to settle in
    {
        buf.clear();
        p.processBlock (buf, midi);
    }

    const auto& di = riff();
    std::vector<float> left, right;
    PresetLevel result;
    float peak = 0.0f;
    for (size_t pos = 0; pos + (size_t) block <= di.size(); pos += (size_t) block)
    {
        buf.copyFrom (0, 0, di.data() + pos, block);
        buf.copyFrom (1, 0, di.data() + pos, block);
        p.processBlock (buf, midi);
        left.insert (left.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
        right.insert (right.end(), buf.getReadPointer (1), buf.getReadPointer (1) + block);
        peak = juce::jmax (peak, buf.getMagnitude (0, block));
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                result.finite = result.finite && std::isfinite (buf.getSample (ch, i));
    }
    result.lufs = loudness (left, right);
    result.peakDb = juce::Decibels::gainToDecibels (peak, -200.0f);
    return result;
}

// Every factory preset should come up about as loud as Default, and none should clip with a calibrated input.
// With `table` set, prints each preset's level and the trim that would match it (for the preset list).
void presetLevelTests (juce::AudioProcessor& p, bool table)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    const auto reference = presetLevel (p, 0);
    std::cout << "preset levels (riff peaking at -12 dBFS in; Default is the reference at "
              << juce::String (reference.lufs, 1) << " LUFS, peak " << juce::String (reference.peakDb, 1) << " dBFS)" << std::endl;
    float lowest = 0.0f, highest = 0.0f, hottest = reference.peakDb;
    for (int prog = 0; prog < p.getNumPrograms(); ++prog)
    {
        const auto level = prog == 0 ? reference : presetLevel (p, prog);
        const float offset = level.lufs - reference.lufs;
        const float trim = proc.getProgramTrimDb (prog);
        const float suggested = prog == 0 ? 0.0f : 0.5f * std::round (2.0f * (trim - offset));
        lowest = juce::jmin (lowest, offset);
        highest = juce::jmax (highest, offset);
        hottest = juce::jmax (hottest, level.peakDb);
        if (table)
            std::cout << "TRIM|" << p.getProgramName (prog) << "|" << juce::String (suggested, 1) << "|  loudness "
                      << juce::String (level.lufs, 1) << " LUFS (" << (offset >= 0.0f ? "+" : "") << juce::String (offset, 1)
                      << "), peak " << juce::String (level.peakDb, 1) << " dBFS, trim now " << juce::String (trim, 1) << std::endl;
        check (level.finite, p.getProgramName (prog) + ": non-finite output");
        check (table || std::abs (offset) <= 1.5f,
               p.getProgramName (prog) + " is " + juce::String (offset, 1) + " dB away from the loudness of Default");
        check (table || level.peakDb < 0.0f, p.getProgramName (prog) + " peaks at " + juce::String (level.peakDb, 1) + " dBFS");
    }
    std::cout << "preset levels: " << juce::String (lowest, 1) << " to +" << juce::String (highest, 1)
              << " dB around Default; hottest peak " << juce::String (hottest, 1) << " dBFS" << std::endl;
    p.setCurrentProgram (0);
}

void setParam (juce::AudioProcessor& p, const char* id, float real)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* param = proc.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (real));
}

// Plays a signal (the same on both inputs) through the plug-in a block at a time and returns the left output.
std::vector<float> playThrough (juce::AudioProcessor& p, const std::vector<float>& in, int block = 512)
{
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out;
    out.reserve (in.size());
    for (size_t pos = 0; pos + (size_t) block <= in.size(); pos += (size_t) block)
    {
        buf.copyFrom (0, 0, in.data() + pos, block);
        buf.copyFrom (1, 0, in.data() + pos, block);
        p.processBlock (buf, midi);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
    }
    return out;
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

// The same through a Hann window, for a tone sitting far below louder ones.
float toneHann (std::vector<float> x, double hz, double fs)
{
    for (size_t i = 0; i < x.size(); ++i)
        x[i] *= (float) (1.0 - std::cos (2.0 * juce::MathConstants<double>::pi * (double) i / (double) (x.size() - 1)));
    return tone (x, hz, fs);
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

    // Brought to rest, the pedal is where running it with nothing played leaves it, and it stays there. Only the
    // Chainsaw rests off centre: its second stage is biased, and at full level with BOOST on it puts out a steady
    // -66 dBFS, which the amp behind it is then brought to rest around.
    float furthest = 0.0f, chainsawRest = 0.0f;
    for (const double rate : { 44100.0, 192000.0, 192000.0 * 8.0 })
        for (int voice = 0; voice < 4; ++voice)
            for (const float drive : { 0.0f, 1.0f })
                for (const float knob : { 0.0f, 1.0f })
                    for (const bool low : { false, true })
                    {
                        lev::Overdrive::Params prm;
                        prm.voice = voice;      prm.drive = drive;      prm.tone = knob;
                        prm.low = low;          prm.level = 1.0f;       prm.boost = true;

                        lev::Overdrive ran;     // from a standing start, three tenths of a second of nothing
                        ran.prepare ((float) rate);
                        ran.update (prm);
                        float ranTo = 0.0f;
                        for (int i = 0; i < (int) (0.3 * rate); ++i)
                            ranTo = ran.process (0.0f);

                        lev::Overdrive od;
                        od.prepare ((float) rate);
                        od.update (prm);
                        od.process (0.3f);      // something in it, for settle() to clear
                        const float rest = od.settle();
                        float moved = std::abs (rest - ranTo);
                        for (int i = 0; i < (int) (0.05 * rate); ++i)
                            moved = juce::jmax (moved, std::abs (od.process (0.0f) - rest));
                        furthest = juce::jmax (furthest, moved);
                        if (voice == lev::Overdrive::chainsaw)
                            chainsawRest = juce::jmax (chainsawRest, std::abs (rest));
                        else
                            check (juce::exactlyEqual (rest, 0.0f), juce::String (names[voice]) + " rests at " + juce::String (rest, 9) + ", not at nothing");
                    }
    check (furthest <= 1.0e-9f, "overdrive: brought to rest, it is " + juce::String (db (furthest), 1) + " dBFS away from where running it in leaves it, or moves that far afterwards");
    check (chainsawRest > 1.0e-4f && chainsawRest < 1.0e-3f, "overdrive: the Chainsaw at full level rests at " + juce::String (db (chainsawRest), 1) + " dBFS; -66 dBFS is expected");

    // That is worked out, not run in: the amp is brought to rest inside the audio callback whenever one of its
    // switches is thrown. Running the Chainsaw until it stood still took 12 ms for each of the two amps at 8x of
    // 192 kHz, where a 64-sample callback lasts a third of a millisecond.
    {
        lev::Overdrive::Params prm;
        prm.voice = lev::Overdrive::chainsaw;
        lev::Overdrive od;
        od.prepare (192000.0f * 8.0f);
        od.update (prm);
        std::vector<double> took;
        float sum = 0.0f;
        for (int k = 0; k < 51; ++k)
        {
            od.update (prm);     // as the amp does around each call
            od.process (0.3f);
            const auto t0 = juce::Time::getHighResolutionTicks();
            sum += od.settle();
            took.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0);
        }
        std::sort (took.begin(), took.end());
        std::cout << "overdrive: bringing the Chainsaw to rest at 8x of 192 kHz takes " << juce::String (took[took.size() / 2] * 1000.0, 1)
                  << " microseconds (median of 51)" << std::endl;
        check (took[took.size() / 2] < 0.02 && std::isfinite (sum), "overdrive: bringing the Chainsaw to rest at 8x of 192 kHz takes "
                                                                     + juce::String (took[took.size() / 2], 3) + " ms in one call");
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

    // How long the feedback rings on, measured where it lasts longest (the bottom of a slow sweep), against the
    // tail a host is told. The ring is over once a 10 ms frame is 60 dB under the level while it was played. Two
    // things are played: noise, and a steady level, which rings the slowest thing in the loop, the one the tail
    // is worked out from. The tail may not be shorter than either ring, nor half as long again as the slowest.
    for (int stages : { 4, 8 })
        for (float feedback : { 0.5f, 1.0f })
            for (float depth : { 0.0f, 1.0f })
            {
                lev::Phaser::Params q;
                q.stages = stages; q.feedback = feedback; q.depth = depth; q.mix = 1.0f; q.rateHz = 0.05f;
                const auto ringFor = [&] (bool steady)
                {
                    lev::Phaser ring;
                    ring.prepare (fs, 1.5f * lev::kPi);   // the bottom of the sweep
                    juce::Random noise (11);
                    double playing = 0.0;
                    for (int i = 0; i < 24000; ++i)
                    {
                        const float y = ring.process (steady ? 0.25f : 0.5f * (noise.nextFloat() * 2.0f - 1.0f), q);
                        if (i >= 19200)
                            playing += (double) y * y;
                    }
                    playing = std::sqrt (playing / 4800.0);
                    const int frame = 480;
                    double rings = 0.0;
                    for (int f = 0; f < 400; ++f)   // four seconds
                    {
                        double sum = 0.0;
                        for (int i = 0; i < frame; ++i)
                        {
                            const float y = ring.process (0.0f, q);
                            sum += (double) y * y;
                        }
                        if (std::sqrt (sum / frame) > playing * 0.001)
                            rings = (double) (f + 1) * frame / fs;   // the end of the last frame that is still heard
                    }
                    return playing > 1.0e-4 ? rings : -1.0;
                };
                const double afterNoise = ringFor (false), afterSteady = ringFor (true), told = lev::Phaser::tailSeconds (q);
                const juce::String what = juce::String (stages) + " stages, feedback " + juce::String (feedback, 1) + ", depth " + juce::String (depth, 0);
                std::cout << "phaser tail: " << what << " rings for " << juce::String (afterNoise, 2) << " s after noise and " << juce::String (afterSteady, 2)
                          << " s after a steady level; the host is told " << juce::String (told, 2) << " s" << std::endl;
                check (afterNoise > 0.0 && afterSteady > 0.0, "test set-up: the phaser does not ring at all with " + what);
                check (told >= juce::jmax (afterNoise, afterSteady) - 0.011,   // a frame's worth: the ring ends somewhere in its last frame
                       "phaser: with " + what + " it rings for " + juce::String (juce::jmax (afterNoise, afterSteady), 2) + " s but its tail is given as " + juce::String (told, 3) + " s");
                check (told <= 1.5 * afterSteady + 0.02, "phaser: with " + what + " a tail of " + juce::String (told, 2) + " s is given for a ring of " + juce::String (afterSteady, 2) + " s");
            }

    // Stages that were left when the pedal went from eight to four hold what was in them then. Brought back in
    // silence they start empty: left as they stood, the feedback rang them out (-9 dBFS through the plug-in).
    {
        lev::Phaser::Params q;
        q.stages = 8; q.feedback = 1.0f; q.depth = 0.5f; q.mix = 1.0f; q.rateHz = 0.5f;
        lev::Phaser back;
        back.prepare (fs);
        for (int i = 0; i < 24000; ++i)
            back.process (0.25f * std::sin (2.0f * lev::kPi * 110.0f * (float) i / fs), q);
        q.stages = 4;
        for (int i = 0; i < 4800; ++i)
            back.process (0.25f * std::sin (2.0f * lev::kPi * 110.0f * (float) (i + 24000) / fs), q);
        float left = 0.0f;
        for (int i = 0; i < 96000; ++i)
            left = std::abs (back.process (0.0f, q));
        q.stages = 8;
        float burst = 0.0f;
        for (int i = 0; i < 48000; ++i)
            burst = juce::jmax (burst, std::abs (back.process (0.0f, q)));
        check (left < 1.0e-6f, "test set-up: the phaser has not rung out after two seconds (" + juce::String (db (left), 1) + " dB)");
        check (burst < 1.0e-6f, "phaser: going back to eight stages in silence puts out " + juce::String (db (burst), 1) + " dBFS");

        // rest() empties it without moving the sweep.
        lev::Phaser resting;
        resting.prepare (fs);
        q.rateHz = 2.0f;
        for (int i = 0; i < 30000; ++i)   // a turn and a quarter of the sweep
            resting.process (0.25f * std::sin (2.0f * lev::kPi * 110.0f * (float) i / fs), q);
        const float sweepBefore = resting.sweep();
        resting.rest();
        check (sweepBefore > 1.0f && sweepBefore < 2.2f, "test set-up: the sweep stands at " + juce::String (sweepBefore, 2) + ", not a quarter of the way round");
        check (juce::exactlyEqual (resting.sweep(), sweepBefore), "phaser: rest() moved the sweep from " + juce::String (sweepBefore, 3) + " to " + juce::String (resting.sweep(), 3));
        float after = 0.0f;
        for (int i = 0; i < 4800; ++i)
            after = juce::jmax (after, std::abs (resting.process (0.0f, q)));
        check (juce::exactlyEqual (after, 0.0f), "phaser: after rest() it still puts out " + juce::String (db (after), 1) + " dBFS with nothing played");
        lev::Phaser carried;
        carried.prepare (fs, resting.sweep());
        check (juce::exactlyEqual (carried.sweep(), resting.sweep()), "phaser: prepare() does not take up the sweep it is given");
        lev::Phaser beside;
        beside.prepare (fs);
        beside.follow (resting);
        check (juce::exactlyEqual (beside.sweep(), resting.sweep()), "phaser: follow() does not take up the other's place in the sweep");
    }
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

    // With its footswitch up the compressor goes on listening. Stepped on, it sounds from the first sample as if
    // it had been on all along: not ducked by a chord from long ago, and not wide open for an attack's length.
    for (float attack : { 0.0f, 0.5f, 1.0f })
    {
        lev::Compressor::Params p;
        p.sustain = 1.0f; p.attack = attack;
        const auto note = [fs] (int i, float level) { return level * std::sin (2.0f * lev::kPi * 220.0f * (float) i / fs); };
        lev::Compressor always, stepped;
        always.prepare (fs);
        stepped.prepare (fs);
        std::vector<float> a (256), b (256);
        int clock = 0;
        for (int blk = 0; blk < 300; ++blk)   // a loud chord, then a quiet note: one compresses, the other listens
        {
            const float level = blk < 150 ? 0.9f : 0.05f;
            for (size_t i = 0; i < 256; ++i, ++clock) a[i] = b[i] = note (clock, level);
            always.process (a.data(), 256, p);
            stepped.listen (b.data(), 256, p);
        }
        float apart = 0.0f, size = 0.0f;
        for (int blk = 0; blk < 4; ++blk)
        {
            for (size_t i = 0; i < 256; ++i, ++clock) a[i] = b[i] = note (clock, 0.05f);
            always.process (a.data(), 256, p);
            stepped.process (b.data(), 256, p);
            for (size_t i = 0; i < 256; ++i)
            {
                apart = juce::jmax (apart, std::abs (a[i] - b[i]));
                size = juce::jmax (size, std::abs (a[i]));
            }
        }
        check (size > 0.01f && apart <= 1.0e-6f * size,
               "compressor: stepped on after listening it is " + juce::String (db (apart / juce::jmax (1.0e-12f, size)), 1)
               + " dB away from one that was on all along (attack " + juce::String (attack, 1) + ")");
    }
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

    // reset() forgets the repeats without wiping the lines. Nothing from before it may come back, whatever is done
    // with the time afterwards, and the delay works as before from there on.
    for (int mode = 0; mode < 3; ++mode)
    {
        static const char* const names[] = { "Digital", "Tape", "Ping Pong" };
        lev::Delay d;
        d.prepare (fs);
        lev::Delay::Params p;
        p.mode = mode; p.timeMs = 700.0f; p.feedback = 0.9f; p.mix = 1.0f; p.tone = 1.0f;
        std::vector<float> l (480), r (480);
        for (int blk = 0; blk < 400; ++blk)   // four seconds of noise: the lines are full of it, with the repeats on top
        {
            for (size_t i = 0; i < 480; ++i) l[i] = r[i] = 0.5f * (rnd.nextFloat() * 2.0f - 1.0f);
            d.process (l.data(), r.data(), 480, p);
        }
        d.reset();
        float leaked = 0.0f;
        for (int blk = 0; blk < 700; ++blk)   // seven seconds of nothing, with the time swept across its range on the way
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            p.timeMs = blk < 100 ? 700.0f : blk < 300 ? 3000.0f : blk < 500 ? 20.0f : 1500.0f;
            d.process (l.data(), r.data(), 480, p);
            for (size_t i = 0; i < 480; ++i)
                leaked = juce::jmax (leaked, std::abs (l[i]), std::abs (r[i]));
        }
        check (juce::exactlyEqual (leaked, 0.0f), juce::String (names[mode]) + " delay: " + juce::String (db (leaked), 1) + " dBFS of what was playing before a reset comes back after it");

        // And a note played after the reset repeats on time, with nothing ahead of the repeat.
        d.reset();
        p.timeMs = 250.0f; p.feedback = 0.5f; p.mix = 0.5f;
        const int n = 48000;
        std::vector<float> a ((size_t) n, 0.0f), b ((size_t) n, 0.0f);
        for (int i = 0; i < 480; ++i)
            a[(size_t) i] = b[(size_t) i] = 0.5f * std::sin (2.0f * lev::kPi * 1000.0f * (float) i / fs);
        for (int pos = 0; pos < n; pos += 480)
            d.process (a.data() + pos, b.data() + pos, 480, p);
        const auto burst = [&] (const std::vector<float>& x, int at)
        {
            double e = 0.0;
            for (int i = at; i < at + 480; ++i) e += (double) x[(size_t) i] * x[(size_t) i];
            return (float) std::sqrt (e / 480.0);
        };
        const float repeat = juce::jmax (burst (a, 12000), burst (b, 12000)), ahead = juce::jmax (burst (a, 6000), burst (b, 6000));
        check (repeat > 0.02f && ahead < repeat * 0.05f, juce::String (names[mode]) + " delay: after a reset the first repeat is not on the set time");
    }

    // What a reset costs in one call at 192 kHz, where the lines are 8 MB: clearing them took a third of a
    // millisecond and more, which is as long as a 64-sample audio callback lasts there.
    {
        lev::Delay d;
        d.prepare (192000.0f);
        lev::Delay::Params p;
        std::vector<float> l (512, 0.1f), r (512, 0.1f);
        std::vector<double> took;   // milliseconds a call, from two hundred calls timed together
        for (int i = 0; i < 51; ++i)
        {
            d.process (l.data(), r.data(), 512, p);
            const auto before = juce::Time::getHighResolutionTicks();
            for (int call = 0; call < 200; ++call)
                d.reset();
            took.push_back (5.0 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - before));
        }
        std::sort (took.begin(), took.end());
        std::cout << "delay reset at 192 kHz: " << juce::String (1.0e6 * took[25], 0) << " ns a call (median of 51 timings)" << std::endl;
        check (took[25] < 0.03, "delay: a reset at 192 kHz takes " + juce::String (took[25], 3) + " ms in one call");
    }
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

    // Reading the tuner never keeps the audio thread out: every block is taken while another thread works out
    // pitches as fast as it can. (A dropped block would splice the note together with a piece missing.)
    {
        lev::Tuner busy;
        busy.prepare (48000.0);
        std::atomic<bool> stop { false };
        std::atomic<int> readings { 0 };
        std::thread reader ([&]
        {
            lev::PitchResult r;
            while (! stop.load())
                if (busy.poll (r))
                    ++readings;
        });
        int refused = 0, sample = 0;
        float x[256];
        for (int b = 0; b < 600; ++b)   // 3.2 s of a low A in 256-sample blocks, a millisecond apart
        {
            for (auto& v : x)
                v = stringTone (110.0, sample++, 48000.0);
            refused += busy.push (x, 256) ? 0 : 1;
            if (b % 4 == 3)
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        stop = true;
        reader.join();
        check (refused == 0, "tuner: " + juce::String (refused) + " of 600 blocks were turned away while the pitch was being read");
        check (readings.load() > 20, "tuner: only " + juce::String (readings.load()) + " readings came of 3.2 s of playing");
        for (int b = 0; b < 40; ++b)   // and it still reads right
        {
            for (auto& v : x)
                v = stringTone (110.0, sample++, 48000.0);
            busy.push (x, 256);
        }
        const auto r = busy.analyseNow();
        check (r.valid && std::abs (1200.0f * std::log2 (r.hz / 110.0f)) < 2.0f, "tuner: reads " + juce::String (r.hz, 2) + " Hz for 110 after being read from another thread");
    }

    // With a second input the tuner listens to one of the two, the louder: the guitar is heard on whichever one it
    // is plugged into, on both, on both in opposite polarity (which cancel to nothing when added), and beside
    // something quieter on the other.
    {
        std::vector<float> guitar (24000), nothing (24000, 0.0f), inverted (24000), other (24000);
        for (size_t i = 0; i < guitar.size(); ++i)
        {
            guitar[i] = stringTone (146.83, (int) i, 48000.0);
            inverted[i] = -guitar[i];
            other[i] = 0.25f * stringTone (207.65, (int) i, 48000.0);   // another note, 12 dB under the guitar
        }
        const auto reads = [] (const std::vector<float>& left, const std::vector<float>& right)
        {
            lev::Tuner two;
            two.prepare (48000.0);
            for (size_t pos = 0; pos < left.size(); pos += 256)
                two.push (left.data() + pos, right.data() + pos, (int) juce::jmin ((size_t) 256, left.size() - pos));
            const auto r = two.analyseNow();
            return r.valid && std::abs (1200.0f * std::log2 (r.hz / 146.83f)) < 2.0f;
        };
        check (reads (guitar, nothing), "tuner: does not hear the left of two inputs");
        check (reads (nothing, guitar), "tuner: does not hear the right of two inputs");
        check (reads (guitar, guitar), "tuner: does not hear a guitar on both inputs");
        check (reads (guitar, inverted), "tuner: a guitar on two inputs in opposite polarity cancels to nothing");
        check (reads (guitar, other) && reads (other, guitar), "tuner: does not go by the louder of two inputs");
    }

    // Sound that does not follow on is never analysed together with what came before it, and sound from long ago
    // is not analysed at all. The queue holds two thirds of a second. Left unread for longer (a stalled editor) it
    // is full of what was played as the stall began and has lost everything since: read then, it gave the note of
    // that moment, and joined to the first of the new sound, a reading that belonged to neither.
    {
        struct Heard { bool lowA = false, anything = false; lev::PitchResult last; };
        const auto isNote = [] (const lev::PitchResult& r, double hz) { return r.valid && std::abs (1200.0f * std::log2 (r.hz / (float) hz)) < 30.0f; };
        // Plays a note (0 Hz: nothing) into the tuner, reading it after every block or not at all.
        const auto feed = [&isNote] (lev::Tuner& t, double hz, int samples, int& clock, bool reading)
        {
            float x[256];
            Heard heard;
            for (int done = 0; done < samples; done += 256)
            {
                for (auto& v : x)
                    v = hz > 0.0 ? stringTone (hz, clock++, 48000.0) : 0.0f;
                t.push (x, 256);
                lev::PitchResult r;
                if (reading && t.poll (r) && r.valid)
                {
                    heard.anything = true;
                    heard.lowA = heard.lowA || isNote (r, 110.0);
                    heard.last = r;
                }
            }
            return heard;
        };
        const auto readOnce = [&isNote] (lev::Tuner& t)
        {
            Heard heard;
            lev::PitchResult r;
            if (t.poll (r) && r.valid)
            {
                heard.anything = true;
                heard.lowA = isNote (r, 110.0);
                heard.last = r;
            }
            return heard;
        };

        lev::Tuner stalled;
        stalled.prepare (48000.0);
        int clock = 0;
        check (isNote (feed (stalled, 110.0, 24000, clock, true).last, 110.0), "test set-up: the tuner does not read a low A");
        feed (stalled, 110.0, 48000, clock, false);          // nobody reads: the queue runs full of the A...
        feed (stalled, 164.81, 48000, clock, false);         // ...and the E that is played next is lost
        const Heard back = readOnce (stalled);               // the reader is back, a second after the A stopped
        check (! back.anything, "tuner: after a stall it reads " + juce::String (back.last.hz, 1) + " Hz, which was played two seconds ago");
        const Heard after = feed (stalled, 164.81, 24000, clock, true);
        check (! after.lowA, "tuner: after a stall it reads the old note again from what it had gathered before");
        check (isNote (after.last, 164.81), "tuner: does not read the new note after a stall");

        // A stall with the same note before and after it: the two sides are not put together either. The first
        // reading after it needs a window of its own, so it is not there with the first block.
        lev::Tuner hole;
        hole.prepare (48000.0);
        clock = 0;
        feed (hole, 110.0, 24000, clock, true);
        feed (hole, 110.0, 96000, clock, false);
        check (! readOnce (hole).anything, "tuner: a full queue is read as if it were new");
        feed (hole, 110.0, 256, clock, false);
        check (! readOnce (hole).anything, "tuner: the first 5 ms after a stall give a reading: they were joined to the sound before it");
        check (isNote (feed (hole, 110.0, 24000, clock, true).last, 110.0), "tuner: does not read the note after a stall");

        // Opened again in silence (startOver on the audio thread): the note of the last time, of which the end is
        // still queued and gathered, is not read again.
        lev::Tuner reopened;
        reopened.prepare (48000.0);
        clock = 0;
        check (isNote (feed (reopened, 110.0, 24000, clock, true).last, 110.0), "test set-up: the tuner does not read a low A");
        feed (reopened, 110.0, 4096, clock, false);          // heard but not yet read as it was closed
        reopened.startOver();
        feed (reopened, 0.0, 512, clock, false);             // opened again: nothing is played
        const Heard again = readOnce (reopened);
        check (! again.anything, "tuner: opened again in silence it reads " + juce::String (again.last.hz, 1) + " Hz, the note of the last time");
        const Heard next = feed (reopened, 164.81, 24000, clock, true);
        check (! next.lowA && isNote (next.last, 164.81), "tuner: does not read the new note after being opened again");

        // ...and from the reading side (forget on the message thread), for a reading taken before the next block.
        lev::Tuner forgetful;
        forgetful.prepare (48000.0);
        clock = 0;
        feed (forgetful, 110.0, 24000, clock, true);
        feed (forgetful, 110.0, 4096, clock, false);
        forgetful.forget();
        check (! readOnce (forgetful).anything && ! forgetful.analyseNow().valid, "tuner: forget() leaves something of the last note to read");
        check (isNote (feed (forgetful, 164.81, 24000, clock, true).last, 164.81), "tuner: does not read a note after forget()");
    }
}

void transposeTests()
{
    // reset() leaves a transposer as prepare() does, with nothing of what it held: one that stood still while the
    // amp ran in mono starts clean when the routing goes back to Stereo.
    for (int semis : { -5, 0, 7 })
    {
        lev::Transposer used, fresh;
        used.prepare (48000.0f);
        fresh.prepare (48000.0f);
        used.setSemitones (semis);
        fresh.setSemitones (semis);
        for (int i = 0; i < 24000; ++i)
            used.process (stringTone (196.0, i, 48000.0));
        used.reset();
        float apart = 0.0f, quiet = 0.0f;
        for (int i = 0; i < 4800; ++i)
            quiet = juce::jmax (quiet, std::abs (used.process (0.0f)), std::abs (fresh.process (0.0f)));
        for (int i = 0; i < 24000; ++i)
            apart = juce::jmax (apart, std::abs (used.process (stringTone (110.0, i, 48000.0)) - fresh.process (stringTone (110.0, i, 48000.0))));
        check (juce::exactlyEqual (quiet, 0.0f) && juce::exactlyEqual (apart, 0.0f),
               "transposer at " + juce::String (semis) + ": after reset() it is not as prepare() leaves it (" + juce::String (db (quiet), 1) + " dBFS left in it, "
               + juce::String (db (apart), 1) + " dB apart afterwards)");
    }

    // A note a second and a half long, shifted: how far off its pitch comes out, how much of the output is the
    // shifted note rather than splice noise, and the most pairs of samples any one splice search compared.
    struct Shifted { float cents = 1000.0f, purity = 0.0f; int search = 0; bool valid = false; };
    const auto shift = [] (float fs, int semis, double hz)
    {
        Shifted result;
        lev::Transposer tr;
        tr.prepare (fs);
        tr.setSemitones (semis);
        lev::Tuner tuner;
        tuner.prepare (fs);
        const int n = (int) (1.5f * fs), skip = n / 3;
        std::vector<float> y ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            y[(size_t) i] = tr.process (stringTone (hz, i, fs));
            result.search = juce::jmax (result.search, tr.lastSearchCost());
        }
        const double want = hz * std::pow (2.0, semis / 12.0);

        tuner.push (y.data() + skip, n - skip);
        const auto r = tuner.analyseNow();
        result.valid = r.valid;
        if (r.valid)
            result.cents = 1200.0f * std::log2 (r.hz / (float) want);
        std::vector<float> settled (y.begin() + skip, y.end());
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
        result.purity = (float) (std::sqrt (partials) / total);
        return result;
    };

    const float fs = 48000.0f;
    for (int semis : { -12, -7, -5, -2, -1, 1, 2, 5, 7, 12 })
        for (double hz : { 82.41, 196.0, 329.63 })
        {
            const auto r = shift (fs, semis, hz);
            if (hz < 100.0)
                std::cout << "transpose " << juce::String (semis).paddedLeft (' ', 3) << ": low E reads " << juce::String (r.cents, 1)
                          << " cents off, " << juce::roundToInt (100.0f * r.purity) << "% of the output is the shifted note" << std::endl;
            check (r.valid && std::abs (r.cents) < 8.0f, "transpose " + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz: pitch off by " + juce::String (r.cents, 1) + " cents");
            check (r.purity > 0.8f, "transpose " + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz: splices audible (" + juce::String (r.purity, 2) + ")");
        }

    // A splice search is done inside one call of process(), so its size is what a short buffer has to carry. It may
    // not grow with the sample rate: stepping through every sample, a search at 192 kHz compared 1.1 million pairs
    // of samples where one at 48 kHz compares 73,000. Looking at the waveform more coarsely there must not cost the
    // shifted note its pitch or let the splices be heard.
    for (float rate : { 44100.0f, 48000.0f, 96000.0f, 192000.0f })
    {
        int most = 0;
        for (int semis : { -12, -5, 7, 12 })
            for (double hz : { 110.0, 246.94 })
            {
                const auto r = shift (rate, semis, hz);
                most = juce::jmax (most, r.search);
                const auto what = "transpose " + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz, "
                                  + juce::String (juce::roundToInt (rate)) + " Hz rate: ";
                check (r.valid && std::abs (r.cents) < 8.0f, what + "pitch off by " + juce::String (r.cents, 1) + " cents");
                check (r.purity > 0.8f, what + "splices audible (" + juce::String (r.purity, 2) + ")");
            }
        std::cout << "transpose at " << juce::roundToInt (rate) << " Hz: a splice search compares up to " << most << " pairs of samples" << std::endl;
        check (most > 10000 && most < 100000, "transpose at " + juce::String (juce::roundToInt (rate)) + " Hz: one splice search compares "
                                              + juce::String (most) + " pairs of samples in a single call");
    }

    // Shifting up, the tap being faded out must never run past the write head into audio from a ring ago. A plucked
    // note (it dies away, so the shortest splice wins) follows a loud marker: any stale read lets the marker through.
    for (float rate : { 44100.0f, 48000.0f, 96000.0f })
        for (int semis : { 9, 10, 11, 12 })
            for (double hz : { 196.0, 246.94, 261.63 })
            {
                lev::Transposer up;
                up.prepare (rate);
                up.setSemitones (semis);
                const int ring = lev::nextPow2 ((int) (rate * 0.25f));
                for (int i = 0; i < ring; ++i)
                    up.process (1.0f);
                float worst = 0.0f;
                for (int i = 0; i < ring - 64; ++i)
                {
                    const float note = 0.05f * std::exp (-3.0f * (float) i / rate)
                                       * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / (double) rate);
                    const float y = up.process (note);
                    if (i > (int) (0.06f * rate))   // by now every honest read lies inside the note
                        worst = juce::jmax (worst, std::abs (y));
                }
                check (worst < 0.08f, "transpose +" + juce::String (semis) + " at " + juce::String (juce::roundToInt (hz)) + " Hz, "
                                      + juce::String (juce::roundToInt (rate)) + " Hz rate: reads audio from a quarter of a second ago (peak "
                                      + juce::String (worst, 3) + " where the note is under 0.05)");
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

const juce::StringArray& releasedParams()   // the parameters of 0.1.0
{
    static const juce::StringArray released {
        "amplitude", "bass", "bias", "boost", "bypass", "cabA", "cabB", "cabMix", "depth", "feedback", "gain", "gate",
        "gateDecay", "gateMode", "gateOn", "input", "irBypass", "low", "master", "mid", "mod", "odDrive", "odLevel",
        "odTone", "odVoice", "os", "output", "phaserDepth", "phaserFb", "phaserMix", "phaserOn", "phaserPos",
        "phaserRate", "phaserStages", "poweramp", "presence", "punch", "punish", "resA", "resB", "reverbDecay",
        "reverbMix", "reverbOn", "reverbPre", "reverbTone", "reverbType", "routing", "sag", "snarl", "treble", "tube" };
    return released;
}

// Audio Unit hosts order parameters by version hint: the ones 0.1.0 shipped must keep 1 and later ones be higher.
void versionHintTests (juce::AudioProcessor& p)
{
    const auto& released = releasedParams();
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

// Hosts and saved sessions refer to a factory preset by its number, so the presets of 0.1.0 keep theirs and newer
// ones follow. A session saved with "Modern Djentle" chosen would otherwise open showing another preset's name.
const juce::StringArray& releasedPrograms()   // the factory presets of 0.1.0, in its order
{
    static const juce::StringArray released {
        "Default", "Northern Frost", "Blizzard Tremolo", "Imperial Night", "Cascadian Haze", "Bay Area Crunch",
        "Reign Attack", "Rust Precision", "Teutonic Saw", "Massachusetts Chug", "Parkway Breakdown", "Lamb Groove",
        "Modern Djentle", "Swedish Chainsaw", "Florida Scoop", "Cannibal Grind", "Technical Precision", "Altar Lead",
        "Singing Solo", "Cathedral Tremolo", "Void Drone" };
    return released;
}

void programOrderTests (juce::AudioProcessor& p)
{
    const auto& released = releasedPrograms();
    check (p.getNumPrograms() >= released.size(), "a preset released in 0.1.0 is missing");
    juce::StringArray names;
    for (int i = 0; i < p.getNumPrograms(); ++i)
    {
        if (i < released.size())
            check (p.getProgramName (i) == released[i],
                   "program " + juce::String (i) + " was " + released[i] + " in 0.1.0 and is now " + p.getProgramName (i));
        check (p.getProgramName (i).isNotEmpty() && ! names.contains (p.getProgramName (i)),
               "program " + juce::String (i) + " has no name of its own");
        names.add (p.getProgramName (i));
    }

    // The number chosen travels with the session.
    juce::MemoryBlock state;
    p.setCurrentProgram (12);
    p.getStateInformation (state);
    p.setCurrentProgram (0);
    p.setStateInformation (state.getData(), (int) state.getSize());
    check (p.getCurrentProgram() == 12 && p.getProgramName (p.getCurrentProgram()) == "Modern Djentle",
           "a session does not come back with the preset it was saved with");
    p.setCurrentProgram (0);
}

// A VST3 host knows a program by its place in the list as a fraction of the list's length, so a longer list would
// move every program that an automation lane written with 0.1.0 points at. In a VST3 host the list therefore stays
// the one 0.1.0 had; the presets added since are chosen in the plug-in's own menu.
void hostProgramTests()
{
    const auto make = [] (juce::AudioProcessor::WrapperType type)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (type);
        std::unique_ptr<juce::AudioProcessor> made (createPluginFilter());
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        return made;
    };
    const auto factoryPreset = [] (juce::AudioProcessor& p) { return dynamic_cast<LeviathanProcessor&> (p).getCurrentFactoryPreset(); };
    const auto sameSettings = [] (juce::AudioProcessor& a, juce::AudioProcessor& b)
    {
        bool same = a.getParameters().size() == b.getParameters().size();
        for (int i = 0; same && i < a.getParameters().size(); ++i)
            same = juce::exactlyEqual (a.getParameters()[i]->getValue(), b.getParameters()[i]->getValue());
        return same;
    };
    const auto save = [] (juce::AudioProcessor& p) { juce::MemoryBlock state; p.getStateInformation (state); return state; };
    const auto restore = [] (juce::AudioProcessor& p, const juce::MemoryBlock& state) { p.setStateInformation (state.getData(), (int) state.getSize()); };

    // What JUCE's VST3 wrapper makes of the host's value for the program parameter, for a list of n programs
    // (ProgramChangeParameter::getProgramValueFromNormalised in juce_audio_plugin_client_VST3.cpp).
    const auto programFor = [] (double value, int n) { return juce::jmin (n - 1, (int) (value * n)); };

    const auto& released = releasedPrograms();
    const int total = LeviathanProcessor::getNumFactoryPresets();
    auto vst3 = make (juce::AudioProcessor::wrapperType_VST3);
    check (total > released.size() && programFor (12.0 / 20.0, total) == 16,
           "test set-up: with the whole list, what 0.1.0 stored for program 12 should choose program 16");
    check (vst3->getNumPrograms() == released.size(),
           "a VST3 host is given " + juce::String (vst3->getNumPrograms()) + " programs; 0.1.0 gave it " + juce::String (released.size()));

    // Every value a host stored with 0.1.0 chooses the program it chose then.
    for (int k = 0; k < released.size(); ++k)
    {
        const int now = programFor ((double) k / (double) (released.size() - 1), vst3->getNumPrograms());
        check (now == k && vst3->getProgramName (now) == released[k],
               "in a VST3 host, the value 0.1.0 stored for program " + juce::String (k) + " (" + released[k] + ") now chooses program "
               + juce::String (now) + " (" + vst3->getProgramName (now) + ")");
    }
    check (vst3->getProgramName (released.size()).isEmpty(), "a VST3 host can ask the name of a program that is not in its list");

    // A preset added since is chosen in the plug-in's menu. The host is left with the program it knows, and
    // cannot choose what is not in its list.
    auto plain = make (juce::AudioProcessor::wrapperType_Undefined);
    vst3->setCurrentProgram (5);
    dynamic_cast<LeviathanProcessor&> (*vst3).loadFactoryPreset (total - 1);
    plain->setCurrentProgram (total - 1);
    check (plain->getNumPrograms() == total && plain->getCurrentProgram() == total - 1, "outside a VST3 host the newest preset is not a program");
    check (factoryPreset (*vst3) == total - 1 && vst3->getCurrentProgram() == 5,
           "in a VST3 host, a newer preset chosen in the menu leaves preset " + juce::String (factoryPreset (*vst3)) + " and tells the host program "
           + juce::String (vst3->getCurrentProgram()));
    check (sameSettings (*vst3, *plain), "in a VST3 host a newer preset does not set what it sets elsewhere");
    vst3->setCurrentProgram (3);
    vst3->setCurrentProgram (released.size());
    vst3->setCurrentProgram (total - 1);
    check (vst3->getCurrentProgram() == 3 && factoryPreset (*vst3) == 3, "a VST3 host chose a program that is not in its list");

    // A session comes back with its preset, whichever kind, and the host is told what it was told when it was saved.
    vst3->setCurrentProgram (12);
    auto state = save (*vst3);
    vst3->setCurrentProgram (0);
    restore (*vst3, state);
    check (vst3->getCurrentProgram() == 12 && factoryPreset (*vst3) == 12, "in a VST3 host a session does not come back with its program");

    vst3->setCurrentProgram (5);
    dynamic_cast<LeviathanProcessor&> (*vst3).loadFactoryPreset (total - 2);
    state = save (*vst3);
    auto again = make (juce::AudioProcessor::wrapperType_VST3);
    restore (*again, state);
    check (factoryPreset (*again) == total - 2 && again->getCurrentProgram() == 5 && sameSettings (*again, *vst3),
           "in a VST3 host a session saved with a newer preset comes back with preset " + juce::String (factoryPreset (*again))
           + " and tells the host program " + juce::String (again->getCurrentProgram()));

    // The same session in an Audio Unit host, which knows every preset by its number; and one from there, here.
    auto au = make (juce::AudioProcessor::wrapperType_AudioUnit);
    restore (*au, state);
    check (au->getNumPrograms() == total && au->getCurrentProgram() == total - 2 && factoryPreset (*au) == total - 2,
           "an Audio Unit host is given " + juce::String (au->getNumPrograms()) + " programs, and a session from a VST3 host comes back as program "
           + juce::String (au->getCurrentProgram()));
    au->setCurrentProgram (total - 1);
    state = save (*au);
    restore (*again, state);
    check (factoryPreset (*again) == total - 1 && juce::isPositiveAndBelow (again->getCurrentProgram(), again->getNumPrograms()),
           "a session saved in an Audio Unit host with the newest preset comes back in a VST3 host with preset " + juce::String (factoryPreset (*again))
           + ", the host told program " + juce::String (again->getCurrentProgram()));
}

//==============================================================================
// The cabinet generator of 0.1.0, as it was but for the precision of lev::Biquad: the default mic setup must
// reproduce it sample for sample.
juce::AudioBuffer<float> releasedCabIR (int index, double sampleRate)
{
    const auto& v = lev::cabVoicings()[(size_t) index];
    const float fs = (float) sampleRate;
    const int n = juce::jmax (256, (int) (sampleRate * 0.045));

    juce::AudioBuffer<float> ir (1, n);
    auto* d = ir.getWritePointer (0);

    lev::Biquad hp, res, mid, pres, notch, lp1, lp2;
    hp.highpass (fs, v.hpHz, 0.9f);
    res.peak (fs, v.resHz, 1.4f, v.resDb);
    mid.peak (fs, v.midHz, 0.7f, v.midDb);
    pres.peak (fs, v.presHz, 1.2f, v.presDb);
    notch.peak (fs, v.notchHz, 3.0f, v.notchDb);
    lp1.lowpass (fs, v.lpHz, 0.9f);
    lp2.lowpass (fs, v.lpHz * 1.15f, 0.6f);

    for (int i = 0; i < n; ++i)
    {
        float x = i == 0 ? 1.0f : 0.0f;
        x = lp2.process (lp1.process (notch.process (pres.process (mid.process (res.process (hp.process (x)))))));
        d[i] = x;
    }

    const int delay = juce::jmax (1, (int) (v.micDelayMs * 0.001f * fs));
    for (int i = n - 1; i >= delay; --i)
        d[i] += v.micAmount * d[i - delay];

    const int fade = n / 4;
    for (int i = 0; i < fade; ++i)
        d[n - 1 - i] *= (float) i / (float) fade;

    return ir;
}

// Mean level of an impulse response between two frequencies, in dB.
float bandDb (const juce::AudioBuffer<float>& ir, double fs, double from, double to)
{
    const auto* d = ir.getReadPointer (0);
    double power = 0.0;
    const int steps = 16;
    for (int k = 0; k < steps; ++k)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * from * std::pow (to / from, (k + 0.5) / steps) / fs;
        double re = 0.0, im = 0.0;
        for (int i = 0; i < ir.getNumSamples(); ++i)
        {
            re += d[i] * std::cos (w * i);
            im -= d[i] * std::sin (w * i);
        }
        power += re * re + im * im;
    }
    return (float) (10.0 * std::log10 (power / steps + 1.0e-30));
}

// Writes an impulse response as a 24-bit WAV, as a player's own IR file would be.
juce::File writeTestIR (const juce::AudioBuffer<float>& ir, double rate)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-test-ir.wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    if (std::unique_ptr<juce::AudioFormatWriter> writer { wav.createWriterFor (new juce::FileOutputStream (file), rate, 1, 24, {}, 0) })
        writer->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
    return file;
}

lev::MicSetup mic (int type, float position, float distance)
{
    lev::MicSetup m;
    m.type = type;   m.position = position;   m.distance = distance;
    return m;
}

void cabinetTests (juce::AudioProcessor& p)
{
    const int numCabs = (int) lev::cabVoicings().size();
    const double fs = 48000.0;
    enum { dynamic, ribbon, condenser };

    // The default setup is the released cabinet, exactly.
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int cab = 0; cab < numCabs; ++cab)
        {
            const auto was = releasedCabIR (cab, rate), now = lev::makeCabIR (cab, rate);
            bool same = was.getNumSamples() == now.getNumSamples();
            for (int i = 0; same && i < was.getNumSamples(); ++i)
                same = juce::exactlyEqual (was.getSample (0, i), now.getSample (0, i));
            check (same, "cabinet " + juce::String (cab) + " at " + juce::String (juce::roundToInt (rate)) + " Hz differs from 0.1.0 with the default mic");
        }

    const auto top = [fs] (const juce::AudioBuffer<float>& ir) { return bandDb (ir, fs, 3000.0, 8000.0) - bandDb (ir, fs, 300.0, 1000.0); };
    const auto lows = [fs] (const juce::AudioBuffer<float>& ir) { return bandDb (ir, fs, 60.0, 140.0) - bandDb (ir, fs, 500.0, 2000.0); };
    // Energy arriving later than 10 ms, relative to all of it, above the cabinet's own low resonance (which rings on).
    const auto tail = [fs] (const juce::AudioBuffer<float>& ir)
    {
        lev::Biquad hp;
        hp.highpass ((float) fs, 500.0f);
        double late = 0.0, all = 0.0;
        for (int i = 0; i < ir.getNumSamples(); ++i)
        {
            const double x = hp.process (ir.getSample (0, i)), e = x * x;
            all += e;
            if (i > (int) (0.010 * fs)) late += e;
        }
        return (float) (10.0 * std::log10 (late / all + 1.0e-30));
    };
    // How many samples later than `a` the response `b` arrives: the lag at which the two line up best.
    const auto lagOf = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
    {
        int best = 0;
        double bestSum = -1.0e30;
        for (int lag = -48; lag <= 48; ++lag)
        {
            double sum = 0.0;
            for (int i = 0; i < 480; ++i)
                if (i + lag >= 0)
                    sum += (double) a.getSample (0, i) * b.getSample (0, i + lag);
            if (sum > bestSum) { bestSum = sum; best = lag; }
        }
        return best;
    };

    float edgeFall = 0.0f, bassFall[3] = {}, roomRise = 0.0f;
    for (int cab = 0; cab < numCabs; ++cab)
    {
        const auto name = juce::String (lev::cabVoicings()[(size_t) cab].name);

        // Cap to edge: steadily darker.
        float last = 1000.0f;
        for (float pos : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            const float t = top (lev::makeCabIR (cab, fs, mic (dynamic, pos, 0.1f)));
            check (t < last - 0.5f, name + ": moving the mic to position " + juce::String (pos, 2) + " does not darken it");
            last = t;
        }
        const float fall = top (lev::makeCabIR (cab, fs, mic (dynamic, 0.0f, 0.1f))) - last;
        check (fall > 5.0f && fall < 16.0f, name + ": cap to edge changes the top by " + juce::String (fall, 1) + " dB");
        edgeFall += fall / (float) numCabs;

        // Backing off: the proximity bass falls away (most for the ribbon), the room comes up, the direct sound stays put.
        for (int type = 0; type < 3; ++type)
        {
            float lastLows = 1000.0f;
            for (float dist : { 0.0f, 0.1f, 0.4f, 0.7f, 1.0f })
            {
                const float l = lows (lev::makeCabIR (cab, fs, mic (type, 0.3f, dist)));
                check (l < lastLows, name + ": mic " + juce::String (type) + " gains bass moving back to " + juce::String (dist, 1));
                lastLows = l;
            }
            bassFall[type] += (lows (lev::makeCabIR (cab, fs, mic (type, 0.3f, 0.1f))) - lastLows) / (float) numCabs;
        }
        const auto close = lev::makeCabIR (cab, fs), far = lev::makeCabIR (cab, fs, mic (dynamic, 0.3f, 1.0f));
        check (tail (far) > tail (close) + 3.0f, name + ": no more room at twelve inches");
        check (std::abs (lagOf (close, far)) <= 1 && std::abs (lagOf (close, lev::makeCabIR (cab, fs, mic (dynamic, 0.3f, 0.5f)))) <= 1,
               name + ": the direct sound moves in time as the mic backs away");
        roomRise += (tail (far) - tail (close)) / (float) numCabs;

        // Microphones: the ribbon is fuller and softer on top, the condenser extended at both ends.
        const auto dyn = lev::makeCabIR (cab, fs), rib = lev::makeCabIR (cab, fs, mic (ribbon, 0.3f, 0.1f)),
                   con = lev::makeCabIR (cab, fs, mic (condenser, 0.3f, 0.1f));
        const auto air = [fs] (const juce::AudioBuffer<float>& ir) { return bandDb (ir, fs, 5000.0, 10000.0) - bandDb (ir, fs, 500.0, 2000.0); };
        check (air (rib) < air (dyn) - 3.0f && lows (rib) > lows (dyn) + 1.5f, name + ": ribbon is not fuller and darker than the dynamic");
        check (air (con) > air (dyn) + 2.0f && lows (con) > lows (dyn) + 0.5f, name + ": condenser is not more extended than the dynamic");

        // Every setup gives a usable response.
        for (int type = 0; type < 3; ++type)
            for (float pos : { 0.0f, 0.5f, 1.0f })
                for (float dist : { 0.0f, 0.5f, 1.0f })
                    for (double rate : { 44100.0, 96000.0 })
                    {
                        const auto ir = lev::makeCabIR (cab, rate, mic (type, pos, dist));
                        bool finite = true;
                        double energy = 0.0;
                        for (int i = 0; i < ir.getNumSamples(); ++i)
                        {
                            finite = finite && std::isfinite (ir.getSample (0, i));
                            energy += (double) ir.getSample (0, i) * ir.getSample (0, i);
                        }
                        check (finite && energy > 1.0e-5 && ir.getMagnitude (0, ir.getNumSamples()) < 4.0f, name + ": bad response for a mic setup");
                    }
    }
    std::cout << "cabinet mics: cap to edge takes " << juce::String (edgeFall, 1) << " dB off the top; twelve inches back takes "
              << juce::String (bassFall[0], 1) << " / " << juce::String (bassFall[1], 1) << " / " << juce::String (bassFall[2], 1)
              << " dB off the lows (dynamic / ribbon / condenser) and brings the room up " << juce::String (roomRise, 1) << " dB" << std::endl;
    check (bassFall[0] > 3.0f && bassFall[1] > bassFall[0] && bassFall[0] > bassFall[2], "proximity effect is not ordered ribbon > dynamic > condenser");

    // Low and high cut: Butterworth, 24 dB an octave, accurate at every sample rate.
    using Cut = lev::CutFilter;
    check (std::abs (Cut::lowCutHz (0.0f) - 20.0f) < 0.01f && std::abs (Cut::lowCutHz (1.0f) - 400.0f) < 0.1f
               && std::abs (Cut::highCutHz (0.0f) - 2000.0f) < 0.1f && std::abs (Cut::highCutHz (1.0f) - 20000.0f) < 1.0f,
           "cut filter ranges are not 20-400 Hz and 2-20 kHz");
    check (! Cut::lowCutOn (0.0f) && Cut::lowCutOn (0.01f) && ! Cut::highCutOn (1.0f) && Cut::highCutOn (0.99f), "cut filters are not off at their ends");
    const auto cutGain = [] (bool highpass, double rate, double corner, double hz)
    {
        Cut f;
        f.set (highpass, rate, corner);
        const int n = (int) (rate * (hz < 100.0 ? 4.0 : 1.0));
        std::vector<float> y ((size_t) n);
        for (int i = 0; i < n; ++i)
            y[(size_t) i] = f.process ((float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
        std::vector<float> settled (y.begin() + n / 2, y.end());
        return db (tone (settled, hz, rate));
    };
    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto at = " at " + juce::String (juce::roundToInt (rate)) + " Hz";
        check (std::abs (cutGain (true, rate, 100.0, 100.0) + 3.01f) < 0.3f, "low cut corner is not -3 dB" + at);
        check (std::abs (cutGain (true, rate, 100.0, 50.0) + 24.1f) < 1.0f, "low cut is not 24 dB an octave" + at);
        check (std::abs (cutGain (true, rate, 100.0, 1000.0)) < 0.1f, "low cut colours the pass band" + at);
        check (std::abs (cutGain (true, rate, 20.0, 20.0) + 3.01f) < 0.3f, "low cut at 20 Hz is off its corner" + at);
        check (std::abs (cutGain (false, rate, 5000.0, 5000.0) + 3.01f) < 0.3f, "high cut corner is not -3 dB" + at);
        const float octave = cutGain (false, rate, 5000.0, 10000.0);
        check (octave < -23.0f && octave > -31.0f, "high cut is not 24 dB an octave" + at);
        check (std::abs (cutGain (false, rate, 5000.0, 500.0)) < 0.1f, "high cut colours the pass band" + at);
    }

    // In the plug-in: the cuts act on the amp's output, an inverted copy of the same cabinet cancels, and the
    // level does not depend on the sample rate.
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    p.setCurrentProgram (0);
    const double e = 82.41;
    std::vector<float> flat, lowCut, highCut;
    const auto reference = run (p, false, fs, 512, 1.5, &flat);
    setParam (p, "cabLoCut", 1.0f);
    run (p, false, fs, 512, 1.5, &lowCut);
    setParam (p, "cabLoCut", 0.0f);
    setParam (p, "cabHiCut", 0.0f);
    run (p, false, fs, 512, 1.5, &highCut);
    setParam (p, "cabHiCut", 1.0f);
    const auto moved = [&] (const std::vector<float>& with, double hz) { return db (toneHann (with, hz, fs) / toneHann (flat, hz, fs)); };
    const float lowFall = moved (lowCut, e), lowKeep = moved (lowCut, e * 18.0);            // 82 Hz, 1.5 kHz
    const float highFall = moved (highCut, e * 49.0), highKeep = moved (highCut, e * 4.0);  // 4 kHz, 330 Hz
    std::cout << "cabinet cuts: low cut at 400 Hz moves 82 Hz by " << juce::String (lowFall, 1) << " dB and 1.5 kHz by " << juce::String (lowKeep, 1)
              << " dB; high cut at 2 kHz moves 4 kHz by " << juce::String (highFall, 1) << " dB and 330 Hz by " << juce::String (highKeep, 1) << " dB" << std::endl;
    check (lowFall < -45.0f && std::abs (lowKeep) < 1.0f, "low cut does not act on the output as expected");
    check (highFall < -22.0f && highFall > -28.0f && std::abs (highKeep) < 1.0f, "high cut does not act on the output as expected");

    setParam (p, "cabB", 0.0f);   // the same cabinet in both slots
    setParam (p, "cabMix", 0.5f);
    const auto doubled = run (p, false);
    setParam (p, "cabPhaseB", 1.0f);
    const auto cancelled = run (p, false);
    check (std::abs (db (doubled.rms / reference.rms)) < 0.1f, "two copies of one cabinet do not blend to the same level");
    check (cancelled.rms < 1.0e-4f * doubled.rms, "an inverted copy of the same cabinet does not cancel");
    setParam (p, "micB", 1.0f);   // a different mic on B no longer cancels
    check (run (p, false).rms > 0.02f * doubled.rms, "a different mic on cabinet B still cancels");

    p.setCurrentProgram (0);
    for (double rate : { 44100.0, 96000.0 })
    {
        const float diff = db (run (p, false, rate).rms / reference.rms);
        std::cout << "level at " << juce::roundToInt (rate) << " Hz against 48 kHz: " << juce::String (diff, 2) << " dB" << std::endl;
        check (std::abs (diff) < 1.0f, "output level depends on the sample rate");
    }

    // A loaded impulse response replaces the built-in cabinet: here a copy of one, saved at another sample rate.
    {
        setParam (p, "cabA", 2.0f);
        const auto builtIn = run (p, false);
        const auto file = writeTestIR (lev::makeCabIR (2, 44100.0), 44100.0);
        check (file.existsAsFile(), "could not write the test impulse response");
        proc.setUserIR (0, file);
        setParam (p, "cabA", (float) LeviathanProcessor::userCabIndex());
        const auto loaded = run (p, false);
        check (proc.cabUsesFile (0) && ! proc.cabUsesFile (1), "a loaded impulse response is not reported for its slot");
        check (std::abs (db (loaded.rms / builtIn.rms)) < 0.5f,
               "a loaded copy of a cabinet plays " + juce::String (db (loaded.rms / builtIn.rms), 2) + " dB away from the built-in one");
        proc.setUserIR (0, {});
        file.deleteFile();
        p.setCurrentProgram (0);
        run (p, false, fs, 512, 0.2);
    }

    // The built-in cabinets follow the mic controls.
    check (! proc.cabUsesFile (0) && ! proc.cabUsesFile (1), "a built-in cabinet reports a loaded impulse response");
    setParam (p, "micPosA", 0.9f);
    check (std::abs (proc.micSetup (0).position - 0.9f) < 1.0e-4f && proc.micSetup (1).type == 0, "mic setup does not follow its parameters");
    p.setCurrentProgram (0);
    check (std::abs (proc.micSetup (0).position - 0.3f) < 1.0e-4f, "choosing a preset does not put the mic back");
}

// A session saved by 0.1.0 has none of the newer parameters: loading it must put them at their defaults.
void oldSessionTests (juce::AudioProcessor& p)
{
    juce::MemoryBlock now;
    p.setCurrentProgram (3);
    p.getStateInformation (now);
    auto xml = juce::AudioProcessor::getXmlFromBinary (now.getData(), (int) now.getSize());
    check (xml != nullptr, "state is not XML");
    if (xml == nullptr)
        return;
    juce::Array<juce::XmlElement*> newer;
    for (auto* e : xml->getChildIterator())
        if (e->hasAttribute ("id") && ! releasedParams().contains (e->getStringAttribute ("id")))
            newer.add (e);
    check (newer.size() > 20, "expected the state to hold the newer parameters");
    for (auto* e : newer)
        xml->removeChildElement (e, true);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    for (auto* id : { "channel", "micA", "micPosB", "cabLoCut", "cabHiCut", "cabPhaseB", "compOn", "delayOn", "eq2" })
        setParam (p, id, 0.37f);
    setParam (p, "gain", 2.0f);
    p.setStateInformation (old.getData(), (int) old.getSize());
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (! releasedParams().contains (rp->getParameterID()))
                check (std::abs (rp->getValue() - rp->getDefaultValue()) < 1.0e-6f, "old session leaves " + rp->getParameterID() + " as it was set");
    check (std::abs (dynamic_cast<LeviathanProcessor&> (p).apvts.getRawParameterValue ("gain")->load() - 7.0f) < 0.01f, "old session does not restore its own parameters");
}

// Read-outs: every control shows the unit it works in, and typing a value in that unit sets it.
void unitTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto text = [&proc] (const char* id, float real)
    {
        auto* param = proc.apvts.getParameter (id);
        return param->getText (param->convertTo0to1 (real), 64);
    };
    auto typed = [&proc] (const char* id, const char* entry)
    {
        auto* param = proc.apvts.getParameter (id);
        return param->getText (param->getValueForText (entry), 64);
    };

    const std::vector<std::tuple<const char*, float, const char*>> shown {
        { "gateDecay", 0.0f, "5.0 ms" },    { "gateDecay", 0.54f, "60.1 ms" },  { "gateDecay", 1.0f, "500 ms" },
        { "delayTime", 0.0f, "20.0 ms" },   { "delayTime", 1.0f, "1.50 s" },
        { "phaserRate", 0.0f, "0.05 Hz" },  { "phaserRate", 1.0f, "8.00 Hz" },  { "chorusRate", 1.0f, "8.00 Hz" },
        { "compAttack", 0.0f, "0.5 ms" },   { "compAttack", 1.0f, "50.0 ms" },  { "reverbPre", 0.1f, "20.0 ms" },
        { "gate", 0.0f, "Off" },            { "gate", 0.3f, "-65.0 dB" },       { "gate", 1.0f, "-30.0 dB" },
        { "amplitude", 0.0f, "-12.0 dB" },  { "amplitude", 0.5f, "0.0 dB" },    { "amplitude", 1.0f, "+12.0 dB" },
        { "odLevel", 0.25f, "0.0 dB" },     { "compLevel", 0.75f, "+6.0 dB" },  { "resA", 1.0f, "+8.0 dB" },
        { "input", 3.0f, "+3.0 dB" },       { "output", -6.0f, "-6.0 dB" },     { "eq3", 0.0f, "0.0 dB" },
        { "cabMix", 0.4f, "40 %" },         { "sag", 0.3f, "30 %" },            { "reverbDecay", 0.5f, "50 %" },
        { "micDistA", 0.5f, "6.0 in" },     { "micPosB", 1.0f, "100 %" },
        { "cabLoCut", 0.0f, "Off" },        { "cabLoCut", 1.0f, "400 Hz" },
        { "cabHiCut", 1.0f, "Off" },        { "cabHiCut", 0.0f, "2.00 kHz" } };
    for (const auto& [id, value, expected] : shown)
        check (text (id, value) == expected, juce::String (id) + " at " + juce::String (value, 2) + " reads \"" + text (id, value)
                                                 + "\", not \"" + expected + "\"");

    const std::vector<std::tuple<const char*, const char*, const char*>> entries {
        { "delayTime", "350 ms", "350 ms" },    { "delayTime", "1.2 s", "1.20 s" },     { "delayTime", "350", "350 ms" },
        { "phaserRate", "2 Hz", "2.00 Hz" },    { "amplitude", "+3 dB", "+3.0 dB" },    { "amplitude", "-4.5", "-4.5 dB" },
        { "gate", "off", "Off" },               { "gate", "-50", "-50.0 dB" },          { "input", "-4.5", "-4.5 dB" },
        { "cabHiCut", "8 kHz", "8.00 kHz" },    { "cabLoCut", "120", "120 Hz" },        { "micDistA", "3 in", "3.0 in" },
        { "cabMix", "25 %", "25 %" } };
    for (const auto& [id, entry, expected] : entries)
        check (typed (id, entry) == expected, juce::String (id) + ": typing \"" + entry + "\" gives \"" + typed (id, entry) + "\"");

    // Every continuous control: no separate label (a host would show the unit twice), and what it shows can be typed back.
    const juce::StringArray units { "%", "dB", "ms", "s", "Hz", "kHz", "in" };
    for (auto* param : p.getParameters())
        if (auto* fp = dynamic_cast<juce::AudioParameterFloat*> (param))
        {
            const auto id = fp->getParameterID();
            const juce::AudioProcessorParameter& base = *fp;   // the text functions are public on the base class only
            check (fp->getLabel().isEmpty(), id + " has a separate unit label");
            const bool dial = fp->range.end > 10.5f && fp->range.end < 11.5f;   // the amp's own 0-11 dials carry no unit
            for (float v : { 0.0f, 0.23f, 0.5f, 0.81f, 1.0f })
            {
                const auto shownText = base.getText (v, 64);
                const auto again = base.getText (base.getValueForText (shownText), 64);
                check (dial || shownText == "Off" || units.contains (shownText.fromLastOccurrenceOf (" ", false, false)),
                       id + " shows \"" + shownText + "\" without a unit");
                check (again == shownText, id + ": \"" + shownText + "\" typed back reads \"" + again + "\"");
            }
        }
}

// The license and the credits built into the plug-in, as the About box shows them.
void legalTests()
{
    const auto license = AmpPanel::legalText (1), credits = AmpPanel::legalText (2);
    check (license.trimStart().startsWith ("GNU AFFERO GENERAL PUBLIC LICENSE") && license.contains ("Version 3, 19 November 2007")
               && license.contains ("END OF TERMS AND CONDITIONS") && license.length() > 30000,
           "the built-in license is not the GNU Affero GPL, version 3");
    check (AmpPanel::legalText (0).isEmpty() && AmpPanel::legalText (3).isEmpty(), "a page with no text of its own has one");

    // What the notes say is inside, and words from each license they point to.
    const char* expected[] = { "THIRD-PARTY NOTICES", "Copyright (C) 2026 Leviathan Audio", "JUCE 8.0.4", "Raw Material Software",
                               "is a registered trademark of Steinberg Media Technologies GmbH", "GNU GENERAL PUBLIC LICENSE",
                               "Neither the name of the Steinberg Media Technologies", "Apple Inc.", "Version 2.0, January 2004",
                               "PreSonus", "libFLAC - Free Lossless Audio Codec library", "Xiph.org Foundation", "Jean-loup Gailly",
                               "PNG Reference Library License version 2", "based in part on the work of the Independent JPEG Group",
                               "LEGAL ISSUES", "HarfBuzz is licensed under", "Grigori Goronzy", "Muhammad Tayyab Akram",
                               "UNICODE LICENSE V3", "SIL OPEN FONT LICENSE Version 1.1", "github.com/juce-framework/JUCE" };
    for (auto* words : expected)
        check (credits.contains (words), juce::String ("the credits do not have \"") + words + "\"");

    // Each license is there under the file name the notes use for it.
    const auto notes = credits.upToFirstOccurrenceOf ("\n____", false, false);
    const char* files[] = { "LICENSES/GPL-3.0.txt", "LICENSES/VST3-SDK-BSD.txt", "LICENSES/Apache-2.0.txt", "LICENSES/FLAC.txt",
                            "LICENSES/Ogg-Vorbis.txt", "LICENSES/zlib.txt", "LICENSES/libpng.txt", "LICENSES/IJG-JPEG.txt",
                            "LICENSES/HarfBuzz.txt", "LICENSES/HarfBuzz-ucd.txt", "LICENSES/Unicode.txt", "Resources/UnifrakturMaguntia-OFL.txt" };
    for (auto* file : files)
        check (notes.contains (file) && credits.contains ("\n\n" + juce::String (file) + "\n\n"),
               juce::String (file) + " is named in the notes and shown under that name: not both");
    check (notes.length() > 2000 && ! notes.contains ("`") && ! notes.contains ("\n#") && ! notes.startsWith ("#"),
           "the notes still carry their markdown marks");
}

// Input calibration: INPUT ends up where the loudest thing played peaks at -12 dBFS going into the amp.
void calibrationTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    p.setCurrentProgram (0);
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);

    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    long n = 0;
    auto playTone = [&] (float left, float right, int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 256; ++i, ++n)
            {
                const float x = (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) n / 48000.0);
                buf.setSample (0, i, left * x);
                buf.setSample (1, i, right * x);
            }
            p.processBlock (buf, midi);
        }
    };
    auto input = [&proc] { return proc.apvts.getRawParameterValue ("input")->load(); };
    using Cal = LeviathanProcessor::Calibration;
    auto calibrate = [&] (float left, float right)
    {
        proc.beginInputCalibration();
        playTone (left, right, 60);
        return proc.finishInputCalibration();
    };

    setParam (p, "input", 0.0f);
    check (calibrate (0.05f, 0.05f) == Cal::done && std::abs (input() - 14.0f) < 0.06f,
           "calibration: a guitar peaking at -26 dBFS sets INPUT to " + juce::String (input(), 2) + " dB, not +14");
    check (! proc.isCalibrating(), "calibration: still listening after it finished");
    playTone (0.05f, 0.05f, 60);
    check (std::abs (db (proc.inputLevel.load()) + 12.0f) < 0.3f,
           "calibration: after it the input meter peaks at " + juce::String (db (proc.inputLevel.load()), 1) + " dBFS, not -12");

    setParam (p, "input", -10.0f);   // where INPUT stood makes no difference
    check (calibrate (0.05f, 0.05f) == Cal::done && std::abs (input() - 14.0f) < 0.06f, "calibration: the old INPUT setting leaks into the new one");
    check (calibrate (0.5f, 0.5f) == Cal::done && std::abs (input() + 6.0f) < 0.06f, "calibration: a hot guitar is not turned down to -12 dBFS");
    check (calibrate (0.05f, 0.0f) == Cal::done && std::abs (input() - 20.0f) < 0.06f,   // mono amp: the two inputs are averaged
           "calibration: one-sided input sets INPUT to " + juce::String (input(), 2) + " dB, not +20");
    setParam (p, "routing", 1.0f);   // stereo: an amp a side, so the louder side counts
    check (calibrate (0.05f, 0.0f) == Cal::done && std::abs (input() - 14.0f) < 0.06f, "calibration: stereo routing does not go by the louder side");
    setParam (p, "routing", 0.0f);

    // Out of reach: INPUT goes as far as it can and the outcome says that this was not enough.
    check (calibrate (0.0045f, 0.0045f) == Cal::tooQuiet && std::abs (input() - 24.0f) < 0.01f,
           "calibration: a guitar at -47 dBFS, 11 dB out of reach, is reported as set (INPUT " + juce::String (input(), 1) + " dB)");
    check (calibrate (0.0165f, 0.0165f) == Cal::done && std::abs (input() - 23.65f) < 0.06f, "calibration: a quiet guitar still within reach is not simply set");

    // Clipping shows on the inputs themselves: a full-scale guitar on one side is only -6 dBFS once the two are
    // averaged for the amp, and must still be reported.
    check (calibrate (1.0f, 1.0f) == Cal::clipping && std::abs (input() + 12.0f) < 0.06f, "calibration: a full-scale input is not reported as such");
    check (calibrate (1.0f, 0.0f) == Cal::clipping && std::abs (input() + 6.0f) < 0.06f,
           "calibration: a full-scale guitar on the left input alone is not reported as clipping");
    check (std::abs (proc.calibrationPeakDb() + 6.02f) < 0.05f && proc.calibrationInputPeakDb() > -0.01f,
           "calibration: heard " + juce::String (proc.calibrationPeakDb(), 2) + " dBFS as the amp gets it and "
           + juce::String (proc.calibrationInputPeakDb(), 2) + " dBFS on the inputs, not -6.02 and 0");
    check (calibrate (0.9f, 0.0f) == Cal::done, "calibration: an input a decibel under full scale is called clipping");

    // Two inputs in opposite polarity cancel on the way to a mono amp and leave it nothing to set INPUT by. At full
    // scale they are clipping all the same, and that is what is said; INPUT stays where it was.
    setParam (p, "input", 3.0f);
    check (calibrate (1.0f, -1.0f) == Cal::clipping && std::abs (input() - 3.0f) < 0.01f,
           "calibration: full-scale inputs that cancel are not reported as clipping, or INPUT moved to " + juce::String (input(), 2) + " dB");
    check (calibrate (0.5f, -0.5f) == Cal::noSignal && std::abs (input() - 3.0f) < 0.01f, "calibration: inputs that cancel under full scale are not reported as no signal");
    setParam (p, "routing", 2.0f);   // Wide is one amp too
    check (calibrate (-1.0f, 1.0f) == Cal::clipping && std::abs (input() - 3.0f) < 0.01f, "calibration: with the routing on Wide, full-scale inputs that cancel are not reported as clipping");
    setParam (p, "routing", 0.0f);

    setParam (p, "input", 3.0f);
    check (calibrate (0.0f, 0.0f) == Cal::noSignal && std::abs (input() - 3.0f) < 0.01f, "calibration: silence changed INPUT");
    check (calibrate (0.002f, 0.002f) == Cal::noSignal && std::abs (input() - 3.0f) < 0.01f, "calibration: hum at -54 dBFS was taken for playing");
    check (proc.finishInputCalibration() == Cal::noSignal && std::abs (input() - 3.0f) < 0.01f, "calibration: finishing without starting did something");
    proc.beginInputCalibration();
    playTone (0.05f, 0.05f, 20);
    proc.cancelInputCalibration();
    check (proc.finishInputCalibration() == Cal::noSignal && std::abs (input() - 3.0f) < 0.01f, "calibration: calling it off still set INPUT");

    setParam (p, "bypass", 1.0f);   // it hears the guitar on standby too
    check (calibrate (0.1f, 0.1f) == Cal::done && std::abs (input() - 8.0f) < 0.06f, "calibration: does not work on standby");
    check (calibrate (0.1f, 0.0f) == Cal::done && std::abs (input() - 14.0f) < 0.06f, "calibration: on standby the inputs are not averaged as the amp would");
    setParam (p, "routing", 1.0f);
    check (calibrate (0.05f, 0.1f) == Cal::done && std::abs (input() - 8.0f) < 0.06f, "calibration: on standby stereo routing does not go by the louder side");
    check (calibrate (0.0f, 1.0f) == Cal::clipping, "calibration: on standby a full-scale right input is not reported as clipping");
    setParam (p, "routing", 0.0f);
    setParam (p, "bypass", 0.0f);
    setParam (p, "input", 0.0f);

    // What the player is told.
    const auto told = [] (Cal outcome, bool running) { return AmpPanel::calibrationNote (outcome, running, "+24.0 dB"); };
    check (told (Cal::done, true) == "INPUT SET TO +24.0 dB", "calibration: a finished calibration reads \"" + told (Cal::done, true) + "\"");
    check (told (Cal::tooQuiet, true).contains ("TOO QUIET") && told (Cal::tooQuiet, true).contains ("INTERFACE UP") && ! told (Cal::tooQuiet, true).contains ("SET TO"),
           "calibration: out of reach reads \"" + told (Cal::tooQuiet, true) + "\"");
    check (told (Cal::clipping, true).contains ("CLIPPING") && told (Cal::clipping, true).contains ("INTERFACE DOWN"),
           "calibration: clipping reads \"" + told (Cal::clipping, true) + "\"");
    check (told (Cal::noSignal, true).startsWith ("NO SIGNAL") && told (Cal::noSignal, false).startsWith ("NO AUDIO"), "calibration: no signal reads wrongly");
}

// A host that reports a tempo, as a DAW does.
struct FixedTempoHost final : juce::AudioPlayHead
{
    explicit FixedTempoHost (double tempo) : bpm (tempo) {}
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setIsPlaying (true);
        return info;
    }
    double bpm;
};

// Plays one short note through the plug-in and returns the time from it to its loudest repeat, in milliseconds.
float echoMs (juce::AudioProcessor& p, double seconds = 1.4)
{
    const double fs = 48000.0;
    const int block = 512, total = (int) (seconds * fs);
    p.prepareToPlay (fs, block);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int pos = 0; pos < total; pos += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const int n = pos + i;
            const float x = n < 1440 ? 0.5f * std::sin (2.0f * juce::MathConstants<float>::pi * 440.0f * (float) n / (float) fs) : 0.0f;
            buf.setSample (0, i, x);
            buf.setSample (1, i, x);
        }
        p.processBlock (buf, midi);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
    }

    const int frame = 96;   // 2 ms
    std::vector<float> env;
    for (size_t i = 0; i + frame <= out.size(); i += frame)
    {
        float e = 0.0f;
        for (int k = 0; k < frame; ++k)
            e += out[i + (size_t) k] * out[i + (size_t) k];
        env.push_back (e);
    }
    const auto first = (size_t) (std::max_element (env.begin(), env.begin() + 60) - env.begin());     // the note itself
    const auto echo = (size_t) (std::max_element (env.begin() + (long) first + 60, env.end()) - env.begin());
    return 2.0f * (float) (echo - first);
}

// Where the metronome's ticks start in a stretch of audio (a tick opens on a zero, so one sample before it sounds).
std::vector<int> tickStarts (const std::vector<float>& x)
{
    std::vector<int> starts;
    int quiet = 100000;
    for (int i = 0; i < (int) x.size(); ++i)
    {
        if (std::abs (x[(size_t) i]) > 1.0e-6f)
        {
            if (quiet > 2400)
                starts.push_back (i - 1);
            quiet = 0;
        }
        else
            ++quiet;
    }
    return starts;
}

void tempoTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);

    // Tap tempo: the average of up to the last four taps; two seconds of nothing starts over.
    {
        lev::TapTempo taps;
        check (juce::exactlyEqual (taps.tap (0.0), 0.0f), "one tap already gives a tempo");
        check (std::abs (taps.tap (500.0) - 120.0f) < 0.01f, "two taps half a second apart are not 120 BPM");
        taps.tap (1020.0);
        check (std::abs (taps.tap (1500.0) - 120.0f) < 0.01f, "uneven taps are not averaged");
        check (juce::exactlyEqual (taps.tap (5000.0), 0.0f), "a long pause does not start a new count");
        check (std::abs (taps.tap (5400.0) - 150.0f) < 0.01f, "taps after a pause: wrong tempo");

        lev::TapTempo recent;
        for (double t : { 0.0, 1000.0, 2000.0, 2500.0, 3000.0 })
            recent.tap (t);
        check (std::abs (recent.tap (3500.0) - 120.0f) < 0.01f, "tap tempo does not go by the last four taps");

        lev::TapTempo fast, slow;
        fast.tap (0.0);
        slow.tap (0.0);
        check (juce::exactlyEqual (fast.tap (100.0), lev::TapTempo::maxBpm), "fast taps are not held to the top tempo");
        check (juce::exactlyEqual (slow.tap (1900.0), lev::TapTempo::minBpm), "slow taps are not held to the bottom tempo");
    }

    // Metronome: every tick starts on the first sample at or after its beat, whatever the block size, without drift.
    for (const auto& c : { std::pair<double, float> { 48000.0, 120.0f }, { 44100.0, 93.0f }, { 96000.0, 217.5f } })
    {
        const double fs = c.first, beat = fs * 60.0 / (double) c.second;
        const int total = (int) (beat * 40.5);
        std::vector<float> whole ((size_t) total, 0.0f), pieces ((size_t) total, 0.0f);
        lev::Metronome a, b;
        a.prepare (fs);
        b.prepare (fs);
        float* channel = whole.data();
        const int ticks = a.process (&channel, 1, total, c.second);
        for (int pos = 0, n = 0; pos < total; pos += n)
        {
            n = juce::jmin (37 + (pos % 613), total - pos);
            channel = pieces.data() + pos;
            b.process (&channel, 1, n, c.second);
        }
        check (whole == pieces, "metronome output depends on the block size");

        const auto starts = tickStarts (whole);
        check (ticks == 41 && (int) starts.size() == 41, "metronome: " + juce::String ((int) starts.size()) + " ticks in 40.5 beats");
        bool onTime = true;
        for (size_t k = 0; k < starts.size(); ++k)
            onTime = onTime && starts[k] == (int) std::ceil ((double) k * beat - 1.0e-6);
        check (onTime, "metronome ticks are off the beat at " + juce::String (c.second, 1) + " BPM");

        float peak = 0.0f;
        for (float v : whole)
            peak = juce::jmax (peak, std::abs (v));
        check (peak > 0.6f * lev::Metronome::level && peak <= lev::Metronome::level, "metronome tick level is " + juce::String (peak, 3));
        check (juce::exactlyEqual (whole[(size_t) (0.05 * fs)], 0.0f), "a metronome tick lasts longer than 40 ms");
    }

    // A change of tempo moves the tick that is already on its way. From 40 to 300 BPM a tenth of a second after a
    // tick: 14/15 of the beat are left, which at 300 BPM is 8960 samples and not the 67200 left of the old beat.
    {
        lev::Metronome m;
        m.prepare (48000.0);
        std::vector<float> out (60000, 0.0f);
        float* channel = out.data();
        m.process (&channel, 1, 4800, 40.0f);
        channel = out.data() + 4800;
        m.process (&channel, 1, (int) out.size() - 4800, 300.0f);
        const auto starts = tickStarts (out);
        check (starts.size() >= 4 && starts[0] == 0 && std::abs (starts[1] - (4800 + 8960)) <= 1,
               "metronome: after a change from 40 to 300 BPM the next tick comes at sample "
               + juce::String (starts.size() > 1 ? starts[1] : -1) + ", not 13760");
        check (starts.size() >= 4 && starts[2] - starts[1] == 9600 && starts[3] - starts[2] == 9600,
               "metronome: the ticks after a change of tempo are not a beat apart at the new tempo");
    }

    // The plug-in's own tempo: limits, taps, saved with the session, left alone by presets.
    check (! proc.tempoFromHost(), "a tempo is reported from a host that is not there");
    proc.setTempo (500.0f);
    check (juce::exactlyEqual (proc.getTempo(), 300.0f), "tempo is not held to 300");
    proc.setTempo (10.0f);
    check (juce::exactlyEqual (proc.getTempo(), 40.0f), "tempo is not held to 40");
    proc.setTempo (std::numeric_limits<float>::quiet_NaN());
    check (juce::exactlyEqual (proc.getTempo(), 40.0f), "a tempo that is no number is taken: the tempo now reads " + juce::String (proc.getTempo(), 1));
    for (double t : { 10000.0, 10400.0, 10800.0, 11200.0 })
        proc.tapTempo (t);
    check (std::abs (proc.getTempo() - 150.0f) < 0.01f, "tapping the plug-in: tempo is " + juce::String (proc.getTempo(), 2));

    proc.setTempo (87.5f);
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    proc.setTempo (140.0f);
    p.setCurrentProgram (5);
    check (juce::exactlyEqual (proc.getTempo(), 140.0f), "a preset changed the tempo");
    p.setStateInformation (saved.getData(), (int) saved.getSize());
    check (juce::exactlyEqual (proc.getTempo(), 87.5f), "the tempo is not saved with the session");
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
        xml->removeAttribute ("tempo");
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        p.setStateInformation (old.getData(), (int) old.getSize());
        check (juce::exactlyEqual (proc.getTempo(), 120.0f), "a session without a tempo does not get 120");
    }

    // The delay's note values follow the plug-in's tempo, and the host's as soon as it gives one.
    p.setCurrentProgram (0);
    for (auto* id : { "gateOn", "compOn", "punish", "phaserOn", "eqOn", "chorusOn", "reverbOn" })
        setParam (p, id, 0.0f);
    setParam (p, "delayOn", 1.0f);      setParam (p, "delaySync", 1.0f);    // quarter notes
    setParam (p, "delayMix", 1.0f);     setParam (p, "delayFb", 0.0f);      setParam (p, "delayMode", 0.0f);
    proc.setTempo (100.0f);
    const float own = echoMs (p);
    check (std::abs (own - 600.0f) < 12.0f, "quarter-note delay at the plug-in's 100 BPM repeats after " + juce::String (own, 0) + " ms");
    setParam (p, "delaySync", 3.0f);    // eighth notes
    const float eighth = echoMs (p);
    check (std::abs (eighth - 300.0f) < 12.0f, "eighth-note delay at 100 BPM repeats after " + juce::String (eighth, 0) + " ms");
    setParam (p, "delaySync", 1.0f);

    FixedTempoHost host (150.0);
    p.setPlayHead (&host);
    const float hosted = echoMs (p);
    check (proc.tempoFromHost() && juce::exactlyEqual (proc.getTempo(), 150.0f), "the host's tempo is not taken");
    check (std::abs (hosted - 400.0f) < 12.0f, "quarter-note delay at the host's 150 BPM repeats after " + juce::String (hosted, 0) + " ms");
    proc.setTempo (200.0f);
    proc.tapTempo (20000.0);
    proc.tapTempo (20250.0);
    check (juce::exactlyEqual (proc.getTempo(), 150.0f), "the plug-in's tempo overrides the host's");

    // The slowest tempo a host can give is followed too: a quarter note at 20 BPM is three seconds.
    FixedTempoHost slowHost (20.0);
    p.setPlayHead (&slowHost);
    const float slowest = echoMs (p, 3.7);
    check (std::abs (slowest - 3000.0f) < 12.0f, "quarter-note delay at a host's 20 BPM repeats after " + juce::String (slowest, 0) + " ms, not 3000");
    p.setPlayHead (nullptr);
    run (p, false, 48000.0, 512, 0.1);
    check (! proc.tempoFromHost() && juce::exactlyEqual (proc.getTempo(), 240.0f), "without a host tempo the plug-in's own is not used");
    std::cout << "tempo: quarter-note delay repeats after " << juce::roundToInt (own) << " ms at the plug-in's 100 BPM and "
              << juce::roundToInt (hosted) << " ms at a host's 150 BPM" << std::endl;

    // The click in the plug-in: on the beat from the moment it is switched on, also in standby, and gone when off.
    {
        const int block = 512;
        proc.setTempo (120.0f);
        p.setCurrentProgram (0);
        setParam (p, "bypass", 1.0f);
        p.prepareToPlay (48000.0, block);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        std::vector<float> out;
        auto play = [&] (int blocks)
        {
            for (int b = 0; b < blocks; ++b)
            {
                buf.clear();
                p.processBlock (buf, midi);
                out.insert (out.end(), buf.getReadPointer (1), buf.getReadPointer (1) + block);
            }
        };
        play (10);
        check (tickStarts (out).empty(), "the metronome sounds without being switched on");

        const auto beatsBefore = proc.beats.load();
        proc.clickOn = true;
        const int onAt = (int) out.size();
        play (150);   // 1.6 s: ticks at 0, 0.5, 1.0 and 1.5 s
        auto starts = tickStarts (out);
        check (starts.size() == 4 && starts[0] == onAt && starts[1] == onAt + 24000 && starts[3] == onAt + 72000,
               "the click in the plug-in is off the beat");
        check (proc.beats.load() - beatsBefore == 4, "the beat counter does not follow the click");

        // Tapping a tempo lines the click up with the taps: the next tick falls one beat after the last tap.
        proc.tapTempo (30000.0);
        proc.tapTempo (30400.0);   // 150 BPM: a beat is 19200 samples
        const int tappedAt = (int) out.size();
        play (90);
        starts = tickStarts (out);
        check (starts.size() >= 6 && starts[4] == tappedAt + 19200 && starts[5] == tappedAt + 38400, "tapping does not line the click up with the taps");

        proc.clickOn = false;
        const int offAt = (int) out.size();
        play (100);
        bool silent = true;
        for (size_t i = (size_t) offAt + 1920; i < out.size(); ++i)
            silent = silent && juce::exactlyEqual (out[i], 0.0f);
        check (silent, "the metronome keeps sounding after it is switched off");
        setParam (p, "bypass", 0.0f);

        // With the amp running the click rides on top of the output.
        proc.clickOn = true;
        const auto before = proc.beats.load();
        run (p, false, 48000.0, 512, 1.0);
        check (proc.beats.load() - before >= 2, "no click while the amp is playing");
        proc.clickOn = false;
        check (! proc.clickAvailable(), "the click is offered outside the standalone app");
    }
    proc.setTempo (120.0f);
    p.setCurrentProgram (0);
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

    // A preset is found by the name it is listed under, also one this plug-in would have spelled differently
    // (a file put in the folder by hand): "Riff #2" must not be taken for "Riff 2".
    const auto channel = [&proc] { return (int) proc.apvts.getRawParameterValue ("channel")->load(); };
    setParam (p, "channel", 1.0f);
    check (proc.saveUserPreset ("Riff 2"), "user preset: saving Riff 2 failed");
    setParam (p, "channel", 2.0f);
    check (proc.saveUserPreset ("Riff by hand"), "user preset: saving a second preset failed");
    check (dir.getChildFile ("Riff by hand.levpreset").moveFileTo (dir.getChildFile ("Riff #2.levpreset")), "user preset: could not rename the test file");
    check (LeviathanProcessor::getUserPresetNames().contains ("Riff #2") && LeviathanProcessor::getUserPresetNames().contains ("Riff 2"),
           "user preset: a file named by hand is not listed under its name");
    setParam (p, "channel", 0.0f);
    check (proc.loadUserPreset ("Riff #2") && channel() == 2, "user preset: choosing Riff #2 loaded another preset");
    check (proc.getCurrentUserPreset() == "Riff #2", "user preset: Riff #2 is current as " + proc.getCurrentUserPreset());
    check (proc.loadUserPreset ("Riff 2") && channel() == 1, "user preset: Riff 2 did not load");
    check (proc.deleteUserPreset ("Riff #2"), "user preset: deleting Riff #2 failed");
    check (dir.getChildFile ("Riff 2.levpreset").existsAsFile() && ! dir.getChildFile ("Riff #2.levpreset").existsAsFile(),
           "user preset: deleting Riff #2 removed another preset");
    check (proc.deleteUserPreset ("Riff 2") && LeviathanProcessor::getUserPresetNames().isEmpty(), "user preset: deleting Riff 2 failed");

    // A new name that only becomes an existing preset's once the characters a file name cannot hold are taken out
    // of it must not write over that preset: "Riff #2" typed with "Riff 2" there is saved beside it.
    setParam (p, "channel", 1.0f);
    check (proc.saveUserPreset ("Riff 2"), "user preset: saving Riff 2 again failed");
    setParam (p, "channel", 2.0f);
    check (proc.saveUserPreset ("Riff #2"), "user preset: saving Riff #2 beside Riff 2 failed");
    const auto beside = proc.getCurrentUserPreset();
    check (LeviathanProcessor::getUserPresetNames().size() == 2 && beside != "Riff 2",
           "user preset: Riff #2 was saved over Riff 2 (now listed: " + LeviathanProcessor::getUserPresetNames().joinIntoString (", ") + ")");
    setParam (p, "channel", 0.0f);
    check (proc.loadUserPreset ("Riff 2") && channel() == 1, "user preset: Riff 2 now holds what was saved as Riff #2");
    check (proc.loadUserPreset (beside) && channel() == 2, "user preset: what was saved as Riff #2 is not under " + beside);

    // The name of a preset that is there, in whatever case, is that preset: it is replaced, as the dialog says.
    setParam (p, "channel", 0.0f);
    check (proc.saveUserPreset ("riff 2") && LeviathanProcessor::getUserPresetNames().size() == 2, "user preset: riff 2 was not saved over Riff 2");
    check (proc.getCurrentUserPreset() == "Riff 2", "user preset: after saving over Riff 2 the current preset is " + proc.getCurrentUserPreset());
    setParam (p, "channel", 2.0f);
    check (proc.loadUserPreset ("Riff 2") && channel() == 0, "user preset: saving under an existing name did not replace it");
    for (const auto& each : LeviathanProcessor::getUserPresetNames())
        proc.deleteUserPreset (each);
    check (LeviathanProcessor::getUserPresetNames().isEmpty(), "user preset: could not clear up after the name tests");

    // On a disk that tells "Echo" from "echo" (not the usual Mac one) both can be there, put in by hand. Each is
    // then chosen by its own name: the spelling as given comes first, the match in any case only after it.
    setParam (p, "channel", 1.0f);
    check (proc.saveUserPreset ("Echo"), "user preset: saving Echo failed");
    setParam (p, "channel", 2.0f);
    check (proc.saveUserPreset ("Other"), "user preset: saving Other failed");
    dir.getChildFile ("Other.levpreset").moveFileTo (dir.getChildFile ("echo.levpreset"));
    if (LeviathanProcessor::getUserPresetNames().size() == 2)   // the disk keeps the two apart
    {
        setParam (p, "channel", 0.0f);
        check (proc.loadUserPreset ("echo") && channel() == 2 && proc.getCurrentUserPreset() == "echo",
               "user preset: with Echo and echo both there, choosing echo loaded " + proc.getCurrentUserPreset());
        check (proc.loadUserPreset ("Echo") && channel() == 1 && proc.getCurrentUserPreset() == "Echo",
               "user preset: with Echo and echo both there, choosing Echo loaded " + proc.getCurrentUserPreset());
        check (proc.deleteUserPreset ("echo") && dir.getChildFile ("Echo.levpreset").existsAsFile() && ! dir.getChildFile ("echo.levpreset").existsAsFile(),
               "user preset: deleting echo removed Echo");
    }
    for (const auto& each : LeviathanProcessor::getUserPresetNames())
        proc.deleteUserPreset (each);
    check (dir.findChildFiles (juce::File::findFiles, false, "*.levpreset").isEmpty(), "user preset: could not clear up after the case tests");

    // A name with nothing in it that can go into a file name is turned down, not saved as a file that cannot be loaded.
    for (auto* unusable : { "???", "  ", "", "/:*", "..." })
        check (! proc.saveUserPreset (unusable), "user preset: saved under the unusable name '" + juce::String (unusable) + "'");
    check (dir.findChildFiles (juce::File::findFiles, false, "*").isEmpty(), "user preset: an unusable name left a file behind");
    setParam (p, "transpose", 12.0f);
    dir.deleteRecursively();
}

// "nan" where a number belongs. It parses as a number and no range limit takes it out again, so it would go on into
// the filters and from there into the sound. Typed text, a preset file and a session all have to turn it away.
void nonNumberTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    p.setCurrentProgram (0);
    const auto real = [&proc] (const char* id)
    {
        auto* rp = proc.apvts.getParameter (id);
        return rp->convertFrom0to1 (rp->getValue());
    };
    const auto byDefault = [&proc] (const char* id)
    {
        auto* rp = proc.apvts.getParameter (id);
        return rp->convertFrom0to1 (rp->getDefaultValue());
    };
    const auto allInRange = [&p, &proc]
    {
        juce::StringArray bad;
        for (auto* param : p.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
                if (! (rp->getValue() >= 0.0f && rp->getValue() <= 1.0f) || ! std::isfinite (proc.apvts.getRawParameterValue (rp->getParameterID())->load()))
                    bad.add (rp->getParameterID());
        return bad.joinIntoString (", ");
    };
    const auto soundIsSound = [&p]
    {
        const auto r = run (p, false);
        return std::isfinite (r.peak) && std::isfinite (r.rms) && r.rms > 0.001f && std::isfinite (p.getTailLengthSeconds());
    };

    // Typed into a host's text field or the plug-in's own.
    juce::StringArray leaky;
    for (auto* param : p.getParameters())
        for (auto* text : { "nan", "NaN", "-nan", "nan dB", "inf", "-inf", "1e999", "", "abc" })
        {
            const float v = param->getValueForText (text);
            if (! (v >= 0.0f && v <= 1.0f))
                leaky.addIfNotAlreadyThere (dynamic_cast<juce::RangedAudioParameter*> (param)->getParameterID());
        }
    check (leaky.isEmpty(), "typed text that is no number gives no usable value for: " + leaky.joinIntoString (", "));
    const auto typed = [&proc] (const char* id, const char* text)
    {
        auto* rp = proc.apvts.getParameter (id);
        return rp->convertFrom0to1 (rp->getValueForText (text));
    };
    for (auto* id : { "gain", "eq3", "input", "delayTime", "cabHiCut" })
        check (std::abs (typed (id, "nan") - byDefault (id)) < 0.011f,
               juce::String ("\"nan\" typed for ") + id + " gives " + juce::String (typed (id, "nan"), 3) + ", not its default");
    check (std::abs (typed ("gain", "7.5") - 7.5f) < 0.011f && std::abs (typed ("eq3", "-6 dB") + 6.0f) < 0.06f
           && std::abs (typed ("input", "+3") - 3.0f) < 0.06f, "numbers typed for a parameter are no longer taken");

    // A preset file from somewhere else.
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-preset-test");
    dir.deleteRecursively();
    LeviathanProcessor::setUserPresetDir (dir);
    setParam (p, "gain", 3.0f);
    setParam (p, "eq3", -6.0f);
    setParam (p, "eqOn", 1.0f);
    setParam (p, "bass", 2.0f);
    setParam (p, "mid", 9.0f);
    setParam (p, "treble", 1.0f);
    check (proc.saveUserPreset ("Poisoned"), "could not save the preset to spoil");
    const auto presetFile = dir.getChildFile ("Poisoned.levpreset");
    if (auto xml = juce::parseXML (presetFile))
    {
        for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
        {
            const auto id = e->getStringAttribute ("id");
            if (id == "gain" || id == "eq3") e->setAttribute ("value", "nan");
            if (id == "treble")              e->setAttribute ("value", "inf");
            if (id == "mid")                 e->removeAttribute ("value");   // no number at all
        }
        check (xml->writeTo (presetFile), "could not write the spoiled preset");
    }
    p.setCurrentProgram (5);
    check (proc.loadUserPreset ("Poisoned"), "a preset with values that are no numbers is not loaded at all");
    check (allInRange().isEmpty(), "a preset file's \"nan\" reaches: " + allInRange());
    for (auto* id : { "gain", "eq3", "treble", "mid" })
        check (std::abs (real (id) - byDefault (id)) < 0.011f,
               juce::String ("a preset value that is no number leaves ") + id + " at " + juce::String (real (id), 3) + ", not at its default");
    check (std::abs (real ("bass") - 2.0f) < 0.011f && real ("eqOn") > 0.5f, "the good values of a preset with a bad one are not taken");
    check (soundIsSound(), "after a preset with values that are no numbers the sound is no longer sound");
    dir.deleteRecursively();

    // A session. The same parameters in a session with nothing wrong give what to compare the rest with.
    p.setCurrentProgram (3);
    setParam (p, "eqOn", 1.0f);
    setParam (p, "delayOn", 1.0f);
    setParam (p, "delaySync", 2.0f);   // the delay takes its time from the tempo
    proc.setTempo (97.0f);
    juce::MemoryBlock good, bad;
    p.getStateInformation (good);
    std::vector<float> wanted;
    for (auto* param : p.getParameters())
        wanted.push_back (param->getValue());
    const juce::StringArray spoiled { "gain", "eq3", "delayTime", "tube", "punish", "input", "micPosA" };
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), (int) good.getSize()))
    {
        int found = 0;
        for (auto* e : xml->getChildIterator())
            if (spoiled.contains (e->getStringAttribute ("id")))
            {
                e->setAttribute ("value", "nan");
                ++found;
            }
        check (found == spoiled.size(), "test set-up: the session does not hold the parameters to spoil");
        xml->setAttribute ("tempo", "nan");
        juce::AudioProcessor::copyXmlToBinary (*xml, bad);
    }
    p.setCurrentProgram (0);
    proc.setTempo (111.0f);

    // While the session is restored, every value a parameter is given is watched: the audio thread may read any of
    // them. Put right only after the restore, a non-number was there to be read in between.
    struct Watch final : juce::AudioProcessorParameter::Listener
    {
        explicit Watch (LeviathanProcessor& owner) : proc (owner) {}
        void parameterValueChanged (int index, float value) override
        {
            ++changes;
            auto* rp = dynamic_cast<juce::RangedAudioParameter*> (proc.getParameters()[index]);
            if (! (value >= 0.0f && value <= 1.0f) || ! std::isfinite (proc.apvts.getRawParameterValue (rp->getParameterID())->load()))
                seen.addIfNotAlreadyThere (rp->getParameterID());
        }
        void parameterGestureChanged (int, bool) override {}
        LeviathanProcessor& proc;
        juce::StringArray seen;
        int changes = 0;
    };
    Watch watch (proc);
    for (auto* param : p.getParameters())
        param->addListener (&watch);
    p.setStateInformation (bad.getData(), (int) bad.getSize());
    for (auto* param : p.getParameters())
        param->removeListener (&watch);
    check (watch.changes > 10, "test set-up: restoring a session changed only " + juce::String (watch.changes) + " parameters");
    check (watch.seen.isEmpty(), "while a session is restored, its \"nan\" is there to be read for: " + watch.seen.joinIntoString (", "));
    check (allInRange().isEmpty(), "a session's \"nan\" reaches: " + allInRange());
    check (juce::exactlyEqual (proc.getTempo(), 111.0f), "a session's tempo that is no number changes the tempo to " + juce::String (proc.getTempo(), 1));
    for (int i = 0; i < p.getParameters().size(); ++i)
    {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p.getParameters()[i]);
        const float expected = spoiled.contains (rp->getParameterID()) ? rp->getDefaultValue() : wanted[(size_t) i];
        check (std::abs (rp->getValue() - expected) < 1.0e-5f,
               "a session with values that are no numbers: " + rp->getParameterID() + " is at " + juce::String (rp->getValue(), 4)
               + ", not at " + juce::String (expected, 4));
    }
    check (soundIsSound(), "after a session with values that are no numbers the sound is no longer sound");

    proc.setTempo (120.0f);
    p.setCurrentProgram (0);
}

// A fresh plug-in with nothing but the amp and cabinet A in the way.
std::unique_ptr<juce::AudioProcessor> freshAmp (bool offline, float micPosition, double fs, int block, bool irBypass = false)
{
    std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
    q->setRateAndBufferSizeDetails (fs, block);
    q->setNonRealtime (offline);
    setParam (*q, "gateOn", 0.0f);
    setParam (*q, "cabMix", 0.0f);
    setParam (*q, "micPosA", micPosition);
    setParam (*q, "irBypass", irBypass ? 1.0f : 0.0f);
    q->prepareToPlay (fs, block);
    return q;
}

// The loudest sample, in dBFS, that the plug-in puts out over some seconds with nothing coming in.
float idlePeakDb (juce::AudioProcessor& p, double seconds, int block = 256)
{
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int b = 0; b < (int) (seconds * p.getSampleRate() / block); ++b)
    {
        buf.clear();
        p.processBlock (buf, midi);
        peak = juce::jmax (peak, buf.getMagnitude (0, block));
    }
    return db (peak);
}

// With nothing played, nothing comes out, from the first sample on. Left as prepare() leaves them, the valve
// stages start a long way from their operating point: 0.1.0 put out a thump of about -6 dBFS whenever audio
// started, which a long reverb then held for seconds.
void startupTests()
{
    const float osRate = 192000.0f;

    // The amp by itself: every channel and power tube, Mod on and off, the suppressor open and shut.
    {
        float loudest = 0.0f, moving = 0.0f, unsettled = 0.0f;
        for (int channel = 0; channel < 3; ++channel)
            for (int tube = 0; tube < 3; ++tube)
                for (int mod = 0; mod < 2; ++mod)
                    for (int power = 0; power < 2; ++power)
                        for (float gate : { 0.0f, 1.0f })
                        {
                            lev::AmpParams p;
                            p.channel = channel;  p.tube = tube;  p.mod = mod == 1;  p.powerAmp = power == 1;
                            p.gain = 0.9f;  p.bass = 0.9f;  p.master = 0.9f;  p.depth = 0.9f;  p.bias = 0.2f;  p.sag = 0.9f;

                            lev::AmpCore core, cold;
                            core.prepare (osRate);
                            core.update (p);
                            core.settle (0.0f, gate);
                            core.update (p);
                            cold.prepare (osRate);
                            cold.update (p);

                            float lo = 1.0e9f, hi = -1.0e9f;
                            for (int i = 0; i < 19200; ++i)
                            {
                                const float y = core.process (0.0f, gate);
                                lo = juce::jmin (lo, y);
                                hi = juce::jmax (hi, y);
                                unsettled = juce::jmax (unsettled, std::abs (cold.process (0.0f, gate)));
                            }
                            // Without the power amp, the last valve of the Lead channel leaves its bias on the
                            // output while the suppressor is open: steady, but not nothing.
                            if (power == 1)
                                loudest = juce::jmax (loudest, std::abs (lo), std::abs (hi));
                            moving = juce::jmax (moving, hi - lo);
                        }
        check (loudest < 1.0e-6f, "the amp brought to rest is not silent: " + juce::String (db (loudest), 1) + " dBFS");
        check (moving < 1.0e-6f, "the amp brought to rest still moves: " + juce::String (db (moving), 1) + " dBFS");
        check (unsettled > 0.1f, "the amp is at rest even without settling (" + juce::String (db (unsettled), 1)
                                 + " dBFS): this test no longer shows that settling works");
    }

    // The amp behind a pedal that leaves something at rest: the input capacitor takes that up too.
    {
        lev::AmpParams p;
        lev::AmpCore core;
        core.prepare (osRate);
        core.update (p);
        core.settle (0.01f, 1.0f);
        core.update (p);
        float loudest = 0.0f;
        for (int i = 0; i < 19200; ++i)
            loudest = juce::jmax (loudest, std::abs (core.process (0.01f, 1.0f)));
        check (loudest < 1.0e-6f, "the amp does not come to rest behind a pedal with an offset: " + juce::String (db (loudest), 1) + " dBFS");
    }

    // The overdrive: every voice stays where settling leaves it, and only the Chainsaw leaves anything.
    for (int voice = 0; voice < 4; ++voice)
    {
        lev::Overdrive::Params op;
        op.voice = voice;  op.drive = 0.8f;  op.level = 0.8f;  op.boost = true;  op.low = true;
        lev::Overdrive pedal;
        pedal.prepare (osRate);
        pedal.update (op);
        const float rest = pedal.settle();
        pedal.update (op);
        float apart = 0.0f;
        for (int i = 0; i < 19200; ++i)
            apart = juce::jmax (apart, std::abs (pedal.process (0.0f) - rest));
        check (apart < 1.0e-7f, "overdrive voice " + juce::String (voice) + " still moves after settling: " + juce::String (db (apart), 1) + " dBFS");
        check (voice == lev::Overdrive::chainsaw ? std::abs (rest) > 0.0f && std::abs (rest) < 0.01f : juce::exactlyEqual (rest, 0.0f),
               "overdrive voice " + juce::String (voice) + " rests at " + juce::String (rest, 6));
    }

    // The phaser behind such a pedal: settled, it hands the level on steadily; left alone it would swing first.
    {
        lev::Phaser::Params pp;
        pp.stages = 8;  pp.feedback = 0.8f;  pp.mix = 1.0f;  pp.depth = 0.9f;  pp.rateHz = 0.5f;
        const float in = 0.001f;
        lev::Phaser settled, cold;
        settled.prepare (osRate);
        cold.prepare (osRate);
        const float rest = settled.settle (in, pp);
        float apart = 0.0f, swing = 0.0f;
        for (int i = 0; i < 19200; ++i)
        {
            apart = juce::jmax (apart, std::abs (settled.process (in, pp) - rest));
            swing = juce::jmax (swing, std::abs (cold.process (in, pp) - rest));
        }
        check (apart < 0.01f * in, "the phaser moves after settling: " + juce::String (apart / in, 4) + " of the level it was given");
        check (swing > 0.5f * in, "the phaser is steady even without settling (" + juce::String (swing / in, 3)
                                  + "): this test no longer shows that settling works");
        lev::Phaser empty;
        empty.prepare (osRate);
        check (juce::exactlyEqual (empty.settle (0.0f, pp), 0.0f) && juce::exactlyEqual (empty.process (0.0f, pp), 0.0f),
               "a phaser with nothing coming in does not stay silent");
    }

    // The low filters keep their footing at any rate the amp can run at. In single precision they hummed at
    // rest once the Lead channel's bias passed through them (-66 dBFS at 4x of 48 kHz, -41 dBFS at 8x of
    // 96 kHz), and at 8x of 192 kHz the output ran away. Here the amp is not settled first: it has to find its
    // rest by itself and stay there, and come back to it after a note.
    for (float rate : { 192000.0f, 768000.0f, 1536000.0f })
    {
        float late = 0.0f, afterNote = 0.0f;
        bool finite = true;
        for (int setting = 0; setting < 6; ++setting)
        {
            lev::AmpParams p;
            p.tube = setting % 3;
            p.bass = setting < 3 ? 1.0f : 0.1f;  p.depth = setting < 3 ? 1.0f : 0.3f;
            p.master = 0.9f;  p.gain = 0.8f;  p.sag = setting % 2 == 0 ? 1.0f : 0.2f;  p.feedback = 0.2f * (float) setting;
            lev::AmpCore core;
            core.prepare (rate);
            core.update (p);
            const int second = (int) rate;
            for (int i = 0; i < 4 * second; ++i)
            {
                const float y = core.process (0.0f, 1.0f);
                finite = finite && std::isfinite (y);
                if (i >= 3 * second) late = juce::jmax (late, std::abs (y));
            }
            for (int i = 0; i < 4 * second; ++i)                      // a low E for half a second, then nothing
            {
                const float x = i < second / 2 ? 0.3f * std::sin (2.0f * juce::MathConstants<float>::pi * 82.41f * (float) i / rate) : 0.0f;
                const float y = core.process (x, 1.0f);
                finite = finite && std::isfinite (y);
                if (i >= 3 * second) afterNote = juce::jmax (afterNote, std::abs (y));
            }
        }
        check (finite, "the amp's output is not finite at " + juce::String (rate / 1000.0f, 0) + " kHz");
        check (late < 1.0e-7f, "the amp does not come to rest at " + juce::String (rate / 1000.0f, 0) + " kHz: "
                               + juce::String (db (late), 1) + " dBFS three seconds after starting");
        check (afterNote < 1.0e-7f, "the amp does not come back to rest at " + juce::String (rate / 1000.0f, 0) + " kHz: "
                                    + juce::String (db (afterNote), 1) + " dBFS two and a half seconds after a note");
    }

    // The whole plug-in. Every factory preset, across the oversampling factors and sample rates.
    std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
    const auto start = [&q] (double fs)
    {
        q->setRateAndBufferSizeDetails (fs, 256);
        q->prepareToPlay (fs, 256);
    };
    {
        float worst = -200.0f;
        juce::String where;
        for (int program = 0; program < q->getNumPrograms(); ++program)
            for (int pass = 0; pass < 2; ++pass)
            {
                q->setCurrentProgram (program);
                setParam (*q, "os", (float) ((program + 2 * pass) % 4));
                setParam (*q, "gateOn", pass == 0 ? 1.0f : 0.0f);
                start ((program + pass) % 3 == 0 ? 44100.0 : ((program + pass) % 3 == 1 ? 48000.0 : 96000.0));
                const float peak = idlePeakDb (*q, 0.5);
                if (peak > worst) { worst = peak; where = q->getProgramName (program) + (pass == 0 ? "" : ", suppressor off"); }
            }
        check (worst < -120.0f, "audio starts with a thump: " + juce::String (worst, 1) + " dBFS in " + where);
    }

    // Stereo routing runs two amps, IR BYPASS has no cabinet to soften anything, and the preamp by itself.
    q->setCurrentProgram (0);
    setParam (*q, "os", 2.0f);
    setParam (*q, "gateOn", 1.0f);
    for (auto* id : { "routing", "irBypass", "poweramp" })
    {
        q->setCurrentProgram (0);
        setParam (*q, id, juce::String (id) == "poweramp" ? 0.0f : 1.0f);
        start (48000.0);
        const float peak = idlePeakDb (*q, 0.5);
        check (peak < -120.0f, "audio starts with a thump with " + juce::String (id) + " switched: " + juce::String (peak, 1) + " dBFS");
    }

    // The Chainsaw in front of the amp leaves a trace at rest, and the phaser behind it hands that on.
    for (int withPhaser = 0; withPhaser < 2; ++withPhaser)
    {
        q->setCurrentProgram (0);
        setParam (*q, "gateOn", 0.0f);
        setParam (*q, "punish", 1.0f);
        setParam (*q, "odVoice", 2.0f);
        setParam (*q, "odLevel", 1.0f);
        setParam (*q, "boost", 1.0f);
        setParam (*q, "phaserOn", (float) withPhaser);
        setParam (*q, "phaserPos", 0.0f);
        setParam (*q, "phaserFb", 0.9f);
        start (48000.0);
        const float peak = idlePeakDb (*q, 0.5);
        check (peak < -100.0f, juce::String ("audio starts with a thump with the Chainsaw on") + (withPhaser == 1 ? " into the phaser: " : ": ")
                               + juce::String (peak, 1) + " dBFS");
    }

    // Another oversampling factor while nothing is played sets the stages up again, and is as quiet.
    q->setCurrentProgram (0);
    start (48000.0);
    idlePeakDb (*q, 0.2);
    for (int os : { 3, 0, 1, 2 })
    {
        setParam (*q, "os", (float) os);
        const float peak = idlePeakDb (*q, 0.3);
        check (peak < -120.0f, "changing the oversampling to " + juce::String (1 << os) + "x thumps: " + juce::String (peak, 1) + " dBFS");
    }

    // A host that restores its session after prepareToPlay: the first block finds other settings and settles again.
    {
        std::unique_ptr<juce::AudioProcessor> saved (createPluginFilter());
        saved->setCurrentProgram (23);   // Fade to Clean: another channel, tubes and pedals than Default
        juce::MemoryBlock state;
        saved->getStateInformation (state);
        q->setCurrentProgram (0);
        start (48000.0);
        q->setStateInformation (state.getData(), (int) state.getSize());
        const float peak = idlePeakDb (*q, 0.5);
        check (peak < -120.0f, "a session restored after prepareToPlay starts with a thump: " + juce::String (peak, 1) + " dBFS");
    }
}

// How the cabinets get into place: at once when the plug-in is prepared, and during an offline bounce exactly
// where a setting changes in the audio.
void cabinetLoadingTests()
{
    const double fs = 48000.0;
    const int block = 512;
    std::vector<float> x ((size_t) block * 96);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = stringTone (110.0, (int) i, fs);
    const auto gap = [] (const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)
    {
        float worst = 0.0f;
        for (size_t i = from; i < juce::jmin (to, a.size(), b.size()); ++i)
            worst = juce::jmax (worst, std::abs (a[i] - b[i]));
        return worst;
    };

    // The cabinet is there for the very first block: a bounce may start straight after prepareToPlay.
    {
        // Whether the notes start at once or only after a pause (time enough for any loader thread) changes nothing.
        const auto first = playThrough (*freshAmp (false, 0.3f, fs, block), x, block);
        auto paused = freshAmp (false, 0.3f, fs, block);
        juce::Thread::sleep (300);
        const auto later = playThrough (*paused, x, block);
        const float apart = gap (first, later, 0, x.size());
        check (juce::exactlyEqual (apart, 0.0f), "what comes out after prepareToPlay depends on how long the host waits before playing: "
                                                 + juce::String (apart, 4) + " apart");

        // And it is the amp through the cabinet from the first sample on: the same notes with IR BYPASS on,
        // convolved here with the cabinet's impulse response at the level the cabinet section plays it.
        auto bare = freshAmp (false, 0.3f, fs, block, true);
        auto& proc = dynamic_cast<LeviathanProcessor&> (*bare);
        const auto value = [&proc] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        const auto ir = lev::makeCabIR ((int) value ("cabA"), fs, proc.micSetup (0));
        double energy = 0.0;
        for (int k = 0; k < ir.getNumSamples(); ++k)
            energy += (double) ir.getSample (0, k) * ir.getSample (0, k);
        const double level = 0.125 / std::sqrt (energy) * (double) lev::dbToGain ((value ("amplitude") - 0.5f) * 24.0f);
        const auto dry = playThrough (*bare, x, block);

        float worst = 0.0f, peak = 0.0f;
        for (int n = 0; n < 8 * block; ++n)
        {
            double sum = 0.0;
            for (int k = 0; k <= juce::jmin (n, ir.getNumSamples() - 1); ++k)
                sum += (double) ir.getSample (0, k) * (double) dry[(size_t) (n - k)];
            const float expected = (float) (sum * level);
            worst = juce::jmax (worst, std::abs (first[(size_t) n] - expected));
            peak = juce::jmax (peak, std::abs (expected));
        }
        check (peak > 0.01f && worst < 2.0e-4f * juce::jmax (1.0f, peak),
               "the first blocks after prepareToPlay are not the amp through its cabinet: " + juce::String (worst, 4)
               + " away from it, on a signal peaking at " + juce::String (peak, 3));
    }

    // Offline, a microphone moved part of the way through is heard from that block on, and 100 ms later the sound
    // is the one a bounce made with that setting all along has.
    {
        const size_t at = (size_t) block * 40, settled = at + (size_t) (0.1 * fs) + (size_t) block;
        const std::vector<float> before (x.begin(), x.begin() + (long) at), after (x.begin() + (long) at, x.end());
        auto moved = freshAmp (true, 0.3f, fs, block);
        auto s = playThrough (*moved, before, block);
        setParam (*moved, "micPosA", 1.0f);
        const auto rest = playThrough (*moved, after, block);
        s.insert (s.end(), rest.begin(), rest.end());
        const auto stays = playThrough (*freshAmp (true, 0.3f, fs, block), x, block);
        const auto edge = playThrough (*freshAmp (true, 1.0f, fs, block), x, block);

        check (gap (s, stays, 0, at) < 1.0e-6f, "offline: the sound changes before the microphone is moved");
        check (gap (s, stays, at, at + (size_t) block) > 1.0e-3f, "offline: a microphone move is not heard in the block it is made in");
        const float left = gap (s, edge, settled, x.size());
        check (left < 1.0e-4f, "offline: 100 ms after a microphone move the sound is still " + juce::String (left, 4)
                               + " away from that setting's own");

        // The change is a crossfade: no step in the waveform bigger than the sound itself makes.
        float usual = 0.0f, during = 0.0f;
        for (size_t i = 1; i < s.size(); ++i)
        {
            const float step = std::abs (s[i] - s[i - 1]);
            if (i >= at && i < settled) during = juce::jmax (during, step);
            else usual = juce::jmax (usual, step);
        }
        check (during < 1.3f * usual, "offline: a microphone move clicks (a step of " + juce::String (during, 4) + " against " + juce::String (usual, 4) + ")");
    }

    // Offline, a second move made while the first is still fading in waits for that fade (both convolvers of the
    // slot are sounding) and then comes in over a fade of its own. It is late by one fade at most and never lost:
    // two fades and a block after it was made, the sound is that of the last setting.
    {
        const size_t at = (size_t) block * 40, fade = (size_t) (0.05 * fs);
        const size_t settled = at + (size_t) block + 2 * fade + 2 * (size_t) block;
        auto moved = freshAmp (true, 0.3f, fs, block);
        auto s = playThrough (*moved, std::vector<float> (x.begin(), x.begin() + (long) at), block);
        setParam (*moved, "micPosA", 0.6f);
        auto rest = playThrough (*moved, std::vector<float> (x.begin() + (long) at, x.begin() + (long) (at + (size_t) block)), block);
        s.insert (s.end(), rest.begin(), rest.end());
        setParam (*moved, "micPosA", 1.0f);   // one block later: the first move is 11 ms into its 50 ms fade
        rest = playThrough (*moved, std::vector<float> (x.begin() + (long) (at + (size_t) block), x.end()), block);
        s.insert (s.end(), rest.begin(), rest.end());
        const auto edge = playThrough (*freshAmp (true, 1.0f, fs, block), x, block);

        const float left = gap (s, edge, settled, x.size());
        check (left < 1.0e-4f, "offline: a microphone moved twice in two blocks ends " + juce::String (left, 4) + " away from its last setting");
        float usual = 0.0f, during = 0.0f;
        for (size_t i = 1; i < s.size(); ++i)
        {
            const float step = std::abs (s[i] - s[i - 1]);
            if (i >= at && i < settled) during = juce::jmax (during, step);
            else usual = juce::jmax (usual, step);
        }
        check (during < 1.3f * usual, "offline: two microphone moves in two blocks click (a step of " + juce::String (during, 4) + " against " + juce::String (usual, 4) + ")");
    }

    // A session restored after prepareToPlay, with playing starting straight away (no timer has come round, as in a
    // host that restores and starts at once): the first block already plays the cabinets the session asks for.
    for (const bool fromFile : { false, true })
    {
        juce::File file;
        const auto asSaved = [&] (juce::AudioProcessor& q)
        {
            if (fromFile)
            {
                juce::AudioBuffer<float> ir (1, 2400);
                juce::Random r (9);
                for (int k = 0; k < ir.getNumSamples(); ++k)
                    ir.setSample (0, k, (r.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) k / 300.0f));
                file = writeTestIR (ir, fs);
                dynamic_cast<LeviathanProcessor&> (q).setUserIR (0, file);
                setParam (q, "cabA", (float) LeviathanProcessor::userCabIndex());
            }
            else
            {
                setParam (q, "cabA", 4.0f);
                setParam (q, "micA", 1.0f);
                setParam (q, "micDistA", 0.7f);
            }
        };

        // The session as a host would hold it, and the sound of a plug-in that had it before prepareToPlay.
        std::unique_ptr<juce::AudioProcessor> saved (createPluginFilter());
        saved->setRateAndBufferSizeDetails (fs, block);
        setParam (*saved, "gateOn", 0.0f);
        setParam (*saved, "cabMix", 0.0f);
        asSaved (*saved);
        juce::MemoryBlock session;
        saved->getStateInformation (session);
        saved->prepareToPlay (fs, block);
        const auto wanted = playThrough (*saved, x, block);

        auto late = freshAmp (false, 0.3f, fs, block);   // prepared with other cabinets, then handed the session
        late->setStateInformation (session.getData(), (int) session.getSize());
        const auto got = playThrough (*late, x, block);
        const float apart = gap (got, wanted, 0, x.size());
        check (juce::exactlyEqual (apart, 0.0f), juce::String (fromFile ? "an impulse response" : "a cabinet")
                                                 + " restored after prepareToPlay is not there for the first block: the sound is "
                                                 + juce::String (apart, 4) + " away from that session's own");
        if (fromFile)
        {
            check (dynamic_cast<LeviathanProcessor&> (*late).cabUsesFile (0), "a session's impulse response is not taken when restored after prepareToPlay");
            file.deleteFile();
        }
    }

    // The same for a program chosen after prepareToPlay: Cascadian Haze, which blends two cabinets, against a
    // plug-in that was on that program all along. The late one is prepared on the same program with two other
    // cabinets, so the cabinets are all that the choice has to put right and the sound must be the same exactly.
    {
        std::unique_ptr<juce::AudioProcessor> early (createPluginFilter()), late (createPluginFilter());
        early->setRateAndBufferSizeDetails (fs, block);
        early->setCurrentProgram (4);
        early->prepareToPlay (fs, block);
        late->setRateAndBufferSizeDetails (fs, block);
        late->setCurrentProgram (4);
        setParam (*late, "cabA", 0.0f);
        setParam (*late, "cabB", 1.0f);
        late->prepareToPlay (fs, block);
        late->setCurrentProgram (4);
        const auto wanted = playThrough (*early, x, block), got = playThrough (*late, x, block);
        float peak = 0.0f;
        for (const float v : wanted)
            peak = juce::jmax (peak, std::abs (v));
        const float apart = gap (got, wanted, 0, x.size());
        check (peak > 0.01f && juce::exactlyEqual (apart, 0.0f), "a program chosen after prepareToPlay does not play its cabinets from the first block: "
                                                                 + juce::String (apart, 4) + " apart on a signal peaking at " + juce::String (peak, 3));
    }
}

// The chorus and the delay come into the chain and leave it without a step. The chorus turns the dry signal down by
// up to 3 dB, so cut in or out at once it is a jump in level on a held note; the delay's repeats were cut off dead.
// Everything after the cabinet is linear, so a second plug-in with the pedal left off gives the dry sound to compare.
void footswitchTests()
{
    const double fs = 48000.0;
    const int block = 256;
    const size_t part = (size_t) block * 100;   // 0.53 s on, as long off, as long on again
    std::vector<float> x (3 * part);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = stringTone (110.0, (int) i, fs);
    const auto slice = [&x, part] (int index) { return std::vector<float> (x.begin() + (long) part * index, x.begin() + (long) part * (index + 1)); };
    const auto apartOver = [] (const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to)
    {
        float worst = 0.0f;
        for (size_t i = from; i < to; ++i)
            worst = juce::jmax (worst, std::abs (a[i] - b[i]));
        return worst;
    };
    const auto peakOver = [] (const std::vector<float>& a, size_t from, size_t to)
    {
        float worst = 0.0f;
        for (size_t i = from; i < to; ++i)
            worst = juce::jmax (worst, std::abs (a[i]));
        return worst;
    };

    for (const char* pedal : { "chorus", "delay" })
    {
        const bool isChorus = juce::String (pedal) == "chorus";
        const juce::String name (isChorus ? "the chorus" : "the delay");
        const auto onId = juce::String (pedal) + "On";
        auto with = freshAmp (false, 0.3f, fs, block), dry = freshAmp (false, 0.3f, fs, block);
        for (auto* q : { with.get(), dry.get() })
        {
            setParam (*q, "chorusMix", 1.0f);
            setParam (*q, "delayMix", 0.5f);
            setParam (*q, "delayFb", 0.5f);
            setParam (*q, "delayTime", 0.5f);
        }

        setParam (*with, onId.toRawUTF8(), 1.0f);
        const auto on1 = playThrough (*with, slice (0), block), dry1 = playThrough (*dry, slice (0), block);
        check (apartOver (on1, dry1, part / 2, part) > 0.05f * peakOver (dry1, part / 2, part), "test set-up: " + name + " is not heard");

        // Footswitch up: still sounding in the block after, fading; half a second on, out of the chain to the sample.
        setParam (*with, onId.toRawUTF8(), 0.0f);
        const auto off = playThrough (*with, slice (1), block), dry2 = playThrough (*dry, slice (1), block);
        const float atOnce = apartOver (off, dry2, 0, (size_t) block), later = apartOver (off, dry2, part - 20 * (size_t) block, part);
        check (atOnce > 0.02f * peakOver (dry2, 0, (size_t) block), name + " is cut off dead when switched off: " + juce::String (atOnce, 4) + " of it left in the next block");
        check (juce::exactlyEqual (later, 0.0f), name + " still colours the sound half a second after it was switched off (" + juce::String (later, 6) + ")");

        // Footswitch down again: the first millisecond is still the dry sound, to within a few per cent.
        setParam (*with, onId.toRawUTF8(), 1.0f);
        const auto on2 = playThrough (*with, slice (2), block), dry3 = playThrough (*dry, slice (2), block);
        const float start = apartOver (on2, dry3, 0, 48), level = peakOver (dry3, 0, 48);
        check (level > 1.0e-3f && start < 0.03f * level, name + " comes in with a step: " + juce::String (start, 4) + " away from the dry sound in its first millisecond, on a signal of "
                                                         + juce::String (level, 4));
        check (apartOver (on2, dry3, part / 2, part) > 0.05f * peakOver (dry3, part / 2, part), name + " does not come back when switched on again");
    }
}

// Every switch on the audio path, thrown with nothing played: from rest, back again, and on again after it was
// switched off in the middle of a note. Nothing may come out. A stage that is skipped while its switch is off
// stands still, holding the sound of that moment, and let it out when it was next switched on, up to -8 dBFS of
// it (the cabinets, the phaser, the equaliser, a second amp, everything behind STANDBY); and the amp's valves rest
// at another level on each channel, with each power valve and behind each pedal, so that changing one of those
// under them was a thump of up to -16 dBFS, or -1 dBFS with the power amp and the cabinets out.
void switchTests()
{
    const double fs = 48000.0;
    const float limit = lev::dbToGain (-90.0f);
    struct Flip { const char* name; const char* id; float off, on; std::vector<std::pair<const char*, float>> with; };
    const std::vector<Flip> flips = {
        { "channel Clean > Lead", "channel", 0, 2, {} },               { "channel Lead > Clean", "channel", 2, 0, {} },
        { "channel Crunch > Lead", "channel", 1, 2, {} },
        { "valves 6L6 > EL34", "tube", 0, 1, {} },                     { "valves 6L6 > KT88", "tube", 0, 2, {} },
        { "MOD", "mod", 0, 1, {} },
        { "POWER AMP off > on", "poweramp", 0, 1, {} },                { "POWER AMP on > off", "poweramp", 1, 0, {} },
        { "overdrive, first voice", "punish", 0, 1, { { "odVoice", 0.0f } } },
        { "overdrive, second voice", "punish", 0, 1, { { "odVoice", 1.0f } } },
        { "overdrive, third voice", "punish", 0, 1, { { "odVoice", 2.0f } } },
        { "overdrive, fourth voice", "punish", 0, 1, { { "odVoice", 3.0f } } },
        { "overdrive voice, first > fourth", "odVoice", 0, 3, { { "punish", 1.0f } } },
        { "BOOST", "boost", 0, 1, { { "punish", 1.0f } } },            { "LOW", "low", 0, 1, { { "punish", 1.0f } } },
        { "phaser in front", "phaserOn", 0, 1, { { "phaserPos", 0.0f }, { "phaserFb", 1.0f }, { "phaserStages", 1.0f } } },
        { "phaser after the cabinet", "phaserOn", 0, 1, { { "phaserPos", 1.0f }, { "phaserFb", 1.0f }, { "phaserStages", 1.0f } } },
        { "phaser, front > after", "phaserPos", 0, 1, { { "phaserOn", 1.0f }, { "phaserFb", 1.0f } } },
        { "phaser, after > front", "phaserPos", 1, 0, { { "phaserOn", 1.0f }, { "phaserFb", 1.0f } } },
        { "phaser, four > eight stages", "phaserStages", 0, 1, { { "phaserOn", 1.0f }, { "phaserFb", 1.0f } } },
        { "phaser after the cabinet, four > eight stages", "phaserStages", 0, 1, { { "phaserOn", 1.0f }, { "phaserFb", 1.0f }, { "phaserPos", 1.0f } } },
        { "compressor", "compOn", 0, 1, { { "compSustain", 1.0f } } },
        { "PUNCH", "punch", 0, 1, {} },
        { "equaliser", "eqOn", 0, 1, { { "eq1", 12.0f } } },
        { "IR BYPASS on > off", "irBypass", 1, 0, {} },
        { "low cut", "cabLoCut", 0, 0.5f, {} },                        { "high cut", "cabHiCut", 1, 0.5f, {} },
        { "PHASE B", "cabPhaseB", 0, 1, { { "cabMix", 0.5f } } },
        { "routing Mono > Stereo", "routing", 0, 1, {} },              { "routing Mono > Wide", "routing", 0, 2, {} },
        { "routing Stereo > Wide", "routing", 1, 2, {} },              { "routing Wide > Mono", "routing", 2, 0, {} },
        { "routing Mono > Stereo, transposed", "routing", 0, 1, { { "transpose", 7.0f } } },
        { "chorus", "chorusOn", 0, 1, {} },                            { "delay", "delayOn", 0, 1, { { "delayFb", 0.8f } } },
        { "reverb", "reverbOn", 0, 1, {} },
        { "transpose", "transpose", 12, 7, {} },
        { "STANDBY on > off", "bypass", 1, 0, {} },
        { "STANDBY on > off with delay and reverb", "bypass", 1, 0, { { "delayOn", 1.0f }, { "delayFb", 0.8f }, { "reverbOn", 1.0f } } },
        { "STANDBY on > off with the phaser after the cabinet", "bypass", 1, 0, { { "phaserOn", 1.0f }, { "phaserPos", 1.0f }, { "phaserFb", 1.0f } } },
        { "channel Clean > Lead, preamp only, IR BYPASS", "channel", 0, 2, { { "poweramp", 0.0f }, { "irBypass", 1.0f } } },
    };
    const auto play = [fs] (juce::AudioProcessor& p, int samples, bool note, int& clock, int block)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        for (int pos = 0; pos + block <= samples; pos += block)
        {
            for (int i = 0; i < block; ++i, ++clock)
            {
                const double t = juce::MathConstants<double>::twoPi * clock / fs;
                const float x = note ? 0.25f * (float) std::sin (110.0 * t) + 0.1f * (float) std::sin (1730.0 * t) : 0.0f;
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            p.processBlock (buf, midi);
            peak = juce::jmax (peak, buf.getMagnitude (0, block));
        }
        return peak;
    };
    const auto make = [fs] (const Flip& f, float start, bool gate, int block)
    {
        std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
        q->setRateAndBufferSizeDetails (fs, block);
        q->setCurrentProgram (0);
        for (auto* id : { "punish", "phaserOn", "eqOn", "compOn", "chorusOn", "delayOn", "reverbOn" })
            setParam (*q, id, 0.0f);
        setParam (*q, "gateOn", gate ? 1.0f : 0.0f);
        for (const auto& w : f.with)
            setParam (*q, w.first, w.second);
        setParam (*q, f.id, start);
        q->prepareToPlay (fs, block);
        return q;
    };

    float loudest = 0.0f;
    int thrown = 0;
    const auto tryFlip = [&] (const Flip& f, bool gate, int block)
    {
        const juce::String where = juce::String (f.name) + (gate ? " (suppressor on" : " (suppressor off") + ", blocks of " + juce::String (block) + ")";
        const auto said = [] (float peak) { return juce::String (db (peak), 1) + " dBFS"; };

        // From rest, and back.
        int clock = 0;
        auto p = make (f, f.off, gate, block);
        const float rest = play (*p, 12288, false, clock, block);
        setParam (*p, f.id, f.on);
        const float there = play (*p, 36864, false, clock, block);
        setParam (*p, f.id, f.off);
        const float back = play (*p, 36864, false, clock, block);
        check (rest <= limit, where + ": with nothing played and nothing touched there is " + said (rest) + " at the output");
        check (there <= limit, where + ": thrown with nothing played it puts out " + said (there));
        check (back <= limit, where + ": thrown back with nothing played it puts out " + said (back));

        // On, a note, off in the middle of it, the note goes on a little, two seconds of nothing, on again.
        clock = 0;
        auto q = make (f, f.on, gate, block);
        const float note = play (*q, 24576, true, clock, block);
        setParam (*q, f.id, f.off);
        play (*q, 4096, true, clock, block);
        play (*q, 98304, false, clock, block);
        const float before = play (*q, 8192, false, clock, block);
        setParam (*q, f.id, f.on);
        const float again = play (*q, 49152, false, clock, block);
        check (note > 0.001f, "test set-up: " + where + " plays nothing");
        check (before <= limit, "test set-up: " + where + " has not died away after two seconds (" + said (before) + ")");
        check (again <= limit, where + ": on again in silence, after it went off in the middle of a note, it puts out " + said (again));
        loudest = juce::jmax (loudest, rest, there, juce::jmax (back, again));
        ++thrown;
    };
    for (const bool gate : { false, true })
        for (const auto& f : flips)
            tryFlip (f, gate, 256);
    for (const int block : { 32, 2048 })   // the amp's switches are taken on the sample, whatever the block
        for (const int index : { 0, 10, 15, 28, 37 })
            tryFlip (flips[(size_t) index], false, block);
    std::cout << "switches: " << thrown << " thrown in silence, from rest and after a note; the loudest thing to come out was "
              << juce::String (db (loudest), 1) << " dBFS" << std::endl;

    // Under a held note one of the amp's switches is a dip of a hundredth of a second: the amp's output fades out,
    // the amp is set up afresh, and it fades in. Never louder than the louder of the two sounds, back within 60 ms,
    // and with no step in the waveform larger than the playing itself makes.
    const auto record = [fs] (juce::AudioProcessor& p, int samples, int& clock, int block)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        std::vector<float> out;
        for (int pos = 0; pos + block <= samples; pos += block)
        {
            for (int i = 0; i < block; ++i, ++clock)
            {
                const float x = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 110.0 * clock / fs);
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
            }
            p.processBlock (buf, midi);
            out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
        }
        return out;
    };
    const auto peakOf = [] (const std::vector<float>& x, size_t from, size_t to)
    {
        float peak = 0.0f;
        for (size_t i = from; i < juce::jmin (to, x.size()); ++i)
            peak = juce::jmax (peak, std::abs (x[i]));
        return peak;
    };
    const auto stepOf = [] (const std::vector<float>& x, size_t from, size_t to)
    {
        float step = 0.0f;
        for (size_t i = juce::jmax ((size_t) 1, from); i < juce::jmin (to, x.size()); ++i)
            step = juce::jmax (step, std::abs (x[i] - x[i - 1]));
        return step;
    };
    struct Held { const char* name; const char* id; float from, to; std::vector<std::pair<const char*, float>> with; };
    const std::vector<Held> held = {
        { "Clean > Crunch", "channel", 0, 1, {} }, { "Clean > Lead", "channel", 0, 2, {} }, { "Crunch > Clean", "channel", 1, 0, {} },
        { "Crunch > Lead", "channel", 1, 2, {} },  { "Lead > Clean", "channel", 2, 0, {} }, { "Lead > Crunch", "channel", 2, 1, {} },
        { "valves 6L6 > KT88 on the clean channel", "tube", 0, 2, { { "channel", 0.0f }, { "gain", 3.0f } } },
        { "overdrive on, on the clean channel", "punish", 0, 1, { { "channel", 0.0f }, { "gain", 3.0f }, { "odVoice", 2.0f } } },
        { "routing Mono > Stereo", "routing", 0, 1, { { "channel", 0.0f }, { "gain", 3.0f } } },
        { "POWER AMP off, on the clean channel", "poweramp", 1, 0, { { "channel", 0.0f }, { "gain", 3.0f } } },
    };
    for (const auto& h : held)
        for (const int block : { 64, 512 })
        {
            Flip f { h.name, h.id, h.from, h.to, h.with };
            auto p = make (f, h.from, false, block);
            int clock = 0;
            const auto first = record (*p, 24576, clock, block);
            setParam (*p, h.id, h.to);
            const auto second = record (*p, 24576, clock, block);
            const float steadyBefore = peakOf (first, first.size() - 4800, first.size()), steadyAfter = peakOf (second, 14400, 24000);
            const float burst = peakOf (second, 0, 2400), comesBack = peakOf (second, 960, 2880);
            const float usualStep = juce::jmax (stepOf (first, first.size() - 4800, first.size()), stepOf (second, 14400, 24000));
            const float switchStep = stepOf (second, 0, 1440);
            const juce::String where = juce::String (h.name) + " under a held note (blocks of " + juce::String (block) + ")";
            check (steadyBefore > 0.01f && steadyAfter > 0.01f, "test set-up: " + where + " is not heard");
            check (burst <= 1.26f * juce::jmax (steadyBefore, steadyAfter),
                   where + ": " + juce::String (db (burst), 1) + " dBFS in the 50 ms after it, with " + juce::String (db (steadyBefore), 1)
                   + " before and " + juce::String (db (steadyAfter), 1) + " after");
            check (comesBack >= 0.5f * steadyAfter, where + ": the note is not back 60 ms later (" + juce::String (db (comesBack), 1) + " dBFS)");
            check (switchStep <= 1.5f * usualStep,
                   where + ": a step of " + juce::String (switchStep, 4) + " in the waveform, where the playing makes " + juce::String (usualStep, 4));
        }

    // The compressor through the plug-in: stepped on again long after a loud chord, a quiet note is as loud as on a
    // compressor that never heard the chord (it was 21 dB down), and stepped on under a held note there is no jump
    // up before it takes hold (it was +9.5 dB for a hundredth of a second).
    {
        const auto amp = [fs] (float sustain, bool on)
        {
            std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
            q->setRateAndBufferSizeDetails (fs, 256);
            q->setCurrentProgram (0);
            for (auto* id : { "gateOn", "punish", "phaserOn", "eqOn", "chorusOn", "delayOn", "reverbOn" })
                setParam (*q, id, 0.0f);
            setParam (*q, "channel", 0.0f);
            setParam (*q, "gain", 2.0f);
            setParam (*q, "compSustain", sustain);
            setParam (*q, "compOn", on ? 1.0f : 0.0f);
            q->prepareToPlay (fs, 256);
            return q;
        };
        const auto tonePlayed = [fs] (juce::AudioProcessor& p, int samples, float level, int& clock)
        {
            juce::AudioBuffer<float> buf (2, 256);
            juce::MidiBuffer midi;
            std::vector<float> out;
            for (int pos = 0; pos + 256 <= samples; pos += 256)
            {
                for (int i = 0; i < 256; ++i, ++clock)
                {
                    const float x = level * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * clock / fs);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                p.processBlock (buf, midi);
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 256);
            }
            return out;
        };
        for (float sustain : { 0.5f, 1.0f })
        {
            auto chord = amp (sustain, true), never = amp (sustain, true);
            int clock = 0, silent = 0;
            tonePlayed (*chord, 49152, 0.9f, clock);
            setParam (*chord, "compOn", 0.0f);
            tonePlayed (*chord, 98304, 0.0f, clock);   // two seconds of nothing: many times its release
            setParam (*chord, "compOn", 1.0f);
            int same = clock;                          // the same stretch of the same note for the one that never heard the chord
            const auto after = tonePlayed (*chord, 24576, 0.02f, clock);
            tonePlayed (*never, 147456, 0.0f, silent);
            const auto fresh = tonePlayed (*never, 24576, 0.02f, same);
            const float away = db (peakOf (after, 0, 960) / juce::jmax (1.0e-9f, peakOf (fresh, 0, 960)));
            check (peakOf (fresh, 0, 960) > 1.0e-4f && std::abs (away) < 1.0f,
                   "compressor: stepped on again two seconds after a loud chord, a quiet note starts " + juce::String (away, 1)
                   + " dB away from where a compressor that never heard the chord puts it (sustain " + juce::String (sustain, 1) + ")");
        }
        auto p = amp (1.0f, false);
        int clock = 0;
        const auto before = tonePlayed (*p, 49152, 0.25f, clock);
        setParam (*p, "compOn", 1.0f);
        const auto with = tonePlayed (*p, 49152, 0.25f, clock);
        const float jump = db (peakOf (with, 0, 480) / peakOf (before, 24576, 49152));
        check (jump < 1.0f, "compressor: stepped on under a held note the first hundredth of a second is " + juce::String (jump, 1) + " dB louder than the note was");
        check (peakOf (with, 43000, 49152) < 0.8f * peakOf (before, 24576, 49152), "test set-up: the compressor does not turn this note down");
    }

    // A cabinet file a second and a half long (a click and its echo). Taken out in the middle of a note, by IR
    // BYPASS or by STANDBY, the convolvers are run on silence until what they hold has played out; left as they
    // stood they played the echo of that moment whenever the cabinets next came back in.
    for (const char* id : { "irBypass", "bypass" })
    {
        std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
        auto& proc = dynamic_cast<LeviathanProcessor&> (*q);
        q->setRateAndBufferSizeDetails (fs, 256);
        q->setCurrentProgram (0);
        for (auto* off : { "gateOn", "punish", "phaserOn", "eqOn", "compOn", "chorusOn", "delayOn", "reverbOn" })
            setParam (*q, off, 0.0f);
        juce::AudioBuffer<float> ir (1, 72000);
        ir.clear();
        ir.setSample (0, 0, 0.5f);
        ir.setSample (0, 71999, 0.5f);
        const auto file = writeTestIR (ir, 48000.0);
        proc.setUserIR (0, file);
        setParam (*q, "cabA", (float) LeviathanProcessor::userCabIndex());
        setParam (*q, "cabMix", 0.0f);
        proc.refreshNow();
        q->prepareToPlay (fs, 256);
        int clock = 0;
        const float note = play (*q, 24576, true, clock, 256);
        setParam (*q, id, 1.0f);
        play (*q, 4096, true, clock, 256);
        play (*q, 98304, false, clock, 256);   // two seconds: longer than the file
        setParam (*q, id, 0.0f);
        const float again = play (*q, 98304, false, clock, 256);
        const juce::String what = juce::String (id) == "bypass" ? "STANDBY" : "IR BYPASS";
        check (note > 0.001f, "test set-up: the long cabinet file plays nothing");
        check (again <= limit, "a cabinet file 1.5 s long, taken out by " + what + " in the middle of a note, plays " + juce::String (db (again), 1)
                               + " dBFS of that moment when it comes back in two seconds later");
        proc.setUserIR (0, {});
        file.deleteFile();
    }

    // What a switch costs. The amp is brought to rest inside the audio callback in which its fade reaches the
    // bottom, so that has to be cheap. With the overdrive's Chainsaw voice on it took 25 ms at 8x of 192 kHz, where
    // a callback of 64 samples lasts a third of a millisecond. The slowest callback of the forty after a switch
    // (the fade down takes nine) is set against the slowest of forty with nothing thrown, nine times over.
    {
        const double rate = 192000.0;
        const int block = 64;
        std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
        q->setRateAndBufferSizeDetails (rate, block);
        q->setCurrentProgram (0);
        setParam (*q, "os", 3.0f);
        setParam (*q, "routing", 1.0f);   // both amps
        setParam (*q, "punish", 1.0f);
        setParam (*q, "odVoice", (float) lev::Overdrive::chainsaw);
        dynamic_cast<LeviathanProcessor&> (*q).refreshNow();
        q->prepareToPlay (rate, block);

        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        int clock = 0;
        const auto slowestOf = [&] (int callbacks)
        {
            double slowest = 0.0;
            for (int k = 0; k < callbacks; ++k)
            {
                for (int i = 0; i < block; ++i, ++clock)
                {
                    const float x = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 110.0 * clock / rate);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                const auto t0 = juce::Time::getHighResolutionTicks();
                q->processBlock (buf, midi);
                slowest = juce::jmax (slowest, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0);
            }
            return slowest;
        };
        slowestOf (400);   // warmed up, and the suppressor open
        std::vector<double> untouched, switched;
        for (int k = 0; k < 9; ++k)
        {
            untouched.push_back (slowestOf (40));
            setParam (*q, "channel", k % 2 == 0 ? 0.0f : 2.0f);
            switched.push_back (slowestOf (40));
            slowestOf (120);   // the fade back up, and then some
        }
        std::sort (untouched.begin(), untouched.end());
        std::sort (switched.begin(), switched.end());
        const double usual = untouched[untouched.size() / 2], atSwitch = switched[switched.size() / 2];
        std::cout << "switches: at 8x of 192 kHz with the Chainsaw on, the slowest 64-sample callback takes " << juce::String (usual, 2)
                  << " ms, and " << juce::String (atSwitch, 2) << " ms when the channel is changed (medians of nine)" << std::endl;
        check (atSwitch < usual + 2.0, "changing channel with the Chainsaw on at 8x of 192 kHz holds one callback up for " + juce::String (atSwitch, 2)
                                       + " ms; without a switch the slowest takes " + juce::String (usual, 2) + " ms");
    }
}

// An overload shorter than the editor's look at the meters still lights its clip lamp. The level the meter shows
// falls back block by block, so the processor keeps a note of each overload until the editor has taken it.
void clipLatchTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    p.setCurrentProgram (0);
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    long n = 0;
    const auto play = [&] (float level)
    {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const float v = level * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) n / 48000.0);
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }
        p.processBlock (buf, midi);
    };

    setParam (p, "output", -24.0f);
    play (0.05f);
    proc.inputClipped = false;   // whatever the tests before this one left behind
    proc.outputClipped = false;
    for (int b = 0; b < 20; ++b) play (0.05f);
    check (! proc.inputClipped.load() && ! proc.outputClipped.load(), "a clip latch is set with nothing near full scale");
    play (1.01f);
    play (0.05f);
    play (0.05f);   // two quiet blocks: by now the editor's 30 Hz look would find the level under full scale again
    check (proc.inputLevel.load() < 1.0f, "test set-up: the input level has not fallen back (" + juce::String (proc.inputLevel.load(), 3) + ")");
    check (proc.inputClipped.load(), "an input overload one block long is forgotten two blocks later");
    check (! proc.outputClipped.load(), "the output clip latch is set by an overload at the input alone");
    check (proc.inputClipped.exchange (false), "the input clip latch cannot be taken");
    play (0.05f);
    check (! proc.inputClipped.load(), "the input clip latch sets itself again without an overload");

    setParam (p, "output", 24.0f);
    for (int b = 0; b < 6; ++b) play (0.3f);
    const bool over = proc.meterOut.load() >= 1.0f;
    setParam (p, "output", -24.0f);
    for (int b = 0; b < 150; ++b) play (0.05f);
    check (over && proc.meterOut.load() < 1.0f, "test set-up: the output was not driven over full scale and back");
    check (proc.outputClipped.load(), "an output overload is forgotten once the level has fallen back");
    proc.outputClipped = false;
    proc.inputClipped = false;
    setParam (p, "output", 0.0f);
}

// On standby the guitar passes straight through; the tuner still listens and its mute still holds.
void standbyTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    p.setCurrentProgram (0);
    setParam (p, "bypass", 1.0f);
    check (run (p, false).rms > 0.01f, "standby does not pass the guitar through");
    proc.tunerOn = true;
    check (juce::exactlyEqual (run (p, false).peak, 0.0f), "on standby the tuner shows OUTPUT MUTED while the guitar plays through");
    proc.tunerMute = false;
    check (run (p, false).rms > 0.01f, "on standby the guitar does not pass with the tuner's mute off");
    proc.tunerMute = true;
    proc.tunerOn = false;
    setParam (p, "bypass", 0.0f);

    // The tuner hears the guitar on whichever input it is plugged into, whatever the routing, running or on standby.
    for (int standby = 0; standby < 2; ++standby)
        for (int routing = 0; routing < 3; ++routing)
            for (int side = 0; side < 2; ++side)
            {
                setParam (p, "bypass", (float) standby);
                setParam (p, "routing", (float) routing);
                proc.tunerOn = true;
                p.prepareToPlay (48000.0, 256);
                juce::AudioBuffer<float> buf (2, 256);
                juce::MidiBuffer midi;
                for (int b = 0; b < 75; ++b)
                {
                    buf.clear();
                    for (int i = 0; i < 256; ++i)
                        buf.setSample (side, i, stringTone (110.0, b * 256 + i, 48000.0));
                    p.processBlock (buf, midi);
                }
                const auto r = proc.tuner.analyseNow();
                check (r.valid && std::abs (1200.0f * std::log2 (r.hz / 110.0f)) < 5.0f,
                       juce::String ("the tuner does not hear a guitar on the ") + (side == 0 ? "left" : "right") + " input (routing "
                       + juce::String (routing) + (standby ? ", standby)" : ")"));
                proc.tunerOn = false;
            }

    // A guitar that comes in on both inputs in opposite polarity: added up, the two are nothing. With the routing
    // on Stereo each side has its own amp and plays, and on standby both pass through, so the tuner has a note to
    // hear and has to hear it.
    for (int standby = 0; standby < 2; ++standby)
    {
        setParam (p, "bypass", (float) standby);
        setParam (p, "routing", 1.0f);
        proc.tunerOn = true;
        p.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 75; ++b)
        {
            for (int i = 0; i < 256; ++i)
            {
                const float v = stringTone (110.0, b * 256 + i, 48000.0);
                buf.setSample (0, i, v);
                buf.setSample (1, i, -v);
            }
            p.processBlock (buf, midi);
        }
        const auto r = proc.tuner.analyseNow();
        check (r.valid && std::abs (1200.0f * std::log2 (r.hz / 110.0f)) < 5.0f,
               juce::String ("the tuner does not hear a guitar that is on both inputs in opposite polarity") + (standby ? " (standby)" : " (stereo routing)"));
        proc.tunerOn = false;
    }
    setParam (p, "routing", 0.0f);

    // On standby the meters still tell the truth: IN shows the guitar as the amp would get it, after INPUT, and OUT
    // what leaves, which is nothing while the tuner mutes. The amp's own glow stays dark.
    {
        setParam (p, "bypass", 1.0f);
        setParam (p, "input", 0.0f);
        p.prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        int n = 0;
        const auto play = [&] (int blocks, float level)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 256; ++i, ++n)
                {
                    const float v = level * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) n / 48000.0);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p.processBlock (buf, midi);
            }
        };
        const auto meters = [&proc] { return juce::String (proc.inputLevel.load(), 3) + " in and " + juce::String (proc.meterOut.load(), 3) + " out"; };

        proc.inputLevel = 0.0f;   // the meters fall back slowly: without this they still show the test before
        proc.meterOut = 0.0f;
        play (20, 0.25f);
        check (std::abs (proc.inputLevel.load() - 0.25f) < 0.005f && std::abs (proc.meterOut.load() - 0.25f) < 0.005f,
               "on standby the meters read " + meters() + " for a guitar at 0.25 that passes through");
        check (juce::exactlyEqual (proc.outputLevel.load(), 0.0f), "on standby the amp glows with the guitar");
        setParam (p, "input", 6.0f);
        play (20, 0.25f);
        check (std::abs (proc.inputLevel.load() - 0.25f * lev::dbToGain (6.0f)) < 0.01f && std::abs (proc.meterOut.load() - 0.25f) < 0.005f,
               "on standby with INPUT at +6 dB the meters read " + meters() + " for a guitar at 0.25");
        setParam (p, "input", 0.0f);

        proc.tunerOn = true;   // which mutes
        play (200, 0.25f);     // a second: time for the OUT meter to fall back
        check (std::abs (proc.inputLevel.load() - 0.25f) < 0.005f && proc.meterOut.load() < 0.02f,
               "on standby with the tuner muting the meters read " + meters() + " for a guitar at 0.25");
        proc.tunerOn = false;

        proc.inputClipped = false;
        proc.outputClipped = false;
        play (1, 1.02f);
        check (proc.inputClipped.load() && proc.outputClipped.load(), "on standby an overload does not reach the clip lamps");
        play (3, 0.25f);
        proc.inputClipped = false;
        proc.outputClipped = false;
    }
    setParam (p, "bypass", 0.0f);
    setParam (p, "routing", 0.0f);
}

// Mono and mono-to-stereo hosts: what is measured is what goes in and what comes out.
void layoutTests (juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    const auto layout = [] (const juce::AudioChannelSet& in, const juce::AudioChannelSet& out)
    {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (in);
        l.outputBuses.add (out);
        return l;
    };
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    p.setCurrentProgram (0);

    // Mono in, stereo out, on standby: the second channel of the buffer is not an input, and whatever the host
    // left in it must not be taken for the guitar.
    check (p.setBusesLayout (layout (mono, stereo)), "mono in, stereo out is not accepted");
    p.prepareToPlay (48000.0, 256);
    setParam (p, "bypass", 1.0f);
    proc.beginInputCalibration();
    {
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < 256; ++i)
            {
                buf.setSample (0, i, 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) (b * 256 + i) / 48000.0));
                buf.setSample (1, i, 1.0f);
            }
            p.processBlock (buf, midi);
        }
    }
    check (std::abs (proc.calibrationPeakDb() + 20.0f) < 0.1f,
           "calibration on standby with a mono input heard " + juce::String (proc.calibrationPeakDb(), 1) + " dBFS from a guitar at -20");
    proc.cancelInputCalibration();
    setParam (p, "bypass", 0.0f);

    // Mono out: the output meter shows what leaves the plug-in, the two sides folded together.
    check (p.setBusesLayout (layout (mono, mono)), "mono in, mono out is not accepted");
    setParam (p, "routing", 2.0f);   // wide: the two sides differ inside
    p.prepareToPlay (48000.0, 512);
    {
        juce::AudioBuffer<float> buf (1, 512);
        juce::MidiBuffer midi;
        float worst = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            for (int i = 0; i < 512; ++i)
                buf.setSample (0, i, stringTone (110.0, b * 512 + i, 48000.0));
            proc.meterOut = 0.0f;
            p.processBlock (buf, midi);
            if (b >= 20)
                worst = juce::jmax (worst, std::abs (proc.meterOut.load() - buf.getMagnitude (0, 0, 512)));
        }
        check (worst < 1.0e-6f, "with a mono output the output meter is " + juce::String (worst, 3) + " away from the peak that leaves the plug-in");
    }
    setParam (p, "routing", 0.0f);
    check (p.setBusesLayout (layout (stereo, stereo)), "stereo in and out is not accepted");
    p.prepareToPlay (48000.0, 512);
}

// The tail a host is told about covers what really rings on once the playing stops.
void tailTests (juce::AudioProcessor& p)
{
    const double fs = 48000.0;
    const int block = 512;

    // The delay's own sum: the time, once more for every repeat it takes the feedback to lose 60 dB.
    check (std::abs (lev::Delay::tailSeconds (lev::Delay::digital, 500.0f, 0.5f) - 0.5 * 11.0) < 1.0e-9, "delay tail: ten repeats at half feedback");
    check (std::abs (lev::Delay::tailSeconds (lev::Delay::pingPong, 500.0f, 0.5f) - 0.5 * 21.0) < 1.0e-9, "delay tail: ping pong takes twice the repeats");
    check (std::abs (lev::Delay::tailSeconds (lev::Delay::digital, 500.0f, 0.0f) - 0.5) < 1.0e-9, "delay tail: one repeat without feedback");
    check (std::abs (lev::Delay::tailSeconds (lev::Delay::tape, 9000.0f, 2.0f) - 3.0 * 136.0) < 1.0e-6, "delay tail: time and feedback are held to what the delay can do");

    // Seconds from the end of a half-second note until the output stays 60 dB under its level during the note.
    const auto ringSeconds = [&] (double listenFor)
    {
        p.prepareToPlay (fs, block);
        std::vector<float> in ((size_t) block * (size_t) ((0.5 + listenFor) * fs / block), 0.0f);
        const auto noteEnd = (size_t) (0.5 * fs);
        for (size_t i = 0; i < noteEnd; ++i)
            in[i] = stringTone (330.0, (int) i, fs);
        const auto out = playThrough (p, in, block);
        const size_t frame = 2400;   // 50 ms
        std::vector<double> level;
        for (size_t i = 0; i + frame <= out.size(); i += frame)
        {
            double sum = 0.0;
            for (size_t k = 0; k < frame; ++k)
                sum += (double) out[i + k] * out[i + k];
            level.push_back (std::sqrt (sum / (double) frame));
        }
        const double during = *std::max_element (level.begin(), level.begin() + (long) (noteEnd / frame));
        size_t last = noteEnd / frame;
        for (size_t f = last; f < level.size(); ++f)
            if (level[f] > during * 0.001)
                last = f + 1;
        return (double) (last * frame - noteEnd) / fs;
    };
    const auto covered = [&] (const juce::String& what, double listenFor)
    {
        const double told = p.getTailLengthSeconds(), rings = ringSeconds (listenFor);
        std::cout << "tail: " << what << " rings for " << juce::String (rings, 1) << " s, the host is told " << juce::String (told, 1) << " s" << std::endl;
        check (told >= rings, what + " rings for " + juce::String (rings, 1) + " s but the host is told the tail is " + juce::String (told, 1) + " s");
        return told;
    };

    p.setCurrentProgram (0);
    for (auto* id : { "gateOn", "compOn", "punish", "phaserOn", "eqOn", "chorusOn", "delayOn", "reverbOn" })
        setParam (p, id, 0.0f);
    check (covered ("the amp alone", 2.0) < 1.0, "with nothing ringing the host is still told of a tail of a second or more");

    setParam (p, "reverbOn", 1.0f);     setParam (p, "reverbMix", 1.0f);    setParam (p, "reverbPre", 1.0f);
    const char* const rooms[] = { "room", "plate", "hall", "cathedral" };
    for (int type = 0; type < 4; ++type)
        for (float decay : { 0.0f, 1.0f })
        {
            setParam (p, "reverbType", (float) type);
            setParam (p, "reverbDecay", decay);
            const double nominal = (double) lev::Reverb::decaySeconds (type, decay);
            covered (juce::String ("the ") + rooms[type] + " reverb at its " + (decay > 0.5f ? "longest" : "shortest"), nominal * 1.2 + 1.5);
        }
    setParam (p, "reverbOn", 0.0f);

    setParam (p, "delayOn", 1.0f);      setParam (p, "delaySync", 0.0f);    setParam (p, "delayMix", 1.0f);
    setParam (p, "delayTime", 0.585f);  setParam (p, "delayFb", 1.0f);      // 250 ms, as many repeats as it gives
    const char* const modes[] = { "digital", "tape", "ping pong" };
    for (int mode = 0; mode < 3; ++mode)
        for (float tone : { 0.5f, 1.0f })
        {
            setParam (p, "delayMode", (float) mode);
            setParam (p, "delayTone", tone);
            covered (juce::String ("a quarter-second ") + modes[mode] + " delay at full feedback" + (tone > 0.75f ? ", bright" : ""), mode == 2 ? 72.0 : 36.0);
        }
    setParam (p, "delayFb", 0.35f);     setParam (p, "delayMode", 0.0f);    setParam (p, "delayTone", 0.5f);
    const double usual = covered ("a quarter-second delay at its usual feedback", 6.0);
    check (usual < 3.0, "a delay with a handful of repeats is given a tail of " + juce::String (usual, 1) + " s");

    // On standby the guitar passes as it came and nothing rings on: no tail, whatever is switched on.
    setParam (p, "reverbOn", 1.0f);
    check (p.getTailLengthSeconds() > 2.0, "test set-up: delay and reverb give no tail");
    setParam (p, "bypass", 1.0f);
    check (juce::exactlyEqual (p.getTailLengthSeconds(), 0.0), "on standby the host is still told of a tail of " + juce::String (p.getTailLengthSeconds(), 1) + " s");
    setParam (p, "bypass", 0.0f);
    setParam (p, "reverbOn", 0.0f);
    setParam (p, "delayOn", 0.0f);

    // The phaser's feedback rings on too, in front of the amp or after the cabinet: over a second with eight
    // stages at full depth and feedback, next to nothing as it comes. Played at the bottom of its slowest sweep,
    // which it reaches fifteen seconds in.
    {
        const double bare = p.getTailLengthSeconds();
        setParam (p, "phaserOn", 1.0f);
        const double usualPhaser = p.getTailLengthSeconds() - bare;
        check (usualPhaser > 0.0 && usualPhaser < 0.3, "the phaser as it comes adds " + juce::String (usualPhaser, 2) + " s to the tail");
        setParam (p, "phaserStages", 1.0f);   setParam (p, "phaserDepth", 1.0f);  setParam (p, "phaserFb", 1.0f);
        setParam (p, "phaserMix", 1.0f);      setParam (p, "phaserRate", 0.0f);
        for (float position : { 0.0f, 1.0f })
        {
            setParam (p, "phaserPos", position);
            setParam (p, "channel", 0.0f);
            p.prepareToPlay (fs, block);
            const size_t noteStart = (size_t) (14.5 * fs), noteEnd = (size_t) (15.0 * fs);
            std::vector<float> in ((size_t) block * (size_t) (18.5 * fs / block), 0.0f);
            for (size_t i = noteStart; i < noteEnd; ++i)
                in[i] = stringTone (61.74, (int) i, fs);
            const auto out = playThrough (p, in, block);
            const size_t frame = 2400;
            const auto level = [&] (size_t from)
            {
                double sum = 0.0;
                for (size_t k = 0; k < frame; ++k)
                    sum += (double) out[from + k] * out[from + k];
                return std::sqrt (sum / (double) frame);
            };
            double during = 0.0, rings = 0.0;
            for (size_t i = noteStart; i + frame <= noteEnd; i += frame)
                during = juce::jmax (during, level (i));
            for (size_t i = noteEnd; i + frame <= out.size(); i += frame)
                if (level (i) > during * 0.001)
                    rings = (double) (i + frame - noteEnd) / fs;
            const double told = p.getTailLengthSeconds();
            const juce::String where = position > 0.5f ? "after the cabinet" : "in front of the amp";
            std::cout << "tail: the phaser " << where << ", eight stages at full depth and feedback, rings for " << juce::String (rings, 2)
                      << " s, the host is told " << juce::String (told, 2) << " s" << std::endl;
            check (during > 1.0e-4 && told >= rings, "the phaser " + where + " rings for " + juce::String (rings, 2) + " s but the host is told the tail is " + juce::String (told, 2) + " s");
            check (told - bare > 1.0, "the phaser at its longest adds only " + juce::String (told - bare, 2) + " s to the tail");
        }
        setParam (p, "phaserOn", 0.0f);
        check (std::abs (p.getTailLengthSeconds() - bare) < 1.0e-9, "a phaser that is switched off still counts towards the tail");
    }

    // A long impulse response in a cabinet slot rings for its own length.
    {
        auto& proc = dynamic_cast<LeviathanProcessor&> (p);
        juce::AudioBuffer<float> ir (1, 72000);   // a click and, a second and a half later, its echo
        ir.clear();
        ir.setSample (0, 0, 0.5f);
        ir.setSample (0, 71999, 0.5f);
        const auto file = writeTestIR (ir, 48000.0);
        proc.setUserIR (0, file);
        setParam (p, "cabA", (float) LeviathanProcessor::userCabIndex());
        proc.refreshNow();   // as the plug-in's timer does within a fifteenth of a second
        const double told = covered ("a cabinet file a second and a half long", 4.0);
        check (told > 1.5 && told < 2.0, "a 1.5 s cabinet file gives a tail of " + juce::String (told, 2) + " s");
        setParam (p, "irBypass", 1.0f);
        check (p.getTailLengthSeconds() < 0.5, "with IR BYPASS on the cabinet file still counts towards the tail");
        proc.setUserIR (0, {});
        file.deleteFile();
    }
    p.setCurrentProgram (0);
    p.prepareToPlay (fs, block);
}

// Everything that can be checked by ear's stand-in: audio through the plug-in and its parts.
void audioChecks (juce::AudioProcessor& processor)
{
    auto* p = &processor;

    presetLevelTests (*p, false);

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
    programOrderTests (*p);
    hostProgramTests();
    channelTests();
    compressorTests();
    graphicEqTests();
    chorusDelayTests();
    tunerTests();
    transposeTests();
    userPresetTests (*p);
    nonNumberTests (*p);
    cabinetTests (*p);
    cabinetLoadingTests();
    footswitchTests();
    switchTests();
    clipLatchTests (*p);
    startupTests();
    standbyTests (*p);
    layoutTests (*p);
    tailTests (*p);
    oldSessionTests (*p);
    tempoTests (*p);
    unitTests (*p);
    calibrationTests (*p);
    legalTests();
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

}

AmpPanel* panelOf (juce::AudioProcessorEditor& editor)
{
    for (auto* child : editor.getChildren())
        if (auto* panel = dynamic_cast<AmpPanel*> (child))
            return panel;
    return nullptr;
}

// Tooltips: every control says what it is, shows its present setting and explains itself.
// The About box: opened by the info button, it shows the license and the credits, and closes again.
void aboutTests (LeviathanEditor& editor)
{
    auto* panel = panelOf (editor);
    auto* info = dynamic_cast<juce::Button*> (panel->findChildWithID ("about"));
    auto* box = panel->findChildWithID ("aboutBox");
    check (info != nullptr && box != nullptr, "the info button or the About box is missing");
    if (info == nullptr || box == nullptr)
        return;
    check (editor.aboutPage() == -1 && ! box->isVisible(), "the About box is open before anyone asked for it");

    auto* viewer = dynamic_cast<juce::TextEditor*> (box->findChildWithID ("aboutViewer"));
    auto* link = dynamic_cast<juce::HyperlinkButton*> (box->findChildWithID ("aboutSource"));
    auto* licenseTab = dynamic_cast<juce::Button*> (box->findChildWithID ("aboutLicense"));
    auto* creditsTab = dynamic_cast<juce::Button*> (box->findChildWithID ("aboutCredits"));
    auto* close = dynamic_cast<juce::Button*> (box->findChildWithID ("aboutClose"));
    check (viewer != nullptr && link != nullptr && licenseTab != nullptr && creditsTab != nullptr && close != nullptr, "the About box lacks a part");
    if (viewer == nullptr || link == nullptr || licenseTab == nullptr || creditsTab == nullptr || close == nullptr)
        return;

    info->onClick();
    check (editor.aboutPage() == 0 && box->isVisible() && box->getBounds() == panel->getLocalBounds()
               && panel->getChildComponent (panel->getNumChildComponents() - 1) == box,
           "the info button does not put the About box over the whole amp");
    const auto address = link->getURL().toString (false);
    check (link->isVisible() && address == JucePlugin_ManufacturerWebsite && address.startsWith ("https://") && ! viewer->isVisible(),
           "the About page does not link to the source code: \"" + address + "\"");

    licenseTab->onClick();
    check (editor.aboutPage() == 1 && viewer->isVisible() && viewer->isReadOnly() && ! link->isVisible() && licenseTab->getToggleState()
               && viewer->getText() == AmpPanel::legalText (1),
           "LICENSE does not show the license");
    creditsTab->onClick();
    check (editor.aboutPage() == 2 && viewer->isVisible() && creditsTab->getToggleState() && ! licenseTab->getToggleState()
               && viewer->getText() == AmpPanel::legalText (2),
           "CREDITS does not show the credits");
    creditsTab->onClick();   // the lit tab leads back
    check (editor.aboutPage() == 0 && ! viewer->isVisible() && link->isVisible() && ! creditsTab->getToggleState(), "the lit tab does not lead back to the About page");
    close->onClick();
    check (editor.aboutPage() == -1 && ! box->isVisible(), "CLOSE does not close the About box");

    editor.showAbout (2);
    check (editor.aboutPage() == 2 && viewer->getText() == AmpPanel::legalText (2), "the About box does not open on the page asked for");
    check (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && editor.aboutPage() == -1, "Esc does not close the About box");
}

// The preset menu: every factory preset once, under the one heading of its genre, each entry choosing its own
// program. (The newer presets follow the released ones in the program list, whatever their genre.)
// The tuner over the amp face: its two controls are real buttons, Esc closes it, and it shows no note once the
// audio has stopped.
void tunerUiTests (LeviathanEditor& editor, juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* panel = panelOf (editor);
    auto* tuner = panel->findChildWithID ("tuner");
    auto* mute = tuner != nullptr ? dynamic_cast<juce::Button*> (tuner->findChildWithID ("tunerMute")) : nullptr;
    auto* close = tuner != nullptr ? dynamic_cast<juce::Button*> (tuner->findChildWithID ("tunerClose")) : nullptr;
    check (tuner != nullptr && mute != nullptr && close != nullptr, "the tuner's OUTPUT MUTED and CLOSE controls are not buttons");
    if (tuner == nullptr || mute == nullptr || close == nullptr)
        return;

    p.setCurrentProgram (0);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    int sample = 0;
    const auto play = [&] (int ticks, double hz = 110.0)   // a low A, with the editor's timer going at its 30 times a second
    {
        for (int tick = 0; tick < ticks; ++tick)
        {
            for (int b = 0; b < 3; ++b)
            {
                for (int i = 0; i < 512; ++i, ++sample)
                {
                    buf.setSample (0, i, stringTone (hz, sample, 48000.0));
                    buf.setSample (1, i, buf.getSample (0, i));
                }
                p.processBlock (buf, midi);
            }
            editor.refreshNow();
        }
    };

    panel->showTuner (true);
    play (2);
    check (tuner->isVisible() && mute->isShowing() == close->isShowing() && mute->isVisible() && close->isVisible(), "the tuner's buttons do not show with it");
    check (mute->getBounds() == juce::Rectangle<int> (16, 14, 150, 22) && close->getBounds() == juce::Rectangle<int> (tuner->getWidth() - 96, 14, 80, 22),
           "the tuner's buttons have moved");

    // Within reach of the keyboard and of a screen reader: focusable, named, and answering the Return key.
    for (auto* b : { mute, close })
    {
        check (b->getWantsKeyboardFocus() && b->isAccessible() && b->getTitle().isNotEmpty() && b->getButtonText().isNotEmpty(),
               "the tuner's " + b->getComponentID() + " button cannot be focused or has no name");
        check (static_cast<juce::Component*> (b)->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)),
               "the tuner's " + b->getComponentID() + " button does not answer the Return key");
    }
    check (tuner->getTitle() == "Tuner" && tuner->isFocusContainer(), "the tuner display has no name for a screen reader");

    // OUTPUT MUTED
    check (proc.tunerMute.load() && mute->getToggleState() && mute->getButtonText() == "OUTPUT MUTED", "the tuner does not open with the output muted");
    mute->onClick();
    play (1);
    check (! proc.tunerMute.load() && ! mute->getToggleState() && mute->getButtonText() == "OUTPUT LIVE", "the OUTPUT MUTED button does not unmute");
    mute->onClick();
    play (1);
    check (proc.tunerMute.load() && mute->getToggleState(), "the OUTPUT LIVE button does not mute again");

    // The reading, and what becomes of it when the host stops sending audio.
    play (20);
    check (panel->tunerReading() == "A2, in tune", "the tuner reads \"" + panel->tunerReading() + "\" for a low A");
    check (tuner->getDescription() == panel->tunerReading(), "a screen reader is told \"" + tuner->getDescription() + "\"");
    for (int tick = 0; tick < 12; ++tick)
        editor.refreshNow();   // the editor's timer goes on, the audio does not
    check (panel->tunerReading().isEmpty(), "with the audio stopped the tuner still shows \"" + panel->tunerReading() + "\"");
    check (tuner->getDescription() == "Play a string", "with the audio stopped a screen reader is told \"" + tuner->getDescription() + "\"");
    play (20);
    check (panel->tunerReading() == "A2, in tune", "the tuner does not read again when the audio comes back");

    // CLOSE, and Esc.
    close->onClick();
    check (! proc.tunerOn.load() && ! tuner->isVisible() && ! panel->tunerShown(), "the tuner's CLOSE button does not close it");
    check (! editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) || editor.isFilling(), "Esc is taken with nothing to close");
    panel->showTuner (true);
    check (panel->tunerReading().isEmpty(), "the tuner opens showing the note from last time");
    check (editor.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! proc.tunerOn.load() && ! tuner->isVisible(), "Esc does not close the tuner");
    editor.refreshNow();

    // Closed on one string and opened again on another: at no point does it show the note of the last time, which
    // what it had gathered then, joined to the first of the new sound, could still read as.
    panel->showTuner (true);
    play (30);
    check (panel->tunerReading() == "A2, in tune", "test set-up: the tuner reads \"" + panel->tunerReading() + "\" for a low A");
    for (int b = 0; b < 3; ++b)   // a last moment of the A, heard but not yet read as the tuner closes
    {
        for (int i = 0; i < 512; ++i, ++sample)
        {
            buf.setSample (0, i, stringTone (110.0, sample, 48000.0));
            buf.setSample (1, i, buf.getSample (0, i));
        }
        p.processBlock (buf, midi);
    }
    panel->showTuner (false);
    play (10, 164.81);            // the tuner is closed: it hears none of this
    panel->showTuner (true);
    juce::StringArray shown;
    const auto silence = [&] (int ticks)
    {
        for (int tick = 0; tick < ticks; ++tick)
        {
            for (int b = 0; b < 3; ++b)
            {
                buf.clear();
                p.processBlock (buf, midi);
            }
            editor.refreshNow();
            shown.addIfNotAlreadyThere (panel->tunerReading());
        }
    };
    silence (6);                  // opened with nothing played: nothing to show, least of all the A
    check (shown.joinIntoString ("").isEmpty(), "opened again with nothing played the tuner shows: " + shown.joinIntoString (" | "));
    for (int tick = 0; tick < 30; ++tick)
    {
        play (1, 164.81);
        shown.addIfNotAlreadyThere (panel->tunerReading());
    }
    check (! shown.joinIntoString (" ").contains ("A2"), "opened again on another string the tuner shows: " + shown.joinIntoString (" | "));
    check (panel->tunerReading() == "E3, in tune", "opened again on an E the tuner reads \"" + panel->tunerReading() + "\"");
    panel->showTuner (false);
    editor.refreshNow();
}

// The curve on the cabinet page is worked out from all of a loaded impulse response, not its first third of a second.
void cabGraphTests (LeviathanEditor& editor, juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* panel = panelOf (editor);
    p.setCurrentProgram (0);

    // A click and an echo of half its size 20000 samples on: every 2.4 Hz the two add up or cancel, so the true
    // response swings over 9.5 dB. Without the echo it would be a flat line.
    const int echoAt = 20000;
    juce::AudioBuffer<float> ir (1, echoAt + 1);
    ir.clear();
    ir.setSample (0, 0, 0.5f);
    ir.setSample (0, echoAt, 0.25f);
    const auto file = writeTestIR (ir, 48000.0);
    proc.setUserIR (0, file);
    setParam (p, "cabA", (float) LeviathanProcessor::userCabIndex());
    p.prepareToPlay (48000.0, 512);
    editor.showView (2);
    editor.refreshNow();
    check (proc.cabUsesFile (0), "the test impulse response was not taken");

    float worst = 0.0f, lowest = 1000.0f, highest = -1000.0f;
    for (int i = 0; i < AmpPanel::cabGraphPoints; ++i)
    {
        const double w = juce::MathConstants<double>::twoPi * (double) AmpPanel::cabGraphHz (i) / 48000.0;
        const auto response = 0.5 + 0.25 * std::polar (1.0, -w * (double) echoAt);
        const float expected = (float) (20.0 * std::log10 (std::abs (response) * 0.125 / std::sqrt (0.3125)) + 10.0);
        const float shown = panel->cabGraphDb (0, i);
        worst = juce::jmax (worst, std::abs (shown - expected));
        lowest = juce::jmin (lowest, shown);
        highest = juce::jmax (highest, shown);
    }
    check (worst < 0.02f, "the cabinet graph is up to " + juce::String (worst, 2) + " dB away from the response of the whole impulse response");
    check (highest - lowest > 8.0f, "the cabinet graph leaves out an echo 417 ms into the file: its curve spans only "
                                    + juce::String (highest - lowest, 2) + " dB");

    // Silence in front of the file and behind it is not part of what plays.
    juce::AudioBuffer<float> padded (1, 4000 + echoAt + 1 + 6000);
    padded.clear();
    padded.copyFrom (0, 4000, ir, 0, 0, echoAt + 1);
    const auto file2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-test-ir-padded.wav");
    writeTestIR (padded, 48000.0).moveFileTo (file2);
    std::array<float, (size_t) AmpPanel::cabGraphPoints> before {};
    for (int i = 0; i < AmpPanel::cabGraphPoints; ++i)
        before[(size_t) i] = panel->cabGraphDb (0, i);
    proc.setUserIR (0, file2);
    proc.refreshNow();
    editor.refreshNow();
    float moved = 0.0f;
    for (int i = 0; i < AmpPanel::cabGraphPoints; ++i)
        moved = juce::jmax (moved, std::abs (panel->cabGraphDb (0, i) - before[(size_t) i]));
    check (moved < 0.02f, "silence around an impulse response moves the cabinet graph by " + juce::String (moved, 2) + " dB");

    // A file changed on disk and loaded again keeps its name: the graph has to follow what now plays. The same
    // file with nothing but a single click in it is a flat line.
    juce::AudioBuffer<float> click (1, 64);
    click.clear();
    click.setSample (0, 0, 0.5f);
    writeTestIR (click, 48000.0).moveFileTo (file2);   // replaces the padded one
    proc.setUserIR (0, file2);
    proc.refreshNow();
    editor.refreshNow();
    float low = 1000.0f, high = -1000.0f;
    for (int i = 0; i < AmpPanel::cabGraphPoints; ++i)
    {
        low = juce::jmin (low, panel->cabGraphDb (0, i));
        high = juce::jmax (high, panel->cabGraphDb (0, i));
    }
    check (high - low < 0.02f, "the cabinet graph still shows a file's old contents after it was changed and loaded again: its curve spans "
                               + juce::String (high - low, 2) + " dB where a single click is flat");

    // A file made at another rate than the session's. The convolver brings it to the session's rate with a plain
    // interpolator, which dulls the top and with that changes the level it then sets: a bright file, as this burst
    // of noise is, comes out some 2 dB louder than an ideal change of rate would make it. The graph has to show what
    // is heard, so it is held against the response of a convolver given the same file: 44.1 kHz in this 48 kHz session.
    juce::AudioBuffer<float> burst (1, 2400);
    {
        juce::Random r (7);
        for (int k = 0; k < burst.getNumSamples(); ++k)
            burst.setSample (0, k, 0.5f * (r.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) k / 260.0f));
    }
    const auto file3 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-test-ir-441.wav");
    writeTestIR (burst, 44100.0).moveFileTo (file3);
    proc.setUserIR (0, file3);
    proc.refreshNow();
    editor.refreshNow();
    {
        juce::AudioBuffer<float> asWritten;   // what the file holds, after its trip through 24 bits or whatever it is
        double fileRate = 0.0;
        check (LeviathanProcessor::readImpulseResponse (file3, asWritten, fileRate) && std::abs (fileRate - 44100.0) < 0.5,
               "test set-up: the 44.1 kHz impulse response cannot be read back");

        using C = juce::dsp::Convolution;
        C conv;
        conv.loadImpulseResponse (std::move (asWritten), 44100.0, C::Stereo::no, C::Trim::yes, C::Normalise::yes);
        conv.prepare ({ 48000.0, 4096, 2 });
        juce::AudioBuffer<float> played (2, 4096);
        played.clear();
        played.setSample (0, 0, 1.0f);
        played.setSample (1, 0, 1.0f);
        juce::dsp::AudioBlock<float> block (played);
        conv.process (juce::dsp::ProcessContextReplacing<float> (block));

        float apart = 0.0f;
        for (int i = 0; i < AmpPanel::cabGraphPoints; ++i)
        {
            const double w = juce::MathConstants<double>::twoPi * (double) AmpPanel::cabGraphHz (i) / 48000.0;
            std::complex<double> sum = 0.0;
            for (int k = 0; k < played.getNumSamples(); ++k)
                sum += (double) played.getSample (0, k) * std::polar (1.0, -w * (double) k);
            apart = juce::jmax (apart, std::abs (panel->cabGraphDb (0, i) - (float) (20.0 * std::log10 (std::abs (sum)) + 10.0)));
        }
        check (proc.cabUsesFile (0) && apart < 0.05f, "the graph of a 44.1 kHz file in a 48 kHz session is up to " + juce::String (apart, 2)
                                                      + " dB away from what the convolver plays");
    }

    proc.setUserIR (0, {});
    file.deleteFile();
    file2.deleteFile();
    file3.deleteFile();
    p.setCurrentProgram (0);
    p.prepareToPlay (48000.0, 512);
    editor.showView (0);
    editor.refreshNow();
}

// A session or preset names its impulse response by where the file was. When the file is not there, or cannot be
// read, the first cabinet plays in its place: the button has to say so, not go back to LOAD IR as if nothing had
// been chosen.
void missingIrTests (LeviathanEditor& editor, juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* panel = panelOf (editor);
    auto* button = dynamic_cast<juce::TextButton*> (panel->findChildWithID ("loadIRA"));
    check (button != nullptr, "the impulse response button of cabinet A is missing");
    if (button == nullptr)
        return;
    const auto shown = [&] { proc.refreshNow(); editor.refreshNow(); return button->getButtonText(); };

    p.setCurrentProgram (0);
    p.prepareToPlay (48000.0, 512);
    editor.showView (2);
    check (shown() == "LOAD IR" && ! proc.userIRFailed (0), "with no impulse response chosen the button reads \"" + button->getButtonText() + "\"");

    const auto gone = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-test-ir-gone.wav");
    gone.deleteFile();
    proc.setUserIR (0, gone);
    setParam (p, "cabA", (float) LeviathanProcessor::userCabIndex());
    check (shown() == "MISSING", "the button of an impulse response that is not there reads \"" + button->getButtonText() + "\"");
    check (proc.userIRFailed (0) && ! proc.cabUsesFile (0), "an impulse response that is not there is not reported");
    check (button->getTitle().contains ("missing"), "a screen reader is not told that the impulse response is missing: \"" + button->getTitle() + "\"");
    auto tip = panel->tipFor (*button);
    check (tip.contains (gone.getFullPathName()) && tip.contains ("was not found") && tip.contains (lev::cabVoicings()[0].name),
           "the tooltip of a missing impulse response does not say which file, or what plays instead: " + tip);

    setParam (p, "cabA", 3.0f);   // with another cabinet chosen the file is not wanted, and nothing is amiss
    check (shown() == "LOAD IR" && ! proc.userIRFailed (0), "a missing file that is not in use is reported: \"" + button->getButtonText() + "\"");
    setParam (p, "cabA", (float) LeviathanProcessor::userCabIndex());

    gone.replaceWithText ("this is no impulse response");
    proc.setUserIR (0, gone);
    check (shown() == "UNREADABLE" && proc.userIRFailed (0), "the button of a file that is no impulse response reads \"" + button->getButtonText() + "\"");
    tip = panel->tipFor (*button);
    check (tip.contains ("could not be read"), "the tooltip of an unreadable impulse response does not say so: " + tip);

    const auto good = writeTestIR (lev::makeCabIR (2, 48000.0, lev::MicSetup()), 48000.0);
    proc.setUserIR (0, good);
    check (shown() == good.getFileNameWithoutExtension() && ! proc.userIRFailed (0) && proc.cabUsesFile (0),
           "a file chosen in place of the missing one is not taken: the button reads \"" + button->getButtonText() + "\"");
    check (button->getTitle() == "Impulse response A", "the button's name for a screen reader is \"" + button->getTitle() + "\"");

    proc.setUserIR (0, {});
    gone.deleteFile();
    good.deleteFile();
    p.setCurrentProgram (0);
    p.prepareToPlay (48000.0, 512);
    editor.showView (0);
    editor.refreshNow();
}

void presetMenuTests (LeviathanEditor& editor, juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* box = dynamic_cast<juce::ComboBox*> (panelOf (editor)->findChildWithID ("presets"));
    check (box != nullptr, "the preset menu is missing");
    if (box == nullptr)
        return;

    const int total = LeviathanProcessor::getNumFactoryPresets();
    juce::StringArray headings, listed;
    juce::String heading;
    bool oneHeadingEach = true, rightPlace = true;
    for (juce::PopupMenu::MenuItemIterator it (*box->getRootMenu()); it.next();)
    {
        const auto& item = it.getItem();
        if (item.isSectionHeader)
        {
            heading = item.text;
            oneHeadingEach = oneHeadingEach && ! headings.contains (heading);
            headings.add (heading);
        }
        else if (item.itemID >= 1 && item.itemID <= total)
        {
            const int program = item.itemID - 1;
            rightPlace = rightPlace && item.text == LeviathanProcessor::getFactoryPresetName (program)
                         && heading == proc.getProgramGenre (program).toUpperCase();
            listed.add (item.text);
        }
    }
    check (oneHeadingEach, "a genre has two headings in the preset menu");
    check (rightPlace, "a preset menu entry sits under the wrong heading or chooses another program");
    check (listed.size() == total,
           "the preset menu lists " + juce::String (listed.size()) + " of the " + juce::String (total) + " factory presets");
    check (listed.indexOf ("Cowboy Scoop") == listed.indexOf ("Teutonic Saw") + 1, "Cowboy Scoop is not listed with the other thrash presets");

    int cowboy = -1;
    for (int program = 0; program < total; ++program)
        if (LeviathanProcessor::getFactoryPresetName (program) == "Cowboy Scoop")
            cowboy = program;
    check (cowboy >= releasedPrograms().size(), "test set-up: Cowboy Scoop should be one of the presets added since 0.1.0");
    box->setSelectedId (cowboy + 1, juce::sendNotificationSync);   // as choosing it in the list does
    check (p.getCurrentProgram() == cowboy && proc.getCurrentFactoryPreset() == cowboy && box->getText() == "Cowboy Scoop",
           "choosing Cowboy Scoop in the menu selects " + p.getProgramName (p.getCurrentProgram()) + " and shows " + box->getText());
    box->setSelectedId (1, juce::sendNotificationSync);
    check (p.getCurrentProgram() == 0 && box->getText() == "Default", "choosing Default in the menu does not go back to it");

    // In a VST3 host the list of programs stops where 0.1.0's did (see hostProgramTests). The menu lists every
    // preset there all the same, and choosing one of the newer ones loads it and leaves the host's program alone.
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        std::unique_ptr<juce::AudioProcessor> hosted (createPluginFilter());
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        auto& vst3 = dynamic_cast<LeviathanProcessor&> (*hosted);
        std::unique_ptr<juce::AudioProcessorEditor> hostedEditor (hosted->createEditor());
        auto* menu = dynamic_cast<juce::ComboBox*> (panelOf (*hostedEditor)->findChildWithID ("presets"));
        check (menu != nullptr && hosted->getNumPrograms() == releasedPrograms().size(), "test set-up: no menu, or a VST3 host is given the whole list");
        if (menu != nullptr)
        {
            int inMenu = 0;
            for (juce::PopupMenu::MenuItemIterator it (*menu->getRootMenu()); it.next();)
                inMenu += it.getItem().itemID >= 1 && it.getItem().itemID <= total && ! it.getItem().isSectionHeader ? 1 : 0;
            check (inMenu == total, "in a VST3 host the preset menu lists " + juce::String (inMenu) + " of the " + juce::String (total) + " factory presets");

            hosted->setCurrentProgram (5);
            menu->setSelectedId (cowboy + 1, juce::sendNotificationSync);
            check (vst3.getCurrentFactoryPreset() == cowboy && menu->getText() == "Cowboy Scoop" && hosted->getCurrentProgram() == 5,
                   "in a VST3 host, choosing Cowboy Scoop in the menu leaves preset " + juce::String (vst3.getCurrentFactoryPreset()) + ", shows "
                   + menu->getText() + " and tells the host program " + juce::String (hosted->getCurrentProgram()));
            menu->setSelectedId (9, juce::sendNotificationSync);
            check (vst3.getCurrentFactoryPreset() == 8 && hosted->getCurrentProgram() == 8 && menu->getText() == releasedPrograms()[8],
                   "in a VST3 host, choosing an older preset in the menu does not make it the host's program");
        }
    }
}

void tipTests (LeviathanEditor& editor, juce::AudioProcessor& p)
{
    auto& proc = dynamic_cast<LeviathanProcessor&> (p);
    auto* panel = panelOf (editor);
    int controls = 0;
    for (auto* child : panel->getChildren())
    {
        if (dynamic_cast<juce::Slider*> (child) == nullptr && dynamic_cast<juce::Button*> (child) == nullptr
            && dynamic_cast<juce::ComboBox*> (child) == nullptr && dynamic_cast<juce::Label*> (child) == nullptr)
            continue;
        ++controls;
        const auto id = child->getComponentID();
        auto* client = dynamic_cast<juce::TooltipClient*> (child);
        const auto own = client != nullptr ? client->getTooltip() : juce::String();
        check (own.isNotEmpty(), "control \"" + (id.isNotEmpty() ? id : child->getName()) + "\" has no tooltip of its own");

        // What a screen reader calls it: a slider or a list box by its title alone, a button by its title or else
        // its lettering. Footswitches and knobs have no lettering.
        auto* button = dynamic_cast<juce::Button*> (child);
        const auto called = child->getTitle().isNotEmpty() || button == nullptr ? child->getTitle() : button->getButtonText();
        check (called.isNotEmpty(), "control \"" + (id.isNotEmpty() ? id : child->getName()) + "\" has no name for a screen reader");
        if (id.isEmpty())
            continue;   // the full-screen arrows: their tooltip is all there is to say

        const auto tip = panel->tipFor (*child);
        const auto heading = tip.upToFirstOccurrenceOf ("\n", false, false), text = tip.fromFirstOccurrenceOf ("\n", false, false);
        check (tip.contains ("\n") && heading.length() > 2 && text.length() > 15 && text == own,
               "control \"" + id + "\" has no proper tooltip: \"" + tip + "\"");
        if (auto* param = proc.apvts.getParameter (id.startsWith ("channel") ? "channel" : id))
            check (heading.endsWith (": " + param->getCurrentValueAsText()), "the tooltip of \"" + id + "\" does not show its setting: \"" + heading + "\"");
    }
    check (controls >= 100, "only " + juce::String (controls) + " controls were found on the panel");

    auto headingOf = [panel] (const char* id)
    {
        auto* c = panel->findChildWithID (id);
        return c != nullptr ? panel->tipFor (*c).upToFirstOccurrenceOf ("\n", false, false) : juce::String ("missing");
    };
    setParam (p, "delayTime", 0.65f);
    check (headingOf ("delayTime") == "Delay Time: 331 ms", "tooltip heading reads \"" + headingOf ("delayTime") + "\"");
    setParam (p, "delayTime", 0.0f);
    check (headingOf ("delayTime") == "Delay Time: 20.0 ms", "a tooltip does not follow its control: \"" + headingOf ("delayTime") + "\"");
    setParam (p, "delayTime", 0.65f);
    check (headingOf ("punish") == "Overdrive: Off" && headingOf ("amplitude") == "Cabinet Level: 0.0 dB",
           "tooltip headings read \"" + headingOf ("punish") + "\" and \"" + headingOf ("amplitude") + "\"");
    check (headingOf ("channel1") == "Channel: Lead" && headingOf ("tempo").startsWith ("Tempo: ") && headingOf ("tempo").endsWith (" BPM"),
           "tooltip headings read \"" + headingOf ("channel1") + "\" and \"" + headingOf ("tempo") + "\"");
    check (headingOf ("presets") == "Preset: Default" && headingOf ("loadIRB") == "Impulse response B: none loaded",
           "tooltip headings read \"" + headingOf ("presets") + "\" and \"" + headingOf ("loadIRB") + "\"");

    auto titleOf = [panel] (const char* id)
    {
        auto* c = panel->findChildWithID (id);
        return c != nullptr ? c->getTitle() : juce::String ("missing");
    };
    check (titleOf ("chorusOn") == "Chorus" && titleOf ("delayOn") == "Delay" && titleOf ("compOn") == "Compressor" && titleOf ("eqOn") == "Equaliser"
           && titleOf ("gateOn") == "Suppressor" && titleOf ("reverbOn") == "Reverb",
           "footswitches are called \"" + titleOf ("chorusOn") + "\", \"" + titleOf ("delayOn") + "\", \"" + titleOf ("compOn") + "\", \""
           + titleOf ("eqOn") + "\", \"" + titleOf ("gateOn") + "\" and \"" + titleOf ("reverbOn") + "\"");
    check (titleOf ("gain") == "Preamp Gain" && titleOf ("cabA") == "Cabinet A" && titleOf ("channel1") == "Channel: Crunch"
           && titleOf ("presets") == "Preset" && titleOf ("amplitude") == "Cabinet Level" && titleOf ("loadIRA") == "Impulse response A",
           "controls are called \"" + titleOf ("gain") + "\", \"" + titleOf ("cabA") + "\", \"" + titleOf ("channel1") + "\", \""
           + titleOf ("presets") + "\", \"" + titleOf ("amplitude") + "\" and \"" + titleOf ("loadIRA") + "\"");

    // The text of a list box is a component of its own, and the mouse lands on that.
    if (auto* box = panel->findChildWithID ("routing"))
        check (box->getNumChildComponents() > 0 && panel->tipFor (*box->getChildComponent (0)) == panel->tipFor (*box),
               "a list box's text does not bring up the list box's tooltip");
    check (panel->tipFor (*panel).isEmpty() || panel->tipFor (*panel).contains ("level"), "the panel's own tooltip is not about a meter");
}

// Builds the editor, checks how it behaves and saves a picture of every page to `dir`.
void renderUi (juce::AudioProcessor& processor, const juce::File& dir)
{
    auto* p = &processor;
    {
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

        // A moment of playing, so the meters and reduction bars show something, then one tick of the editor's timer.
        p->prepareToPlay (48000.0, 512);
        auto play = [&]
        {
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            for (int b = 0; b < 30; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float x = 0.5f * stringTone (110.0, b * 512 + i, 48000.0);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                p->processBlock (buf, midi);
            }
            editor->refreshNow();
        };

        presetMenuTests (*editor, *p);
        tipTests (*editor, *p);
        aboutTests (*editor);
        tunerUiTests (*editor, *p);
        cabGraphTests (*editor, *p);
        missingIrTests (*editor, *p);
        {
            const char* const files[] = { "about.png", "about-license.png", "about-credits.png" };
            for (int page = 0; page < 3; ++page)
            {
                editor->showAbout (page);
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), files[page]);
            }
            editor->showAbout (-1);
        }
        {
            // A tooltip as hovering brings it up: on the preamp knob (top half, so it opens below and to the right).
            const auto without = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            editor->showTip ("gain");
            const auto with = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
            int changed = 0;
            for (int y = 0; y < with.getHeight(); y += 2)
                for (int x = 0; x < with.getWidth(); x += 2)
                    changed += with.getPixelAt (x, y) != without.getPixelAt (x, y) ? 1 : 0;
            check (changed > 2000 && changed < 20000, "showing a tooltip changed " + juce::String (changed) + " sampled pixels");
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "tooltip.png");
            editor->showTip ({});
        }

        // CAL: three seconds of listening (90 ticks of the editor's timer), then INPUT is set and the bar says so.
        {
            auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
            auto* cal = dynamic_cast<juce::Button*> (panelOf (*editor)->findChildWithID ("cal"));
            auto input = [&proc] { return proc.apvts.getRawParameterValue ("input")->load(); };
            check (cal != nullptr && cal->isVisible() && cal->onClick != nullptr, "the CAL button is missing");
            if (cal != nullptr && cal->onClick != nullptr)
            {
                cal->onClick();   // as a click does
                check (proc.isCalibrating() && cal->getToggleState(), "CAL does not start listening");
                play();
                const float heard = proc.calibrationPeakDb();
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "cal.png");
                for (int tick = 0; tick < 88; ++tick)
                    editor->refreshNow();
                check (proc.isCalibrating() && std::abs (input()) < 0.01f, "CAL stops listening before its three seconds are up");
                editor->refreshNow();
                check (! proc.isCalibrating() && ! cal->getToggleState(), "CAL is still listening after three seconds");
                check (heard > -40.0f && std::abs (input() - (-12.0f - heard)) < 0.06f,
                       "CAL heard " + juce::String (heard, 1) + " dBFS and set INPUT to " + juce::String (input(), 1) + " dB");
                const auto setTo = proc.apvts.getParameter ("input")->getCurrentValueAsText();
                check (std::abs (input()) > 1.0f && panelOf (*editor)->calibrationReport() == "INPUT SET TO " + setTo,
                       "after CAL set INPUT to " + setTo + " the bar reads \"" + panelOf (*editor)->calibrationReport() + "\"");
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "cal-done.png");

                setParam (*p, "input", 2.0f);
                cal->onClick();
                play();
                cal->onClick();   // a second press calls it off
                for (int tick = 0; tick < 120; ++tick)
                    editor->refreshNow();
                check (! proc.isCalibrating() && std::abs (input() - 2.0f) < 0.01f, "calling CAL off still changed INPUT");

                cal->onClick();   // nothing is played
                for (int tick = 0; tick < 95; ++tick)
                    editor->refreshNow();
                check (! proc.isCalibrating() && std::abs (input() - 2.0f) < 0.01f, "CAL changed INPUT with nothing played");
                for (int tick = 0; tick < 120; ++tick)
                    editor->refreshNow();
                setParam (*p, "input", 0.0f);
            }
        }

        static const char* const files[] = { "front.png", "rear.png", "cab.png", "pedals.png", "pedals2.png" };
        for (int v = 0; v < AmpPanel::numViews; ++v)
        {
            if (v == 2)   // cabinet page: a ribbon further back on B, blended in, with both cuts set
            {
                setParam (*p, "cabB", 3.0f);        setParam (*p, "cabMix", 0.4f);
                setParam (*p, "micB", 1.0f);        setParam (*p, "micPosB", 0.7f);     setParam (*p, "micDistB", 0.5f);
                setParam (*p, "cabLoCut", 0.5f);    setParam (*p, "cabHiCut", 0.75f);
                p->prepareToPlay (48000.0, 512);
            }
            editor->showView (v);
            play();
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), files[v]);
            if (v == 2)
            {
                // The same page with an impulse response loaded into A: its mic controls rest.
                auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
                const auto file = writeTestIR (lev::makeCabIR (5, 44100.0, mic (2, 0.6f, 0.8f)), 44100.0);
                proc.setUserIR (0, file);
                setParam (*p, "cabA", (float) LeviathanProcessor::userCabIndex());
                p->prepareToPlay (48000.0, 512);
                play();
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "cab-file.png");

                // ...and with a file that a session names but that is not there.
                proc.setUserIR (0, juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("leviathan-ir-that-is-not-there.wav"));
                p->prepareToPlay (48000.0, 512);
                play();
                save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "cab-missing.png");
                proc.setUserIR (0, {});
                file.deleteFile();
                p->setCurrentProgram (0);
                p->prepareToPlay (48000.0, 512);
            }
        }

        // A clip lamp lights for an overload that was over before the editor looked, and goes out again.
        {
            auto* panel = panelOf (*editor);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            const auto block = [&] (float level)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float v = level * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) i / 48000.0);
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                p->processBlock (buf, midi);
            };
            setParam (*p, "input", 0.0f);
            for (int tick = 0; tick < 60; ++tick)
            {
                block (0.02f);
                editor->refreshNow();
            }
            check (! panel->clipLampLit (0), "the input clip lamp is lit with nothing near full scale");
            block (1.2f);
            block (0.02f);
            block (0.02f);
            editor->refreshNow();
            check (panel->clipLampLit (0), "the input clip lamp misses an overload one block long");
            for (int tick = 0; tick < 60; ++tick)
            {
                block (0.02f);
                editor->refreshNow();
            }
            check (! panel->clipLampLit (0), "the input clip lamp stays lit two seconds after the overload");
        }

        // Tempo controls: no metronome switch inside a host; the delay's TIME rests while it follows the tempo;
        // a host's tempo is shown and cannot be changed from here.
        {
            auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
            auto* panel = panelOf (*editor);
            auto* click = panel->findChildWithID ("click");
            auto* tap = panel->findChildWithID ("tap");
            auto* box = dynamic_cast<juce::Label*> (panel->findChildWithID ("tempo"));
            auto* time = panel->findChildWithID ("delayTime");
            check (click != nullptr && tap != nullptr && box != nullptr && time != nullptr, "tempo controls are missing from the editor");
            check (! click->isVisible() && tap->isVisible() && box->isVisible(), "the metronome switch shows inside a host");

            setParam (*p, "delaySync", 2.0f);
            editor->refreshNow();
            check (! time->isEnabled(), "the delay's TIME knob stays live while the delay follows the tempo");
            setParam (*p, "delaySync", 0.0f);
            editor->refreshNow();
            check (time->isEnabled(), "the delay's TIME knob stays off with the delay set free");

            proc.setTempo (93.5f);
            play();
            check (box->isEnabled() && tap->isEnabled() && box->getText() == "93.5", "the tempo box shows " + box->getText() + " for 93.5 BPM");

            // From the keyboard: the box takes the focus, so it has to do something with it. The arrow keys move
            // the tempo a beat a minute, and Return opens the box for typing, as a double click does.
            auto* keys = static_cast<juce::Component*> (box);
            check (box->getWantsKeyboardFocus(), "the tempo box cannot be reached with the keyboard");
            check (keys->keyPressed (juce::KeyPress (juce::KeyPress::upKey)) && juce::exactlyEqual (proc.getTempo(), 95.0f),
                   "the up arrow on the tempo box gives " + juce::String (proc.getTempo(), 1) + " BPM from 93.5");
            play();
            check (keys->keyPressed (juce::KeyPress (juce::KeyPress::downKey)) && juce::exactlyEqual (proc.getTempo(), 94.0f),
                   "the down arrow on the tempo box gives " + juce::String (proc.getTempo(), 1) + " BPM from 95");
            play();
            check (! keys->keyPressed (juce::KeyPress ('x')), "the tempo box takes keys it has no use for");
            check (! box->isBeingEdited() && keys->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)) && box->isBeingEdited(),
                   "Return does not open the tempo box for typing");
            if (auto* typing = box->getCurrentTextEditor())
            {
                typing->setText ("132", false);
                box->hideEditor (false);   // as Return in the text field does
            }
            play();
            check (! box->isBeingEdited() && juce::exactlyEqual (proc.getTempo(), 132.0f) && box->getText() == "132",
                   "a tempo typed after Return is not taken: " + juce::String (proc.getTempo(), 1) + " BPM, the box shows " + box->getText());

            FixedTempoHost host (150.0);
            p->setPlayHead (&host);
            play();
            check (! box->isEnabled() && ! tap->isEnabled() && box->getText() == "150", "a host's tempo is not shown read-only: " + box->getText());
            check (! keys->keyPressed (juce::KeyPress (juce::KeyPress::upKey)) && ! keys->keyPressed (juce::KeyPress (juce::KeyPress::returnKey))
                   && ! box->isBeingEdited() && juce::exactlyEqual (proc.getTempo(), 150.0f), "the keys still change a tempo that comes from the host");
            p->setPlayHead (nullptr);
            proc.setTempo (120.0f);
            play();
        }

        // The standalone app adds the metronome switch.
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
            std::unique_ptr<juce::AudioProcessor> app (createPluginFilter());
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
            auto& proc = dynamic_cast<LeviathanProcessor&> (*app);
            check (proc.clickAvailable(), "the standalone app is not offered the metronome");
            std::unique_ptr<juce::AudioProcessorEditor> appEditor (app->createEditor());
            auto* click = dynamic_cast<juce::Button*> (panelOf (*appEditor)->findChildWithID ("click"));
            check (click != nullptr && click->isVisible() && ! click->getToggleState() && ! proc.clickOn.load(),
                   "the standalone app's metronome switch is missing or starts switched on");
            if (click != nullptr)
                click->setToggleState (true, juce::sendNotificationSync);   // as a click on it does
            check (proc.clickOn.load(), "the metronome switch does not switch the metronome on");

            app->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            for (int b = 0; b < 30; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float x = 0.5f * stringTone (110.0, b * 512 + i, 48000.0);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                app->processBlock (buf, midi);
            }
            dynamic_cast<LeviathanEditor&> (*appEditor).refreshNow();
            save (appEditor->createComponentSnapshot (appEditor->getLocalBounds(), true, 2.0f), "standalone.png");
        }

        // Tuner over the amp face, reading a low E that is a few cents flat.
        {
            auto& proc = dynamic_cast<LeviathanProcessor&> (*p);
            editor->showView (0);
            proc.tunerOn = true;
            p->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> buf (2, 512);
            juce::MidiBuffer midi;
            for (int b = 0; b < 300; ++b)   // three seconds: long enough for the output meter to fall back under the mute
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float x = stringTone (82.41 * std::pow (2.0, -6.0 / 1200.0), b * 512 + i, 48000.0);
                    buf.setSample (0, i, x);
                    buf.setSample (1, i, x);
                }
                p->processBlock (buf, midi);
                if (b % 3 == 2)
                    editor->refreshNow();   // the editor's timer, 30 times a second: polls the tuner, releases the meters
            }
            save (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), "tuner.png");
            proc.tunerOn = false;
            editor->refreshNow();
        }

        // Fill-the-screen toggle (the path a plug-in host gets): takes the room its display has, with the aspect
        // kept, then restores. On a display with no room to grow into (some build machines) it only has to fit.
        editor->showView (0);
        {
            const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (editor->getScreenBounds());
            const auto screen = display != nullptr ? display->userArea : juce::Rectangle<int> (0, 0, 1440, 900);
            editor->toggleFullScreen();
            const int w = editor->getWidth(), h = editor->getHeight();
            std::cout << "fill screen size: " << w << " x " << h << " on a " << screen.getWidth() << " x " << screen.getHeight()
                      << " display" << std::endl;
            check (editor->isFilling() && std::abs (w * AmpPanel::designH - h * AmpPanel::designW) <= AmpPanel::designW,
                   "fill screen loses the aspect");
            check (w == 700 || (w <= screen.getWidth() && h <= screen.getHeight()), "fill screen is larger than the display");
            check (w == 700 || w >= screen.getWidth() - 40 || h >= screen.getHeight() - 100, "fill screen leaves room unused");
            check (w > AmpPanel::designW || screen.getWidth() < AmpPanel::designW + 40 || screen.getHeight() < AmpPanel::designH + 100,
                   "fill screen does not grow on a display with room for it");
        }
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

        // Page switching: a page's artwork is drawn once and kept, so coming back to it costs only the repaint,
        // and it looks exactly as it did the first time.
        {
            std::array<juce::Image, (size_t) AmpPanel::numViews> firstLook;
            std::array<double, (size_t) AmpPanel::numViews> firstMs {}, againMs {};
            auto visit = [&] (int v, double& ms)
            {
                editor->showView (v);
                const auto t1 = juce::Time::getMillisecondCounterHiRes();
                auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
                ms = juce::Time::getMillisecondCounterHiRes() - t1;
                return image;
            };
            auto same = [] (const juce::Image& a, const juce::Image& b)
            {
                if (a.getBounds() != b.getBounds())
                    return false;
                const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
                for (int y = 0; y < a.getHeight(); ++y)
                    if (std::memcmp (da.getLinePointer (y), db.getLinePointer (y), (size_t) (a.getWidth() * da.pixelStride)) != 0)
                        return false;
                return true;
            };
            auto* panel = panelOf (*editor);
            const int drawnBefore = panel->getArtRenderCount();
            for (int v = 1; v <= AmpPanel::numViews; ++v)   // the front page was drawn above; it comes last here
                firstLook[(size_t) (v % AmpPanel::numViews)] = visit (v % AmpPanel::numViews, firstMs[(size_t) (v % AmpPanel::numViews)]);
            const int drawnOnce = panel->getArtRenderCount();
            check (drawnOnce - drawnBefore == AmpPanel::numViews - 1,
                   "first visits drew page artwork " + juce::String (drawnOnce - drawnBefore) + " times");
            for (int v = 1; v <= AmpPanel::numViews; ++v)
            {
                const auto i = (size_t) (v % AmpPanel::numViews);
                check (same (visit ((int) i, againMs[i]), firstLook[i]), "page " + juce::String ((int) i) + " looks different on the second visit");
            }
            check (panel->getArtRenderCount() == drawnOnce, "coming back to a page drew its artwork again");
            std::cout << "page switch at 3x, first visit / again (ms):";
            for (size_t i = 1; i < firstMs.size(); ++i)
                std::cout << "  " << juce::roundToInt (firstMs[i]) << " / " << juce::roundToInt (againMs[i]);
            std::cout << std::endl;
        }

        // App icon (commit as Resources/icon.png).
        juce::Image icon (juce::Image::ARGB, 1024, 1024, true);
        {
            juce::Graphics g (icon);
            art::drawAppIcon (g, 1024.0f);
        }
        save (icon, "icon.png");
    }
}
}

// Usage: LeviathanSmokeTest [--ui] [folder]
//   no arguments   the audio checks
//   folder         the audio checks, then the editor is built, checked and rendered to PNG files in that folder
//   --ui folder    only the editor part
//   --levels       prints how loud each factory preset is and the trim that would bring it level with Default
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());

    juce::StringArray args (argv + 1, argc - 1);
    if (args.contains ("--levels"))
    {
        presetLevelTests (*p, true);
        return failures == 0 ? 0 : 1;
    }
    const bool uiOnly = args.contains ("--ui");
    args.removeString ("--ui");
    if (! uiOnly)
        audioChecks (*p);

    if (args.isEmpty())
        check (! uiOnly, "--ui needs a folder for the pictures");
    else if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        check (false, "no display to build the editor on (on Linux, run under xvfb-run)");
    else
        renderUi (*p, juce::File::getCurrentWorkingDirectory().getChildFile (args[0]));

    std::cout << (failures == 0 ? "ALL OK" : "FAILURES: " + juce::String (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
