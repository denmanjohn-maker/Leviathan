// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio

#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <complex>
#include <map>
#include "PluginProcessor.h"
#include "Artwork.h"

class LeviathanLook final : public juce::LookAndFeel_V4
{
public:
    LeviathanLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle,
                           float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> at, juce::Rectangle<int> within) override;
    void drawTooltip (juce::Graphics&, const juce::String& tip, int width, int height) override;

    float glow = 0.4f;   // brightness of the knob pentagrams, 0..1
};

//==============================================================================
// The tempo read-out: drag it up or down, roll the wheel over it, or double-click to type a tempo. From the
// keyboard: the arrow keys move it a beat a minute at a time, and Return opens it for typing.
class TempoBox final : public juce::Label
{
public:
    TempoBox();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

    void show (float bpm);                       // what to display, unless it is being typed into
    std::function<void (float)> onTempo;         // the player asked for this tempo
    static juce::String format (float bpm);

private:
    float shown = 120.0f, dragFrom = 120.0f;
};

//==============================================================================
// The amp itself, drawn at a fixed 1000 x 560 design size and scaled by the editor.
class AmpPanel final : public juce::Component,
                       public juce::TooltipClient,
                       private juce::Timer
{
public:
    explicit AmpPanel (LeviathanProcessor&);
    ~AmpPanel() override;

    void paint (juce::Graphics&) override;
    void showView (int index) { setView ((View) juce::jlimit (0, numViews - 1, index)); }   // 0 amp front, 1 rear, 2 cabinets, 3 and 4 pedals
    static constexpr int numViews = 5;
    void showTuner (bool);
    bool tunerShown() const;
    juce::String tunerReading() const;          // what the tuner shows, in words ("A2, 4 cents flat"); empty while it shows no note
    void showAbout (int page);                  // 0 about, 1 the license, 2 credits and third-party licenses; -1 closes it
    int aboutPage() const;                      // -1 while it is closed
    static juce::String legalText (int page);   // what pages 1 and 2 show: texts built into the plug-in
    void refreshNow() { timerCallback(); }   // what the 30 Hz timer does; for headless rendering
    // What a tooltip says about a control: its name and present setting, then a line on what it does.
    // Asked about the panel itself, it answers for the level meter under the mouse.
    juce::String tipFor (const juce::Component&) const;
    juce::String getTooltip() override { return tipFor (*this); }
    void setArtScale (float pixelsPerDesignUnit);
    int getArtRenderCount() const { return artRenders; }   // how many times a page's artwork has been drawn
    static juce::String calibrationNote (LeviathanProcessor::Calibration, bool audioRunning, const juce::String& inputNow);

    // The curves on the cabinet page, as last drawn: 0 cabinet A, 1 cabinet B, 2 what leaves the cabinet section.
    static constexpr int cabGraphPoints = 150;
    static float cabGraphHz (int point) { return CabGraph::hz (point); }
    float cabGraphDb (int curve, int point) const { return cabGraph.db[(size_t) curve][(size_t) point]; }
    bool clipLampLit (int meter) const { return (meter == 0 ? clipIn : clipOut) > 0; }   // 0 input, 1 output
    juce::String calibrationReport() const { return calNoteTicks > 0 ? calNote : juce::String(); }   // how the last CAL went, while the bar shows it
    void setFullScreenShown (bool);
    std::function<void()> onFullScreen;

    static constexpr int designW = 1000, designH = 560;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    enum View { front, back, cab, pedals, pedals2, always };   // pedals: in front of the amp; pedals2: after it

    // Response curves of the cabinet page: each cabinet as miked, and what leaves the cabinet section.
    struct CabGraph
    {
        static constexpr int points = cabGraphPoints;
        static float hz (int i) { return 20.0f * std::pow (1000.0f, (float) i / (float) (points - 1)); }   // 20 Hz .. 20 kHz

        std::array<std::array<std::complex<float>, points>, 2> response {};   // at the level the convolver plays it
        std::array<std::array<float, points>, 3> db {};                         // A, B, output
        // what `response` was worked out for
        std::array<int, 2> index { -1, -1 };
        std::array<lev::MicSetup, 2> mic;
        std::array<juce::File, 2> file;
        std::array<int, 2> revision { 0, 0 };   // of the file: it moves on when one is loaded, the same one again included
        std::array<bool, 2> fromFile { false, false };
        double sampleRate = 0.0;
    };

    struct Labelled { juce::Component* comp; juce::String text; View view; bool below; };

    juce::Slider& addKnob (const char* id, const juce::String& label, View, int x, int y, int size, bool below = false);
    juce::ToggleButton& addSwitch (const char* id, const juce::String& label, View, int x, int y, bool below = false);
    juce::ComboBox& addCombo (const char* id, View, int x, int y, int w);
    void addFader (const juce::String& id, View, int x, int y, int w, int h);
    void rebuildPresetMenu();
    void presetChosen();
    void promptSavePreset();
    void drawMeters (juce::Graphics&) const;
    void addTips();
    void toggleCalibration();
    juce::Rectangle<float> meterArea (int which) const;   // 0 input, 1 output
    void drawReductionMeter (juce::Graphics&, int pedal, float gain) const;
    void setView (View);
    void timerCallback() override;
    void chooseIR (int slot);
    void refreshIRButtons();
    void drawTubes (juce::Graphics&) const;
    void updateCabGraph();
    void drawCabWindow (juce::Graphics&) const;
    void drawMicScene (juce::Graphics&, juce::Rectangle<float>, int slot) const;
    void drawPedalLights (juce::Graphics&) const;
    void renderBase();
    void renderViewArt();

    LeviathanProcessor& proc;
    LeviathanLook look;
    View view = front;
    float glow = 0.0f;
    juce::Image base;                              // backdrop and cabinet, rendered on demand at artScale
    std::array<juce::Image, numViews> pageArt;     // each page's plates and pedals, kept once drawn so pages switch at once
    static juce::Rectangle<int> artBounds (View);
    int artScale = 2, artRenders = 0;
    bool blackBackdrop = false;   // full screen
    std::unique_ptr<juce::Button> fullScreenButton, infoButton;
    art::Lettering barTitle;

    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::ToggleButton> switches;
    juce::OwnedArray<juce::ComboBox> combos;
    juce::OwnedArray<APVTS::SliderAttachment> knobAtt;
    juce::OwnedArray<APVTS::ButtonAttachment> switchAtt;
    juce::OwnedArray<APVTS::ComboBoxAttachment> comboAtt;
    std::vector<Labelled> labelled;

    juce::ComboBox presetBox;
    juce::StringArray userPresets;       // as listed in the preset menu
    int presetStamp = -1;
    std::array<juce::TextButton, numViews> viewButtons;
    std::array<juce::TextButton, 3> channelButtons;
    juce::TextButton saveButton, tunerButton, tapButton, clickButton, calButton;
    int calTicks = 0, calNoteTicks = 0;      // timer ticks left of listening / of showing how it went
    juce::String calNote;
    std::map<const juce::Component*, int> tips;   // control -> its entry in the table of tips
    TempoBox tempoBox;
    juce::Slider* delayTimeKnob = nullptr;   // rests while the delay follows the tempo
    juce::uint32 beatsSeen = 0;
    int beatFlash = 0;                       // timer ticks the beat lamp stays lit
    std::unique_ptr<juce::Component> tunerDisplay, aboutBox;
    float meterIn = 0.0f, meterOut = 0.0f;   // smoothed, linear
    juce::uint32 lastBlocks = 0;
    int idleTicks = 100;                     // timer ticks since the processor last ran
    bool audioRunning = false;               // false: the host has stopped calling us, so the meters rest
    int clipIn = 0, clipOut = 0, pitchMisses = 0;   // timer ticks left / since
    float centsSm = 0.0f;
    std::array<juce::TextButton, 2> irButtons;
    std::array<juce::File, 2> irShown;                               // the file each LOAD IR button is named after
    std::array<bool, 2> irFailed { false, false };                   // ...and whether it says that file cannot be played
    std::array<std::array<juce::Component*, 3>, 2> micControls {};   // per cabinet: mic, position, distance
    CabGraph cabGraph;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpPanel)
};

