#include "PluginEditor.h"

namespace
{
const juce::Colour accent { 0xff35e0c0 };      // abyssal teal
const juce::Colour panelText { 0xffd8d8d8 };
const juce::Rectangle<int> headArea { 40, 36, 920, 376 };
const juce::Rectangle<int> windowArea { 92, 84, 816, 176 };
const juce::Rectangle<int> stripArea { 92, 270, 816, 126 };
const juce::Rectangle<int> barArea { 40, 430, 920, 70 };

juce::Font labelFont (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }
}

//==============================================================================
LeviathanLook::LeviathanLook()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff101010));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff555555));
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141414));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff101010));
    setColour (juce::TextButton::textColourOffId, juce::Colours::white);
}

void LeviathanLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                      float startAngle, float endAngle, juce::Slider&)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);

    // Scale ticks
    g.setColour (panelText.withAlpha (0.75f));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle);
        const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
        g.drawLine ({ c + dir * (r * 0.86f), c + dir * r }, i % 5 == 0 ? 1.4f : 0.8f);
    }

    // Knob body
    const float kr = r * 0.74f;
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c.translated (0.0f, 2.0f)));
    g.setGradientFill ({ juce::Colour (0xff3a3a3a), c.x, c.y - kr, juce::Colour (0xff070707), c.x, c.y + kr, false });
    g.fillEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c));
    g.setColour (juce::Colour (0xff5a5a5a));
    g.drawEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c), 1.0f);
    g.setGradientFill ({ juce::Colour (0xff1c1c1c), c.x, c.y - kr * 0.6f, juce::Colour (0xff2e2e2e), c.x, c.y + kr * 0.6f, false });
    g.fillEllipse (juce::Rectangle<float> (kr * 1.3f, kr * 1.3f).withCentre (c));

    // Pointer
    const auto dir = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.setColour (juce::Colours::white);
    g.drawLine ({ c + dir * (kr * 0.25f), c + dir * (kr * 0.95f) }, juce::jmax (1.5f, r * 0.09f));
}

void LeviathanLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto bounds = b.getLocalBounds().toFloat();
    const auto c = bounds.getCentre();
    const bool on = b.getToggleState();
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.3f;

    // Hex nut + bushing
    g.setGradientFill ({ juce::Colour (0xffb0b0b0), c.x, c.y - r, juce::Colour (0xff4a4a4a), c.x, c.y + r, false });
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    g.setColour (juce::Colour (0xff141414));
    g.fillEllipse (juce::Rectangle<float> (r * 1.1f, r * 1.1f).withCentre (c));

    // Bat lever: up = on
    const auto tip = c.translated (0.0f, on ? -r * 1.5f : r * 1.5f);
    g.setColour (highlighted ? juce::Colours::white : juce::Colour (0xffd0d0d0));
    g.drawLine ({ c, tip }, r * 0.55f);
    g.fillEllipse (juce::Rectangle<float> (r * 0.8f, r * 0.8f).withCentre (tip));

    if (on)
    {
        g.setColour (accent);
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ bounds.getRight() - 4.0f, bounds.getY() + 4.0f }));
    }
}

