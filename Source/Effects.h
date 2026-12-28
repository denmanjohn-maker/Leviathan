// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio
//
// Leviathan pedalboard: noise suppressor, overdrive, phaser, reverb. Header-only, allocation-free at process time.
#pragma once

#include "Dsp.h"
#include <vector>

namespace lev
{
//==============================================================================
// Noise suppressor. The detector listens to the dry guitar before any gain, and the gain it computes is
// applied twice: to the guitar going into the pedals, and again after the preamp where the hiss is made.
// process() works on the dry signal and leaves the per-sample gain in `gain` for the second stage.
class Suppressor
{
public:
    struct Params
    {
        float threshold = 0.3f;   // 0 = off .. 1
        float decay = 0.54f;      // 0..1 -> 5..500 ms
        bool expander = false;    // false: hard gate with hold, true: soft downward expander
    };

    void prepare (float sampleRate, int maxBlock)
    {
        fs = sampleRate;
        gain.assign ((size_t) maxBlock, 1.0f);
        hp.reset(); hp.highpass (fs, 110.0f);
        env = 0.0f; g = 1.0f; holdCount = 0; open = true;
    }

    static float decayMs (float v) { return 5.0f * std::pow (100.0f, v); }

    float level() const { return g; }   // where the gate stands: 1 open, 0 shut

    // Puts the gate where silence leaves it: shut, or open when the suppressor is switched off. prepare() by
    // itself leaves it open, and it would then close over the first moments of every session: in the Lead
    // channel that moves the bias the last valve hands the power amp, which is heard as a soft thump.
    void rest (const Params& p)
    {
        const bool off = p.threshold <= 0.001f;
        hp.reset();
        env = 0.0f;
        holdCount = 0;
        open = off;
        g = off ? 1.0f : 0.0f;
        std::fill (gain.begin(), gain.end(), g);
    }

    // x: dry input (modified in place by the first stage). Returns the lowest gain applied in the block.
    float process (float* x, int n, const Params& p)
    {
        if (p.threshold <= 0.001f)
        {
            std::fill (gain.begin(), gain.begin() + n, 1.0f);
            g = 1.0f;
            return 1.0f;
        }

        const float openThresh = dbToGain (-80.0f + 50.0f * p.threshold), closeThresh = openThresh * 0.5f;
        const float envRel = std::exp (-1.0f / (0.008f * fs));
        const float att = 1.0f - std::exp (-1.0f / ((p.expander ? 0.002f : 0.0007f) * fs));
        const float rel = 1.0f - std::exp (-1.0f / (decayMs (p.decay) * 0.001f * fs));
        const int holdSamples = (int) ((p.expander ? 0.005f : 0.020f) * fs);
        float lowest = 1.0f;

        for (int i = 0; i < n; ++i)
        {
            const float a = std::abs (hp.process (x[i]));   // ignore hum and handling thump
            env = a > env ? a : a + envRel * (env - a);

            float target;
            if (p.expander)
            {
                // 1:3 below the threshold, so quiet playing fades instead of being chopped
                const float ratio = env / openThresh;
                target = ratio >= 1.0f ? 1.0f : ratio * ratio;
                if (target < 0.0001f) target = 0.0f;
                if (target >= 1.0f) holdCount = holdSamples;
                else if (holdCount > 0) { --holdCount; target = 1.0f; }
            }
            else
            {
                if (env > openThresh)       { open = true; holdCount = holdSamples; }
                else if (env < closeThresh) { if (holdCount > 0) --holdCount; else open = false; }
                target = open ? 1.0f : 0.0f;
            }

            g += (target - g) * (target > g ? att : rel);
            gain[(size_t) i] = g;
            x[i] *= g;
            lowest = juce::jmin (lowest, g);
        }
        return lowest;
    }

    std::vector<float> gain;

private:
    Biquad hp;
    float fs = 48000.0f, env = 0.0f, g = 1.0f;
    int holdCount = 0;
    bool open = true;
};

//==============================================================================
// tanh clipper with first-order antiderivative anti-aliasing, for stages driven close to a square wave.
struct AdaaTanh
{
    void reset() { x1 = 0.0; f1 = 0.0; }

    // Puts the stage where a steady input leaves it and returns what then comes out.
    float settle (float in) { x1 = (double) in; f1 = logCosh (x1); return (float) std::tanh (x1); }

    static double logCosh (double x) { const double a = std::abs (x); return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453; }

