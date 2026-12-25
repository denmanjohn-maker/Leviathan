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
    double getTailLengthSeconds() const override { return 10.0; }   // reverb tail
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}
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
    juce::String getCurrentUserPreset() const { return currentUserPreset; }   // empty while a factory preset is current
    int getPresetStamp() const { return presetStamp.load(); }                  // changes whenever the menu should refresh

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Cabinet slots: 0 = A, 1 = B.
    void setUserIR (int slot, const juce::File&);
    juce::File getUserIR (int slot) const { return userIR[(size_t) slot]; }
    static int userCabIndex() { return (int) lev::cabVoicings().size(); }
    lev::MicSetup micSetup (int slot) const;
    bool cabUsesFile (int slot) const { return cabFromFile[(size_t) slot].load(); }   // a loaded IR has its mic baked in

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> outputLevel { 0.0f };     // drives the glow in the UI
    std::atomic<float> gateReduction { 1.0f };   // suppressor gain, 1 = open, for its meter
    std::atomic<float> compReduction { 1.0f };   // compressor gain, for its meter
    std::atomic<float> inputLevel { 0.0f };      // peak after the input control, for the meters
    std::atomic<float> meterOut { 0.0f };        // peak at the output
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
    void beginInputCalibration();
    void cancelInputCalibration()   { calibrating = false; }
    bool finishInputCalibration();               // false: nothing was played, and INPUT stays as it was
    bool isCalibrating() const      { return calibrating.load(); }
    float calibrationPeakDb() const { return juce::Decibels::gainToDecibels (calPeak.load(), -200.0f); }   // the loudest it heard
    std::atomic<bool> clickOn { false };         // metronome: never saved, so it is off whenever the plug-in loads
    std::atomic<juce::uint32> beats { 0 };       // counts the metronome's ticks, for a lamp

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void loadCab (int slot);
    void resetToneParameters();
    void processChunk (float* const* io, int numCh, int n);
    void applyCabFilters (float* const* io, int n);
    void addClick (juce::AudioBuffer<float>&, int numOut);
    float raw (const char* id) const { return apvts.getRawParameterValue (id)->load(); }

    juce::AudioParameterBool* bypassParam = nullptr;
    int currentProgram = 0;
    juce::String currentUserPreset;
    std::atomic<int> presetStamp { 0 };
    std::atomic<float> hostTempo { 0.0f }, ownTempo { 120.0f };   // hostTempo 0: the host gives none
    std::atomic<bool> clickRestart { false }, calibrating { false };
    std::atomic<float> calPeak { 0.0f };          // the loudest input sample heard while calibrating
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
    std::array<lev::Transposer, 2> transposers;
    std::array<lev::Compressor, 2> compressors;
    std::array<lev::GraphicEq, 2> graphicEqs;
    lev::Chorus chorus;
    lev::Delay delay;
    bool chorusWasOn = false, delayWasOn = false;
    std::array<lev::AmpCore, 2> cores;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 3> oversamplers;   // 2x, 4x, 8x
    int activeFactorIndex = -1;   // 0 = off, 1..3 = oversamplers[i-1]

    std::array<juce::dsp::Convolution, 2> cabs;
    std::array<std::array<lev::Biquad, 2>, 2> cabRes;     // [slot][channel]
    std::array<lev::Biquad, 2> punchLow, punchHigh;
    lev::Widener widener;
    juce::AudioBuffer<float> work, cabB;
    juce::SmoothedValue<float> inGain, outGain, cabLevel, cabMix, cabPolarity;
    std::array<lev::CutFilter, 2> cabLoCut, cabHiCut;     // per channel
    bool loCutWasOn = false, hiCutWasOn = false;
    float loCutNow = 0.0f, hiCutNow = 1.0f, cutGlide = 0.05f;   // settings gliding towards their knobs
    float rateTrim = 1.0f;                                // keeps the cabinet level the same at every sample rate

    std::array<juce::File, 2> userIR;
    std::array<int, 2> loadedCab { -1, -1 };
    std::array<lev::MicSetup, 2> loadedMic;
    std::array<std::atomic<bool>, 2> cabDirty, cabFromFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LeviathanProcessor)
};
