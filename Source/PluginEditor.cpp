// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio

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
const juce::Rectangle<int> cabWindow { 85, 76, 830, 150 };    // cabinet page: mics and response curves
const juce::Rectangle<int> cabPlate { 85, 238, 830, 146 };
constexpr int cabGroupX[] = { 95, 621 }, cabGroupW = 284;     // the engraved boxes of cabinets A and B
const juce::Rectangle<int> barArea { 40, 430, 920, 112 };
constexpr float meterRight = 896.0f;   // the level meters run from the last button on their left to here; CAL follows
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

bool isPlateView (int view) { return view <= 2; }   // front, rear and cabinet pages carry brushed plates

// Response of a biquad section at angular frequency w (radians a sample).
std::complex<double> biquadAt (double b0, double b1, double b2, double a1, double a2, double w)
{
    const auto z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
    return (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
}


// Chromatic tuner shown over the amp face.
struct TunerDisplay final : juce::Component
{
    // The two controls in its corners are real buttons, so they can be reached with the keyboard and by a screen reader.
    struct Chip final : juce::Button
    {
        Chip (const juce::String& title, const char* id) : juce::Button (title)
        {
            setComponentID (id);
            setTitle (title);   // what a screen reader calls it; the lettering on it says how things stand
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (getToggleState() ? blood.withAlpha (down ? 0.5f : 0.35f) : juce::Colour (down ? 0xff202022 : 0xff141414));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (hasKeyboardFocus (false) ? juce::Colours::white : juce::Colour (over ? 0xff85878b : 0xff55575b));
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
            g.setColour (panelText);
            g.setFont (labelFont (10.0f));
            g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred);
        }

        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override   { repaint(); }
    };

    std::function<void()> onClose, onToggleMute;
    bool valid = false;
    int note = 0;
    float cents = 0.0f, hz = 0.0f;
    Chip muteButton { "Mute output while tuning", "tunerMute" }, closeButton { "Close tuner", "tunerClose" };

    TunerDisplay()
    {
        setComponentID ("tuner");
        setTitle ("Tuner");
        setFocusContainerType (FocusContainerType::focusContainer);
        muteButton.onClick = [this] { if (onToggleMute) onToggleMute(); };
        closeButton.onClick = [this] { if (onClose) onClose(); };
        closeButton.setButtonText ("CLOSE");
        addAndMakeVisible (muteButton);
        addAndMakeVisible (closeButton);
        setMuted (true);
        announce();
    }

    void resized() override
    {
        muteButton.setBounds (16, 14, 150, 22);
        closeButton.setBounds (getWidth() - 96, 14, 80, 22);
    }

    // To a screen reader: a group named "Tuner" that holds the two buttons and is described by the current reading.
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }

    void setMuted (bool muted)
    {
        muteButton.setToggleState (muted, juce::dontSendNotification);
        muteButton.setButtonText (muted ? "OUTPUT MUTED" : "OUTPUT LIVE");
    }

    bool inTune() const { return valid && std::abs (cents) < 3.0f; }
    static const char* noteName (int midiNote)
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[((midiNote % 12) + 12) % 12];
    }

    // What the display shows, in words: empty while no string is sounding.
    juce::String reading() const
    {
        if (! valid)
            return {};
        const int off = juce::roundToInt (cents);
        return juce::String (noteName (note)) + juce::String (note / 12 - 1) + ", "
               + (inTune() ? juce::String ("in tune") : juce::String (std::abs (off)) + (off > 0 ? " cents sharp" : " cents flat"));
    }

    // Keeps the description a screen reader gets in step with the display.
    void announce()
    {
        const auto text = valid ? reading() : juce::String ("Play a string");
        if (text != getDescription())
            setDescription (text);
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff050506));   // solid: the logo and plate must not show through
        g.fillRoundedRectangle (b, 7.0f);
        g.setColour (juce::Colour (0xff3a3b3d));
        g.drawRoundedRectangle (b.reduced (3.0f), 5.0f, 1.0f);

        const float cx = b.getCentreX();
        const bool inTune = this->inTune();
        const auto lit = inTune ? juce::Colours::white : blood;

        // Note name, with its octave
        g.setFont (labelFont (120.0f));
        g.setColour (valid ? lit : juce::Colour (0xff2a2a2c));
        const juce::String name = valid ? noteName (note) : "-";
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

// A text built into the plug-in (the license and credits: see juce_add_binary_data in CMakeLists.txt), by its file's name.
juce::String embeddedText (const char* fileName)
{
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (juce::String (BinaryData::originalFilenames[i]) == fileName)
        {
            int size = 0;
            if (const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
                return juce::String::fromUTF8 (data, size).replace ("\r\n", "\n");   // the typeface's license comes with DOS line ends
        }
    jassertfalse;
    return {};
}

// Markdown as plain reading text: headings lose their marks (the top two levels go to capitals), code marks go.
juce::String plainFromMarkdown (const juce::String& markdown)
{
    juce::StringArray lines;
    lines.addLines (markdown);
    for (auto& line : lines)
    {
        if (line.startsWithChar ('#'))
        {
            const int level = line.initialSectionContainingOnly ("#").length();
            line = line.substring (level).trim();
            if (level <= 2)
                line = line.toUpperCase();
        }
        line = line.removeCharacters ("`");
    }
    return lines.joinIntoString ("\n");
}

const char* const copyrightLine = "Copyright (C) 2026 " JucePlugin_Manufacturer;

struct InfoButton final : juce::Button
{
    InfoButton() : juce::Button ("About") {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto b = getLocalBounds().toFloat().withSizeKeepingCentre (15.0f, 15.0f);
        g.setColour (juce::Colours::white.withAlpha (down ? 1.0f : over ? 0.85f : 0.5f));
        g.drawEllipse (b, 1.4f);
        g.fillEllipse (b.getCentreX() - 1.1f, b.getY() + 3.0f, 2.2f, 2.2f);   // an i: its dot
        g.fillRect (b.getCentreX() - 0.9f, b.getY() + 6.4f, 1.8f, 5.4f);      // and its stem
    }
};

// Version, copyright, the license and the credits, shown over the whole amp. The license notice is the
// one the GNU licenses ask an interactive program to show: copyright, no warranty, and how to read the terms.
struct AboutBox final : juce::Component
{
    enum Page { about, license, credits };
    std::function<void()> onClose;
    Page page = about;

    explicit AboutBox (const juce::String& formatName)
        : versionLine ("VERSION " JucePlugin_VersionString + (formatName.isNotEmpty() ? "   " + formatName : juce::String())),
          link (juce::String (JucePlugin_ManufacturerWebsite).fromFirstOccurrenceOf ("://", false, false),
                juce::URL (JucePlugin_ManufacturerWebsite))
    {
        setComponentID ("aboutBox");
        const char* ids[] = { "aboutLicense", "aboutCredits", "aboutClose" };
        const char* names[] = { "LICENSE", "CREDITS", "CLOSE" };
        for (size_t i = 0; i < 3; ++i)
        {
            buttons[i].setComponentID (ids[i]);
            buttons[i].setButtonText (names[i]);
            addAndMakeVisible (buttons[i]);
        }
        buttons[0].onClick = [this] { show (page == license ? about : license); };
        buttons[1].onClick = [this] { show (page == credits ? about : credits); };
        buttons[2].onClick = [this] { if (onClose) onClose(); };

        link.setComponentID ("aboutSource");
        link.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::underlined)), false, juce::Justification::centredLeft);
        link.setColour (juce::HyperlinkButton::textColourId, juce::Colours::white);
        addChildComponent (link);

        viewer.setComponentID ("aboutViewer");
        viewer.setMultiLine (true, true);
        viewer.setReadOnly (true);
        viewer.setCaretVisible (false);
        viewer.setScrollbarsShown (true);
        viewer.setIndents (10, 8);
        viewer.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::plain)));
        viewer.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0a0a0a));
        viewer.setColour (juce::TextEditor::textColourId, panelText);
        viewer.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3b3d));
        viewer.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff3a3b3d));
        viewer.setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff5a5c60));
        viewer.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
        addChildComponent (viewer);
        show (about);
    }

    void show (Page p)
    {
        page = p;
        if (p != about && loaded != p)   // the texts are long: each is laid out when it is first asked for
        {
            viewer.setText (AmpPanel::legalText (p), false);
            viewer.setCaretPosition (0);
            loaded = p;
        }
        viewer.setVisible (p != about);
        link.setVisible (p == about && link.getURL().isWellFormed());
        buttons[0].setToggleState (p == license, juce::dontSendNotification);
        buttons[1].setToggleState (p == credits, juce::dontSendNotification);
        repaint();
    }

    static juce::Rectangle<int> plate() { return { 190, 58, 620, 444 }; }
    static constexpr int textX = 230, textW = 540, bodyY = 190;

    juce::TextLayout bodyLayout() const
    {
        juce::AttributedString text;
        text.setLineSpacing (2.0f);
        text.append (juce::String (copyrightLine) + "\n\n", juce::Font (juce::FontOptions (13.5f)), juce::Colours::white);
        text.append ("Leviathan is free software: you can redistribute it and/or modify it under the terms of the GNU Affero "
                     "General Public License as published by the Free Software Foundation, either version 3 of the License, "
                     "or (at your option) any later version.\n\n",
                     juce::Font (juce::FontOptions (13.0f)), panelText);
        text.append ("Leviathan is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the "
                     "implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.",
                     juce::Font (juce::FontOptions (13.0f)), panelText);
        juce::TextLayout layout;
        layout.createLayout (text, (float) textW);
        return layout;
    }

    void resized() override
    {
        const auto p = plate();
        const int y = p.getBottom() - 44;
        buttons[0].setBounds (textX, y, 84, 24);
        buttons[1].setBounds (textX + 90, y, 84, 24);
        buttons[2].setBounds (textX + textW - 84, y, 84, 24);
        viewer.setBounds (p.getX() + 24, p.getY() + 40, p.getWidth() - 48, p.getHeight() - 100);
        const int sourceY = bodyY + juce::roundToInt (bodyLayout().getHeight()) + 12;
        link.setBounds (textX + 88, sourceY, textW - 88, 20);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! plate().contains (e.getPosition()) && ! plate().contains (e.getMouseDownPosition()) && onClose)
            onClose();   // a click beside the box puts it away
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.82f));
        const auto p = plate();
        g.setColour (juce::Colour (0xff050506));
        g.fillRoundedRectangle (p.toFloat(), 7.0f);
        g.setColour (juce::Colour (0xff3a3b3d));
        g.drawRoundedRectangle (p.toFloat().reduced (3.0f), 5.0f, 1.0f);

        if (page != about)
        {
            g.setFont (labelFont (12.0f));
            g.setColour (panelText);
            g.drawText (page == license ? "GNU AFFERO GENERAL PUBLIC LICENSE, VERSION 3" : "CREDITS AND THIRD-PARTY LICENSES",
                        p.withHeight (40).translated (0, 2), juce::Justification::centred);
            return;
        }

        g.setFont (gothicFont (62.0f));
        g.setColour (silver);
        g.drawText ("Leviathan", p.withHeight (72).translated (0, 16), juce::Justification::centred);
        g.setFont (labelFont (11.0f));
        g.setColour (panelText.withAlpha (0.7f));
        g.drawText (versionLine, p.withHeight (16).translated (0, 94), juce::Justification::centred);
        g.setColour (juce::Colour (0xff3a3b3d));
        g.fillRect (textX, p.getY() + 120, textW, 1);

        const auto body = bodyLayout();
        body.draw (g, { (float) textX, (float) bodyY, (float) textW, body.getHeight() });

        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.setColour (panelText);
        g.drawText ("Source code:", link.getBounds().withX (textX).withRight (link.getX()), juce::Justification::centredLeft);

        juce::AttributedString small;
        small.setLineSpacing (1.5f);
        small.append (juce::String (juce::CharPointer_UTF8 ("Built with JUCE. VST\xc2\xae is a registered trademark of Steinberg Media Technologies GmbH. "
                                                           "Other product names are trademarks of their owners. CREDITS lists everything "
                                                           "inside Leviathan and the terms each part is under.")),
                      juce::Font (juce::FontOptions (11.0f)), panelText.withAlpha (0.65f));
        juce::TextLayout smallLayout;
        smallLayout.createLayout (small, (float) textW);
        smallLayout.draw (g, { (float) textX, (float) link.getBottom() + 12.0f, (float) textW, smallLayout.getHeight() });
    }

    const juce::String versionLine;
    juce::HyperlinkButton link;
    juce::TextEditor viewer;
    std::array<juce::TextButton, 3> buttons;
    Page loaded = about;
};
}