    float process (float in)
    {
        const double x = in, f = logCosh (x), dx = x - x1;
        const double y = std::abs (dx) > 1.0e-4 ? (f - f1) / dx : std::tanh (0.5 * (x + x1));
        x1 = x; f1 = f;
        return (float) y;
    }

    double x1 = 0.0, f1 = 0.0;
};

//==============================================================================
// Overdrive pedal with four voicings. Runs at the oversampled rate, in front of the preamp.
class Overdrive
{
public:
    enum Voice { midHump, tight, chainsaw, rodent };

    struct Params
    {
        int voice = midHump;
        float drive = 0.5f, tone = 0.7f, level = 0.5f;
        bool boost = false, low = false;   // +10 dB output, extended low end
    };

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        for (auto* f : { &clipHp, &dryHp, &toneLp, &slewLp })
            f->reset();
        for (auto* b : { &tightHp, &eqLow, &eqMid1, &eqMid2, &eqHigh })
            b->reset();
        saw1.reset(); saw2.reset();
    }

    void update (const Params& p)
    {
        prm = p;
        out = dbToGain (-6.0f + 24.0f * p.level + (p.boost ? 10.0f : 0.0f));

        switch (p.voice)
        {
            case tight:      // precision boost: steep low cut, flat mids, harder knee
                tightHp.highpass (fs, p.low ? 110.0f : 280.0f, 0.75f);
                clipHp.setCutoff (fs, p.low ? 150.0f : 400.0f);
                drive = 4.0f * std::pow (30.0f, p.drive);
                toneLp.setCutoff (fs, 1800.0f * std::pow (7.0f, p.tone));
                break;

            case chainsaw:   // Swedish buzzsaw: square-wave clipping into a dimed two-band EQ
                dryHp.setCutoff (fs, 60.0f);
                drive = 5.0f * std::pow (5.0f, p.drive);            // per stage; two stages in series
                slewLp.setCutoff (fs, 9000.0f);
                eqLow.peak (fs, 95.0f, 0.9f, p.low ? 16.0f : 11.0f);
                eqMid1.peak (fs, 960.0f, 1.6f, 4.0f + 12.0f * p.tone);
                eqMid2.peak (fs, 1300.0f, 1.6f, 3.0f + 10.0f * p.tone);
                eqHigh.highShelf (fs, 3000.0f, -4.0f + 10.0f * p.tone);
                toneLp.setCutoff (fs, 7500.0f);
                out *= 0.25f;
                break;

            case rodent:     // op-amp distortion: gain eats bandwidth, hard diode clipping, darkening filter
                dryHp.setCutoff (fs, p.low ? 45.0f : 75.0f);
                drive = 8.0f * std::pow (120.0f, p.drive);
                slewLp.setCutoff (fs, 14000.0f / (1.0f + 9.0f * p.drive));
                toneLp.setCutoff (fs, 600.0f * std::pow (25.0f, p.tone));
                out *= 0.5f;
                break;

            default:         // mid hump: clipped highs summed with a tightened dry path
                clipHp.setCutoff (fs, p.low ? 190.0f : 720.0f);
                dryHp.setCutoff (fs, p.low ? 45.0f : 150.0f);
                drive = 5.5f * std::pow (30.0f, p.drive);
                toneLp.setCutoff (fs, 1200.0f * std::pow (8.0f, p.tone));
                break;
        }
    }

    float process (float x)
    {
        switch (prm.voice)
        {
            case tight:
            {
                x = tightHp.process (x);
                const float v = clipHp.hp (x) * drive;
                const float clipped = v / std::sqrt (std::sqrt (1.0f + v * v * v * v));
                return toneLp.lp (x + clipped * 0.3f) * out * 1.4f;
            }
            case chainsaw:
            {
                float v = saw1.process (dryHp.hp (x) * drive);
                v = saw2.process (slewLp.lp (v) * drive + 0.25f) - 0.245f;   // second stage, biased for asymmetry
                v = eqHigh.process (eqMid2.process (eqMid1.process (eqLow.process (v))));
                return toneLp.lp (v) * out;
            }
            case rodent:
            {
                float v = slewLp.lp (dryHp.hp (x) * drive);
                const float v2 = v * v, v8 = v2 * v2 * v2 * v2;
                v = v / std::sqrt (std::sqrt (std::sqrt (1.0f + v8)));   // close to a hard clip
                return toneLp.lp (v) * out;
            }
            default:
            {
                const float clipped = std::tanh (clipHp.hp (x) * drive) * 0.35f;
                return toneLp.lp (dryHp.hp (x) + clipped) * out;
            }
        }
    }

