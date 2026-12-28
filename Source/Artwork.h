// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Leviathan Audio

#pragma once

// Shared vector artwork: used by the editor and by the app icon generator (Tests/SmokeTest.cpp).
#include <juce_gui_basics/juce_gui_basics.h>

namespace art
{
const juce::Colour blood { 0xffe01212 };
const juce::Colour silver { 0xffc9ccd2 };

inline juce::Font labelFont (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }
inline juce::Font serifFont (float size)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultSerifFontName(), size, juce::Font::bold));
}

// Inverted pentagram inside a circle.
inline juce::Path pentagram (juce::Point<float> c, float r)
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
inline juce::Path leviathanCross (juce::Point<float> c, float s)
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

inline juce::Path invertedCross (juce::Point<float> c, float s)
{
    juce::Path p;
    p.startNewSubPath (c.x, c.y - s);              p.lineTo (c.x, c.y + s);
    p.startNewSubPath (c.x - s * 0.5f, c.y + s * 0.4f); p.lineTo (c.x + s * 0.5f, c.y + s * 0.4f);
    return p;
}

//==============================================================================
// Smooth 2-D value noise in 0..1.
inline float hash2 (int x, int y)
{
    auto h = (juce::uint32) x * 374761393u + (juce::uint32) y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffu) / 65535.0f;
}

inline float noise (float x, float y)
{
    const float fx = std::floor (x), fy = std::floor (y);
    const int ix = (int) fx, iy = (int) fy;
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    const float a = hash2 (ix, iy) + (hash2 (ix + 1, iy) - hash2 (ix, iy)) * tx;
    const float b = hash2 (ix, iy + 1) + (hash2 (ix + 1, iy + 1) - hash2 (ix, iy + 1)) * tx;
    return a + (b - a) * ty;
}

//==============================================================================
// Black pebbled vinyl.
inline void tolexGrain (juce::Graphics& g, juce::Rectangle<float> area, juce::int64 seed)
{
    g.setColour (juce::Colour (0xff0e0e0f));
    g.fillRect (area);
    juce::Random rnd (seed);
    const int n = (int) (area.getWidth() * area.getHeight() * 0.115f);
    for (int i = 0; i < n; ++i)
    {
        const float px = area.getX() + rnd.nextFloat() * area.getWidth(), py = area.getY() + rnd.nextFloat() * area.getHeight();
        const float sz = 1.0f + 2.5f * rnd.nextFloat();
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (px, py + 0.8f, sz, sz * 0.7f);
        g.setColour (juce::Colours::white.withAlpha (0.015f + 0.045f * rnd.nextFloat()));
        g.fillEllipse (px, py, sz, sz * 0.7f);
    }
}

// Silver dry-brushing: short strokes of a nearly dry, splayed bristle brush. Each stroke is a
// handful of parallel hairlines that break up and fade as the paint runs out.
inline void dryBrush (juce::Graphics& g, juce::Rectangle<float> area, juce::int64 seed, float strength,
                      float angle = 0.0f, float scale = 1.0f, float toneLo = 0.5f, float toneHi = 0.92f)
{
    juce::Random rnd (seed);
    const int n = (int) (area.getWidth() * area.getHeight() * 0.0035f * strength / (scale * scale));
    for (int i = 0; i < n; ++i)
    {
        const juce::Point<float> start (area.getX() + rnd.nextFloat() * area.getWidth(),
                                        area.getY() + rnd.nextFloat() * area.getHeight());
        const float len = scale * (10.0f + 70.0f * rnd.nextFloat() * rnd.nextFloat());
        const float a = angle + (rnd.nextFloat() - 0.5f) * 0.35f;
        const juce::Point<float> dir (std::cos (a), std::sin (a)), perp (-dir.y, dir.x);
        const int bristles = 3 + rnd.nextInt (6);
        const float baseAlpha = juce::jmin (0.5f, (0.05f + 0.17f * rnd.nextFloat()) * juce::jmin (1.6f, 0.6f + strength * 0.5f));
        const auto tone = juce::Colour::greyLevel (toneLo + (toneHi - toneLo) * rnd.nextFloat());

        for (int b = 0; b < bristles; ++b)
        {
            const float off = scale * (((float) b - (float) bristles * 0.5f) * 1.1f + rnd.nextFloat() * 0.6f);
            float pos = scale * rnd.nextFloat() * 6.0f;
            while (pos < len)
            {
                const float seg = scale * (2.0f + 12.0f * rnd.nextFloat());
                const float fade = 1.0f - 0.75f * pos / len;
                g.setColour (tone.withAlpha (baseAlpha * fade * (0.4f + 0.6f * rnd.nextFloat())));
                g.drawLine ({ start + dir * pos + perp * off, start + dir * juce::jmin (len, pos + seg) + perp * off }, 0.7f * scale);
                pos += seg + scale * (1.0f + 8.0f * rnd.nextFloat() * (0.3f + pos / len));
            }
        }
    }
}

