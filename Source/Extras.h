// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio
//
// Leviathan utilities and second pedal row: compressor, graphic EQ, chorus, delay, transposer and the tuner's
// pitch detector. Header-only; everything on the audio path is allocation-free at process time.
#pragma once

#include "Dsp.h"
#include <limits>
#include <vector>

namespace lev
{
inline int nextPow2 (int n) { int p = 1; while (p < n) p <<= 1; return p; }

// Four-point Hermite read from a power-of-two ring buffer, `delay` samples behind `writePos` (delay >= 2).
inline float readRing (const std::vector<float>& buf, int writePos, float delay)
{
    const int mask = (int) buf.size() - 1;
    const float pos = (float) writePos - delay;
    const float fl = std::floor (pos);
    const float t = pos - fl;
    const int i = (int) fl;
    const float xm = buf[(size_t) ((i - 1) & mask)], x0 = buf[(size_t) (i & mask)];
    const float x1 = buf[(size_t) ((i + 1) & mask)], x2 = buf[(size_t) ((i + 2) & mask)];
    const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

//==============================================================================
// Compressor pedal in front of the amp: soft-knee 4:1 with automatic make-up and a dry blend, for
// sustaining leads and evening out clean parts.
class Compressor
{
public:
    struct Params
    {
        float sustain = 0.5f;   // 0..1: threshold -14 .. -48 dB
        float attack = 0.4f;    // 0..1: 0.5 .. 50 ms
        float level = 0.5f;     // 0..1: -12 .. +12 dB
        float blend = 1.0f;     // 0 = dry, 1 = fully compressed
    };

    void prepare (float sampleRate) { fs = sampleRate; reduction = 0.0f; }
    void reset() { reduction = 0.0f; }

    static float attackMs (float v) { return 0.5f * std::pow (100.0f, v); }

    // Returns the lowest gain applied in the block (for the meter).
    float process (float* x, int n, const Params& p)
    {
        const Law law (p, fs);
        const float makeup = dbToGain (-law.thresh * Law::slope * 0.55f), out = dbToGain ((p.level - 0.5f) * 24.0f);
        float deepest = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            follow (law, x[i]);
            deepest = juce::jmax (deepest, reduction);
            const float wet = x[i] * dbToGain (-reduction) * makeup;
            x[i] = (x[i] + p.blend * (wet - x[i])) * out;
        }
        return dbToGain (-deepest);
    }

    // While the pedal is switched off it goes on listening and changes nothing. Its gain goes by what comes in and
    // not by what it puts out, so stepped on it is where it would be had it been on all along. Left where it last
    // stood, it came back holding the guitar down for a chord played long before, for as long as its release; and
    // started from nothing it would let the whole make-up gain through for an attack's length.
    void listen (const float* x, int n, const Params& p)
    {
        const Law law (p, fs);
        for (int i = 0; i < n; ++i)
            follow (law, x[i]);
    }

private:
    // Soft-knee 4:1 above a threshold the SUSTAIN knob sets, with the knob's attack and a fixed 120 ms release.
    struct Law
    {
        static constexpr float slope = 0.75f, knee = 8.0f;

        Law (const Params& p, float sampleRate)
            : thresh (-14.0f - 34.0f * p.sustain),
              att (1.0f - std::exp (-1.0f / (attackMs (p.attack) * 0.001f * sampleRate))),
              rel (1.0f - std::exp (-1.0f / (0.12f * sampleRate))) {}

        // The gain reduction, in dB, that a sample of this size asks for.
        float wanted (float size) const
        {
            const float over = 20.0f * std::log10 (size + 1.0e-9f) - thresh;
            if (over >= knee * 0.5f)       return over * slope;
            if (over > -knee * 0.5f)       return slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
            return 0.0f;
        }

        float thresh, att, rel;
    };

    void follow (const Law& law, float x)
    {
        const float want = law.wanted (std::abs (x));
        reduction += (want - reduction) * (want > reduction ? law.att : law.rel);
    }

    float fs = 48000.0f, reduction = 0.0f;   // dB
};

//==============================================================================
// Nine-band octave graphic equaliser, +/-12 dB a band, placed after the power amp.
class GraphicEq
{
public:
    static constexpr int numBands = 9;
    static float bandHz (int i)
    {
        static const float hz[numBands] = { 62.5f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
        return hz[juce::jlimit (0, numBands - 1, i)];
    }

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        reset();
    }