    // Brings the pedal to where it sits with nothing played, and returns what it puts out then: nothing, except
    // for a trace from the Chainsaw, whose second stage is biased. Call update() before.
    //
    // It is worked out, not run in. The amp is brought to rest on the audio thread, whenever one of its switches is
    // thrown, and running the Chainsaw until it stood still took up to a quarter of a second of oversampled samples:
    // 4 ms of work in one call at 48 kHz and 4x, 25 ms at 192 kHz and 8x.
    float settle()
    {
        for (auto* f : { &clipHp, &dryHp, &toneLp, &slewLp })
            f->reset();
        for (auto* b : { &tightHp, &eqLow, &eqMid1, &eqMid2, &eqHigh })
            b->reset();
        saw1.reset(); saw2.reset();
        if (prm.voice != chainsaw)
            return 0.0f;   // nothing goes in, nothing is held, nothing comes out

        // Nothing reaches the first stage. The second sits on its bias, and the equaliser behind it holds what that
        // leaves: in the order process() runs them.
        float v = saw2.settle (0.25f) - 0.245f;
        v = eqHigh.settle (eqMid2.settle (eqMid1.settle (eqLow.settle (v))));
        toneLp.z = (double) v;
        return v * out;
    }

private:
    Params prm;
    float fs = 48000.0f, drive = 30.0f, out = 1.0f;
    OnePole clipHp, dryHp, toneLp, slewLp;
    Biquad tightHp, eqLow, eqMid1, eqMid2, eqHigh;
    AdaaTanh saw1, saw2;
};

//==============================================================================
// Phaser: a cascade of first-order all-pass stages swept by a sine LFO, with feedback.
class Phaser
{
public:
    struct Params
    {
        int stages = 4;                                   // 4 or 8
        float rateHz = 0.3f, depth = 0.7f, feedback = 0.3f, mix = 1.0f;
    };

    static float rateFromUnit (float v) { return 0.05f * std::pow (160.0f, v); }

    // Seconds until the feedback has died away by 60 dB, for telling a host how long the plug-in rings on. Taken
    // where it lasts longest: at the bottom of the sweep, and at the bottom of the band, where the stages hold a
    // note back the most. Eight stages at full feedback and depth come to over a second.
    static double tailSeconds (const Params& p)
    {
        const double loop = 0.9 * juce::jlimit (0.0, 1.0, (double) p.feedback);
        const double lowestHz = 700.0 * std::pow (4.7, -(double) juce::jlimit (0.0f, 1.0f, p.depth));
        const double once = (double) juce::jlimit (2, 8, p.stages) / ((double) kPi * lowestHz);   // one trip through the stages
        return loop < 0.001 ? once : once * (1.0 + std::log (0.001) / std::log (loop));
    }

    void prepare (float sampleRate, float lfoOffset = 0.0f)
    {
        fs = sampleRate;
        phase = lfoOffset;
        z.fill (0.0f);
        last = 0.0f;
        used = (int) z.size();
        counter = 0;
        interval = juce::jmax (1, (int) (fs / 3000.0f));   // coefficient refresh, about 3 kHz
    }

    float sweep() const { return phase; }   // where the sweep stands, to carry it over a prepare()
    void follow (const Phaser& other) { phase = other.phase; }   // takes up the other's place in the sweep

    // Empties the stages without moving the sweep: for when the pedal is switched off. Left as they stood they
    // rang out, through the feedback, whenever it was next switched on.
    void rest()
    {
        z.fill (0.0f);
        last = 0.0f;
        used = (int) z.size();
    }

    float process (float x, const Params& p)
    {
        if (--counter <= 0)
        {
            counter = interval;
            phase = nextPhase (p);
            coeff = coefficientAt (phase, p);
        }

        float v = x + std::tanh (last) * p.feedback * 0.9f;
        const int n = juce::jlimit (2, (int) z.size(), p.stages);
        if (n > used)   // stages coming back into use start empty, not with what they held when they were left
            std::fill (z.begin() + used, z.begin() + n, 0.0f);
        used = n;
        for (int i = 0; i < n; ++i)
        {
            const float y = -coeff * v + z[(size_t) i];
            z[(size_t) i] = v + coeff * y;
            v = y;
        }
        last = v;
        return x + 0.5f * p.mix * (v - x);   // mix 1 = equal dry and wet, the deepest notches
    }