//==============================================================================
TempoBox::TempoBox()
{
    setEditable (false, true, false);   // double-click to type
    setFont (labelFont (12.0f));
    setJustificationType (juce::Justification::centred);
    setColour (juce::Label::textWhenEditingColourId, juce::Colours::white);
    setColour (juce::Label::backgroundWhenEditingColourId, juce::Colour (0xff101010));
    setColour (juce::Label::outlineWhenEditingColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff5a5c60));
    setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setText (format (shown), juce::dontSendNotification);
    onTextChange = [this]
    {
        const float typed = getText().retainCharacters ("0123456789.").getFloatValue();
        setText (format (shown), juce::dontSendNotification);
        if (typed > 0.0f && onTempo)
            onTempo (typed);
    };
}

juce::String TempoBox::format (float bpm)
{
    const float tenths = std::round (bpm * 10.0f) / 10.0f;
    return juce::String (tenths, std::abs (tenths - std::round (tenths)) < 0.05f ? 0 : 1);
}

void TempoBox::show (float bpm)
{
    if (std::abs (bpm - shown) < 0.005f)
        return;
    shown = bpm;
    if (! isBeingEdited())
        setText (format (bpm), juce::dontSendNotification);
}

void TempoBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (hasKeyboardFocus (false) && isEnabled() ? juce::Colours::white.withAlpha (0.85f)   // shows where the keys go
                                                         : findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    if (! isBeingEdited())
    {
        g.setColour (findColour (juce::ComboBox::textColourId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        g.setFont (getFont());
        g.drawText (getText(), getLocalBounds(), juce::Justification::centred);
    }
}

void TempoBox::mouseDown (const juce::MouseEvent& e)
{
    dragFrom = shown;
    juce::Label::mouseDown (e);
}

void TempoBox::mouseDrag (const juce::MouseEvent& e)
{
    if (isEnabled() && ! isBeingEdited() && onTempo && std::abs (e.getDistanceFromDragStartY()) > 2)
        onTempo (std::round (dragFrom - 0.25f * (float) e.getDistanceFromDragStartY()));   // four pixels a beat a minute
}

void TempoBox::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (isEnabled() && ! isBeingEdited() && onTempo && ! juce::approximatelyEqual (wheel.deltaY, 0.0f))
        onTempo (std::round (shown) + (wheel.deltaY > 0.0f ? 1.0f : -1.0f));
}

// A label that opens on a double click takes the keyboard focus but does nothing with it: tabbed to, the tempo
// could not be set at all without a mouse.
bool TempoBox::keyPressed (const juce::KeyPress& key)
{
    if (! isEnabled() || isBeingEdited())
        return false;
    if (key == juce::KeyPress::returnKey)
    {
        showEditor();
        return true;
    }
    const bool up = key == juce::KeyPress::upKey, down = key == juce::KeyPress::downKey;
    if ((up || down) && onTempo)
    {
        onTempo (std::round (shown) + (up ? 1.0f : -1.0f));
        return true;
    }
    return false;
}

void TempoBox::focusGained (FocusChangeType cause)
{
    juce::Label::focusGained (cause);
    repaint();
}

void TempoBox::focusLost (FocusChangeType)
{
    repaint();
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
    setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff6a6c70));
}

void LeviathanLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                      float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (1.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool numbered = w >= 60, onMetal = slider.getProperties().contains ("metal");
    if (! slider.isEnabled())
        g.beginTransparencyLayer (0.3f);   // a control that does nothing just now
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
    if (! slider.isEnabled())
        g.endTransparencyLayer();
}

// Buttons are lettered like the panel legends, small enough for the page tabs.
juce::Font LeviathanLook::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return labelFont (juce::jmin (11.0f, (float) buttonHeight * 0.52f));
}

// The stock button keeps wide margins for its rounded ends, which cuts short the lettering of the narrow page tabs.
void LeviathanLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                  .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (2, 1), juce::Justification::centred, 1, 0.85f);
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
//==============================================================================
// What each control's tooltip says under its name and present setting. `heading` stands in for the name where
// the control is not a parameter, or where the parameter's name would not be recognised from the panel.
struct TipText { const char* id; const char* heading; const char* text; };