//==============================================================================
AmpPanel::AmpPanel (LeviathanProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    setSize (designW, designH);

    // Tolex texture, rendered once
    tolex = juce::Image (juce::Image::RGB, designW, designH, false);
    {
        juce::Graphics g (tolex);
        g.fillAll (juce::Colour (0xff121212));
        juce::Random rnd (0x1e71a7);
        for (int i = 0; i < 26000; ++i)
        {
            g.setColour (juce::Colours::white.withAlpha (0.015f + 0.04f * rnd.nextFloat()));
            g.fillEllipse (rnd.nextFloat() * (float) designW, rnd.nextFloat() * (float) designH,
                           1.0f + 2.0f * rnd.nextFloat(), 1.0f + 1.5f * rnd.nextFloat());
        }
    }

    // --- Front panel
    const char* frontIds[] = { "gain", "bass", "mid", "treble", "master", "presence", "depth" };
    const char* frontNames[] = { "PREAMP", "BASS", "MIDDLE", "TREBLE", "MASTER", "PRESENCE", "DEPTH" };
    for (int i = 0; i < 7; ++i)
        addKnob (frontIds[i], frontNames[i], front, 300 + i * 68, 306, 62);
    addSwitch ("bypass", "STANDBY", front, 800, 312);

    // --- Rear panel
    addSwitch ("mod", "MOD", back, 105, 292);
    addSwitch ("punish", "PUNISH", back, 160, 292);
    addSwitch ("boost", "+10dB", back, 205, 292);
    addSwitch ("low", "+LOW", back, 250, 292);
    addKnob ("gate", "GATE", back, 201, 346, 38);

    addCombo ("tube", back, 310, 300, 84);
    labelled.push_back ({ combos.getLast(), "POWER TUBES", back, false });
    addKnob ("bias", "BIAS", back, 420, 290, 40);
    addKnob ("sag", "SAG", back, 475, 290, 40);
    addKnob ("feedback", "FEEDBACK", back, 420, 346, 40);
    addKnob ("snarl", "SNARL", back, 475, 346, 40);
    addKnob ("amplitude", "AMPLITUDE", back, 543, 312, 52);

    addCombo ("cabA", back, 620, 292, 118);
    labelled.push_back ({ combos.getLast(), "CABINET A", back, false });
    addKnob ("cabMix", "MIX", back, 742, 289, 30);
    addCombo ("cabB", back, 776, 292, 118);
    labelled.push_back ({ combos.getLast(), "CABINET B", back, false });
    addKnob ("resA", "RES A", back, 625, 346, 36);
    addSwitch ("irBypass", "IR BYPASS", back, 742, 344);
    addKnob ("resB", "RES B", back, 781, 346, 36);

    for (int slot = 0; slot < 2; ++slot)
    {
        auto& b = irButtons[(size_t) slot];
        b.setBounds (slot == 0 ? 668 : 824, 354, 68, 20);
        b.onClick = [this, slot] { chooseIR (slot); };
        addChildComponent (b);
    }

    // --- Bottom bar
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.setCurrentProgram (presetBox.getSelectedId() - 1); };
    presetBox.setBounds (60, 452, 170, 26);
    addAndMakeVisible (presetBox);

    flipButton.setBounds (240, 452, 104, 26);
    flipButton.onClick = [this] { setView (view == front ? back : front); };
    addAndMakeVisible (flipButton);

    addKnob ("input", "INPUT", always, 368, 449, 42);
    addKnob ("output", "OUTPUT", always, 606, 449, 42);
    addCombo ("routing", always, 668, 452, 92);
    addCombo ("os", always, 768, 452, 62);
    addSwitch ("punch", "PUNCH", always, 848, 449);
    addSwitch ("poweramp", "POWER AMP", always, 906, 449);

    setView (front);
    startTimerHz (30);
}

AmpPanel::~AmpPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

juce::Slider& AmpPanel::addKnob (const char* id, const juce::String& label, View v, int x, int y, int size, bool below)
{
    auto* s = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox));
    s->setBounds (x, y, size, size);
    s->setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s->setPopupDisplayEnabled (true, true, this);
    addChildComponent (s);
    knobAtt.add (new APVTS::SliderAttachment (proc.apvts, id, *s));
    labelled.push_back ({ s, label, v, below });
    return *s;
}

juce::ToggleButton& AmpPanel::addSwitch (const char* id, const juce::String& label, View v, int x, int y, bool below)
{
    auto* b = switches.add (new juce::ToggleButton());
    b->setBounds (x, y, 30, 40);
    addChildComponent (b);
    switchAtt.add (new APVTS::ButtonAttachment (proc.apvts, id, *b));
    labelled.push_back ({ b, label, v, below });
    return *b;
}

juce::ComboBox& AmpPanel::addCombo (const char* id, View v, int x, int y, int w)
{
    auto* c = combos.add (new juce::ComboBox());
    c->setBounds (x, y, w, 26);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
        c->addItemList (choice->choices, 1);
    addChildComponent (c);
    comboAtt.add (new APVTS::ComboBoxAttachment (proc.apvts, id, *c));
    labelled.push_back ({ c, {}, v, false });
    return *c;
}

