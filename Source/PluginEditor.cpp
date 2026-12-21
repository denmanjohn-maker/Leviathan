#include "PluginEditor.h"
#include "BinaryData.h"

using namespace art;

namespace
{
const juce::Colour ember { 0xffff4a10 };
const juce::Colour panelText { 0xffc9ccd2 };   // cool silver
const juce::Rectangle<int> headArea { 40, 36, 920, 376 };
const juce::Rectangle<int> windowArea { 92, 84, 816, 176 };
const juce::Rectangle<int> stripArea { 92, 270, 816, 126 };
const juce::Rectangle<int> barArea { 40, 430, 920, 70 };
const juce::Rectangle<int> boardArea { 92, 84, 816, 312 };   // pedals page: window and strip together
constexpr int pedalW = 196, pedalGap = 8, pedalY = 90, pedalH = 300;
constexpr int cacheScale = 2;   // cached textures are rendered at 2x so they stay sharp when the editor is enlarged

juce::Graphics& scaled (juce::Graphics& g) { g.addTransform (juce::AffineTransform::scale ((float) cacheScale)); return g; }

int pedalX (int index) { return 96 + index * (pedalW + pedalGap); }

juce::Font gothicFont (float size)
{
    static const auto face = juce::Typeface::createSystemTypefaceFor (BinaryData::UnifrakturMaguntiaBook_ttf,
                                                                      BinaryData::UnifrakturMaguntiaBook_ttfSize);
    return juce::Font (juce::FontOptions (face).withHeight (size));
}

void drawCached (juce::Graphics& g, const juce::Image& img, juce::Rectangle<int> r)
{
    g.drawImage (img, r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                 r.getX() * cacheScale, r.getY() * cacheScale, r.getWidth() * cacheScale, r.getHeight() * cacheScale);
}
}

//==============================================================================
LeviathanLook::LeviathanLook()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff101010));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff555555));
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::arrowColourId, silver);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff141414));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff4a4c50));
    setColour (juce::PopupMenu::headerTextColourId, silver);
    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff101010));
    setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5a5c60));
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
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
    const float kr = numbered ? r * 0.52f : r * 0.66f;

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

    // Round black knob, brushed-silver rim, glowing inverted pentagram on the cap
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.fillEllipse (juce::Rectangle<float> (kr * 2.1f, kr * 2.1f).withCentre (c.translated (0.0f, 2.5f)));
    g.setGradientFill ({ juce::Colour (0xffe2e4e8), c.x - kr * 0.7f, c.y - kr * 0.7f,
                         juce::Colour (0xff2c2e31), c.x + kr * 0.7f, c.y + kr * 0.7f, false });
    g.fillEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c));
    juce::Random rnd (x * 131 + y * 17);
    for (int i = 0; i < 26; ++i)   // dry-brushed scuffs around the rim
    {
        const float a0 = rnd.nextFloat() * juce::MathConstants<float>::twoPi, rr = kr * (0.86f + 0.13f * rnd.nextFloat());
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, a0, a0 + 0.2f + 0.7f * rnd.nextFloat(), true);
        g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.12f + 0.25f * rnd.nextFloat()));
        g.strokePath (arc, juce::PathStrokeType (0.6f));
    }
    g.setGradientFill ({ juce::Colour (0xff1d1d1f), c.x, c.y - kr, juce::Colour (0xff020202), c.x, c.y + kr, false });
    g.fillEllipse (juce::Rectangle<float> (kr * 1.7f, kr * 1.7f).withCentre (c));

    glowPentagram (g, c, kr * 0.6f, glow);

    // Pointer notch on the rim
    const auto dir = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawLine ({ c + dir * (kr * 0.7f), c + dir * (kr * 1.1f) }, juce::jmax (2.6f, kr * 0.22f));
    g.setColour (juce::Colours::white);
    g.drawLine ({ c + dir * (kr * 0.72f), c + dir * (kr * 1.08f) }, juce::jmax (1.4f, kr * 0.12f));
}

void LeviathanLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto bounds = b.getLocalBounds().toFloat();
    const auto c = bounds.getCentre();
    const bool on = b.getToggleState();
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.3f;

    if (b.getProperties().contains ("foot"))
    {
        // Stomp switch: chrome dome in a hex nut
        const float fr = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.46f;
        juce::Path nut;
        nut.addPolygon (c, 6, fr, 0.26f);
        g.setGradientFill ({ juce::Colour (0xffc4c6ca), c.x, c.y - fr, juce::Colour (0xff3c3e42), c.x, c.y + fr, false });
        g.fillPath (nut);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillEllipse (juce::Rectangle<float> (fr * 1.5f, fr * 1.5f).withCentre (c));
        const float press = b.isDown() ? 0.9f : 1.0f;
        g.setGradientFill ({ highlighted ? juce::Colours::white : juce::Colour (0xffe8eaee), c.x - fr * 0.3f, c.y - fr * 0.4f,
                             juce::Colour (0xff4a4c50), c.x + fr * 0.5f, c.y + fr * 0.7f, true });
        g.fillEllipse (juce::Rectangle<float> (fr * 1.3f * press, fr * 1.3f * press).withCentre (c));
        return;
    }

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
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ bounds.getRight() - 4.0f, bounds.getY() + 4.0f }));
    }
}

