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
    return { id, v010.contains (id) ? 1 : 2 };   // 2: added in 1.0.0
}

// Text typed for a parameter, as a number. "nan" is a number to the parser, and no range limit takes it out again:
// it would go on into the filters as it is, and from there into the sound. It gives the fallback instead.
float numberFromText (const juce::String& text, float fallback)
{
    const float x = text.trim().getFloatValue();
    return std::isnan (x) ? fallback : x;
}

void addKnob (Layout& l, const char* id, const char* name, float def)
{
    l.add (std::make_unique<juce::AudioParameterFloat> (
        pid (id), name, juce::NormalisableRange<float> (0.0f, 11.0f, 0.01f), def,
        juce::AudioParameterFloatAttributes().withValueFromStringFunction ([def] (const juce::String& text) { return numberFromText (text, def); })));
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

// Typed text back to the 0..1 value: "120", "120 Hz", "2.5 kHz", "1.2 s", "off". Text that is no number ("nan")
// gives the fallback.
float unitFromText (const Scale& scale, const juce::String& text, float fallback)
{
    const auto t = text.trim().toLowerCase();
    if (scale.offAt >= 0.0f && t.startsWith ("off"))
        return scale.offAt;

    float x = t.getFloatValue();
    if (std::isnan (x))
        return fallback;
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
                               .withValueFromStringFunction ([scale, def] (const juce::String& text) { return unitFromText (scale, text, def); });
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
            .withValueFromStringFunction ([] (const juce::String& text) { return numberFromText (text, 0.0f); })));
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
// The order is the program number: never insert or reorder, add at the end (see "Added in 1.0.0" below).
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

        // --- Added in 1.0.0. A preset's place in this list is its program number, which hosts and saved sessions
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
    punchWasOn = eqWasOn = postPhaserWasOn = false;
    onStandby = false;
    tuner.prepare (sampleRate);
    tunerWasOn = tuning = false;
    click.prepare (sampleRate);
    clickWasOn = false;

    // The cabinets are built here and now, so the very first block already plays through them: a host may start
    // an offline bounce straight after this call.
    {
        const juce::ScopedLock lock (cabBuildLock);
        cabSpec = { sampleRate, (juce::uint32) maxBlock, 2 };
        for (int slot = 0; slot < 2; ++slot)
        {
            auto& c = cabSlots[(size_t) slot];
            c.state = CabSlot::idle;   // a spare built for the old rate or block size is of no use now
            c.fadePos = 0;
            buildCab (slot, c.conv[(size_t) c.active.load()]);
        }
    }
    cabFadeLength = juce::jmax (1, juce::roundToInt (0.05 * sampleRate));
    cabsCold = true;
    cabsWereIn = false;   // the convolvers are new: there is nothing in them to run out
    cabFlushLeft = 0;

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
    cabFade.setSize (2, maxBlock);
    cabSilent.setSize (2, maxBlock);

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

    // The suppressor and the amp are brought to rest here, off the audio thread, so that the first block starts
    // from silence.
    const AmpSetup setup = ampSetup();
    for (auto& s : suppressors)
        s.rest (setup.suppressor);
    prepareAmp ((int) raw ("os"), setup, true);
    ampCold = true;
    ampFade = 1.0f;
    ampFadeDown = 1.0f / juce::jmax (1.0f, 0.003f * (float) sampleRate);
    ampFadeUp = 1.0f / juce::jmax (1.0f, 0.010f * (float) sampleRate);

    refreshNow();
}

LeviathanProcessor::AmpSetup LeviathanProcessor::ampSetup() const
{
    AmpSetup s;
    s.suppressor.threshold = raw ("gateOn") > 0.5f ? raw ("gate") : 0.0f;
    s.suppressor.decay = raw ("gateDecay");
    s.suppressor.expander = raw ("gateMode") > 0.5f;

    s.overdriveOn = raw ("punish") > 0.5f;
    auto& op = s.overdrive;
    op.voice = (int) raw ("odVoice");     op.drive = raw ("odDrive");
    op.tone = raw ("odTone");             op.level = raw ("odLevel");
    op.boost = raw ("boost") > 0.5f;      op.low = raw ("low") > 0.5f;

    s.phaserOn = raw ("phaserOn") > 0.5f;
    s.phaserPost = raw ("phaserPos") > 0.5f;
    auto& pp = s.phaser;
    pp.stages = raw ("phaserStages") > 0.5f ? 8 : 4;
    pp.rateHz = lev::Phaser::rateFromUnit (raw ("phaserRate"));
    pp.depth = raw ("phaserDepth");       pp.feedback = raw ("phaserFb");
    pp.mix = raw ("phaserMix");
    s.phaserPre = s.phaserOn && ! s.phaserPost;

    auto& p = s.amp;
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
    return s;
}

bool LeviathanProcessor::sameSetup (const AmpSetup& a, const AmpSetup& b)
{
    const auto same = [] (float x, float y) { return juce::exactlyEqual (x, y); };
    const auto& p = a.amp;
    const auto& q = b.amp;
    const auto& o = a.overdrive;
    const auto& r = b.overdrive;
    const auto& f = a.phaser;
    const auto& g = b.phaser;
    const auto& s = a.suppressor;
    const auto& t = b.suppressor;
    return same (s.threshold, t.threshold) && same (s.decay, t.decay) && s.expander == t.expander
        && same (p.gain, q.gain) && same (p.bass, q.bass) && same (p.mid, q.mid) && same (p.treble, q.treble)
        && same (p.master, q.master) && same (p.presence, q.presence) && same (p.depth, q.depth)
        && same (p.bias, q.bias) && same (p.sag, q.sag) && same (p.feedback, q.feedback) && same (p.snarl, q.snarl)
        && p.mod == q.mod && p.powerAmp == q.powerAmp && p.tube == q.tube && p.channel == q.channel
        && o.voice == r.voice && same (o.drive, r.drive) && same (o.tone, r.tone) && same (o.level, r.level)
        && o.boost == r.boost && o.low == r.low
        && f.stages == g.stages && same (f.rateHz, g.rateHz) && same (f.depth, g.depth)
        && same (f.feedback, g.feedback) && same (f.mix, g.mix)
        && a.overdriveOn == b.overdriveOn && a.phaserOn == b.phaserOn && a.phaserPost == b.phaserPost;
}