const std::vector<TipText>& tipTexts()
{
    static const std::vector<TipText> t {
        // Amp front
        { "gain", "", "How hard the preamp is driven. Clean only breaks up near the top; Lead saturates early." },
        { "bass", "", "Low end, a shelf around 120 Hz." },
        { "mid", "", "Mid-range around 650 Hz. Down for a scooped sound, up to cut through." },
        { "treble", "", "Top end, a shelf above 3 kHz." },
        { "master", "", "Level into the power amp. Higher pushes the power tubes into compression and break-up." },
        { "presence", "", "Brightness added in the power amp, above 3.4 kHz." },
        { "depth", "", "Low thump added in the power amp, around 85 Hz." },
        { "bypass", "Standby", "On standby the guitar passes through untouched. The tuner still works." },
        { "channel0", "", "Clean: two gentle stages, full lows and an open top." },
        { "channel1", "", "Crunch: three stages, for break-up and classic rhythm sounds." },
        { "channel2", "", "Lead: all four stages cascaded, for high gain." },
        // Rear
        { "mod", "", "A modded preamp: looser lows, a darker top and an extra clipping stage on Crunch and Lead." },
        { "tube", "", "6L6: round and slightly scooped. EL34: breaks up earlier, with a mid push. KT88: the most headroom, big lows, extended top." },
        { "bias", "", "Power tube bias. Colder (lower) adds crossover grit; hotter (higher) is smoother and fuller." },
        { "sag", "", "How far the power supply dips on hard hits. More feels spongier and more compressed." },
        { "feedback", "", "Negative feedback around the power amp. More is tighter and cleaner, and gives PRESENCE and DEPTH more range." },
        { "snarl", "", "Upper-mid bite around 1.6 kHz, pushed into the preamp stages." },
        // Cabinets
        { "cabA", "", "The speaker cabinet. User IR plays the impulse response loaded below." },
        { "cabB", "", "The second cabinet, blended in with MIX. User IR plays the impulse response loaded below." },
        { "micA", "", "Dynamic: the classic close mic. Ribbon: fuller lows, smooth top. Condenser: extended lows and highs." },
        { "micB", "", "Dynamic: the classic close mic. Ribbon: fuller lows, smooth top. Condenser: extended lows and highs." },
        { "micPosA", "", "Where the mic points: 0 % is the dust cap, the brightest spot; 100 % is the edge of the cone, darker and fuller." },
        { "micPosB", "", "Where the mic points: 0 % is the dust cap, the brightest spot; 100 % is the edge of the cone, darker and fuller." },
        { "micDistA", "", "How far the mic stands from the grille. Close has the most bass; further back is leaner and takes in some room." },
        { "micDistB", "", "How far the mic stands from the grille. Close has the most bass; further back is leaner and takes in some room." },
        { "resA", "", "The thump of the cabinet around 110 Hz, cut or boosted." },
        { "resB", "", "The thump of the cabinet around 110 Hz, cut or boosted." },
        { "loadIRA", "Impulse response A", "Loads a WAV, AIFF or FLAC impulse response into cabinet A. Its microphone is part of the recording, so the mic controls rest." },
        { "loadIRB", "Impulse response B", "Loads a WAV, AIFF or FLAC impulse response into cabinet B. Its microphone is part of the recording, so the mic controls rest." },
        { "cabMix", "", "Blend of the two cabinets: 0 % is all A, 100 % all B." },
        { "cabLoCut", "", "Removes rumble below this frequency, after the cabinets, at 24 dB an octave. Off at its lowest." },
        { "cabHiCut", "", "Removes fizz above this frequency, after the cabinets, at 24 dB an octave. Off at its highest." },
        { "amplitude", "Cabinet Level", "Output level of the cabinet section. The factory presets use it to come up equally loud." },
        { "cabPhaseB", "", "Flips the polarity of cabinet B. Try it when a blend of two cabinets sounds thin." },
        { "irBypass", "", "Switches the cabinet section off, for a cabinet simulator of your own or a real cabinet." },
        // Pedals in front of the amp
        { "gate", "", "The level under which the guitar is turned down. Raise it until the noise between notes stops. Off at its lowest." },
        { "gateDecay", "", "How quickly the suppressor closes once a note has fallen under the threshold." },
        { "gateMode", "", "Gate shuts completely. Suppress turns the guitar down gradually, so quiet playing fades instead of being cut off." },
        { "gateOn", "", "Noise suppressor on or off." },
        { "compSustain", "", "How much is compressed. More evens out the picking and lets notes ring longer." },
        { "compAttack", "", "How quickly the compressor clamps down. Slower lets the pick attack through." },
        { "compLevel", "", "Output level of the compressor." },
        { "compBlend", "", "Mix of compressed and uncompressed guitar. Lower keeps more of the natural dynamics." },
        { "compOn", "", "Compressor on or off." },
        { "odDrive", "", "How much the pedal clips. Keep it low to tighten the amp rather than add gain." },
        { "odTone", "", "Brightness of the pedal." },
        { "odLevel", "", "Output level of the pedal: how hard it hits the amp." },
        { "odVoice", "", "Mid Hump: the classic mid boost that tightens the lows. Tight: cuts more low end. Chainsaw: Swedish death metal buzz. Rodent: harder, fuzzier clipping." },
        { "boost", "", "Adds 10 dB at the pedal's output, to hit the amp harder." },
        { "low", "", "Lets more low end through the pedal." },
        { "punish", "Overdrive", "Overdrive pedal on or off." },
        { "phaserRate", "", "Speed of the sweep." },
        { "phaserDepth", "", "Width of the sweep." },
        { "phaserFb", "", "Feeds the phaser back into itself, for a sharper, more vocal sweep." },
        { "phaserMix", "", "How much of the swept signal is mixed in. The notches are deepest at 100 %." },
        { "phaserStages", "", "4 Stage: two notches, the classic sound. 8 Stage: four notches, thicker." },
        { "phaserPos", "", "Pre Amp: the sweep is distorted along with the guitar. Post Cab: a cleaner sweep over the finished sound." },
        { "phaserOn", "", "Phaser on or off." },
        // Pedals after the amp
        { "eq0", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq1", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq2", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq3", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq4", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq5", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq6", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq7", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eq8", "", "Graphic equaliser band, after the power amp. Double-click to set it flat." },
        { "eqLevel", "", "Output level of the equaliser, to make up for what the bands add or take away." },
        { "eqOn", "", "Graphic equaliser on or off." },
        { "chorusRate", "", "Speed of the modulation." },
        { "chorusDepth", "", "How far the pitch of the chorus voices moves." },
        { "chorusMix", "", "Balance of the chorus voices against the dry sound." },
        { "chorusTone", "", "Brightness of the chorus voices." },
        { "chorusMode", "", "Classic: one voice a side. Tri: three voices a side, thicker and steadier." },
        { "chorusOn", "", "Chorus on or off." },
        { "delayTime", "", "Time between repeats. It rests while SYNC follows the tempo." },
        { "delayFb", "", "How much of each repeat feeds the next: how many repeats there are." },
        { "delayMix", "", "Level of the repeats." },
        { "delayTone", "", "Brightness of the repeats." },
        { "delaySync", "", "Free uses the TIME knob. The note values follow the tempo: the host's, or the TEMPO box below." },
        { "delayMode", "", "Digital: clean repeats. Tape: darker, saturating repeats with a slow wow. Ping Pong: repeats alternate left and right." },
        { "delayOn", "", "Delay on or off." },
        { "reverbMix", "", "Level of the reverb." },
        { "reverbDecay", "", "Length of the tail. Room runs from 0.2 to 1.5 seconds, Plate 0.5 to 5, Hall 0.8 to 8, Cathedral 2 to 20." },
        { "reverbPre", "", "A gap before the reverb starts, which keeps the attack of the notes clear." },
        { "reverbTone", "", "Brightness of the tail." },
        { "reverbType", "", "The space, from smallest to largest: Room, Plate, Hall, Cathedral." },
        { "reverbOn", "", "Reverb on or off." },
        // The bar
        { "presets", "Preset", "Factory presets by genre, then your own. Saving, deleting and the preset folder are at the end of the list." },
        { "view0", "AMP", "The front panel: channel, gain, tone and master." },
        { "view1", "REAR", "The rear panel: power tubes, bias, sag, feedback and snarl." },
        { "view2", "CAB", "Cabinets, microphones and impulse responses." },
        { "view3", "FX 1", "The pedals in front of the amp: suppressor, compressor, overdrive, phaser." },
        { "view4", "FX 2", "The pedals after the amp: equaliser, chorus, delay, reverb." },
        { "input", "", "Level of the guitar going into the amp. Your hardest strum should just reach the amber lamps of the IN meter; CAL sets that for you." },
        { "output", "", "Level leaving the plug-in. It does not change the tone." },
        { "routing", "", "Mono: one amp, the same on both sides. Stereo: the left and right inputs each get an amp of their own. Wide: one amp, spread into stereo." },
        { "os", "", "Oversampling of the amp and the overdrive. Higher removes more aliasing and uses more processor." },
        { "punch", "", "Adds weight at 105 Hz and attack at 2.4 kHz, after the amp." },
        { "poweramp", "", "Off leaves the preamp and tone controls only: MASTER, PRESENCE, DEPTH, the tubes, BIAS, SAG and FEEDBACK then do nothing." },
        { "save", "Save preset", "Saves the current settings as a preset of your own." },
        { "tuner", "Tuner", "Chromatic tuner. The output is muted while it is open, unless you switch that off in its corner." },
        { "transpose", "", "Shifts the guitar by semitones, to try another tuning without retuning." },
        { "tempo", "Tempo", "Sets the synced delay and the click. Drag it, roll the wheel over it, or double-click to type. From the keyboard: arrow keys, or Return to type." },
        { "tap", "Tap tempo", "Tap in time to set the tempo." },
        { "click", "Click", "A metronome at this tempo, for playing along in the standalone app." },
        { "cal", "Calibrate input", "Click, then strum as hard as you play for three seconds. INPUT is set so your peaks reach -12 dB, the level the amp and the presets are voiced for." },
        { "about", "About Leviathan", "Version, copyright, the license, and credits for the software Leviathan is built with." } };
    return t;
}

const char* const inMeterTip = "Input level\nThe guitar as it reaches the amp, after INPUT. The lamps turn amber at -12 dB, where "
                               "your hardest strum should land; the last two show clipping.";
const char* const outMeterTip = "Output level\nWhat leaves the plug-in, after OUTPUT. If the last two lamps light, the output "
                                "clipped: turn OUTPUT down.";

// A tooltip as laid out on screen: the first line stands out as its heading.
juce::TextLayout tipLayout (const juce::String& tip)
{
    const auto heading = tip.upToFirstOccurrenceOf ("\n", false, false);
    const auto body = tip.fromFirstOccurrenceOf ("\n", false, false);
    juce::AttributedString text;
    text.setJustification (juce::Justification::topLeft);
    text.append (heading, juce::Font (juce::FontOptions (13.0f, juce::Font::bold)), juce::Colours::white);
    if (body.isNotEmpty())
        text.append ("\n" + body, juce::Font (juce::FontOptions (12.5f)), juce::Colour (0xffb4b7bd));
    juce::TextLayout layout;
    layout.createLayout (text, 290.0f);
    return layout;
}

juce::Rectangle<int> LeviathanLook::getTooltipBounds (const juce::String& tip, juce::Point<int> at, juce::Rectangle<int> within)
{
    const auto layout = tipLayout (tip);
    const int w = (int) std::ceil (layout.getWidth()) + 18, h = (int) std::ceil (layout.getHeight()) + 12;
    return juce::Rectangle<int> (at.x > within.getCentreX() ? at.x - (w + 12) : at.x + 24,
                                 at.y > within.getCentreY() ? at.y - (h + 6) : at.y + 6, w, h)
        .constrainedWithin (within);
}