// A line drawing rendered as worn, brushed silver.
inline void brushedStroke (juce::Graphics& g, const juce::Path& p, float thickness, juce::int64 seed, float scale = 1.0f)
{
    juce::Path stroked;
    juce::PathStrokeType (thickness, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded).createStrokedPath (stroked, p);
    g.setColour (juce::Colour (0xff5d6066).withAlpha (0.55f));
    g.fillPath (stroked);
    g.saveState();
    g.reduceClipRegion (stroked);
    dryBrush (g, stroked.getBounds().expanded (4.0f), seed, 9.0f, 0.5f, scale);
    g.restoreState();
    g.setColour (silver.withAlpha (0.35f));
    g.strokePath (p, juce::PathStrokeType (juce::jmax (0.5f, thickness * 0.18f)));
}

// Inverted pentagram glowing red. intensity 0..1.
inline void glowPentagram (juce::Graphics& g, juce::Point<float> c, float r, float intensity)
{
    const auto p = pentagram (c, r);
    g.setGradientFill ({ blood.withAlpha (0.14f + 0.30f * intensity), c.x, c.y,
                         blood.withAlpha (0.0f), c.x + r * 1.45f, c.y, true });
    g.fillEllipse (juce::Rectangle<float> (r * 2.9f, r * 2.9f).withCentre (c));
    g.setColour (juce::Colour (0xffc00a0a).withAlpha (0.25f + 0.35f * intensity));
    g.strokePath (p, juce::PathStrokeType (r * 0.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xffff2a1a).withAlpha (0.65f + 0.35f * intensity));
    g.strokePath (p, juce::PathStrokeType (juce::jmax (0.9f, r * 0.085f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colour (0xffffc8a8).withAlpha (0.15f + 0.6f * intensity));
    g.strokePath (p, juce::PathStrokeType (juce::jmax (0.4f, r * 0.03f)));
}

//==============================================================================
// A word set in a typeface and fitted to a rectangle, drawn as worn metal lettering.
class Lettering
{
public:
    void build (const juce::String& text, const juce::Font& font, juce::Rectangle<float> area)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, text, 0.0f, 0.0f);
        path.clear();
        ga.createPath (path);
        const auto b = path.getBounds();
        const float s = juce::jmin (area.getWidth() / b.getWidth(), area.getHeight() / b.getHeight());
        path.applyTransform (juce::AffineTransform::translation (-b.getCentreX(), -b.getCentreY()).scaled (s)
                                 .translated (area.getCentreX(), area.getCentreY()));
    }

    void drawPlain (juce::Graphics& g, juce::Colour c) const
    {
        g.setColour (c);
        g.fillPath (path);
    }

    // Brushed silver with a bevel and scuffs. `scale` is the size of the brush marks.
    void drawSilver (juce::Graphics& g, juce::int64 seed, float scale = 1.0f) const
    {
        const auto b = path.getBounds();
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.fillPath (path, juce::AffineTransform::translation (2.0f * scale, 3.0f * scale));

        juce::ColourGradient metal (juce::Colour (0xfff2f3f5), 0.0f, b.getY(), juce::Colour (0xff5b5e64), 0.0f, b.getBottom(), false);
        metal.addColour (0.45, juce::Colour (0xffb9bcc2));
        metal.addColour (0.55, juce::Colour (0xff8d9097));
        g.setGradientFill (metal);
        g.fillPath (path);

        g.saveState();
        g.reduceClipRegion (path);
        dryBrush (g, b.expanded (4.0f), seed, 5.0f, 0.06f, scale, 0.0f, 0.25f);        // dark wear
        dryBrush (g, b.expanded (4.0f), seed + 1, 3.0f, -0.1f, scale, 0.85f, 1.0f);    // bright scuffs
        g.restoreState();

        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.strokePath (path, juce::PathStrokeType (0.6f * scale), juce::AffineTransform::translation (-0.5f * scale, -0.6f * scale));
        g.setColour (juce::Colour (0xff1a1b1d));
        g.strokePath (path, juce::PathStrokeType (0.7f * scale));
    }

    // Off-white moulded plastic badge standing proud of the surface.
    void drawMoulded (juce::Graphics& g) const
    {
        const auto b = path.getBounds();
        juce::DropShadow (juce::Colours::black.withAlpha (0.9f), 7, { 3, 5 }).drawForPath (g, path);
        g.setColour (juce::Colour (0xff77797d));                       // underside
        g.fillPath (path, juce::AffineTransform::translation (1.0f, 2.0f));
        g.setGradientFill ({ juce::Colour (0xfffbfbf8), 0.0f, b.getY(), juce::Colour (0xffd3d4d1), 0.0f, b.getBottom(), false });
        g.fillPath (path);
        g.saveState();
        g.reduceClipRegion (path);
        g.setColour (juce::Colours::white.withAlpha (0.9f));           // light catching the top edges
        g.strokePath (path, juce::PathStrokeType (1.6f), juce::AffineTransform::translation (0.7f, 0.9f));
        g.restoreState();
    }

    juce::Rectangle<float> getBounds() const { return path.getBounds(); }

private:
    juce::Path path;
};

