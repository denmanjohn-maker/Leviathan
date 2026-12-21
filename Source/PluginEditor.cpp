#include "PluginEditor.h"
#include "BinaryData.h"

using namespace art;

namespace
{
const juce::Colour ember { 0xffff4a10 };
const juce::Colour panelText { 0xffc9ccd2 };   // cool silver
const juce::Rectangle<int> headArea { 40, 35, 920, 380 };     // the cabinet
const juce::Rectangle<int> faceArea { 62, 57, 876, 346 };     // front face inside the piping
const juce::Rectangle<int> windowArea { 85, 76, 830, 174 };   // rear: vent mesh
const juce::Rectangle<int> frontPlate { 85, 277, 830, 100 };  // brushed control plates
const juce::Rectangle<int> rearPlate { 85, 262, 830, 122 };
const juce::Rectangle<int> barArea { 40, 430, 920, 70 };
const juce::Rectangle<int> boardArea { 92, 84, 816, 312 };   // pedals page: window and strip together
constexpr int pedalW = 196, pedalGap = 8, pedalY = 90, pedalH = 300;


int pedalX (int index) { return 96 + index * (pedalW + pedalGap); }

juce::Font gothicFont (float size)
{
    static const auto face = juce::Typeface::createSystemTypefaceFor (BinaryData::UnifrakturMaguntiaBook_ttf,
                                                                      BinaryData::UnifrakturMaguntiaBook_ttfSize);
    return juce::Font (juce::FontOptions (face).withHeight (size));
}

void drawCached (juce::Graphics& g, const juce::Image& img, juce::Rectangle<int> r, int scale)
{
    g.drawImage (img, r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                 r.getX() * scale, r.getY() * scale, r.getWidth() * scale, r.getHeight() * scale);
}

// Expand / shrink arrows in the corner of the window
struct FullScreenButton final : juce::Button
{
    FullScreenButton() : juce::Button ("Full screen") { setTooltip ("Full screen (F)"); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced (5.0f);
        g.setColour (juce::Colours::white.withAlpha (down ? 1.0f : over ? 0.85f : 0.5f));
        const bool shrink = getToggleState();
        for (int corner = 0; corner < 2; ++corner)
        {
            // top-right and bottom-left arrows, pointing out (expand) or in (shrink)
            const juce::Point<float> outer = corner == 0 ? b.getTopRight() : b.getBottomLeft();
            const juce::Point<float> inner = b.getCentre() + (outer - b.getCentre()) * 0.2f;
            const auto tip = shrink ? inner : outer, tail = shrink ? outer : inner;
            const float sx = corner == 0 ? -1.0f : 1.0f, sy = -sx, k = shrink ? -1.0f : 1.0f, head = b.getWidth() * 0.38f;
            g.drawLine ({ tail, tip }, 1.6f);
            g.drawLine ({ tip, tip.translated (sx * k * head, 0.0f) }, 1.6f);
            g.drawLine ({ tip, tip.translated (0.0f, sy * k * head) }, 1.6f);
        }
    }
};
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
                                      float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (1.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool numbered = w >= 60, onMetal = slider.getProperties().contains ("metal");
    const float tickOut = numbered ? r * 0.80f : r, tickIn = tickOut - r * (numbered ? 0.09f : 0.12f);
    const float kr = numbered ? r * 0.63f : r * 0.70f;

    // Scale printed on the panel. Large knobs carry the full 0-11 scale; small ones ten plain divisions.
    g.setColour (onMetal ? ink : panelText.withAlpha (0.8f));
    g.setFont (labelFont (juce::jmax (6.5f, r * 0.2f)));
    const int steps = numbered ? 11 : 10;
    for (int i = 0; i <= steps; ++i)
    {
        const float a = startAngle + (float) i / (float) steps * (endAngle - startAngle);
        const auto dir = juce::Point<float> (std::sin (a), -std::cos (a));
        g.drawLine ({ c + dir * tickIn, c + dir * tickOut }, (numbered || i % 5 == 0) ? 1.1f : 0.8f);
        if (numbered)
            g.drawText (juce::String (i), juce::Rectangle<float> (14.0f, 10.0f).withCentre (c + dir * (r * 0.91f)),
                        juce::Justification::centred);
    }

    // Shadow cast on the panel
    g.setGradientFill ({ juce::Colours::black.withAlpha (0.6f), c.x + kr * 0.08f, c.y + kr * 0.2f,
                         juce::Colours::transparentBlack, c.x + kr * 0.08f, c.y + kr * 1.45f, true });
    g.fillEllipse (juce::Rectangle<float> (kr * 2.9f, kr * 2.9f).withCentre (c.translated (kr * 0.08f, kr * 0.2f)));

    // Fluted black skirt, lit from above
    g.setColour (juce::Colour (0xff101011));
    g.fillEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c));
    for (int i = 0; i < 36; ++i)
    {
        const float a = angle + (float) i / 36.0f * juce::MathConstants<float>::twoPi;
        const juce::Point<float> dir (std::cos (a), std::sin (a));
        const float lit = juce::jmax (0.0f, -(dir.x * 0.45f + dir.y * 0.9f));
        g.setColour (juce::Colour::greyLevel (0.11f + 0.2f * lit));
        g.drawLine ({ c + dir * (kr * 0.8f), c + dir * (kr * 0.985f) }, juce::jmax (0.8f, kr * 0.075f));
    }
    g.setColour (juce::Colours::black);
    g.drawEllipse (juce::Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (c), 0.6f);

    // Glossy black cap carrying the glowing inverted pentagram
    const float cr = kr * 0.77f;
    g.setGradientFill ({ juce::Colour (0xff303032), c.x, c.y - cr, juce::Colour (0xff050506), c.x, c.y + cr, false });
    g.fillEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
    g.setColour (juce::Colour (0xff48494c));
    g.drawEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c), 0.5f);
    juce::Path gloss;
    gloss.addCentredArc (c.x, c.y, cr * 0.92f, cr * 0.92f, 0.0f, -0.9f, 0.9f, true);
    g.setColour (juce::Colours::white.withAlpha (0.28f));
    g.strokePath (gloss, juce::PathStrokeType (juce::jmax (0.6f, cr * 0.06f)));

    g.saveState();
    juce::Path capShape;
    capShape.addEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
    g.reduceClipRegion (capShape);
    glowPentagram (g, c, cr * 0.8f, glow);
    g.restoreState();

    // White pointer mark on the skirt
    const auto dir = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.setColour (juce::Colours::white);
    g.drawLine ({ c + dir * (kr * 0.79f), c + dir * (kr * 1.0f) }, juce::jmax (1.5f, kr * 0.13f));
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

    // Hex nut and bushing
    juce::Path nut;
    nut.addPolygon (c, 6, r * 1.15f, 0.26f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillPath (nut, juce::AffineTransform::translation (0.0f, 1.5f));
    g.setGradientFill ({ juce::Colour (0xffe4e6ea), c.x, c.y - r, juce::Colour (0xff6e7074), c.x, c.y + r, false });
    g.fillPath (nut);
    g.setColour (juce::Colour (0xff4a4c50));
    g.strokePath (nut, juce::PathStrokeType (0.6f));
    g.setColour (juce::Colour (0xff1c1c1e));
    g.fillEllipse (juce::Rectangle<float> (r * 1.2f, r * 1.2f).withCentre (c));

    // Chrome bat lever: up = on
    const auto tip = c.translated (0.0f, on ? -r * 1.6f : r * 1.6f);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.drawLine ({ c.translated (1.5f, 1.5f), tip.translated (1.5f, 1.5f) }, r * 0.6f);
    g.setGradientFill ({ highlighted ? juce::Colours::white : juce::Colour (0xfff4f5f7), c.x - r * 0.3f, 0.0f,
                         juce::Colour (0xff8a8c90), c.x + r * 0.35f, 0.0f, false });
    g.drawLine ({ c, tip }, r * 0.58f);
    g.fillEllipse (juce::Rectangle<float> (r * 0.86f, r * 0.86f).withCentre (tip));
    g.setColour (juce::Colour (0xff55575b));
    g.drawEllipse (juce::Rectangle<float> (r * 0.86f, r * 0.86f).withCentre (tip), 0.5f);

    if (on && ! b.getProperties().contains ("metal"))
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

    fullScreenButton = std::make_unique<FullScreenButton>();
    fullScreenButton->setBounds (964, 6, 26, 24);
    fullScreenButton->onClick = [this] { if (onFullScreen) onFullScreen(); };
    addAndMakeVisible (*fullScreenButton);


    barTitle.build ("Leviathan", gothicFont (40.0f), { 440.0f, 451.0f, 140.0f, 28.0f });

    // --- Front panel
    const char* frontIds[] = { "gain", "bass", "mid", "treble", "master", "presence", "depth" };
    const char* frontNames[] = { "PREAMP", "BASS", "MIDDLE", "TREBLE", "MASTER", "PRESENCE", "DEPTH" };
    const int frontX[] = { 292, 395, 472, 550, 650, 727, 805 };
    for (int i = 0; i < 7; ++i)
        addKnob (frontIds[i], frontNames[i], front, frontX[i] - 35, 298, 70);
    addSwitch ("bypass", "STANDBY", front, 127, 308);

    // --- Rear panel
    addSwitch ("mod", "MOD", back, 105, 284);

    addCombo ("tube", back, 310, 292, 84);
    labelled.push_back ({ combos.getLast(), "POWER TUBES", back, false });
    addKnob ("bias", "BIAS", back, 420, 282, 40);
    addKnob ("sag", "SAG", back, 475, 282, 40);
    addKnob ("feedback", "FEEDBACK", back, 420, 338, 40);
    addKnob ("snarl", "SNARL", back, 475, 338, 40);
    addKnob ("amplitude", "AMPLITUDE", back, 543, 304, 52);

    addCombo ("cabA", back, 620, 284, 118);
    labelled.push_back ({ combos.getLast(), "CABINET A", back, false });
    addKnob ("cabMix", "MIX", back, 742, 281, 30);
    addCombo ("cabB", back, 776, 284, 118);
    labelled.push_back ({ combos.getLast(), "CABINET B", back, false });
    addKnob ("resA", "RES A", back, 625, 338, 36);
    addSwitch ("irBypass", "IR BYPASS", back, 742, 336);
    addKnob ("resB", "RES B", back, 789, 338, 36);

    for (int slot = 0; slot < 2; ++slot)
    {
        auto& b = irButtons[(size_t) slot];
        b.setBounds (slot == 0 ? 668 : 830, 346, 68, 20);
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
    if (v == front || v == back)
        s->getProperties().set ("metal", true);   // legends are engraved in black on the plate
    knobAtt.add (new APVTS::SliderAttachment (proc.apvts, id, *s));
    labelled.push_back ({ s, label, v, below });
    return *s;
}

juce::ToggleButton& AmpPanel::addSwitch (const char* id, const juce::String& label, View v, int x, int y, bool below)
{
    auto* b = switches.add (new juce::ToggleButton());
    b->setBounds (x, y, 30, 40);
    addChildComponent (b);
    if (v == front || v == back)
        b->getProperties().set ("metal", true);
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

//==============================================================================
// The cached artwork is rendered at the scale it is shown at, so it stays sharp full screen.
void AmpPanel::setArtScale (float pixelsPerUnit)
{
    const int wanted = juce::jlimit (2, 3, (int) std::ceil (pixelsPerUnit - 0.05f));
    if (wanted != artScale)
    {
        artScale = wanted;
        base = {};
        viewArt = {};
        repaint();
    }
}

void AmpPanel::renderBase()
{
    base = juce::Image (juce::Image::RGB, designW * artScale, designH * artScale, false);
    juce::Graphics g (base);
    g.addTransform (juce::AffineTransform::scale ((float) artScale));
    const auto head = headArea.toFloat(), face = faceArea.toFloat();
    if (blackBackdrop)   // full screen: the amp sits in the dark
    {
        g.fillAll (juce::Colours::black);
    }
    else
    {
        g.setGradientFill ({ juce::Colour (0xff2c2d31), 0.0f, 0.0f, juce::Colour (0xff121214), 0.0f, (float) designH, false });
        g.fillAll();

        // Floor: contact shadow under the rubber feet
        g.setGradientFill ({ juce::Colours::black, 0.0f, head.getBottom() - 4.0f, juce::Colour (0xff1a1a1d), 0.0f, head.getBottom() + 16.0f, false });
        g.fillRect (0.0f, head.getBottom() - 4.0f, (float) designW, 20.0f);
    }
    g.setColour (juce::Colour (0xff0b0b0b));
    for (float fx : { 115.0f, 885.0f })
        g.fillRoundedRectangle (fx - 22.0f, head.getBottom() - 3.0f, 44.0f, 10.0f, 3.0f);

    // Tolex cabinet, lit from above
    juce::Path shell;
    shell.addRoundedRectangle (head, 13.0f);
    g.saveState();
    g.reduceClipRegion (shell);
    tolexGrain (g, head, 0x1e71a7);
    g.setColour (juce::Colours::white.withAlpha (0.045f));
    g.fillRect (head);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.11f), 0.0f, head.getY(), juce::Colours::black.withAlpha (0.4f), 0.0f, head.getBottom(), false });
    g.fillRect (head);
    for (int i = 0; i < 10; ++i)   // edges fall away into shadow
    {
        g.setColour (juce::Colours::black.withAlpha (0.07f));
        g.drawRoundedRectangle (head.reduced ((float) i * 0.5f), 13.0f, 10.0f - (float) i);
    }
    dryBrush (g, head.withHeight (8.0f), 0xd02, 0.7f);                          // a little wear on the top edge
    dryBrush (g, head.withTop (head.getBottom() - 6.0f), 0xd03, 0.5f);
    g.restoreState();
    g.setColour (juce::Colour (0xff2e2e30));
    g.drawRoundedRectangle (head, 13.0f, 1.0f);

    // Front face inside silver piping
    juce::Path faceShape;
    faceShape.addRoundedRectangle (face, 7.0f);
    g.saveState();
    g.reduceClipRegion (faceShape);
    tolexGrain (g, face, 0xface);
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.fillRect (face);
    g.restoreState();
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawRoundedRectangle (face.reduced (2.2f), 6.0f, 1.2f);
    g.setGradientFill ({ juce::Colour (0xffd6d8dc), 0.0f, face.getY(), juce::Colour (0xff85878c), 0.0f, face.getBottom(), false });
    g.drawRoundedRectangle (face, 7.0f, 2.4f);
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.drawRoundedRectangle (face.expanded (0.5f), 7.0f, 0.7f);

    // Moulded corner protectors
    for (int corner = 0; corner < 4; ++corner)
    {
        const bool right = corner % 2 == 1, bottom = corner >= 2;
        const juce::Rectangle<float> cap (right ? head.getRight() - 35.0f : head.getX(), bottom ? head.getBottom() - 35.0f : head.getY(), 35.0f, 35.0f);
        g.setGradientFill ({ juce::Colour (0xff222224), cap.getX(), cap.getY(), juce::Colour (0xff070708), cap.getRight(), cap.getBottom(), false });
        g.fillRoundedRectangle (cap, 11.0f);
        g.setColour (juce::Colour (0xff3c3c3f));
        g.drawRoundedRectangle (cap, 11.0f, 1.0f);
        screw (g, cap.getCentre(), 3.0f, 0.4f + (float) corner);
    }

    // Strap handle with chrome end caps
    const juce::Rectangle<float> strap (382.0f, 22.0f, 236.0f, 14.0f);
    g.setGradientFill ({ juce::Colour (0xff232324), 0.0f, strap.getY(), juce::Colour (0xff0c0c0d), 0.0f, strap.getBottom(), false });
    g.fillRoundedRectangle (strap, 6.0f);
    g.setColour (juce::Colour (0xff5a5a5c));
    const float dashes[] = { 4.0f, 3.0f };
    g.drawDashedLine ({ strap.getX() + 16.0f, strap.getY() + 3.0f, strap.getRight() - 16.0f, strap.getY() + 3.0f }, dashes, 2, 0.6f);
    for (float hx : { 371.0f, 605.0f })
    {
        const juce::Rectangle<float> end (hx, 20.0f, 24.0f, 17.0f);
        g.setGradientFill ({ juce::Colour (0xfff0f1f3), 0.0f, end.getY(), juce::Colour (0xff7c7e83), 0.0f, end.getBottom(), false });
        g.fillRoundedRectangle (end, 3.0f);
        g.setColour (juce::Colour (0xff4a4c50));
        g.drawRoundedRectangle (end, 3.0f, 0.8f);
        screw (g, end.getCentre().translated (0.0f, 2.0f), 2.4f, 0.8f);
    }

    // Bottom bar
    tolexGrain (g, barArea.toFloat(), 0xba5);
}

