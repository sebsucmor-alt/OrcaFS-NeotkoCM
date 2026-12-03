// SPDX-License-Identifier: GPL-3.0-or-later
// NEOTKO_SURFACE_TAG — adapted from SculptForge src/core/BrushAlpha.cpp (islandmed/SculptForge, GPL-3.0-or-later).
// See SurfacePatterns.hpp for what changed.
#include "SurfacePatterns.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace Slic3r {
namespace SurfacePatterns {

namespace {

constexpr float kPi = 3.14159265f;

float smooth01(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
uint32_t hash2(int x, int y, uint32_t seed)
{
    uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}
float hash01(int x, int y, uint32_t seed) { return float(hash2(x, y, seed) & 0xffffu) / 65535.0f; }
float valueNoise2(float x, float y, uint32_t seed)
{
    const float fx = std::floor(x), fy = std::floor(y);
    const int   ix = int(fx), iy = int(fy);
    const float tx = smooth01(x - fx), ty = smooth01(y - fy);
    auto at = [&](int dx, int dy) { return float(hash2(ix + dx, iy + dy, seed) & 0xffffu) / 65535.0f; };
    const float a = at(0, 0) + (at(1, 0) - at(0, 0)) * tx;
    const float b = at(0, 1) + (at(1, 1) - at(0, 1)) * tx;
    return a + (b - a) * ty;
}
float fbm(float x, float y, uint32_t seed, int octaves = 3)
{
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int o = 0; o < octaves; ++o) {
        sum += valueNoise2(x, y, seed + uint32_t(o)) * amp;
        norm += amp;
        x = x * 2.03f + 1.7f;
        y = y * 2.03f + 3.1f;
        amp *= 0.5f;
    }
    return sum / norm;
}
void worley(float x, float y, uint32_t seed, float &f1, float &f2, uint32_t *id = nullptr)
{
    const int cx = int(std::floor(x)), cy = int(std::floor(y));
    f1 = f2 = 1e9f;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int   gx = cx + dx, gy = cy + dy;
            const float px = float(gx) + hash01(gx, gy, seed), py = float(gy) + hash01(gx, gy, seed + 7);
            const float d  = std::hypot(x - px, y - py);
            if (d < f1) { f2 = f1; f1 = d; if (id) *id = hash2(gx, gy, seed + 13); }
            else if (d < f2) f2 = d;
        }
}
float roundEdge(float u, float v) { return 1.0f - smooth01(std::sqrt(u * u + v * v)); }
float segmentDistance(float px, float py, float ax, float ay, float bx, float by)
{
    const float vx = bx - ax, vy = by - ay;
    const float t  = std::clamp(((px - ax) * vx + (py - ay) * vy) / std::max(vx * vx + vy * vy, 1e-12f), 0.0f, 1.0f);
    return std::hypot(px - (ax + vx * t), py - (ay + vy * t));
}

// ---- the patterns (u, v: one motif = -1..1). Continuous ones have no fading edge. ----
float pores(float u, float v)
{
    float f1, f2; uint32_t id = 0;
    worley(u * 9.0f + 20.0f, v * 9.0f + 20.0f, 41, f1, f2, &id);
    const float r = 0.16f + 0.14f * float(id & 0xffu) / 255.0f;
    return (1.0f - smooth01(f1 / r)) * 0.85f + fbm(u * 14.0f + 5.0f, v * 14.0f + 5.0f, 43) * 0.25f;
}
float cracks(float u, float v)
{
    const float wx = u * 3.2f + (fbm(u * 3.0f + 9.0f, v * 3.0f, 51) - 0.5f) * 0.9f;
    const float wy = v * 3.2f + (fbm(u * 3.0f, v * 3.0f + 9.0f, 53) - 0.5f) * 0.9f;
    float f1, f2;
    worley(wx + 30.0f, wy + 30.0f, 55, f1, f2);
    const float width = 0.035f + 0.04f * fbm(u * 5.0f + 2.0f, v * 5.0f, 57);
    return 1.0f - smooth01((f2 - f1) / width);
}
float scales(float u, float v)
{
    const float rows = 5.0f, size = 2.0f / rows;
    float best = 0.0f;
    const float y = (v + 1.0f) / size;
    for (int r = int(std::floor(y)) - 1; r <= int(std::floor(y)) + 1; ++r) {
        const float shift = (r & 1) ? 0.5f : 0.0f;
        const float x = (u + 1.0f) / size - shift;
        for (int c = int(std::floor(x)) - 1; c <= int(std::floor(x)) + 1; ++c) {
            const float dx = x - (float(c) + 0.5f), dy = y - float(r);
            const float d = std::hypot(dx, dy * 1.15f);
            if (d > 0.62f || dy > 0.1f) continue;
            const float h = (1.0f - smooth01(d / 0.62f)) * (0.55f + 0.45f * smooth01(-dy / 0.6f));
            best = std::max(best, h * (0.85f + 0.15f * float(r & 1)));
        }
    }
    return best;
}
float rivets(float u, float v)
{
    const float cell = 2.0f / 3.0f;
    const float cx = (std::floor((u + 1.0f) / cell) + 0.5f) * cell - 1.0f;
    const float cy = (std::floor((v + 1.0f) / cell) + 0.5f) * cell - 1.0f;
    const float d  = std::hypot(u - cx, v - cy) / (cell * 0.3f);
    return d < 1.0f ? std::sqrt(1.0f - d * d) : 0.0f;
}
float stitches(float u, float v)   // stamp
{
    const float seam = 0.35f * (1.0f - smooth01(std::abs(u) / 0.05f));
    float stitch = 0.0f;
    for (int k = -4; k <= 4; ++k) {
        const float y = float(k) * 0.22f;
        const float d = segmentDistance(u, v, -0.32f, y - 0.06f, 0.32f, y + 0.06f);
        stitch = std::max(stitch, 1.0f - smooth01(d / 0.055f));
    }
    return std::max(seam, stitch) * smooth01((1.0f - std::abs(v)) / 0.15f) * smooth01((1.0f - std::abs(u)) / 0.3f);
}
float weave(float u, float v)
{
    const float f = 6.0f;
    const float x = (u + 1.0f) * f, y = (v + 1.0f) * f;
    const int   ix = int(std::floor(x)), iy = int(std::floor(y));
    const float warp = std::sin(kPi * (x - float(ix)));
    const float weft = std::sin(kPi * (y - float(iy)));
    const bool  warpOnTop = ((ix + iy) & 1) == 0;
    const float along = warpOnTop ? std::sin(kPi * (y - float(iy))) : std::sin(kPi * (x - float(ix)));
    const float top   = (warpOnTop ? warp : weft) * (0.6f + 0.4f * along);
    const float under = (warpOnTop ? weft : warp) * 0.45f;
    return std::max(top, under);
}
float bark(float u, float v)
{
    const float warp   = (fbm(u * 2.0f + 4.0f, v * 0.6f, 61, 4) - 0.5f) * 1.2f;
    const float ridge  = 1.0f - std::abs(std::sin((u * 3.5f + warp) * kPi));
    const float breaks = fbm(u * 6.0f, v * 2.0f + 7.0f, 63);
    return std::pow(ridge, 0.6f) * (0.55f + 0.45f * breaks);
}
float strata(float u, float v)
{
    const float y     = v * 4.0f + (fbm(u * 1.5f + 3.0f, v * 0.8f, 71) - 0.5f) * 1.6f;
    const float layer = y - std::floor(y);
    return smooth01(layer / 0.75f) * 0.75f + fbm(u * 8.0f, v * 8.0f + 11.0f, 73) * 0.3f;
}
float wrinkles(float u, float v)   // stamp
{
    float lines = 0.0f;
    for (int k = -3; k <= 3; ++k) {
        const float y = float(k) * 0.2f + 0.05f * std::sin(u * 2.5f + float(k)) + 0.12f * u * u;
        const float len = 0.75f - 0.06f * float(std::abs(k));
        const float along = smooth01((len - std::abs(u)) / 0.25f);
        lines = std::max(lines, (1.0f - smooth01(std::abs(v - y) / 0.035f)) * along);
    }
    return lines * roundEdge(u, v * 0.8f);
}
float folds(float u, float v)   // stamp
{
    float out = 0.0f;
    for (int k = -1; k <= 1; ++k) {
        const float y = float(k) * 0.42f + 0.18f * u * u;
        const float d = v - y;
        const float roll = d < 0.0f ? 1.0f - smooth01(-d / 0.08f) : 1.0f - smooth01(d / 0.3f);
        out = std::max(out, roll * smooth01((0.85f - std::abs(u)) / 0.35f));
    }
    return out * roundEdge(u * 0.9f, v * 0.9f);
}
float hair(float u, float v)   // stamp
{
    const float x = u + 0.12f * std::sin(v * 2.2f) + 0.05f * std::sin(v * 5.0f + u * 3.0f);
    const float s = (x + 1.0f) * 22.0f * 0.5f;
    const int   is = int(std::floor(s));
    const float across = s - float(is) - 0.5f;
    const float bright = 0.55f + 0.45f * hash01(is, 0, 81);
    const float width  = 0.22f + 0.15f * hash01(is, 1, 81);
    const float strand = 1.0f - smooth01(std::abs(across) / width);
    const float ends   = smooth01((0.85f - std::abs(v + 0.2f * (hash01(is, 2, 81) - 0.5f))) / 0.3f);
    return strand * bright * ends * smooth01((1.0f - std::abs(u)) / 0.2f);
}
float dots(float u, float v)
{
    const float cell = 2.0f / 7.0f;
    const float cx = (std::floor((u + 1.0f) / cell) + 0.5f) * cell - 1.0f;
    const float cy = (std::floor((v + 1.0f) / cell) + 0.5f) * cell - 1.0f;
    return 1.0f - smooth01(std::hypot(u - cx, v - cy) / (cell * 0.32f));
}
float cobble(float u, float v)
{
    float f1, f2; uint32_t id = 0;
    worley(u * 3.2f + 40.0f, v * 3.2f + 40.0f, 91, f1, f2, &id);
    const float edge = smooth01((f2 - f1) / 0.32f);
    const float dome = std::sqrt(std::max(0.0f, edge)) * (0.8f + 0.2f * float(id & 0xffu) / 255.0f);
    return dome * 0.85f + fbm(u * 10.0f + 3.0f, v * 10.0f, 93) * 0.15f * edge;
}
float leather(float u, float v)
{
    float f1, f2, g1, g2;
    worley(u * 11.0f + 7.0f, v * 11.0f + 7.0f, 95, f1, f2);
    const float pebble = smooth01((f2 - f1) / 0.22f);
    worley(u * 4.0f + 13.0f, v * 4.0f + 13.0f, 97, g1, g2);
    const float crease = smooth01((g2 - g1) / 0.06f);
    return pebble * 0.7f * crease + 0.15f * fbm(u * 20.0f, v * 20.0f, 99);
}
float hexplates(float u, float v)
{
    const float scale = 3.0f;
    const float x = (u + 1.0f) * scale, y = (v + 1.0f) * scale;
    const float w = 1.0f, h = 1.7320508f;
    auto nearc = [&](float ox, float oy, float &dx, float &dy) {
        const float cx = (std::floor((x - ox) / w) + 0.5f) * w + ox;
        const float cy = (std::floor((y - oy) / h) + 0.5f) * h + oy;
        dx = x - cx; dy = y - cy;
    };
    float ax, ay, bx, by;
    nearc(0.0f, 0.0f, ax, ay);
    nearc(0.5f, h * 0.5f, bx, by);
    const bool  a_first = ax * ax + ay * ay < bx * bx + by * by;
    const float qx = std::abs(a_first ? ax : bx), qy = std::abs(a_first ? ay : by);
    const float hex = std::max(qx, qx * 0.5f + qy * 0.8660254f);
    return smooth01((0.5f - hex) / 0.09f);
}
float knit(float u, float v)
{
    const float cols = 5.0f, rows = 7.0f;
    const float x = (u + 1.0f) * cols * 0.5f, y = (v + 1.0f) * rows * 0.5f;
    const float fx = x - std::floor(x) - 0.5f, fy = y - std::floor(y);
    const float lx = std::abs(fx) - 0.25f - 0.15f * (fy - 0.5f);
    return std::sqrt(std::max(0.0f, 1.0f - (lx * lx) / 0.04f - (fy - 0.5f) * (fy - 0.5f) / 0.36f));
}
float bolt(float u, float v)   // stamp
{
    const float r = std::hypot(u, v);
    const float washer = 0.45f * (1.0f - smooth01((r - 0.82f) / 0.06f));
    const float qx = std::abs(u), qy = std::abs(v);
    const float hex  = std::max(qx * 0.8660254f + qy * 0.5f, qy);
    const float head = (1.0f - smooth01((hex - 0.55f) / 0.04f)) * (0.85f + 0.15f * (1.0f - r));
    return std::max(washer, head);
}
float chips(float u, float v)
{
    float f1, f2; uint32_t id = 0;
    worley(u * 4.5f + 60.0f, v * 4.5f + 60.0f, 101, f1, f2, &id);
    if ((id & 3u) == 0u) return 0.0f;
    const float facet = 1.0f - smooth01(f1 / (0.35f + 0.2f * float((id >> 2) & 0xffu) / 255.0f));
    return facet * 1.6f;
}

// NEOTKO_SURFACE_TAG 2-dic: the personal build adds its own patterns from neotko_private/ (NEOTKO_PRIVATE_TOWER).
// The public build keeps the 18 SculptForge ones. Indices stay as they are: a project that uses a private
// pattern opens in the public build with no pattern for that zone.
#if NEOTKO_PRIVATE_TOWER
#include "neotko_private/SurfacePatternsPrivate.inc"
#endif

struct Pattern { const char *name; const char *help; bool stamp; float (*f)(float, float); int family; };
// The panel groups the list by family. Indices stay as they are (projects save them); new ones go at the end.
struct Family { const char *name; const char *help; };
const Family kFamilies[] = {
    { "Classic",        "Adapted from SculptForge (islandmed/SculptForge, GPL-3.0): stone, skin, cloth, metal." },
#if NEOTKO_PRIVATE_TOWER
#include "neotko_private/SurfacePatternsPrivateFamilies.inc"
#endif
};
constexpr int kFamilyCount = int(sizeof(kFamilies) / sizeof(kFamilies[0]));
const Pattern kPatterns[] = {
    { "Pores",        "Scattered pores of mixed sizes (negative Depth presses them in).", false, pores, 0 },
    { "Cracks",       "A web of thin cracks, as in dry earth, old paint or stone.", false, cracks, 0 },
    { "Scales",       "Overlapping rounded scales in offset rows, for reptiles and fish.", false, scales, 0 },
    { "Rivets",       "A grid of round rivet heads, for armour and machines.", false, rivets, 0 },
    { "Stitches",     "One seam with cross stitches along it (a single stamp).", true, stitches, 0 },
    { "Fabric Weave", "Threads woven over and under, for cloth and canvas.", false, weave, 0 },
    { "Bark",         "Rough ridges and furrows, as on tree bark.", false, bark, 0 },
    { "Rock Strata",  "Stepped layers of rock, wavy and broken, for cliffs and stone.", false, strata, 0 },
    { "Wrinkles",     "A patch of fine parallel wrinkle lines (a single stamp).", true, wrinkles, 0 },
    { "Skin Folds",   "Soft, broad folds of skin (a single stamp).", true, folds, 0 },
    { "Hair Strands", "A lock of long flowing strands (a single stamp).", true, hair, 0 },
    { "Dot Grid",     "An even grid of soft dots, for studs and patterns.", false, dots, 0 },
    { "Cobblestone",  "Rounded stones packed together with grooves between.", false, cobble, 0 },
    { "Leather Grain","Fine irregular creases between small pebbled bumps.", false, leather, 0 },
    { "Hex Plates",   "A honeycomb of flat hexagonal plates with bevelled gaps.", false, hexplates, 0 },
    { "Knit",         "Rows of interlocking V-shaped loops, for knitted wool.", false, knit, 0 },
    { "Bolt",         "One hexagonal bolt head on a round washer (a single stamp).", true, bolt, 0 },
    { "Chips",        "Broken, angular chips knocked out, for worn stone and paint.", false, chips, 0 },
#if NEOTKO_PRIVATE_TOWER
#include "neotko_private/SurfacePatternsPrivateTable.inc"
#endif
};
constexpr int kCount = int(sizeof(kPatterns) / sizeof(kPatterns[0]));

} // namespace

int         count() { return kCount; }
const char *name(int i) { return i >= 0 && i < kCount ? kPatterns[i].name : ""; }
const char *help(int i) { return i >= 0 && i < kCount ? kPatterns[i].help : ""; }
bool        is_stamp(int i) { return i >= 0 && i < kCount && kPatterns[i].stamp; }
int         family(int i) { return i >= 0 && i < kCount ? kPatterns[i].family : 0; }
int         family_count() { return kFamilyCount; }
const char *family_name(int f) { return f >= 0 && f < kFamilyCount ? kFamilies[f].name : ""; }
const char *family_help(int f) { return f >= 0 && f < kFamilyCount ? kFamilies[f].help : ""; }
float       eval(int i, double u, double v)
{
    if (i < 0 || i >= kCount) return 0.f;
    if (kPatterns[i].stamp && (std::abs(u) > 1. || std::abs(v) > 1.)) return 0.f;
    return std::clamp(kPatterns[i].f(float(u), float(v)), 0.0f, 1.0f);
}

} // namespace SurfacePatterns
} // namespace Slic3r
