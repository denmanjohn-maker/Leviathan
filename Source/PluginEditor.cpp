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
const juce::Rectangle<int> barArea { 40, 430, 920, 112 };
const juce::Rectangle<float> meterInArea { 360.0f, 509.0f, 270.0f, 10.0f }, meterOutArea { 672.0f, 509.0f, 270.0f, 10.0f };
constexpr int eqFaderW = 18, eqFaderY = 142, eqFaderH = 118;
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

// Chromatic tuner shown over the amp face.
struct TunerDisplay final : juce::Component
{
    std::function<void()> onClose, onToggleMute;
    bool valid = false, muted = true;
    int note = 0;
    float cents = 0.0f, hz = 0.0f;

    juce::Rectangle<int> closeArea() const { return { getWidth() - 96, 14, 80, 22 }; }
    juce::Rectangle<int> muteArea() const { return { 16, 14, 150, 22 }; }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (closeArea().contains (e.getPosition()) && onClose) onClose();
        else if (muteArea().contains (e.getPosition()) && onToggleMute) onToggleMute();
    }

    void paint (juce::Graphics& g) override
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff050506));   // solid: the logo and plate must not show through
        g.fillRoundedRectangle (b, 7.0f);
        g.setColour (juce::Colour (0xff3a3b3d));
        g.drawRoundedRectangle (b.reduced (3.0f), 5.0f, 1.0f);

        auto chip = [&g] (juce::Rectangle<int> r, const juce::String& text, bool lit)
        {
            g.setColour (lit ? blood.withAlpha (0.35f) : juce::Colour (0xff141414));
            g.fillRoundedRectangle (r.toFloat(), 3.0f);
            g.setColour (juce::Colour (0xff55575b));
            g.drawRoundedRectangle (r.toFloat(), 3.0f, 1.0f);
            g.setColour (panelText);
            g.setFont (labelFont (10.0f));
            g.drawText (text, r, juce::Justification::centred);
        };
        chip (muteArea(), muted ? "OUTPUT MUTED" : "OUTPUT LIVE", muted);
        chip (closeArea(), "CLOSE", false);

        const float cx = b.getCentreX();
        const bool inTune = valid && std::abs (cents) < 3.0f;
        const auto lit = inTune ? juce::Colours::white : blood;

        // Note name, with its octave
        g.setFont (labelFont (120.0f));
        g.setColour (valid ? lit : juce::Colour (0xff2a2a2c));
        const juce::String name = valid ? names[((note % 12) + 12) % 12] : "-";
        g.drawText (name, juce::Rectangle<float> (cx - 150.0f, 40.0f, 300.0f, 130.0f), juce::Justification::centred);
        if (valid)
        {
            g.setFont (labelFont (30.0f));
            g.setColour (panelText.withAlpha (0.8f));
            g.drawText (juce::String (note / 12 - 1), juce::Rectangle<float> (cx + 95.0f, 120.0f, 60.0f, 36.0f), juce::Justification::centredLeft);
        }

        // Cents scale: -50 .. +50, a tick every 5
        const juce::Rectangle<float> scale (cx - 300.0f, 200.0f, 600.0f, 40.0f);
        g.setColour (juce::Colour (0xff0a0a0a));
        g.fillRect (scale);
        g.setColour (juce::Colour (0xff3a3b3d));
        g.drawRect (scale, 1.0f);
        g.setColour ((inTune ? juce::Colours::white : silver).withAlpha (inTune ? 0.25f : 0.08f));
        g.fillRect (scale.withSizeKeepingCentre (36.0f, scale.getHeight()));   // the in-tune window, +/-3 cents
        for (int c = -50; c <= 50; c += 5)
        {
            const float x = cx + (float) c * 6.0f, len = c % 50 == 0 ? 16.0f : c % 10 == 0 ? 11.0f : 6.0f;
            g.setColour (panelText.withAlpha (c == 0 ? 1.0f : 0.5f));
            g.fillRect (x - 0.5f, scale.getBottom() - len, 1.0f, len);
        }
        if (valid)
        {
            const float x = cx + juce::jlimit (-50.0f, 50.0f, cents) * 6.0f;
            g.setGradientFill ({ lit.withAlpha (0.6f), x, scale.getCentreY(), lit.withAlpha (0.0f), x + 22.0f, scale.getCentreY(), true });
            g.fillRect (scale.withSizeKeepingCentre (44.0f, scale.getHeight()).withCentre ({ x, scale.getCentreY() }));
            g.setColour (lit);
            g.fillRect (x - 2.0f, scale.getY() - 5.0f, 4.0f, scale.getHeight() + 10.0f);
        }

        g.setFont (labelFont (11.0f));
        g.setColour (panelText.withAlpha (0.6f));
        g.drawText ("FLAT", scale.withY (scale.getBottom() + 4.0f).withHeight (14.0f), juce::Justification::centredLeft);
        g.drawText ("SHARP", scale.withY (scale.getBottom() + 4.0f).withHeight (14.0f), juce::Justification::centredRight);

        g.setFont (labelFont (15.0f));
        g.setColour (valid ? lit : panelText.withAlpha (0.5f));
        const juce::String status = ! valid ? "PLAY A STRING"
                                  : inTune ? "IN TUNE"
                                  : juce::String (cents > 0.0f ? "+" : "") + juce::String (juce::roundToInt (cents)) + " CENTS";
        g.drawText (status, juce::Rectangle<float> (cx - 200.0f, 268.0f, 400.0f, 20.0f), juce::Justification::centred);
        if (valid)
        {
            g.setFont (labelFont (11.0f));
            g.setColour (panelText.withAlpha (0.6f));
            g.drawText (juce::String (hz, 2) + " Hz   A4 = 440 Hz", juce::Rectangle<float> (cx - 200.0f, 292.0f, 400.0f, 16.0f), juce::Justification::centred);
        }
    }
};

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