//==============================================================================
AmpPanel::AmpPanel (LeviathanProcessor& p) : proc (p)
{
    setLookAndFeel (&look);
    setSize (designW, designH);

    // Textures rendered once: dry-brushed tolex with the control strip, and the front panel's silver line art
    base = juce::Image (juce::Image::RGB, designW * cacheScale, designH * cacheScale, false);
    {
        juce::Graphics g (base);
        scaled (g);
        tolexGrain (g, getLocalBounds().toFloat(), 0x1e71a7);
        const auto head = headArea.toFloat();
        dryBrush (g, head, 0xd01, 0.45f, -0.12f);
        dryBrush (g, head.withHeight (26.0f), 0xd02, 2.2f);                              // worn edges catch more paint
        dryBrush (g, head.withTop (head.getBottom() - 16.0f), 0xd03, 1.6f);
        dryBrush (g, head.withWidth (30.0f), 0xd04, 2.0f, 1.5f);
        dryBrush (g, head.withLeft (head.getRight() - 30.0f), 0xd05, 2.0f, 1.5f);
        dryBrush (g, barArea.toFloat(), 0xd06, 0.9f, 0.08f);

        g.setGradientFill ({ juce::Colour (0xff2b2c2e), 0.0f, (float) stripArea.getY(),
                             juce::Colour (0xff0a0a0b), 0.0f, (float) stripArea.getBottom(), false });
        g.fillRect (stripArea);
        g.saveState();
        g.reduceClipRegion (stripArea);
        dryBrush (g, stripArea.toFloat(), 0xd07, 1.3f, 0.03f);
        dryBrush (g, stripArea.toFloat().withHeight (10.0f), 0xd08, 3.0f);
        g.restoreState();
    }

    frontArt = juce::Image (juce::Image::ARGB, designW * cacheScale, designH * cacheScale, true);
    {
        juce::Graphics g (frontArt);
        scaled (g);
        art::Lettering title;
        title.build ("Leviathan", gothicFont (100.0f), { 132.0f, 98.0f, 736.0f, 148.0f });
        title.drawSilver (g, 0xd10, 1.6f);
        brushedStroke (g, leviathanCross ({ 214.0f, 330.0f }, 30.0f), 4.0f, 0xd12);
    }

    static const char* const pedalNames[] = { "Suppressor", "Overdrive", "Phaser", "Reverb" };
    pedalArt = juce::Image (juce::Image::ARGB, designW * cacheScale, designH * cacheScale, true);
    {
        juce::Graphics g (pedalArt);
        scaled (g);
        g.setColour (juce::Colour (0xff050506));   // board
        g.fillRect (boardArea);
        for (int i = 0; i < 4; ++i)
        {
            const juce::Rectangle<float> box ((float) pedalX (i), (float) pedalY, (float) pedalW, (float) pedalH);
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (box.translated (0.0f, 4.0f), 10.0f);
            g.setGradientFill ({ juce::Colour (0xff2c2d30), 0.0f, box.getY(), juce::Colour (0xff0d0d0e), 0.0f, box.getBottom(), false });
            g.fillRoundedRectangle (box, 10.0f);

            juce::Path shape;
            shape.addRoundedRectangle (box, 10.0f);
            g.saveState();
            g.reduceClipRegion (shape);
            dryBrush (g, box, 0xe00 + i, 1.2f, 0.05f + 0.04f * (float) i);
            dryBrush (g, box.withHeight (14.0f), 0xe10 + i, 3.0f);
            dryBrush (g, box.withWidth (12.0f), 0xe20 + i, 2.5f, 1.5f);
            dryBrush (g, box.withLeft (box.getRight() - 12.0f), 0xe30 + i, 2.5f, 1.5f);
            g.restoreState();
            g.setColour (juce::Colour (0xff6a6c70));
            g.drawRoundedRectangle (box, 10.0f, 1.2f);

            art::Lettering name;
            name.build (pedalNames[i], gothicFont (40.0f), box.withHeight (40.0f).reduced (22.0f, 6.0f));
            name.drawSilver (g, 0xe40 + i, 0.6f);

            g.setColour (juce::Colour (0xff6a6c70).withAlpha (0.6f));   // rule above the footswitch
            g.fillRect (box.getX() + 16.0f, box.getBottom() - 86.0f, box.getWidth() - 32.0f, 1.0f);
        }
    }

    barTitle.build ("Leviathan", gothicFont (40.0f), { 440.0f, 451.0f, 140.0f, 28.0f });

    // --- Front panel
    const char* frontIds[] = { "gain", "bass", "mid", "treble", "master", "presence", "depth" };
    const char* frontNames[] = { "PREAMP", "BASS", "MIDDLE", "TREBLE", "MASTER", "PRESENCE", "DEPTH" };
    for (int i = 0; i < 7; ++i)
        addKnob (frontIds[i], frontNames[i], front, 276 + i * 73, 302, 72);
    addSwitch ("bypass", "STANDBY", front, 812, 316);

    // --- Rear panel
    addSwitch ("mod", "MOD", back, 105, 292);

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

    // --- Pedals
    auto foot = [this] (const char* id, int pedal)
    {
        auto& b = addSwitch (id, {}, pedals, pedalX (pedal) + pedalW / 2 - 20, 326);
        b.setSize (40, 40);
        b.getProperties().set ("foot", true);
    };
    int px = pedalX (0);
    addKnob ("gate", "THRESHOLD", pedals, px + 26, 152, 56);
    addKnob ("gateDecay", "DECAY", pedals, px + 114, 152, 56);
    addCombo ("gateMode", pedals, px + 38, 228, 120);
    foot ("gateOn", 0);

    px = pedalX (1);
    addKnob ("odDrive", "DRIVE", pedals, px + 12, 152, 48);
    addKnob ("odTone", "TONE", pedals, px + 74, 152, 48);
    addKnob ("odLevel", "LEVEL", pedals, px + 136, 152, 48);
    addCombo ("odVoice", pedals, px + 38, 216, 120);
    addSwitch ("boost", "+10dB", pedals, px + 46, 262);
    addSwitch ("low", "+LOW", pedals, px + 120, 262);
    foot ("punish", 1);

    px = pedalX (2);
    addKnob ("phaserRate", "RATE", pedals, px + 34, 146, 44);
    addKnob ("phaserDepth", "DEPTH", pedals, px + 118, 146, 44);
    addKnob ("phaserFb", "FEEDBACK", pedals, px + 34, 208, 44);
    addKnob ("phaserMix", "MIX", pedals, px + 118, 208, 44);
    addCombo ("phaserStages", pedals, px + 8, 264, 88);
    addCombo ("phaserPos", pedals, px + 100, 264, 88);
    foot ("phaserOn", 2);

    px = pedalX (3);
    addKnob ("reverbMix", "MIX", pedals, px + 34, 146, 44);
    addKnob ("reverbDecay", "DECAY", pedals, px + 118, 146, 44);
    addKnob ("reverbPre", "PRE-DELAY", pedals, px + 34, 208, 44);
    addKnob ("reverbTone", "TONE", pedals, px + 118, 208, 44);
    addCombo ("reverbType", pedals, px + 38, 264, 120);
    foot ("reverbOn", 3);

    // --- Bottom bar
    juce::String genre;
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        if (proc.getProgramGenre (i) != genre)
            presetBox.addSectionHeading ((genre = proc.getProgramGenre (i)).toUpperCase());
        presetBox.addItem (proc.getProgramName (i), i + 1);
    }
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.setCurrentProgram (presetBox.getSelectedId() - 1); };
    presetBox.setBounds (56, 452, 178, 26);
    addAndMakeVisible (presetBox);

    static const char* const viewNames[] = { "AMP", "REAR", "FX" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = viewButtons[(size_t) i];
        b.setButtonText (viewNames[i]);
        b.setBounds (240 + i * 41, 452, 40, 26);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] { setView ((View) i); };
        addAndMakeVisible (b);
    }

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
    for (int i = 0; i < 3; ++i)
        viewButtons[(size_t) i].setToggleState (i == (int) view, juce::dontSendNotification);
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

    look.glow = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f ? 0.4f + 0.6f * glow : 0.0f;
    repaint();
}