void LeviathanLook::drawTooltip (juce::Graphics& g, const juce::String& tip, int width, int height)
{
    g.fillAll (juce::Colour (0xff0c0c0d));
    g.setColour (juce::Colour (0xff6a6c70));
    g.drawRect (0, 0, width, height, 1);
    tipLayout (tip).draw (g, juce::Rectangle<float> (9.0f, 6.0f, (float) width - 18.0f, (float) height - 12.0f));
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

    infoButton = std::make_unique<InfoButton>();
    infoButton->setComponentID ("about");
    infoButton->setBounds (10, 6, 26, 24);
    infoButton->onClick = [this] { showAbout (0); };
    addAndMakeVisible (*infoButton);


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
        b.setComponentID ("channel" + juce::String (i));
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

    // --- Rear panel: the power section
    addSwitch ("mod", "MOD", back, 112, 300);
    addCombo ("tube", back, 372, 310, 100);
    labelled.push_back ({ combos.getLast(), "POWER TUBES", back, false });
    addKnob ("bias", "BIAS", back, 517, 296, 56);
    addKnob ("sag", "SAG", back, 612, 296, 56);
    addKnob ("feedback", "FEEDBACK", back, 707, 296, 56);
    addKnob ("snarl", "SNARL", back, 802, 296, 56);

    // --- Cabinet page: per cabinet its model, an impulse response of your own, the mic and where it stands
    for (int slot = 0; slot < 2; ++slot)
    {
        const bool a = slot == 0;
        const int x0 = cabGroupX[slot];
        addCombo (a ? "cabA" : "cabB", cab, x0 + 8, 264, 148);
        labelled.push_back ({ combos.getLast(), "MODEL", cab, false });
        auto& micBox = addCombo (a ? "micA" : "micB", cab, x0 + 164, 264, 112);
        labelled.push_back ({ &micBox, "MICROPHONE", cab, false });

        auto& b = irButtons[(size_t) slot];
        b.setComponentID (a ? "loadIRA" : "loadIRB");
        b.setBounds (x0 + 8, 330, 104, 20);
        b.onClick = [this, slot] { chooseIR (slot); };
        addChildComponent (b);
        labelled.push_back ({ &b, "IMPULSE RESPONSE", cab, false });

        auto& position = addKnob (a ? "micPosA" : "micPosB", "POSITION", cab, x0 + 124, 320, 40);
        auto& distance = addKnob (a ? "micDistA" : "micDistB", "DISTANCE", cab, x0 + 180, 320, 40);
        addKnob (a ? "resA" : "resB", "RES", cab, x0 + 234, 320, 40);
        micControls[(size_t) slot] = { &micBox, &position, &distance };
    }
    addKnob ("cabMix", "MIX", cab, 400, 262, 40);
    addKnob ("cabLoCut", "LOW CUT", cab, 456, 262, 40);
    addKnob ("cabHiCut", "HIGH CUT", cab, 512, 262, 40);
    addKnob ("amplitude", "LEVEL", cab, 568, 262, 40);
    addSwitch ("cabPhaseB", "PHASE B", cab, 435, 322);
    addSwitch ("irBypass", "IR BYPASS", cab, 535, 322);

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
    delayTimeKnob = &addKnob ("delayTime", "TIME", pedals2, px + 34, 146, 44);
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
    presetBox.setComponentID ("presets");
    addAndMakeVisible (presetBox);

    static const char* const viewNames[numViews] = { "AMP", "REAR", "CAB", "FX 1", "FX 2" };
    for (int i = 0; i < numViews; ++i)
    {
        auto& b = viewButtons[(size_t) i];
        b.setButtonText (viewNames[i]);
        b.setComponentID ("view" + juce::String (i));
        b.setBounds (215 + i * 30, 452, 29, 26);
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < numViews - 1 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] { setView ((View) i); };
        addAndMakeVisible (b);
    }

    addKnob ("input", "INPUT", always, 368, 449, 42);
    addKnob ("output", "OUTPUT", always, 606, 449, 42);
    addCombo ("routing", always, 668, 452, 92);
    addCombo ("os", always, 768, 452, 62);
    addSwitch ("punch", "PUNCH", always, 848, 449);
    addSwitch ("poweramp", "POWER AMP", always, 906, 449);

    // Second row: preset saving, tuner, transpose, tempo (the meters are painted beside them)
    saveButton.setComponentID ("save");
    saveButton.setButtonText ("SAVE");
    saveButton.setBounds (56, 502, 46, 24);
    saveButton.onClick = [this] { promptSavePreset(); };
    addAndMakeVisible (saveButton);

    tunerButton.setComponentID ("tuner");
    tunerButton.setButtonText ("TUNER");
    tunerButton.setBounds (106, 502, 54, 24);
    tunerButton.onClick = [this] { showTuner (! proc.tunerOn.load()); };
    addAndMakeVisible (tunerButton);

    addCombo ("transpose", always, 234, 501, 60);

    tempoBox.setComponentID ("tempo");
    tempoBox.setBounds (344, 502, 50, 24);
    tempoBox.onTempo = [this] (float bpm) { proc.setTempo (bpm); tempoBox.show (proc.getTempo()); };
    addAndMakeVisible (tempoBox);

    tapButton.setComponentID ("tap");
    tapButton.setButtonText ("TAP");
    tapButton.setBounds (398, 502, 38, 24);
    tapButton.setTriggeredOnMouseDown (true);   // the beat is where the finger lands
    tapButton.onClick = [this] { proc.tapTempo(); tempoBox.show (proc.getTempo()); };
    addAndMakeVisible (tapButton);

    // The metronome is for playing through the standalone app. A DAW has its own, and this one would end up
    // in the recording, so there the switch is left out.
    clickButton.setComponentID ("click");
    clickButton.setButtonText ("CLICK");
    clickButton.setBounds (440, 502, 46, 24);
    clickButton.setClickingTogglesState (true);
    clickButton.onClick = [this] { proc.clickOn = clickButton.getToggleState(); };
    clickButton.setToggleState (proc.clickOn.load(), juce::dontSendNotification);
    addChildComponent (clickButton);
    clickButton.setVisible (proc.clickAvailable());

    calButton.setComponentID ("cal");
    calButton.setButtonText ("CAL");
    calButton.setBounds (902, 502, 40, 24);
    calButton.onClick = [this] { toggleCalibration(); };
    addAndMakeVisible (calButton);

    addTips();

    // The About box goes over everything, so it is added last.
    const auto format = proc.wrapperType == juce::AudioProcessor::wrapperType_AudioUnit ? juce::String ("AUDIO UNIT")
                      : proc.wrapperType == juce::AudioProcessor::wrapperType_VST3 ? juce::String (juce::CharPointer_UTF8 ("VST\xc2\xae" "3"))
                      : proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone ? juce::String ("STANDALONE APP")
                      : juce::String();
    auto box = std::make_unique<AboutBox> (format);
    box->setBounds (getLocalBounds());
    box->onClose = [this] { showAbout (-1); };
    addChildComponent (*box);
    aboutBox = std::move (box);

    lastBlocks = proc.audioBlocks.load();   // nothing has played since the editor opened: the meters start at rest
    setView (front);
    startTimerHz (30);
}

AmpPanel::~AmpPanel()
{
    stopTimer();
    proc.tunerOn = false;   // or the output would stay muted with no tuner on screen
    proc.cancelInputCalibration();
    setLookAndFeel (nullptr);
}

// Every control with an entry in the table gets it as its tooltip (and as its help text for screen readers), and
// the heading it has there, or else its parameter's name, as its title: a knob, a list box and a footswitch carry
// no lettering of their own, so without a title a screen reader has nothing to call them by.
void AmpPanel::addTips()
{
    const auto& table = tipTexts();
    for (auto* child : getChildren())
        for (int i = 0; i < (int) table.size(); ++i)
            if (child->getComponentID() == table[(size_t) i].id)
            {
                tips[child] = i;
                if (auto* client = dynamic_cast<juce::SettableTooltipClient*> (child))
                    client->setTooltip (table[(size_t) i].text);

                const juce::String id (table[(size_t) i].id);
                juce::String title (table[(size_t) i].heading);
                if (auto* param = proc.apvts.getParameter (id.startsWith ("channel") ? "channel" : id))
                {
                    if (id.startsWith ("channel"))   // three buttons for one parameter
                        title = param->getName (64) + ": " + param->getAllValueStrings()[id.getTrailingIntValue()];
                    else if (title.isEmpty())
                        title = param->getName (64);
                }
                child->setTitle (title);
                break;
            }
}

