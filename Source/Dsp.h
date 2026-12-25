// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio
//
// Leviathan amp DSP building blocks. Header-only, allocation-free at process time.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
#include <vector>

namespace lev
{
constexpr float kPi = 3.14159265358979f;

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }

//==============================================================================
struct OnePole
{
    // Double state: at 8x oversampling a float one-pole stalls short of its target and leaves DC behind.
    double a = 0.0, z = 0.0;

    void setCutoff (float fs, float hz) { a = std::exp (-2.0 * (double) kPi * (double) juce::jmin (hz, 0.45f * fs) / (double) fs); }
    void reset() { z = 0.0; }
    float lp (float x) { z = (1.0 - a) * (double) x + a * z; return (float) z; }
    float hp (float x) { return x - lp (x); }
};

//==============================================================================
// RBJ biquad, transposed direct form II.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0.0f; }

    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void set (float nb0, float nb1, float nb2, float na0, float na1, float na2)
    {
        const float inv = 1.0f / na0;
        b0 = nb0 * inv; b1 = nb1 * inv; b2 = nb2 * inv; a1 = na1 * inv; a2 = na2 * inv;
    }

    static float clampHz (float fs, float hz) { return juce::jlimit (10.0f, 0.45f * fs, hz); }

    void peak (float fs, float hz, float q, float db)
    {
        const float A = std::pow (10.0f, db / 40.0f), w = 2.0f * kPi * clampHz (fs, hz) / fs;
        const float al = std::sin (w) / (2.0f * q), c = std::cos (w);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }

    void lowShelf (float fs, float hz, float db)
    {
        const float A = std::pow (10.0f, db / 40.0f), w = 2.0f * kPi * clampHz (fs, hz) / fs;
        const float c = std::cos (w), al = std::sin (w) * 0.70710678f, s = 2.0f * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * c + s), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - s),
             (A + 1) + (A - 1) * c + s, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - s);
    }

    void highShelf (float fs, float hz, float db)
    {
        const float A = std::pow (10.0f, db / 40.0f), w = 2.0f * kPi * clampHz (fs, hz) / fs;
        const float c = std::cos (w), al = std::sin (w) * 0.70710678f, s = 2.0f * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * c + s), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - s),
             (A + 1) - (A - 1) * c + s, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - s);
    }

    void lowpass (float fs, float hz, float q = 0.7071f)
    {
        const float w = 2.0f * kPi * clampHz (fs, hz) / fs, al = std::sin (w) / (2.0f * q), c = std::cos (w);
        set ((1 - c) * 0.5f, 1 - c, (1 - c) * 0.5f, 1 + al, -2 * c, 1 - al);
    }

    void highpass (float fs, float hz, float q = 0.7071f)
    {
        const float w = 2.0f * kPi * clampHz (fs, hz) / fs, al = std::sin (w) / (2.0f * q), c = std::cos (w);
        set ((1 + c) * 0.5f, -(1 + c), (1 + c) * 0.5f, 1 + al, -2 * c, 1 - al);
    }
};

//==============================================================================
struct AmpParams
{
    float gain = 0.6f, bass = 0.5f, mid = 0.5f, treble = 0.5f, master = 0.5f, presence = 0.5f, depth = 0.5f;
    float bias = 0.5f, sag = 0.3f, feedback = 0.5f, snarl = 0.3f;   // all 0..1
    bool mod = false, powerAmp = true;
    int tube = 0;   // 0 = 6L6, 1 = EL34, 2 = KT88
    int channel = 2;   // 0 = clean, 1 = crunch, 2 = lead
};

// Asymmetric triode-style transfer curve: soft grid-conduction limit on top,
// wider swing before cutoff on the bottom.
inline float triode (float x, float bias)
{
    const float v = x + bias;
    return v > 0.0f ? std::tanh (v) : 1.6f * std::tanh (v * 0.625f);
}

inline float softplus (float x) { return x > 12.0f ? x : std::log1p (std::exp (x)); }

