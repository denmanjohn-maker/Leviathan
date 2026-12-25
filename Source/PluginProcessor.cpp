// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

// Audio Unit hosts order parameters by version hint, so a parameter added after a release must carry a
// higher hint than every parameter in that release, or saved automation can land on the wrong control.
// IDs are listed under the release they first shipped in; anything unlisted is new in the next one.
juce::ParameterID pid (const juce::String& id)
{
    static const juce::StringArray v010 {
        "amplitude", "bass", "bias", "boost", "bypass", "cabA", "cabB", "cabMix", "depth", "feedback", "gain", "gate",
        "gateDecay", "gateMode", "gateOn", "input", "irBypass", "low", "master", "mid", "mod", "odDrive", "odLevel",
        "odTone", "odVoice", "os", "output", "phaserDepth", "phaserFb", "phaserMix", "phaserOn", "phaserPos",
        "phaserRate", "phaserStages", "poweramp", "presence", "punch", "punish", "resA", "resB", "reverbDecay",
        "reverbMix", "reverbOn", "reverbPre", "reverbTone", "reverbType", "routing", "sag", "snarl", "treble", "tube" };
    return { id, v010.contains (id) ? 1 : 2 };   // 2: added in 0.2.0
}

void addKnob (Layout& l, const char* id, const char* name, float def)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (pid (id), name,
                                                        juce::NormalisableRange<float> (0.0f, 11.0f, 0.01f), def));
}

// A 0..1 control shown in the unit it works in. Only the read-out changes: the stored value stays 0..1,
// so sessions and automation are unaffected. `toReal` must rise or fall steadily across the travel.
struct Scale
{
    std::function<float (float)> toReal;
    const char* unit = "";
    float offAt = -1.0f;   // the end of the travel (0 or 1) that reads "Off", if there is one
};

juce::String formatReal (float x, const juce::String& unit)
{
    if (unit == "Hz")
        return x >= 1000.0f ? juce::String (x / 1000.0f, x >= 10000.0f ? 1 : 2) + " kHz"
                            : x >= 100.0f ? juce::String (juce::roundToInt (x)) + " Hz" : juce::String (x, x >= 10.0f ? 1 : 2) + " Hz";
    if (unit == "ms")
        return x >= 1000.0f ? juce::String (x / 1000.0f, 2) + " s"
                            : x >= 100.0f ? juce::String (juce::roundToInt (x)) + " ms" : juce::String (x, 1) + " ms";
    if (unit == "%")
        return juce::String (juce::roundToInt (x)) + " %";
    if (unit == "dB")
        return (x > 0.049f ? "+" : "") + juce::String (std::abs (x) < 0.05f ? 0.0f : x, 1) + " dB";
    return juce::String (x, 1) + (unit.isEmpty() ? juce::String() : " " + unit);
}

// Typed text back to the 0..1 value: "120", "120 Hz", "2.5 kHz", "1.2 s", "off".
float unitFromText (const Scale& scale, const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (scale.offAt >= 0.0f && t.startsWith ("off"))
        return scale.offAt;

    float x = t.getFloatValue();
    if (t.endsWith ("khz") || (juce::String (scale.unit) == "ms" && t.endsWith ("s") && ! t.endsWith ("ms")))
        x *= 1000.0f;

    const bool rising = scale.toReal (1.0f) > scale.toReal (0.0f);
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 24; ++i)
    {
        const float mid = 0.5f * (lo + hi);
        ((scale.toReal (mid) < x) == rising ? lo : hi) = mid;
    }
    return 0.5f * (lo + hi);
}

void addUnit (Layout& l, const char* id, const char* name, float def, Scale scale = {})
{
    juce::AudioParameterFloatAttributes attributes;
    if (scale.toReal != nullptr)
        attributes = attributes.withStringFromValueFunction ([scale] (float v, int)
                                   {
                                       const bool off = scale.offAt >= 0.0f && std::abs (v - scale.offAt) < 0.0005f;
                                       return off ? juce::String ("Off") : formatReal (scale.toReal (v), scale.unit);
                                   })
                               .withValueFromStringFunction ([scale] (const juce::String& text) { return unitFromText (scale, text); });
    l.add (std::make_unique<juce::AudioParameterFloat> (pid (id), name,
                                                        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), def, attributes));
}

const Scale percent { [] (float v) { return 100.0f * v; }, "%" };

Scale decibels (float atZero, float atOne, float offAt = -1.0f)
{
    return { [atZero, atOne] (float v) { return atZero + (atOne - atZero) * v; }, "dB", offAt };
}

// A level control that works in decibels. The unit is part of the text (as for the 0..1 controls) and not a
// separate label, so a host shows it once.
void addDbRange (Layout& l, const juce::String& id, const juce::String& name, float range)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (
        pid (id), name, juce::NormalisableRange<float> (-range, range, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return formatReal (v, "dB"); })
            .withValueFromStringFunction ([] (const juce::String& text) { return text.trim().getFloatValue(); })));
}

void addDb (Layout& l, const char* id, const char* name)                        { addDbRange (l, id, name, 24.0f); }
void addBandDb (Layout& l, const juce::String& id, const juce::String& name)    { addDbRange (l, id, name, 12.0f); }

juce::String bandName (int i)
{
    const float hz = lev::GraphicEq::bandHz (i);
    return hz >= 1000.0f ? juce::String (juce::roundToInt (hz / 1000.0f)) + "k" : juce::String (juce::roundToInt (hz));
}

juce::StringArray transposeNames()
{
    juce::StringArray names;
    for (int s = -12; s <= 12; ++s)
        names.add (s > 0 ? "+" + juce::String (s) : juce::String (s));
    return names;
}

// Settings that belong to the player's rig and session, not to a tone: presets leave them alone.
bool isGlobalParam (const juce::String& id)
{
    static const juce::StringArray global { "input", "output", "os", "bypass", "transpose" };
    return global.contains (id);
}

juce::File presetDirOverride;

void addSwitch (Layout& l, const char* id, const char* name, bool def)
{
    l.add (std::make_unique<juce::AudioParameterBool> (pid (id), name, def));
}

void addChoice (Layout& l, const char* id, const char* name, const juce::StringArray& choices, int def)
{
    l.add (std::make_unique<juce::AudioParameterChoice> (pid (id), name, choices, def));
}

juce::StringArray cabNames()
{
    juce::StringArray names;
    for (auto& v : lev::cabVoicings())
        names.add (v.name);
    names.add ("User IR");
    return names;
}

struct Preset
{
    const char* genre;
    const char* name;
    float trimDb;   // brings the preset to the loudness of Default; measured and suggested by `LeviathanSmokeTest --levels`
    std::vector<std::pair<const char*, float>> values;   // real-world values; everything else resets to default
};