juce::String AmpPanel::tipFor (const juce::Component& target) const
{
    if (&target == this)   // the meters are painted on the panel itself
    {
        const auto at = getMouseXYRelative().toFloat();
        for (int m = 0; m < 2; ++m)
            if (meterArea (m).expanded (34.0f, 3.0f).withTrimmedRight (34.0f).contains (at) && ! (m == 1 && (calTicks > 0 || calNoteTicks > 0)))
                return m == 0 ? inMeterTip : outMeterTip;
        return {};
    }

    for (auto* c = &target; c != nullptr && c != this; c = c->getParentComponent())   // a list box's text is a child of it
        if (const auto found = tips.find (c); found != tips.end())
        {
            const auto& entry = tipTexts()[(size_t) found->second];
            const juce::String id (entry.id);
            juce::String heading (entry.heading);

            if (auto* param = proc.apvts.getParameter (id.startsWith ("channel") ? "channel" : id))
                heading = (heading.isNotEmpty() ? heading : param->getName (64)) + ": " + param->getCurrentValueAsText();
            else if (id == "presets")
                heading << ": " << presetBox.getText();
            else if (id == "tempo")
                heading << ": " << TempoBox::format (proc.getTempo()) << (proc.tempoFromHost() ? " BPM, from the host" : " BPM");
            else if (id.startsWith ("loadIR"))
            {
                const int slot = id.endsWith ("B") ? 1 : 0;
                const auto file = proc.getUserIR (slot);
                if (proc.userIRFailed (slot))
                {
                    const bool there = file.existsAsFile();
                    const auto standIn = proc.apvts.getParameter ("cabA")->getAllValueStrings()[0];
                    return heading + (there ? ": unreadable" : ": missing") + "\n" + file.getFullPathName()
                           + (there ? " could not be read as an impulse response" : " was not found")
                           + ", so the " + standIn + " cabinet plays in its place. Click to choose "
                           + (there ? "another file." : "it again, or another file.");
                }
                heading << ": " << (file.existsAsFile() ? file.getFileName() : juce::String ("none loaded"));
            }
            return heading + "\n" + entry.text;
        }
    return {};
}

// How a calibration went, as shown beside the input meter.
juce::String AmpPanel::calibrationNote (LeviathanProcessor::Calibration outcome, bool audioRunning, const juce::String& inputNow)
{
    using C = LeviathanProcessor::Calibration;
    switch (outcome)
    {
        case C::done:       return "INPUT SET TO " + inputNow;
        case C::tooQuiet:   return "STILL TOO QUIET AT " + inputNow + ": TURN YOUR INTERFACE UP, THEN CAL AGAIN";
        case C::clipping:   return "CLIPPING ON THE WAY IN: TURN YOUR INTERFACE DOWN, THEN CAL AGAIN";   // no setting here can mend that
        case C::noSignal:   break;
    }
    return audioRunning ? "NO SIGNAL: INPUT LEFT AS IT WAS" : "NO AUDIO IS RUNNING: INPUT LEFT AS IT WAS";
}

// CAL: listens for three seconds, then sets INPUT from the loudest thing it heard. A second press calls it off.
void AmpPanel::toggleCalibration()
{
    calNote.clear();
    calNoteTicks = 0;
    if (calTicks > 0)
    {
        proc.cancelInputCalibration();
        calTicks = 0;
    }
    else
    {
        proc.beginInputCalibration();
        calTicks = 90;
    }
    calButton.setToggleState (calTicks > 0, juce::dontSendNotification);
    repaint();
}

juce::Slider& AmpPanel::addKnob (const char* id, const juce::String& label, View v, int x, int y, int size, bool below)
{
    auto* s = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox));
    s->setBounds (x, y, size, size);
    s->setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s->setPopupDisplayEnabled (true, false, this);   // the setting while dragging; a tooltip has it otherwise
    s->setComponentID (id);
    addChildComponent (s);
    if (isPlateView (v))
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
    s->setPopupDisplayEnabled (true, false, this);   // the setting while dragging; a tooltip has it otherwise
    s->setComponentID (id);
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

    // Programs keep the numbers they were released with, so newer presets sit at the end of the processor's list
    // whatever their genre. The menu gathers each genre under one heading, in the order the genres first appear.
    // Every factory preset is listed, also those a VST3 host has no program number for.
    const int numPresets = LeviathanProcessor::getNumFactoryPresets();
    juce::StringArray genres;
    for (int i = 0; i < numPresets; ++i)
        genres.addIfNotAlreadyThere (proc.getProgramGenre (i));
    for (const auto& genre : genres)
    {
        if (genre.isNotEmpty())
            presetBox.addSectionHeading (genre.toUpperCase());
        for (int i = 0; i < numPresets; ++i)
            if (proc.getProgramGenre (i) == genre)
                presetBox.addItem (LeviathanProcessor::getFactoryPresetName (i), i + 1);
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
    presetBox.setSelectedId (user >= 0 ? 1000 + user : proc.getCurrentFactoryPreset() + 1, juce::dontSendNotification);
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
        proc.loadFactoryPreset (id - 1);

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
    if (on && ! proc.tunerOn.load())
        proc.tuner.forget();   // nothing queued or gathered while it was last open is read again
    proc.tunerOn = on;
    tunerButton.setToggleState (on, juce::dontSendNotification);
    tunerDisplay->setVisible (on);
    if (on)
    {
        tunerDisplay->toFront (false);
        pitchMisses = 100;
        static_cast<TunerDisplay&> (*tunerDisplay).valid = false;   // no reading left over from the last time
    }
}

bool AmpPanel::tunerShown() const { return tunerDisplay->isVisible(); }

juce::String AmpPanel::tunerReading() const { return static_cast<const TunerDisplay&> (*tunerDisplay).reading(); }

void AmpPanel::showAbout (int page)
{
    auto& box = static_cast<AboutBox&> (*aboutBox);
    if (page >= 0)
    {
        box.show ((AboutBox::Page) juce::jmin (page, (int) AboutBox::credits));
        box.toFront (false);
    }
    box.setVisible (page >= 0);
}

int AmpPanel::aboutPage() const
{
    return aboutBox->isVisible() ? (int) static_cast<const AboutBox&> (*aboutBox).page : -1;
}

// Page 1: the license Leviathan is under. Page 2: what it is built with, then each of those licenses in full,
// under the file names the notes refer to them by.
juce::String AmpPanel::legalText (int page)
{
    if (page == AboutBox::license)
        return embeddedText ("LICENSE");
    if (page != AboutBox::credits)
        return {};

    static const char* const texts[][2] = { { "GPL-3.0.txt", "LICENSES/" },      { "VST3-SDK-BSD.txt", "LICENSES/" },
                                            { "Apache-2.0.txt", "LICENSES/" },   { "FLAC.txt", "LICENSES/" },
                                            { "Ogg-Vorbis.txt", "LICENSES/" },   { "zlib.txt", "LICENSES/" },
                                            { "libpng.txt", "LICENSES/" },       { "IJG-JPEG.txt", "LICENSES/" },
                                            { "HarfBuzz.txt", "LICENSES/" },     { "HarfBuzz-ucd.txt", "LICENSES/" },
                                            { "Unicode.txt", "LICENSES/" },      { "UnifrakturMaguntia-OFL.txt", "Resources/" } };
    auto text = plainFromMarkdown (embeddedText ("THIRD-PARTY-NOTICES.md")).trimEnd();
    const auto rule = juce::String::repeatedString ("_", 78);
    for (const auto& t : texts)
        text << "\n\n\n" << rule << "\n\n" << t[1] << t[0] << "\n\n" << embeddedText (t[0]).trimEnd();
    return text + "\n";
}

juce::ToggleButton& AmpPanel::addSwitch (const char* id, const juce::String& label, View v, int x, int y, bool below)
{
    auto* b = switches.add (new juce::ToggleButton());
    b->setBounds (x, y, 30, 40);
    b->setComponentID (id);
    addChildComponent (b);
    if (isPlateView (v))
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
    c->setComponentID (id);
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
    for (int i = 0; i < numViews; ++i)
        viewButtons[(size_t) i].setToggleState (i == (int) view, juce::dontSendNotification);
    refreshIRButtons();
    if (view == cab)
        updateCabGraph();
    repaint();
}