//==============================================================================
inline void screw (juce::Graphics& g, juce::Point<float> c, float r, float slotAngle)
{
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (juce::Rectangle<float> (r * 2.3f, r * 2.3f).withCentre (c.translated (0.0f, r * 0.25f)));
    g.setGradientFill ({ juce::Colour (0xffd8dade), c.x, c.y - r, juce::Colour (0xff6c6e72), c.x, c.y + r, false });
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    g.setColour (juce::Colour (0xff2c2d30));
    const juce::Point<float> d (std::cos (slotAngle) * r * 0.75f, std::sin (slotAngle) * r * 0.75f);
    g.drawLine ({ c - d, c + d }, juce::jmax (0.6f, r * 0.3f));
}

// Brushed aluminium plate: fine horizontal brush lines, bevelled edge, a shadow underneath, a screw in each corner.
inline void brushedMetal (juce::Graphics& g, juce::Rectangle<float> r, juce::int64 seed)
{
    juce::DropShadow (juce::Colours::black.withAlpha (0.8f), 5, { 0, 3 }).drawForRectangle (g, r.toNearestInt());

    juce::ColourGradient base (juce::Colour (0xffc9ccd1), 0.0f, r.getY(), juce::Colour (0xffa9acb2), 0.0f, r.getBottom(), false);
    base.addColour (0.3, juce::Colour (0xffd9dbdf));
    g.setGradientFill (base);
    g.fillRoundedRectangle (r, 3.0f);

    g.saveState();
    g.reduceClipRegion (r.toNearestInt());
    juce::Random rnd (seed);
    for (float y = r.getY(); y < r.getBottom(); y += 0.5f)
        for (int k = 0; k < 9; ++k)
        {
            const float x = r.getX() - 60.0f + rnd.nextFloat() * (r.getWidth() + 60.0f), len = 30.0f + 220.0f * rnd.nextFloat();
            g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.03f + 0.07f * rnd.nextFloat()));
            g.fillRect (x, y, len, 0.5f);
        }
    g.restoreState();

    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.fillRect (r.getX() + 3.0f, r.getY() + 0.7f, r.getWidth() - 6.0f, 0.9f);
    g.setColour (juce::Colour (0xff5a5c60));
    g.drawRoundedRectangle (r, 3.0f, 1.0f);

    int i = 0;
    for (auto c : { r.getTopLeft().translated (8.0f, 8.0f), r.getTopRight().translated (-8.0f, 8.0f),
                    r.getBottomLeft().translated (8.0f, -8.0f), r.getBottomRight().translated (-8.0f, -8.0f) })
        screw (g, c, 3.2f, 0.5f + 1.3f * (float) i++);
}