// Sets the oversampled stages up for an oversampling factor and brings them to rest: every valve at the
// operating point it holds with nothing played. Left as prepare() leaves them, they would start a long way from
// it and the first block would carry a thump (it reached -6 dBFS in 0.1.0).
void LeviathanProcessor::prepareAmp (int factorIndex, const AmpSetup& setup, bool sweepFromTheTop)
{
    activeFactorIndex = factorIndex;
    const float osRate = (float) sampleRate * (float) (1 << factorIndex);
    for (auto& c : cores)
        c.prepare (osRate);
    for (auto& o : overdrives)
        o.prepare (osRate);
    for (auto& ph : phaserPre)
        ph.prepare (osRate, sweepFromTheTop ? 0.0f : ph.sweep());
    if (factorIndex > 0)
        oversamplers[(size_t) factorIndex - 1]->reset();

    for (size_t ch = 0; ch < cores.size(); ++ch)
    {
        auto& core = cores[ch];
        auto& pedal = overdrives[ch];
        core.update (setup.amp);
        pedal.update (setup.overdrive);

        // What the pedals hand the amp with nothing played: nothing, but for a trace from the Chainsaw.
        float rest = setup.overdriveOn ? pedal.settle() : 0.0f;
        if (setup.phaserPre)
            rest = phaserPre[ch].settle (rest, setup.phaser);
        core.settle (rest, suppressors[ch].level());

        core.update (setup.amp);            // puts back the filters that settling let go
        pedal.update (setup.overdrive);
    }
    restSetup = setup;
}

//==============================================================================
// The amp's switches, as the controls stand. With one input, Stereo is the one amp that Mono is: no change at all.
LeviathanProcessor::AmpSwitches LeviathanProcessor::wantedSwitches (int numIn) const
{
    AmpSwitches w;
    w.channel = (int) raw ("channel");
    w.tube = (int) raw ("tube");
    w.powerAmp = raw ("poweramp") > 0.5f;
    w.odOn = raw ("punish") > 0.5f;
    w.odVoice = (int) raw ("odVoice");
    w.phaserPre = raw ("phaserOn") > 0.5f && raw ("phaserPos") < 0.5f;
    w.routing = (int) raw ("routing");
    if (w.routing == 1 && numIn != 2)
        w.routing = 0;
    return w;
}

// ...and as the amp is running with them, put into the settings a block goes by.
void LeviathanProcessor::holdSwitches (AmpSetup& setup) const
{
    setup.amp.channel = live.channel;
    setup.amp.tube = live.tube;
    setup.amp.powerAmp = live.powerAmp;
    setup.overdriveOn = live.odOn;
    setup.overdrive.voice = live.odVoice;
    setup.phaserPre = live.phaserPre;
}

// How many more samples the amp is to run as it is. While one of its switches waits to be taken, the amp's output
// is fading out, and the chunk in which it reaches nothing is cut to end on that very sample: the next one starts
// with the amp set up afresh.
int LeviathanProcessor::samplesToAmpRestart (int numIn) const
{
    if (ampCold || wantedSwitches (numIn) == live)
        return std::numeric_limits<int>::max();
    return juce::jmax (1, (int) std::ceil (ampFade / ampFadeDown - 0.001f));
}

// The amp's output has faded out: the switches that were waiting are taken, and the amp is brought to rest for them.
void LeviathanProcessor::restartAmp (const AmpSwitches& wanted, int numIn)
{
    const auto amps = [numIn] (int routing) { return routing == 1 && numIn == 2 ? 2 : 1; };
    const bool secondAmpStarts = amps (wanted.routing) > amps (live.routing);
    const bool leavesWide = live.routing == 2 && wanted.routing != 2;
    live = wanted;

    AmpSetup setup = ampSetup();
    holdSwitches (setup);
    if (secondAmpStarts)
    {
        // The second amp and everything in front of and behind it have stood still since the routing last left
        // Stereo, holding whatever was sounding then.
        transposers[1].reset();
        suppressors[1].rest (setup.suppressor);
        compressors[1].reset();
        graphicEqs[1].reset();
        punchLow[1].reset();
        punchHigh[1].reset();
        phaserPre[1].follow (phaserPre[0]);   // its sweep takes up beside the first amp's, as the two started out
    }
    if (leavesWide)
        widener.reset();
    prepareAmp (activeFactorIndex, setup);
}

// Audio thread, as the amp goes on standby: nothing is left standing. The amp is brought to rest and every pedal's
// lines are emptied, so that coming off standby starts from silence, as a first block does. Left as they stood,
// they played the end of whatever was sounding when the switch went down, echoes and reverb included, whenever the
// amp next came off standby.
void LeviathanProcessor::putToRest()
{
    const AmpSetup setup = ampSetup();
    for (auto& s : suppressors)
        s.rest (setup.suppressor);
    prepareAmp ((int) raw ("os"), setup);
    ampCold = true;   // the first block off standby takes the settings as they then are
    ampFade = 1.0f;

    for (size_t ch = 0; ch < 2; ++ch)
    {
        transposers[ch].reset();
        compressors[ch].reset();
        graphicEqs[ch].reset();
        punchLow[ch].reset();
        punchHigh[ch].reset();
        phaserPost[ch].rest();
    }
    widener.reset();
    chorus.reset();
    delay.reset();
    reverb.reset();
    chorusWasOn = delayWasOn = reverbWasOn = false;
    punchWasOn = eqWasOn = postPhaserWasOn = false;
    cabsSwitchedOut();
}

lev::MicSetup LeviathanProcessor::micSetup (int slot) const
{
    lev::MicSetup mic;
    mic.type = (int) raw (slot == 0 ? "micA" : "micB");
    mic.position = raw (slot == 0 ? "micPosA" : "micPosB");
    mic.distance = raw (slot == 0 ? "micDistA" : "micDistB");
    return mic;
}

