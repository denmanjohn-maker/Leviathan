// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "Dsp.h"
#include "Effects.h"
#include "Extras.h"

class LeviathanProcessor final : public juce::AudioProcessor,
                                 private juce::Timer
{
public:
    LeviathanProcessor();
    ~LeviathanProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Leviathan"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;   // what rings on with the settings as they are
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    // Programs, as the host sees them: the factory presets. In a VST3 host the list stays the one 0.1.0 had (see
    // getNumPrograms); the presets added since are chosen in the plug-in's own menu there.
    int getNumPrograms() override;
    int getCurrentProgram() override { return hostProgram.load(); }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    // The factory presets, all of them, each under the number a session stores.
    static int getNumFactoryPresets();
    static juce::String getFactoryPresetName (int);
    int getCurrentFactoryPreset() const { return currentProgram.load(); }
    void loadFactoryPreset (int);
    juce::String getProgramGenre (int) const;   // section heading for the preset menu; empty for none
    float getProgramTrimDb (int) const;         // the level trim built into a factory preset

    // User presets: one XML file each in the preset folder. Global settings (input, output, oversampling,
    // transpose, standby) are neither stored in nor changed by a preset.
    static juce::File getUserPresetDir();
    static void setUserPresetDir (const juce::File&);          // for tests
    static juce::StringArray getUserPresetNames();
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::String& name);
    bool deleteUserPreset (const juce::String& name);
    juce::String getCurrentUserPreset() const;                                 // empty while a factory preset is current
    int getPresetStamp() const { return presetStamp.load(); }                  // changes whenever the menu should refresh

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Cabinet slots: 0 = A, 1 = B.
    void setUserIR (int slot, const juce::File&);
    juce::File getUserIR (int slot) const;
    static int userCabIndex() { return (int) lev::cabVoicings().size(); }
    lev::MicSetup micSetup (int slot) const;
    bool cabUsesFile (int slot) const { return cabSlots[(size_t) slot].fromFile.load(); }   // a loaded IR has its mic baked in
    bool userIRFailed (int slot) const;   // set to the User IR, but its file is missing or unreadable: the first cabinet plays
    int cabRevision (int slot) const  { return cabSlots[(size_t) slot].builtStamp.load(); } // moves on with every file set, the same one again included

    // Reads an impulse-response file the way the cabinet takes it: at most its first maxIrSeconds, one or two
    // channels (the cabinet plays the first). False for a file that cannot be read or holds nothing above -80 dB;
    // the slot then plays the first built-in cabinet instead.
    static constexpr double maxIrSeconds = 10.0;
    static bool readImpulseResponse (const juce::File&, juce::AudioBuffer<float>& ir, double& fileRate);

    // What the plug-in's timer does: brings the cabinets up to date with their settings and reports the latency.
    // For tests and other use without a running message loop.
    void refreshNow();

    // Builds whichever cabinets the settings now ask for, on the calling thread, so that they are in place for the
    // next block and not whenever the timer next comes round. Not for the audio thread of a live host.
    void stageCabinets();

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> outputLevel { 0.0f };     // drives the glow in the UI
    std::atomic<float> gateReduction { 1.0f };   // suppressor gain, 1 = open, for its meter
    std::atomic<float> compReduction { 1.0f };   // compressor gain, for its meter
    std::atomic<float> inputLevel { 0.0f };      // peak after the input control, for the meters
    std::atomic<float> meterOut { 0.0f };        // peak at the output
    // Set by any block that reaches full scale and left set until the editor takes them: the two levels above fall
    // back block by block, so an overload shorter than the editor's 30 Hz look would otherwise go unseen.
    std::atomic<bool> inputClipped { false }, outputClipped { false };
    std::atomic<juce::uint32> audioBlocks { 0 }; // counts processBlock calls, so the UI can tell when audio has stopped

    // Tuner: while on, the editor polls `tuner` for the pitch of the dry guitar.
    std::atomic<bool> tunerOn { false }, tunerMute { true };
    lev::Tuner tuner;

    // Tempo for the delay's note values and the metronome: the host's whenever it gives one, otherwise the
    // plug-in's own, which is saved with the session.
    float getTempo() const          { const float host = hostTempo.load(); return host > 0.0f ? host : ownTempo.load(); }
    bool tempoFromHost() const      { return hostTempo.load() > 0.0f; }
    void setTempo (float bpm);                   // the plug-in's own tempo, 40 to 300 BPM
    void tapTempo()                 { tapTempo (juce::Time::getMillisecondCounterHiRes()); }
    void tapTempo (double nowMs);                // message thread: call on each tap
    bool clickAvailable() const     { return wrapperType == wrapperType_Standalone; }   // a DAW has its own

    // Input calibration: listens to the guitar as it reaches the amp, then sets INPUT so that the hardest strum
    // peaks at -12 dBFS, the level the amp and the presets are voiced for.
    static constexpr float calibrationTargetDb = -12.0f;
    enum class Calibration
    {
        noSignal,    // nothing was played (or no calibration was running): INPUT stays as it was
        done,        // INPUT is set and the hardest strum now peaks at the target
        tooQuiet,    // INPUT is at the top of its range and the strum still falls short: more gain is needed at the interface
        clipping     // an input reached full scale: the interface has to come down first. INPUT is set all the same,
                     // unless nothing reached the amp to set it by (two inputs that cancel with the routing on Mono or Wide)
    };
    void beginInputCalibration();
    void cancelInputCalibration()   { calibrating = false; }
    Calibration finishInputCalibration();
    bool isCalibrating() const      { return calibrating.load(); }
    // The loudest it heard: as the amp gets the guitar (two inputs averaged unless the routing is Stereo), which the
    // gain is worked out from, and on any one input by itself, which is what shows clipping at the interface.
    float calibrationPeakDb() const      { return juce::Decibels::gainToDecibels (calPeak.load(), -200.0f); }
    float calibrationInputPeakDb() const { return juce::Decibels::gainToDecibels (calInputPeak.load(), -200.0f); }
    std::atomic<bool> clickOn { false };         // metronome: never saved, so it is off whenever the plug-in loads
    std::atomic<juce::uint32> beats { 0 };       // counts the metronome's ticks, for a lamp

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override { refreshNow(); }
    void resetToneParameters();
    void processChunk (float* const* io, int numIn, int numOut, int n);
    void applyCabFilters (float* const* io, int n);
    void putToRest();                 // audio thread, as the amp goes on standby
    bool tunerListening();            // audio thread: whether the tuner is on, starting it over as it comes on
    void measureCalibration (const juce::AudioBuffer<float>&, int numIn);

    // One cabinet slot: the convolver that is playing and a spare. A new cabinet (another model, a moved microphone,
    // a loaded file) is always built into the spare, away from the audio thread, and then faded in over 50 ms. The
    // convolver the audio thread is running is never loaded into: JUCE's Convolution does not allow its load and
    // process calls to overlap.
    struct CabSlot
    {
        enum State { idle, building, ready, fading };

        explicit CabSlot (juce::dsp::ConvolutionMessageQueue& queue)
            : conv { juce::dsp::Convolution (queue), juce::dsp::Convolution (queue) } {}

        std::array<juce::dsp::Convolution, 2> conv;
        std::atomic<int> state { idle };      // idle > building > ready (builder) > fading > idle (audio thread)
        std::atomic<int> active { 0 };        // which of the two is playing: changed by the audio thread, at the end of a fade
        int fadePos = 0;                      // audio thread: how far the fade has come, in samples

        // What the newest build was made from, so that anyone can tell whether another is due.
        std::atomic<int> builtCab { -1 }, builtStamp { -1 }, builtMicType { 0 };
        std::atomic<float> builtMicPos { 0.0f }, builtMicDist { 0.0f };
        std::atomic<bool> fromFile { false };
        std::atomic<float> seconds { 0.045f };   // length of the impulse response, for the tail

        std::atomic<int> irStamp { 0 };       // goes up each time a file is set
        juce::File userIR;                    // guarded by irLock
    };
    bool cabIsStale (int slot) const;
    bool buildSpareCab (int slot);
    void buildCab (int slot, juce::dsp::Convolution&);   // with cabBuildLock held
    void runCab (int slot, float* const* io, int n, bool play);
    void cabsSwitchedOut();           // audio thread: IR BYPASS or standby has taken the cabinet section out
    void flushCabs (int n);           // ...after which the convolvers run on silence until they are empty
    int cabFlushLength() const;
    void addClick (juce::AudioBuffer<float>&, int numOut);
    float raw (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    juce::AudioParameterBool* bypassParam = nullptr;
    void setCurrentUserPreset (const juce::String&);
    std::atomic<int> currentProgram { 0 };  // the factory preset last chosen
    std::atomic<int> hostProgram { 0 };     // ...and the last of them the host has in its list: what it is told is current
    juce::CriticalSection presetNameLock;   // a host may save or restore its session on a thread of its own
    juce::String currentUserPreset;         // guarded by presetNameLock
    std::atomic<int> presetStamp { 0 };
    std::atomic<float> hostTempo { 0.0f }, ownTempo { 120.0f };   // hostTempo 0: the host gives none
    std::atomic<bool> clickRestart { false }, calibrating { false };
    std::atomic<float> calPeak { 0.0f }, calInputPeak { 0.0f };   // the loudest samples heard while calibrating
    bool clickWasOn = false;
    lev::TapTempo taps;
    lev::Metronome click;

    double sampleRate = 48000.0;
    int maxBlock = 512;

    std::array<lev::Suppressor, 2> suppressors;
    std::array<lev::Overdrive, 2> overdrives;
    std::array<lev::Phaser, 2> phaserPre, phaserPost;   // before the amp (oversampled) / after the cabinet
    lev::Reverb reverb;
    bool reverbWasOn = false;
    // Audio thread: which of the sections that are skipped while switched off ran in the last block. One that goes
    // off is emptied there and then: left as it stood, it played the end of that moment when it next came on.
    bool punchWasOn = false, eqWasOn = false, postPhaserWasOn = false, onStandby = false, tunerWasOn = false, tuning = false;
    std::array<lev::Transposer, 2> transposers;
    std::array<lev::Compressor, 2> compressors;
    std::array<lev::GraphicEq, 2> graphicEqs;
    lev::Chorus chorus;
    lev::Delay delay;
    bool chorusWasOn = false, delayWasOn = false;
    std::array<lev::AmpCore, 2> cores;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers;   // 2x, 4x, 8x
    int activeFactorIndex = -1;   // 0 = off, 1..3 = oversamplers[i-1]

    // The settings of the oversampled stages (the pedals in front of the amp, the preamp and the power amp)
    // and of the suppressor.
    struct AmpSetup
    {
        lev::AmpParams amp;
        lev::Overdrive::Params overdrive;
        lev::Phaser::Params phaser;
        lev::Suppressor::Params suppressor;   // not oversampled, but its gate reaches into the amp
        bool overdriveOn = false, phaserOn = false, phaserPost = false;
        bool phaserPre = false;               // the phaser is on and in front of the amp
    };
    AmpSetup ampSetup() const;
    static bool sameSetup (const AmpSetup&, const AmpSetup&);
    // Sets those stages up and brings them to rest. The phaser in front keeps its place in its sweep unless told to
    // start it from the top.
    void prepareAmp (int factorIndex, const AmpSetup&, bool sweepFromTheTop = false);
    AmpSetup restSetup;                                   // the settings they were last brought to rest with
    bool ampCold = true;                                  // audio thread: no block has run since prepareToPlay

    // The switches that cannot be thrown under a sounding amp without a jump: each of them moves the level the
    // valves rest at, or brings in stages that have stood still. A change to one is not taken at once. The amp's
    // output is faded out (3 ms), the amp is set up afresh and at rest for the new settings, and faded in again
    // (10 ms): silent with nothing played, a short dip under a note.
    struct AmpSwitches
    {
        int channel = 2, tube = 0, odVoice = 0, routing = 0;
        bool powerAmp = true, odOn = false, phaserPre = false;

        bool operator== (const AmpSwitches& o) const
        {
            return channel == o.channel && routing == o.routing && phaserPre == o.phaserPre
                && powerAmp == o.powerAmp && (! powerAmp || tube == o.tube)     // the valves of a power amp that is out
                && odOn == o.odOn && (! odOn || odVoice == o.odVoice);          // and the voice of a pedal that is off wait
        }
    };
    AmpSwitches wantedSwitches (int numIn) const;         // as the controls stand
    void holdSwitches (AmpSetup&) const;                  // ...and as the amp is running: `live` put into a setup
    int samplesToAmpRestart (int numIn) const;
    void restartAmp (const AmpSwitches&, int numIn);
    AmpSwitches live;                                     // audio thread: what the amp is running with
    float ampFade = 1.0f, ampFadeDown = 0.01f, ampFadeUp = 0.002f;   // the gain on the amp's output, and its steps a sample

    juce::dsp::ConvolutionMessageQueue cabQueue;          // one loader thread for all four convolvers; declared before them
    std::array<CabSlot, 2> cabSlots { CabSlot (cabQueue), CabSlot (cabQueue) };
    juce::CriticalSection cabBuildLock;                   // one cabinet is built at a time; never taken by live audio
    juce::CriticalSection irLock;                         // the IR file names
    juce::dsp::ProcessSpec cabSpec { 48000.0, 512, 2 };   // guarded by cabBuildLock
    int cabFadeLength = 2400;                             // 50 ms
    bool cabsCold = true;                                 // audio thread: nothing has been played since prepareToPlay
    bool cabsWereIn = false;                              // audio thread: the cabinet section ran in the last block
    int cabFlushLeft = 0;                                 // audio thread: samples of silence the convolvers are still to be given
    std::array<std::array<lev::Biquad, 2>, 2> cabRes;     // [slot][channel]
    std::array<lev::Biquad, 2> punchLow, punchHigh;
    lev::Widener widener;
    juce::AudioBuffer<float> work, cabB, cabFade, cabSilent;
    juce::SmoothedValue<float> inGain, outGain, cabLevel, cabMix, cabPolarity;
    std::array<lev::CutFilter, 2> cabLoCut, cabHiCut;     // per channel
    bool loCutWasOn = false, hiCutWasOn = false;
    float loCutNow = 0.0f, hiCutNow = 1.0f, cutGlide = 0.05f;   // settings gliding towards their knobs
    float rateTrim = 1.0f;                                // keeps the cabinet level the same at every sample rate

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LeviathanProcessor)
};