//==============================================================================
class LeviathanEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer
{
public:
    explicit LeviathanEditor (LeviathanProcessor&);
    ~LeviathanEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void showView (int index) { panel.showView (index); }
    void refreshNow() { panel.refreshNow(); }
    void showTip (const juce::String& controlId);   // puts up that control's tooltip, as hovering over it does
    void showAbout (int page) { panel.showAbout (page); }
    int aboutPage() const { return panel.aboutPage(); }

    void toggleFullScreen();
    bool isFilling() const { return filling; }
    void setAspectLocked (bool);          // off while truly full screen, so the amp can be letterboxed
    void refreshArt (float screenScale);  // re-render cached artwork for the current size

private:
    void timerCallback() override;

    // Lives inside the editor (a plug-in's window belongs to its host), and asks the panel what to say.
    class Tips final : public juce::TooltipWindow
    {
    public:
        Tips (juce::Component& parent, AmpPanel& p) : juce::TooltipWindow (&parent, 600), panel (p) {}
        juce::String getTipFor (juce::Component&) override;

    private:
        AmpPanel& panel;
    };

    AmpPanel panel;
    LeviathanLook tipLook;
    Tips tips { *this, panel };
    bool filling = false, kiosk = false;
    int restoreW = 0, restoreH = 0, maxFillW = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LeviathanEditor)
};