//==============================================================================
// Cabinets. A cabinet is never loaded into a convolver the audio thread is running (JUCE's Convolution forbids
// overlapping load and process calls). Whoever notices that a slot's settings have changed builds the new cabinet
// into that slot's spare convolver, with loadImpulseResponse followed by prepare, which makes JUCE swap the
// response in on the spot instead of on its loader thread. The audio thread then fades the spare in and the two
// convolvers swap roles. The builder is the timer on the message thread while audio runs live, and the audio
// thread itself during an offline bounce, where it happens exactly at the block in which the setting changed.
bool LeviathanProcessor::readImpulseResponse (const juce::File& file, juce::AudioBuffer<float>& ir, double& fileRate)
{
    if (! file.existsAsFile())
        return false;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::unique_ptr<juce::InputStream> (file.createInputStream())));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return false;

    const int length = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (maxIrSeconds * reader->sampleRate));
    ir.setSize (juce::jlimit (1, 2, (int) reader->numChannels), length);
    if (! reader->read (ir.getArrayOfWritePointers(), ir.getNumChannels(), 0, length))
        return false;
    fileRate = reader->sampleRate;

    // The convolver trims away everything under -80 dB; of a file with nothing louder, nothing would be left.
    return ir.getMagnitude (0, 0, length) >= 1.0e-4f;
}

void LeviathanProcessor::setUserIR (int slot, const juce::File& file)
{
    auto& c = cabSlots[(size_t) slot];
    {
        const juce::ScopedLock lock (irLock);
        c.userIR = file;
    }
    ++c.irStamp;
}

juce::File LeviathanProcessor::getUserIR (int slot) const
{
    const juce::ScopedLock lock (irLock);
    return cabSlots[(size_t) slot].userIR;
}

bool LeviathanProcessor::userIRFailed (int slot) const
{
    // Only once the cabinet has been built for the settings as they are now: a file chosen a moment ago and not yet
    // loaded has not failed.
    const auto& c = cabSlots[(size_t) slot];
    return ! cabIsStale (slot) && c.builtCab.load() == userCabIndex() && ! c.fromFile.load() && getUserIR (slot) != juce::File();
}

bool LeviathanProcessor::cabIsStale (int slot) const
{
    const auto& c = cabSlots[(size_t) slot];
    if ((int) raw (slot == 0 ? "cabA" : "cabB") != c.builtCab.load() || c.irStamp.load() != c.builtStamp.load())
        return true;
    if (c.fromFile.load())
        return false;   // a file has its microphone in it

    lev::MicSetup built;
    built.type = c.builtMicType.load();
    built.position = c.builtMicPos.load();
    built.distance = c.builtMicDist.load();
    return ! micSetup (slot).matches (built);
}

// Builds the cabinet a slot's settings ask for into a convolver that nobody is playing, ready to sound from its
// first sample. Called with cabBuildLock held.
void LeviathanProcessor::buildCab (int slot, juce::dsp::Convolution& conv)
{
    auto& c = cabSlots[(size_t) slot];
    const int index = (int) raw (slot == 0 ? "cabA" : "cabB");
    const int stamp = c.irStamp.load();   // read before the file name: a file set meanwhile then shows as newer
    const auto mic = micSetup (slot);
    const double rate = cabSpec.sampleRate;
    using C = juce::dsp::Convolution;

    juce::AudioBuffer<float> ir;
    double irRate = rate;
    const bool fromFile = index == userCabIndex() && readImpulseResponse (getUserIR (slot), ir, irRate);
    if (fromFile)
    {
        c.seconds = (float) ((double) ir.getNumSamples() / irRate);
        conv.loadImpulseResponse (std::move (ir), irRate, C::Stereo::no, C::Trim::yes, C::Normalise::yes);
    }
    else
    {
        ir = lev::makeCabIR (index == userCabIndex() ? 0 : index, rate, mic);
        c.seconds = (float) ((double) ir.getNumSamples() / rate);
        conv.loadImpulseResponse (std::move (ir), rate, C::Stereo::no, C::Trim::no, C::Normalise::yes);
    }
    conv.prepare (cabSpec);   // carries the load out here and now, and starts the convolver on the new response

    c.builtCab = index;
    c.builtStamp = stamp;
    c.builtMicType = mic.type;
    c.builtMicPos = mic.position;
    c.builtMicDist = mic.distance;
    c.fromFile = fromFile;
}

// Builds a slot's cabinet into its spare convolver and offers it to the audio thread. False when the spare is not
// free, because the cabinet built before this one is still being faded in: ask again a little later.
bool LeviathanProcessor::buildSpareCab (int slot)
{
    const juce::ScopedLock lock (cabBuildLock);
    if (! cabIsStale (slot))
        return true;   // another thread built it while this one waited for the lock

    auto& c = cabSlots[(size_t) slot];
    int state = CabSlot::idle;
    if (! c.state.compare_exchange_strong (state, CabSlot::building))                     // free, or...
        if (state != CabSlot::ready || ! c.state.compare_exchange_strong (state, CabSlot::building))   // ...built but not yet taken
            return false;

    buildCab (slot, c.conv[(size_t) (1 - c.active.load())]);
    c.state = CabSlot::ready;
    return true;
}

void LeviathanProcessor::stageCabinets()
{
    for (int slot = 0; slot < 2; ++slot)
        if (cabIsStale (slot))
            buildSpareCab (slot);
}

void LeviathanProcessor::refreshNow()
{
    stageCabinets();

    const int factor = (int) raw ("os");
    const int latency = factor == 0 ? 0 : juce::roundToInt (oversamplers[(size_t) factor - 1]->getLatencyInSamples());
    if (latency != getLatencySamples())
        setLatencySamples (latency);
}

