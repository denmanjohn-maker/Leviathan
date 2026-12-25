#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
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
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    float glow = 0.4f;   // brightness of the knob pentagrams, 0..1
};

//==============================================================================
// The amp itself, drawn at a fixed 1000 x 560 design size and scaled by the editor.
class AmpPanel final : public juce::Component,
                       private juce::Timer
{
public:
    explicit AmpPanel (LeviathanProcessor&);
    ~AmpPanel() override;

    void paint (juce::Graphics&) override;
    void showView (int index) { setView ((View) juce::jlimit (0, 3, index)); }   // 0 amp front, 1 rear, 2 and 3 pedals
    void showTuner (bool);
    void refreshNow() { timerCallback(); }   // what the 30 Hz timer does; for headless rendering
    void setArtScale (float pixelsPerDesignUnit);
    void setFullScreenShown (bool);
    std::function<void()> onFullScreen;

    static constexpr int designW = 1000, designH = 560;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    enum View { front, back, pedals, pedals2, always };   // pedals: in front of the amp; pedals2: after it

    struct Labelled { juce::Component* comp; juce::String text; View view; bool below; };

    juce::Slider& addKnob (const char* id, const juce::String& label, View, int x, int y, int size, bool below = false);
    juce::ToggleButton& addSwitch (const char* id, const juce::String& label, View, int x, int y, bool below = false);
    juce::ComboBox& addCombo (const char* id, View, int x, int y, int w);
    void addFader (const juce::String& id, View, int x, int y, int w, int h);
    void rebuildPresetMenu();
    void presetChosen();
    void promptSavePreset();
    void drawMeters (juce::Graphics&) const;
    void drawReductionMeter (juce::Graphics&, int pedal, float gain) const;
    void setView (View);
    void timerCallback() override;
    void chooseIR (int slot);
    void refreshIRButtons();
    void drawTubes (juce::Graphics&) const;
    void drawPedalLights (juce::Graphics&) const;
    void renderBase();
    void renderViewArt();

    LeviathanProcessor& proc;
    LeviathanLook look;
    View view = front;
    float glow = 0.0f;
    juce::Image base, viewArt;   // rendered on demand at artScale
    View viewArtFor = front;
    int artScale = 2;
    bool blackBackdrop = false;   // full screen
    std::unique_ptr<juce::Button> fullScreenButton;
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
    std::array<juce::TextButton, 4> viewButtons;
    std::array<juce::TextButton, 3> channelButtons;
    juce::TextButton saveButton, tunerButton;
    std::unique_ptr<juce::Component> tunerDisplay;
    float meterIn = 0.0f, meterOut = 0.0f;   // smoothed, linear
    juce::uint32 lastBlocks = 0;
    int idleTicks = 100;                     // timer ticks since the processor last ran
    bool audioRunning = false;               // false: the host has stopped calling us, so the meters rest
    int clipIn = 0, clipOut = 0, pitchMisses = 0;   // timer ticks left / since
    float centsSm = 0.0f;
    std::array<juce::TextButton, 2> irButtons;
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

    void toggleFullScreen();
    bool isFilling() const { return filling; }
    void setAspectLocked (bool);          // off while truly full screen, so the amp can be letterboxed
    void refreshArt (float screenScale);  // re-render cached artwork for the current size

private:
    void timerCallback() override;

    AmpPanel panel;
    bool filling = false, kiosk = false;
    int restoreW = 0, restoreH = 0, maxFillW = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LeviathanEditor)
};
