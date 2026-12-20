#include "PluginEditor.h"

namespace
{
const juce::Colour accent { 0xffe01212 };      // blood red
const juce::Colour ember { 0xffff4a10 };
const juce::Colour panelText { 0xffd8d8d8 };
const juce::Rectangle<int> headArea { 40, 36, 920, 376 };
const juce::Rectangle<int> windowArea { 92, 84, 816, 176 };
const juce::Rectangle<int> stripArea { 92, 270, 816, 126 };
const juce::Rectangle<int> barArea { 40, 430, 920, 70 };

juce::Font labelFont (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }
juce::Font serifFont (float size)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultSerifFontName(), size, juce::Font::bold));
}

// Inverted pentagram inside a circle.
juce::Path pentagram (juce::Point<float> c, float r)
{
    juce::Path p;
    for (int k = 0; k <= 5; ++k)
    {
        const float a = juce::MathConstants<float>::halfPi + (float) k * juce::MathConstants<float>::pi * 0.8f;
        const juce::Point<float> pt (c.x + r * std::cos (a), c.y + r * std::sin (a));
        if (k == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    p.addEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    return p;
}

// Leviathan cross: double-barred cross standing on an infinity loop.
juce::Path leviathanCross (juce::Point<float> c, float s)
{
    juce::Path p;
    p.startNewSubPath (c.x, c.y - s);            p.lineTo (c.x, c.y + s * 0.45f);
    p.startNewSubPath (c.x - s * 0.28f, c.y - s * 0.62f); p.lineTo (c.x + s * 0.28f, c.y - s * 0.62f);
    p.startNewSubPath (c.x - s * 0.45f, c.y - s * 0.25f); p.lineTo (c.x + s * 0.45f, c.y - s * 0.25f);
    for (int i = 0; i <= 48; ++i)
    {
        const float t = (float) i / 48.0f * juce::MathConstants<float>::twoPi;
        const float d = 1.0f + std::sin (t) * std::sin (t), a = s * 0.6f;
        const juce::Point<float> pt (c.x + a * std::cos (t) / d, c.y + s * 0.7f + a * std::sin (t) * std::cos (t) / d);
        if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    return p;
}

juce::Path invertedCross (juce::Point<float> c, float s)
{
    juce::Path p;
    p.startNewSubPath (c.x, c.y - s);              p.lineTo (c.x, c.y + s);
    p.startNewSubPath (c.x - s * 0.5f, c.y + s * 0.4f); p.lineTo (c.x + s * 0.5f, c.y + s * 0.4f);
    return p;
}

// Slanted demon eyes. `spread` is the half-distance between them.
void drawEyes (juce::Graphics& g, juce::Point<float> c, float spread, float size, float intensity)
{
    for (int side = -1; side <= 1; side += 2)
    {
        const float f = (float) side;
        const juce::Point<float> e (c.x + f * spread, c.y);
        juce::Path eye;
        eye.startNewSubPath (e.x - f * size, e.y + size * 0.25f);
        eye.quadraticTo (e.x, e.y - size * 0.1f, e.x + f * size, e.y - size * 0.75f);
        eye.quadraticTo (e.x + f * size * 0.2f, e.y + size * 0.55f, e.x - f * size, e.y + size * 0.25f);
        g.setGradientFill ({ accent.withAlpha (0.55f * intensity), e.x, e.y,
                             juce::Colours::transparentBlack, e.x + size * 2.6f, e.y, true });
        g.fillEllipse (juce::Rectangle<float> (size * 5.2f, size * 5.2f).withCentre (e));
        g.setColour (juce::Colour (0xffff2a10).withAlpha (intensity));
        g.fillPath (eye);
        g.setColour (juce::Colour (0xffffd070).withAlpha (intensity));
        g.fillEllipse (juce::Rectangle<float> (size * 0.3f, size * 0.42f).withCentre (e.translated (f * size * 0.1f, -size * 0.12f)));
    }
}

// Horned goat skull, drawn in a unit box of half-size s around c.
void drawGoat (juce::Graphics& g, juce::Point<float> c, float s, float eyeGlow)
{
    auto P = [&] (float x, float y) { return juce::Point<float> (c.x + x * s, c.y + y * s); };
    juce::Path skull;

    for (int side = -1; side <= 1; side += 2)
    {
        const float f = (float) side;
        juce::Path horn;   // sweeping horn
        horn.startNewSubPath (P (f * 0.32f, -0.32f));
        horn.cubicTo (P (f * 1.05f, -0.35f), P (f * 1.1f, -0.95f), P (f * 0.55f, -1.05f));
        horn.cubicTo (P (f * 0.82f, -0.8f), P (f * 0.7f, -0.5f), P (f * 0.1f, -0.36f));
        horn.closeSubPath();
        skull.addPath (horn);

        skull.addTriangle (P (f * 0.34f, -0.18f), P (f * 0.92f, -0.02f), P (f * 0.33f, 0.04f));   // ear
    }

    skull.startNewSubPath (P (-0.36f, -0.36f));
    skull.lineTo (P (0.36f, -0.36f));  skull.lineTo (P (0.3f, 0.15f));
    skull.lineTo (P (0.13f, 0.72f));   skull.lineTo (P (0.0f, 0.84f));
    skull.lineTo (P (-0.13f, 0.72f));  skull.lineTo (P (-0.3f, 0.15f));
    skull.closeSubPath();
    skull.addTriangle (P (-0.09f, 0.8f), P (0.0f, 1.15f), P (0.09f, 0.8f));   // beard

    g.setGradientFill ({ juce::Colour (0xffcfcfcf), c.x, c.y - s, juce::Colour (0xff5c5c5c), c.x, c.y + s, false });
    g.fillPath (skull);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.strokePath (skull, juce::PathStrokeType (0.8f));

    g.setColour (juce::Colour (0xff101010));
    g.fillPath (pentagram (P (0.0f, -0.17f), s * 0.11f));
    g.strokePath (pentagram (P (0.0f, -0.17f), s * 0.11f), juce::PathStrokeType (0.7f));
    g.drawLine ({ P (-0.05f, 0.6f), P (0.0f, 0.68f) }, 1.0f);   // nostrils
    g.drawLine ({ P (0.05f, 0.6f), P (0.0f, 0.68f) }, 1.0f);

    g.setColour (juce::Colour (0xff080808));
    for (int side = -1; side <= 1; side += 2)
        g.fillEllipse (juce::Rectangle<float> (s * 0.24f, s * 0.2f).withCentre (P ((float) side * 0.17f, 0.1f)));
    drawEyes (g, P (0.0f, 0.1f), s * 0.17f, s * 0.085f, eyeGlow);
}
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
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (1.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool numbered = w >= 60;
    const float tickOut = numbered ? r * 0.70f : r, tickIn = tickOut - r * 0.12f;
    const float kr = numbered ? r * 0.5f : r * 0.66f;

    g.setColour (panelText.withAlpha (0.8f));
    g.setFont (labelFont (juce::jmax (7.0f, r * 0.24f)));
    // Large knobs carry the full 0-11 scale of their parameter; small ones just get ten divisions.
    const int steps = numbered ? 11 : 10;
    for (int i = 0; i <= steps; ++i)
    {
        const float a = startAngle + (float) i / (float) steps * (endAngle - startAngle);
        const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
        g.drawLine ({ c + dir * tickIn, c + dir * tickOut }, (numbered || i % 5 == 0) ? 1.2f : 0.8f);
        if (numbered)
            g.drawText (juce::String (i), juce::Rectangle<float> (14.0f, 10.0f).withCentre (c + dir * (r * 0.87f)),
                        juce::Justification::centred);
    }

    // Chicken-head knob: round skirt with a tapered pointer
    juce::Path head;
    head.addEllipse (-kr, -kr, kr * 2.0f, kr * 2.0f);
    head.startNewSubPath (-kr * 0.55f, kr * 0.5f);
    head.lineTo (-kr * 0.16f, -kr * 1.32f);
    head.lineTo (kr * 0.16f, -kr * 1.32f);
    head.lineTo (kr * 0.55f, kr * 0.5f);
    head.closeSubPath();
    const auto t = juce::AffineTransform::rotation (angle).translated (c.x, c.y);

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillPath (head, t.translated (0.0f, 2.5f));
    g.setGradientFill ({ juce::Colour (0xff3c3c3c), c.x, c.y - kr * 1.3f, juce::Colour (0xff050505), c.x, c.y + kr, false });
    g.fillPath (head, t);
    g.setColour (juce::Colour (0xff5a5a5a));
    g.strokePath (head, juce::PathStrokeType (0.8f), t);

    const auto dir = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.setColour (juce::Colours::white);
    g.drawLine ({ c + dir * (kr * 0.5f), c + dir * (kr * 1.25f) }, juce::jmax (1.4f, kr * 0.12f));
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
        for (int i = 0; i < 60000; ++i)
        {
            const float px = rnd.nextFloat() * (float) designW, py = rnd.nextFloat() * (float) designH;
            const float sz = 1.0f + 2.5f * rnd.nextFloat();
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillEllipse (px, py + 0.8f, sz, sz * 0.7f);
            g.setColour (juce::Colours::white.withAlpha (0.02f + 0.06f * rnd.nextFloat()));
            g.fillEllipse (px, py, sz, sz * 0.7f);
        }
    }

    // --- Front panel
    const char* frontIds[] = { "gain", "bass", "mid", "treble", "master", "presence", "depth" };
    const char* frontNames[] = { "PREAMP", "BASS", "MIDDLE", "TREBLE", "MASTER", "PRESENCE", "DEPTH" };
    for (int i = 0; i < 7; ++i)
        addKnob (frontIds[i], frontNames[i], front, 276 + i * 73, 302, 72);
    addSwitch ("bypass", "STANDBY", front, 812, 316);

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
    const float heat = live ? 0.5f + 0.5f * glow : 0.05f;
    const float h = behindGrille ? 128.0f : 150.0f, w = behindGrille ? 50.0f : 34.0f;
    const float baseY = (float) windowArea.getBottom() - 6.0f;

    for (int i = 0; i < 4; ++i)
    {
        const float cx = (float) windowArea.getCentreX() + ((float) i - 1.5f) * 96.0f;
        const juce::Rectangle<float> glass (cx - w * 0.5f, baseY - h, w, h);

        // Hellfire halo
        g.setGradientFill ({ ember.withAlpha (0.5f * heat), cx, baseY - h * 0.35f,
                             juce::Colours::transparentBlack, cx + w * 2.4f, baseY - h * 0.35f, true });
        g.fillEllipse (glass.expanded (w * 1.9f, h * 0.3f));

        // Glass envelope
        g.setGradientFill ({ juce::Colours::white.withAlpha (0.12f), glass.getX(), 0.0f,
                             juce::Colours::white.withAlpha (0.02f), glass.getRight(), 0.0f, false });
        g.fillRoundedRectangle (glass, w * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.28f));
        g.drawRoundedRectangle (glass, w * 0.5f, 1.0f);

        // Plate structure, getter, glowing heaters
        g.setColour (juce::Colour (0xff303030));
        g.fillRect (glass.reduced (w * 0.26f, h * 0.2f));
        g.setColour (juce::Colour (0xff8a8a8a).withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (w * 0.5f, h * 0.05f).withCentre ({ cx, baseY - h * 0.9f }));
        g.setColour (juce::Colour (0xffff5a18).withAlpha (heat));
        g.fillRect (juce::Rectangle<float> (w * 0.14f, h * 0.5f).withCentre ({ cx, baseY - h * 0.5f }));
        g.setColour (juce::Colour (0xffffc060).withAlpha (heat));
        g.fillRect (juce::Rectangle<float> (w * 0.05f, h * 0.46f).withCentre ({ cx, baseY - h * 0.5f }));
        g.setColour (juce::Colours::white.withAlpha (0.4f));
        g.drawLine (cx - w * 0.32f, baseY - h * 0.9f, cx - w * 0.32f, baseY - h * 0.25f, 1.0f);

        // Base
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRect (juce::Rectangle<float> (cx - w * 0.5f, baseY - 8.0f, w, 14.0f));
    }
}

void AmpPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
    const float fury = live ? glow : 0.0f;
    const auto win = windowArea.toFloat();

    // Head shell
    g.saveState();
    juce::Path shell;
    shell.addRoundedRectangle (headArea.toFloat(), 16.0f);
    g.reduceClipRegion (shell);
    g.drawImageAt (tolex, 0, 0);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.10f), 0.0f, (float) headArea.getY(),
                         juce::Colours::black.withAlpha (0.5f), 0.0f, (float) headArea.getBottom(), false });
    g.fillRect (headArea);
    g.restoreState();
    g.setColour (juce::Colour (0xff2c2c2c));
    g.drawRoundedRectangle (headArea.toFloat(), 16.0f, 2.0f);

    // Corner protectors with rivets
    for (int corner = 0; corner < 4; ++corner)
    {
        const bool right = corner % 2 == 1, bottom = corner >= 2;
        const juce::Rectangle<float> cap (right ? (float) headArea.getRight() - 34.0f : (float) headArea.getX(),
                                          bottom ? (float) headArea.getBottom() - 34.0f : (float) headArea.getY(), 34.0f, 34.0f);
        g.setGradientFill ({ juce::Colour (0xff3a3a3a), cap.getX(), cap.getY(), juce::Colour (0xff0c0c0c), cap.getRight(), cap.getBottom(), false });
        g.fillRoundedRectangle (cap, 12.0f);
        g.setColour (juce::Colour (0xff777777));
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (cap.getCentre()));
    }

    // Handle
    g.setColour (juce::Colour (0xff161616));
    g.fillRoundedRectangle (380.0f, 22.0f, 240.0f, 13.0f, 6.0f);
    g.setColour (juce::Colour (0xff4a4a4a));
    g.fillRoundedRectangle (370.0f, 24.0f, 22.0f, 12.0f, 3.0f);
    g.fillRoundedRectangle (608.0f, 24.0f, 22.0f, 12.0f, 3.0f);

    // Chassis window
    g.setColour (juce::Colour (0xff030303));
    g.fillRect (windowArea);
    g.saveState();
    g.reduceClipRegion (windowArea);

    // Glow rising from the pit
    g.setGradientFill ({ accent.withAlpha (0.10f + 0.30f * fury), win.getCentreX(), win.getBottom(),
                         juce::Colours::transparentBlack, win.getCentreX(), win.getY(), false });
    g.fillRect (win);

    if (view == front)
    {
        // Summoning circle behind the tubes
        const auto sigil = pentagram ({ win.getCentreX(), win.getCentreY() + 4.0f }, 80.0f);
        g.setColour (accent.withAlpha (0.10f + 0.25f * fury));
        g.strokePath (sigil, juce::PathStrokeType (7.0f));
        g.setColour (juce::Colour (0xffff3a20).withAlpha (0.30f + 0.6f * fury));
        g.strokePath (sigil, juce::PathStrokeType (1.6f));
        g.strokePath (pentagram ({ win.getCentreX(), win.getCentreY() + 4.0f }, 86.0f), juce::PathStrokeType (0.8f));

        // Things watching from the dark
        drawEyes (g, { win.getX() + 150.0f, win.getCentreY() + 10.0f }, 30.0f, 15.0f, live ? 0.35f + 0.65f * fury : 0.08f);
        drawEyes (g, { win.getRight() - 150.0f, win.getCentreY() + 10.0f }, 30.0f, 15.0f, live ? 0.35f + 0.65f * fury : 0.08f);
    }
    else
    {
        drawEyes (g, { win.getX() + 130.0f, win.getCentreY() }, 34.0f, 18.0f, live ? 0.6f + 0.4f * fury : 0.1f);
        drawEyes (g, { win.getRight() - 130.0f, win.getCentreY() }, 34.0f, 18.0f, live ? 0.6f + 0.4f * fury : 0.1f);
    }

    drawTubes (g, view == back);

    if (view == back)
    {
        // Diamond mesh grille
        const float span = win.getHeight() * 2.0f;
        for (int pass = 0; pass < 2; ++pass)
        {
            g.setColour (pass == 0 ? juce::Colour (0xff0a0a0a) : juce::Colour (0xff2a2a2a));
            const float off = pass == 0 ? 1.0f : 0.0f, thick = pass == 0 ? 4.0f : 2.4f;
            for (int i = 0; i < (windowArea.getWidth() + (int) span) / 18 + 1; ++i)
            {
                const float x = win.getX() - span + (float) i * 18.0f;
                g.drawLine (x, win.getBottom() + off, x + span, win.getY() + off, thick);
                g.drawLine (x, win.getY() + off, x + span, win.getBottom() + off, thick);
            }
        }
    }
    else
    {
        // Badge
        g.setFont (serifFont (26.0f).withExtraKerningFactor (0.12f));
        g.setColour (juce::Colours::black);
        g.drawText ("LEVIATHAN", 139, 99, 300, 34, juce::Justification::centredLeft);
        g.setGradientFill ({ juce::Colour (0xfff0f0f0), 0.0f, 98.0f, juce::Colour (0xff8a1010), 0.0f, 130.0f, false });
        g.drawText ("LEVIATHAN", 138, 97, 300, 34, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xffc8c8c8));
        g.strokePath (leviathanCross ({ 118.0f, 113.0f }, 14.0f), juce::PathStrokeType (1.6f));
    }
    g.restoreState();
    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawRect (windowArea, 2);

    // Control strip
    g.setGradientFill ({ juce::Colour (0xff2e2e2e), 0.0f, (float) stripArea.getY(),
                         juce::Colour (0xff0b0b0b), 0.0f, (float) stripArea.getBottom(), false });
    g.fillRect (stripArea);
    g.setColour (juce::Colour (0xff4a4a4a));
    g.drawRect (stripArea, 1);

    if (view == front)
    {
        // Input jack
        g.setColour (juce::Colour (0xff9a9a9a));
        g.fillEllipse (108.0f, 322.0f, 24.0f, 24.0f);
        g.setColour (juce::Colour (0xff050505));
        g.fillEllipse (114.0f, 328.0f, 12.0f, 12.0f);
        g.setFont (labelFont (10.0f));
        g.setColour (panelText.withAlpha (0.7f));
        g.drawText ("INPUT", 95, 352, 50, 12, juce::Justification::centred);

        drawGoat (g, { 216.0f, 336.0f }, 46.0f, live ? 0.5f + 0.5f * fury : 0.1f);

        g.setColour (panelText.withAlpha (0.7f));
        g.setFont (labelFont (9.0f));
        g.drawText ("NON SERVIAM", 770, 376, 130, 12, juce::Justification::centred);

        // Jewel lamp
        const juce::Rectangle<float> lamp (858.0f, 322.0f, 28.0f, 28.0f);
        if (live)
        {
            g.setGradientFill ({ accent.withAlpha (0.5f), lamp.getCentreX(), lamp.getCentreY(),
                                 juce::Colours::transparentBlack, lamp.getRight() + 16.0f, lamp.getCentreY(), true });
            g.fillEllipse (lamp.expanded (16.0f));
        }
        g.setColour (juce::Colour (0xff808080));
        g.fillEllipse (lamp.expanded (3.0f));
        g.setGradientFill ({ live ? juce::Colour (0xffff6a50) : juce::Colour (0xff3a0808), lamp.getCentreX() - 4.0f, lamp.getCentreY() - 4.0f,
                             live ? juce::Colour (0xff900808) : juce::Colour (0xff140303), lamp.getRight(), lamp.getBottom(), true });
        g.fillEllipse (lamp);
    }
    else
    {
        g.setColour (accent.withAlpha (0.9f));
        g.strokePath (pentagram ({ 322.0f, 362.0f }, 11.0f), juce::PathStrokeType (1.0f));
        g.setColour (panelText.withAlpha (0.7f));
        g.setFont (labelFont (9.0f));
        g.drawText ("666 WATTS", 338, 350, 70, 11, juce::Justification::centredLeft);
        g.drawText ("ABANDON HOPE", 338, 362, 76, 11, juce::Justification::centredLeft);
    }

    // Bottom bar
    g.saveState();
    g.reduceClipRegion (barArea);
    g.drawImageAt (tolex, 0, 0);
    g.restoreState();
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRect (barArea.reduced (10, 8));
    g.setGradientFill ({ juce::Colour (0xffe8e8e8), 0.0f, 452.0f, juce::Colour (0xff9a1414), 0.0f, 482.0f, false });
    g.setFont (serifFont (18.0f).withExtraKerningFactor (0.1f));
    g.drawText ("LEVIATHAN", 430, 440, 160, 50, juce::Justification::centred);
    g.setColour (accent);
    g.strokePath (invertedCross ({ 426.0f, 465.0f }, 11.0f), juce::PathStrokeType (1.8f));
    g.strokePath (invertedCross ({ 594.0f, 465.0f }, 11.0f), juce::PathStrokeType (1.8f));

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