// Audio thread: plays one cabinet slot in place. A newly built cabinet waiting in the spare convolver comes in
// over 50 ms while the one it replaces goes out; at the end of the fade the two swap roles. With `play` false
// (IR BYPASS) nothing sounds, and a waiting cabinet just takes its place.
void LeviathanProcessor::runCab (int slot, float* const* io, int n, bool play)
{
    auto& c = cabSlots[(size_t) slot];
    int state = c.state.load();
    if (state == CabSlot::ready && c.state.compare_exchange_strong (state, CabSlot::fading))
    {
        state = CabSlot::fading;
        c.fadePos = 0;
    }

    int playing = c.active.load();
    const auto finishFade = [&]
    {
        playing = 1 - playing;
        c.active = playing;          // first the swap, then the word that the spare is free again
        c.fadePos = 0;
        c.state = CabSlot::idle;
        state = CabSlot::idle;
    };
    if (state == CabSlot::fading && (! play || cabsCold))   // nothing is sounding yet: no fade, straight over
        finishFade();
    if (! play)
        return;

    juce::dsp::AudioBlock<float> block (io, 2, (size_t) n);
    if (state != CabSlot::fading)
    {
        c.conv[(size_t) playing].process (juce::dsp::ProcessContextReplacing<float> (block));
        return;
    }

    float* const in[2] = { cabFade.getWritePointer (0), cabFade.getWritePointer (1) };
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::copy (in[ch], io[ch], n);
    juce::dsp::AudioBlock<float> fresh (in, 2, (size_t) n);
    c.conv[(size_t) playing].process (juce::dsp::ProcessContextReplacing<float> (block));
    c.conv[(size_t) (1 - playing)].process (juce::dsp::ProcessContextReplacing<float> (fresh));

    const float perSample = 1.0f / (float) cabFadeLength;
    for (int i = 0; i < n; ++i)
    {
        const float t = juce::jmin (1.0f, (float) (c.fadePos + i + 1) * perSample);
        for (int ch = 0; ch < 2; ++ch)
            io[ch][i] += t * (in[ch][i] - io[ch][i]);
    }
    c.fadePos += n;
    if (c.fadePos >= cabFadeLength)
        finishFade();
}

// The cabinet section has been taken out, by IR BYPASS or by standby. Its filters are emptied on the spot. The
// convolvers are not: clearing one is as much work as its impulse response is long (8 ms and more in one call for
// a ten-second file at 192 kHz), so they are run on silence instead until what they hold has played out, unheard.
// Left as they stood, they played the end of that moment when the section was next switched in.
void LeviathanProcessor::cabsSwitchedOut()
{
    if (! cabsWereIn)
        return;
    cabsWereIn = false;
    for (auto& slot : cabRes)
        for (auto& b : slot)
            b.reset();
    loCutWasOn = hiCutWasOn = false;   // the cut filters start afresh when they are next used
    cabFlushLeft = cabFlushLength();
}

// As many samples as the longer of the two impulse responses, and the convolvers' own blocks on top.
int LeviathanProcessor::cabFlushLength() const
{
    const double seconds = (double) juce::jmax (cabSlots[0].seconds.load(), cabSlots[1].seconds.load()) + 0.05;
    return (int) (seconds * sampleRate) + 4 * maxBlock;
}

void LeviathanProcessor::flushCabs (int n)
{
    float* const silent[2] = { cabSilent.getWritePointer (0), cabSilent.getWritePointer (1) };
    for (int slot = 0; slot < 2; ++slot)
    {
        juce::FloatVectorOperations::clear (silent[0], n);
        juce::FloatVectorOperations::clear (silent[1], n);
        runCab (slot, silent, n, true);
    }
    cabFlushLeft -= n;
}

// What still sounds once the playing stops, with the settings as they are: the phaser's feedback, the cabinet's
// impulse response, the delay's repeats down to -60 dB and the reverb's decay. A host goes by this to know how long
// to keep rendering.
double LeviathanProcessor::getTailLengthSeconds() const
{
    if (bypassParam->get())
        return 0.0;       // on standby the guitar passes as it came, and nothing in here rings on

    double tail = 0.25;   // the amp's own filters and supply, and the chorus's few milliseconds
    if (raw ("phaserOn") > 0.5f)   // its feedback, wherever it stands in the chain
    {
        lev::Phaser::Params pp;
        pp.stages = raw ("phaserStages") > 0.5f ? 8 : 4;
        pp.depth = raw ("phaserDepth");
        pp.feedback = raw ("phaserFb");
        tail += lev::Phaser::tailSeconds (pp);
    }
    if (raw ("irBypass") < 0.5f)
        tail += (double) juce::jmax (cabSlots[0].seconds.load(), cabSlots[1].seconds.load());
    if (raw ("delayOn") > 0.5f)
    {
        const int sync = (int) raw ("delaySync");
        const float ms = sync == 0 ? lev::Delay::timeFromUnit (raw ("delayTime"))
                                   : 60000.0f / getTempo() * lev::Delay::syncBeats (sync);
        tail += lev::Delay::tailSeconds ((int) raw ("delayMode"), ms, raw ("delayFb"));
    }
    if (raw ("reverbOn") > 0.5f)
        tail += (double) lev::Reverb::decaySeconds ((int) raw ("reverbType"), raw ("reverbDecay")) + 0.2 * (double) raw ("reverbPre");
    return tail;
}

