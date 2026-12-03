#ifndef slic3r_MixedPatternPaint_hpp_
#define slic3r_MixedPatternPaint_hpp_

// NEOTKO 13-nov-2026 — Painting with a MixedFilament whose manual pattern has per-wall groups ("12,21,4").
//
// A grouped pattern is NOT collapsed onto one physical filament per layer: the mix keeps its own id and the
// G-code picks a filament per wall (MixedFilamentManager::resolve_perimeter, GCode.cpp
// split_extrusion_collection_for_multi_perimeter_pattern, ToolOrdering ordered_perimeter_extruders). That already
// works when a whole object uses the mix, because the object's region carries the mix id. Painted areas, however,
// only had target regions for physical filaments (and for mixes with their own walls), so the painted area of a
// grouped-pattern mix found no target and was dropped (gravity.log: WALLS_MISSING_TARGET extruders=[<mix id>]).
//
// This adds, for every grouped-pattern mix used by the paint, one painted region per parent whose
// wall / solid / sparse filament IS the mix id — the same region the whole-object case already prints.
// It deliberately does NOT go through `painting_extruders` (that list must hold physical ids only, see the
// NEOTKO_WIPETOWER_BUGFIX_TAG note in PrintApply.cpp).

#include <vector>

namespace Slic3r {

class MixedFilamentManager;

namespace mixed_pattern_paint {

// True when `state` (1-based) is a mixed filament whose manual pattern has per-wall groups (contains ',').
bool is_grouped_pattern_state(const MixedFilamentManager &mixed_mgr, unsigned int state, size_t num_physical);

// Extra walls for a grouped-pattern painted region: the per-color value of `state` if set (> 0), else the scalar.
int extra_walls_for_state(unsigned int state, int scalar_extra_walls, const std::vector<int> &per_color_extra_walls);

// MixedFilament+ (13-nov-2026): the filament for the fills of a grouped-pattern mix on `layer_index`.
//   cap = false → sparse + internal solid infill: the row's infill_group.
//   cap = true  → top / bottom surfaces: the row's cap_group, or (plus rows) the outer wall group.
// Returns 0 when the row has nothing to say, so the caller keeps its old answer (the innermost wall group).
// ToolOrdering (plan) and GCode (emission) both call this through LayerTools, so plan == emission.
unsigned int fill_filament(const MixedFilamentManager &mixed_mgr, unsigned int mixed_id, size_t num_physical,
                           int layer_index, bool cap);

} // namespace mixed_pattern_paint
} // namespace Slic3r

#endif // slic3r_MixedPatternPaint_hpp_