//==============================================================================
// One mono amplifier: preamp (three channels sharing the valves: clean uses two gentle stages, crunch three,
// lead all four cascaded) -> tone stack -> push-pull power amp.
// Runs at the oversampled rate; call update() once per block and process() per sample.
class AmpCore
{
public:
    void prepare (float sampleRate)
    {
        fs = sampleRate;
        for (auto* f : { &inHp, &c1, &c2, &c3, &l2, &l4, &xfHp })
            f->reset();
        for (auto* b : { &snarlEq, &bassEq, &midEq, &trebleEq, &presEq, &depthEq, &tubeEq1, &tubeEq2, &xfLp })
            b->reset();
        sagEnv = 0.0f;
        gainSm = masterSm = -1.0f;
        smooth = 1.0f - std::exp (-1.0f / (0.02f * fs));
        sagAtt = 1.0f - std::exp (-1.0f / (0.004f * fs));
        sagRel = 1.0f - std::exp (-1.0f / (0.150f * fs));
        gateSm = 1.0f;
        gateSmooth = 1.0f - std::exp (-1.0f / (0.0003f * fs));
    }

    void update (const AmpParams& p)
    {
        prm = p;

        // Preamp coupling / Miller filters. "Mod" loosens the low end and darkens the top.
        inHp.setCutoff (fs, 55.0f);
        c2.setCutoff (fs, 40.0f);
        c3.setCutoff (fs, 30.0f);
        snarlEq.peak (fs, 1600.0f, 0.8f, 10.0f * p.snarl);

        const float taper = std::pow (p.gain, 0.8f);
        switch (p.channel)
        {
            case 0:  // clean: full lows, open top, the gain control only reaches break-up at the end of its travel
                c1.setCutoff (fs, p.mod ? 25.0f : 40.0f);
                l2.setCutoff (fs, p.mod ? 9000.0f : 14000.0f);
                l4.setCutoff (fs, 16000.0f);
                gainTarget = dbToGain (-22.0f + 28.0f * taper);
                channelTrim = 1.75f;
                break;
            case 1:  // crunch
                c1.setCutoff (fs, p.mod ? 55.0f : 95.0f);
                l2.setCutoff (fs, p.mod ? 7000.0f : 9500.0f);
                l4.setCutoff (fs, p.mod ? 10000.0f : 12500.0f);
                gainTarget = dbToGain (-34.0f + 34.0f * taper);
                channelTrim = 1.2f;
                break;
            default: // lead
                c1.setCutoff (fs, p.mod ? 65.0f : 130.0f);
                l2.setCutoff (fs, p.mod ? 6200.0f : 8500.0f);
                l4.setCutoff (fs, p.mod ? 9000.0f : 11500.0f);
                gainTarget = dbToGain (-46.0f + 46.0f * taper);
                channelTrim = 1.0f;
                break;
        }
        masterTarget = 4.0f * p.master * p.master;
        if (gainSm < 0.0f) { gainSm = gainTarget; masterSm = masterTarget; }

        // Tone stack
        bassEq.lowShelf (fs, 120.0f, (p.bass - 0.5f) * 26.0f);
        midEq.peak (fs, 650.0f, 0.7f, (p.mid - 0.5f) * 22.0f);
        trebleEq.highShelf (fs, 3200.0f, (p.treble - 0.5f) * 24.0f);

        // Power amp. More negative feedback = tighter and cleaner, with more presence/depth range.
        const float fbRange = 0.35f + 0.65f * p.feedback;
        presEq.highShelf (fs, 3400.0f, p.presence * 12.0f * fbRange);
        depthEq.peak (fs, 85.0f, 0.8f, p.depth * 12.0f * fbRange);
        powerDrive = 1.8f - 1.1f * p.feedback;
        crossover = (0.5f - p.bias) * 0.5f;

        switch (p.tube)
        {
            case 1:  // EL34: earlier, harder clip with a mid push
                headroom = 0.8f; knee = 3.5f;
                tubeEq1.peak (fs, 1100.0f, 0.8f, 2.5f);
                tubeEq2.highShelf (fs, 6000.0f, -1.0f);
                break;
            case 2:  // KT88: most headroom, big lows, extended top
                headroom = 1.35f; knee = 2.6f;
                tubeEq1.lowShelf (fs, 100.0f, 2.0f);
                tubeEq2.peak (fs, 5000.0f, 0.8f, 1.5f);
                break;
            default: // 6L6: round knee, slightly scooped
                headroom = 1.0f; knee = 2.0f;
                tubeEq1.peak (fs, 600.0f, 0.7f, -1.5f);
                tubeEq2.highShelf (fs, 4500.0f, 1.0f);
                break;
        }

        xfHp.setCutoff (fs, 35.0f);
        xfLp.lowpass (fs, 9500.0f, 0.6f);
    }