//==============================================================================
void AmpPanel::drawTubes (juce::Graphics& g) const
{
    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
    const float heat = live ? 0.5f + 0.5f * glow : 0.05f;
    const float h = 128.0f, w = 50.0f;
    const float baseY = (float) windowArea.getBottom() - 6.0f;

    for (int i = 0; i < 4; ++i)
    {
        const float cx = (float) windowArea.getCentreX() + ((float) i - 1.5f) * 96.0f;
        const juce::Rectangle<float> glass (cx - w * 0.5f, baseY - h, w, h);

        // Heater halo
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
    drawCached (g, base, headArea);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.07f), 0.0f, (float) headArea.getY(),
                         juce::Colours::black.withAlpha (0.5f), 0.0f, (float) headArea.getBottom(), false });
    g.fillRect (headArea);
    g.restoreState();
    g.setColour (juce::Colour (0xff3a3b3d));
    g.drawRoundedRectangle (headArea.toFloat(), 16.0f, 2.0f);

    // Corner protectors with rivets
    for (int corner = 0; corner < 4; ++corner)
    {
        const bool right = corner % 2 == 1, bottom = corner >= 2;
        const juce::Rectangle<float> cap (right ? (float) headArea.getRight() - 34.0f : (float) headArea.getX(),
                                          bottom ? (float) headArea.getBottom() - 34.0f : (float) headArea.getY(), 34.0f, 34.0f);
        g.setGradientFill ({ juce::Colour (0xff6c6e72), cap.getX(), cap.getY(), juce::Colour (0xff101011), cap.getRight(), cap.getBottom(), false });
        g.fillRoundedRectangle (cap, 12.0f);
        g.saveState();
        g.reduceClipRegion (cap.toNearestInt());
        dryBrush (g, cap, 0xc0 + corner, 5.0f, 0.8f, 0.6f);
        g.restoreState();
        g.setColour (juce::Colour (0xffb0b2b6));
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (cap.getCentre()));
    }

    // Handle
    g.setColour (juce::Colour (0xff161616));
    g.fillRoundedRectangle (380.0f, 22.0f, 240.0f, 13.0f, 6.0f);
    g.setColour (juce::Colour (0xff6a6c70));
    g.fillRoundedRectangle (370.0f, 24.0f, 22.0f, 12.0f, 3.0f);
    g.fillRoundedRectangle (608.0f, 24.0f, 22.0f, 12.0f, 3.0f);

    if (view == pedals)
    {
        drawCached (g, pedalArt, boardArea);
        drawPedalLights (g);
        g.setColour (juce::Colour (0xff55575b));
        g.drawRect (boardArea, 2);
    }
    else
    {
        // Chassis window
        g.setColour (juce::Colour (0xff030303));
        g.fillRect (windowArea);
        g.saveState();
        g.reduceClipRegion (windowArea);

        // Cold light on the chassis floor
        g.setGradientFill ({ juce::Colour (0xffa8acb4).withAlpha (0.07f + 0.08f * fury), win.getCentreX(), win.getBottom(),
                             juce::Colours::transparentBlack, win.getCentreX(), win.getY(), false });
        g.fillRect (win);

        if (view == front)
        {
            drawCached (g, frontArt, windowArea);   // the name plate
        }
        else
        {
            drawTubes (g);

            // Diamond mesh grille
            const float span = win.getHeight() * 2.0f;
            for (int pass = 0; pass < 2; ++pass)
            {
                g.setColour (pass == 0 ? juce::Colour (0xff0a0a0a) : juce::Colour (0xff34363a));
                const float off = pass == 0 ? 1.0f : 0.0f, thick = pass == 0 ? 4.0f : 2.4f;
                for (int i = 0; i < (windowArea.getWidth() + (int) span) / 18 + 1; ++i)
                {
                    const float x = win.getX() - span + (float) i * 18.0f;
                    g.drawLine (x, win.getBottom() + off, x + span, win.getY() + off, thick);
                    g.drawLine (x, win.getY() + off, x + span, win.getBottom() + off, thick);
                }
            }
        }
        g.restoreState();
        g.setColour (juce::Colour (0xff55575b));
        g.drawRect (windowArea, 2);

        // Control strip
        drawCached (g, base, stripArea);
        g.setColour (juce::Colour (0xff5a5c60));
        g.drawRect (stripArea, 1);
    }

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

        drawCached (g, frontArt, { 170, 290, 90, 100 });   // Leviathan cross

        g.setColour (panelText.withAlpha (0.7f));
        g.setFont (labelFont (9.0f));
        g.drawText ("NON SERVIAM", 770, 376, 130, 12, juce::Justification::centred);

        // Jewel lamp
        const juce::Rectangle<float> lamp (858.0f, 322.0f, 28.0f, 28.0f);
        if (live)
        {
            g.setGradientFill ({ blood.withAlpha (0.5f), lamp.getCentreX(), lamp.getCentreY(),
                                 juce::Colours::transparentBlack, lamp.getRight() + 16.0f, lamp.getCentreY(), true });
            g.fillEllipse (lamp.expanded (16.0f));
        }
        g.setColour (juce::Colour (0xff808080));
        g.fillEllipse (lamp.expanded (3.0f));
        g.setGradientFill ({ live ? juce::Colour (0xffff6a50) : juce::Colour (0xff3a0808), lamp.getCentreX() - 4.0f, lamp.getCentreY() - 4.0f,
                             live ? juce::Colour (0xff900808) : juce::Colour (0xff140303), lamp.getRight(), lamp.getBottom(), true });
        g.fillEllipse (lamp);
    }
    else if (view == back)
    {
        g.setColour (silver.withAlpha (0.9f));
        g.strokePath (pentagram ({ 172.0f, 332.0f }, 22.0f), juce::PathStrokeType (1.2f));
        g.setColour (panelText.withAlpha (0.7f));
        g.setFont (labelFont (9.0f));
        g.drawText ("666 WATTS", 200, 320, 80, 11, juce::Justification::centredLeft);
        g.drawText ("ABANDON HOPE", 200, 333, 90, 11, juce::Justification::centredLeft);
    }

    // Bottom bar
    drawCached (g, base, barArea);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRect (barArea.reduced (10, 8));
    g.setColour (juce::Colour (0xff3a3b3d));
    g.drawRect (barArea.reduced (10, 8), 1);
    barTitle.drawPlain (g, silver);
    g.setColour (silver);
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