//==============================================================================
// The loudest sample the amp is given from the plug-in's inputs: of either one with the routing on Stereo, of their
// average with it on Mono or Wide, which run one amp on the two together.
static float peakAsAmpGetsIt (const juce::AudioBuffer<float>& buffer, bool two, bool averaged)
{
    const int n = buffer.getNumSamples();
    if (! two)
        return buffer.getMagnitude (0, 0, n);
    if (! averaged)
        return juce::jmax (buffer.getMagnitude (0, 0, n), buffer.getMagnitude (1, 0, n));

    const float* left = buffer.getReadPointer (0), *right = buffer.getReadPointer (1);
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
        peak = juce::jmax (peak, std::abs (0.5f * (left[i] + right[i])));
    return peak;
}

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

    if (calibrating.load())   // also in standby
        measureCalibration (buffer, numIn);
    tuning = tunerListening();

    if (bypassParam->get())
    {
        if (! onStandby)
        {
            onStandby = true;
            putToRest();
        }
        for (int left = total; left > 0 && cabFlushLeft > 0; left -= maxBlock)
            flushCabs (juce::jmin (maxBlock, left));

        // On standby the meters still tell the truth. IN shows the guitar as the amp would get it, after INPUT, so
        // a calibration can be watched; OUT shows what leaves: the guitar as it came, or nothing while the tuner
        // mutes. Only the amp's own glow stays dark.
        const bool two = numIn == 2 && buffer.getNumChannels() > 1;
        const float inPeak = lev::dbToGain (raw ("input")) * peakAsAmpGetsIt (buffer, two, (int) raw ("routing") != 1);

        // The tuner still works, hears a guitar on either input, and still mutes the output.
        if (tuning)
            tuner.push (buffer.getReadPointer (0), numIn == 2 ? buffer.getReadPointer (1) : nullptr, total);
        if (tuning && tunerMute.load())
            for (int ch = 0; ch < juce::jmin (numOut, buffer.getNumChannels()); ++ch)
                buffer.clear (ch, 0, total);
        else if (numIn == 1 && numOut == 2)
            buffer.copyFrom (1, 0, buffer, 0, 0, total);

        float outPeak = 0.0f;
        for (int ch = 0; ch < juce::jmin (numOut, buffer.getNumChannels()); ++ch)
            outPeak = juce::jmax (outPeak, buffer.getMagnitude (ch, 0, total));

        const float meterDecay = std::exp (-(float) total / (0.3f * (float) sampleRate));
        inputLevel = juce::jmax (inPeak, inputLevel.load() * meterDecay);
        meterOut = juce::jmax (outPeak, meterOut.load() * meterDecay);
        if (inPeak >= 1.0f)
            inputClipped = true;
        if (outPeak >= 1.0f)
            outputClipped = true;
        outputLevel = 0.0f;
        addClick (buffer, numOut);
        return;
    }

    onStandby = false;
    for (int offset = 0, n = 0; offset < total; offset += n)
    {
        n = juce::jmin (maxBlock, total - offset, samplesToAmpRestart (numIn));
        work.copyFrom (0, 0, buffer, 0, offset, n);
        work.copyFrom (1, 0, buffer, numIn > 1 ? 1 : 0, offset, n);

        processChunk (work.getArrayOfWritePointers(), numIn, numOut, n);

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

// Audio thread, once a block: whether the tuner is on. As it comes on it is told to start over, so that what it
// heard while it was last open cannot turn up as its first reading.
bool LeviathanProcessor::tunerListening()
{
    const bool on = tunerOn.load();
    if (on && ! tunerWasOn)
        tuner.startOver();
    tunerWasOn = on;
    return on;
}

void LeviathanProcessor::beginInputCalibration()
{
    calPeak = 0.0f;
    calInputPeak = 0.0f;
    calibrating = true;
}

// Audio thread, while calibrating: the loudest sample on the plug-in's inputs (never the output-only channel a
// mono-to-stereo host hands over as well), by itself and as the amp will get it.
void LeviathanProcessor::measureCalibration (const juce::AudioBuffer<float>& buffer, int numIn)
{
    const int n = buffer.getNumSamples();
    const bool two = numIn == 2 && buffer.getNumChannels() > 1;
    float each = buffer.getMagnitude (0, 0, n);
    if (two)
        each = juce::jmax (each, buffer.getMagnitude (1, 0, n));

    calPeak = juce::jmax (calPeak.load(), peakAsAmpGetsIt (buffer, two, (int) raw ("routing") != 1));
    calInputPeak = juce::jmax (calInputPeak.load(), each);
}

LeviathanProcessor::Calibration LeviathanProcessor::finishInputCalibration()
{
    if (! calibrating.exchange (false))
        return Calibration::noSignal;
    const float peak = calPeak.load();
    const bool clipped = calInputPeak.load() >= lev::dbToGain (-0.3f);   // the interface is overloading: no setting in here can undo that
    if (peak < lev::dbToGain (-50.0f))
        return clipped ? Calibration::clipping   // an input at full scale that the other cancelled on the way to the amp
                       : Calibration::noSignal;  // no guitar to go by: INPUT stays as it was in both cases

    const float wanted = calibrationTargetDb - juce::Decibels::gainToDecibels (peak);
    if (auto* input = apvts.getParameter ("input"))
    {
        input->beginChangeGesture();
        input->setValueNotifyingHost (input->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, wanted)));
        input->endChangeGesture();
    }

    if (clipped)
        return Calibration::clipping;
    return wanted > 24.05f ? Calibration::tooQuiet : Calibration::done;
}