// The logo and plates of the page being shown; only one page is kept in memory.
void AmpPanel::renderViewArt()
{
    viewArt = juce::Image (juce::Image::ARGB, designW * artScale, designH * artScale, true);
    viewArtFor = view;
    juce::Graphics g (viewArt);
    g.addTransform (juce::AffineTransform::scale ((float) artScale));

    if (view == front)
    {
        art::Lettering logo;
        logo.build ("Leviathan", gothicFont (100.0f), { 262.0f, 104.0f, 476.0f, 132.0f });
        logo.drawMoulded (g);

        brushedMetal (g, frontPlate.toFloat(), 0xa1);
        g.setColour (ink);
        engravedGroup (g, { 100.0f, 282.0f, 135.0f, 86.0f }, "POWER");
        engravedGroup (g, { 245.0f, 282.0f, 95.0f, 86.0f }, "GAIN");
        engravedGroup (g, { 350.0f, 282.0f, 245.0f, 86.0f }, "EQUALISATION");
        engravedGroup (g, { 605.0f, 282.0f, 245.0f, 86.0f }, "POWER AMP");
        g.setFont (labelFont (10.0f));
        g.drawText ("ON", 180, 285, 40, 12, juce::Justification::centred);
        g.drawText ("INPUT", 857, 285, 50, 12, juce::Justification::centred);
        g.setFont (labelFont (6.5f));
        g.drawText ("NON SERVIAM", 852, 358, 60, 9, juce::Justification::centred);

        // Input jack
        const juce::Point<float> jack (882.0f, 326.0f);
        juce::Path nut;
        nut.addPolygon (jack, 6, 14.0f, 0.26f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (nut, juce::AffineTransform::translation (0.0f, 1.5f));
        g.setGradientFill ({ juce::Colour (0xffeceef1), 0.0f, jack.y - 14.0f, juce::Colour (0xff76787d), 0.0f, jack.y + 14.0f, false });
        g.fillPath (nut);
        g.setColour (juce::Colour (0xff4a4c50));
        g.strokePath (nut, juce::PathStrokeType (0.6f));
        g.setGradientFill ({ juce::Colour (0xff8c8e93), 0.0f, jack.y - 9.0f, juce::Colour (0xffd0d2d6), 0.0f, jack.y + 9.0f, false });
        g.fillEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (jack));
        g.setColour (juce::Colour (0xff050505));
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (jack));
    }
    else if (view == back)
    {
        brushedMetal (g, rearPlate.toFloat(), 0xa2);
        g.setColour (ink);
        g.strokePath (pentagram ({ 172.0f, 324.0f }, 22.0f), juce::PathStrokeType (1.2f));
        g.strokePath (leviathanCross ({ 262.0f, 352.0f }, 11.0f), juce::PathStrokeType (1.1f));
        g.setFont (labelFont (9.0f));
        g.drawText ("666 WATTS", 200, 312, 80, 11, juce::Justification::centredLeft);
        g.drawText ("ABANDON HOPE", 200, 325, 90, 11, juce::Justification::centredLeft);
    }
    else
    {
        static const char* const pedalNames[] = { "Suppressor", "Overdrive", "Phaser", "Reverb" };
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
}