// Cabinets: 0 Modern, 1 Vintage, 2 Scooped, 3 Dark, 4 Mid Forward, 5 2x12 Open, 6 1x12 Tight, 7 8x10 Deep.
// Tubes: 0 6L6, 1 EL34, 2 KT88.  Routing: 0 Mono, 1 Stereo, 2 Wide.
// Overdrive (on with "punish"): odVoice 0 Mid Hump, 1 Tight, 2 Chainsaw, 3 Rodent.  gateMode 0 Gate, 1 Suppress.
// Reverb type: 0 Room, 1 Plate, 2 Hall, 3 Cathedral.  phaserPos 0 Pre Amp, 1 Post Cab.
// Channel: 0 Clean, 1 Crunch, 2 Lead (default).  chorusMode 0 Classic, 1 Tri.  delayMode 0 Digital, 1 Tape, 2 Ping Pong.
// delaySync 0 Free, 1 1/4, 2 dotted 1/8, 3 1/8, 4 1/8 triplet, 5 1/16.  eq0..eq8 are dB at 62 Hz .. 16 kHz.
// The order is the program number: never insert or reorder, add at the end (see "Added in 0.2.0" below).
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> p {
        { "", "Default", 0.0f, {} },

        // --- Black metal
        { "Black Metal", "Northern Frost", 0.5f,      // raw, thin second-wave buzz
          { { "gain", 7.5f }, { "bass", 3.0f }, { "mid", 3.5f }, { "treble", 8.5f }, { "presence", 8.0f }, { "depth", 3.0f },
            { "feedback", 0.2f }, { "sag", 0.5f }, { "snarl", 0.5f }, { "cabA", 6 }, { "gate", 0.15f }, { "routing", 2 }, { "gateMode", 1 }, { "reverbOn", 1 }, { "reverbType", 0 }, { "reverbMix", 0.15f } } },
        { "Black Metal", "Blizzard Tremolo", 1.5f,    // tight, scooped, icy
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 4.5f }, { "mid", 3.0f }, { "treble", 7.5f }, { "presence", 7.0f },
            { "feedback", 0.55f }, { "cabA", 2 }, { "gate", 0.4f }, { "routing", 2 }, { "odDrive", 0.3f }, { "odLevel", 0.7f } } },
        { "Black Metal", "Imperial Night", -2.5f,      // fuller, polished symphonic rhythm
          { { "punish", 1 }, { "gain", 7.0f }, { "bass", 5.0f }, { "mid", 6.0f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "tube", 1 }, { "cabA", 0 }, { "cabB", 1 }, { "cabMix", 0.4f }, { "gate", 0.4f }, { "routing", 2 }, { "reverbOn", 1 }, { "reverbType", 2 }, { "reverbMix", 0.14f }, { "reverbDecay", 0.4f } } },
        { "Black Metal", "Cascadian Haze", -0.5f,      // dark, saggy atmospheric wash
          { { "mod", 1 }, { "gain", 8.0f }, { "bass", 6.5f }, { "mid", 5.5f }, { "treble", 5.0f }, { "presence", 4.5f },
            { "sag", 0.8f }, { "bias", 0.65f }, { "feedback", 0.3f }, { "cabA", 3 }, { "cabB", 5 }, { "cabMix", 0.3f },
            { "gate", 0.1f }, { "routing", 2 }, { "gateMode", 1 }, { "reverbOn", 1 }, { "reverbType", 3 }, { "reverbMix", 0.3f }, { "reverbDecay", 0.45f }, { "reverbTone", 0.4f } } },

        // --- Thrash metal
        { "Thrash Metal", "Bay Area Crunch", 1.5f,    // scooped, tight palm mutes
          { { "punish", 1 }, { "gain", 6.0f }, { "bass", 6.5f }, { "mid", 2.5f }, { "treble", 7.0f }, { "presence", 6.5f },
            { "depth", 7.5f }, { "feedback", 0.6f }, { "cabA", 2 }, { "gate", 0.4f }, { "odDrive", 0.25f }, { "odLevel", 0.75f } } },
        { "Thrash Metal", "Reign Attack", -4.5f,       // mid-forward bite
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 5.0f }, { "mid", 6.5f }, { "treble", 7.0f }, { "presence", 7.0f },
            { "tube", 1 }, { "snarl", 0.75f }, { "feedback", 0.4f }, { "cabA", 1 }, { "gate", 0.35f } } },
        { "Thrash Metal", "Rust Precision", 0.0f,     // dry, articulate, upper-mid focus
          { { "punish", 1 }, { "gain", 5.0f }, { "bass", 4.5f }, { "mid", 5.5f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "snarl", 0.6f }, { "feedback", 0.8f }, { "sag", 0.15f }, { "cabA", 4 }, { "gate", 0.4f }, { "odVoice", 1 }, { "odDrive", 0.3f }, { "gateDecay", 0.4f } } },
        { "Thrash Metal", "Teutonic Saw", 0.0f,       // harsher top, more gain
          { { "punish", 1 }, { "boost", 1 }, { "gain", 6.0f }, { "bass", 5.0f }, { "mid", 4.0f }, { "treble", 8.0f },
            { "presence", 7.5f }, { "tube", 1 }, { "snarl", 0.65f }, { "cabA", 0 }, { "gate", 0.5f } } },

        // --- Metalcore
        { "Metalcore", "Massachusetts Chug", -3.5f,    // boosted, tight, mids present
          { { "punish", 1 }, { "boost", 1 }, { "gain", 5.0f }, { "bass", 5.0f }, { "mid", 6.0f }, { "treble", 6.5f },
            { "presence", 6.0f }, { "depth", 6.5f }, { "tube", 1 }, { "feedback", 0.65f }, { "punch", 1 },
            { "cabA", 0 }, { "gate", 0.6f }, { "odDrive", 0.2f }, { "gateDecay", 0.35f } } },
        { "Metalcore", "Parkway Breakdown", -3.0f,     // huge low end for breakdowns
          { { "punish", 1 }, { "gain", 6.5f }, { "bass", 6.5f }, { "mid", 4.5f }, { "treble", 6.5f }, { "depth", 8.5f },
            { "tube", 2 }, { "feedback", 0.6f }, { "punch", 1 }, { "cabA", 0 }, { "cabB", 7 }, { "cabMix", 0.25f },
            { "gate", 0.55f }, { "odVoice", 1 }, { "low", 1 }, { "odDrive", 0.3f }, { "gateDecay", 0.35f } } },
        { "Metalcore", "Lamb Groove", -1.5f,           // dry mid-heavy groove, less gain than it sounds
          { { "punish", 1 }, { "gain", 4.5f }, { "bass", 5.0f }, { "mid", 7.0f }, { "treble", 6.0f }, { "presence", 5.0f },
            { "snarl", 0.5f }, { "feedback", 0.7f }, { "sag", 0.15f }, { "cabA", 4 }, { "gate", 0.4f } } },
        { "Metalcore", "Modern Djentle", -3.0f,        // very tight low-tuned staccato
          { { "punish", 1 }, { "boost", 1 }, { "gain", 4.0f }, { "bass", 4.0f }, { "mid", 6.0f }, { "treble", 7.0f },
            { "presence", 7.0f }, { "depth", 6.0f }, { "tube", 2 }, { "feedback", 0.85f }, { "sag", 0.05f },
            { "punch", 1 }, { "cabA", 0 }, { "gate", 0.7f }, { "routing", 1 }, { "odVoice", 1 }, { "odDrive", 0.2f }, { "gateDecay", 0.25f } } },

        // --- Death metal
        { "Death Metal", "Swedish Chainsaw", 0.0f,    // buzzsaw pedal dimed into a mid-heavy amp
          { { "punish", 1 }, { "odVoice", 2 }, { "odDrive", 1.0f }, { "odTone", 1.0f }, { "odLevel", 0.6f }, { "low", 1 },
            { "gain", 5.5f }, { "bass", 6.0f }, { "mid", 7.5f }, { "treble", 6.5f }, { "presence", 6.0f }, { "sag", 0.5f },
            { "feedback", 0.3f }, { "cabA", 1 }, { "gate", 0.5f } } },
        { "Death Metal", "Florida Scoop", 2.5f,       // scooped, saggy old-school
          { { "punish", 1 }, { "gain", 7.5f }, { "bass", 6.5f }, { "mid", 2.0f }, { "treble", 7.0f }, { "presence", 6.0f },
            { "sag", 0.65f }, { "cabA", 2 }, { "gate", 0.45f } } },
        { "Death Metal", "Cannibal Grind", -2.0f,      // thick low-mid brutality
          { { "punish", 1 }, { "boost", 1 }, { "gain", 7.5f }, { "bass", 7.0f }, { "mid", 5.5f }, { "treble", 6.0f },
            { "depth", 7.5f }, { "tube", 2 }, { "snarl", 0.45f }, { "cabA", 0 }, { "cabB", 7 }, { "cabMix", 0.35f },
            { "gate", 0.55f } } },
        { "Death Metal", "Technical Precision", -2.5f, // tight and articulate for fast riffing
          { { "punish", 1 }, { "gain", 5.0f }, { "bass", 4.5f }, { "mid", 6.0f }, { "treble", 6.5f }, { "presence", 6.5f },
            { "tube", 1 }, { "snarl", 0.4f }, { "feedback", 0.85f }, { "sag", 0.1f }, { "cabA", 4 }, { "gate", 0.55f }, { "odVoice", 1 }, { "odDrive", 0.3f }, { "gateDecay", 0.3f } } },

        // --- Leads and atmosphere
        { "Leads & Ambient", "Altar Lead", -2.0f,          // swirling phased solo, old-school Florida
          { { "punish", 1 }, { "odDrive", 0.4f }, { "gain", 7.5f }, { "bass", 5.0f }, { "mid", 6.5f }, { "treble", 6.0f },
            { "presence", 5.5f }, { "sag", 0.5f }, { "cabA", 1 }, { "gate", 0.3f }, { "gateMode", 1 },
            { "phaserOn", 1 }, { "phaserRate", 0.3f }, { "phaserDepth", 0.6f }, { "phaserFb", 0.45f },
            { "reverbOn", 1 }, { "reverbType", 1 }, { "reverbMix", 0.2f }, { "reverbDecay", 0.45f }, { "routing", 2 } } },
        { "Leads & Ambient", "Singing Solo", -4.5f,        // smooth sustaining lead with plate
          { { "punish", 1 }, { "odDrive", 0.55f }, { "odTone", 0.55f }, { "gain", 7.0f }, { "bass", 5.0f }, { "mid", 7.0f },
            { "treble", 5.5f }, { "presence", 4.5f }, { "tube", 1 }, { "sag", 0.6f }, { "cabA", 1 }, { "gate", 0.25f },
            { "gateMode", 1 }, { "gateDecay", 0.75f }, { "reverbOn", 1 }, { "reverbType", 1 }, { "reverbMix", 0.22f },
            { "reverbPre", 0.3f } } },
        { "Leads & Ambient", "Cathedral Tremolo", -2.5f,   // tremolo-picked wall under a vast, dark reverb
          { { "gain", 7.0f }, { "bass", 4.5f }, { "mid", 5.0f }, { "treble", 7.5f }, { "presence", 6.5f }, { "feedback", 0.3f },
            { "cabA", 5 }, { "gate", 0.15f }, { "gateMode", 1 }, { "reverbOn", 1 }, { "reverbType", 3 }, { "reverbMix", 0.38f },
            { "reverbDecay", 0.5f }, { "reverbTone", 0.45f }, { "routing", 2 } } },
        { "Leads & Ambient", "Void Drone", -1.0f,          // doom fuzz, slow post-cab phaser, endless hall
          { { "punish", 1 }, { "odVoice", 3 }, { "odDrive", 0.6f }, { "odTone", 0.5f }, { "low", 1 }, { "gain", 6.0f },
            { "bass", 7.5f }, { "mid", 5.0f }, { "treble", 4.5f }, { "depth", 8.0f }, { "tube", 2 }, { "sag", 0.7f },
            { "cabA", 3 }, { "cabB", 7 }, { "cabMix", 0.4f }, { "gate", 0.1f }, { "gateMode", 1 }, { "phaserOn", 1 },
            { "phaserPos", 1 }, { "phaserStages", 1 }, { "phaserRate", 0.1f }, { "phaserMix", 0.6f }, { "reverbOn", 1 },
            { "reverbType", 2 }, { "reverbMix", 0.3f }, { "reverbDecay", 0.7f } } },

        // --- Added in 0.2.0. A preset's place in this list is its program number, which hosts and saved sessions
        // refer to, so new presets go here at the end whatever their genre; the preset menu gathers each genre
        // under one heading.
        { "Thrash Metal", "Cowboy Scoop", -1.0f,       // razor-edged groove scoop carved with the graphic EQ
          { { "punish", 1 }, { "odVoice", 1 }, { "odDrive", 0.25f }, { "gain", 6.5f }, { "bass", 6.0f }, { "mid", 3.5f },
            { "treble", 7.0f }, { "presence", 7.0f }, { "feedback", 0.75f }, { "sag", 0.1f }, { "cabA", 2 }, { "gate", 0.55f },
            { "gateDecay", 0.3f }, { "eqOn", 1 }, { "eq0", 3.0f }, { "eq1", 2.0f }, { "eq3", -4.0f }, { "eq4", -5.0f },
            { "eq5", 1.0f }, { "eq6", 4.0f }, { "eq7", 2.0f } } },
        { "Leads & Ambient", "Gothenburg Lead", -6.0f,     // harmonised melodic lead with a dotted echo
          { { "punish", 1 }, { "odDrive", 0.45f }, { "gain", 7.0f }, { "bass", 5.0f }, { "mid", 7.0f }, { "treble", 6.0f },
            { "presence", 5.5f }, { "tube", 1 }, { "sag", 0.4f }, { "cabA", 1 }, { "gate", 0.3f }, { "gateMode", 1 },
            { "gateDecay", 0.7f }, { "delayOn", 1 }, { "delaySync", 2 }, { "delayTime", 0.68f }, { "delayFb", 0.3f },
            { "delayMix", 0.22f }, { "delayTone", 0.45f }, { "reverbOn", 1 }, { "reverbType", 1 }, { "reverbMix", 0.14f },
            { "eqOn", 1 }, { "eq4", 2.5f }, { "eq5", 1.5f }, { "cabLoCut", 0.5f }, { "cabHiCut", 0.65f } } },   // cuts at 90 Hz and 9 kHz

        // --- Clean and crunch channels
        { "Clean & Crunch", "Fade to Clean", 5.0f,        // chorused clean intro
          { { "channel", 0 }, { "gain", 4.5f }, { "bass", 5.5f }, { "mid", 4.0f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "master", 5.5f }, { "cabA", 1 }, { "gate", 0.1f }, { "gateMode", 1 }, { "compOn", 1 }, { "compSustain", 0.5f },
            { "chorusOn", 1 }, { "chorusRate", 0.3f }, { "chorusDepth", 0.5f }, { "chorusMix", 0.55f },
            { "reverbOn", 1 }, { "reverbType", 2 }, { "reverbMix", 0.24f }, { "reverbDecay", 0.4f },
            { "micA", 2 }, { "micPosA", 0.45f }, { "micDistA", 0.25f } } },   // condenser, off the cap, three inches back
        { "Clean & Crunch", "Frostbitten Arpeggio", 3.5f, // cold clean interlude lost in tape echo and a cathedral
          { { "channel", 0 }, { "gain", 5.0f }, { "bass", 4.5f }, { "mid", 4.5f }, { "treble", 7.0f }, { "presence", 6.5f },
            { "master", 5.5f }, { "cabA", 5 }, { "gate", 0.1f }, { "gateMode", 1 }, { "compOn", 1 }, { "compSustain", 0.4f },
            { "delayOn", 1 }, { "delayMode", 1 }, { "delayTime", 0.66f }, { "delayFb", 0.42f }, { "delayMix", 0.3f },
            { "reverbOn", 1 }, { "reverbType", 3 }, { "reverbMix", 0.34f }, { "reverbDecay", 0.45f }, { "reverbTone", 0.45f },
            { "micA", 2 }, { "micDistA", 0.5f } } },                           // condenser six inches back, for air
        { "Clean & Crunch", "Iron Gallop", 1.0f,          // classic heavy metal rhythm crunch
          { { "channel", 1 }, { "gain", 7.0f }, { "bass", 5.0f }, { "mid", 6.5f }, { "treble", 6.5f }, { "presence", 6.0f },
            { "tube", 1 }, { "feedback", 0.45f }, { "cabA", 1 }, { "gate", 0.3f },
            { "cabB", 1 }, { "micB", 1 }, { "micPosB", 0.5f }, { "micDistB", 0.3f }, { "cabMix", 0.35f } } },   // a ribbon blended under the dynamic
        { "Clean & Crunch", "Sabbath Sludge", -0.5f,       // loose, saturated doom crunch
          { { "channel", 1 }, { "mod", 1 }, { "gain", 8.5f }, { "bass", 7.0f }, { "mid", 6.0f }, { "treble", 5.0f },
            { "presence", 4.5f }, { "depth", 7.0f }, { "tube", 2 }, { "sag", 0.7f }, { "bias", 0.6f }, { "feedback", 0.3f },
            { "cabA", 3 }, { "gate", 0.2f }, { "gateMode", 1 },
            { "micA", 1 }, { "micPosA", 0.6f }, { "cabHiCut", 0.55f } } },     // ribbon towards the edge, high cut at 7 kHz
    };
    return p;
}
} // namespace

