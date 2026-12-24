// NEOTKO_SOLID_CONTINUITY_TAG — «Force solid continuity» (LibreMode, per object / part / height range).
//
// Stock fills a layer by what lies ABOVE each spot: stTop where nothing does, stInternalSolid where the
// next layer covers it. Both are solid, yet they are filled one by one and the border between them prints
// as a groove. «Only one wall on top surfaces» makes it worse: it runs before anything is known to be
// solid and draws the remaining walls along that same border, inside a solid layer.
//
// With the option on:
//  * merge():      a closed zone with top surface and internal solid and no sparse infill is filled as ONE
//                  top surface. Layers listed in "Insert solid layers" are always merged.
//  * wall_mode():  the walls never follow that inner border. Listed layers with visible top get one outer
//                  wall (if «Only one wall on top surfaces» is on); any other layer its normal walls.
//  * blockers():   zones a Sandwich sticker / Sandwich paint / depth recipe works on are left stock,
//                  because those features find their area by surface type.
// Off, or outside LibreMode: nothing here runs. Full notes: docs/WIP/SOLID_CONTINUITY.md
#ifndef slic3r_SolidContinuity_hpp_
#define slic3r_SolidContinuity_hpp_

#include "ExPolygon.hpp"

#include <functional>

namespace Slic3r {

class PrintObject;
class PrintObjectConfig;
class PrintRegionConfig;

namespace SolidContinuity {

enum class WallMode : unsigned char {
    Stock,        // option off (or zone blocked): stock «Only one wall on top surfaces»
    NormalWalls,  // no split along the covered area: the set number of walls, all outside
    Listed        // layer listed in "Insert solid layers": one outer wall where top surface shows
};

bool     enabled(const PrintObjectConfig &object_config, const PrintRegionConfig &region_config);
// layer_idx: index in PrintObject::layers() (0-based, raft not counted).
WallMode wall_mode(const PrintObjectConfig &object_config, const PrintRegionConfig &region_config, size_t layer_idx);

// Area of this layer that belongs to a Sandwich sticker, Sandwich paint or a depth recipe.
// with_mixed_depth: include the MixedFilament depth zones (they exist only from posPrepareInfill on).
ExPolygons blockers(const PrintObject &object, size_t layer_idx, bool with_mixed_depth);
bool       touches(const ExPolygon &zone, const ExPolygons &blockers);

// Last step of PrintObject::prepare_infill().
void merge(PrintObject &object, const std::function<void()> &throw_if_canceled);

} // namespace SolidContinuity
} // namespace Slic3r

#endif // slic3r_SolidContinuity_hpp_