const juce::Colour ink { 0xff161618 };   // engraved legend on the metal plate

// Outlined control group with its caption breaking the bottom edge, engraved in the plate.
inline void engravedGroup (juce::Graphics& g, juce::Rectangle<float> box, const juce::String& caption)
{
    const auto font = labelFont (7.5f);
    const float w = juce::GlyphArrangement::getStringWidth (font, caption) + 10.0f;
    juce::Path outline;
    outline.addRoundedRectangle (box, 4.0f);
    g.saveState();
    g.excludeClipRegion (juce::Rectangle<float> (w, 8.0f).withCentre ({ box.getCentreX(), box.getBottom() }).toNearestInt());
    g.setColour (juce::Colours::white.withAlpha (0.5f));
    g.strokePath (outline, juce::PathStrokeType (1.0f), juce::AffineTransform::translation (0.0f, 0.7f));
    g.setColour (ink);
    g.strokePath (outline, juce::PathStrokeType (1.0f));
    g.restoreState();
    g.setFont (font);
    g.drawText (caption, juce::Rectangle<float> (w + 20.0f, 10.0f).withCentre ({ box.getCentreX(), box.getBottom() }), juce::Justification::centred);
}

//==============================================================================
// Dock / Finder icon: a dry-brushed black tile with the glowing pentagram.
inline void drawAppIcon (juce::Graphics& g, float size)
{
    const float u = size / 1024.0f;
    const juce::Rectangle<float> tile (100.0f * u, 100.0f * u, 824.0f * u, 824.0f * u);
    const float radius = 185.0f * u;
    juce::Path shape;
    shape.addRoundedRectangle (tile, radius);

    g.setColour (juce::Colours::black.withAlpha (0.35f));   // soft drop shadow
    g.fillRoundedRectangle (tile.translated (0.0f, 12.0f * u).expanded (4.0f * u), radius);

    g.saveState();
    g.reduceClipRegion (shape);
    g.addTransform (juce::AffineTransform::scale (u * 3.0f));   // coarse grain so it survives downscaling
    tolexGrain (g, tile / (u * 3.0f), 0x1c0a);
    g.restoreState();

    g.saveState();
    g.reduceClipRegion (shape);
    dryBrush (g, tile, 0x51e7, 0.8f, -0.5f, 5.0f * u);
    dryBrush (g, tile.withHeight (90.0f * u), 0x51e8, 1.6f, 0.0f, 5.0f * u);
    dryBrush (g, tile.withWidth (90.0f * u), 0x51e9, 1.6f, 1.57f, 5.0f * u);
    dryBrush (g, tile.withLeft (tile.getRight() - 90.0f * u), 0x51ea, 1.6f, 1.57f, 5.0f * u);
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.10f), 0.0f, tile.getY(),
                         juce::Colours::black.withAlpha (0.45f), 0.0f, tile.getBottom(), false });
    g.fillRect (tile);
    g.restoreState();

    const juce::Point<float> c (512.0f * u, 512.0f * u);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (juce::Rectangle<float> (600.0f * u, 600.0f * u).withCentre (c));
    glowPentagram (g, c, 270.0f * u, 1.0f);

    // Brushed silver rim
    g.setGradientFill ({ juce::Colour (0xffe6e8ec), tile.getX(), tile.getY(), juce::Colour (0xff3a3c40), tile.getRight(), tile.getBottom(), false });
    g.strokePath (shape, juce::PathStrokeType (14.0f * u));
    juce::Path rim;
    juce::PathStrokeType (14.0f * u).createStrokedPath (rim, shape);
    g.saveState();
    g.reduceClipRegion (rim);
    dryBrush (g, tile.expanded (10.0f * u), 0x51eb, 3.0f, 0.3f, 4.0f * u);
    g.restoreState();
}
}