//==============================================================================
Layout LeviathanProcessor::createLayout()
{
    Layout l;
    addDb (l, "input", "Input");
    addDb (l, "output", "Output");

    addChoice (l, "channel", "Channel", { "Clean", "Crunch", "Lead" }, 2);
    addChoice (l, "transpose", "Transpose", transposeNames(), 12);
    addKnob (l, "gain", "Preamp Gain", 6.5f);
    addKnob (l, "bass", "Bass", 5.5f);
    addKnob (l, "mid", "Middle", 5.0f);
    addKnob (l, "treble", "Treble", 6.0f);
    addKnob (l, "master", "Master Volume", 5.0f);
    addKnob (l, "presence", "Presence", 5.5f);
    addKnob (l, "depth", "Depth", 5.5f);

    addSwitch (l, "punish", "Punish", false);
    addSwitch (l, "boost", "+10dB", false);
    addSwitch (l, "low", "+Low", false);
    addUnit (l, "gate", "Suppressor Threshold", 0.3f, decibels (-80.0f, -30.0f, 0.0f));
    addSwitch (l, "gateOn", "Suppressor", true);
    addUnit (l, "gateDecay", "Suppressor Decay", 0.54f, { [] (float v) { return lev::Suppressor::decayMs (v); }, "ms" });
    addChoice (l, "gateMode", "Suppressor Mode", { "Gate", "Suppress" }, 0);

    addChoice (l, "odVoice", "Overdrive Voice", { "Mid Hump", "Tight", "Chainsaw", "Rodent" }, 0);
    addUnit (l, "odDrive", "Overdrive Drive", 0.5f, percent);
    addUnit (l, "odTone", "Overdrive Tone", 0.7f, percent);
    addUnit (l, "odLevel", "Overdrive Level", 0.5f, decibels (-6.0f, 18.0f));

    addSwitch (l, "phaserOn", "Phaser", false);
    addChoice (l, "phaserPos", "Phaser Position", { "Pre Amp", "Post Cab" }, 0);
    addChoice (l, "phaserStages", "Phaser Stages", { "4 Stage", "8 Stage" }, 0);
    addUnit (l, "phaserRate", "Phaser Rate", 0.35f, { [] (float v) { return lev::Phaser::rateFromUnit (v); }, "Hz" });
    addUnit (l, "phaserDepth", "Phaser Depth", 0.7f, percent);
    addUnit (l, "phaserFb", "Phaser Feedback", 0.3f, percent);
    addUnit (l, "phaserMix", "Phaser Mix", 1.0f, percent);

    addSwitch (l, "reverbOn", "Reverb", false);
    addChoice (l, "reverbType", "Reverb Type", { "Room", "Plate", "Hall", "Cathedral" }, 1);
    addUnit (l, "reverbMix", "Reverb Mix", 0.25f, percent);
    addUnit (l, "reverbDecay", "Reverb Decay", 0.5f, percent);            // its seconds depend on the type
    addUnit (l, "reverbPre", "Reverb Pre-Delay", 0.1f, { [] (float v) { return 200.0f * v; }, "ms" });
    addUnit (l, "reverbTone", "Reverb Tone", 0.5f, percent);
    addSwitch (l, "mod", "Mod", false);

    addSwitch (l, "compOn", "Compressor", false);
    addUnit (l, "compSustain", "Compressor Sustain", 0.5f, percent);
    addUnit (l, "compAttack", "Compressor Attack", 0.4f, { [] (float v) { return lev::Compressor::attackMs (v); }, "ms" });
    addUnit (l, "compLevel", "Compressor Level", 0.5f, decibels (-12.0f, 12.0f));
    addUnit (l, "compBlend", "Compressor Blend", 1.0f, percent);

    addSwitch (l, "eqOn", "Equaliser", false);
    for (int i = 0; i < lev::GraphicEq::numBands; ++i)
        addBandDb (l, "eq" + juce::String (i), "Equaliser " + bandName (i));
    addBandDb (l, "eqLevel", "Equaliser Level");

    addSwitch (l, "chorusOn", "Chorus", false);
    addChoice (l, "chorusMode", "Chorus Mode", { "Classic", "Tri" }, 0);
    addUnit (l, "chorusRate", "Chorus Rate", 0.35f, { [] (float v) { return lev::Chorus::rateFromUnit (v); }, "Hz" });
    addUnit (l, "chorusDepth", "Chorus Depth", 0.5f, percent);
    addUnit (l, "chorusMix", "Chorus Mix", 0.5f, percent);
    addUnit (l, "chorusTone", "Chorus Tone", 0.6f, percent);

    addSwitch (l, "delayOn", "Delay", false);
    addChoice (l, "delayMode", "Delay Mode", { "Digital", "Tape", "Ping Pong" }, 0);
    addChoice (l, "delaySync", "Delay Sync", { "Free", "1/4", "1/8 Dotted", "1/8", "1/8 Triplet", "1/16" }, 0);
    addUnit (l, "delayTime", "Delay Time", 0.65f, { [] (float v) { return lev::Delay::timeFromUnit (v); }, "ms" });
    addUnit (l, "delayFb", "Delay Feedback", 0.35f, percent);
    addUnit (l, "delayMix", "Delay Mix", 0.25f, percent);
    addUnit (l, "delayTone", "Delay Tone", 0.5f, percent);

    addChoice (l, "tube", "Power Tubes", { "6L6", "EL34", "KT88" }, 0);
    addUnit (l, "bias", "Bias", 0.5f, percent);
    addUnit (l, "sag", "Sag", 0.3f, percent);
    addUnit (l, "feedback", "Feedback", 0.5f, percent);
    addUnit (l, "snarl", "Snarl", 0.3f, percent);
    addSwitch (l, "poweramp", "Power Amp", true);

    addUnit (l, "amplitude", "Amplitude", 0.5f, decibels (-12.0f, 12.0f));
    addChoice (l, "cabA", "Cabinet A", cabNames(), 0);
    addChoice (l, "cabB", "Cabinet B", cabNames(), 1);
    addUnit (l, "cabMix", "Cabinet Mix", 0.0f, percent);                   // 0 % all cabinet A .. 100 % all cabinet B
    addUnit (l, "resA", "Resonance A", 0.5f, decibels (-8.0f, 8.0f));
    addUnit (l, "resB", "Resonance B", 0.5f, decibels (-8.0f, 8.0f));
    addSwitch (l, "irBypass", "IR Bypass", false);

    const juce::StringArray mics { "Dynamic", "Ribbon", "Condenser" };
    const Scale inches { [] (float v) { return lev::MicSetup::inches (v); }, "in" };
    addChoice (l, "micA", "Mic A", mics, 0);
    addUnit (l, "micPosA", "Mic A Position", 0.3f, percent);     // 0 % dust cap .. 100 % edge of the cone
    addUnit (l, "micDistA", "Mic A Distance", 0.1f, inches);
    addChoice (l, "micB", "Mic B", mics, 0);
    addUnit (l, "micPosB", "Mic B Position", 0.3f, percent);
    addUnit (l, "micDistB", "Mic B Distance", 0.1f, inches);
    addUnit (l, "cabLoCut", "Cabinet Low Cut", 0.0f, { [] (float v) { return lev::CutFilter::lowCutHz (v); }, "Hz", 0.0f });
    addUnit (l, "cabHiCut", "Cabinet High Cut", 1.0f, { [] (float v) { return lev::CutFilter::highCutHz (v); }, "Hz", 1.0f });
    addSwitch (l, "cabPhaseB", "Cabinet B Polarity Invert", false);

    addSwitch (l, "punch", "Punch", false);
    addChoice (l, "routing", "Routing", { "Mono", "Stereo", "Wide" }, 0);
    addChoice (l, "os", "Oversampling", { "1x", "2x", "4x", "8x" }, 2);
    addSwitch (l, "bypass", "Bypass", false);
    return l;
}