void AmpPanel::refreshIRButtons()
{
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto i = (size_t) slot;
        const auto file = proc.getUserIR (slot);
        auto& b = irButtons[i];
        irShown[i] = file;
        irFailed[i] = proc.userIRFailed (slot);

        // A session or preset names its impulse response by where the file was. If it is not there (another Mac,
        // a folder moved since) or cannot be read, the first cabinet plays in its place: the button says so
        // instead of going back to LOAD IR as if nothing had been chosen.
        if (irFailed[i])
        {
            b.setButtonText (file.existsAsFile() ? "UNREADABLE" : "MISSING");
            b.setColour (juce::TextButton::textColourOffId, ember);
        }
        else
        {
            b.setButtonText (file.existsAsFile() ? file.getFileNameWithoutExtension() : "LOAD IR");
            b.removeColour (juce::TextButton::textColourOffId);
        }
        b.setTitle (juce::String ("Impulse response ") + (slot == 0 ? "A" : "B")
                    + (! irFailed[i] ? "" : file.existsAsFile() ? ", file unreadable" : ", file missing"));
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

    // Meters: instant attack, about 20 dB a second release. The clip lamps go by the processor's own latches, which
    // hold an overload however short until it has been seen here, and then stay lit for a second and a half.
    const float in = audioRunning ? proc.inputLevel.load() : 0.0f, out = audioRunning ? proc.meterOut.load() : 0.0f;
    meterIn = juce::jmax (in, meterIn * 0.93f);
    meterOut = juce::jmax (out, meterOut * 0.93f);
    const bool inOver = proc.inputClipped.exchange (false), outOver = proc.outputClipped.exchange (false);
    clipIn = audioRunning && inOver ? 45 : juce::jmax (0, clipIn - 1);
    clipOut = audioRunning && outOver ? 45 : juce::jmax (0, clipOut - 1);

    // Calibration: three seconds of listening, then the outcome stays up for a moment where the output meter is.
    if (calTicks > 0 && --calTicks == 0)
    {
        const auto outcome = proc.finishInputCalibration();   // sets INPUT: first this, then the reading of it
        calNote = calibrationNote (outcome, audioRunning, proc.apvts.getParameter ("input")->getCurrentValueAsText());
        calNoteTicks = 105;
        calButton.setToggleState (false, juce::dontSendNotification);
    }
    else if (calNoteTicks > 0)
        --calNoteTicks;

    // Tempo: the host's when it has one (then the box only shows it), otherwise the player's own.
    const bool hostTempo = proc.tempoFromHost();
    tempoBox.setEnabled (! hostTempo);
    tapButton.setEnabled (! hostTempo);
    tempoBox.show (proc.getTempo());
    delayTimeKnob->setEnabled ((int) proc.apvts.getRawParameterValue ("delaySync")->load() == 0);
    if (const auto beats = proc.beats.load(); beats != beatsSeen)
    {
        beatsSeen = beats;
        beatFlash = 3;
    }
    else if (beatFlash > 0)
        --beatFlash;
    if (! proc.clickOn.load())
        beatFlash = 0;

    // A loaded impulse response has its microphone baked in, so that slot's mic controls rest.
    for (int slot = 0; slot < 2; ++slot)
    {
        for (auto* c : micControls[(size_t) slot])
            c->setEnabled (! proc.cabUsesFile (slot));
        if (proc.getUserIR (slot) != irShown[(size_t) slot]            // a session or preset brought its own file
            || proc.userIRFailed (slot) != irFailed[(size_t) slot])    // ...which turned out not to be there
            refreshIRButtons();
    }
    if (view == cab)
        updateCabGraph();

    if (proc.tunerOn.load() != tunerDisplay->isVisible())
        showTuner (proc.tunerOn.load());
    if (proc.tunerOn.load())
    {
        auto& display = static_cast<TunerDisplay&> (*tunerDisplay);
        lev::PitchResult r;
        if (! audioRunning)
            display.valid = false;   // the host has stopped sending audio: the last note is not a reading any more
        else if (proc.tuner.poll (r))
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
        display.setMuted (proc.tunerMute.load());
        display.announce();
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
// Works out the curves of the cabinet page. A cabinet's response is only recomputed when its model, mic or
// impulse response changes; mixing, filtering and polarity are applied to the stored responses.
void AmpPanel::updateCabGraph()
{
    auto& graph = cabGraph;
    const double fs = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const auto raw = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };

    for (int slot = 0; slot < 2; ++slot)
    {
        const auto i = (size_t) slot;
        const int index = (int) raw (slot == 0 ? "cabA" : "cabB");
        const bool fromFile = proc.cabUsesFile (slot);
        const auto mic = proc.micSetup (slot);
        const auto file = fromFile ? proc.getUserIR (slot) : juce::File();
        const int revision = fromFile ? proc.cabRevision (slot) : 0;   // a file changed on disk and loaded again keeps its name

        if (index == graph.index[i] && fromFile == graph.fromFile[i] && file == graph.file[i] && revision == graph.revision[i]
            && std::abs (fs - graph.sampleRate) < 0.5 && (fromFile || mic.matches (graph.mic[i])))
            continue;
        graph.index[i] = index;   graph.fromFile[i] = fromFile;   graph.file[i] = file;   graph.mic[i] = mic;
        graph.revision[i] = revision;

        // The impulse response as the convolver plays it: all of a loaded file (its first channel), less whatever
        // lies under -80 dB at either end.
        juce::AudioBuffer<float> ir;
        double rate = fs;
        const float* d = nullptr;
        int n = 0;
        if (fromFile && LeviathanProcessor::readImpulseResponse (file, ir, rate))
        {
            const float floor = juce::Decibels::decibelsToGain (-80.0f);
            const auto* x = ir.getReadPointer (0);
            int start = 0, end = ir.getNumSamples();
            while (start < end - 1 && std::abs (x[start]) < floor)   ++start;
            while (end > start + 1 && std::abs (x[end - 1]) < floor) --end;
            d = x + start;
            n = end - start;

            // A file made at another rate than the session's is brought to that rate by the convolver before it
            // plays, with a plain interpolator that dulls the top (a cabinet made at 44.1 kHz is 1 dB down at
            // 10 kHz in a 48 kHz session) and with that changes the level the convolver then sets (a bright file
            // comes out 2 dB louder). The graph is to show what is heard, so it takes the same step by the same means.
            if (! juce::approximatelyEqual (rate, fs))
            {
                juce::AudioBuffer<float> trimmed (1, n);
                trimmed.copyFrom (0, 0, d, n);
                juce::MemoryAudioSource source (trimmed, false);
                juce::ResamplingAudioSource resampler (&source, false, 1);
                const double ratio = rate / fs;
                n = juce::roundToInt (juce::jmax (1.0, (double) n / ratio));
                resampler.setResamplingRatio (ratio);
                resampler.prepareToPlay (n, rate);
                ir.setSize (1, n);
                resampler.getNextAudioBlock ({ &ir, 0, n });
                d = ir.getReadPointer (0);
                rate = fs;
            }
        }
        else
        {
            rate = fs;
            ir = lev::makeCabIR (index == LeviathanProcessor::userCabIndex() ? 0 : index, fs, mic);
            d = ir.getReadPointer (0);
            n = ir.getNumSamples();
        }

        double energy = 0.0;
        for (int k = 0; k < n; ++k)
            energy += (double) d[k] * d[k];
        const double norm = energy > 1.0e-8 ? 0.125 * std::sqrt (48000.0 / rate) / std::sqrt (energy) : 1.0;   // as the convolver normalises it

        // The response at each point of the graph, summed over every sample of the impulse response: a reflection
        // late in a long file shapes the curve as it shapes the sound. One turning pointer per frequency, all moved
        // on together sample by sample, which the compiler can do several at a time.
        constexpr int points = CabGraph::points;
        std::array<double, (size_t) points> turnRe, turnIm, atRe, atIm, sumRe, sumIm;
        for (size_t p = 0; p < (size_t) points; ++p)
        {
            const double w = juce::MathConstants<double>::twoPi * (double) CabGraph::hz ((int) p) / rate;
            const bool inBand = w < juce::MathConstants<double>::pi;
            turnRe[p] = std::cos (w);       turnIm[p] = -std::sin (w);
            atRe[p] = inBand ? 1.0 : 0.0;   atIm[p] = 0.0;
            sumRe[p] = sumIm[p] = 0.0;
        }
        for (int k = 0; k < n; ++k)
        {
            const double x = (double) d[k];
            for (size_t p = 0; p < (size_t) points; ++p)
            {
                sumRe[p] += x * atRe[p];
                sumIm[p] += x * atIm[p];
                const double re = atRe[p] * turnRe[p] - atIm[p] * turnIm[p];
                atIm[p] = atRe[p] * turnIm[p] + atIm[p] * turnRe[p];
                atRe[p] = re;
            }
        }
        for (size_t p = 0; p < (size_t) points; ++p)
            graph.response[i][p] = std::complex<float> ((float) (sumRe[p] * norm), (float) (sumIm[p] * norm));
    }
    graph.sampleRate = fs;

    // Resonance, blend, polarity and the cut filters, as the processor applies them.
    lev::Biquad res[2];
    res[0].peak ((float) fs, 110.0f, 1.2f, (raw ("resA") - 0.5f) * 16.0f);
    res[1].peak ((float) fs, 110.0f, 1.2f, (raw ("resB") - 0.5f) * 16.0f);
    const float mix = raw ("cabMix"), polarity = raw ("cabPhaseB") > 0.5f ? -1.0f : 1.0f;
    const float lo = raw ("cabLoCut"), hi = raw ("cabHiCut");
    lev::CutFilter loCut, hiCut;
    loCut.set (true, fs, lev::CutFilter::lowCutHz (lo));
    hiCut.set (false, fs, lev::CutFilter::highCutHz (hi));
    const float level = juce::Decibels::gainToDecibels (lev::dbToGain ((raw ("amplitude") - 0.5f) * 24.0f));

    for (int p = 0; p < CabGraph::points; ++p)
    {
        const double w = juce::MathConstants<double>::twoPi * (double) CabGraph::hz (p) / fs;
        std::complex<double> slotResponse[2];
        for (size_t i = 0; i < 2; ++i)
            slotResponse[i] = std::complex<double> (graph.response[i][(size_t) p])
                              * biquadAt (res[i].b0, res[i].b1, res[i].b2, res[i].a1, res[i].a2, w);

        auto out = slotResponse[0] + (double) mix * ((double) polarity * slotResponse[1] - slotResponse[0]);
        if (lev::CutFilter::lowCutOn (lo))
            for (const auto& st : loCut.stage) out *= biquadAt (st.b0, st.b1, st.b0, st.a1, st.a2, w);
        if (lev::CutFilter::highCutOn (hi))
            for (const auto& st : hiCut.stage) out *= biquadAt (st.b0, st.b1, st.b0, st.a1, st.a2, w);

        // 0 dB on the graph sits about where a cabinet's mid band lands.
        const auto toDb = [] (double magnitude) { return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, magnitude)) + 10.0); };
        graph.db[0][(size_t) p] = toDb (std::abs (slotResponse[0]));
        graph.db[1][(size_t) p] = toDb (std::abs (slotResponse[1]));
        graph.db[2][(size_t) p] = toDb (std::abs (out)) + level;
    }
}

