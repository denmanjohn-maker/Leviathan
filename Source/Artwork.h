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
                      float angle = 0.0f, float scale = 1.0f)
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
        const auto tone = juce::Colour::greyLevel (0.5f + 0.42f * rnd.nextFloat());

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
inline void flameTongue (juce::Graphics& g, juce::Point<float> base, float w, float h, float sway,
                         juce::Colour inner, juce::Colour outer)
{
    const juce::Point<float> tip (base.x + sway, base.y - h);
    juce::Path f;
    f.startNewSubPath (base.x - w * 0.5f, base.y);
    f.quadraticTo (base.x - w * 0.6f + sway * 0.25f, base.y - h * 0.5f, tip.x, tip.y);
    f.quadraticTo (base.x + w * 0.6f + sway * 0.55f, base.y - h * 0.45f, base.x + w * 0.5f, base.y);
    f.closeSubPath();
    g.setGradientFill ({ inner, base.x, base.y, outer, tip.x, tip.y, false });
    g.fillPath (f);
}

// A row of flames rising from the given points. `height` is the tallest tongue.
inline void flames (juce::Graphics& g, const std::vector<juce::Point<float>>& origins, float height, float width,
                    float time, float intensity)
{
    for (int pass = 0; pass < 2; ++pass)   // 0: deep red body, 1: yellow heart
        for (size_t i = (size_t) pass; i < origins.size(); i += (size_t) (pass + 1))
        {
            const auto o = origins[i];
            const float k = 6.0f / width;   // noise frequency follows the flame size
            const float n1 = noise (o.x * 0.09f * k, time * 3.0f + (float) pass * 3.7f);
            const float n2 = noise (o.x * 0.02f * k + 9.0f, time * 0.9f);
            const float h = height * (0.2f + 0.8f * n1) * (0.35f + 0.65f * n2) * (pass == 0 ? 1.0f : 0.5f);
            const float sway = (noise (o.x * 0.03f * k + 50.0f, time * 1.7f) - 0.5f) * h * 0.7f;
            if (pass == 0)
                flameTongue (g, o, width, h, sway, juce::Colour (0xffff5210).withAlpha (0.42f * intensity),
                             juce::Colour (0xff900000).withAlpha (0.0f));
            else
                flameTongue (g, o.translated (0.0f, width * 0.4f), width * 0.7f, h, sway,
                             juce::Colour (0xffffd866).withAlpha (0.55f * intensity), juce::Colour (0xffff6a00).withAlpha (0.0f));
        }
}

inline void embers (juce::Graphics& g, juce::Rectangle<float> area, int count, float size, float time, float intensity)
{
    for (int i = 0; i < count; ++i)
    {
        const float speed = 0.25f + 0.35f * hash2 (i, 3), phase = std::fmod (time * speed + hash2 (i, 7), 1.0f);
        const float x = area.getX() + hash2 (i, 11) * area.getWidth() + std::sin (time * 2.0f + (float) i) * size * 3.0f;
        const float y = area.getBottom() - phase * area.getHeight();
        const float d = size * (0.6f + hash2 (i, 5));
        g.setColour (juce::Colour (0xffffa030).withAlpha ((1.0f - phase) * intensity));
        g.fillEllipse (x, y, d, d);
    }
}

// Lettering that is nearly on fire: molten at the base, charred at the top, flames off the glyph tops.
class FireText
{
public:
    // Fits `text` to the width of `area`, sitting on its bottom edge.
    void build (const juce::String& text, const juce::Font& font, juce::Rectangle<float> area)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (font, text, 0.0f, 0.0f);
        path.clear();
        ga.createPath (path);
        const auto b = path.getBounds();
        const float s = juce::jmin (area.getWidth() / b.getWidth(), area.getHeight() / b.getHeight());
        path.applyTransform (juce::AffineTransform::translation (-b.getX(), -b.getBottom()).scaled (s)
                                 .translated (area.getCentreX() - b.getWidth() * s * 0.5f, area.getBottom()));
        bounds = path.getBounds();

