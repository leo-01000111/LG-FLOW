#include "core/Palette.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
// Values copied from design/lgflow-ui/palettes.js.
using Stops = std::array<QRgb, 7>;

constexpr Stops COOL_MAP{0x0d1b3e, 0x173f6b, 0x1d6a86, 0x3f9490, 0x7fba95, 0xc5dba2, 0xfbf6cf};
constexpr Stops COOL_DIV{0x123a63, 0x4b86a8, 0xa9c6cf, 0xeceee9, 0xd9c08f, 0xa97a2c, 0x5e3c06};
constexpr Stops WARM_MAP{0x1b1112, 0x4d1b20, 0x8b2d22, 0xbf5222, 0xe18733, 0xf3c066, 0xfff3cf};
constexpr Stops WARM_DIV{0x0f4f4a, 0x4f9a90, 0xaed3cb, 0xf1f0ec, 0xe3b995, 0xb8683a, 0x6b2c12};
}  // namespace

Theme makeTheme(PaletteId id, bool dark)
{
    const auto pick = [dark](QRgb light, QRgb night) { return QColor::fromRgb(dark ? night : light); };
    Theme t;
    t.palette = id;
    t.dark    = dark;
    if (id == PaletteId::COOL)
    {
        t.ground  = pick(0xb9bebd, 0x121617);
        t.chrome  = pick(0xd3d7d5, 0x23292b);
        t.panel   = pick(0xe8eae8, 0x2b3234);
        t.field   = pick(0xfcfcfb, 0x191e20);
        t.line    = pick(0xa7aeac, 0x465053);
        t.soft    = pick(0xcdd2d0, 0x394245);
        t.hover   = pick(0xdadedc, 0x364043);
        t.ink     = pick(0x171c1f, 0xe9edec);
        t.ink2    = pick(0x4b5458, 0xa9b3b4);
        t.dye     = pick(0xb8125f, 0xff6aa8);
        t.dyeWash = pick(0xf3d3e1, 0x54263b);
        t.onDye   = pick(0xffffff, 0x2a0714);
        t.bad     = pick(0xa83200, 0xff9a6b);
        t.badWash = pick(0xf6dccd, 0x4d2a1b);
    }
    else
    {
        t.ground  = pick(0xc2c2c2, 0x000000);
        t.chrome  = pick(0xe3e3e3, 0x1b1b1b);
        t.panel   = pick(0xf4f4f4, 0x242424);
        t.field   = pick(0xffffff, 0x101010);
        t.line    = pick(0xb0b0b0, 0x4a4a4a);
        t.soft    = pick(0xdcdcdc, 0x363636);
        t.hover   = pick(0xe7e7e7, 0x333333);
        t.ink     = pick(0x141414, 0xf0f0f0);
        t.ink2    = pick(0x525252, 0xb0b0b0);
        t.dye     = pick(0x1746cf, 0x8dabff);
        t.dyeWash = pick(0xd5dffb, 0x23356e);
        t.onDye   = pick(0xffffff, 0x07153f);
        t.bad     = pick(0xb00050, 0xff86b4);
        t.badWash = pick(0xf8d9e5, 0x4f1f34);
    }
    return t;
}

QString paletteName(PaletteId id) { return id == PaletteId::COOL ? "Cool" : "Warm"; }

QString paletteDescription(PaletteId id)
{
    return id == PaletteId::COOL
               ? "Blue to straw flow on cool grey, with pink for what you select."
               : "Ember flow on plain white or black, with blue for what you select.";
}

QRgb mapColour(PaletteId id, bool diverging, double t)
{
    const Stops& stops = id == PaletteId::COOL ? (diverging ? COOL_DIV : COOL_MAP)
                                               : (diverging ? WARM_DIV : WARM_MAP);
    const double clamped = std::isnan(t) ? 0.0 : std::clamp(t, 0.0, 1.0);
    const double pos     = clamped * (stops.size() - 1);
    const std::size_t i  = std::min(static_cast<std::size_t>(pos), stops.size() - 2);
    const double f       = pos - static_cast<double>(i);
    const auto mix = [f](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * f)); };
    return qRgb(mix(qRed(stops[i]), qRed(stops[i + 1])),
                mix(qGreen(stops[i]), qGreen(stops[i + 1])),
                mix(qBlue(stops[i]), qBlue(stops[i + 1])));
}