    // Empties the bands: for when the pedal is switched off. A raised band holds a note for a tenth of a second,
    // and left as it stood it let that out whenever the pedal was next switched on.
    void reset()
    {
        for (auto& b : bands) b.reset();
    }

    void update (const float* gainsDb, float levelDb)
    {
        for (int i = 0; i < numBands; ++i)
            bands[(size_t) i].peak (fs, bandHz (i), 1.4f, gainsDb[i]);
        level = dbToGain (levelDb);
    }

    float process (float x)
    {
        for (auto& b : bands) x = b.process (x);
        return x * level;
    }

private:
    std::array<Biquad, numBands> bands;
    float fs = 48000.0f, level = 1.0f;
};

//==============================================================================
// Stereo chorus after the cabinet. Classic: one swept voice a side, a quarter cycle apart.
// Tri: three voices a side at thirds of a cycle, for a thicker, steadier ensemble.
class Chorus
{
public:
    enum Mode { classic, tri };

    struct Params
    {
        int mode = classic;
        float rateHz = 0.8f, depth = 0.5f, mix = 0.5f, tone = 0.6f;
    };

    static float rateFromUnit (float v) { return 0.1f * std::pow (80.0f, v); }

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        for (size_t c = 0; c < 2; ++c)
        {
            buf[c].assign ((size_t) nextPow2 ((int) (fs * 0.05f) + 16), 0.0f);
            lp[c].reset();
        }
        w = 0; phase = 0.0f; mixSm = 0.0f;
    }

    void reset()
    {
        for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f);
        for (auto& f : lp) f.reset();
        mixSm = 0.0f;   // switched on again it fades in, as it does after prepare()
    }

    // Asked for a mix of nothing, the effect fades out; once this is true it can be left out without a step.
    bool faded() const { return mixSm < 1.0e-3f; }

    void process (float* left, float* right, int n, const Params& p)
    {
        const int voices = p.mode == tri ? 3 : 1;
        const float base = (p.mode == tri ? 0.012f : 0.008f) * fs, sweep = p.depth * (p.mode == tri ? 0.003f : 0.004f) * fs;
        const float inc = 2.0f * kPi * p.rateHz / fs, norm = 1.0f / std::sqrt ((float) voices);
        const float mixStep = 1.0f - std::exp (-1.0f / (0.03f * fs));
        const int mask = (int) buf[0].size() - 1;
        for (auto& f : lp) f.setCutoff (fs, 1500.0f * std::pow (9.0f, p.tone));
        float* io[2] = { left, right };

        for (int s = 0; s < n; ++s)
        {
            mixSm += (p.mix - mixSm) * mixStep;
            for (size_t c = 0; c < 2; ++c)
            {
                const float in = io[c][s];
                buf[c][(size_t) w] = in;
                float wet = 0.0f;
                for (int v = 0; v < voices; ++v)
                    wet += readRing (buf[c], w, base + sweep * std::sin (phase + (float) v * 2.0943951f + (float) c * 1.5707963f));
                wet = lp[c].lp (wet * norm);
                io[c][s] = in * (1.0f - 0.29f * mixSm) + wet * 0.71f * mixSm;   // mix 1 = equal dry and wet
            }
            w = (w + 1) & mask;
            phase += inc;
            if (phase > 2.0f * kPi) phase -= 2.0f * kPi;
        }
    }

private:
    std::array<std::vector<float>, 2> buf;
    std::array<OnePole, 2> lp;
    float fs = 48000.0f, phase = 0.0f, mixSm = 0.0f;
    int w = 0;
};

//==============================================================================
// Stereo delay after the cabinet. Digital: clean repeats. Tape: darker, saturating repeats with slow wow.
// Ping Pong: repeats alternate left and right. The repeats are high-passed so they stay out of the low end.
class Delay
{
public:
    enum Mode { digital, tape, pingPong };

    struct Params
    {
        int mode = digital;
        float timeMs = 350.0f, feedback = 0.35f, mix = 0.25f, tone = 0.5f;
    };