    // `gate` is the noise suppressor's gain, applied here after the preamp where the hiss is.
    float process (float x, float gate = 1.0f)
    {
        gainSm += (gainTarget - gainSm) * smooth;
        masterSm += (masterTarget - masterSm) * smooth;

        // --- Preamp
        x = inHp.hp (x);
        if (prm.channel == 0)
        {
            x = c1.hp (triode (x * 1.2f, 0.1f));
            x = l2.lp (c2.hp (triode (x * gainSm * 2.5f, -0.1f)));
            x = l4.lp (snarlEq.process (x)) * 2.6f;
        }
        else if (prm.channel == 1)
        {
            x = c1.hp (triode (x * 5.0f, 0.15f));
            x = l2.lp (c2.hp (triode (x * gainSm * 9.0f, -0.2f)));
            x = snarlEq.process (x);
            x = c3.hp (-triode (x * 1.5f, 0.1f));
            if (prm.mod)
                x = std::tanh (x * 1.5f) * 0.85f;
            x = l4.lp (x);
        }
        else
        {
            x = c1.hp (triode (x * 12.0f, 0.15f));
            x = l2.lp (c2.hp (triode (x * gainSm * 30.0f, -0.2f)));
            x = snarlEq.process (x);
            x = c3.hp (-triode (x * 5.0f, 0.1f));
            if (prm.mod)
                x = std::tanh (x * 1.8f) * 0.8f;   // extra clipping stage
            x = l4.lp (triode (x * 3.0f, -0.05f));
        }
        gateSm += (gate - gateSm) * gateSmooth;
        x *= gateSm;

        // --- Tone stack
        x = trebleEq.process (midEq.process (bassEq.process (x))) * 0.5f;

        if (! prm.powerAmp)
            return x * channelTrim;

        // --- Power amp
        x = presEq.process (depthEq.process (x * masterSm));
        x = std::tanh (x * 0.9f) * powerDrive;                  // phase inverter

        const float h = headroom / (1.0f + 3.0f * prm.sag * sagEnv);   // supply sag
        const float k = 6.0f;
        float y = (softplus (k * (x - crossover)) - softplus (k * (-x - crossover))) / k;   // push-pull pair
        y /= h;
        y = h * y / std::pow (1.0f + std::pow (std::abs (y), knee), 1.0f / knee);

        const float a = std::abs (y);
        sagEnv += (a - sagEnv) * (a > sagEnv ? sagAtt : sagRel);

        y = tubeEq2.process (tubeEq1.process (y));
        return xfLp.process (xfHp.hp (y)) * channelTrim;  // output transformer, then the channel's volume
    }

private:
    AmpParams prm;
    float fs = 48000.0f;
    OnePole inHp, c1, c2, c3, l2, l4, xfHp;
    Biquad snarlEq, bassEq, midEq, trebleEq, presEq, depthEq, tubeEq1, tubeEq2, xfLp;
    float gainTarget = 1.0f, masterTarget = 1.0f, gainSm = -1.0f, masterSm = -1.0f, smooth = 1.0f;
    float powerDrive = 1.0f, crossover = 0.0f, headroom = 1.0f, knee = 2.0f;
    float channelTrim = 1.0f;   // linear make-up after the power amp, so the cleaner channels are not far quieter
    float sagEnv = 0.0f, sagAtt = 1.0f, sagRel = 1.0f, gateSm = 1.0f, gateSmooth = 1.0f;
};