void AmpPanel::setView (View v)
{
    view = v;
    for (auto& l : labelled)
        l.comp->setVisible (l.view == always || l.view == view);
    for (auto& b : irButtons)
        b.setVisible (view == back);
    flipButton.setButtonText (view == front ? "REAR PANEL" : "FRONT PANEL");
    refreshIRButtons();
    repaint();
}

void AmpPanel::refreshIRButtons()
{
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto file = proc.getUserIR (slot);
        irButtons[(size_t) slot].setButtonText (file.existsAsFile() ? file.getFileNameWithoutExtension() : "LOAD IR");
    }
}

void AmpPanel::chooseIR (int slot)
{
    chooser = std::make_unique<juce::FileChooser> ("Load impulse response", proc.getUserIR (slot), "*.wav;*.aiff;*.aif;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, slot] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (! file.existsAsFile())
                                  return;
                              proc.setUserIR (slot, file);
                              if (auto* param = proc.apvts.getParameter (slot == 0 ? "cabA" : "cabB"))
                                  param->setValueNotifyingHost (1.0f);   // last choice = User IR
                              refreshIRButtons();
                          });
}

void AmpPanel::timerCallback()
{
    const float target = juce::jlimit (0.0f, 1.0f, proc.outputLevel.load() * 1.5f);
    glow += (target - glow) * 0.25f;

    if (presetBox.getSelectedId() != proc.getCurrentProgram() + 1)
        presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);

    repaint (windowArea.getUnion (stripArea));
}