    static constexpr float maxSeconds = 3.0f;   // a quarter note at 20 BPM, the slowest tempo taken from a host
    static constexpr float maxFeedback = 0.95f;
    static float timeFromUnit (float v) { return 20.0f * std::pow (75.0f, v); }   // 20 ms .. 1.5 s

    // Seconds until the repeats have died away by 60 dB, for telling a host how long the plug-in rings on. Counts the
    // feedback alone, so the filters in the loop only make the real repeats go sooner.
    static double tailSeconds (int mode, float timeMs, float feedback)
    {
        const double time = juce::jlimit (0.0, (double) maxSeconds, 0.001 * (double) timeMs);
        const double fb = juce::jlimit (0.0, (double) maxFeedback, (double) feedback);
        if (fb < 0.001)
            return time;   // the one repeat
        const double repeats = std::ceil (std::log (0.001) / std::log (fb));
        return time * (1.0 + repeats * (mode == pingPong ? 2.0 : 1.0));   // ping pong loses half as much a hop
    }

    // Note length in beats for the sync choices after "Free": 1/4, dotted 1/8, 1/8, 1/8 triplet, 1/16.
    static float syncBeats (int choice)
    {
        static const float beats[] = { 1.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f };
        return beats[juce::jlimit (0, 4, choice - 1)];
    }

    void prepare (float sampleRate)
    {
        fs = sampleRate;
        for (size_t c = 0; c < 2; ++c)
        {
            buf[c].assign ((size_t) nextPow2 ((int) (fs * (maxSeconds + 0.1f))), 0.0f);
            lp[c].reset(); hp[c].reset();
        }
        w = 0; current = -1.0f; lfo = 0.0f; mixSm = 0.0f;
        written = (int) buf[0].size();   // all of it is silence, and may be read
    }

    // Forgets the repeats without wiping the lines: what they hold is marked as not to be read again, and they fill
    // with new sound from here on. At 192 kHz the lines are 8 MB, and clearing them cost the one audio callback in
    // which a footswitch's fade ends a third of a millisecond and more: as long as a 64-sample callback lasts.
    void reset()
    {
        written = 0;
        for (auto& f : lp) f.reset();
        for (auto& f : hp) f.reset();
        current = -1.0f;
        mixSm = 0.0f;
    }

    // Asked for a mix of nothing, the repeats fade out; once this is true the delay can be left out without a step.
    bool faded() const { return mixSm < 1.0e-3f; }

    void process (float* left, float* right, int n, const Params& p)
    {
        const bool isTape = p.mode == tape;
        const float target = juce::jlimit (16.0f, maxSeconds * fs, p.timeMs * 0.001f * fs);
        if (current < 0.0f) current = target;
        const float glide = 1.0f - std::exp (-1.0f / (0.08f * fs));   // time changes bend the pitch, as on tape
        const float fb = juce::jlimit (0.0f, maxFeedback, p.feedback), fbHalf = std::sqrt (fb);
        const float mixStep = 1.0f - std::exp (-1.0f / (0.03f * fs));
        const float lfoInc = 2.0f * kPi * 0.6f / fs;
        const int mask = (int) buf[0].size() - 1;
        for (size_t c = 0; c < 2; ++c)
        {
            lp[c].setCutoff (fs, 800.0f * std::pow (15.0f, p.tone) * (isTape ? 0.6f : 1.0f));
            hp[c].setCutoff (fs, isTape ? 160.0f : 110.0f);
        }

        for (int s = 0; s < n; ++s)
        {
            mixSm += (p.mix - mixSm) * mixStep;
            current += (target - current) * glide;
            float d = current;
            if (isTape)
            {
                d += juce::jmin (0.0012f * current, 0.0006f * fs) * std::sin (lfo);
                lfo += lfoInc;
                if (lfo > 2.0f * kPi) lfo -= 2.0f * kPi;
            }
            d = juce::jmax (4.0f, d);

            float out[2];
            const bool readable = (float) written >= d + 3.0f;   // the four samples a read takes are all from after the last reset
            for (size_t c = 0; c < 2; ++c)
            {
                out[c] = hp[c].hp (lp[c].lp (readable ? readRing (buf[c], w, d) : 0.0f));
                if (isTape)
                    out[c] = std::tanh (out[c] * 1.3f) * 0.77f;
            }

            const float inL = left[s], inR = right[s];
            if (p.mode == pingPong)
            {
                buf[0][(size_t) w] = 0.5f * (inL + inR) + fbHalf * out[1];
                buf[1][(size_t) w] = fbHalf * out[0];
            }
            else
            {
                buf[0][(size_t) w] = inL + fb * out[0];
                buf[1][(size_t) w] = inR + fb * out[1];
            }
            w = (w + 1) & mask;
            if (written <= mask)
                ++written;

            left[s] = inL + mixSm * out[0];
            right[s] = inR + mixSm * out[1];
        }
    }

private:
    std::array<std::vector<float>, 2> buf;
    std::array<OnePole, 2> lp, hp;
    float fs = 48000.0f, current = -1.0f, lfo = 0.0f, mixSm = 0.0f;
    int w = 0;
    int written = 0;   // samples put into the lines since the last reset, up to their length: older ones are not read
};

