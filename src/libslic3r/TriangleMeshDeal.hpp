#pragma once

#ifndef libslic3r_TriangleMeshDeal_hpp_
#define libslic3r_TriangleMeshDeal_hpp_

#include "TriangleMesh.hpp"

namespace Slic3r {
class TriangleMeshDeal
{
public:
    static TriangleMesh smooth_triangle_mesh(const TriangleMesh& mesh, bool& ok);
    // Largest distance from a vertex of `moved` to the surface of `original` (mesh units).
    // Loop subdivision pulls the skin inwards at edges and corners; this tells how far, so
    // whatever is mapped from the old skin onto the new one (painting) knows how far to look.
    static float max_skin_offset(const TriangleMesh& original, const TriangleMesh& moved);
};
} // namespace Slic3r

#endif // libslic3r_TriangleMeshDeal_hpp_