// Buttons are lettered like the panel legends, small enough for the page tabs.
juce::Font LeviathanLook::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return labelFont (juce::jmin (11.0f, (float) buttonHeight * 0.52f));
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

// Graphic equaliser fader: a slot in the pedal with a silver cap.
void LeviathanLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                      juce::Slider::SliderStyle, juce::Slider&)
{
    const float cx = (float) x + (float) w * 0.5f, top = (float) y, bottom = (float) (y + h);
    g.setColour (juce::Colour (0xff030303));
    g.fillRoundedRectangle (cx - 1.5f, top, 3.0f, bottom - top, 1.5f);
    g.setColour (juce::Colour (0xff4a4c50));
    g.drawRoundedRectangle (cx - 2.0f, top - 0.5f, 4.0f, bottom - top + 1.0f, 2.0f, 0.6f);
    g.setColour (panelText.withAlpha (0.55f));
    g.fillRect (cx - 5.0f, (top + bottom) * 0.5f - 0.5f, 10.0f, 1.0f);   // 0 dB

    const juce::Rectangle<float> cap (cx - 6.0f, pos - 4.5f, 12.0f, 9.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (cap.translated (0.0f, 1.5f), 2.0f);
    g.setGradientFill ({ juce::Colour (0xfff0f1f3), 0.0f, cap.getY(), juce::Colour (0xff6e7074), 0.0f, cap.getBottom(), false });
    g.fillRoundedRectangle (cap, 2.0f);
    g.setColour (blood.withAlpha (0.5f + 0.5f * glow));
    g.fillRect (cap.getX() + 1.5f, cap.getCentreY() - 0.75f, cap.getWidth() - 3.0f, 1.5f);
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

    auto display = std::make_unique<TunerDisplay>();
    display->setBounds (faceArea);
    display->onClose = [this] { showTuner (false); };
    display->onToggleMute = [this] { proc.tunerMute = ! proc.tunerMute.load(); };
    addChildComponent (*display);
    tunerDisplay = std::move (display);

    // --- Front panel
    const char* frontIds[] = { "gain", "bass", "mid", "treble", "master", "presence", "depth" };
    const char* frontNames[] = { "PREAMP", "BASS", "MIDDLE", "TREBLE", "MASTER", "PRESENCE", "DEPTH" };
    const int frontX[] = { 292, 395, 472, 550, 650, 727, 805 };
    for (int i = 0; i < 7; ++i)
        addKnob (frontIds[i], frontNames[i], front, frontX[i] - 35, 298, 70);
    addSwitch ("bypass", "STANDBY", front, 114, 308);

    static const char* const channelNames[] = { "CLEAN", "CRUNCH", "LEAD" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = channelButtons[(size_t) i];
        b.setButtonText (channelNames[i]);
        b.setBounds (203, 299 + i * 21, 48, 19);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnTop : 0) | (i < 2 ? juce::Button::ConnectedOnBottom : 0));
        b.onClick = [this, i]
        {
            if (auto* param = proc.apvts.getParameter ("channel"))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                param->endChangeGesture();
            }
        };
        addChildComponent (b);
        labelled.push_back ({ &b, {}, front, false });
    }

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
    auto foot = [this] (const char* id, View page, int pedal)
    {
        auto& b = addSwitch (id, {}, page, pedalX (pedal) + pedalW / 2 - 20, 326);
        b.setSize (40, 40);
        b.getProperties().set ("foot", true);
    };
    // In front of the amp: suppressor, compressor, overdrive, phaser
    int px = pedalX (0);
    addKnob ("gate", "THRESHOLD", pedals, px + 26, 152, 56);
    addKnob ("gateDecay", "DECAY", pedals, px + 114, 152, 56);
    addCombo ("gateMode", pedals, px + 38, 228, 120);
    foot ("gateOn", pedals, 0);

    px = pedalX (1);
    addKnob ("compSustain", "SUSTAIN", pedals, px + 34, 146, 44);
    addKnob ("compAttack", "ATTACK", pedals, px + 118, 146, 44);
    addKnob ("compLevel", "LEVEL", pedals, px + 34, 208, 44);
    addKnob ("compBlend", "BLEND", pedals, px + 118, 208, 44);
    foot ("compOn", pedals, 1);

    px = pedalX (2);
    addKnob ("odDrive", "DRIVE", pedals, px + 12, 152, 48);
    addKnob ("odTone", "TONE", pedals, px + 74, 152, 48);
    addKnob ("odLevel", "LEVEL", pedals, px + 136, 152, 48);
    addCombo ("odVoice", pedals, px + 38, 216, 120);
    addSwitch ("boost", "+10dB", pedals, px + 46, 262);
    addSwitch ("low", "+LOW", pedals, px + 120, 262);
    foot ("punish", pedals, 2);

    px = pedalX (3);
    addKnob ("phaserRate", "RATE", pedals, px + 34, 146, 44);
    addKnob ("phaserDepth", "DEPTH", pedals, px + 118, 146, 44);
    addKnob ("phaserFb", "FEEDBACK", pedals, px + 34, 208, 44);
    addKnob ("phaserMix", "MIX", pedals, px + 118, 208, 44);
    addCombo ("phaserStages", pedals, px + 8, 264, 88);
    addCombo ("phaserPos", pedals, px + 100, 264, 88);
    foot ("phaserOn", pedals, 3);

    // After the amp: graphic EQ, chorus, delay, reverb
    px = pedalX (0);
    for (int i = 0; i < lev::GraphicEq::numBands; ++i)
        addFader ("eq" + juce::String (i), pedals2, px + 8 + i * eqFaderW, eqFaderY, eqFaderW, eqFaderH);
    addFader ("eqLevel", pedals2, px + 8 + lev::GraphicEq::numBands * eqFaderW, eqFaderY, eqFaderW, eqFaderH);
    foot ("eqOn", pedals2, 0);

    px = pedalX (1);
    addKnob ("chorusRate", "RATE", pedals2, px + 34, 146, 44);
    addKnob ("chorusDepth", "DEPTH", pedals2, px + 118, 146, 44);
    addKnob ("chorusMix", "MIX", pedals2, px + 34, 208, 44);
    addKnob ("chorusTone", "TONE", pedals2, px + 118, 208, 44);
    addCombo ("chorusMode", pedals2, px + 38, 264, 120);
    foot ("chorusOn", pedals2, 1);

    px = pedalX (2);
    addKnob ("delayTime", "TIME", pedals2, px + 34, 146, 44);
    addKnob ("delayFb", "FEEDBACK", pedals2, px + 118, 146, 44);
    addKnob ("delayMix", "MIX", pedals2, px + 34, 208, 44);
    addKnob ("delayTone", "TONE", pedals2, px + 118, 208, 44);
    addCombo ("delaySync", pedals2, px + 8, 264, 88);
    addCombo ("delayMode", pedals2, px + 100, 264, 88);
    foot ("delayOn", pedals2, 2);

    px = pedalX (3);
    addKnob ("reverbMix", "MIX", pedals2, px + 34, 146, 44);
    addKnob ("reverbDecay", "DECAY", pedals2, px + 118, 146, 44);
    addKnob ("reverbPre", "PRE-DELAY", pedals2, px + 34, 208, 44);
    addKnob ("reverbTone", "TONE", pedals2, px + 118, 208, 44);
    addCombo ("reverbType", pedals2, px + 38, 264, 120);
    foot ("reverbOn", pedals2, 3);

    // --- Bottom bar
    rebuildPresetMenu();
    presetBox.onChange = [this] { presetChosen(); };
    presetBox.setBounds (56, 452, 154, 26);
    addAndMakeVisible (presetBox);

    static const char* const viewNames[] = { "AMP", "REAR", "FX 1", "FX 2" };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = viewButtons[(size_t) i];
        b.setButtonText (viewNames[i]);
        b.setBounds (216 + i * 37, 452, 36, 26);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 3 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] { setView ((View) i); };
        addAndMakeVisible (b);
    }

    addKnob ("input", "INPUT", always, 368, 449, 42);
    addKnob ("output", "OUTPUT", always, 606, 449, 42);
    addCombo ("routing", always, 668, 452, 92);
    addCombo ("os", always, 768, 452, 62);
    addSwitch ("punch", "PUNCH", always, 848, 449);
    addSwitch ("poweramp", "POWER AMP", always, 906, 449);

    // Second row: preset saving, tuner, transpose (the meters are painted beside them)
    saveButton.setButtonText ("SAVE");
    saveButton.setTooltip ("Save the current settings as a preset");
    saveButton.setBounds (56, 502, 50, 24);
    saveButton.onClick = [this] { promptSavePreset(); };
    addAndMakeVisible (saveButton);

    tunerButton.setButtonText ("TUNER");
    tunerButton.setBounds (112, 502, 62, 24);
    tunerButton.onClick = [this] { showTuner (! proc.tunerOn.load()); };
    addAndMakeVisible (tunerButton);

    addCombo ("transpose", always, 256, 501, 64).setTooltip ("Shift the guitar by semitones, to try another tuning without retuning");

    setView (front);
    startTimerHz (30);
}