LeviathanProcessor::LeviathanProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Leviathan", createLayout())
{
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter ("bypass"));

    for (size_t i = 0; i < oversamplers.size(); ++i)
        oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
            2, i + 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);

    for (auto& d : cabDirty)
        d = false;
    for (auto& f : cabFromFile)
        f = false;

    startTimerHz (15);
}

LeviathanProcessor::~LeviathanProcessor() { stopTimer(); }

bool LeviathanProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const bool inOk = in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk && out.size() >= in.size();
}

//==============================================================================
void LeviathanProcessor::prepareToPlay (double newSampleRate, int samplesPerBlock)
{
    sampleRate = newSampleRate;
    maxBlock = juce::jmax (16, samplesPerBlock);

    for (auto& os : oversamplers)
    {
        os->initProcessing ((size_t) maxBlock);
        os->reset();
    }
    activeFactorIndex = -1;

    for (auto& sup : suppressors)
        sup.prepare ((float) sampleRate, maxBlock);
    phaserPost[0].prepare ((float) sampleRate);
    phaserPost[1].prepare ((float) sampleRate, lev::kPi * 0.5f);   // quarter-cycle offset for stereo movement
    reverb.prepare ((float) sampleRate);
    reverbWasOn = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        transposers[(size_t) ch].prepare ((float) sampleRate);
        compressors[(size_t) ch].prepare ((float) sampleRate);
        graphicEqs[(size_t) ch].prepare ((float) sampleRate);
    }
    chorus.prepare ((float) sampleRate);
    delay.prepare ((float) sampleRate);
    chorusWasOn = delayWasOn = false;
    tuner.prepare (sampleRate);
    click.prepare (sampleRate);
    clickWasOn = false;

    const juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlock, 2 };
    for (auto& c : cabs)
    {
        c.prepare (spec);
        c.reset();
    }
    loadCab (0);
    loadCab (1);

    for (auto& slot : cabRes)
        for (auto& b : slot)
            b.reset();
    for (int ch = 0; ch < 2; ++ch)
    {
        punchLow[(size_t) ch].reset();
        punchHigh[(size_t) ch].reset();
        punchLow[(size_t) ch].peak ((float) sampleRate, 105.0f, 1.0f, 3.5f);
        punchHigh[(size_t) ch].peak ((float) sampleRate, 2400.0f, 0.9f, 2.5f);
    }

    widener.prepare (sampleRate);
    work.setSize (2, maxBlock);
    cabB.setSize (2, maxBlock);

    // The convolver normalises each impulse response by its energy, which grows with the sample rate.
    rateTrim = (float) std::sqrt (48000.0 / sampleRate);

    for (auto* s : { &inGain, &outGain, &cabLevel, &cabMix, &cabPolarity })
        s->reset (sampleRate, 0.03);
    inGain.setCurrentAndTargetValue (lev::dbToGain (raw ("input")));
    outGain.setCurrentAndTargetValue (lev::dbToGain (raw ("output")));
    cabLevel.setCurrentAndTargetValue (lev::dbToGain ((raw ("amplitude") - 0.5f) * 24.0f) * rateTrim);
    cabMix.setCurrentAndTargetValue (raw ("cabMix"));
    cabPolarity.setCurrentAndTargetValue (raw ("cabPhaseB") > 0.5f ? -1.0f : 1.0f);
    loCutWasOn = hiCutWasOn = false;
    cutGlide = 1.0f - std::exp (-32.0f / (0.015f * (float) sampleRate));

    timerCallback();
}

