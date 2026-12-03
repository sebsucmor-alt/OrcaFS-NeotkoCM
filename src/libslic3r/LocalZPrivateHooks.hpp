// NEOTKO — optional private extension of Local-Z (folder src/libslic3r/neotko_private, not
// distributed; see the top-level CMakeLists.txt). Without it every plug below is a no-op and the
// Local-Z planner, emission and wipe-tower plan behave exactly as before.
#pragma once

#include <memory>
#include <vector>

#include "ExPolygon.hpp"

namespace Slic3r {

class Print;
class PrintObject;
class Layer;
class ExtrusionEntityCollection;
struct LocalZInterval;
struct SubLayerPlan;

namespace local_z_private {

#ifdef NEOTKO_PRIVATE_TOWER
// Adds the extension's sub-layer passes to the Local-Z plan of this object (layers the stock
// planner left alone only).
void extend_plan(const PrintObject                          &print_object,
                 const std::vector<std::vector<ExPolygons>> &segmentation,
                 std::vector<LocalZInterval>                &intervals,
                 std::vector<SubLayerPlan>                  &plans);

// Emission: splits a collection already clipped to one of the plan's `ring_masks` into one
// bucket per physical extruder (index = extruder - 1). Returns false when nothing was split.
bool split_for_pass(const Print                                             &print,
                    const PrintObject                                       *print_object,
                    const SubLayerPlan                                      &plan,
                    unsigned int                                             mixed_id,
                    const ExtrusionEntityCollection                         &clipped,
                    bool                                                     infill,
                    std::vector<std::unique_ptr<ExtrusionEntityCollection>> &out_by_extruder);

// Wipe-tower plan: the 0-based extruders the emission above will use for this pass and mask.
void pass_extruders(const Print               &print,
                    const PrintObject         *print_object,
                    const Layer               &layer,
                    const SubLayerPlan        &plan,
                    unsigned int               mixed_id,
                    const ExPolygons          &mask,
                    bool                       include_infill,
                    std::vector<unsigned int> &extruders);
// Tool ordering: 0 = this mixed region prints at the nominal z (as always), 1 = its walls print only
// in sub-layer passes on this layer, 2 = its walls AND fills do.
int region_pass_mode(const PrintObject &print_object, size_t layer_id, unsigned int mixed_id);
#else
inline int region_pass_mode(const PrintObject &, size_t, unsigned int) { return 0; }
inline void extend_plan(const PrintObject &, const std::vector<std::vector<ExPolygons>> &,
                        std::vector<LocalZInterval> &, std::vector<SubLayerPlan> &) {}
inline bool split_for_pass(const Print &, const PrintObject *, const SubLayerPlan &, unsigned int,
                           const ExtrusionEntityCollection &, bool,
                           std::vector<std::unique_ptr<ExtrusionEntityCollection>> &) { return false; }
inline void pass_extruders(const Print &, const PrintObject *, const Layer &, const SubLayerPlan &, unsigned int,
                           const ExPolygons &, bool, std::vector<unsigned int> &) {}
#endif

} // namespace local_z_private
} // namespace Slic3r
