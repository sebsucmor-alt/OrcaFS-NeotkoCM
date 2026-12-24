// NEOTKO_SURFACE_TAG — Surface Effects (2_51): an effect on the mesh inside a Surface shape (the closed
// line of Draw on surface). Smooth (repair or sculpt), Texture (a grey image as relief) and Rust (pits).
// Light file on purpose: no PrintConfig, no nanosvg. Everything in the OBJECT frame.
#ifndef slic3r_SurfaceEffects_hpp_
#define slic3r_SurfaceEffects_hpp_

#include "Point.hpp"
#include <admesh/stl.h>
#include <functional>
#include <string>
#include <vector>

namespace Slic3r {
namespace SurfaceEffects {

enum class Kind { Smooth, Texture, Rust };

// A grey image, 0 = black .. 1 = white, row 0 at the top.
struct GreyImage
{
    int                w = 0, h = 0;
    std::vector<float> g;
    bool  empty() const { return w <= 0 || h <= 0 || g.size() < size_t(w) * size_t(h); }
    float at(double u, double v) const;   // u, v in 0..1 (v up), bilinear
};

struct Params
{
    Kind   kind   = Kind::Smooth;
    double detail = 0.2;   // mm: edges inside the zone longer than this are split first (0 = off)
    double blend  = 1.0;   // mm: the effect grows from 0 at the outline to full this far inside
    bool   round  = false; // Detail by Loop subdivision: big facets turn into a curve (else split straight)
    bool   clean  = true;  // 2_52, Texture and Rust: the mesh is cut along the drawing's own edges (no staircase)
    // Smooth
    int  strength = 10;    // passes
    bool keep     = true;  // pull back softly to the original surface (repair) / free (sculpt)
    // Texture: the decal's frame (centre, normal, up), object frame
    const GreyImage *image = nullptr;
    int    pattern = -1;   // SurfacePatterns index; -1 = the image
    Vec3d  centre = Vec3d::Zero(), dir = Vec3d::UnitZ(), up = Vec3d::UnitY();
    double depth  = 0.4;   // mm: white raises this much (negative = engraves)
    double size   = 20.;   // mm: the image's side on the surface
    bool   tile   = true;
    bool   invert = false;
    bool   triplanar = false;   // 20-nov, Wrap "All sides": three projections (X, Y, Z) blended by where each point faces
    double angle  = 0.;    // 20-nov, degrees: turns the texture in its own plane (every projection)
    // Rust
    double rust_depth = 0.3;   // mm
    double pit        = 1.5;   // mm, pit size
    double amount     = 0.4;   // 0..1 of the zone pitted
    int    seed       = 1;
    size_t max_tris   = 6000000;   // Detail stops here
    size_t round_tris = 1500000;   // Round stops here (20-nov: 3 passes on a 40k cube made 2.4 M tris, 78 s)
    size_t clean_tris = 1500000;   // Clean edges stops halving once it has added these
    // 20-nov: how far it got, 0..100, called from the thread running it. Return false to stop (Cancel).
    std::function<bool(int)> progress;
};

struct Result
{
    indexed_triangle_set mesh;            // the whole part, changed inside the zone
    size_t      tris_before = 0, tris_after = 0, zone_tris = 0, zone_verts = 0;
    size_t      open_edges = 0;
    bool        detail_capped = false;
    double      max_move = 0.;            // mm, the most any point moved
    std::string log;                      // what each step did, for the [EFFECTS] line
    std::string error;                    // empty = ok
    std::vector<Vec3f> flat;              // 22-dic: where each corner of `mesh` was before the effect moved it (PaintTransfer::transfer_displaced)
    std::vector<int> zone_faces;          // faces of `mesh` in the zone (Preview draws only these)
};

// The grey the texture gives at point `q` (object frame) with normal `n`: 0..1 after Invert, or -1 where there is
// no texture (an image without Tile, outside it). Apply, the live view on the zone and Preview all read this.
double texture_value(const Params &p, const Vec3d &q, const Vec3d &n);

// The frame a painted mask lays Texture from (Front): its area-weighted centre and mean normal, into p.centre /
// p.dir / p.up. False if the mask has no area.
bool mask_frame(const indexed_triangle_set &mask, Params &p);

// `part` = the part's mesh in the object frame; `curve` = the Surface shape's closed line on it
// (paint_surface_curve), object frame.
Result apply(const indexed_triangle_set &part, const std::vector<Vec3d> &curve, const Params &p);

// The zone = a painted mask: the painter's sub-facets the user picked (one colour, one patch), object frame.
// Texture is laid from the mask's own centre and mean normal.
Result apply_mask(const indexed_triangle_set &part, const indexed_triangle_set &mask, const Params &p);

// How many of the curve's points lie on this part (within `tol` mm): picks the part the shape is on.
size_t curve_points_on(const indexed_triangle_set &part, const std::vector<Vec3d> &curve, double tol = 0.05);

} // namespace SurfaceEffects
} // namespace Slic3r

#endif