// Status LEDs and the suppressor's gain-reduction meter.
void AmpPanel::drawPedalLights (juce::Graphics& g) const
{
    static const char* const onIds[] = { "gateOn", "punish", "phaserOn", "reverbOn" };
    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;

    for (int i = 0; i < 4; ++i)
    {
        const bool on = live && proc.apvts.getRawParameterValue (onIds[i])->load() > 0.5f;
        const juce::Point<float> c ((float) pedalX (i) + (float) pedalW * 0.5f, 314.0f);
        if (on)
        {
            g.setGradientFill ({ blood.withAlpha (0.6f), c.x, c.y, blood.withAlpha (0.0f), c.x + 16.0f, c.y, true });
            g.fillEllipse (juce::Rectangle<float> (32.0f, 32.0f).withCentre (c));
        }
        g.setColour (juce::Colour (0xff8a8c90));
        g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (c));
        g.setGradientFill ({ on ? juce::Colour (0xffff7a60) : juce::Colour (0xff3a0808), c.x - 1.5f, c.y - 1.5f,
                             on ? juce::Colour (0xffa00808) : juce::Colour (0xff140303), c.x + 4.0f, c.y + 4.0f, true });
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (c));
    }

    // Gain reduction, 0 to -60 dB, filling from the right as the suppressor closes
    const juce::Rectangle<float> meter ((float) pedalX (0) + 38.0f, 280.0f, 120.0f, 5.0f);
    const float db = juce::Decibels::gainToDecibels (proc.gateReduction.load(), -60.0f);
    g.setColour (juce::Colour (0xff050505));
    g.fillRect (meter);
    g.setColour (blood);
    g.fillRect (meter.withLeft (meter.getRight() - meter.getWidth() * juce::jlimit (0.0f, 1.0f, -db / 60.0f)));
    g.setColour (juce::Colour (0xff6a6c70));
    g.drawRect (meter.expanded (1.0f), 1.0f);
    g.setFont (labelFont (8.0f));
    g.setColour (panelText.withAlpha (0.7f));
    g.drawText ("REDUCTION", meter.translated (0.0f, -12.0f).withHeight (10.0f), juce::Justification::centred);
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