//==============================================================================
// Transpose: shifts the guitar by whole semitones so a lower (or higher) tuning can be tried without
// retuning. A delay line is read faster or slower than it is written; whenever the read point runs out of
// room it jumps by a stretch chosen to line the waveform up with itself, and the jump is crossfaded.
// Adds a varying 3-30 ms of delay while it is shifting; at 0 semitones it is a straight wire.
class Transposer
{
public:
    void prepare (float sampleRate)
    {
        fs = sampleRate;
        buf.assign ((size_t) nextPow2 ((int) (fs * 0.25f)), 0.0f);
        mask = (int) buf.size() - 1;
        fadeLen = juce::jmax (16, (int) (0.006f * fs));
        corrLen = juce::jmax (32, (int) (0.010f * fs));
        span = 0.028f * fs;
        minJump = 0.0035f * fs;
        // The splice search looks at the waveform at about 48 kHz whatever the sample rate. Stepping through every
        // sample, one search at 192 kHz compared sixteen times as many samples as at 48 kHz, all in a single call.
        thin = juce::jmax (1, juce::roundToInt (fs / 48000.0f));
        scratch.assign ((size_t) span / 2 + 4, 0.0f);
        stale = true;
        setSemitones (semitones);
        reset();
    }

    // Empties the line and starts the read point over, as prepare() leaves them, without allocating: for a
    // transposer that has stood still while the amp ran in mono, and still holds the guitar of that moment.
    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        searchCost = 0;
        w = 0; fadeLeft = 0;
        delay = oldDelay = floorDelay();
    }

    void setSemitones (int s)
    {
        if (s != semitones || stale)
        {
            stale = false;
            semitones = s;
            step = 1.0f - std::pow (2.0f, (float) s / 12.0f);   // growth of the read delay per sample
            delay = juce::jlimit (floorDelay(), floorDelay() + span, delay);
        }
    }

    // How many pairs of samples the last splice search compared: the work that one call of process() can hold.
    int lastSearchCost() const { return searchCost; }

    float process (float x)
    {
        buf[(size_t) w] = x;
        if (semitones == 0)
        {
            w = (w + 1) & mask;
            return x;
        }

        float y = readRing (buf, w, delay);
        if (fadeLeft > 0)
        {
            const float t = (float) fadeLeft / (float) fadeLen;   // weight of the tap being left
            const float f = t * t * (3.0f - 2.0f * t);
            y += f * (readRing (buf, w, juce::jmax (2.0f, oldDelay)) - y);   // never past the write head
            oldDelay += step;
            --fadeLeft;
        }
        delay += step;

        if (fadeLeft == 0)
        {
            if (step > 0.0f && delay > floorDelay() + span)   jump (-1);   // shifting down: skip forward
            else if (step < 0.0f && delay < floorDelay())     jump (+1);   // shifting up: fall back
        }

        w = (w + 1) & mask;
        return y;
    }