void AmpPanel::setFullScreenShown (bool on)
{
    fullScreenButton->setToggleState (on, juce::dontSendNotification);
    fullScreenButton->setTooltip (on ? "Leave full screen (Esc)" : "Full screen (F)");
    if (blackBackdrop != on)
    {
        blackBackdrop = on;
        base = {};
        repaint();
    }
}

void AmpPanel::paint (juce::Graphics& g)
{
    if (base.isNull())
        renderBase();
    if (viewArt.isNull() || viewArtFor != view)
        renderViewArt();

    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
    const float fury = live ? glow : 0.0f;
    const auto win = windowArea.toFloat();

    g.drawImage (base, getLocalBounds().toFloat());   // backdrop, cabinet, face, piping, handle

    if (view == pedals)
    {
        drawCached (g, viewArt, boardArea, artScale);
        drawPedalLights (g);
        g.setColour (juce::Colour (0xff55575b));
        g.drawRect (boardArea, 2);
    }
    else if (view == front)
    {
        drawCached (g, viewArt, faceArea, artScale);   // logo and control plate

        // Jewel lamp
        const juce::Rectangle<float> lamp (189.0f, 315.0f, 22.0f, 22.0f);
        if (live)
        {
            g.setGradientFill ({ blood.withAlpha (0.55f), lamp.getCentreX(), lamp.getCentreY(),
                                 blood.withAlpha (0.0f), lamp.getRight() + 13.0f, lamp.getCentreY(), true });
            g.fillEllipse (lamp.expanded (13.0f));
        }
        g.setGradientFill ({ juce::Colour (0xffeceef1), 0.0f, lamp.getY() - 3.0f, juce::Colour (0xff6e7074), 0.0f, lamp.getBottom() + 3.0f, false });
        g.fillEllipse (lamp.expanded (3.0f));
        g.setGradientFill ({ live ? juce::Colour (0xffff6a50) : juce::Colour (0xff4a0a0a), lamp.getCentreX() - 3.0f, lamp.getCentreY() - 3.0f,
                             live ? juce::Colour (0xff980808) : juce::Colour (0xff1a0404), lamp.getRight(), lamp.getBottom(), true });
        g.fillEllipse (lamp);
        g.setColour (juce::Colours::white.withAlpha (live ? 0.55f : 0.2f));
        g.fillEllipse (lamp.getX() + 5.0f, lamp.getY() + 4.0f, 6.0f, 4.0f);
    }
    else
    {
        // Vent: tubes glowing behind a diamond mesh
        g.setColour (juce::Colour (0xff030303));
        g.fillRect (windowArea);
        g.saveState();
        g.reduceClipRegion (windowArea);
        g.setGradientFill ({ juce::Colour (0xffa8acb4).withAlpha (0.05f + 0.06f * fury), win.getCentreX(), win.getBottom(),
                             juce::Colours::transparentBlack, win.getCentreX(), win.getY(), false });
        g.fillRect (win);
        drawTubes (g);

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
        g.restoreState();
        g.setColour (juce::Colour (0xff55575b));
        g.drawRect (windowArea, 1);

        drawCached (g, viewArt, faceArea.withTop (rearPlate.getY() - 6), artScale);
    }

    // Bottom bar
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRect (barArea.reduced (10, 8));
    g.setColour (juce::Colour (0xff3a3b3d));
    g.drawRect (barArea.reduced (10, 8), 1);
    barTitle.drawPlain (g, silver);
    g.setColour (silver);
    g.strokePath (invertedCross ({ 426.0f, 465.0f }, 11.0f), juce::PathStrokeType (1.8f));
    g.strokePath (invertedCross ({ 594.0f, 465.0f }, 11.0f), juce::PathStrokeType (1.8f));

    // Control labels: engraved in black on the metal plates, light on dark surfaces
    g.setFont (labelFont (10.0f));
    for (auto& l : labelled)
    {
        if (l.text.isEmpty() || ! (l.view == always || l.view == view))
            continue;
        const auto b = l.comp->getBounds();
        const juce::Rectangle<int> where (b.getCentreX() - 50, l.below ? b.getBottom() + 1 : b.getY() - 13, 100, 12);
        if (l.view == front || l.view == back)
        {
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.drawText (l.text, where.toFloat().translated (0.0f, 0.6f), juce::Justification::centred);
            g.setColour (ink);
        }
        else
        {
            g.setColour (panelText);
        }
        g.drawText (l.text, where, juce::Justification::centred);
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
    panel.onFullScreen = [this] { toggleFullScreen(); };
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setAspectLocked (true);
    setSize (AmpPanel::designW, AmpPanel::designH);
}

LeviathanEditor::~LeviathanEditor()
{
    if (kiosk)
        juce::Desktop::getInstance().setKioskModeComponent (nullptr);
}

void LeviathanEditor::setAspectLocked (bool locked)
{
    getConstrainer()->setFixedAspectRatio (locked ? (double) AmpPanel::designW / AmpPanel::designH : 0.0);
    if (locked)
        setResizeLimits (700, 364, juce::jmax (2000, maxFillW), juce::jmax (1040, maxFillW * AmpPanel::designH / AmpPanel::designW));
    else
        setResizeLimits (700, 364, 16000, 16000);
}

void LeviathanEditor::paint (juce::Graphics& g)
{
    // Any space around the amp (full screen on a taller display) continues the backdrop: black full screen.
    if (filling)
    {
        g.fillAll (juce::Colours::black);
        return;
    }
    const auto area = panel.getBoundsInParent().toFloat();
    g.setGradientFill ({ juce::Colour (0xff2c2d31), 0.0f, area.getY(), juce::Colour (0xff121214), 0.0f, area.getBottom(), false });
    g.fillAll();
}

void LeviathanEditor::resized()
{
    const float scale = juce::jmin ((float) getWidth() / (float) AmpPanel::designW, (float) getHeight() / (float) AmpPanel::designH);
    panel.setBounds (0, 0, AmpPanel::designW, AmpPanel::designH);
    panel.setTransform (juce::AffineTransform::scale (scale)
                            .translated (((float) getWidth() - scale * (float) AmpPanel::designW) * 0.5f,
                                         ((float) getHeight() - scale * (float) AmpPanel::designH) * 0.5f));
    startTimer (150);   // re-render the artwork for the new size once resizing settles
}

void LeviathanEditor::timerCallback()
{
    stopTimer();
    double screenScale = 1.0;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
        screenScale = display->scale;
    refreshArt ((float) screenScale);
}

void LeviathanEditor::refreshArt (float screenScale)
{
    panel.setArtScale (screenScale * panel.getTransform().mat00);
}

// Standalone app: real full screen, the amp scaled up and centred. In a host the plug-in window
// belongs to the host, so there the editor grows to the largest size the display allows.
void LeviathanEditor::toggleFullScreen()
{
    auto& desktop = juce::Desktop::getInstance();
    auto* top = getTopLevelComponent();
    const bool standalone = juce::JUCEApplicationBase::isStandaloneApp() && top != nullptr && top != this && top->isOnDesktop();

    if (! filling)
    {
        restoreW = getWidth();
        restoreH = getHeight();
        if (standalone)
        {
            kiosk = true;
            setAspectLocked (false);
            desktop.setKioskModeComponent (top, false);
        }
        else
        {
            auto area = juce::Rectangle<int> (0, 0, 1440, 900);
            if (auto* display = desktop.getDisplays().getDisplayForRect (getScreenBounds()))
                area = display->userArea;
            area = area.reduced (16, 44);   // room for the host's title bar and window frame
            const int w = juce::jmax (700, juce::jmin (area.getWidth(), area.getHeight() * AmpPanel::designW / AmpPanel::designH));
            maxFillW = w;
            setAspectLocked (true);
            setSize (w, w * AmpPanel::designH / AmpPanel::designW);
        }
        filling = true;
    }
    else
    {
        if (kiosk)
        {
            desktop.setKioskModeComponent (nullptr);
            kiosk = false;
            setAspectLocked (true);
        }
        setSize (restoreW, restoreH);
        filling = false;
    }
    panel.setFullScreenShown (filling);
    repaint();
    grabKeyboardFocus();
}

bool LeviathanEditor::keyPressed (const juce::KeyPress& key)
{
    if ((filling && key == juce::KeyPress::escapeKey)
        || (juce::JUCEApplicationBase::isStandaloneApp() && key.getTextCharacter() == 'f' && ! key.getModifiers().isAnyModifierKeyDown()))
    {
        toggleFullScreen();
        return true;
    }
    return false;
}