lev::MicSetup LeviathanProcessor::micSetup (int slot) const
{
    lev::MicSetup mic;
    mic.type = (int) raw (slot == 0 ? "micA" : "micB");
    mic.position = raw (slot == 0 ? "micPosA" : "micPosB");
    mic.distance = raw (slot == 0 ? "micDistA" : "micDistB");
    return mic;
}

void LeviathanProcessor::loadCab (int slot)
{
    const int index = (int) raw (slot == 0 ? "cabA" : "cabB");
    const auto mic = micSetup (slot);
    const bool fromFile = index == userCabIndex() && userIR[(size_t) slot].existsAsFile();
    loadedCab[(size_t) slot] = index;
    loadedMic[(size_t) slot] = mic;
    cabFromFile[(size_t) slot] = fromFile;
    cabDirty[(size_t) slot] = false;
    auto& conv = cabs[(size_t) slot];
    using C = juce::dsp::Convolution;

    if (fromFile)
        conv.loadImpulseResponse (userIR[(size_t) slot], C::Stereo::no, C::Trim::yes, 0, C::Normalise::yes);
    else
        conv.loadImpulseResponse (lev::makeCabIR (index == userCabIndex() ? 0 : index, sampleRate, mic), sampleRate,
                                  C::Stereo::no, C::Trim::no, C::Normalise::yes);
}

void LeviathanProcessor::setUserIR (int slot, const juce::File& file)
{
    userIR[(size_t) slot] = file;
    cabDirty[(size_t) slot] = true;
}

void LeviathanProcessor::timerCallback()
{
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto i = (size_t) slot;
        const bool micMoved = ! cabFromFile[i].load() && ! micSetup (slot).matches (loadedMic[i]);
        if (cabDirty[i].load() || (int) raw (slot == 0 ? "cabA" : "cabB") != loadedCab[i] || micMoved)
            loadCab (slot);
    }

    const int factor = (int) raw ("os");
    const int latency = factor == 0 ? 0 : juce::roundToInt (oversamplers[(size_t) factor - 1]->getLatencyInSamples());
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