void LeviathanProcessor::setTempo (float bpm)
{
    if (std::isfinite (bpm))   // "nan" in a session is a number to the parser, and the limits would let it through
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

void LeviathanProcessor::processChunk (float* const* io, int numIn, int numOut, int n)
{
    // The amp's switches (channel, valves, the pedals in front, routing) as the amp is running with them. While
    // they differ from the controls the amp goes on as it was and its output fades out; see AmpSwitches.
    AmpSetup setup = ampSetup();
    const AmpSwitches wanted = wantedSwitches (numIn);
    if (ampCold)
    {
        live = wanted;   // nothing is sounding yet: straight to the settings as they are
        ampFade = 1.0f;
    }
    const bool leaving = ! (wanted == live);
    holdSwitches (setup);

    const int routing = live.routing;                           // 0 mono, 1 stereo, 2 wide
    const int ampCh = (routing == 1 && numIn == 2) ? 2 : 1;

    if (ampCh == 1 && numIn == 2)
        for (int i = 0; i < n; ++i)
            io[0][i] = 0.5f * (io[0][i] + io[1][i]);

    // --- Input gain + gate (base rate)
    inGain.setTargetValue (lev::dbToGain (raw ("input")));
    float inPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = inGain.getNextValue();
        for (int ch = 0; ch < ampCh; ++ch)
        {
            io[ch][i] *= g;
            inPeak = juce::jmax (inPeak, std::abs (io[ch][i]));
        }
    }
    const float meterDecay = std::exp (-(float) n / (0.3f * (float) sampleRate));
    inputLevel = juce::jmax (inPeak, inputLevel.load() * meterDecay);
    if (inPeak >= 1.0f)
        inputClipped = true;

    if (tuning)   // with the routing on Stereo the two inputs are still apart here: the tuner hears them both
        tuner.push (io[0], ampCh == 2 ? io[1] : nullptr, n);

    const int semitones = (int) raw ("transpose") - 12;
    for (int ch = 0; ch < ampCh; ++ch)
    {
        auto& tr = transposers[(size_t) ch];
        tr.setSemitones (semitones);
        for (int i = 0; i < n; ++i)
            io[ch][i] = tr.process (io[ch][i]);
    }

    // prepareToPlay left the suppressor and the oversampled stages at rest for the settings of that moment. A
    // first block that arrives with other settings, as when a host restores its session after prepareToPlay,
    // has them brought to rest again, and another oversampling factor has the stages set up again.
    const int factorIndex = (int) raw ("os");
    if (ampCold && ! sameSetup (setup, restSetup))
    {
        for (auto& s : suppressors)
            s.rest (setup.suppressor);
        prepareAmp (factorIndex, setup);
    }
    else if (factorIndex != activeFactorIndex)
    {
        prepareAmp (factorIndex, setup);
    }
    ampCold = false;

    const auto& sp = setup.suppressor;
    float reduction = 1.0f;
    for (int ch = 0; ch < ampCh; ++ch)
        reduction = juce::jmin (reduction, suppressors[(size_t) ch].process (io[ch], n, sp));
    gateReduction = reduction;

    float squeeze = 1.0f;
    {
        lev::Compressor::Params cp;
        cp.sustain = raw ("compSustain");     cp.attack = raw ("compAttack");
        cp.level = raw ("compLevel");         cp.blend = raw ("compBlend");
        const bool on = raw ("compOn") > 0.5f;
        for (int ch = 0; ch < ampCh; ++ch)
            if (on)
                squeeze = juce::jmin (squeeze, compressors[(size_t) ch].process (io[ch], n, cp));
            else
                compressors[(size_t) ch].listen (io[ch], n, cp);   // switched off, it still follows the playing
    }
    compReduction = squeeze;

    // --- Pedals in front of the amp, and the amp (oversampled)
    const auto& p = setup.amp;
    const auto& op = setup.overdrive;
    const auto& pp = setup.phaser;
    const bool odOn = setup.overdriveOn, phaserInFront = setup.phaserPre;
    const bool phaserBehind = setup.phaserOn && setup.phaserPost;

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
            if (phaserInFront)
                x = ph.process (x, pp);
            d[i] = core.process (x, gate[i >> factorIndex]);
        }
    }

    if (os != nullptr)
        os->processSamplesDown (block);

    // The amp's output fades out ahead of a change to one of its switches, and in again once it has been set up
    // for them.
    if (leaving || ampFade < 1.0f)
    {
        const float step = leaving ? -ampFadeDown : ampFadeUp;
        for (int i = 0; i < n; ++i)
        {
            ampFade = juce::jlimit (0.0f, 1.0f, ampFade + step);
            if (ampFade < 0.001f * ampFadeDown)
                ampFade = 0.0f;
            const float g = ampFade * ampFade * (3.0f - 2.0f * ampFade);
            for (int ch = 0; ch < ampCh; ++ch)
                io[ch][i] *= g;
        }
    }

    // PUNCH and the equaliser hold a note in their filters. Switched off they are emptied, or they would let it out
    // when they are next switched on.
    if (const bool on = raw ("punch") > 0.5f; on)
    {
        for (int ch = 0; ch < ampCh; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = punchHigh[(size_t) ch].process (punchLow[(size_t) ch].process (io[ch][i]));
        punchWasOn = true;
    }
    else if (punchWasOn)
    {
        for (size_t ch = 0; ch < 2; ++ch)
        {
            punchLow[ch].reset();
            punchHigh[ch].reset();
        }
        punchWasOn = false;
    }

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
        eqWasOn = true;
    }
    else if (eqWasOn)
    {
        for (auto& eq : graphicEqs)
            eq.reset();
        eqWasOn = false;
    }

    if (ampCh == 1)
        juce::FloatVectorOperations::copy (io[1], io[0], n);

    // --- Cabinets
    // Offline there is no clock to wait for: a cabinet whose settings have changed is rebuilt here, so a bounce
    // follows cabinet and microphone automation at the very block in which it is written.
    if (isNonRealtime())
        stageCabinets();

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

        runCab (0, io, n, true);
        runCab (1, bPtr, n, true);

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
        cabsWereIn = true;
    }
    else
    {
        cabsSwitchedOut();
        if (cabFlushLeft > 0)
        {
            flushCabs (n);   // what the cabinets were playing runs out, unheard
        }
        else
        {
            runCab (0, nullptr, 0, false);
            runCab (1, nullptr, 0, false);
        }
    }
    cabsCold = false;

    if (routing == 2)
        widener.process (io[0], io[1], n);

    // --- Pedals after the cabinet
    if (phaserBehind)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                io[ch][i] = phaserPost[(size_t) ch].process (io[ch][i], pp);
        postPhaserWasOn = true;
    }
    else if (postPhaserWasOn)
    {
        for (auto& ph : phaserPost)
            ph.rest();
        postPhaserWasOn = false;
    }

    // The chorus and the delay are not cut off when their footswitch goes up: they are asked for a mix of nothing,
    // fade out over their own smoothing (a fifth of a second at most) and only then come out of the chain. The
    // chorus turns the dry signal down by up to 3 dB, so stopping it dead was a step in level on a held note.
    if (const bool on = raw ("chorusOn") > 0.5f; on || chorusWasOn)
    {
        lev::Chorus::Params cp;
        cp.mode = (int) raw ("chorusMode");   cp.rateHz = lev::Chorus::rateFromUnit (raw ("chorusRate"));
        cp.depth = raw ("chorusDepth");       cp.mix = on ? raw ("chorusMix") : 0.0f;
        cp.tone = raw ("chorusTone");
        chorus.process (io[0], io[1], n, cp);
        chorusWasOn = on || ! chorus.faded();
        if (! chorusWasOn)
            chorus.reset();
    }

    if (const bool on = raw ("delayOn") > 0.5f; on || delayWasOn)
    {
        lev::Delay::Params dp;
        const int sync = (int) raw ("delaySync");
        dp.mode = (int) raw ("delayMode");
        dp.timeMs = sync == 0 ? lev::Delay::timeFromUnit (raw ("delayTime"))
                              : 60000.0f / getTempo() * lev::Delay::syncBeats (sync);
        dp.feedback = raw ("delayFb");        dp.mix = on ? raw ("delayMix") : 0.0f;
        dp.tone = raw ("delayTone");
        delay.process (io[0], io[1], n, dp);
        delayWasOn = on || ! delay.faded();
        if (! delayWasOn)
            delay.reset();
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
    const bool foldDown = numOut == 1;   // a mono output gets the two sides averaged: that is what the meter shows
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const float g = outGain.getNextValue();
        io[0][i] *= g;
        io[1][i] *= g;
        peak = juce::jmax (peak, foldDown ? std::abs (0.5f * (io[0][i] + io[1][i]))
                                          : juce::jmax (std::abs (io[0][i]), std::abs (io[1][i])));
    }
    if (tuning && tunerMute.load())   // tune in silence
    {
        juce::FloatVectorOperations::clear (io[0], n);
        juce::FloatVectorOperations::clear (io[1], n);
        peak = 0.0f;
    }
    outputLevel = juce::jmax (peak, outputLevel.load() * 0.9f);
    meterOut = juce::jmax (peak, meterOut.load() * meterDecay);
    if (peak >= 1.0f)
        outputClipped = true;

    if (leaving && ampFade <= 0.0f)   // the amp's output has reached nothing: the next chunk plays the new settings
        restartAmp (wanted, numIn);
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
int LeviathanProcessor::getNumFactoryPresets() { return (int) presets().size(); }