//==============================================================================
// Procedurally generated speaker cabinet impulse responses (no sampled data).
struct CabVoicing
{
    const char* name;
    float hpHz, resHz, resDb, midHz, midDb, presHz, presDb, notchHz, notchDb, lpHz, micDelayMs, micAmount;
};

inline const std::array<CabVoicing, 8>& cabVoicings()
{
    static const std::array<CabVoicing, 8> v { {
        { "4x12 Modern",      85.0f, 115.0f, 5.0f,  450.0f, -4.0f, 2600.0f, 6.0f, 4300.0f, -7.0f, 5200.0f, 0.35f,  0.30f },
        { "4x12 Vintage",     75.0f, 105.0f, 4.0f,  700.0f,  2.0f, 2200.0f, 4.0f, 3800.0f, -5.0f, 4600.0f, 0.50f,  0.25f },
        { "4x12 Scooped",     80.0f, 100.0f, 7.0f,  550.0f, -8.0f, 3000.0f, 7.0f, 4700.0f, -6.0f, 5600.0f, 0.30f,  0.30f },
        { "4x12 Dark",        70.0f,  95.0f, 6.0f,  400.0f, -2.0f, 1900.0f, 3.0f, 3300.0f, -8.0f, 3800.0f, 0.70f,  0.35f },
        { "4x12 Mid Forward", 95.0f, 125.0f, 3.0f,  900.0f,  5.0f, 2400.0f, 5.0f, 4100.0f, -6.0f, 5000.0f, 0.40f,  0.20f },
        { "2x12 Open",       100.0f, 135.0f, 3.0f,  600.0f, -1.0f, 2800.0f, 5.0f, 4500.0f, -4.0f, 6000.0f, 0.90f, -0.30f },
        { "1x12 Tight",      120.0f, 150.0f, 4.0f,  800.0f,  1.0f, 2500.0f, 6.0f, 4000.0f, -5.0f, 5400.0f, 0.25f,  0.20f },
        { "8x10 Deep",        60.0f,  80.0f, 8.0f,  500.0f, -5.0f, 2100.0f, 4.0f, 3600.0f, -6.0f, 4400.0f, 0.60f,  0.30f },
    } };
    return v;
}

// How a cabinet is miked. The built-in cabinets were voiced with the setup below (a dynamic mic close to the
// grille, a little off the dust cap), and every setting is modelled as a change from it, so that setup
// reproduces those voicings sample for sample.
struct MicSetup
{
    enum Type { dynamic, ribbon, condenser };

    int type = dynamic;
    float position = 0.3f;   // 0 = centre of the dust cap ... 1 = edge of the cone
    float distance = 0.1f;   // 0 = against the grille ... 1 = 12 inches back

    static float inches (float distance) { return 12.0f * juce::jlimit (0.0f, 1.0f, distance); }

    bool matches (const MicSetup& o) const
    {
        return type == o.type && std::abs (position - o.position) < 0.0005f && std::abs (distance - o.distance) < 0.0005f;
    }
};