//==============================================================================
void AmpPanel::drawTubes (juce::Graphics& g, bool behindGrille) const
{
    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
    const float heat = live ? 0.45f + 0.55f * glow : 0.05f;
    const float h = behindGrille ? 120.0f : 150.0f, w = behindGrille ? 46.0f : 30.0f;
    const float baseY = (float) windowArea.getBottom() - 6.0f;

    for (int i = 0; i < 4; ++i)
    {
        const float cx = (float) windowArea.getCentreX() + ((float) i - 1.5f) * 96.0f;
        const juce::Rectangle<float> glass (cx - w * 0.5f, baseY - h, w, h);

        // Halo
        g.setGradientFill ({ juce::Colour (0xffff7a1a).withAlpha (0.35f * heat), cx, baseY - h * 0.35f,
                             juce::Colours::transparentBlack, cx + w * 2.2f, baseY - h * 0.35f, true });
        g.fillEllipse (glass.expanded (w * 1.6f, h * 0.25f));

        // Glass envelope
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.fillRoundedRectangle (glass, w * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawRoundedRectangle (glass, w * 0.5f, 1.0f);

        // Plate + heater
        g.setColour (juce::Colour (0xff2a2a2a));
        g.fillRect (glass.reduced (w * 0.28f, h * 0.2f));
        g.setColour (juce::Colour (0xffff8a2a).withAlpha (heat));
        g.fillRect (juce::Rectangle<float> (w * 0.16f, h * 0.07f).withCentre ({ cx, baseY - h * 0.33f }));
        g.fillRect (juce::Rectangle<float> (w * 0.12f, h * 0.04f).withCentre ({ cx, baseY - h * 0.78f }));
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawLine (cx - w * 0.3f, baseY - h * 0.9f, cx - w * 0.3f, baseY - h * 0.3f, 1.0f);
    }
}

void AmpPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);

    // Head shell
    g.saveState();
    juce::Path shell;
    shell.addRoundedRectangle (headArea.toFloat(), 16.0f);
    g.reduceClipRegion (shell);
    g.drawImageAt (tolex, 0, 0);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.07f), 0.0f, (float) headArea.getY(),
                         juce::Colours::black.withAlpha (0.45f), 0.0f, (float) headArea.getBottom(), false });
    g.fillRect (headArea);
    g.restoreState();
    g.setColour (juce::Colour (0xff2c2c2c));
    g.drawRoundedRectangle (headArea.toFloat(), 16.0f, 2.0f);

    // Handle
    g.setColour (juce::Colour (0xff1e1e1e));
    g.fillRoundedRectangle (400.0f, 24.0f, 200.0f, 12.0f, 5.0f);

    // Chassis window
    g.setColour (juce::Colour (0xff030303));
    g.fillRect (windowArea);
    drawTubes (g, view == back);

    if (view == back)
    {
        // Diamond mesh grille
        g.saveState();
        g.reduceClipRegion (windowArea);
        g.setColour (juce::Colour (0xff1b1b1b));
        const float span = (float) windowArea.getHeight() * 2.0f;
        for (int i = 0; i < (windowArea.getWidth() + (int) span) / 18 + 1; ++i)
        {
            const float x = (float) windowArea.getX() - span + (float) i * 18.0f;
            g.drawLine (x, (float) windowArea.getBottom(), x + span, (float) windowArea.getY(), 4.5f);
            g.drawLine (x, (float) windowArea.getY(), x + span, (float) windowArea.getBottom(), 4.5f);
        }
        g.restoreState();
    }
    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawRect (windowArea, 2);

    // Control strip
    g.setGradientFill ({ juce::Colour (0xff2b2b2b), 0.0f, (float) stripArea.getY(),
                         juce::Colour (0xff0d0d0d), 0.0f, (float) stripArea.getBottom(), false });
    g.fillRect (stripArea);
    g.setColour (juce::Colour (0xff4a4a4a));
    g.drawRect (stripArea, 1);

    if (view == front)
    {
        g.setColour (panelText);
        g.setFont (juce::Font (juce::FontOptions (25.0f, juce::Font::bold)).withExtraKerningFactor (0.1f));
        g.drawText ("LEVIATHAN", 104, 304, 190, 36, juce::Justification::centredLeft);
        g.setFont (labelFont (10.0f));
        g.setColour (panelText.withAlpha (0.6f));
        g.drawText ("HIGH GAIN TUBE AMPLIFIER", 106, 342, 190, 14, juce::Justification::centredLeft);

        // Jewel lamp
        const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
        const juce::Rectangle<float> lamp (852.0f, 320.0f, 26.0f, 26.0f);
        g.setColour (juce::Colour (0xff808080));
        g.fillEllipse (lamp.expanded (3.0f));
        g.setGradientFill ({ live ? accent.brighter (0.6f) : juce::Colour (0xff103830), lamp.getCentreX() - 4.0f, lamp.getCentreY() - 4.0f,
                             live ? accent.darker (0.5f) : juce::Colour (0xff061512), lamp.getRight(), lamp.getBottom(), true });
        g.fillEllipse (lamp);
    }

    // Bottom bar
    g.saveState();
    g.reduceClipRegion (barArea);
    g.drawImageAt (tolex, 0, 0);
    g.restoreState();
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRect (barArea.reduced (10, 8));
    g.setColour (panelText);
    g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)).withExtraKerningFactor (0.3f));
    g.drawText ("LEVIATHAN", 418, 440, 184, 50, juce::Justification::centred);

    // Control labels
    g.setFont (labelFont (10.0f));
    g.setColour (panelText);
    for (auto& l : labelled)
    {
        if (l.text.isEmpty() || ! (l.view == always || l.view == view))
            continue;
        const auto b = l.comp->getBounds();
        g.drawText (l.text, b.getCentreX() - 50, l.below ? b.getBottom() + 1 : b.getY() - 13, 100, 12,
                    juce::Justification::centred);
    }
}

//==============================================================================
LeviathanEditor::LeviathanEditor (LeviathanProcessor& p) : AudioProcessorEditor (p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) AmpPanel::designW / AmpPanel::designH);
    setResizeLimits (700, 364, 2000, 1040);
    setSize (AmpPanel::designW, AmpPanel::designH);
}

void LeviathanEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) AmpPanel::designW));
    panel.setBounds (0, 0, AmpPanel::designW, AmpPanel::designH);
}