private:
    // Shifting up, the tap being faded out keeps closing on the write head, so it needs the fade's length in hand.
    float floorDelay() const { return step < 0.0f ? (float) fadeLen * juce::jmin (1.0f, -step) + 4.0f : 0.002f * fs + 4.0f; }

    float mismatch (int base, int lag, int stride)
    {
        float e = 0.0f;
        for (int k = 0; k < corrLen; k += stride)
        {
            const float d = buf[(size_t) ((base - k) & mask)] - buf[(size_t) ((base - lag - k) & mask)];
            e += d * d;
        }
        searchCost += (corrLen + stride - 1) / stride;
        return e;
    }

    // dir -1: move the read point `lag` samples later (less delay); dir +1: `lag` samples earlier.
    void jump (int dir)
    {
        const int base = w - (int) delay;                               // where the read point is now
        const int room = (int) span - 2;
        // Shifting up, the read point gives up fadeLen * -step samples of delay while its jump is faded in. A jump
        // shorter than that would leave it under the floor again at the end of its own fade, and the tap the next
        // jump fades out would then run past the write head into audio from a whole ring ago.
        const int lo = dir > 0 ? juce::jmax ((int) minJump, (int) std::ceil ((float) fadeLen * -step) + 2) : (int) minJump;
        if (room <= lo + 4) return;

        // Coarse search for the lags at which the waveform repeats, then keep the longest good one. At 48 kHz every
        // second lag is tried on every fourth sample; at higher rates both steps widen by `thin`, so the search
        // covers the same stretch of time with the same amount of work.
        const int lagStep = 2 * thin, stride = 4 * thin;
        searchCost = 0;
        float best = 1.0e30f;
        const int count = juce::jmin ((int) scratch.size(), (room - lo) / lagStep + 1);
        for (int i = 0; i < count; ++i)
        {
            const int lag = lo + lagStep * i;
            scratch[(size_t) i] = dir < 0 ? mismatch (base + lag, lag, stride) : mismatch (base, lag, stride);
            best = juce::jmin (best, scratch[(size_t) i]);
        }
        int pick = lo;
        for (int i = count - 1; i >= 0; --i)
            if (scratch[(size_t) i] <= best * 1.2f + 1.0e-9f) { pick = lo + lagStep * i; break; }

        // Then to the sample, among the lags the coarse search stepped over.
        float fine = 1.0e30f;
        int lag = pick;
        for (int c = juce::jmax (lo, pick - lagStep); c <= juce::jmin (room, pick + lagStep); ++c)
        {
            const float e = dir < 0 ? mismatch (base + c, c, thin) : mismatch (base, c, thin);
            if (e < fine) { fine = e; lag = c; }
        }

        oldDelay = delay;
        delay += (float) (dir * lag);
        fadeLeft = fadeLen;
    }

    std::vector<float> buf, scratch;
    float fs = 48000.0f, step = 0.0f, delay = 100.0f, oldDelay = 100.0f, span = 1344.0f, minJump = 168.0f;
    int semitones = 0, mask = 0, w = 0, fadeLen = 288, corrLen = 480, fadeLeft = 0, thin = 1, searchCost = 0;
    bool stale = true;   // the sample rate changed: work the step and limits out again
};

//==============================================================================
// Tuner. The audio thread feeds a band-limited, decimated copy of the dry guitar into a small FIFO;
// the editor pulls it and runs a McLeod (normalised square difference) pitch detector on the last 170 ms.
struct PitchResult
{
    bool valid = false;
    float hz = 0.0f, clarity = 0.0f;

    // Nearest equal-tempered note (MIDI number) and the offset from it in cents, for A4 = refHz.
    int note (float refHz = 440.0f) const { return juce::roundToInt (69.0f + 12.0f * std::log2 (hz / refHz)); }
    float cents (float refHz = 440.0f) const { return 100.0f * (69.0f + 12.0f * std::log2 (hz / refHz) - (float) note (refHz)); }
};

class PitchDetector
{
public:
    static constexpr int window = 2048;

    void prepare (float sampleRate)
    {
        rate = sampleRate;
        maxLag = juce::jmin (window / 2, (int) (rate / 27.0f));   // down to A0
        minLag = juce::jmax (2, (int) (rate / 1500.0f));
        nsdf.assign ((size_t) maxLag + 2, 0.0f);
    }