// One cabinet in cross-section with its microphone: how far along the cone it points and how far back it stands.
void AmpPanel::drawMicScene (juce::Graphics& g, juce::Rectangle<float> box, int slot) const
{
    const bool fromFile = proc.cabUsesFile (slot);
    const auto mic = proc.micSetup (slot);
    const auto colour = slot == 0 ? silver : blood;
    const float mirror = slot == 0 ? 1.0f : -1.0f;                     // cabinet B faces the other way
    const float baffle = slot == 0 ? box.getX() + 52.0f : box.getRight() - 52.0f;
    const float cy = box.getCentreY() - 13.0f;
    const auto at = [baffle, cy, mirror] (float x, float y) { return juce::Point<float> (baffle + mirror * x, cy + y); };

    // Speaker: magnet, basket, cone and dust cap, behind the baffle and its grille cloth
    const auto metal = juce::Colour (0xff7a7c80);
    g.setColour (juce::Colour (0xff2a2b2e));
    g.fillRect (juce::Rectangle<float> (at (-46.0f, -17.0f), at (-32.0f, 17.0f)));
    g.setColour (metal);
    g.drawRect (juce::Rectangle<float> (at (-46.0f, -17.0f), at (-32.0f, 17.0f)), 1.0f);
    juce::Path cone;
    cone.startNewSubPath (at (-5.0f, -46.0f));
    cone.lineTo (at (-27.0f, -11.0f));
    cone.quadraticTo (at (-15.0f, 0.0f), at (-27.0f, 11.0f));
    cone.lineTo (at (-5.0f, 46.0f));
    g.strokePath (cone, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
    for (float side : { -1.0f, 1.0f })
    {
        g.drawLine ({ at (-5.0f, side * 46.0f), at (-32.0f, side * 17.0f) }, 1.0f);            // basket
        g.fillRect (juce::Rectangle<float> (at (-5.0f, side * 46.0f), at (0.0f, side * 55.0f)));   // baffle board
    }
    g.setColour (juce::Colour (0xff4a4c50));
    const float dots[] = { 1.5f, 2.5f };
    g.drawDashedLine ({ at (4.0f, -55.0f), at (4.0f, 55.0f) }, dots, 2, 1.5f);                 // grille cloth

    g.setFont (labelFont (8.0f));
    g.setColour (panelText.withAlpha (0.75f));
    const auto caption = box.withTop (box.getBottom() - 25.0f).reduced (8.0f, 0.0f);
    const auto justify = slot == 0 ? juce::Justification::centredLeft : juce::Justification::centredRight;
    g.setColour (colour);
    g.drawText (slot == 0 ? "CABINET A" : "CABINET B",
                juce::Rectangle<float> (at (14.0f, 0.0f).x, box.getY() + 5.0f, 0.0f, 12.0f).withSizeKeepingCentre (0.0f, 12.0f)
                    .withLeft (slot == 0 ? baffle + 14.0f : baffle - 114.0f).withWidth (100.0f), justify);
    g.setColour (panelText.withAlpha (0.75f));

    if (fromFile)   // its microphone is part of the recording
    {
        g.drawText ("LOADED IMPULSE RESPONSE", caption.withHeight (11.0f), justify);
        g.drawText (proc.getUserIR (slot).getFileNameWithoutExtension().toUpperCase(), caption.withTop (caption.getY() + 11.0f).withHeight (11.0f), justify);
        return;
    }

    // Microphone: its tip against the cloth at zero, twelve inches back at full travel; up the cone towards the edge
    const float tipX = 7.0f + lev::MicSetup::inches (mic.distance) * 7.4f, tipY = -42.0f * juce::jlimit (0.0f, 1.0f, mic.position);
    const float dashes[] = { 2.0f, 3.0f };
    g.setColour (colour.withAlpha (0.45f));
    g.drawDashedLine ({ at (tipX, tipY), at (-10.0f - 16.0f * (1.0f - juce::jlimit (0.0f, 1.0f, mic.position)), tipY) }, dashes, 2, 1.0f);   // where it points

    const auto part = [&] (float x0, float y0, float x1, float y1, float corner, bool filled)
    {
        const juce::Rectangle<float> r (at (tipX + x0, tipY + y0), at (tipX + x1, tipY + y1));
        g.setColour (filled ? juce::Colour (0xff1c1d1f) : juce::Colour (0xff0c0c0d));
        g.fillRoundedRectangle (r, corner);
        g.setColour (colour);
        g.drawRoundedRectangle (r, corner, 1.1f);
        return r;
    };
    g.setColour (colour);
    if (mic.type == lev::MicSetup::ribbon)          // a slab side-on, vented
    {
        part (9.0f, -3.0f, 17.0f, 3.0f, 1.0f, true);
        const auto body = part (0.0f, -16.0f, 9.0f, 16.0f, 2.5f, true);
        for (float y = -10.0f; y <= 10.0f; y += 5.0f)
            g.drawLine (body.getX() + 2.5f, cy + tipY + y, body.getRight() - 2.5f, cy + tipY + y, 0.9f);
    }
    else if (mic.type == lev::MicSetup::condenser)  // large diaphragm, side address: the head faces the cone
    {
        part (1.5f, 10.0f, 9.5f, 28.0f, 2.0f, true);
        const auto head = part (0.0f, -11.0f, 11.0f, 11.0f, 4.0f, false);
        for (float y = -7.0f; y <= 7.0f; y += 3.5f)
            g.drawLine (head.getX() + 2.0f, cy + tipY + y, head.getRight() - 2.0f, cy + tipY + y, 0.6f);
    }
    else                                            // a slim dynamic, end address
    {
        part (9.0f, -3.5f, 31.0f, 3.5f, 1.5f, true);
        const auto head = part (0.0f, -5.0f, 10.0f, 5.0f, 2.5f, false);
        g.drawLine (head.getCentreX(), head.getY() + 2.0f, head.getCentreX(), head.getBottom() - 2.0f, 0.6f);
        g.drawLine ({ at (tipX + 31.0f, tipY), at (tipX + 37.0f, tipY + 5.0f) }, 1.0f);   // cable
    }

    static const char* const types[] = { "DYNAMIC", "RIBBON", "CONDENSER" };
    const char* zone = mic.position < 0.12f ? "CENTRE OF THE CAP" : mic.position < 0.4f ? "EDGE OF THE CAP"
                     : mic.position < 0.75f ? "ON THE CONE" : "EDGE OF THE CONE";
    g.setColour (panelText.withAlpha (0.75f));
    g.drawText (juce::String (types[juce::jlimit (0, 2, mic.type)]) + "  " + juce::String (lev::MicSetup::inches (mic.distance), 1) + " IN BACK",
                caption.withHeight (11.0f), justify);
    g.drawText (zone, caption.withTop (caption.getY() + 11.0f).withHeight (11.0f), justify);
}

// The cabinet page's window: both microphones, and between them the response of each cabinet and of the blend.
void AmpPanel::drawCabWindow (juce::Graphics& g) const
{
    g.setColour (juce::Colour (0xff050506));
    g.fillRect (cabWindow);
    auto area = cabWindow.toFloat();
    drawMicScene (g, area.removeFromLeft (186.0f), 0);
    drawMicScene (g, area.removeFromRight (186.0f), 1);

    const auto plot = area.reduced (4.0f, 8.0f).withTrimmedLeft (22.0f).withTrimmedBottom (11.0f);
    const float topDb = 12.0f, bottomDb = -36.0f;
    const auto xOf = [plot] (float hz) { return plot.getX() + plot.getWidth() * std::log10 (hz / 20.0f) / 3.0f; };
    const auto yOf = [plot, topDb, bottomDb] (float db) { return plot.getY() + plot.getHeight() * (topDb - db) / (topDb - bottomDb); };

    g.setColour (juce::Colour (0xff0b0b0c));
    g.fillRect (plot);
    g.setFont (labelFont (7.5f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const bool decade = juce::exactlyEqual (hz, 100.0f) || juce::exactlyEqual (hz, 1000.0f) || juce::exactlyEqual (hz, 10000.0f);
        g.setColour (juce::Colour (decade ? 0xff2e2f32 : 0xff1b1c1e));
        g.fillRect (xOf (hz), plot.getY(), 1.0f, plot.getHeight());
        if (decade)
        {
            g.setColour (panelText.withAlpha (0.6f));
            g.drawText (hz < 1000.0f ? "100 Hz" : hz < 10000.0f ? "1 kHz" : "10 kHz",
                        juce::Rectangle<float> (xOf (hz) - 25.0f, plot.getBottom() + 2.0f, 50.0f, 9.0f), juce::Justification::centred);
        }
    }
    for (float db : { 0.0f, -12.0f, -24.0f })
    {
        g.setColour (juce::Colour (juce::exactlyEqual (db, 0.0f) ? 0xff2e2f32 : 0xff1b1c1e));
        g.fillRect (plot.getX(), yOf (db), plot.getWidth(), 1.0f);
        g.setColour (panelText.withAlpha (0.6f));
        g.drawText (juce::String (juce::roundToInt (db)), juce::Rectangle<float> (plot.getX() - 24.0f, yOf (db) - 5.0f, 21.0f, 10.0f), juce::Justification::centredRight);
    }
    g.setColour (panelText.withAlpha (0.6f));
    g.drawText ("dB", juce::Rectangle<float> (plot.getX() - 24.0f, plot.getY() - 1.0f, 21.0f, 10.0f), juce::Justification::centredRight);

    const bool bypassed = proc.apvts.getRawParameterValue ("irBypass")->load() > 0.5f;
    const float mix = proc.apvts.getRawParameterValue ("cabMix")->load();
    const auto curve = [&] (int which)
    {
        juce::Path path;
        for (int p = 0; p < CabGraph::points; ++p)
        {
            const juce::Point<float> point (xOf (CabGraph::hz (p)), yOf (juce::jlimit (bottomDb - 6.0f, topDb + 6.0f, cabGraph.db[(size_t) which][(size_t) p])));
            p == 0 ? path.startNewSubPath (point) : path.lineTo (point);
        }
        return path;
    };

    g.saveState();
    g.reduceClipRegion (plot.toNearestInt());
    const float dim = bypassed ? 0.25f : 1.0f;
    g.setColour (silver.withAlpha (dim * (0.3f + 0.5f * (1.0f - mix))));   // each cabinet fades with its share of the blend
    g.strokePath (curve (0), juce::PathStrokeType (1.2f));
    g.setColour (blood.withAlpha (dim * (0.3f + 0.6f * mix)));
    g.strokePath (curve (1), juce::PathStrokeType (1.2f));
    if (! bypassed)
    {
        auto out = curve (2);
        auto fill = out;
        fill.lineTo (plot.getRight(), plot.getBottom() + 8.0f);
        fill.lineTo (plot.getX(), plot.getBottom() + 8.0f);
        fill.closeSubPath();
        g.setGradientFill ({ juce::Colours::white.withAlpha (0.10f), 0.0f, plot.getY(), juce::Colours::white.withAlpha (0.0f), 0.0f, plot.getBottom(), false });
        g.fillPath (fill);
        g.setColour (juce::Colours::white);
        g.strokePath (out, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved));
    }
    g.restoreState();
    g.setColour (juce::Colour (0xff3a3b3d));
    g.drawRect (plot, 1.0f);

    // Key, top right
    g.setFont (labelFont (7.5f));
    const char* const keys[] = { "A", "B", "OUT" };
    const juce::Colour keyColours[] = { silver, blood, juce::Colours::white };
    float kx = plot.getRight() - 96.0f;
    for (int k = 0; k < 3; ++k)
    {
        g.setColour (keyColours[k]);
        g.fillRect (kx, plot.getY() + 8.0f, 10.0f, k == 2 ? 2.0f : 1.2f);
        g.drawText (keys[k], juce::Rectangle<float> (kx + 13.0f, plot.getY() + 3.0f, 22.0f, 10.0f), juce::Justification::centredLeft);
        kx += k == 0 ? 26.0f : 26.0f;
    }
    if (bypassed)
    {
        g.setFont (labelFont (11.0f));
        g.setColour (panelText);
        g.drawText ("CABINETS BYPASSED", plot, juce::Justification::centred);
    }

    g.setColour (juce::Colour (0xff55575b));
    g.drawRect (cabWindow, 1);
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
        for (auto& page : pageArt)
            page = {};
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
// The part of the panel a page's cached artwork covers.
juce::Rectangle<int> AmpPanel::artBounds (View v)
{
    return v == front ? faceArea
         : v == back  ? faceArea.withTop (rearPlate.getY() - 6)
         : v == cab   ? faceArea.withTop (cabPlate.getY() - 6)
                      : boardArea;
}

void AmpPanel::renderViewArt()
{
    const auto bounds = artBounds (view);
    auto& image = pageArt[(size_t) view];
    ++artRenders;
    image = juce::Image (juce::Image::ARGB, bounds.getWidth() * artScale, bounds.getHeight() * artScale, true);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::translation ((float) -bounds.getX(), (float) -bounds.getY()).scaled ((float) artScale));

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
        g.strokePath (pentagram ({ 204.0f, 323.0f }, 24.0f), juce::PathStrokeType (1.2f));
        g.strokePath (leviathanCross ({ 306.0f, 352.0f }, 11.0f), juce::PathStrokeType (1.1f));
        g.setFont (labelFont (9.0f));
        g.drawText ("666 WATTS", 238, 311, 80, 11, juce::Justification::centredLeft);
        g.drawText ("ABANDON HOPE", 238, 324, 90, 11, juce::Justification::centredLeft);
        engravedGroup (g, { 500.0f, 276.0f, 375.0f, 94.0f }, "POWER SECTION");
    }
    else if (view == cab)
    {
        brushedMetal (g, cabPlate.toFloat(), 0xa3);
        g.setColour (ink);
        engravedGroup (g, { (float) cabGroupX[0], 246.0f, (float) cabGroupW, 130.0f }, "CABINET A");
        engravedGroup (g, { 389.0f, 246.0f, 222.0f, 130.0f }, "MIX AND FILTERS");
        engravedGroup (g, { (float) cabGroupX[1], 246.0f, (float) cabGroupW, 130.0f }, "CABINET B");
        g.setFont (labelFont (8.0f));
        g.drawText ("A", 397, 297, 12, 10, juce::Justification::centred);   // the two ends of the MIX travel
        g.drawText ("B", 431, 297, 12, 10, juce::Justification::centred);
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
    const auto& viewArt = pageArt[(size_t) view];
    if (viewArt.isNull())
        renderViewArt();
    const auto artArea = artBounds (view).toFloat();

    const bool live = proc.apvts.getRawParameterValue ("bypass")->load() < 0.5f;
    const float fury = live ? glow : 0.0f;
    const auto win = windowArea.toFloat();

    g.drawImage (base, getLocalBounds().toFloat());   // backdrop, cabinet, face, piping, handle

    if (view == pedals || view == pedals2)
    {
        g.drawImage (viewArt, artArea);
        drawPedalLights (g);
        g.setColour (juce::Colour (0xff55575b));
        g.drawRect (boardArea, 2);
    }
    else if (view == front)
    {
        g.drawImage (viewArt, artArea);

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
    else if (view == cab)
    {
        drawCabWindow (g);
        g.drawImage (viewArt, artArea);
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

        g.drawImage (viewArt, artArea);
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
        if (isPlateView (l.view))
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

// The two level meters sit one above the other, to the right of the last button in the bar's second row.
juce::Rectangle<float> AmpPanel::meterArea (int which) const
{
    const float left = (clickButton.isVisible() ? (float) clickButton.getRight() : (float) tapButton.getRight()) + 38.0f;
    return { left, which == 0 ? 504.0f : 517.0f, meterRight - left, 7.0f };
}

// Input and output level, -48 dB to +3 dB in 1.5 dB lamps; the last two are the clip lamps.
void AmpPanel::drawMeters (juce::Graphics& g) const
{
    g.setFont (labelFont (10.0f));
    g.setColour (panelText);
    g.drawText ("TRANSPOSE", 160, 502, 70, 24, juce::Justification::centredRight);
    g.drawText ("TEMPO", 296, 502, 44, 24, juce::Justification::centredRight);

    if (beatFlash > 0)   // the metronome's beat, on the edge of the tempo box
    {
        g.setColour (ember);
        g.fillEllipse (387.0f, 505.0f, 4.0f, 4.0f);
    }

    const int lamps = 34;
    g.setFont (labelFont (9.0f));
    for (int m = 0; m < 2; ++m)
    {
        const auto area = meterArea (m);
        if (m == 1 && (calTicks > 0 || calNoteTicks > 0))   // calibrating: the input meter stays, with this under it
        {
            const auto text = calTicks > 0 ? "STRUM AS HARD AS YOU PLAY   " + juce::String (1 + (calTicks - 1) / 30) : calNote;
            g.setColour (calTicks > 0 ? ember : panelText);
            g.drawFittedText (text, area.expanded (0.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            continue;
        }
        g.setColour (panelText);
        g.drawText (m == 0 ? "IN" : "OUT", juce::Rectangle<float> (area.getX() - 32.0f, area.getY() - 2.0f, 28.0f, area.getHeight() + 4.0f),
                    juce::Justification::centredRight);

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
// A control's own tooltip says what it does; the panel adds its name and present setting above that. Going through
// the base class first keeps its rules: nothing while a mouse button is held or a dialog is in the way.
juce::String LeviathanEditor::Tips::getTipFor (juce::Component& c)
{
    const auto plain = juce::TooltipWindow::getTipFor (c);
    const auto full = plain.isNotEmpty() ? panel.tipFor (c) : juce::String();
    return full.isNotEmpty() ? full : plain;
}

void LeviathanEditor::showTip (const juce::String& controlId)
{
    auto* control = controlId.isNotEmpty() ? panel.findChildWithID (controlId) : nullptr;
    if (control != nullptr)
        tips.displayTip (control->localPointToGlobal (control->getLocalBounds().getCentre()), panel.tipFor (*control));
    else
        tips.hideTip();
}

LeviathanEditor::LeviathanEditor (LeviathanProcessor& p) : AudioProcessorEditor (p), panel (p)
{
    tips.setLookAndFeel (&tipLook);
    addAndMakeVisible (panel);
    panel.onFullScreen = [this] { toggleFullScreen(); };
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setAspectLocked (true);
    setSize (AmpPanel::designW, AmpPanel::designH);
}

LeviathanEditor::~LeviathanEditor()
{
    tips.setLookAndFeel (nullptr);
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
    if (key == juce::KeyPress::escapeKey && panel.aboutPage() >= 0)
    {
        panel.showAbout (-1);
        return true;
    }
    if (key == juce::KeyPress::escapeKey && panel.tunerShown())
    {
        panel.showTuner (false);
        return true;
    }
    if ((filling && key == juce::KeyPress::escapeKey)
        || (juce::JUCEApplicationBase::isStandaloneApp() && key.getTextCharacter() == 'f' && ! key.getModifiers().isAnyModifierKeyDown()))
    {
        toggleFullScreen();
        return true;
    }
    return false;
}