//==============================================================================
void LeviathanProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    const int total = buffer.getNumSamples();

    if (numIn == 0 || numOut == 0)
        return;
    ++audioBlocks;

    float tempo = 0.0f;   // stays 0 when the host has none to give (the standalone app, some editors)
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
            if (const auto bpm = pos->getBpm())
                if (*bpm > 0.0)
                    tempo = (float) juce::jlimit (20.0, 400.0, *bpm);
    hostTempo = tempo;

    if (bypassParam->get())
    {
        if (calibrating.load())   // calibration still hears the guitar in standby, as the amp would get it
        {
            const bool summed = numIn == 2 && (int) raw ("routing") != 1;
            float peak = summed ? 0.0f : buffer.getMagnitude (0, total);
            for (int i = 0; summed && i < total; ++i)
                peak = juce::jmax (peak, std::abs (0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i))));
            if (! summed && numIn == 2)
                peak = juce::jmax (peak, buffer.getMagnitude (1, total));
            calPeak = juce::jmax (calPeak.load(), peak);
        }
        if (tunerOn.load())
            tuner.push (buffer.getReadPointer (0), total);   // the tuner still works in standby
        if (numIn == 1 && numOut == 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, total);
        outputLevel = 0.0f;
        inputLevel = 0.0f;
        meterOut = 0.0f;
        addClick (buffer, numOut);
        return;
    }

    for (int offset = 0; offset < total; offset += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - offset);
        work.copyFrom (0, 0, buffer, 0, offset, n);
        work.copyFrom (1, 0, buffer, numIn > 1 ? 1 : 0, offset, n);

        processChunk (work.getArrayOfWritePointers(), numIn, n);

        if (numOut > 1)
        {
            buffer.copyFrom (0, offset, work, 0, 0, n);
            buffer.copyFrom (1, offset, work, 1, 0, n);
        }
        else
        {
            buffer.copyFrom (0, offset, work, 0, 0, n);
            buffer.addFrom (0, offset, work, 1, 0, n);
            buffer.applyGain (0, offset, n, 0.5f);
        }
    }
    addClick (buffer, numOut);
}

// The metronome goes on top of the finished output, past the meters and the tuner's mute.
void LeviathanProcessor::addClick (juce::AudioBuffer<float>& buffer, int numOut)
{
    const bool on = clickOn.load();
    const bool tapped = clickRestart.exchange (false);   // taken every block, so a tap made earlier cannot act later
    if (on)
    {
        if (! clickWasOn)
            click.restart (0.0);                      // the first tick lands as the switch goes on
        else if (tapped)
            click.restart (1.0);                      // the next tick falls a beat after the last tap
        beats += (juce::uint32) click.process (buffer.getArrayOfWritePointers(), juce::jmin (numOut, buffer.getNumChannels()),
                                                buffer.getNumSamples(), getTempo());
    }
    clickWasOn = on;
}

void LeviathanProcessor::beginInputCalibration()
{
    calPeak = 0.0f;
    calibrating = true;
}

bool LeviathanProcessor::finishInputCalibration()
{
    if (! calibrating.exchange (false))
        return false;
    const float peak = calPeak.load();
    if (peak < lev::dbToGain (-50.0f))
        return false;   // no guitar to go by

    if (auto* input = apvts.getParameter ("input"))
    {
        const float wanted = calibrationTargetDb - juce::Decibels::gainToDecibels (peak);
        input->beginChangeGesture();
        input->setValueNotifyingHost (input->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, wanted)));
        input->endChangeGesture();
    }
    return true;
}

void LeviathanProcessor::setTempo (float bpm)
{
    ownTempo = juce::jlimit (lev::TapTempo::minBpm, lev::TapTempo::maxBpm, bpm);
}

void LeviathanProcessor::tapTempo (double nowMs)
{
    const float bpm = taps.tap (nowMs);
    if (bpm > 0.0f)
    {
        setTempo (bpm);
        clickRestart = true;
    }
}