    PitchResult analyse (const float* x)
    {
        PitchResult r;
        double energy = 0.0;
        for (int i = 0; i < window; ++i) energy += (double) x[i] * x[i];
        if (energy / window < 1.0e-7)   // below about -70 dB: nothing to tune
            return r;

        double m = 2.0 * energy;
        for (int tau = 0; tau <= maxLag; ++tau)
        {
            if (tau > 0)
                m -= (double) x[tau - 1] * x[tau - 1] + (double) x[window - tau] * x[window - tau];
            double acf = 0.0;
            for (int i = 0; i < window - tau; ++i) acf += (double) x[i] * x[i + tau];
            nsdf[(size_t) tau] = m > 1.0e-12 ? (float) (2.0 * acf / m) : 0.0f;
        }

        // The highest point of each positive lobe after the first zero crossing; take the first that comes
        // close to the best, so a strong harmonic does not win over the fundamental.
        int tau = 1;
        while (tau < maxLag && nsdf[(size_t) tau] > 0.0f) ++tau;
        float bestPeak = 0.0f;
        int peaks[64], numPeaks = 0;
        while (tau < maxLag && numPeaks < 64)
        {
            while (tau < maxLag && nsdf[(size_t) tau] <= 0.0f) ++tau;
            int top = tau;
            while (tau < maxLag && nsdf[(size_t) tau] > 0.0f)
            {
                if (nsdf[(size_t) tau] > nsdf[(size_t) top]) top = tau;
                ++tau;
            }
            if (top >= minLag && top < maxLag && nsdf[(size_t) top] > 0.0f)
            {
                peaks[numPeaks++] = top;
                bestPeak = juce::jmax (bestPeak, nsdf[(size_t) top]);
            }
        }
        if (numPeaks == 0 || bestPeak < 0.6f)
            return r;

        for (int i = 0; i < numPeaks; ++i)
        {
            const int t = peaks[i];
            if (nsdf[(size_t) t] < 0.93f * bestPeak)
                continue;
            const float a = nsdf[(size_t) t - 1], b = nsdf[(size_t) t], c = nsdf[(size_t) t + 1];
            const float denom = a - 2.0f * b + c;
            const float shift = std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f;
            r.valid = true;
            r.hz = rate / ((float) t + juce::jlimit (-1.0f, 1.0f, shift));
            r.clarity = b;
            break;
        }
        return r;
    }

private:
    float rate = 12000.0f;
    int maxLag = 400, minLag = 8;
    std::vector<float> nsdf;
};

class Tuner
{
public:
    void prepare (double sampleRate)
    {
        const juce::ScopedLock reading (readLock);
        const juce::SpinLock::ScopedLockType writing (writeLock);
        factor = juce::jmax (1, juce::roundToInt (sampleRate / 12000.0));
        rate = (float) sampleRate / (float) factor;
        for (auto& f : aa) { f.reset(); f.lowpass ((float) sampleRate, 1800.0f); }
        follow = 1.0f - std::exp (-1.0f / (0.05f * (float) sampleRate));
        heard = { 0.0f, 0.0f };
        listening = 0;
        phase = 0;
        fifo.reset();
        detector.prepare (rate);
        std::fill (history.begin(), history.end(), 0.0f);
        fresh = 0;
        broken = false;
    }

    // Audio thread, as the tuner is switched on: nothing it heard while it was last open is carried over. The
    // filters start again here, and the next sample goes into the queue behind a break mark, at which poll() throws
    // away what it had gathered. Without that the first reading after opening the tuner could be the note of the
    // last time.
    void startOver()
    {
        const juce::SpinLock::ScopedTryLockType sl (writeLock);
        if (! sl.isLocked())
            return;   // prepare() is at work, and leaves everything clean itself
        for (auto& f : aa) f.reset();
        heard = { 0.0f, 0.0f };
        listening = 0;
        phase = 0;
        broken = true;
    }

    // Message thread, as the tuner is opened: the same from the reading side, for a poll() that comes before the
    // audio thread has run its next block. What is still queued from the last time goes too.
    void forget()
    {
        const juce::ScopedLock reading (readLock);
        {
            const auto stale = fifo.read (fifo.getNumReady());
            juce::ignoreUnused (stale);
        }
        std::fill (history.begin(), history.end(), 0.0f);
        fresh = 0;
    }