AmpPanel::~AmpPanel()
{
    stopTimer();
    proc.tunerOn = false;   // or the output would stay muted with no tuner on screen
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
    if (auto* param = proc.apvts.getParameter (id))
        s->setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    labelled.push_back ({ s, label, v, below });
    return *s;
}

void AmpPanel::addFader (const juce::String& id, View v, int x, int y, int w, int h)
{
    auto* s = knobs.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
    s->setBounds (x, y, w, h);
    s->setPopupDisplayEnabled (true, true, this);
    addChildComponent (s);
    knobAtt.add (new APVTS::SliderAttachment (proc.apvts, id, *s));
    s->setDoubleClickReturnValue (true, 0.0);
    labelled.push_back ({ s, {}, v, false });
}

//==============================================================================
void AmpPanel::rebuildPresetMenu()
{
    presetStamp = proc.getPresetStamp();
    userPresets = LeviathanProcessor::getUserPresetNames();
    presetBox.clear (juce::dontSendNotification);

    juce::String genre;
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        if (proc.getProgramGenre (i) != genre)
            presetBox.addSectionHeading ((genre = proc.getProgramGenre (i)).toUpperCase());
        presetBox.addItem (proc.getProgramName (i), i + 1);
    }
    if (! userPresets.isEmpty())
    {
        presetBox.addSectionHeading ("USER");
        for (int i = 0; i < userPresets.size(); ++i)
            presetBox.addItem (userPresets[i], 1000 + i);
    }
    const auto current = proc.getCurrentUserPreset();
    presetBox.addSeparator();
    presetBox.addItem ("Save preset as...", 5000);
    if (userPresets.contains (current))
        presetBox.addItem ("Delete \"" + current + "\"", 5001);
    presetBox.addItem ("Show preset folder", 5002);

    const int user = userPresets.indexOf (current);
    presetBox.setSelectedId (user >= 0 ? 1000 + user : proc.getCurrentProgram() + 1, juce::dontSendNotification);
}

