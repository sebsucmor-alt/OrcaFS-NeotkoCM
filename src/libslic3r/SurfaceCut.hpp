// NEOTKO_SURFACECUT_TAG (22-dic-2026) — Surface Cut: splits an object into pieces along closed curves drawn on its
// surface, with connectors, and without a solid boolean. Owner doc: docs/WIP/SURFACE_CUT.md.
// The engine is SurfaceCutCore.hpp (plain C++, shared with the Editor); this file ties it to ModelObject.
#ifndef slic3r_SurfaceCut_hpp_
#define slic3r_SurfaceCut_hpp_

#include "Model.hpp"
#include "Point.hpp"
#include "TriangleMesh.hpp"

#include <memory>
#include <string>
#include <vector>

namespace Slic3r {
class AABBMesh;

// Not called SurfaceCut: Orca already has a struct with that name (CutSurface.hpp, the emboss tool).
namespace NeoCut {

// Clip: a loose clip with two arms at each end, a hole in both pieces. Snap: the same arms growing from one of the pieces.
// Magnet: a round hole in both pieces for a disc magnet; a small dot next to it marks the piece that takes the magnet mark up.
// Pin and Snap grow from the piece that keeps its place (the one that stands on the bed, or the bigger one); Flipped, from the other.
enum class Connector : int { None, Pin, FlippedPin, Dowel, Clip, Snap, FlippedSnap, Magnet };
inline bool clicks(Connector c) { return c == Connector::Clip || c == Connector::Snap || c == Connector::FlippedSnap; }

// EasyPrint: the cut goes into the object and ends in a flat base, chosen so that the piece prints lying on it with the
// least support. FlatBase: the same by hand. Curved: the thinnest cap that joins the curve.
enum class Shape : int { EasyPrint, FlatBase, Curved };

// How the two sides of a cut join. Lengths in mm on the bed (the scale of the object does not touch them).
struct Joint
{
    Shape     shape     = Shape::EasyPrint;
    Connector connector = Connector::Clip;
    int       sides     = 6;      // 24 round, 6, 4, 3 (not for clips)
    int       count     = 0;      // placed automatically; 0 = as many as the cut asks for
    double    size      = 8.;     // across
    double    length    = 10.;    // into the other piece
    double    clearance = 0.15;   // around the connector, per side
    double    gap       = 0.1;    // between the two faces (the edge stays closed)
    double    bulge     = 0.;     // Curved: the cap curves into the bigger piece (negative: into the smaller one)
    double    depth     = 5.;     // FlatBase: below the deepest point of the curve
    double    wall      = 45.;    // FlatBase: degrees between the wall and the base
    double    tilt_up   = 0.;     // FlatBase: degrees
    double    tilt_side = 0.;
    int       strength  = 1;      // clicks: 0 soft, 1 medium, 2 firm
    bool      permanent = false;  // clicks: a square hook, it does not come out
    double    thickness = 0.;     // clicks: the other side of the clip (0 = half its size)
    double    magnet_d  = 6.;     // magnets: the disc itself, and the space around it per side
    double    magnet_h  = 3.;
    double    magnet_clearance = 0.1;
    bool      guide_pin = true;   // magnets: a pin next to it when a cut has only one, so that the piece cannot turn
    bool operator==(const Joint& o) const {
        return connector == o.connector && sides == o.sides && count == o.count && size == o.size && length == o.length &&
               clearance == o.clearance && gap == o.gap && bulge == o.bulge && shape == o.shape && depth == o.depth && wall == o.wall &&
               tilt_up == o.tilt_up && tilt_side == o.tilt_side && strength == o.strength && permanent == o.permanent && thickness == o.thickness && magnet_d == o.magnet_d && magnet_h == o.magnet_h &&
               magnet_clearance == o.magnet_clearance && guide_pin == o.guide_pin;
    }
    bool operator!=(const Joint& o) const { return !(*this == o); }
};

// One cut. Everything in the object frame: it follows the object when it is moved, turned or scaled.
struct Curve
{
    PaintSurfacePath   path;             // closed
    bool               own = false;      // `joint` is its own; false = the one of all the cuts
    Joint              joint;
    bool               by_hand = false;  // `sites` say where the connectors go (none = no connectors)
    std::vector<Vec3d> sites;
    bool operator==(const Curve& o) const { return path == o.path && own == o.own && joint == o.joint && by_hand == o.by_hand && sites == o.sites; }
    bool operator!=(const Curve& o) const { return !(*this == o); }
};

// Smooth handles for every point (Catmull-Rom), as a ring has: after adding or moving points by hand.
void smooth_handles(PaintSurfacePath& path);

struct Warning
{
    std::string        text;             // English, one of the messages of the engine
    int                curve   = -1;
    bool               serious = false;  // the cut must not be done
    std::vector<Vec3d> where;            // object frame
};
struct Site { int curve = 0; Vec3d p = Vec3d::Zero(); bool fits = false; double strain = 0.; double size = 0., length = 0.; };   // strain: % the arm of a clip stretches going in
struct Base { bool flat = false; double depth = 0., wall = 45., tilt_up = 0., tilt_side = 0., area = 0.; };

struct Preview
{
    bool                 ok = false;
    std::string          error;
    std::vector<Warning> warnings;
    indexed_triangle_set caps, pins;     // object frame
    std::vector<int>     cap_facets;     // facets of `caps` that belong to each curve
    std::vector<Site>    sites;          // every connector asked for, in order
    std::vector<Base>    bases;          // the flat base of each curve
    int                  laid = 0;       // pieces that can lie on their flat base
    double               support = 0.;   // mm2 that ask for support, each piece as it would be laid
    std::vector<double>  volumes;        // mm3 of each piece
    size_t               open_edges = 0; // of all the pieces
    int                  ms = 0;
    bool serious() const { if (!ok) return true; for (const Warning& w : warnings) if (w.serious) return true; return false; }
};

// The model parts of an object as one mesh, ready to be cut. Holds no pointer to the model: it can go to a worker thread.
class Source
{
public:
    Source(const ModelObject& object, size_t instance);
    ~Source();
    bool             empty() const;
    const AABBMesh&  aabb() const;       // object frame: what the curves are drawn on
    const Transform3d& to_mm() const;    // object frame -> real mm (the instance without its offset)
    // The full turn that the plane (o, n) draws on the part nearest to `near_to`. Object frame. Empty = none, `error` says why.
    PaintSurfacePath ring(const Vec3d& o, const Vec3d& n, const Vec3d& near_to, std::string& error) const;
    Preview          preview(const std::vector<Curve>& curves, const Joint& all) const;
private:
    friend bool cut(const ModelObject&, size_t, const std::vector<Curve>&, const Joint&, bool, bool, bool, Model&, std::string&);
    struct Impl;
    std::unique_ptr<Impl> m;
};

// Does the cut. `out` receives one object per piece (or one object with every piece as a part, `as_parts`) and one per
// loose dowel, with the instances, settings, filaments and painting of `object`. `lay_apart` puts the pieces in a row,
// and with `lay_flat` each one turned to lie on its flat base.
// Returns false, with nothing in `out`, when it cannot be done.
bool cut(const ModelObject& object, size_t instance, const std::vector<Curve>& curves, const Joint& all, bool as_parts,
         bool lay_apart, bool lay_flat, Model& out, std::string& error);

} // namespace NeoCut
} // namespace Slic3r

#endif // slic3r_SurfaceCut_hpp_