    // Audio thread. With a second input the tuner listens to the louder of the two, and changes over only once the
    // other has been clearly louder (6 dB): a guitar on either one is heard, and so is one that comes in on both
    // in opposite polarity, which an average of the two would cancel to nothing. Only prepare() can keep a block
    // out (false); reading the tuner never does, because the FIFO has one writer and one reader.
    bool push (const float* x, int n) { return push (x, nullptr, n); }
    bool push (const float* left, const float* right, int n)
    {
        const juce::SpinLock::ScopedTryLockType sl (writeLock);
        if (! sl.isLocked())
            return false;
        for (int i = 0; i < n; ++i)
        {
            float x = left[i];
            if (right != nullptr)
            {
                const float other = right[i];
                heard[0] += follow * (x * x + 1.0e-20f - heard[0]);
                heard[1] += follow * (other * other + 1.0e-20f - heard[1]);
                if (heard[(size_t) (1 - listening)] > 4.0f * heard[(size_t) listening])
                    listening = 1 - listening;
                if (listening == 1)
                    x = other;
            }
            const float v = aa[1].process (aa[0].process (x));
            if (++phase >= factor)
            {
                phase = 0;
                // A sample that does not follow on to the one before it takes a break mark with it: one more place.
                const int places = broken ? 2 : 1;
                if (fifo.getFreeSpace() < places)
                {
                    broken = true;   // full: nobody has read it for two thirds of a second, and this sample is lost
                    continue;        // (poll() throws a full queue away, so nothing this old is ever read)
                }
                const auto scope = fifo.write (places);
                const auto put = [this, &scope] (int index, float value)
                {
                    ring[(size_t) (index < scope.blockSize1 ? scope.startIndex1 + index
                                                             : scope.startIndex2 + index - scope.blockSize1)] = value;
                };
                if (broken)
                    put (0, breakMark());
                put (places - 1, std::isfinite (v) ? v : 0.0f);   // nothing but a mark is ever a non-number in the queue
                broken = false;
            }
        }
        return true;
    }

    // Message thread: returns true when there was enough new audio for a fresh reading. The audio thread is not
    // held up while the pitch is worked out.
    bool poll (PitchResult& result)
    {
        const juce::ScopedLock reading (readLock);
        if (fifo.getFreeSpace() < 2)
        {
            // The queue is full: nobody has read it for two thirds of a second (a stalled editor), and what it holds
            // is the sound of that long ago, with everything since lost. It goes unread, and so does what was
            // gathered before it: a reading from it would be of what was played then, not of what is played now.
            const auto stale = fifo.read (fifo.getNumReady());
            juce::ignoreUnused (stale);
            std::fill (history.begin(), history.end(), 0.0f);
            fresh = 0;
            return false;
        }
        return read (result);
    }

    // Offline use (tests): feed audio and analyse the latest window, however long ago it was queued.
    PitchResult analyseNow()
    {
        const juce::ScopedLock reading (readLock);
        PitchResult r;
        fresh = 256;
        read (r);
        return r;
    }

private:
    static float breakMark() { return std::numeric_limits<float>::quiet_NaN(); }

    // Message thread: takes what is queued and, with enough of it new, works out the pitch.
    bool read (PitchResult& result)
    {
        for (int ready = fifo.getNumReady(); ready > 0;)
        {
            const auto scope = fifo.read (juce::jmin (ready, PitchDetector::window));
            gather (ring.data() + scope.startIndex1, scope.blockSize1);
            gather (ring.data() + scope.startIndex2, scope.blockSize2);
            ready -= scope.blockSize1 + scope.blockSize2;
        }
        if (fresh < 256)
            return false;
        fresh = 0;
        result = detector.analyse (history.data());
        return true;
    }

