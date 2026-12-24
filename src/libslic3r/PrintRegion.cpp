#include "Exception.hpp"
#include "Print.hpp"

#include <cmath>
#include <mutex>
#include <set>
#include <sstream>
#include "NeoDebug.hpp"

namespace Slic3r {

// NEOTKO_VNOZZLE_TAG — neotko_vnozzle_width lives in NeotkoVNozzle.cpp (light .cpp: Flow.cpp calls it
// and the profile validator links Flow.cpp; keeping it here dragged PrintRegion/MixedFilament in).

size_t neotko_vnozzle_width_tool(const Print& print, unsigned int extruder_1based)
{
    const PrintConfig& cfg = print.config();
    const size_t n_phys    = cfg.nozzle_diameter.values.size();
    const size_t fallback  = extruder_1based > 0 ? size_t(extruder_1based - 1) : 0;
    if (!cfg.neotko_vnozzle_enabled.value || extruder_1based == 0 || extruder_1based <= n_phys)
        return fallback;
    const MixedFilament* mf = print.mixed_filament_manager().mixed_filament_from_id(extruder_1based, n_phys);
    if (mf == nullptr)
        return fallback;
    std::vector<unsigned int> ids{ mf->component_a, mf->component_b };
    for (unsigned int id : MixedFilamentManager::decode_gradient_component_ids(mf->gradient_component_ids, n_phys))
        ids.push_back(id);
    // A manual pattern may name any physical head (per-wall groups split by ','): count them too.
    if (!mf->manual_pattern.empty()) {
        std::string group;
        std::istringstream groups(mf->manual_pattern);
        while (std::getline(groups, group, ','))
            for (const std::string& token : MixedFilamentManager::split_pattern_group_to_tokens(group, n_phys))
                ids.push_back(MixedFilamentManager::physical_filament_from_token(token, *mf, n_phys));
    }
    size_t best = size_t(-1); double best_d = 1e9;
    for (unsigned int id : ids)
        if (id >= 1 && id <= n_phys && cfg.nozzle_diameter.values[id - 1] < best_d) {
            best_d = cfg.nozzle_diameter.values[id - 1]; best = id - 1;
        }
    return best == size_t(-1) ? fallback : best;
}

namespace {

bool internal_solid_infill_uses_sparse_filament(const PrintRegionConfig &config, FlowRole role)
{
    return role == frSolidInfill && std::abs(config.sparse_infill_density.value - 100.) < EPSILON;
}

} // namespace

// 1-based extruder identifier for this region and role.
unsigned int PrintRegion::extruder(FlowRole role) const
{
    size_t extruder = 0;
    if (role == frPerimeter || role == frExternalPerimeter)
        extruder = m_config.wall_filament;
    else if (role == frInfill)
        extruder = m_config.sparse_infill_filament;
    else if (role == frSolidInfill)
        extruder = internal_solid_infill_uses_sparse_filament(m_config, role) ? m_config.sparse_infill_filament : m_config.solid_infill_filament;
    else if (role == frTopSolidInfill)
        extruder = m_config.solid_infill_filament;
    else
        throw Slic3r::InvalidArgument("Unknown role");
    return extruder;
}

Flow PrintRegion::flow(const PrintObject &object, FlowRole role, double layer_height, bool first_layer) const
{
    const PrintConfig          &print_config = object.print()->config();
    ConfigOptionFloatOrPercent config_width;
    // Get extrusion width from configuration.
    // (might be an absolute value, or a percent value, or zero for auto)
    if (first_layer && print_config.initial_layer_line_width.value > 0) {
        config_width = print_config.initial_layer_line_width;
    } else if (role == frExternalPerimeter) {
        config_width = m_config.outer_wall_line_width;
    } else if (role == frPerimeter) {
        config_width = m_config.inner_wall_line_width;
    } else if (role == frInfill) {
        config_width = m_config.sparse_infill_line_width;
    } else if (role == frSolidInfill) {
        config_width = m_config.internal_solid_infill_line_width;
    } else if (role == frTopSolidInfill) {
        config_width = m_config.top_surface_line_width;
    } else {
        throw Slic3r::InvalidArgument("Unknown role");
    }

    if (config_width.value == 0)
        config_width = object.config().line_width;
    
    // Get the configured nozzle_diameter for the extruder associated to the flow role requested.
    // Here this->extruder(role) - 1 may underflow to MAX_INT, but then the get_at() will follback to zero'th element, so everything is all right.
    auto nozzle_diameter = float(print_config.nozzle_diameter.get_at(this->extruder(role) - 1));
    // NEOTKO_VNOZZLE_TAG — Virtual nozzles on: automatic width per tool (see neotko_vnozzle_width).
    if (const double vn_w = neotko_vnozzle_width(print_config, neotko_vnozzle_width_tool(*object.print(), this->extruder(role)),
                                                 role, config_width.percent ? 0. : config_width.value, layer_height, "PrintRegion::flow"); vn_w > 0.)
        config_width = ConfigOptionFloatOrPercent(vn_w, false);
    return Flow::new_from_config_width(role, config_width, nozzle_diameter, float(layer_height));
}

coordf_t PrintRegion::nozzle_dmr_avg(const PrintConfig &print_config) const
{
    return (print_config.nozzle_diameter.get_at(m_config.wall_filament.value    - 1) + 
            print_config.nozzle_diameter.get_at(m_config.sparse_infill_filament.value - 1) +
            print_config.nozzle_diameter.get_at(m_config.solid_infill_filament.value - 1)) / 3.;
}

coordf_t PrintRegion::bridging_height_avg(const PrintConfig &print_config) const
{
    return this->nozzle_dmr_avg(print_config) * sqrt(m_config.bridge_flow.value);
}

void PrintRegion::collect_object_printing_extruders(const PrintConfig &print_config, const PrintRegionConfig &region_config, const bool has_brim, std::vector<unsigned int> &object_extruders)
{
    // These checks reflect the same logic used in the GUI for enabling/disabling extruder selection fields.
    // BBS
    auto num_extruders = (int)print_config.filament_diameter.size();
    auto emplace_extruder = [num_extruders, &object_extruders](int extruder_id) {
    	int i = std::max(0, extruder_id - 1);
        object_extruders.emplace_back((i >= num_extruders) ? 0 : i);
    };
    if (region_config.wall_loops.value > 0 || has_brim)
    	emplace_extruder(region_config.wall_filament);
    if (region_config.sparse_infill_density.value > 0)
        emplace_extruder(region_config.sparse_infill_filament);
    if (region_config.top_shell_layers.value > 0 || region_config.bottom_shell_layers.value > 0)
    	emplace_extruder(region_config.solid_infill_filament);
}

void PrintRegion::collect_object_printing_extruders(const Print &print, std::vector<unsigned int> &object_extruders) const
{
    // PrintRegion, if used by some PrintObject, shall have all the extruders set to an existing printer extruder.
    // If not, then there must be something wrong with the Print::apply() function.
#ifndef NDEBUG
    // BBS
    auto num_extruders = int(print.config().filament_diameter.size());
    assert(this->config().wall_filament    <= num_extruders);
    assert(this->config().sparse_infill_filament       <= num_extruders);
    assert(this->config().solid_infill_filament <= num_extruders);
#endif
    collect_object_printing_extruders(print.config(), this->config(), print.has_brim(), object_extruders);
}

}