    // Brings the stages to where a steady input leaves them and returns what then comes out, without moving
    // the sweep. Nothing in leaves them empty and gives nothing out.
    float settle (float x, const Params& p)
    {
        float v = x;                              // round the feedback loop: v = x + 0.9 feedback tanh (v)
        for (int i = 0; i < 2000; ++i)
        {
            const float next = x + std::tanh (v) * p.feedback * 0.9f;
            if (juce::exactlyEqual (next, v))
                break;
            v = next;
        }
        // An all-pass stage passes a steady level unchanged and holds it times (1 + coefficient): the
        // coefficient of the sample that comes next.
        z.fill (v * (1.0f + (counter <= 1 ? coefficientAt (nextPhase (p), p) : coeff)));
        last = v;
        used = (int) z.size();
        return x + 0.5f * p.mix * (v - x);
    }

private:
    float nextPhase (const Params& p) const
    {
        float next = phase + 2.0f * kPi * p.rateHz * (float) interval / fs;
        if (next > 2.0f * kPi) next -= 2.0f * kPi;
        return next;
    }

    // Sweep exponentially around 700 Hz; full depth covers roughly 150 Hz .. 3.3 kHz
    float coefficientAt (float sweep, const Params& p) const
    {
        const float hz = 700.0f * std::pow (4.7f, p.depth * std::sin (sweep));
        const float t = std::tan (kPi * juce::jmin (hz, 0.4f * fs) / fs);
        return (1.0f - t) / (1.0f + t);
    }

    std::array<float, 8> z {};
    float fs = 48000.0f, phase = 0.0f, coeff = 0.0f, last = 0.0f;
    int counter = 0, interval = 16;
    int used = 8;   // how many stages hold what the signal left in them: those past it were emptied or are at rest
};

//==============================================================================
// Stereo reverb: pre-delay -> low cut -> all-pass diffusion -> 8-line feedback delay network with a
// Householder mixing matrix, per-line damping and slow modulation of half the lines.
class Reverb
{
public:
    enum Type { room, plate, hall, cathedral };

    struct Params
    {
        int type = plate;
        float mix = 0.25f, decay = 0.5f, preDelay = 0.1f, tone = 0.5f;   // all 0..1
    };