    // Message thread: a run of samples from the queue goes onto the end of what has been gathered. At a break mark
    // the sound before does not follow on to the sound after: the queue ran full while nobody was reading (a
    // stalled editor) and lost samples there, or the tuner was closed and has been opened again. Analysed together
    // the two sides gave a reading that belonged to neither, so what was gathered goes, and the reading starts
    // again with what follows the mark.
    void gather (const float* from, int count)
    {
        while (count > 0)
        {
            int run = 0;
            while (run < count && ! std::isnan (from[run]))
                ++run;
            if (run > 0)
            {
                std::copy (history.begin() + run, history.end(), history.begin());
                std::copy (from, from + run, history.end() - run);
                fresh += run;
            }
            if (run < count)   // a break mark
            {
                std::fill (history.begin(), history.end(), 0.0f);
                fresh = 0;
                ++run;
            }
            from += run;
            count -= run;
        }
    }

    juce::CriticalSection readLock;   // poll against prepare: the history and the detector
    juce::SpinLock writeLock;         // push against prepare: the filters and the decimator
    std::array<Biquad, 2> aa;
    std::array<float, 2> heard { 0.0f, 0.0f };   // how loud each input has been lately (mean square over 50 ms)
    float follow = 0.0f;
    int listening = 0;                           // the input the tuner is on
    int factor = 4, phase = 0, fresh = 0;
    float rate = 12000.0f;
    juce::AbstractFifo fifo { 8192 };
    bool broken = false;                         // audio thread: the next sample does not follow on to the last one queued
    std::array<float, 8192> ring {};
    std::array<float, PitchDetector::window> history {};
    PitchDetector detector;
};

//==============================================================================
// Tap tempo: the beat is the average spacing of up to the last four taps. A pause of two seconds starts over.
struct TapTempo
{
    static constexpr float minBpm = 40.0f, maxBpm = 300.0f;

    // Call on each tap with a millisecond clock. Returns the tempo, or 0 while there is only one tap to go on.
    float tap (double nowMs)
    {
        if (count > 0 && (nowMs - times[(size_t) count - 1] > 2000.0 || nowMs <= times[(size_t) count - 1]))
            count = 0;
        if (count == (int) times.size())
        {
            std::copy (times.begin() + 1, times.end(), times.begin());
            --count;
        }
        times[(size_t) count++] = nowMs;
        if (count < 2)
            return 0.0f;
        const double beatMs = (times[(size_t) count - 1] - times[0]) / (double) (count - 1);
        return juce::jlimit (minBpm, maxBpm, (float) (60000.0 / beatMs));
    }

    void reset() { count = 0; }

private:
    std::array<double, 4> times {};
    int count = 0;
};

//==============================================================================
// Metronome: one plain tick a beat, no accents. Each tick starts on the first sample at or after its beat and
// the fraction is carried, so the click never drifts against the tempo.
class Metronome
{
public:
    static constexpr float level = 0.3f;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        length = (int) (0.04 * fs);
        restart (0.0);
    }

    // The next tick falls this many beats from now (0: straight away).
    void restart (double beatsAway)
    {
        pendingBeats = beatsAway;
        age = length;
    }

    // Adds the click to every channel. Returns how many ticks started in this block. The way to the next tick is
    // counted in beats and not in samples, so a change of tempo moves the tick that is already on its way: from 40
    // to 300 BPM just after a tick, the next one comes a fifth of a second later, not a second and a half.
    int process (float* const* io, int channels, int n, float bpm)
    {
        const double perSample = (double) juce::jlimit (TapTempo::minBpm, TapTempo::maxBpm, bpm) / (60.0 * fs);   // beats
        if (pendingBeats >= 0.0)
        {
            untilNext = pendingBeats;
            pendingBeats = -1.0;
        }

        int started = 0;
        for (int i = 0; i < n; ++i)
        {
            if (untilNext < 1.0e-9)   // the margin keeps rounding from pushing a beat that lands on a sample to the next one
            {
                untilNext += 1.0;
                age = 0;
                ++started;
            }
            untilNext -= perSample;

            if (age < length)
            {
                const double t = (double) age / fs;
                const float tick = level * (float) (std::exp (-t / 0.006) * std::sin (2.0 * juce::MathConstants<double>::pi * 1600.0 * t));
                for (int c = 0; c < channels; ++c)
                    io[c][i] += tick;
                ++age;
            }
        }
        return started;
    }

private:
    double fs = 48000.0, untilNext = 0.0, pendingBeats = 0.0;   // untilNext: beats to go to the next tick
    int length = 1920, age = 1920;
};
} // namespace lev
