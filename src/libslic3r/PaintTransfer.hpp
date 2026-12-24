// NEOTKO_PAINTCARRY_TAG — carry the painting of the inputs of a boolean over to its result.
#ifndef slic3r_PaintTransfer_hpp_
#define slic3r_PaintTransfer_hpp_

#include "Point.hpp"
#include "TriangleMesh.hpp"

#include <memory>
#include <vector>

namespace Slic3r {

class ModelObject;
class ModelVolume;

namespace PaintTransfer {

// One piece the painting comes from: a model part of one of the inputs of the boolean.
struct Source
{
    const ModelVolume *volume   = nullptr;
    Transform3d        to_world = Transform3d::Identity(); // volume mesh coords -> world
    // Filament the unpainted skin of this piece prints with (1-based). The unpainted skin of the
    // result is coloured with it, so the result keeps the colour each input had.
    int filament = 1;
    // The tool of a Difference: what is left of its skin in the result is the wall of the cut,
    // which stays unpainted (prints with the result's own filament).
    bool cutter = false;
};

struct Stats
{
    size_t layers  = 0; // paint layers written on the target
    size_t samples = 0; // points looked up on the sources
    size_t searches = 0; // of those, the ones that needed a search over a whole source mesh
    size_t tie_searches = 0; // searches over earlier sources for the tie check
    // Where the time goes (ms): preparing the sources, loading their painting, resampling, storing.
    long   prepare_ms = 0, load_ms = 0, resample_ms = 0, store_ms = 0;
};

// Whether the volume has any painting this module carries (support, seam, colour, fuzzy skin, and since 22-dic-2026 the Sandwich /
// ColorStitch recipes and the Texture Bump zones, with their slot tables).
bool has_painting(const ModelVolume &volume);
// Whether transfer() from these sources has anything to do: some painting, or inputs with
// different filaments (whose unpainted skin then gets painted). Used to decide whether to tell
// the user to wait.
bool worth_transferring(const std::vector<Source> &sources);

// Filament a model part prints with: its own, else its object's, else the first one.
int effective_filament(const ModelVolume &volume);

// Every model part of `object`, placed with its first instance.
void append_object_sources(const ModelObject &object, bool cutter, std::vector<Source> &out);

// The sources prepared once (search trees, painting loaded) for several targets, as when one
// mesh is split into many pieces.
// In a facet map of Transfer::to(): a new facet that stays unpainted.
constexpr int FACET_UNPAINTED = -2;

class Transfer
{
public:
    explicit Transfer(std::vector<Source> sources);
    ~Transfer();
    // See transfer() below. With one source, `facet_map` (from FacetMatcher::match()) may say
    // which facets of the target are facets of the source: their painting is copied as it is and
    // only the rest is resampled (a cut, where only the facets along the plane are new).
    // FACET_UNPAINTED in the map leaves that facet unpainted without sampling it (the cap of a cut).
    // NEOTKO_REMESH_TAG 28-oct — `reach` (mm): how far the target skin may lie from the sources'
    // and still take their painting. 0 = a boolean (a few microns). A remesh moves the skin up to
    // about a voxel, so it passes more.
    Stats to(ModelVolume &target, const Transform3d &target_to_world, int base_filament, const std::vector<int> *facet_map = nullptr,
             float reach = 0.f);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

// Repaints `target` (support, seam, colour and fuzzy skin painting) from `sources`.
// `target_to_world` maps the target mesh into the same world as the sources. Where the skins of
// two sources coincide, the one listed first wins. `base_filament` is the filament the target
// prints with: skin that would be coloured with it is left unpainted.
Stats transfer(const std::vector<Source> &sources, ModelVolume &target, const Transform3d &target_to_world, int base_filament,
               float reach = 0.f);

// The target is a source whose corners were moved after its faces were split (Surface Effects): `flat` = where each corner of the
// target was before moving, in the frame `flat_to_world` maps to the world. Looked up there the painting is exact: looked up on the
// moved skin, a point of a side wall near an edge can be nearer to the top. False = not the same faces, nothing done.
bool transfer_displaced(const std::vector<Source> &sources, ModelVolume &target, const indexed_triangle_set &flat, const Transform3d &flat_to_world,
                        int base_filament);

// Slot numbers of recipes and Texture Bump zones are read for the whole object, but every object counts its own from 1. After
// putting volumes of several objects together: gives a slot used for two different things a free number.
void unify_slots(ModelObject &object);

// Split: a piece cut out of a mesh keeps the very same triangles (same vertices, same corner
// order), so its painting is copied triangle by triangle, exactly and without any search.
// Finds the facets of the pieces in the source. Built once per source, used for every piece.
class FacetMatcher
{
public:
    explicit FacetMatcher(const indexed_triangle_set &source);
    ~FacetMatcher();
    // For each facet of `piece`, the facet of the source it is, or -1 when there is none.
    std::vector<int> match(const indexed_triangle_set &piece) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
// Copies the painting of `source` onto `target` through `facet_map` (from FacetMatcher::match() on
// their meshes). Returns false, without touching `target`, when some facet has no match.
bool copy_painting(const ModelVolume &source, ModelVolume &target, const std::vector<int> &facet_map);

// Replaces the mesh of `volume` with `mesh` (a repair, which rebuilds the mesh) and keeps its
// painting: facets the repair left as they were copy theirs, the new ones are resampled from the
// old mesh. Without painting it is a plain set_mesh().
// `reach` (mm, volume coordinates scaled by the volume matrix) as in Transfer::to(): how far the new
// skin may lie from the old one, for a rebuild that moves the surface (a subdivision smooths it).
// `volume` may already hold paint indices of the old mesh in any layer: they are replaced or dropped, never left behind.
void set_mesh_keep_painting(ModelVolume &volume, TriangleMesh &&mesh, float reach = 0.f);

} // namespace PaintTransfer
} // namespace Slic3r

#endif // slic3r_PaintTransfer_hpp_