inline juce::AudioBuffer<float> makeCabIR (int index, double sampleRate, MicSetup mic = {})
{
    const auto& v = cabVoicings()[(size_t) juce::jlimit (0, (int) cabVoicings().size() - 1, index)];
    const float fs = (float) sampleRate;
    const int n = juce::jmax (256, (int) (sampleRate * 0.045));

    // Offsets from the reference setup. They are exactly zero there, so every stage added below drops out.
    const auto offset = [] (float value, float reference)
    {
        const float d = juce::jlimit (0.0f, 1.0f, value) - reference;
        return std::abs (d) < 1.0e-4f ? 0.0f : d;
    };
    const float back = offset (mic.distance, 0.1f);     // -0.1 against the grille .. 0.9 at twelve inches
    const float away = juce::jmax (0.0f, back);
    const float towardsEdge = offset (mic.position, 0.3f) * (1.0f - 0.5f * away);   // further back the mic hears the whole cone

    // Character of each microphone, relative to the dynamic the cabinets were voiced with.
    struct MicVoice { float hpScale, lowDb, presence, airHz, airDb, lpScale, proximityDb; };
    static const MicVoice voices[] = {
        { 1.0f, 0.0f, 1.0f,  5000.0f,  0.0f, 1.0f,   7.0f },   // dynamic
        { 0.9f, 3.0f, 0.55f, 4500.0f, -5.0f, 0.9f,  10.0f },   // ribbon: full lows, strong proximity effect, soft top
        { 0.8f, 1.5f, 0.75f, 6500.0f,  3.5f, 1.3f,   5.0f },   // condenser: extended at both ends, flatter presence
    };
    const auto& m = voices[juce::jlimit (0, 2, mic.type)];

    // Towards the edge the cone gives less top and presence and more low-mid body; with distance its peaks and
    // notches even out and the proximity bass falls away.
    const float presDb = v.presDb * m.presence * (1.0f - 0.6f * towardsEdge) * (1.0f - 0.25f * away);
    const float notchDb = v.notchDb * (1.0f - 0.6f * away);
    const float lpHz = v.lpHz * m.lpScale * std::pow (2.0f, -0.35f * towardsEdge);
    const float lowDb = m.lowDb - m.proximityDb * back;
    const float bodyDb = 3.0f * towardsEdge;
    const float edgeDb = -9.0f * towardsEdge;

    juce::AudioBuffer<float> ir (1, n);
    auto* d = ir.getWritePointer (0);

    Biquad hp, res, mid, pres, notch, lp1, lp2, low, body, edge, air;
    hp.highpass (fs, v.hpHz * m.hpScale, 0.9f);
    res.peak (fs, v.resHz, 1.4f, v.resDb);
    mid.peak (fs, v.midHz, 0.7f, v.midDb);
    pres.peak (fs, v.presHz, 1.2f, presDb);
    notch.peak (fs, v.notchHz, 3.0f, notchDb);
    lp1.lowpass (fs, lpHz, 0.9f);
    lp2.lowpass (fs, lpHz * 1.15f, 0.6f);
    low.lowShelf (fs, 180.0f, lowDb);
    body.peak (fs, 280.0f, 0.7f, bodyDb);
    edge.highShelf (fs, 2800.0f, edgeDb);
    air.highShelf (fs, m.airHz, m.airDb);
    const bool useLow = std::abs (lowDb) > 0.0f, useBody = std::abs (bodyDb) > 0.0f,
               useEdge = std::abs (edgeDb) > 0.0f, useAir = std::abs (m.airDb) > 0.0f;

    for (int i = 0; i < n; ++i)
    {
        float x = i == 0 ? 1.0f : 0.0f;
        x = lp2.process (lp1.process (notch.process (pres.process (mid.process (res.process (hp.process (x)))))));
        if (useLow)  x = low.process (x);
        if (useBody) x = body.process (x);
        if (useEdge) x = edge.process (x);
        if (useAir)  x = air.process (x);
        d[i] = x;
    }

    // Second "mic" path: a short delayed copy gives the comb colouration of a real mic'd cone.
    const int delay = juce::jmax (1, (int) (v.micDelayMs * 0.001f * fs));
    const float comb = v.micAmount * (1.0f - 0.5f * away);
    for (int i = n - 1; i >= delay; --i)
        d[i] += comb * d[i - delay];

    // What the room adds as the mic backs away: a bounce off the floor, then a few sparse, darker reflections.
    // The direct sound keeps its place in time, so two cabinets stay aligned when they are blended.
    if (away > 0.0f)
    {
        const std::vector<float> direct (d, d + n);
        const float metres = MicSetup::inches (mic.distance) * 0.0254f;
        const float bounceMs = (std::sqrt (metres * metres + 0.64f) - metres) / 343.0f * 1000.0f;   // floor 0.4 m below the mic
        struct Tap { float ms, gain, lpHz; };
        const Tap taps[] = { { bounceMs, 0.28f, 1800.0f }, { 4.3f, -0.10f, 3000.0f }, { 7.9f, 0.085f, 2400.0f },
                             { 12.7f, -0.065f, 2000.0f }, { 18.1f, 0.05f, 1600.0f }, { 24.6f, -0.035f, 1300.0f } };
        for (const auto& t : taps)
        {
            OnePole dull;
            dull.setCutoff (fs, t.lpHz);
            const int at = (int) (t.ms * 0.001f * fs);
            for (int i = 0; i + at < n; ++i)
                d[i + at] += t.gain * away * dull.lp (direct[(size_t) i]);
        }
    }

    // Fade the tail so the response ends cleanly.
    const int fade = n / 4;
    for (int i = 0; i < fade; ++i)
        d[n - 1 - i] *= (float) i / (float) fade;

    return ir;
}