        origins.clear();
        for (float x = bounds.getX() + 1.0f; x < bounds.getRight(); x += 3.0f)
            for (float y = bounds.getY() + 0.5f; y < bounds.getY() + bounds.getHeight() * 0.7f; y += 1.5f)
                if (path.contains (x, y))
                {
                    origins.push_back ({ x, y + 2.0f });
                    break;
                }
    }

    void drawLetters (juce::Graphics& g) const
    {
        juce::ColourGradient fill (juce::Colour (0xfffff3c0), 0.0f, bounds.getBottom(), juce::Colour (0xff1c0502), 0.0f, bounds.getY(), false);
        fill.addColour (0.22, juce::Colour (0xffffb020));
        fill.addColour (0.5, juce::Colour (0xfff04a08));
        fill.addColour (0.8, juce::Colour (0xff8c0c04));
        g.setGradientFill (fill);
        g.fillPath (path);
        g.setColour (juce::Colour (0xff2a0700));
        g.strokePath (path, juce::PathStrokeType (0.7f));
    }

    void draw (juce::Graphics& g, float time, float intensity) const
    {
        const float h = bounds.getHeight();
        g.setGradientFill ({ juce::Colour (0xffff5a10).withAlpha (0.22f * intensity), bounds.getCentreX(), bounds.getCentreY(),
                             juce::Colour (0xffff5a10).withAlpha (0.0f), bounds.getCentreX(), bounds.getCentreY() - h * 1.9f, true });
        g.fillEllipse (bounds.expanded (h * 0.9f, h * 1.6f));

        g.saveState();   // black drop shadow so the letters read against anything
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillPath (path, juce::AffineTransform::translation (1.5f, 2.0f));
        g.restoreState();

        flames (g, origins, h * 2.1f, 8.0f, time, intensity);
        drawLetters (g);

        // Small flames licking over the charred tops
        std::vector<juce::Point<float>> lick;
        for (size_t i = 1; i < origins.size(); i += 3)
            lick.push_back (origins[i].translated (0.0f, h * 0.12f));
        flames (g, lick, h * 0.6f, 5.0f, time + 4.0f, intensity * 0.8f);

        embers (g, bounds.expanded (6.0f, 0.0f).withTop (bounds.getY() - h * 1.6f), 18, 1.6f, time, intensity);
    }

    juce::Rectangle<float> getBounds() const { return bounds; }

private:
    juce::Path path;
    juce::Rectangle<float> bounds;
    std::vector<juce::Point<float>> origins;
};

//==============================================================================
// Dock / Finder icon: a dry-brushed black tile with the glowing pentagram over a bed of flames.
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

    // Fire along the bottom
    g.restoreState();

    const juce::Point<float> c (512.0f * u, 452.0f * u);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (juce::Rectangle<float> (560.0f * u, 560.0f * u).withCentre (c));
    glowPentagram (g, c, 250.0f * u, 1.0f);

    g.saveState();
    g.reduceClipRegion (shape);
    g.setGradientFill ({ juce::Colour (0xffff4a08).withAlpha (0.6f), 0.0f, tile.getBottom(),
                         juce::Colour (0xffff4a08).withAlpha (0.0f), 0.0f, tile.getBottom() - 260.0f * u, false });
    g.fillRect (tile);
    for (int row = 0; row < 2; ++row)
    {
        std::vector<juce::Point<float>> origins;
        for (float x = tile.getX() - 20.0f * u + (float) row * 17.0f * u; x < tile.getRight() + 20.0f * u; x += 34.0f * u)
            origins.push_back ({ x, tile.getBottom() + 30.0f * u });
        flames (g, origins, (row == 0 ? 640.0f : 420.0f) * u, 110.0f * u, 1.3f + (float) row * 5.0f, 1.0f);
    }
    embers (g, tile.reduced (40.0f * u).withTrimmedTop (180.0f * u), 26, 9.0f * u, 2.1f, 0.9f);
    g.restoreState();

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