juce::String LeviathanProcessor::getFactoryPresetName (int index)
{
    return juce::isPositiveAndBelow (index, getNumFactoryPresets()) ? presets()[(size_t) index].name : juce::String();
}

// A VST3 host knows a program by its place in the list as a fraction of the list's length: JUCE's wrapper turns the
// host's value v into program min (n - 1, int (v * n)) of n. With the six presets added since 0.1.0 in the list,
// the value an automation lane written with 0.1.0 holds for program 12 would choose program 16. So in a VST3 host
// the list stays the one 0.1.0 had, and whatever is added later is chosen in the plug-in's own menu, which lists
// every preset in every format. An Audio Unit host knows a preset by its number and gets the whole list.
int LeviathanProcessor::getNumPrograms()
{
    const int programsOf010 = 21;   // Default and twenty presets
    return wrapperType == wrapperType_VST3 ? juce::jmin (programsOf010, getNumFactoryPresets()) : getNumFactoryPresets();
}

const juce::String LeviathanProcessor::getProgramName (int index)
{
    return juce::isPositiveAndBelow (index, getNumPrograms()) ? getFactoryPresetName (index) : juce::String();
}

juce::String LeviathanProcessor::getProgramGenre (int index) const
{
    return juce::isPositiveAndBelow (index, (int) presets().size()) ? presets()[(size_t) index].genre : juce::String();
}

void LeviathanProcessor::setCurrentProgram (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))   // a host chooses from its own list
        loadFactoryPreset (index);
}

void LeviathanProcessor::loadFactoryPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumFactoryPresets()))
        return;

    currentProgram = index;
    if (index < getNumPrograms())
        hostProgram = index;   // a preset the host has no number for leaves it with the last one it knows
    setCurrentUserPreset ({});
    resetToneParameters();

    const auto& preset = presets()[(size_t) index];
    for (auto& [id, value] : preset.values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));

    // The level trim rides on the cabinet level, on top of whatever the preset set there (24 dB across its travel).
    if (auto* level = apvts.getParameter ("amplitude"))
        level->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, level->getValue() + preset.trimDb / 24.0f));
    ++presetStamp;
    stageCabinets();   // a host may choose a program and play, or bounce, straight away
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

// The file a preset name stands for. A preset that is in the folder is found by the name it is listed under,
// spelled exactly as there: a file copied in by hand may use characters this plug-in leaves out of the names it
// makes, and must not be taken for another preset. Only a new name is turned into a file name; one with nothing
// usable in it gives no file.
static juce::File existingPresetFile (const juce::String& name)
{
    const auto files = LeviathanProcessor::getUserPresetDir().findChildFiles (juce::File::findFiles, false, "*.levpreset");
    for (const auto& f : files)
        if (f.getFileNameWithoutExtension() == name)
            return f;
    for (const auto& f : files)   // "riff" and "Riff" are one name to the file system of most Macs
        if (f.getFileNameWithoutExtension().equalsIgnoreCase (name))
            return f;
    return {};
}

// The file to save a preset of this name in. A name that is there already is that preset, to be replaced. A new
// name is turned into a file name; where that takes characters out of it ("Riff #2" becomes "Riff 2") it may land
// on a preset the player never named, which must not be written over: a number is added until the name is free.
// A name with nothing usable in it gives no file.
static juce::File presetFileToSave (const juce::String& name)
{
    const auto wanted = name.trim();
    if (const auto existing = existingPresetFile (wanted); existing != juce::File())
        return existing;

    const auto stem = juce::File::createLegalFileName (wanted).trimCharactersAtStart (". ").trimEnd();   // no hidden files
    if (stem.isEmpty())
        return {};
    auto free = stem;
    for (int n = 2; existingPresetFile (free) != juce::File(); ++n)
        free = stem + " " + juce::String (n);
    return LeviathanProcessor::getUserPresetDir().getChildFile (free + ".levpreset");
}