void AmpPanel::presetChosen()
{
    const int id = presetBox.getSelectedId();
    if (id >= 5000)
    {
        if (id == 5000)
            promptSavePreset();
        else if (id == 5001)
            proc.deleteUserPreset (proc.getCurrentUserPreset());
        else
        {
            const auto dir = LeviathanProcessor::getUserPresetDir();
            dir.createDirectory();
            dir.revealToUser();
        }
    }
    else if (id >= 1000)
        proc.loadUserPreset (userPresets[id - 1000]);
    else if (id > 0)
        proc.setCurrentProgram (id - 1);

    rebuildPresetMenu();
    refreshIRButtons();
}

void AmpPanel::promptSavePreset()
{
    auto* w = new juce::AlertWindow ("Save preset", "Name for this preset. Saving under an existing name replaces it.",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", proc.getCurrentUserPreset());
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<AmpPanel> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> window (w);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window] (int result)
    {
        if (safe == nullptr || window == nullptr)
            return;
        const auto name = window->getTextEditorContents ("name").trim();
        if (result == 1 && name.isNotEmpty() && ! safe->proc.saveUserPreset (name))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save preset",
                                                    "The preset could not be written to " + LeviathanProcessor::getUserPresetDir().getFullPathName());
        safe->rebuildPresetMenu();
    }), true);
}

