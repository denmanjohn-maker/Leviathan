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

    float glow = 0.4f;   // brightness of the knob pentagrams, 0..1
};

//==============================================================================
// The amp itself, drawn at a fixed 1000 x 520 design size and scaled by the editor.
class AmpPanel final : public juce::Component,
                       private juce::Timer
{
public:
    explicit AmpPanel (LeviathanProcessor&);
    ~AmpPanel() override;

    void paint (juce::Graphics&) override;
    void showView (int index) { setView ((View) juce::jlimit (0, 2, index)); }   // 0 amp front, 1 rear, 2 pedals
    void setArtScale (float pixelsPerDesignUnit);
    void setFullScreenShown (bool);
    std::function<void()> onFullScreen;

    static constexpr int designW = 1000, designH = 520;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    enum View { front, back, pedals, always };

    struct Labelled { juce::Component* comp; juce::String text; View view; bool below; };

    juce::Slider& addKnob (const char* id, const juce::String& label, View, int x, int y, int size, bool below = false);
    juce::ToggleButton& addSwitch (const char* id, const juce::String& label, View, int x, int y, bool below = false);
    juce::ComboBox& addCombo (const char* id, View, int x, int y, int w);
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
    std::array<juce::TextButton, 3> viewButtons;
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