bool LeviathanProcessor::saveUserPreset (const juce::String& name)
{
    const auto file = presetFileToSave (name);
    if (file == juce::File() || ! file.getParentDirectory().createDirectory().wasOk())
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
    xml.setAttribute ("irA", getUserIR (0).getFullPathName());
    xml.setAttribute ("irB", getUserIR (1).getFullPathName());

    if (! xml.writeTo (file))
        return false;
    setCurrentUserPreset (file.getFileNameWithoutExtension());
    ++presetStamp;
    return true;
}

bool LeviathanProcessor::loadUserPreset (const juce::String& name)
{
    const auto file = existingPresetFile (name);
    const auto xml = file.existsAsFile() ? juce::parseXML (file) : nullptr;
    if (xml == nullptr || ! xml->hasTagName ("LeviathanPreset"))
        return false;

    resetToneParameters();   // anything the file predates falls back to its default
    for (auto* e : xml->getChildWithTagNameIterator ("PARAM"))
    {
        const auto id = e->getStringAttribute ("id");
        const double value = e->getDoubleAttribute ("value", std::numeric_limits<double>::quiet_NaN());
        if (auto* rp = apvts.getParameter (id))
            if (! isGlobalParam (id) && std::isfinite (value))   // no number ("nan", or none at all): the default stays
            {
                const auto& range = rp->getNormalisableRange();
                rp->setValueNotifyingHost (rp->convertTo0to1 ((float) juce::jlimit ((double) range.start, (double) range.end, value)));
            }
    }
    for (int slot = 0; slot < 2; ++slot)
    {
        const auto path = xml->getStringAttribute (slot == 0 ? "irA" : "irB");
        setUserIR (slot, path.isNotEmpty() ? juce::File (path) : juce::File());
    }
    setCurrentUserPreset (file.getFileNameWithoutExtension());
    ++presetStamp;
    stageCabinets();
    return true;
}

bool LeviathanProcessor::deleteUserPreset (const juce::String& name)
{
    const auto file = existingPresetFile (name);
    if (! file.existsAsFile() || ! file.deleteFile())
        return false;
    {
        const juce::ScopedLock lock (presetNameLock);
        if (currentUserPreset == file.getFileNameWithoutExtension())
            currentUserPreset.clear();
    }
    ++presetStamp;
    return true;
}

juce::String LeviathanProcessor::getCurrentUserPreset() const
{
    const juce::ScopedLock lock (presetNameLock);
    return currentUserPreset;
}

void LeviathanProcessor::setCurrentUserPreset (const juce::String& name)
{
    const juce::ScopedLock lock (presetNameLock);
    currentUserPreset = name;
}

void LeviathanProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("irA", getUserIR (0).getFullPathName(), nullptr);
    state.setProperty ("irB", getUserIR (1).getFullPathName(), nullptr);
    state.setProperty ("program", currentProgram.load(), nullptr);
    state.setProperty ("hostProgram", hostProgram.load(), nullptr);
    state.setProperty ("userPreset", getCurrentUserPreset(), nullptr);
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

        // Before the state is handed over, every parameter is given a value in it that can be played. One whose
        // value in the session is no number ("nan" in a damaged or hand-edited one) gets its default: no range
        // limit takes a non-number out, and it would go on into the filters and the sound.
        const auto fallback = [] (const juce::RangedAudioParameter& rp) { return rp.convertFrom0to1 (rp.getDefaultValue()); };
        juce::StringArray known;
        for (auto child : state)
        {
            const auto id = child.getProperty ("id").toString();
            known.add (id);
            if (auto* rp = apvts.getParameter (id))
            {
                const float value = rp->convertTo0to1 ((float) child.getProperty ("value", (double) fallback (*rp)));
                if (! (value >= 0.0f && value <= 1.0f))
                    child.setProperty ("value", fallback (*rp), nullptr);
            }
        }

        // A session saved by an earlier version knows nothing of the parameters added since: those are given
        // their defaults too (which leave the sound as that version had it) instead of keeping whatever is set now.
        for (auto* param : getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param))
                if (! known.contains (rp->getParameterID()))
                {
                    juce::ValueTree child ("PARAM");
                    child.setProperty ("id", rp->getParameterID(), nullptr);
                    child.setProperty ("value", fallback (*rp), nullptr);
                    state.appendChild (child, nullptr);
                }

        // Only now does it reach the parameters. Put right afterwards instead, as it used to be, a non-number was
        // there for the audio thread to read until the next line had run.
        apvts.replaceState (state);

        currentProgram = juce::jlimit (0, getNumFactoryPresets() - 1, (int) state.getProperty ("program", 0));

        // The host is told the session's preset is current where it has a number for it. Where it has none (one
        // of the newer presets in a VST3 host), what it was last told comes back with the session: a host that
        // sends that program again after restoring is then not answered by loading it over the session.
        if (currentProgram.load() < getNumPrograms())
        {
            hostProgram = currentProgram.load();
        }
        else
        {
            const int told = (int) state.getProperty ("hostProgram", 0);
            hostProgram = juce::isPositiveAndBelow (told, getNumPrograms()) ? told : 0;
        }
        setCurrentUserPreset (state.getProperty ("userPreset").toString());
        setTempo ((float) (double) state.getProperty ("tempo", 120.0));
        ++presetStamp;
        for (int slot = 0; slot < 2; ++slot)
        {
            const auto path = state.getProperty (slot == 0 ? "irA" : "irB").toString();
            setUserIR (slot, path.isNotEmpty() ? juce::File (path) : juce::File());
        }

        // A host may restore a session after prepareToPlay and start playing before the timer has come round: the
        // cabinets the session asks for are built here, on the thread restoring it, and are in place for the first
        // block. Without this the first blocks played the cabinets from before the restore.
        stageCabinets();
    }
}

juce::AudioProcessorEditor* LeviathanProcessor::createEditor() { return new LeviathanEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LeviathanProcessor(); }