void LeviathanProcessor::processChunk (float* const* io, int numIn, int n)
{
    const int routing = (int) raw ("routing");                  // 0 mono, 1 stereo, 2 wide
    const int ampCh = (routing == 1 && numIn == 2) ? 2 : 1;

    if (ampCh == 1 && numIn == 2)
        for (int i = 0; i < n; ++i)
            io[0][i] = 0.5f * (io[0][i] + io[1][i]);

    // --- Input gain + gate (base rate)
    inGain.setTargetValue (lev::dbToGain (raw ("input")));
    float inPeak = 0.0f, rawPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = inGain.getNextValue();
        for (int ch = 0; ch < ampCh; ++ch)
        {
            rawPeak = juce::jmax (rawPeak, std::abs (io[ch][i]));
            io[ch][i] *= g;
            inPeak = juce::jmax (inPeak, std::abs (io[ch][i]));
        }
    }
    const float meterDecay = std::exp (-(float) n / (0.3f * (float) sampleRate));
    inputLevel = juce::jmax (inPeak, inputLevel.load() * meterDecay);
    if (calibrating.load())
        calPeak = juce::jmax (calPeak.load(), rawPeak);

    const bool tuning = tunerOn.load();
    if (tuning)
        tuner.push (io[0], n);

    const int semitones = (int) raw ("transpose") - 12;
    for (int ch = 0; ch < ampCh; ++ch)
    {
        auto& tr = transposers[(size_t) ch];
        tr.setSemitones (semitones);
        for (int i = 0; i < n; ++i)
            io[ch][i] = tr.process (io[ch][i]);
    }

    lev::Suppressor::Params sp;
    sp.threshold = raw ("gateOn") > 0.5f ? raw ("gate") : 0.0f;
    sp.decay = raw ("gateDecay");
    sp.expander = raw ("gateMode") > 0.5f;
    float reduction = 1.0f;
    for (int ch = 0; ch < ampCh; ++ch)
        reduction = juce::jmin (reduction, suppressors[(size_t) ch].process (io[ch], n, sp));
    gateReduction = reduction;

    float squeeze = 1.0f;
    if (raw ("compOn") > 0.5f)
    {
        lev::Compressor::Params cp;
        cp.sustain = raw ("compSustain");     cp.attack = raw ("compAttack");
        cp.level = raw ("compLevel");         cp.blend = raw ("compBlend");
        for (int ch = 0; ch < ampCh; ++ch)
            squeeze = juce::jmin (squeeze, compressors[(size_t) ch].process (io[ch], n, cp));
    }
    compReduction = squeeze;

    // --- Pedals in front of the amp
    const bool odOn = raw ("punish") > 0.5f;
    lev::Overdrive::Params op;
    op.voice = (int) raw ("odVoice");     op.drive = raw ("odDrive");
    op.tone = raw ("odTone");             op.level = raw ("odLevel");
    op.boost = raw ("boost") > 0.5f;      op.low = raw ("low") > 0.5f;

    const bool phaserOn = raw ("phaserOn") > 0.5f, phaserPost_ = raw ("phaserPos") > 0.5f;
    lev::Phaser::Params pp;
    pp.stages = raw ("phaserStages") > 0.5f ? 8 : 4;
    pp.rateHz = lev::Phaser::rateFromUnit (raw ("phaserRate"));
    pp.depth = raw ("phaserDepth");       pp.feedback = raw ("phaserFb");
    pp.mix = raw ("phaserMix");

    // --- Amp (oversampled)
    lev::AmpParams p;
    p.gain = raw ("gain") / 11.0f;       p.bass = raw ("bass") / 11.0f;
    p.mid = raw ("mid") / 11.0f;         p.treble = raw ("treble") / 11.0f;
    p.master = raw ("master") / 11.0f;   p.presence = raw ("presence") / 11.0f;
    p.depth = raw ("depth") / 11.0f;
    p.bias = raw ("bias");               p.sag = raw ("sag");
    p.feedback = raw ("feedback");       p.snarl = raw ("snarl");
    p.mod = raw ("mod") > 0.5f;
    p.powerAmp = raw ("poweramp") > 0.5f;
    p.tube = (int) raw ("tube");
    p.channel = (int) raw ("channel");

    const int factorIndex = (int) raw ("os");
    if (factorIndex != activeFactorIndex)
    {
        activeFactorIndex = factorIndex;
        const float osRate = (float) sampleRate * (float) (1 << factorIndex);
        for (auto& c : cores)
            c.prepare (osRate);
        for (auto& o : overdrives)
            o.prepare (osRate);
        for (auto& ph : phaserPre)
            ph.prepare (osRate);
        if (factorIndex > 0)
            oversamplers[(size_t) factorIndex - 1]->reset();
    }

    for (int ch = 0; ch < ampCh; ++ch)
    {
        cores[(size_t) ch].update (p);
        overdrives[(size_t) ch].update (op);
    }

    juce::dsp::AudioBlock<float> block (io, (size_t) ampCh, (size_t) n);
    auto* os = factorIndex > 0 ? oversamplers[(size_t) factorIndex - 1].get() : nullptr;
    auto up = os != nullptr ? os->processSamplesUp (block) : block;

    for (int ch = 0; ch < ampCh; ++ch)
    {
        auto* d = up.getChannelPointer ((size_t) ch);
        auto& core = cores[(size_t) ch];
        auto& od = overdrives[(size_t) ch];
        auto& ph = phaserPre[(size_t) ch];
        const auto& gate = suppressors[(size_t) ch].gain;

        for (size_t i = 0; i < up.getNumSamples(); ++i)
        {
            float x = d[i];
            if (odOn)
                x = od.process (x);
            if (phaserOn && ! phaserPost_)
                x = ph.process (x, pp);
            d[i] = core.process (x, gate[i >> factorIndex]);
        }
    }

    if (os != nullptr)
        os->processSamplesDown (block);

    if (raw ("punch") > 0.5f)
        for (int ch = 0; ch < ampCh; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = punchHigh[(size_t) ch].process (punchLow[(size_t) ch].process (io[ch][i]));

    if (raw ("eqOn") > 0.5f)
    {
        float bands[lev::GraphicEq::numBands];
        static const char* const ids[lev::GraphicEq::numBands] = { "eq0", "eq1", "eq2", "eq3", "eq4", "eq5", "eq6", "eq7", "eq8" };
        for (int i = 0; i < lev::GraphicEq::numBands; ++i)
            bands[i] = raw (ids[i]);
        for (int ch = 0; ch < ampCh; ++ch)
        {
            auto& eq = graphicEqs[(size_t) ch];
            eq.update (bands, raw ("eqLevel"));
            for (int i = 0; i < n; ++i)
                io[ch][i] = eq.process (io[ch][i]);
        }
    }

    if (ampCh == 1)
        juce::FloatVectorOperations::copy (io[1], io[0], n);

    // --- Cabinets
    if (raw ("irBypass") < 0.5f)
    {
        const float fs = (float) sampleRate;
        float* const bPtr[2] = { cabB.getWritePointer (0), cabB.getWritePointer (1) };

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& ra = cabRes[0][(size_t) ch];
            auto& rb = cabRes[1][(size_t) ch];
            ra.peak (fs, 110.0f, 1.2f, (raw ("resA") - 0.5f) * 16.0f);
            rb.peak (fs, 110.0f, 1.2f, (raw ("resB") - 0.5f) * 16.0f);
            for (int i = 0; i < n; ++i)
            {
                bPtr[ch][i] = rb.process (io[ch][i]);
                io[ch][i] = ra.process (io[ch][i]);
            }
        }

        juce::dsp::AudioBlock<float> a (io, 2, (size_t) n), b (bPtr, 2, (size_t) n);
        cabs[0].process (juce::dsp::ProcessContextReplacing<float> (a));
        cabs[1].process (juce::dsp::ProcessContextReplacing<float> (b));

        cabMix.setTargetValue (raw ("cabMix"));
        cabLevel.setTargetValue (lev::dbToGain ((raw ("amplitude") - 0.5f) * 24.0f) * rateTrim);
        cabPolarity.setTargetValue (raw ("cabPhaseB") > 0.5f ? -1.0f : 1.0f);   // glides through zero: no click
        for (int i = 0; i < n; ++i)
        {
            const float m = cabMix.getNextValue(), g = cabLevel.getNextValue(), polarity = cabPolarity.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
                io[ch][i] = g * (io[ch][i] + m * (polarity * bPtr[ch][i] - io[ch][i]));
        }

        applyCabFilters (io, n);
    }

    if (routing == 2)
        widener.process (io[0], io[1], n);

    // --- Pedals after the cabinet
    if (phaserOn && phaserPost_)
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = phaserPost[(size_t) ch].process (io[ch][i], pp);

    if (raw ("chorusOn") > 0.5f)
    {
        lev::Chorus::Params cp;
        cp.mode = (int) raw ("chorusMode");   cp.rateHz = lev::Chorus::rateFromUnit (raw ("chorusRate"));
        cp.depth = raw ("chorusDepth");       cp.mix = raw ("chorusMix");
        cp.tone = raw ("chorusTone");
        chorus.process (io[0], io[1], n, cp);
        chorusWasOn = true;
    }
    else if (chorusWasOn)
    {
        chorus.reset();
        chorusWasOn = false;
    }

    if (raw ("delayOn") > 0.5f)
    {
        lev::Delay::Params dp;
        const int sync = (int) raw ("delaySync");
        dp.mode = (int) raw ("delayMode");
        dp.timeMs = sync == 0 ? lev::Delay::timeFromUnit (raw ("delayTime"))
                              : 60000.0f / getTempo() * lev::Delay::syncBeats (sync);
        dp.feedback = raw ("delayFb");        dp.mix = raw ("delayMix");
        dp.tone = raw ("delayTone");
        delay.process (io[0], io[1], n, dp);
        delayWasOn = true;
    }
    else if (delayWasOn)
    {
        delay.reset();
        delayWasOn = false;
    }

    if (raw ("reverbOn") > 0.5f)
    {
        lev::Reverb::Params rp;
        rp.type = (int) raw ("reverbType");   rp.mix = raw ("reverbMix");
        rp.decay = raw ("reverbDecay");       rp.preDelay = raw ("reverbPre");
        rp.tone = raw ("reverbTone");
        reverb.process (io[0], io[1], n, rp);
        reverbWasOn = true;
    }
    else if (reverbWasOn)
    {
        reverb.reset();
        reverbWasOn = false;
    }

    // --- Output
    outGain.setTargetValue (lev::dbToGain (raw ("output")));
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        io[0][i] *= g;
        io[1][i] *= g;
        peak = juce::jmax (peak, std::abs (io[0][i]), std::abs (io[1][i]));
    }
    if (tuning && tunerMute.load())   // tune in silence
    {
        juce::FloatVectorOperations::clear (io[0], n);
        juce::FloatVectorOperations::clear (io[1], n);
        peak = 0.0f;
    }
    outputLevel = juce::jmax (peak, outputLevel.load() * 0.9f);
    meterOut = juce::jmax (peak, meterOut.load() * meterDecay);
}