    static float decaySeconds (int type, float v)
    {
        static const float lo[] = { 0.2f, 0.5f, 0.8f, 2.0f }, hi[] = { 1.5f, 5.0f, 8.0f, 20.0f };
        const auto t = (size_t) juce::jlimit (0, 3, type);
        return lo[t] * std::pow (hi[t] / lo[t], v);
    }

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        const float k = fs / 48000.0f;
        for (size_t i = 0; i < numLines; ++i)
        {
            lines[i].assign ((size_t) ((float) baseLen[i] * maxSize * k) + 64, 0.0f);
            damp[i].reset();
        }
        for (size_t c = 0; c < 2; ++c)
        {
            for (size_t i = 0; i < numDiff; ++i)
            {
                diffLen[c][i] = juce::jmax (1, (int) ((float) (diffBase[i] + (c == 1 ? 23 : 0)) * k));
                diff[c][i].assign ((size_t) diffLen[c][i], 0.0f);
                diffPos[c][i] = 0;
            }
            pre[c].assign ((size_t) (0.21f * fs) + 8, 0.0f);
            lowCut[c].reset();
            lowCut[c].highpass (fs, 180.0f);
        }
        prePos = 0;
        for (auto& w : wp) w = 0;
        lfo = 0.0f;
        mixSm = 0.0f;
    }

    void reset()
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& c : diff) for (auto& d : c) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& p : pre) std::fill (p.begin(), p.end(), 0.0f);
        for (auto& d : damp) d.reset();
        for (auto& f : lowCut) f.reset();   // or what the low cut held rings into the emptied lines
    }

    void process (float* left, float* right, int n, const Params& p)
    {
        static const float size[] = { 0.42f, 0.66f, 1.0f, 1.6f };
        static const float bright[] = { 1.0f, 1.5f, 0.9f, 0.55f };
        static const float diffusion[] = { 0.55f, 0.72f, 0.65f, 0.7f };
        static const float modDepth[] = { 2.0f, 5.0f, 7.0f, 12.0f };
        const auto t = (size_t) juce::jlimit (0, 3, p.type);
        const float k = fs / 48000.0f;
        const float t60 = decaySeconds (p.type, p.decay);
        const float cutoff = juce::jmin (0.45f * fs, 1500.0f * std::pow (8.0f, p.tone) * bright[t]);

        float len[numLines], fb[numLines];
        for (size_t i = 0; i < numLines; ++i)
        {
            len[i] = (float) baseLen[i] * size[t] * k;
            fb[i] = std::pow (10.0f, -3.0f * len[i] / (fs * t60));
            damp[i].setCutoff (fs, cutoff);
        }

        const int preSamples = (int) (p.preDelay * 0.2f * fs), preSize = (int) pre[0].size();
        const float lfoInc = 2.0f * kPi * 0.47f / fs, mod = modDepth[t] * k, g = diffusion[t];
        const float mixStep = 1.0f - std::exp (-1.0f / (0.03f * fs));

        for (int s = 0; s < n; ++s)
        {
            mixSm += (p.mix - mixSm) * mixStep;
            float in[2] = { left[s], right[s] };

            // Pre-delay, low cut, diffusion
            for (size_t c = 0; c < 2; ++c)
            {
                pre[c][(size_t) prePos] = in[c];
                int rp = prePos - preSamples;
                if (rp < 0) rp += preSize;
                float v = lowCut[c].process (pre[c][(size_t) rp]);
                for (size_t i = 0; i < numDiff; ++i)
                {
                    auto& buf = diff[c][i];
                    auto& dp = diffPos[c][i];
                    const float delayed = buf[(size_t) dp];
                    const float w = v + g * delayed;
                    buf[(size_t) dp] = w;
                    v = delayed - g * w;
                    if (++dp >= diffLen[c][i]) dp = 0;
                }
                in[c] = v;
            }
            if (++prePos >= preSize) prePos = 0;

            // Read the delay lines (the odd ones wobble slowly so the tail does not ring)
            float outs[numLines], sum = 0.0f;
            for (size_t i = 0; i < numLines; ++i)
            {
                const int lineSize = (int) lines[i].size();
                float d = len[i];
                if (i & 1)
                    d += mod * std::sin (lfo + (float) i * 0.9f);
                float rp = (float) wp[i] - d;
                if (rp < 0.0f) rp += (float) lineSize;
                const int i0 = juce::jmin (lineSize - 1, (int) rp), i1 = (i0 + 1) % lineSize;
                const float frac = rp - (float) i0;
                const float v = lines[i][(size_t) i0] + frac * (lines[i][(size_t) i1] - lines[i][(size_t) i0]);
                outs[i] = damp[i].lp (v) * fb[i];
                sum += outs[i];
            }
            lfo += lfoInc;
            if (lfo > 2.0f * kPi) lfo -= 2.0f * kPi;

            // Householder reflection, then write back with the new input
            sum *= 2.0f / (float) numLines;
            float wetL = 0.0f, wetR = 0.0f;
            for (size_t i = 0; i < numLines; ++i)
            {
                const int lineSize = (int) lines[i].size();
                lines[i][(size_t) wp[i]] = outs[i] - sum + in[i & 1] * 0.5f;
                if (++wp[i] >= lineSize) wp[i] = 0;
                wetL += outs[i] * tapL[i];
                wetR += outs[i] * tapR[i];
            }

            const float dry = juce::jmin (1.0f, 2.0f * (1.0f - mixSm)), wet = juce::jmin (1.0f, 2.0f * mixSm) * 0.7f;
            left[s] = left[s] * dry + wetL * wet;
            right[s] = right[s] * dry + wetR * wet;
        }
    }

private:
    static constexpr size_t numLines = 8, numDiff = 4;
    static constexpr float maxSize = 1.6f;
    static constexpr int baseLen[numLines] = { 1423, 1637, 1877, 2113, 2377, 2647, 2917, 3181 };   // samples at 48 kHz
    static constexpr int diffBase[numDiff] = { 229, 173, 613, 449 };
    static constexpr float tapL[numLines] = { 1, -1, 1, 1, -1, 1, -1, -1 };
    static constexpr float tapR[numLines] = { 1, 1, -1, 1, 1, -1, -1, 1 };

    float fs = 48000.0f, lfo = 0.0f, mixSm = 0.0f;
    int prePos = 0, wp[numLines] {};
    std::array<std::vector<float>, numLines> lines;
    std::array<OnePole, numLines> damp;
    std::array<std::array<std::vector<float>, numDiff>, 2> diff;
    int diffLen[2][numDiff] {}, diffPos[2][numDiff] {};
    std::array<std::vector<float>, 2> pre;
    std::array<Biquad, 2> lowCut;
};
} // namespace lev