//==============================================================================
// 24 dB/octave Butterworth low or high cut after the cabinets. Double precision, so a 20 Hz corner
// stays accurate and quiet at high sample rates.
struct CutFilter
{
    static float lowCutHz (float unit)  { return 20.0f * std::pow (20.0f, juce::jlimit (0.0f, 1.0f, unit)); }      // 20 Hz .. 400 Hz
    static float highCutHz (float unit) { return 2000.0f * std::pow (10.0f, juce::jlimit (0.0f, 1.0f, unit)); }    // 2 kHz .. 20 kHz
    static bool lowCutOn (float unit)   { return unit > 0.0005f; }     // fully down: off
    static bool highCutOn (float unit)  { return unit < 0.9995f; }     // fully up: off

    void set (bool highpass, double fs, double hz)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * juce::jlimit (10.0, 0.45 * fs, hz) / fs;
        const double c = std::cos (w), sn = std::sin (w);
        static const double q[] = { 0.54119610014619698, 1.3065629648763766 };
        for (size_t k = 0; k < 2; ++k)
        {
            auto& st = stage[k];
            const double al = sn / (2.0 * q[k]), inv = 1.0 / (1.0 + al);
            st.b0 = (highpass ? 1.0 + c : 1.0 - c) * 0.5 * inv;
            st.b1 = (highpass ? -(1.0 + c) : 1.0 - c) * inv;
            st.a1 = -2.0 * c * inv;
            st.a2 = (1.0 - al) * inv;
        }
    }

    float process (float x)
    {
        double y = (double) x;
        for (auto& st : stage)
        {
            const double out = st.b0 * y + st.z1;
            st.z1 = st.b1 * y - st.a1 * out + st.z2;
            st.z2 = st.b0 * y - st.a2 * out;
            y = out;
        }
        return (float) y;
    }

    void reset() { for (auto& st : stage) st.z1 = st.z2 = 0.0; }

    struct Stage { double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0; };
    std::array<Stage, 2> stage;
};

//==============================================================================
// Turns a mono amp into a wide double-tracked image: the right side is a slowly
// drifting short delay of the left.
class Widener
{
public:
    void prepare (double sampleRate)
    {
        fs = (float) sampleRate;
        buf.assign ((size_t) (fs * 0.05f) + 8, 0.0f);
        pos = 0; phase = 0.0f;
    }

    void process (const float* in, float* out, int n)
    {
        const int size = (int) buf.size();
        const float inc = 2.0f * kPi * 0.31f / fs;

        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) pos] = in[i];
            const float delay = (0.0125f + 0.0022f * std::sin (phase)) * fs;
            float rp = (float) pos - delay;
            if (rp < 0.0f) rp += (float) size;
            const int i0 = (int) rp, i1 = (i0 + 1) % size;
            const float frac = rp - (float) i0;
            out[i] = buf[(size_t) i0] + frac * (buf[(size_t) i1] - buf[(size_t) i0]);

            if (++pos >= size) pos = 0;
            phase += inc;
            if (phase > 2.0f * kPi) phase -= 2.0f * kPi;
        }
    }

private:
    std::vector<float> buf;
    float fs = 48000.0f, phase = 0.0f;
    int pos = 0;
};
} // namespace lev