// Low and high cut after the cabinet blend. Each is skipped altogether at its Off end; between settings the
// corner glides, with the coefficients refreshed every 32 samples.
void LeviathanProcessor::applyCabFilters (float* const* io, int n)
{
    const float loTarget = raw ("cabLoCut"), hiTarget = raw ("cabHiCut");
    const bool loOn = lev::CutFilter::lowCutOn (loTarget), hiOn = lev::CutFilter::highCutOn (hiTarget);

    if (loOn && ! loCutWasOn)
    {
        loCutNow = loTarget;
        for (auto& f : cabLoCut) { f.reset(); f.set (true, sampleRate, lev::CutFilter::lowCutHz (loCutNow)); }
    }
    if (hiOn && ! hiCutWasOn)
    {
        hiCutNow = hiTarget;
        for (auto& f : cabHiCut) { f.reset(); f.set (false, sampleRate, lev::CutFilter::highCutHz (hiCutNow)); }
    }
    loCutWasOn = loOn;
    hiCutWasOn = hiOn;
    if (! loOn && ! hiOn)
        return;

    const auto glide = [this] (float& now, float target)
    {
        if (std::abs (target - now) < 1.0e-6f)
            return false;
        now += cutGlide * (target - now);
        if (std::abs (target - now) < 1.0e-4f)
            now = target;
        return true;
    };

    for (int start = 0; start < n; start += 32)
    {
        const int end = juce::jmin (n, start + 32);
        if (loOn && glide (loCutNow, loTarget))
            for (auto& f : cabLoCut) f.set (true, sampleRate, lev::CutFilter::lowCutHz (loCutNow));
        if (hiOn && glide (hiCutNow, hiTarget))
            for (auto& f : cabHiCut) f.set (false, sampleRate, lev::CutFilter::highCutHz (hiCutNow));

        for (size_t ch = 0; ch < 2; ++ch)
            for (int i = start; i < end; ++i)
            {
                float x = io[ch][i];
                if (loOn) x = cabLoCut[ch].process (x);
                if (hiOn) x = cabHiCut[ch].process (x);
                io[ch][i] = x;
            }
    }
}

//==============================================================================
int LeviathanProcessor::getNumPrograms() { return (int) presets().size(); }

const juce::String LeviathanProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? presets()[(size_t) index].name : juce::String();
}

juce::String LeviathanProcessor::getProgramGenre (int index) const
{
    return juce::isPositiveAndBelow (index, (int) presets().size()) ? presets()[(size_t) index].genre : juce::String();
}

void LeviathanProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;

    currentProgram = index;
    currentUserPreset.clear();
    resetToneParameters();

    const auto& preset = presets()[(size_t) index];
    for (auto& [id, value] : preset.values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));

    // The level trim rides on the cabinet level, on top of whatever the preset set there (24 dB across its travel).
    if (auto* level = apvts.getParameter ("amplitude"))
        level->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, level->getValue() + preset.trimDb / 24.0f));
    ++presetStamp;
}

float LeviathanProcessor::getProgramTrimDb (int index) const
{
    return juce::isPositiveAndBelow (index, (int) presets().size()) ? presets()[(size_t) index].trimDb : 0.0f;
}

void LeviathanProcessor::resetToneParameters()
{
    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (! isGlobalParam (rp->getParameterID()))
                rp->setValueNotifyingHost (rp->getDefaultValue());
}

//==============================================================================
juce::File LeviathanProcessor::getUserPresetDir()
{
    if (presetDirOverride != juce::File())
        return presetDirOverride;
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Presets/Leviathan Audio/Leviathan");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Leviathan/Presets");
   #endif
}

void LeviathanProcessor::setUserPresetDir (const juce::File& dir) { presetDirOverride = dir; }

juce::StringArray LeviathanProcessor::getUserPresetNames()
{
    juce::StringArray names;
    for (const auto& f : getUserPresetDir().findChildFiles (juce::File::findFiles, false, "*.levpreset"))
        names.add (f.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

static juce::File userPresetFile (const juce::String& name)
{
    return LeviathanProcessor::getUserPresetDir().getChildFile (juce::File::createLegalFileName (name.trim()) + ".levpreset");
}

bool LeviathanProcessor::saveUserPreset (const juce::String& name)
{
    const auto file = userPresetFile (name);
    if (file.getFileNameWithoutExtension().isEmpty() || ! file.getParentDirectory().createDirectory().wasOk())
        return false;

    juce::XmlElement xml ("LeviathanPreset");
    xml.setAttribute ("version", 1);
    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
            if (! isGlobalParam (rp->getParameterID()))
            {
                auto* e = xml.createNewChildElement ("PARAM");
                e->setAttribute ("id", rp->getParameterID());
                e->setAttribute ("value", (double) rp->convertFrom0to1 (rp->getValue()));
            }
    xml.setAttribute ("irA", userIR[0].getFullPathName());
    xml.setAttribute ("irB", userIR[1].getFullPathName());

    if (! xml.writeTo (file))
        return false;
    currentUserPreset = file.getFileNameWithoutExtension();
    ++presetStamp;
    return true;
}

bool LeviathanProcessor::loadUserPreset (const juce::String& name)
{
    const auto xml = juce::parseXML (userPresetFile (name));
    if (xml == nullptr || ! xml->hasTagName ("LeviathanPreset"))
        return false;

    resetToneParameters();   // anything the file predates falls back to its default
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id");
        if (auto* rp = apvts.getParameter (id))
            if (! isGlobalParam (id))
                rp->setValueNotifyingHost (rp->convertTo0to1 ((float) e->getDoubleAttribute ("value")));
    }
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto path = xml->getStringAttribute (slot == 0 ? "irA" : "irB");
        setUserIR (slot, path.isNotEmpty() ? juce::File (path) : juce::File());
    }
    currentUserPreset = userPresetFile (name).getFileNameWithoutExtension();
    ++presetStamp;
    return true;
}

bool LeviathanProcessor::deleteUserPreset (const juce::String& name)
{
    const auto file = userPresetFile (name);
    if (! file.existsAsFile() || ! file.deleteFile())
        return false;
    if (currentUserPreset == file.getFileNameWithoutExtension())
        currentUserPreset.clear();
    ++presetStamp;
    return true;
}

void LeviathanProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("irA", userIR[0].getFullPathName(), nullptr);
    state.setProperty ("irB", userIR[1].getFullPathName(), nullptr);
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("userPreset", currentUserPreset, nullptr);
    state.setProperty ("tempo", ownTempo.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void LeviathanProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (! state.isValid())
            return;

        // A session saved by an earlier version knows nothing of the parameters added since: those take their
        // defaults (which leave the sound as that version had it) instead of keeping whatever is set now.
        juce::StringArray known;
        for (const auto& child : state)
            known.add (child.getProperty ("id").toString());

        apvts.replaceState (state);
        for (auto* param : getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
                if (! known.contains (rp->getParameterID()))
                    rp->setValueNotifyingHost (rp->getDefaultValue());

        currentProgram = juce::jlimit (0, getNumPrograms() - 1, (int) state.getProperty ("program", 0));
        currentUserPreset = state.getProperty ("userPreset").toString();
        setTempo ((float) (double) state.getProperty ("tempo", 120.0));
        ++presetStamp;
        for (int slot = 0; slot < 2; ++slot)
        {
            const auto path = state.getProperty (slot == 0 ? "irA" : "irB").toString();
            setUserIR (slot, path.isNotEmpty() ? juce::File (path) : juce::File());
        }
    }
}

juce::AudioProcessorEditor* LeviathanProcessor::createEditor() { return new LeviathanEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LeviathanProcessor(); }