void AmpPanel::showTuner (bool on)
{
    proc.tunerOn = on;
    tunerButton.setToggleState (on, juce::dontSendNotification);
    tunerDisplay->setVisible (on);
    if (on)
    {
        tunerDisplay->toFront (false);
        pitchMisses = 100;
    }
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
    for (int i = 0; i < 4; ++i)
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
    // When the host stops calling the processor its last readings would stay frozen on screen.
    const auto blocks = proc.audioBlocks.load();
    idleTicks = blocks == lastBlocks ? juce::jmin (1000, idleTicks + 1) : 0;
    lastBlocks = blocks;
    audioRunning = idleTicks < 8;

    const float target = audioRunning ? juce::jlimit (0.0f, 1.0f, proc.outputLevel.load() * 1.5f) : 0.0f;
    glow += (target - glow) * 0.25f;

    if (presetStamp != proc.getPresetStamp() && ! presetBox.isPopupActive())
    {
        rebuildPresetMenu();
        refreshIRButtons();
    }

    const int channel = (int) proc.apvts.getRawParameterValue ("channel")->load();
    for (int i = 0; i < 3; ++i)
        channelButtons[(size_t) i].setToggleState (i == channel, juce::dontSendNotification);

    // Meters: instant attack, about 20 dB a second release, clip lamps held for a second and a half
    const float in = audioRunning ? proc.inputLevel.load() : 0.0f, out = audioRunning ? proc.meterOut.load() : 0.0f;
    meterIn = juce::jmax (in, meterIn * 0.93f);
    meterOut = juce::jmax (out, meterOut * 0.93f);
    clipIn = in >= 1.0f ? 45 : juce::jmax (0, clipIn - 1);
    clipOut = out >= 1.0f ? 45 : juce::jmax (0, clipOut - 1);

    if (proc.tunerOn.load() != tunerDisplay->isVisible())
        showTuner (proc.tunerOn.load());
    if (proc.tunerOn.load())
    {
        auto& display = static_cast<TunerDisplay&> (*tunerDisplay);
        lev::PitchResult r;
        if (proc.tuner.poll (r))
        {
            if (r.valid && r.clarity > 0.8f)
            {
                const bool sameNote = display.valid && r.note() == display.note && pitchMisses < 4;
                centsSm = sameNote ? centsSm + 0.35f * (r.cents() - centsSm) : r.cents();
                display.valid = true;
                display.note = r.note();
                display.cents = centsSm;
                display.hz = r.hz;
                pitchMisses = 0;
            }
            else if (++pitchMisses > 12)   // the string has died away
                display.valid = false;
        }
        display.muted = proc.tunerMute.load();
    }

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
        engravedGroup (g, { 100.0f, 282.0f, 88.0f, 86.0f }, "POWER");
        engravedGroup (g, { 196.0f, 282.0f, 144.0f, 86.0f }, "GAIN");
        engravedGroup (g, { 350.0f, 282.0f, 245.0f, 86.0f }, "EQUALISATION");
        engravedGroup (g, { 605.0f, 282.0f, 245.0f, 86.0f }, "POWER AMP");
        g.setFont (labelFont (10.0f));
        g.drawText ("ON", 144, 285, 40, 12, juce::Justification::centred);
        g.drawText ("CHANNEL", 197, 285, 60, 12, juce::Justification::centred);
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
        static const char* const namesPre[] = { "Suppressor", "Compressor", "Overdrive", "Phaser" };
        static const char* const namesPost[] = { "Equaliser", "Chorus", "Delay", "Reverb" };
        const auto* pedalNames = view == pedals ? namesPre : namesPost;
        const int seedBase = view == pedals ? 0xe00 : 0xf00;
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
            dryBrush (g, box, seedBase + i, 1.2f, 0.05f + 0.04f * (float) i);
            dryBrush (g, box.withHeight (14.0f), seedBase + 0x10 + i, 3.0f);
            dryBrush (g, box.withWidth (12.0f), seedBase + 0x20 + i, 2.5f, 1.5f);
            dryBrush (g, box.withLeft (box.getRight() - 12.0f), seedBase + 0x30 + i, 2.5f, 1.5f);
            g.restoreState();
            g.setColour (juce::Colour (0xff6a6c70));
            g.drawRoundedRectangle (box, 10.0f, 1.2f);

            art::Lettering name;
            name.build (pedalNames[i], gothicFont (40.0f), box.withHeight (40.0f).reduced (22.0f, 6.0f));
            name.drawSilver (g, seedBase + 0x40 + i, 0.6f);

            g.setColour (juce::Colour (0xff6a6c70).withAlpha (0.6f));   // rule above the footswitch
            g.fillRect (box.getX() + 16.0f, box.getBottom() - 86.0f, box.getWidth() - 32.0f, 1.0f);
        }

        if (view == pedals2)   // graphic equaliser legends
        {
            static const char* const bandNames[] = { "62", "125", "250", "500", "1K", "2K", "4K", "8K", "16K", "LVL" };
            const float x0 = (float) pedalX (0) + 8.0f;
            g.setFont (labelFont (7.0f));
            g.setColour (panelText);
            for (int i = 0; i < 10; ++i)
                g.drawText (bandNames[i], juce::Rectangle<float> (x0 + (float) (i * eqFaderW) - 4.0f, (float) (eqFaderY + eqFaderH) + 3.0f,
                                                                (float) eqFaderW + 8.0f, 9.0f), juce::Justification::centred);
            g.setColour (panelText.withAlpha (0.6f));
            g.drawText ("+12", juce::Rectangle<float> (x0, (float) eqFaderY - 12.0f, 30.0f, 9.0f), juce::Justification::centredLeft);
            g.drawText ("dB", juce::Rectangle<float> (x0 + 150.0f, (float) eqFaderY - 12.0f, 30.0f, 9.0f), juce::Justification::centredRight);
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

    if (view == pedals || view == pedals2)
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
        const juce::Rectangle<float> lamp (153.0f, 315.0f, 22.0f, 22.0f);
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
    g.setColour (juce::Colour (0xff3a3b3d));
    g.fillRect (60, 495, 880, 1);   // between the two rows
    drawMeters (g);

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

// Status LEDs and the gain-reduction meters of the suppressor and compressor.
void AmpPanel::drawPedalLights (juce::Graphics& g) const
{
    static const char* const preIds[] = { "gateOn", "compOn", "punish", "phaserOn" };
    static const char* const postIds[] = { "eqOn", "chorusOn", "delayOn", "reverbOn" };
    const auto* onIds = view == pedals ? preIds : postIds;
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

    if (view == pedals)
    {
        drawReductionMeter (g, 0, audioRunning ? proc.gateReduction.load() : 1.0f);
        drawReductionMeter (g, 1, audioRunning ? proc.compReduction.load() : 1.0f);
    }
}

// Gain reduction filling from the right: 0 to -60 dB for the suppressor, 0 to -24 dB for the compressor.
void AmpPanel::drawReductionMeter (juce::Graphics& g, int pedal, float gain) const
{
    const float range = pedal == 0 ? 60.0f : 24.0f;
    const juce::Rectangle<float> meter ((float) pedalX (pedal) + 38.0f, 280.0f, 120.0f, 5.0f);
    const float db = juce::Decibels::gainToDecibels (gain, -range);
    g.setColour (juce::Colour (0xff050505));
    g.fillRect (meter);
    g.setColour (blood);
    g.fillRect (meter.withLeft (meter.getRight() - meter.getWidth() * juce::jlimit (0.0f, 1.0f, -db / range)));
    g.setColour (juce::Colour (0xff6a6c70));
    g.drawRect (meter.expanded (1.0f), 1.0f);
    g.setFont (labelFont (8.0f));
    g.setColour (panelText.withAlpha (0.7f));
    g.drawText ("REDUCTION", meter.translated (0.0f, -12.0f).withHeight (10.0f), juce::Justification::centred);
}

// Input and output level, -48 dB to +3 dB in 1.5 dB lamps; the last two are the clip lamps.
void AmpPanel::drawMeters (juce::Graphics& g) const
{
    g.setFont (labelFont (10.0f));
    g.setColour (panelText);
    g.drawText ("TRANSPOSE", 180, 502, 72, 24, juce::Justification::centredRight);
    g.drawText ("IN", 334, 502, 22, 24, juce::Justification::centredRight);
    g.drawText ("OUT", 638, 502, 30, 24, juce::Justification::centredRight);

    const int lamps = 34;
    for (int m = 0; m < 2; ++m)
    {
        const auto area = m == 0 ? meterInArea : meterOutArea;
        const float db = juce::Decibels::gainToDecibels (m == 0 ? meterIn : meterOut, -100.0f);
        const bool clipped = (m == 0 ? clipIn : clipOut) > 0;
        const float w = area.getWidth() / (float) lamps;
        for (int i = 0; i < lamps; ++i)
        {
            const float lampDb = -48.0f + 1.5f * (float) i;
            const bool isClip = lampDb >= 0.0f;
            const bool lit = isClip ? clipped : db >= lampDb;
            const auto colour = isClip ? juce::Colour (0xffff3020) : lampDb >= -12.0f ? ember : juce::Colour (0xffa9acb2);
            g.setColour (lit ? colour : juce::Colour (0xff1c1c1e));
            g.fillRect (area.getX() + (float) i * w, area.getY(), w - 1.5f, area.getHeight());
        }
    }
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
        setResizeLimits (700, 700 * AmpPanel::designH / AmpPanel::designW, juce::jmax (2000, maxFillW),
                         juce::jmax (2000, maxFillW) * AmpPanel::designH / AmpPanel::designW);
    else
        setResizeLimits (700, 700 * AmpPanel::designH / AmpPanel::designW, 16000, 16000);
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
