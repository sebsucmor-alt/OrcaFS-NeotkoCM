#include "../LocalZPrivateHooks.hpp" // optional private Local-Z extension (no-op without it)
#include "ExtrusionEntity.hpp"
#include "Print.hpp"
#include "ToolOrdering.hpp"
#include "MixedPatternPaint.hpp"   // NEOTKO 13-nov-2026 — MixedFilament+ infill / cap groups
#include "Layer.hpp"
#include "ClipperUtils.hpp"
#include "ParameterUtils.hpp"
#include "../NeoTower.hpp"   // NEOTKO 1-dic-2026 — Classic-only Local-Z tower rule
#include "../ColorStitch.hpp"  // NEOTKO_COLORSTITCH_TAG — NeoDebug + NEOTKO_LOG
#include "../SurfaceEffectProfile.hpp" // NEOTKO_PROFILE_TAG — painter mode
#include <boost/multiprecision/cpp_int.hpp>

// #define SLIC3R_DEBUG

// Make assert active if SLIC3R_DEBUG
#ifdef SLIC3R_DEBUG
    #define DEBUG
    #define _DEBUG
    #undef NDEBUG
#endif

#include <cassert>
#include <limits>
#include <algorithm>
#include <cmath>
#include <map>      // NEOTKO_SUPPORTZONES_TAG s289 — roles por familia y por capa
#include <set>      // NEOTKO_COLORSTITCH_TAG — parse_colorstitch_pattern_1based
#include <cstdlib>
#include <sstream>

#include <libslic3r.h>

namespace Slic3r {

const static bool g_wipe_into_objects = false;

namespace {

unsigned int resolve_mixed_with_layer_heights(const MixedFilamentManager *mixed_mgr,
                                              size_t                      num_physical,
                                              unsigned int                filament_id_1based,
                                              int                         layer_index,
                                              float                       layer_print_z,
                                              float                       layer_height,
                                              float                       layer_height_a,
                                              float                       layer_height_b,
                                              float                       base_layer_height,
                                              const PrintObject*          current_object = nullptr)
{
    // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change beyond
    // the previously-applied fallback (kept below). Traces every exit path for a
    // suspect id so we can see exactly which branch hands back an out-of-range
    // value, since the plain fallback alone did not stop the crash.
    const bool dbg = NeoDebug::enabled(NeoDebug::TOOLORDER) && filament_id_1based > num_physical && num_physical > 0;
    const bool is_mixed_result = mixed_mgr && mixed_mgr->is_mixed(filament_id_1based, num_physical);
    if (dbg) {
        std::ostringstream _s;
        _s << "RESOLVE_MIXED_ENTER id=" << filament_id_1based << " num_physical=" << num_physical
           << " is_mixed=" << is_mixed_result << " layer_index=" << layer_index;
        NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
    }

    if (!(mixed_mgr && is_mixed_result)) {
        // NEOTKO_WIPETOWER_BUGFIX_TAG — filament_id_1based > num_physical but
        // is_mixed() says false: mixed_index_from_filament_id() couldn't find an
        // enabled MixedColor row for this id (e.g. it was disabled/deleted after
        // being assigned to this object's support/wall/infill filament). That is
        // NOT a valid physical id either, so returning it raw leaks an
        // out-of-range value into ToolOrdering's lt.extruders, which later indexes
        // wipe_volumes (sized for num_physical only) out of bounds and crashes
        // solve_extruder_order(). Physical ids are always <= num_physical, so fall
        // back to filament 1 instead of propagating the broken virtual id.
        if (num_physical > 0 && filament_id_1based > num_physical) {
            if (dbg) NeoDebug::write(NeoDebug::TOOLORDER, "RESOLVE_MIXED_EXIT branch=not_mixed_fallback result=1");
            return 1;
        }
        if (dbg) NeoDebug::write(NeoDebug::TOOLORDER, "RESOLVE_MIXED_EXIT branch=not_mixed_passthrough result=" + std::to_string(filament_id_1based));
        return filament_id_1based;
    }

    const MixedFilament *mixed_row = mixed_mgr->mixed_filament_from_id(filament_id_1based, num_physical);
    if (dbg) {
        std::ostringstream _s;
        _s << "RESOLVE_MIXED_ROW found=" << (mixed_row != nullptr)
           << " component_a=" << (mixed_row ? mixed_row->component_a : 0u)
           << " component_b=" << (mixed_row ? mixed_row->component_b : 0u)
           << " gradient_enabled=" << (mixed_row ? mixed_row->gradient_enabled : false)
           << " custom=" << (mixed_row ? mixed_row->custom : false);
        NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
    }

    // Z-direction gradient short-circuits the legacy A/B layer cycle below: the
    // gradient path needs the per-(object, layer) run lookup performed inside
    // MixedFilamentManager::resolve.
    const bool gradient_active =
        (mixed_row != nullptr && current_object != nullptr) &&
        (mixed_row->gradient_enabled && mixed_row->component_a != mixed_row->component_b) &&
        (layer_index > 0);

    if (mixed_row != nullptr && !mixed_row->custom && !gradient_active && (layer_height_a > 0.f || layer_height_b > 0.f)) {
        const float safe_base = std::max<float>(0.01f, base_layer_height);
        const int ratio_a = std::max(1, int(std::lround((layer_height_a > 0.f ? layer_height_a : safe_base) / safe_base)));
        const int ratio_b = std::max(1, int(std::lround((layer_height_b > 0.f ? layer_height_b : safe_base) / safe_base)));
        const int cycle   = ratio_a + ratio_b;

        if (cycle > 0) {
            if (mixed_row != nullptr) {
                const int pos = ((layer_index % cycle) + cycle) % cycle;
                const unsigned int result = pos < ratio_a ? mixed_row->component_a : mixed_row->component_b;
                if (dbg) NeoDebug::write(NeoDebug::TOOLORDER, "RESOLVE_MIXED_EXIT branch=layer_height_cycle result=" + std::to_string(result));
                return result;
            }
        }
    }

    const unsigned int final_result = mixed_mgr->resolve(filament_id_1based, num_physical, layer_index, layer_print_z, layer_height, false, current_object);
    if (dbg) NeoDebug::write(NeoDebug::TOOLORDER, "RESOLVE_MIXED_EXIT branch=mixed_mgr_resolve result=" + std::to_string(final_result));
    return final_result;
}

bool has_grouped_manual_pattern(const MixedFilamentManager *mixed_mgr,
                                size_t                      num_physical,
                                unsigned int                filament_id_1based)
{
    if (!(mixed_mgr && mixed_mgr->is_mixed(filament_id_1based, num_physical)))
        return false;
    const MixedFilament *mixed_row = mixed_mgr->mixed_filament_from_id(filament_id_1based, num_physical);
    if (mixed_row == nullptr)
        return false;
    const std::string normalized = MixedFilamentManager::normalize_manual_pattern(mixed_row->manual_pattern);
    return normalized.find(',') != std::string::npos;
}

// NEOTKO_MULTIPASS_TAG_START — resolve MixedFilament to component_a, bypassing cycling.
// Used when multipass_perimeter_override is active so WipeTower and GCode see a single
// stable physical tool regardless of the layer_index cycling pattern.
static unsigned int resolve_mixed_component_a(const MixedFilamentManager* mgr,
                                               size_t                      num_physical,
                                               unsigned int                filament_id_1based)
{
    if (mgr && mgr->is_mixed(filament_id_1based, num_physical)) {
        const MixedFilament* mf = mgr->mixed_filament_from_id(filament_id_1based, num_physical);
        if (mf) {
            NeoDebug::write(NeoDebug::TOOLORDER,
                std::string("MP_PERIM_OVERRIDE_BLOCK: mixed_id=") + std::to_string(filament_id_1based)
                + " → component_a=" + std::to_string(mf->component_a)
                + " (cycling suppressed)");
            return mf->component_a;
        }
    }
    return filament_id_1based;
}
// NEOTKO_MULTIPASS_TAG_END

void append_unique_preserve_order(std::vector<unsigned int> &dst, unsigned int value)
{
    if (std::find(dst.begin(), dst.end(), value) == dst.end())
        dst.emplace_back(value);
}

bool internal_solid_infill_uses_sparse_filament(const PrintRegion &region, ExtrusionRole role)
{
    return role == erSolidInfill && std::abs(region.config().sparse_infill_density.value - 100.) < EPSILON;
}

unsigned int sparse_infill_filament_id_1based(const PrintRegion &region)
{
    return region.config().sparse_infill_filament.value;
}

unsigned int infill_filament_id_1based(const LayerTools &layer_tools, const PrintRegion &region, ExtrusionRole role)
{
    if (internal_solid_infill_uses_sparse_filament(region, role))
        return sparse_infill_filament_id_1based(region);
    return is_solid_infill(role) ? region.config().solid_infill_filament.value : sparse_infill_filament_id_1based(region);
}

unsigned int grouped_manual_pattern_mixed_filament_id_for_layer(const LayerTools& layer_tools,
                                                                unsigned int      configured_filament_id_1based)
{
    if (layer_tools.mixed_mgr == nullptr || layer_tools.num_physical == 0)
        return 0;

    if (has_grouped_manual_pattern(layer_tools.mixed_mgr, layer_tools.num_physical, configured_filament_id_1based))
        return configured_filament_id_1based;
    return 0;
}

unsigned int grouped_manual_pattern_infill_filament_1based(const LayerTools&  layer_tools,
                                                           const PrintRegion& region,
                                                           unsigned int       configured_filament_id_1based,
                                                           bool               cap = false)
{
    const unsigned int grouped_id =
        grouped_manual_pattern_mixed_filament_id_for_layer(layer_tools, configured_filament_id_1based);
    if (grouped_id == 0)
        return 0;

    // NEOTKO 13-nov-2026 — MixedFilament+: the row's own infill / cap group wins (0 = nothing to say).
    if (const unsigned int fill = mixed_pattern_paint::fill_filament(*layer_tools.mixed_mgr, grouped_id, layer_tools.num_physical,
                                                                     layer_tools.layer_index, cap); fill != 0)
        return fill;

    const int innermost_perimeter_index = std::max(0, region.config().wall_loops.value - 1);
    return layer_tools.mixed_mgr->resolve_perimeter(grouped_id,
                                                    layer_tools.num_physical,
                                                    layer_tools.layer_index,
                                                    innermost_perimeter_index,
                                                    float(layer_tools.print_z),
                                                    float(layer_tools.layer_height),
                                                    false,
                                                    layer_tools.current_object);
}

void remove_duplicates_preserve_order(std::vector<unsigned int> &values)
{
    std::vector<unsigned int> ordered;
    ordered.reserve(values.size());
    for (unsigned int value : values)
        append_unique_preserve_order(ordered, value);
    values = std::move(ordered);
}

} // namespace


// Shortest hamilton path problem
static std::vector<unsigned int> solve_extruder_order(const std::vector<std::vector<float>>& wipe_volumes, std::vector<unsigned int> all_extruders, std::optional<unsigned int> start_extruder_id) 
{
    // Upstream Snapmaker #754 (236f0d350, Sentry #7256025247): wipe_volumes only has
    // number_of_extruders (physical) rows, so any id above that bound turns the
    // wipe_volumes[id][id2] reads below into an out-of-bounds access. Bail out with the
    // input order untouched instead of crashing.
    // s276 — la sonda temporal NEOTKO_754_PROBE (env var NEOTKO_NO_754 + traza
    // SOLVE_ORDER_BAILOUT) se retiró al cerrar el bug de las zonas de Sandwich que no se
    // generaban con altura de capa variable: no escribió NI UNA línea en todo el plato, así que
    // estas guardas nunca disparan en uso normal y #754 quedó exonerado.
    // ⚠️ La comprobación de `start_extruder_id` es AMPLIACIÓN NUESTRA, no viene de upstream.
    for (auto id : all_extruders)
        if (id >= wipe_volumes.size())
            return all_extruders;
    if (start_extruder_id && *start_extruder_id >= wipe_volumes.size())
        return all_extruders;

    bool add_start_extruder_flag = false;

    if (start_extruder_id) {
        auto start_iter = std::find(all_extruders.begin(), all_extruders.end(), start_extruder_id);
        if (start_iter == all_extruders.end())
            all_extruders.insert(all_extruders.begin(), *start_extruder_id), add_start_extruder_flag = true;
        else
            std::swap(*all_extruders.begin(), *start_iter);
    }
    else {
        start_extruder_id = all_extruders.front();
    }

    unsigned int iterations = (1 << all_extruders.size());
    unsigned int final_state = iterations - 1;
    std::vector<std::vector<float>>cache(iterations, std::vector<float>(all_extruders.size(),0x7fffffff));
    std::vector<std::vector<int>>prev(iterations, std::vector<int>(all_extruders.size(), -1));
    cache[1][0] = 0.;
    for (unsigned int state = 0; state < iterations; ++state) {
        if (state & 1) {
            for (unsigned int target = 0; target < all_extruders.size(); ++target) {
                if (state >> target & 1) {
                    for (unsigned int mid_point = 0; mid_point < all_extruders.size(); ++mid_point) {
                        if(state>>mid_point&1){
                            auto tmp = cache[state - (1 << target)][mid_point] + wipe_volumes[all_extruders[mid_point]][all_extruders[target]];
                            if (cache[state][target] >tmp) {
                                cache[state][target] = tmp;
                                prev[state][target] = mid_point;
                            }
                        }
                    }
                }
            }
        }
    }

    //get res
    float cost = std::numeric_limits<float>::max();
    int final_dst =0;
    for (unsigned int dst = 0; dst < all_extruders.size(); ++dst) {
        if (all_extruders[dst] != start_extruder_id && cost > cache[final_state][dst]) {
            cost = cache[final_state][dst];
            final_dst = dst;
        }
    }

    std::vector<unsigned int>path;
    unsigned int curr_state = final_state;
    int curr_point = final_dst;
    while (curr_point != -1) {
        path.emplace_back(all_extruders[curr_point]);
        auto mid_point = prev[curr_state][curr_point];
        curr_state -= (1 << curr_point);
        curr_point = mid_point;
    };

    if (add_start_extruder_flag)
        path.pop_back();

    std::reverse(path.begin(), path.end());
    return path;
}

std::vector<unsigned int> get_extruders_order(const std::vector<std::vector<float>> &wipe_volumes, std::vector<unsigned int> all_extruders, std::optional<unsigned int>start_extruder_id)
{
#define USE_DP_OPTIMIZE
#ifdef USE_DP_OPTIMIZE
    return solve_extruder_order(wipe_volumes, all_extruders, start_extruder_id);
#else
if (all_extruders.size() > 1) {
        int begin_index = 0;
        auto iter = std::find(all_extruders.begin(), all_extruders.end(), start_extruder_id);
        if (iter != all_extruders.end()) {
            for (int i = 0; i < all_extruders.size(); ++i) {
                if (all_extruders[i] == start_extruder_id) {
                    std::swap(all_extruders[i], all_extruders[0]);
                }
            }
            begin_index = 1;
        }

        std::pair<float, std::vector<unsigned int>> volumes_to_extruder_order;
        volumes_to_extruder_order.first = 10000 * all_extruders.size();
        std::sort(all_extruders.begin() + begin_index, all_extruders.end());
        do {
            float flush_volume = 0;
            for (int i = 0; i < all_extruders.size() - 1; ++i) {
                flush_volume += wipe_volumes[all_extruders[i]][all_extruders[i + 1]];
            }
            if (flush_volume < volumes_to_extruder_order.first) {
                volumes_to_extruder_order = std::pair(flush_volume, all_extruders);
            }
        } while (std::next_permutation(all_extruders.begin() + begin_index, all_extruders.end()));

        if (volumes_to_extruder_order.second.size() > 0)
            return volumes_to_extruder_order.second;
    }
    return all_extruders;

#endif // OPTIMIZE
}

// Returns true in case that extruder a comes before b (b does not have to be present). False otherwise.
bool LayerTools::is_extruder_order(unsigned int a, unsigned int b) const
{
    if (a == b)
        return false;

    for (auto extruder : extruders) {
        if (extruder == a)
            return true;
        if (extruder == b)
            return false;
    }

    return false;
}

// Resolve a 1-based filament ID through the mixed-filament manager for this layer.
unsigned int LayerTools::resolve_mixed_1based(unsigned int filament_id) const
{
    return resolve_mixed_with_layer_heights(mixed_mgr,
                                            num_physical,
                                            filament_id,
                                            this->layer_index,
                                            float(this->print_z),
                                            float(this->layer_height),
                                            mixed_layer_height_a,
                                            mixed_layer_height_b,
                                            mixed_base_layer_height,
                                            this->current_object);
}

// Return a zero based extruder from the region, or extruder_override if overriden.
unsigned int LayerTools::wall_filament(const PrintRegion &region) const
{
	assert(region.config().wall_filament.value > 0);
	unsigned int id = (this->extruder_override == 0) ? region.config().wall_filament.value : this->extruder_override;
	return resolve_mixed_1based(id) - 1;
}

unsigned int LayerTools::sparse_infill_filament(const PrintRegion &region) const
{
	assert(region.config().wall_filament.value > 0);
	unsigned int id = (this->extruder_override == 0) ? sparse_infill_filament_id_1based(region) : this->extruder_override;
    const unsigned int grouped = grouped_manual_pattern_infill_filament_1based(*this, region, id);
	return ((grouped != 0) ? grouped : resolve_mixed_1based(id)) - 1;
}

unsigned int LayerTools::cap_filament(const PrintRegion &region) const
{
	assert(region.config().solid_infill_filament.value > 0);
	unsigned int id = (this->extruder_override == 0) ? region.config().solid_infill_filament.value : this->extruder_override;
    const unsigned int grouped = grouped_manual_pattern_infill_filament_1based(*this, region, id, true);
	return ((grouped != 0) ? grouped : resolve_mixed_1based(id)) - 1;
}

unsigned int LayerTools::solid_infill_filament(const PrintRegion &region) const
{
	assert(region.config().solid_infill_filament.value > 0);
	unsigned int id = (this->extruder_override == 0) ? region.config().solid_infill_filament.value : this->extruder_override;
    const unsigned int grouped = grouped_manual_pattern_infill_filament_1based(*this, region, id);
	return ((grouped != 0) ? grouped : resolve_mixed_1based(id)) - 1;
}

// Returns a zero based extruder this eec should be printed with, according to PrintRegion config or extruder_override if overriden.
unsigned int LayerTools::extruder(const ExtrusionEntityCollection &extrusions, const PrintRegion &region) const
{
	assert(region.config().wall_filament.value > 0);
	assert(region.config().sparse_infill_filament.value > 0);
	assert(region.config().solid_infill_filament.value > 0);
    if (extrusions.has_infill()) {
        const ExtrusionRole role = extrusions.entities.empty() ? erNone : extrusions.entities.front()->role();
        if (internal_solid_infill_uses_sparse_filament(region, role))
            return sparse_infill_filament(region);
        if (role == erTopSolidInfill || role == erBottomSurface)   // NEOTKO 13-nov-2026 — MixedFilament+ caps
            return cap_filament(region);
        return is_solid_infill(role) ? solid_infill_filament(region) : sparse_infill_filament(region);
    }
    return wall_filament(region);
}

static double calc_max_layer_height(const PrintConfig &config, double max_object_layer_height)
{
    double max_layer_height = std::numeric_limits<double>::max();
    for (size_t i = 0; i < config.nozzle_diameter.values.size(); ++ i) {
        double mlh = config.max_layer_height.values[i];
        if (mlh == 0.)
            mlh = 0.75 * config.nozzle_diameter.values[i];
        max_layer_height = std::min(max_layer_height, mlh);
    }
    // The Prusa3D Fast (0.35mm layer height) print profile sets a higher layer height than what is normally allowed
    // by the nozzle. This is a hack and it works by increasing extrusion width. See GH #3919.
    return std::max(max_layer_height, max_object_layer_height);
}

// For the use case when each object is printed separately
// (print->config().print_sequence == PrintSequence::ByObject is true).
ToolOrdering::ToolOrdering(const PrintObject &object, unsigned int first_extruder, bool prime_multi_material)
{
    m_is_BBL_printer = object.print()->is_BBL_printer();
    m_print_full_config = &object.print()->full_print_config();
    m_print_config_ptr = &object.print()->config();
    m_print_object_ptr = &object;
    // Mixed filament support.
    m_mixed_mgr   = &object.print()->mixed_filament_manager();
    m_num_physical = object.print()->config().filament_diameter.size();
    update_mixed_layer_height_settings();
    if (object.layers().empty())
        return;

    // Initialize the print layers for just a single object.
    {
        std::vector<coordf_t> zs;
        zs.reserve(zs.size() + object.layers().size() + object.support_layers().size());
        for (auto layer : object.layers())
            zs.emplace_back(layer->print_z);
        for (auto layer : object.support_layers())
            zs.emplace_back(layer->print_z);
        // NEOTKO_MULTIPASS_TAG_START — include virtual sublayer z values
        // Shared objects skip infill() → empty sublayers; use original's Z values.
        const PrintObject& mp_src_to = object.get_shared_object() ? *object.get_shared_object() : object;
        for (const auto& layer_subs : mp_src_to.multipass_sublayers())
            for (const MultiPassSubLayer& sub : layer_subs)
                zs.emplace_back(sub.print_z);
        // NEOTKO_MULTIPASS_TAG_END
        this->initialize_layers(zs);
    }
    double max_layer_height = calc_max_layer_height(object.print()->config(), object.config().layer_height);

    this->collect_local_z_layers(object);

    // Collect extruders reuqired to print the layers.
    this->collect_extruders(object, std::vector<std::pair<double, unsigned int>>());

    // NEOTKO_MULTIPASS_PRIME_TAG — finalize mp_prime_slots from unique tool sets.
    // Must run after collect_extruders() so mp_tools_set is fully populated.
    for (LayerTools& lt : m_layer_tools) {
        if (lt.is_mp_sublayer && !lt.mp_tools_set.empty()) {
            lt.mp_prime_slots = lt.mp_tools_set.size();
            lt.mp_tools_set.clear();
        }
    }

    // BBS
    // Reorder the extruders to minimize tool switches.
    std::vector<unsigned int> first_layer_tool_order;
    if (first_extruder == (unsigned int) -1) {
        first_layer_tool_order = generate_first_layer_tool_order(object);
    }

    if (!first_layer_tool_order.empty()) {
        this->reorder_extruders(first_layer_tool_order);
    } else {
        this->reorder_extruders(first_extruder);
    }

    this->fill_wipe_tower_partitions(object.print()->config(), object.layers().front()->print_z - object.layers().front()->height, max_layer_height, "single-obj");

    this->collect_extruder_statistics(prime_multi_material);

    this->mark_skirt_layers(object.print()->config(), max_layer_height);
}

bool ToolOrdering::insert_wipe_tower_extruder()
{
    // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
    // wipe_tower_filament is pushed into lt.extruders raw (0-based, `-1`) below,
    // with NO resolve_mixed()/MixedFilament pass at all — if it's set to a
    // MixedColor id this leaks straight through to ToolOrdering/wipe_volumes
    // indexing. Log unconditionally (cheap, called once per ToolOrdering ctor)
    // so we can see the config value regardless of which branch fires.
    if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
        std::ostringstream _s;
        _s << "INSERT_WIPE_TOWER_EXTRUDER enable_prime_tower=" << m_print_config_ptr->enable_prime_tower.value
           << " wipe_tower_filament=" << m_print_config_ptr->wipe_tower_filament.value
           << " m_num_physical=" << m_num_physical;
        NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
    }
    if(!m_print_config_ptr->enable_prime_tower)
        return false;
    // In case that wipe_tower_extruder is set to non-zero, we must make sure that the extruder will be in the list.
    bool changed = false;
    if (m_print_config_ptr->wipe_tower_filament != 0) {
        for (LayerTools& lt : m_layer_tools) {
            if (lt.wipe_tower_partitions > 0) {
                lt.extruders.emplace_back(m_print_config_ptr->wipe_tower_filament - 1);
                sort_remove_duplicates(lt.extruders);
                changed = true;
            }
        }
    }
    if (NeoDebug::enabled(NeoDebug::TOOLORDER))
        NeoDebug::write(NeoDebug::TOOLORDER, std::string("INSERT_WIPE_TOWER_EXTRUDER_EXIT changed=") + (changed ? "1" : "0"));
    return changed;
}

// For the use case when all objects are printed at once.
// (print->config().print_sequence == PrintSequence::ByObject is false).
ToolOrdering::ToolOrdering(const Print &print, unsigned int first_extruder, bool prime_multi_material)
{
    m_is_BBL_printer = print.is_BBL_printer();
    m_print_full_config = &print.full_print_config();
    m_print_config_ptr = &print.config();
    // Mixed filament support.
    m_mixed_mgr   = &print.mixed_filament_manager();
    m_num_physical = print.config().filament_diameter.size();
    update_mixed_layer_height_settings();

    // Initialize the print layers for all objects and all layers.
    // NEOTKO_NEOTOWER_TAG s303 — object_bottom_z debe ser el fondo del objeto MAS BAJO.
    // Upstream lo asignaba dentro del bucle de objetos (`object_bottom_z = ...; break;`), asi
    // que el valor que sobrevivia era el del ULTIMO objeto de la lista. Con todos los objetos
    // apoyados en la cama da igual (mismo fondo) y por eso el bug nunca se vio; con un objeto
    // ELEVADO metia un fondo alto, y la clausula `lt.print_z < object_bottom_z + EPSILON` de
    // fill_wipe_tower_partitions encendia has_wipe_tower en TODOS los planos por debajo,
    // incluidos los que no tienen ningun objeto (has_object=0).
    // Medido (s303, torus-07a en cama + torus-07b elevado a 11.83): object_bottom_z=11.83 en
    // vez de 0 → 75 planos fantasma con capa de torre en la base. La torre se plantaba en la
    // rejilla de un objeto que aun no existe, y las capas reales del objeto de abajo (0.32)
    // llegaban con 0.02-0.04 mm de hueco libre → torre de paja y fallo de impresion.
    // Las 37 capas reales de esa base tienen by_object=1, o sea se sostienen solas: bajar
    // object_bottom_z a 0 apaga los 75 fantasmas sin perder ni una capa buena (verificado en
    // el reparto de WT_RULE). Con el objeto mas bajo en la cama la clausula queda inerte, que
    // es su intencion original: cubrir los planos por DEBAJO del objeto mas bajo (raft,
    // soporte bajo un objeto elevado), nunca por debajo del mas alto.
    coordf_t object_bottom_z = std::numeric_limits<coordf_t>::max();
    coordf_t max_layer_height = 0.;
    {
        std::vector<coordf_t> zs;
        for (auto object : print.objects()) {
            zs.reserve(zs.size() + object->layers().size() + object->support_layers().size());
            for (auto layer : object->layers())
                zs.emplace_back(layer->print_z);
            for (auto layer : object->support_layers())
                zs.emplace_back(layer->print_z);
            // NEOTKO_MULTIPASS_TAG_START — include virtual sublayer z values
            for (const auto& layer_subs : object->multipass_sublayers())
                for (const MultiPassSubLayer& sub : layer_subs)
                    zs.emplace_back(sub.print_z);
            // NEOTKO_MULTIPASS_TAG_END

            // Find first object layer that is not empty and save its print_z
            // NEOTKO_WIPETOWER_DEBUG_TAG s303 — OBZ_PROBE: sonda de object_bottom_z.
            // Sospecha: esta asignacion esta DENTRO del bucle de objetos y ASIGNA en vez de
            // tomar el minimo, asi que el valor final es el del ULTIMO objeto de la lista, no
            // el del mas bajo. Con un objeto elevado eso mete un object_bottom_z alto y la
            // formula base de fill_wipe_tower_partitions (print_z < object_bottom_z) enciende
            // has_wipe_tower en TODOS los planos por debajo, fantasmas incluidos.
            // Solo mide, no cambia nada. Retirar al cerrar.
            {
                const coordf_t _obz_prev = object_bottom_z;
                bool           _obz_hit  = false;
                for (const Layer* layer : object->layers())
                    if (layer->has_extrusions()) {
                        object_bottom_z = std::min<coordf_t>(object_bottom_z,
                                                             layer->print_z - layer->height);
                        _obz_hit = true;
                        break;
                    }
                NEOTKO_LOG(WIPETOWER, "OBZ_PROBE obj='" << object->model_object()->name
                    << "' n_layers=" << object->layers().size()
                    << " found_extrusions=" << (_obz_hit ? 1 : 0)
                    << " obz_before=" << _obz_prev
                    << " obz_after="  << object_bottom_z
                    << (_obz_hit && object_bottom_z > _obz_prev + EPSILON
                        ? "  <<< SUBE: pisa el fondo de un objeto anterior" : ""));
            }

            max_layer_height = std::max(max_layer_height, object->config().layer_height.value);
        }
        // NEOTKO_NEOTOWER_TAG s303 — sin ningun objeto con extrusiones el centinela vuelve a 0
        // (valor original de upstream), asi la clausula by_bottom queda inerte en vez de
        // encender la torre en toda la placa.
        if (object_bottom_z == std::numeric_limits<coordf_t>::max())
            object_bottom_z = 0.;

        // NEOTKO_WIPETOWER_DEBUG_TAG s303 — OBZ_FINAL: el valor que se lleva la formula base.
        {
            coordf_t _obz_true = std::numeric_limits<coordf_t>::max();
            for (auto _o : print.objects())
                for (const Layer* layer : _o->layers())
                    if (layer->has_extrusions()) {
                        _obz_true = std::min<coordf_t>(_obz_true, layer->print_z - layer->height);
                        break;
                    }
            NEOTKO_LOG(WIPETOWER, "OBZ_FINAL object_bottom_z=" << object_bottom_z
                << " minimo_real=" << _obz_true
                << " n_objetos=" << print.objects().size()
                << (object_bottom_z > _obz_true + EPSILON
                    ? "  <<< DIVERGE: se usa el fondo del ULTIMO objeto, no el mas bajo" : "  (coinciden)"));
        }
        this->initialize_layers(zs);
    }
    max_layer_height = calc_max_layer_height(print.config(), max_layer_height);

	// Use the extruder switches from Model::custom_gcode_per_print_z to override the extruder to print the object.
	// Do it only if all the objects were configured to be printed with a single extruder.
	std::vector<std::pair<double, unsigned int>> per_layer_extruder_switches;

    // BBS
	if (auto num_physical = unsigned(print.config().filament_diameter.size());
		num_physical > 1 && print.object_extruders().size() == 1 && // the current Print's configuration is CustomGCode::MultiAsSingle
        //BBS: replace model custom gcode with current plate custom gcode
        print.model().get_curr_plate_custom_gcodes().mode == CustomGCode::MultiAsSingle) {
		// Printing a single extruder platter on a printer with more than 1 extruder (or single-extruder multi-material).
		// There may be custom per-layer tool changes available at the model.
        const size_t num_filaments = (m_mixed_mgr == nullptr) ? num_physical : m_mixed_mgr->total_filaments(num_physical);
        per_layer_extruder_switches = custom_tool_changes(print.model().get_curr_plate_custom_gcodes(), num_filaments);
	}

    // Collect extruders required to print the layers.
    // NEOTKO_MULTIPASS_PRIME_TAG — pre-compute the global maximum multipass_prime_volume across
    // ALL objects so every object's sublayers receive prime_slot consistently.  Without this,
    // an object whose own config has volume=0 would skip prime even when another object in the
    // same print has prime enabled — causing some sublayer toolchanges to fire without priming.
    float global_mp_prime_vol = 0.f;
    for (const PrintObject* obj : print.objects()) {
        const PrintObject& src = obj->get_shared_object() ? *obj->get_shared_object() : *obj;
        if (src.layers().empty()) continue;
        for (const LayerRegion* lr : src.layers().front()->regions())
            global_mp_prime_vol = std::max(global_mp_prime_vol,
                neotko_sandwich_purge_volume(print.config(), lr->region().config()));   // s352o single owner
    }
    // NEOTKO_MULTIPASS_TAG_START — pre-mark LayerTools entries where MP sublayers are populated
    // AND perimeter_override is active. Must run BEFORE all collect_extruders() calls so that
    // MixedFilament objects (iterated before the MP object) already see the blocking flag and
    // resolve to component_a on those layers. Checking sublayer presence (not config flags)
    // ensures only layers where MultiPass actually fires (top/penultimate) are blocked, not
    // every layer of the MP object (which would happen with a plain multipass_enabled check).
    for (const PrintObject* obj : print.objects()) {
        const PrintObject& src = obj->get_shared_object() ? *obj->get_shared_object() : *obj;
        if (src.multipass_sublayers().empty()) continue;
        // NEOTKO_PROFILE_TAG — Fase F: in painter mode the perim_override flag
        // comes from the painted profile's MP payload, not from the preset
        // region config (which is suppressed by painter_mode_obj).
        const bool _po_painter_mode =
            ColorStitch::object_has_any_colorstitch_paint(src.model_object())
            || ColorStitch::object_has_any_colorstitch_stickers(src.model_object()); // NEOTKO_STICKER_TAG
        int li = 0;
        for (const Layer* lyr : src.layers()) {
            if (li < (int)src.multipass_sublayers().size() &&
                !src.multipass_sublayers()[li].empty()) {
                bool perim_ov = false;
                if (_po_painter_mode) {
                    perim_ov = ColorStitch::any_painted_profile_has_perim_override(
                        &src, lyr->print_z, lyr->height);
                } else {
                    for (const LayerRegion* lr : lyr->regions())
                        if (lr->region().config().multipass_perimeter_override.value)
                            { perim_ov = true; break; }
                }
                if (perim_ov) {
                    LayerTools& lt = this->tools_for_layer(lyr->print_z);
                    if (!lt.mp_perim_override_active) {
                        lt.mp_perim_override_active = true;
                        NeoDebug::write(NeoDebug::TOOLORDER,
                            std::string("MP_PERIM_OVERRIDE_PREPASS: print_z=") + std::to_string(lyr->print_z)
                            + (_po_painter_mode ? " [painter]" : "")
                            + " → MixedFilament pre-blocked (sublayers + perimeter_override)");
                    }
                }
            }
            ++li;
        }
    }
    // NEOTKO_MULTIPASS_TAG_END

    // Mark every object's Local-Z layers before considering any purge overrides.
    for (auto object : print.objects())
        this->collect_local_z_layers(*object);

    // Collect extruders reuqired to print the layers.
    for (auto object : print.objects())
        this->collect_extruders(*object, per_layer_extruder_switches, global_mp_prime_vol);

    // NEOTKO_MULTIPASS_PRIME_TAG — finalize mp_prime_slots from unique tool sets.
    // Must run AFTER all collect_extruders() calls so every object has contributed its
    // sublayer tools to mp_tools_set. mp_prime_slots = number of unique tools at that Z,
    // not number of objects — avoids O(N_objects) wipe tower size explosion.
    for (LayerTools& lt : m_layer_tools) {
        if (lt.is_mp_sublayer && !lt.mp_tools_set.empty()) {
            lt.mp_prime_slots = lt.mp_tools_set.size();
            lt.mp_tools_set.clear();
        }
    }

    // Reorder the extruders to minimize tool switches.
    std::vector<unsigned int> first_layer_tool_order;
    if (first_extruder == (unsigned int)-1) {
        first_layer_tool_order = generate_first_layer_tool_order(print);
    }

    if (!first_layer_tool_order.empty()) {
        this->reorder_extruders(first_layer_tool_order);
    }
    else {
        this->reorder_extruders(first_extruder);
    }

    this->fill_wipe_tower_partitions(print.config(), object_bottom_z, max_layer_height, "multi-obj");

    // NEOTKO #501 s143 — revert "wipe tower filament" auto-force (upstream 4143994).
    // This block auto-selected wipe_tower_filament = (most-used extruder)+1. Side effect:
    // with wipe_tower_filament != 0, WipeTower2.cpp:1402 / WipeTower.cpp:678 compute
    //   is_soluble = (idx != wipe_tower_filament-1)
    // → EVERY filament except the chosen wipe one is flagged "soluble", which makes
    // layer_has_soluble_toolchange() true on every toolchange layer → finish_layer()
    // fills the tower slice of the PRIOR layer SOLID (the PVA-only extra purge), e.g.
    // 10.282 mm vs the 6.423 mm sparse baseline on PLA. Removing the force leaves the
    // value at its default 0; every consumer (ToolOrdering:435, Print.cpp:965,
    // WipeTower2:1402) is guarded by `!= 0`, so they cleanly no-op = stock behavior.
#if 0
    if (prime_multi_material) {
        std::map<unsigned int, int> extrudeCount;
        for (const LayerTools& lt : m_layer_tools) {
            for (unsigned int currentExtruder : lt.extruders) {
                extrudeCount[currentExtruder]++;
            }
        }

        unsigned int maxExtrude = -1;
        int maxCount = 0;
        for (auto& itPair : extrudeCount) {
            if (itPair.second > maxCount && !m_print_config_ptr->filament_soluble.get_at(itPair.first)) {
                maxCount = itPair.second;
                maxExtrude = itPair.first;
            }
        }
        const_cast<PrintConfig*>(m_print_config_ptr)->wipe_tower_filament.setInt(maxExtrude + 1);
    }
#endif

    if (this->insert_wipe_tower_extruder()) {
        // Now convert the 0-based list to 1-based again, because that is what reorder_extruder expects.
        for (LayerTools& lt : m_layer_tools) {
            for (auto& extruder : lt.extruders)
                ++extruder;
        }
        this->reorder_extruders(first_extruder);
        this->fill_wipe_tower_partitions(print.config(), object_bottom_z, max_layer_height);
    }

    this->collect_extruder_statistics(prime_multi_material);

    this->mark_skirt_layers(print.config(), max_layer_height);
}

void ToolOrdering::update_mixed_layer_height_settings()
{
    const PrintConfig *cfg = m_print_config_ptr;
    if (cfg == nullptr && m_print_object_ptr != nullptr)
        cfg = &m_print_object_ptr->print()->config();

    m_mixed_layer_height_a = 0.f;
    m_mixed_layer_height_b = 0.f;
    if (m_print_full_config != nullptr &&
        m_print_full_config->has("mixed_color_layer_height_a") &&
        m_print_full_config->has("mixed_color_layer_height_b")) {
        m_mixed_layer_height_a = float(m_print_full_config->opt_float("mixed_color_layer_height_a"));
        m_mixed_layer_height_b = float(m_print_full_config->opt_float("mixed_color_layer_height_b"));
    } else if (cfg != nullptr) {
        m_mixed_layer_height_a = cfg->mixed_color_layer_height_a.value;
        m_mixed_layer_height_b = cfg->mixed_color_layer_height_b.value;
    }

    float base_height = 0.2f;
    if (m_print_object_ptr != nullptr)
        base_height = float(m_print_object_ptr->config().layer_height.value);
    else if (m_print_full_config != nullptr && m_print_full_config->has("layer_height"))
        base_height = float(m_print_full_config->opt_float("layer_height"));

    m_mixed_base_layer_height = std::max<float>(0.01f, base_height);
}

static void apply_first_layer_order(const DynamicPrintConfig* config, std::vector<unsigned int>& tool_order) {
    const ConfigOptionInts* first_layer_print_sequence_op = config->option<ConfigOptionInts>("first_layer_print_sequence");
    if (first_layer_print_sequence_op) {
        const std::vector<int>& print_sequence_1st = first_layer_print_sequence_op->values;
        if (print_sequence_1st.size() >= tool_order.size()) {
            std::sort(tool_order.begin(), tool_order.end(), [&print_sequence_1st](int lh, int rh) {
                auto lh_it = std::find(print_sequence_1st.begin(), print_sequence_1st.end(), lh);
                auto rh_it = std::find(print_sequence_1st.begin(), print_sequence_1st.end(), rh);

                if (lh_it == print_sequence_1st.end() || rh_it == print_sequence_1st.end())
                    return false;

                return lh_it < rh_it;
            });
        }
    }
}

// BBS
std::vector<unsigned int> ToolOrdering::generate_first_layer_tool_order(const Print& print)
{
    std::vector<unsigned int> tool_order;
    int initial_extruder_id = -1;
    std::map<int, double> min_areas_per_extruder;

    for (auto object : print.objects()) {
        // Upstream Snapmaker 2.4.1: the first layer with real area (narrow bases can leave layer 0 empty).
        const Layer* target_layer = nullptr;
        for (auto layer : object->layers()) {
            for (auto layerm : layer->regions()) {
                for (auto& expoly : layerm->raw_slices) {
                    if (!offset_ex(expoly, -0.2 * scale_(print.config().initial_layer_line_width)).empty()) {
                        target_layer = layer;
                        break;
                    }
                }
                if (target_layer)
                    break;
            }
            if (target_layer)
                break;
        }
        if (!target_layer)
            return tool_order;
        auto first_layer = target_layer;
        for (auto layerm : first_layer->regions()) {
            int extruder_id = layerm->region().config().option("wall_filament")->getInt();
            // NEOTKO_WIPETOWER_BUGFIX_TAG — same raw-id leak as the PrintObject overload
            // above (generate_first_layer_tool_order(const PrintObject&)): wall_filament
            // can be a MixedColor virtual id and this never resolved it. THIS overload
            // (const Print&) is the one actually used by the "all objects at once"
            // ToolOrdering constructor, i.e. the one in the crashing backtrace — fixing
            // only the other overload earlier did not stop the crash. Resolve here too.
            extruder_id = int(resolve_mixed(unsigned(extruder_id), 0, float(first_layer->print_z),
                                            float(first_layer->height), object));

            for (auto expoly : layerm->raw_slices) {
                const double nozzle_diameter = print.config().nozzle_diameter.get_at(0);
                const coordf_t initial_layer_line_width = print.config().get_abs_value("initial_layer_line_width", nozzle_diameter);

                if (offset_ex(expoly, -0.2 * scale_(initial_layer_line_width)).empty())
                    continue;

                double contour_area = expoly.contour.area();
                auto iter = min_areas_per_extruder.find(extruder_id);
                if (iter == min_areas_per_extruder.end()) {
                    min_areas_per_extruder.insert({ extruder_id, contour_area });
                }
                else {
                    if (contour_area < min_areas_per_extruder.at(extruder_id)) {
                        min_areas_per_extruder[extruder_id] = contour_area;
                    }
                }
            }
        }
    }

    double max_minimal_area = 0.;
    for (auto ape : min_areas_per_extruder) {
        auto iter = tool_order.begin();
        for (; iter != tool_order.end(); iter++) {
            if (min_areas_per_extruder.at(*iter) < min_areas_per_extruder.at(ape.first))
                break;
        }

        tool_order.insert(iter, ape.first);
    }

    apply_first_layer_order(m_print_full_config, tool_order);

    return tool_order;
}

std::vector<unsigned int> ToolOrdering::generate_first_layer_tool_order(const PrintObject& object)
{
    std::vector<unsigned int> tool_order;
    int initial_extruder_id = -1;
    std::map<int, double> min_areas_per_extruder;
    auto first_layer = object.get_layer(0);
    for (auto layerm : first_layer->regions()) {
        int extruder_id = layerm->region().config().option("wall_filament")->getInt();
        // NEOTKO_WIPETOWER_BUGFIX_TAG — wall_filament can be a MixedColor virtual id
        // (id > physical extruder count). Every other consumer of wall_filament in
        // this file resolves it through resolve_mixed() first; this one didn't, so a
        // raw virtual id flowed into tool_order_layer0 -> reorder_extruders(vector),
        // which force-injects tool_order_layer0[0] into whichever LayerTools entry
        // sorts first by z. With a MultiPass/Sandwich sublayer preceding the object's
        // real first layer, that's the sublayer's entry (meant to stay empty), not
        // the object's first layer -> the raw id got reindexed to 0-based (id-1) and
        // fed into ToolOrdering::solve_extruder_order(), which crashed indexing
        // wipe_volumes out of bounds. Resolve here exactly like every other consumer.
        extruder_id = int(resolve_mixed(unsigned(extruder_id), 0, float(first_layer->print_z),
                                        float(first_layer->height), &object));
        for (auto expoly : layerm->raw_slices) {
            const double nozzle_diameter = object.print()->config().nozzle_diameter.get_at(0);
            const coordf_t line_width = object.config().get_abs_value("line_width", nozzle_diameter);

            if (offset_ex(expoly, -0.2 * scale_(line_width)).empty())
                continue;

            double contour_area = expoly.contour.area();
            auto iter = min_areas_per_extruder.find(extruder_id);
            if (iter == min_areas_per_extruder.end()) {
                min_areas_per_extruder.insert({ extruder_id, contour_area });
            }
            else {
                if (contour_area < min_areas_per_extruder.at(extruder_id)) {
                    min_areas_per_extruder[extruder_id] = contour_area;
                }
            }
        }
    }

    double max_minimal_area = 0.;
    for (auto ape : min_areas_per_extruder) {
        auto iter = tool_order.begin();
        for (; iter != tool_order.end(); iter++) {
            if (min_areas_per_extruder.at(*iter) < min_areas_per_extruder.at(ape.first))
                break;
        }

        tool_order.insert(iter, ape.first);
    }

    apply_first_layer_order(m_print_full_config, tool_order);

    return tool_order;
}

void ToolOrdering::initialize_layers(std::vector<coordf_t> &zs)
{
    sort_remove_duplicates(zs);
    // Merge numerically very close Z values.
    for (size_t i = 0; i < zs.size();) {
        // Find the last layer with roughly the same print_z.
        size_t j = i + 1;
        coordf_t zmax = zs[i] + EPSILON;
        for (; j < zs.size() && zs[j] <= zmax; ++ j) ;
        // Assign an average print_z to the set of layers with nearly equal print_z.
        m_layer_tools.emplace_back(LayerTools(0.5 * (zs[i] + zs[j-1])));
        i = j;
    }
}

// NEOTKO_COLORSTITCH_TAG_START
// Extract full physical tool list from a MixedFilament recipe — 1-based version.
// Mirrors extract_recipe_tools() in ColorStitch.cpp (0-based).
// Priority: manual_pattern > gradient_component_ids > component_a/b only.
static std::vector<unsigned int> extract_recipe_tools_1based(
    const MixedFilament& mf, size_t num_physical)
{
    std::vector<unsigned int> tools;
    std::set<unsigned int> seen;
    auto add = [&](unsigned int phys_1based) {
        if (phys_1based >= 1 && phys_1based <= (unsigned)num_physical)
            if (seen.insert(phys_1based).second) tools.push_back(phys_1based);
    };
    if (!mf.manual_pattern.empty()) {
        for (char c : mf.manual_pattern) {
            if (c == ',')      continue;
            if (c == '1')      add(mf.component_a);
            else if (c == '2') add(mf.component_b);
            else if (c >= '3' && c <= '9')
                add(static_cast<unsigned int>(c - '0'));
        }
    } else if (!mf.gradient_component_ids.empty()) {
        for (char c : mf.gradient_component_ids) {
            if (c >= '1' && c <= '9')
                add(static_cast<unsigned int>(c - '0'));
        }
    } else {
        add(mf.component_a);
        add(mf.component_b);
    }
    return tools;
}

// Parse a colorstitch pattern string into unique 1-based PHYSICAL tool IDs for layer_tools.extruders.
// Physical digits '1'–'4' → 1-based physical tool IDs.
// Virtual digits '5'–'9' → RECIPE EXPANSION via extract_recipe_tools_1based():
//   The full recipe (manual_pattern / gradient_component_ids / component_a+b) of the
//   named MixedFilament is expanded to all unique physical tool IDs.
//   This mirrors ColorStitch::build_tool_list_from_pattern() so the wipe tower
//   sees every tool ColorStitch will actually switch between.
// Falls back to legacy tool_a/b/c/d slots when fewer than 2 distinct tools result.
static std::vector<unsigned int> parse_colorstitch_pattern_1based(
    const std::string& pattern,
    int tool_a, int tool_b, int tool_c, int tool_d,
    const LayerTools* lt = nullptr)
{
    std::vector<unsigned int> tools;
    std::set<unsigned int>    seen;
    for (char c : pattern) {
        if (c >= '1' && c <= '4') {
            // Physical tool: digit → 1-based ID.
            unsigned int t = static_cast<unsigned int>(c - '1') + 1u;
            if (seen.insert(t).second)
                tools.push_back(t);
        } else if (c >= '5' && c <= '9'
                   && lt != nullptr
                   && lt->mixed_mgr != nullptr
                   && lt->num_physical > 0) {
            // Virtual MixedFilament digit: expand full blend recipe.
            unsigned int virtual_id = static_cast<unsigned int>(c - '0');
            const MixedFilament* mf = lt->mixed_mgr->mixed_filament_from_id(
                virtual_id, lt->num_physical);
            if (mf) {
                auto recipe = extract_recipe_tools_1based(*mf, lt->num_physical);
                if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
                    std::ostringstream _s;
                    _s << "RECIPE_EXPAND digit='" << c << "' virtual_id=" << virtual_id
                       << " layer_idx=" << lt->layer_index << " → [";
                    for (size_t i = 0; i < recipe.size(); ++i)
                        _s << (i?",":"") << "T" << recipe[i];
                    _s << "]";
                    NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
                }
                for (unsigned int t : recipe)
                    if (seen.insert(t).second) tools.push_back(t);
            }
        }
    }
    // s364 — un solo filamento en el patrón ("33") = ese filamento (espejo de PATTERN_SINGLE en
    // ColorStitch::build_tool_list_from_pattern). Antes caía al reparto legacy A/B/C/D.
    if (tools.size() >= 1)
        return tools;
    // No valid digit at all — fall back to legacy A/B/C/D slots.
    // Mirrors PATTERN_FALLBACK in ColorStitch::build_tool_list_from_pattern().
    tools.clear(); seen.clear();
    auto add = [&](int v) {
        if (v >= 0) {
            unsigned int t = static_cast<unsigned int>(v + 1);
            if (seen.insert(t).second) tools.push_back(t);
        }
    };
    add(tool_a); add(tool_b); add(tool_c); add(tool_d);
    return tools;
}
// NEOTKO_COLORSTITCH_TAG_END
void ToolOrdering::collect_local_z_layers(const PrintObject& object)
{
    const auto& intervals = object.local_z_intervals();
    const auto& plans     = object.local_z_sublayer_plan();
    if (intervals.empty() || plans.empty())
        return;

    for (const Layer* layer : object.layers()) {
        const auto interval = std::find_if(intervals.begin(), intervals.end(),
                                           [layer](const LocalZInterval& candidate) { return candidate.layer_id == size_t(layer->id()); });
        if (interval == intervals.end() || !interval->has_mixed_paint || interval->sublayer_count <= 1 ||
            interval->first_sublayer_idx >= plans.size())
            continue;

        const size_t first = interval->first_sublayer_idx;
        const size_t count = std::min(interval->sublayer_count, plans.size() - first);
        if (std::any_of(plans.begin() + first, plans.begin() + first + count, [](const SubLayerPlan& plan) { return plan.split_interval; }))
            this->tools_for_layer(layer->print_z).has_local_z_subdivision = true;
    }
}

// Collect extruders reuqired to print layers.
void ToolOrdering::collect_extruders(const PrintObject &object, const std::vector<std::pair<double, unsigned int>> &per_layer_extruder_switches, float global_mp_prime_vol)
{
    // NEOTKO_MULTIPASS_TAG — do NOT clear m_mp_sublayer_extruders here.
    // In multi-object prints collect_extruders() is called once per object;
    // clearing here would erase entries from previous objects, leaving sublayer
    // tools uninitialized in GCodeWriter → null m_config crash. The vector starts
    // empty at construction and accumulates across all objects; sort_remove_duplicates
    // in collect_extruder_statistics() handles any duplicates.
    for (LayerTools &layer_tools : m_layer_tools) {
        layer_tools.mixed_mgr                = m_mixed_mgr;
        layer_tools.num_physical             = m_num_physical;
        layer_tools.mixed_layer_height_a     = m_mixed_layer_height_a;
        layer_tools.mixed_layer_height_b     = m_mixed_layer_height_b;
        layer_tools.mixed_base_layer_height  = m_mixed_base_layer_height;
        // Optional private Local-Z extension: mark where this object's tools start (see the nominal count below).
        layer_tools.private_obj_ext_start     = layer_tools.extruders.size();
        layer_tools.private_obj_pass_start    = layer_tools.pass_region_extruders_1b.size();
        layer_tools.private_obj_nominal_start = layer_tools.nominal_region_extruders_1b.size();
        // Set per-object context for the duration of this collect_extruders call.
        // Reset after the loops below so unrelated callers see nullptr.
        layer_tools.current_object           = &object;
    }

    // Collect the support extruders.
    for (auto support_layer : object.support_layers()) {
        LayerTools   &layer_tools = this->tools_for_layer(support_layer->print_z);
        layer_tools.layer_height = support_layer->height;
        ExtrusionRole role = support_layer->support_fills.role();
        bool         has_support        = role == erMixed || role == erSupportMaterial || role == erSupportTransition;
        bool         has_interface      = role == erMixed || role == erSupportMaterialInterface;
        unsigned int extruder_support   = resolve_mixed(object.config().support_filament.value,
                                                        layer_tools.layer_index,
                                                        float(support_layer->print_z),
                                                        float(support_layer->height),
                                                        &object);
        unsigned int extruder_interface = resolve_mixed(object.config().support_interface_filament.value,
                                                        layer_tools.layer_index,
                                                        float(support_layer->print_z),
                                                        float(support_layer->height),
                                                        &object);
        // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
        // resolve_mixed_with_layer_heights never traced id=8 anywhere in prior runs,
        // yet lt.extruders=[8] still showed up at the very first support layer — so
        // either the raw config value isn't what we think, or it bypasses resolve_mixed
        // some other way. Log the raw config + resolved values unconditionally for the
        // first support layer so we can see exactly what's happening here.
        if (NeoDebug::enabled(NeoDebug::TOOLORDER) &&
            (object.config().support_filament.value > (int)m_num_physical ||
             object.config().support_interface_filament.value > (int)m_num_physical ||
             extruder_support > m_num_physical || extruder_interface > m_num_physical)) {
            std::ostringstream _s;
            _s << "TOOLORDER_SUPPORT_RAW z=" << support_layer->print_z
               << " raw_support_filament=" << object.config().support_filament.value
               << " raw_support_interface_filament=" << object.config().support_interface_filament.value
               << " m_num_physical=" << m_num_physical
               << " resolved_extruder_support=" << extruder_support
               << " resolved_extruder_interface=" << extruder_interface
               << " has_support=" << has_support << " has_interface=" << has_interface
               << " role=" << int(role);
            NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
        }
        if (has_support)
            layer_tools.extruders.push_back(extruder_support);
        if (has_interface)
            layer_tools.extruders.push_back(extruder_interface);

        // NEOTKO_SUPPORTZONES_TAG s286c F4 — una capa puede necesitar MÁS de un extrusor de soporte.
        //
        // 🚨 Todo lo de arriba resuelve UNO por capa desde `object.config()`, y esa suposición es lo
        // que impide el material por zona: aunque el gcode luego emitiera dos herramientas, el
        // planificador no habría programado el cambio y la torre no tendría su purga. El cambio no
        // se improvisa en la emisión — se decide aquí.
        //
        // Sólo entra cuando el reparto por familia dejó etiquetas, o sea cuando hay materiales
        // distintos entre zonas. Sin eso, `support_fills_family` está vacío y no se toca nada.
        if (! support_layer->support_fills_family.empty()) {
            const auto &fam  = object.support_family_areas().families;
            const auto &ents = support_layer->support_fills.entities;
            // 🚨 s289 — EL BUG DE LA PURGA EN TODAS LAS CAPAS, y la culpa era de este bloque.
            //
            // Síntoma que él vio: al ponerle material de TECHO a una zona, la herramienta del techo
            // se programaba en TODAS las capas de la zona y la torre pagaba una purga en cada una,
            // aunque el techo existiera en cuatro capas contadas.
            //
            // Causa: esto recorría `support_fills_family` —que es "qué familias aparecen en esta
            // capa"— y por cada una empujaba SUS DOS filamentos, el del cuerpo y el del techo, sin
            // preguntar si esa familia estaba extruyendo techo en ESTA capa. Como la familia está
            // presente en toda la altura de la zona, el filamento del techo entraba en toda la
            // altura de la zona.
            //
            // 🔑 El dato que faltaba ya estaba delante: `support_fills_family[i]` es paralelo a
            // `support_fills.entities[i]`, y cada entidad sabe su ROL. Así que en vez de suponer
            // los dos roles se miran los que hay, familia por familia.
            //
            // ⚠️ Sólo entra cuando el reparto por familia dejó etiquetas, o sea cuando hay
            // materiales distintos entre zonas. Sin eso `support_fills_family` está vacío y aquí no
            // se toca nada, que es el caso normal y el que deja el gcode idéntico al de siempre.
            struct FamRoles { bool body { false }; bool interface_ { false }; };
            std::map<int, FamRoles> present;
            const size_t n_tag = std::min(ents.size(), support_layer->support_fills_family.size());
            for (size_t i = 0; i < n_tag; ++ i) {
                const int fi = support_layer->support_fills_family[i];
                if (fi < 0 || fi >= int(fam.size()) || ents[i] == nullptr)
                    continue;
                const ExtrusionRole r = ents[i]->role();
                FamRoles &fr = present[fi];
                if (r == erSupportMaterialInterface)
                    fr.interface_ = true;
                else if (r == erSupportMaterial || r == erSupportTransition)
                    fr.body = true;
                else if (r == erMixed) {
                    // No debería llegar (split_support_fills_by_family sólo emite ExtrusionPath con
                    // rol concreto), pero si llega, lo honrado es programar los dos y no adivinar.
                    fr.body = fr.interface_ = true;
                }
            }
            // 0 = "como el objeto": ese caso ya lo cubren extruder_support/extruder_interface.
            // 🚨 s286c: acotado al número de extrusores que existen de verdad. Un slot guardado
            // en un 3mf de otra impresora, o una config vieja, programaría un cambio a una
            // herramienta que el GCodeWriter nunca construyó — y eso no es un gcode raro, es un
            // EXC_BAD_ACCESS dentro de retract_for_toolchange. Ya pasó una vez.
            const int n_fil = int(m_num_physical);
            for (const auto &kv : present) {
                const auto &f = fam[kv.first];
                // 🚨 1-BASED. `lt.extruders` vive en base 1 durante todo collect_extruders y sólo
                // pasa a base 0 al final de reorder_extruders() ("Reindex the extruders, so they are
                // zero based, not 1 based"). Empujar aquí en base 0 tenía dos efectos y los dos se
                // vieron: el 0 es el extrusor "me da igual" y reorder_extruders lo BORRA, así que la
                // capa se quedaba sin partición y la torre no existía donde sólo hay soporte —
                // llegaba justo hasta donde el objeto aportaba sus propios cambios; y lo que
                // sobrevivía salía desplazado una posición. Ojo: en GCode.cpp la base ES 0
                // (`support_filament - 1`), así que los dos sitios NO se escriben igual.
                if (kv.second.body && f.body_filament > 0 && f.body_filament <= n_fil)
                    layer_tools.extruders.push_back(unsigned(f.body_filament));
                if (kv.second.interface_ && f.interface_filament > 0 && f.interface_filament <= n_fil)
                    layer_tools.extruders.push_back(unsigned(f.interface_filament));
            }
            if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
                std::ostringstream _s;
                _s << "TOOLORDER_ZONE_FAMILIES z=" << support_layer->print_z
                   << " tagged_entities=" << n_tag << " families_here=" << present.size();
                for (const auto &kv : present)
                    _s << "  [fam " << kv.first
                       << " body=" << (kv.second.body ? "yes" : "no")
                       << "/fil" << fam[kv.first].body_filament
                       << " roof=" << (kv.second.interface_ ? "yes" : "no")
                       << "/fil" << fam[kv.first].interface_filament << "]";
                NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
            }
        }

        if (has_support || has_interface) {
            layer_tools.has_support = true;
            layer_tools.wiping_extrusions().is_support_overriddable_and_mark(role, object);
        }
    }

    // Extruder overrides are ordered by print_z.
    std::vector<std::pair<double, unsigned int>>::const_iterator it_per_layer_extruder_override;
	it_per_layer_extruder_override = per_layer_extruder_switches.begin();
    unsigned int extruder_override = 0;

    // BBS: collect first layer extruders of an object's wall, which will be used by brim generator
    int layerCount = 0;
    std::vector<int> firstLayerExtruders;
    firstLayerExtruders.clear();

    // Collect the object extruders.
    for (auto layer : object.layers()) {
        LayerTools &layer_tools = this->tools_for_layer(layer->print_z);
        // Store the sequential layer index and mixed-filament context for resolution.
        layer_tools.layer_index       = layerCount;
        layer_tools.object_layer_count = int(object.layers().size());
        // NEOTKO_TOOLORDER_DEBUG_TAG s303 — LH_COLLIDE: `layer_height` se ASIGNA dentro del
        // bucle por objeto, y tools_for_layer() devuelve el plano COMPARTIDO. Si dos objetos
        // tienen capa en el mismo print_z, gana el ultimo, aunque su capa este vacia.
        // Medido (s303): en z=5.08 y z=9.88 (los dos unicos planos donde la rejilla 0.32 de
        // torus-07a y la 0.15 de torus-07b coinciden) el 0.15 pisa al 0.32, y NeoTower emite
        // una capa de torre 0.17 mm por debajo de su apoyo (AIR_GAP).
        // Esta sonda mide la opcion A (quedarse con el MAXIMO) sin aplicarla: dice cuantas
        // colisiones hay, con que valores, y si la capa que pisa tiene extrusiones o no.
        // Solo diagnostico. Retirar al cerrar.
        if (layer_tools.layer_height > 0. && std::abs(layer_tools.layer_height - layer->height) > 1e-6) {
            NEOTKO_LOG(WIPETOWER, "LH_COLLIDE z=" << layer->print_z
                << " previo="       << layer_tools.layer_height
                << " escribe="      << layer->height
                << " obj='"         << object.model_object()->name << "'"
                << " con_extrusiones=" << (layer->has_extrusions() ? 1 : 0)
                << " maximo="       << std::max<coordf_t>(layer_tools.layer_height, layer->height)
                << (layer->height < layer_tools.layer_height
                    ? "  <<< PISA A LA BAJA (es el caso que deja aire)" : "")
                << (!layer->has_extrusions() && layer_tools.layer_height > 0.
                    ? "  ***BLOQUEADA por s303 (capa vacia, se conserva el valor previo)***"
                    : "  (se escribe: la capa imprime)"));
        }
        // NEOTKO_NEOTOWER_TAG s303 — una capa SIN EXTRUSIONES no dicta la altura del plano.
        // `tools_for_layer()` devuelve el plano COMPARTIDO, y esta asignacion vive dentro del
        // bucle por objeto, asi que cuando dos objetos tienen capa en el mismo print_z gana el
        // ultimo aunque su capa este vacia. Un objeto existe en la lista de capas desde z=0
        // aunque su geometria empiece mas arriba: esas capas vacias no son objeto, solo rejilla.
        // Medido (s303, torus-07a 0.32 en cama + torus-07b 0.15 elevado): las rejillas coinciden
        // cada 4.80 mm y hay 9 colisiones. Las 2 con la capa vacia (z=5.08, z=9.88) metian un
        // 0.15 donde el hueco real es 0.32 → NeoTower emitia una capa de torre con 0.17 mm de
        // aire debajo (Z_BUDGET NO_LLEGA_AL_APOYO + WALL_COVERAGE AIR_GAP). Las otras 7 tienen
        // extrusiones y su 0.15 es CORRECTO (el hueco alli es 0.15): por eso el criterio no
        // puede ser "coger el maximo", que romperia esas 7 para arreglar 2. Lo que separa
        // limpiamente los dos grupos es justo tener extrusiones o no.
        // Se conserva la escritura cuando el plano aun no tiene altura (valor 0), para que una
        // capa vacia siga sembrando un valor y las gap layers no caigan al suelo de seguridad
        // de NeoTower; lo que ya no puede es PISAR el valor de un objeto que si imprime.
        if (layer->has_extrusions() || layer_tools.layer_height <= 0.)
            layer_tools.layer_height  = layer->height;

        // Override extruder with the next 
    	for (; it_per_layer_extruder_override != per_layer_extruder_switches.end() && it_per_layer_extruder_override->first < layer->print_z + EPSILON; ++ it_per_layer_extruder_override)
    		extruder_override = (int)it_per_layer_extruder_override->second;

        // Store the current extruder override (set to zero if no overriden), so that layer_tools.wiping_extrusions().is_overridable_and_mark() will use it.
        layer_tools.extruder_override = extruder_override;

        // What extruders are required to print this object layer?
        for (const LayerRegion *layerm : layer->regions()) {
            const PrintRegion &region = layerm->region();
            // Optional private Local-Z extension: does this region print only in sub-layer passes here?
            const int pass_mode = (extruder_override == 0)
                ? local_z_private::region_pass_mode(object, size_t(layer->id()), unsigned(std::max(0, region.config().wall_filament.value)))
                : 0;
            auto classify_added = [&layer_tools](size_t from, bool in_passes) {
                std::vector<unsigned int> &dst = in_passes ? layer_tools.pass_region_extruders_1b : layer_tools.nominal_region_extruders_1b;
                for (size_t i = from; i < layer_tools.extruders.size(); ++i) dst.push_back(layer_tools.extruders[i]);
            };
            const size_t n_before_walls = layer_tools.extruders.size();

            if (! layerm->perimeters.entities.empty()) {
                bool something_nonoverriddable = true;

                if (m_print_config_ptr) { // in this case print->config().print_sequence != PrintSequence::ByObject (see ToolOrdering constructors)
                    something_nonoverriddable = false;
                    for (const auto& eec : layerm->perimeters.entities) // let's check if there are nonoverriddable entities
                        if (!layer_tools.wiping_extrusions().is_overriddable_and_mark(dynamic_cast<const ExtrusionEntityCollection&>(*eec), *m_print_config_ptr, object, region))
                            something_nonoverriddable = true;
                }

                if (something_nonoverriddable){
                    const unsigned int configured_wall = (extruder_override == 0) ? region.config().wall_filament.value : extruder_override;
                    // NEOTKO_MULTIPASS_TAG — s130 port: block MixedFilament cycling when perimeter
                    // override is active (the consumer was missing — prepass set the flag but it was
                    // never read → sublayers cycled to a real tool instead of collapsing to comp.A,
                    // corrupting has_wt / wipe_tower_layer_height → append_tcr crash).
                    unsigned int       wall_ext        = layer_tools.mp_perim_override_active
                        ? resolve_mixed_component_a(m_mixed_mgr, m_num_physical, configured_wall)
                        : resolve_mixed(configured_wall, layerCount, float(layer->print_z), float(layer->height), &object);
                    unsigned int grouped_id = layer_tools.mp_perim_override_active
                        ? 0u  // skip grouped pattern cycling when override is active
                        : grouped_manual_pattern_mixed_filament_id_for_layer(layer_tools, configured_wall);
                    // NEOTKO_ALHCOLOR_TAG — Fase 5.4b. A slope-recolor plan gives Cycle/
                    // gradient rows (no manual pattern → grouped_id == 0) a per-ring axis
                    // for the layers its z bands cover — route them through the same
                    // per-ring planning path so the wipe tower sees every tool the
                    // emission side will actually use. Mirrors GCode.cpp's split gate.
                    if (grouped_id == 0 && !layer_tools.mp_perim_override_active
                        && m_mixed_mgr != nullptr && m_num_physical > 0
                        && m_mixed_mgr->is_mixed(configured_wall, m_num_physical)
                        && slope_recolor::ring_count(&object, float(layer->print_z)) > 0)
                        grouped_id = configured_wall;
                    if (grouped_id != 0) {
                        const std::vector<unsigned int> ordered =
                            m_mixed_mgr->ordered_perimeter_extruders(grouped_id,
                                                                     m_num_physical,
                                                                     layerCount,
                                                                     float(layer->print_z),
                                                                     float(layer->height),
                                                                     false,
                                                                     // NEOTKO_ALHCOLOR_TAG — Fase 5.4: the object
                                                                     // context lets resolve_perimeter apply the
                                                                     // slope-recolor plan HERE too — planner and
                                                                     // emitter share one source by construction.
                                                                     &object);
                        if (!ordered.empty()) {
                            if (ordered.size() >= 2)
                                layer_tools.preserve_extruder_order = true;
                            for (unsigned int extruder_id : ordered) {
                                layer_tools.extruders.emplace_back(extruder_id);
                                if (layerCount == 0 &&
                                    std::find(firstLayerExtruders.begin(), firstLayerExtruders.end(), int(extruder_id)) == firstLayerExtruders.end())
                                    firstLayerExtruders.emplace_back(int(extruder_id));
                            }
                        } else {
                            layer_tools.extruders.emplace_back(wall_ext);
                            if (layerCount == 0)
                                firstLayerExtruders.emplace_back(wall_ext);
                        }
                    } else {
                        layer_tools.extruders.emplace_back(wall_ext);
                        if (layerCount == 0)
                            firstLayerExtruders.emplace_back(wall_ext);
                    }
                }

                layer_tools.has_object = true;
            }

            classify_added(n_before_walls, pass_mode >= 1);
            const size_t n_before_fills = layer_tools.extruders.size();

            bool has_sparse_infill = false;
            bool has_solid_infill  = false;
            bool has_cap_infill    = false;   // NEOTKO 13-nov-2026 — MixedFilament+: top / bottom surfaces
            bool something_nonoverriddable = false;
            for (const ExtrusionEntity *ee : layerm->fills.entities) {
                // fill represents infill extrusions of a single island.
                const auto *fill = dynamic_cast<const ExtrusionEntityCollection*>(ee);
                ExtrusionRole role = fill->entities.empty() ? erNone : fill->entities.front()->role();
                if (internal_solid_infill_uses_sparse_filament(region, role))
                    has_sparse_infill = true;
                else if (role == erTopSolidInfill || role == erBottomSurface)
                    has_cap_infill = true;
                else if (is_solid_infill(role))
                    has_solid_infill = true;
                else if (role != erNone)
                    has_sparse_infill = true;

                if (m_print_config_ptr) {
                    if (! layer_tools.wiping_extrusions().is_overriddable_and_mark(*fill, *m_print_config_ptr, object, region))
                        something_nonoverriddable = true;
                }
            }

            if (something_nonoverriddable || !m_print_config_ptr) {
            	if (extruder_override == 0) {
	                if (has_solid_infill) {
		                    layer_tools.extruders.emplace_back(layer_tools.solid_infill_filament(region) + 1);
	                }
	                if (has_cap_infill) {
		                    layer_tools.extruders.emplace_back(layer_tools.cap_filament(region) + 1);
	                }
	                if (has_sparse_infill) {
		                    layer_tools.extruders.emplace_back(layer_tools.sparse_infill_filament(region) + 1);
	                }
            	} else if (has_solid_infill || has_sparse_infill || has_cap_infill) {
            		layer_tools.extruders.emplace_back(resolve_mixed(extruder_override,
                                                                      layerCount,
                                                                      float(layer->print_z),
                                                                      float(layer->height),
                                                                      &object));
            	}
            }
            if (has_solid_infill || has_sparse_infill)
                layer_tools.has_object = true;
            classify_added(n_before_fills, pass_mode >= 2);
        }
        // Optional private Local-Z extension: "nominal" = every tool in the list that the pass-only regions did not
        // add (support, other objects, other regions), as a multiset, so a tool shared with support stays nominal.
        // 26-nov-2026: counted PER OBJECT. `extruders` is de-duplicated at the end of each object, so subtracting
        // every object's pass entries from the whole list removed the only copy of a tool that an earlier object
        // also printed outside the passes (bear: the plain white walls of both parts dropped on some layers).
        // Done for every object (also one without passes), so an earlier object's support tools count as nominal.
        {
            const size_t ext0 = std::min(layer_tools.private_obj_ext_start, layer_tools.extruders.size());
            std::vector<unsigned int> rest(layer_tools.extruders.begin() + ext0, layer_tools.extruders.end());
            for (size_t i = layer_tools.private_obj_pass_start; i < layer_tools.pass_region_extruders_1b.size(); ++i) {
                auto it = std::find(rest.begin(), rest.end(), layer_tools.pass_region_extruders_1b[i]);
                if (it != rest.end()) rest.erase(it);
            }
            layer_tools.nominal_region_extruders_1b.resize(
                std::min(layer_tools.private_obj_nominal_start, layer_tools.nominal_region_extruders_1b.size()));
            layer_tools.nominal_region_extruders_1b.insert(layer_tools.nominal_region_extruders_1b.end(), rest.begin(), rest.end());
        }
        layerCount++;
    }

    // NEOTKO_MULTIPASS_TAG_START — register virtual sublayer tools at their own z
    // Each MultiPassSubLayer occupies its own LayerTools entry (z already inserted by
    // initialize_layers). One tool per sublayer → no intra-sublayer ordering conflict.
    // Shared objects have empty sublayers; use the original's data (same geometry).
    const PrintObject& mp_src_ce = object.get_shared_object() ? *object.get_shared_object() : object;

    // NEOTKO_MULTIPASS_PRIME_TAG — resolve effective prime volume for this object's sublayers.
    // If global_mp_prime_vol >= 0 it was pre-computed by the multi-object Print constructor as
    // the maximum across ALL objects; use it directly so every object's sublayers get
    // prime_slot assigned consistently even when individual objects have volume = 0.
    // If global_mp_prime_vol < 0 (single-object path) fall back to per-object look-up.
    // One slot per sublayer is reserved conservatively; the Local-Z fallback absorbs
    // the case where no actual toolchange occurs (need_toolchange returns false).
    float mp_prime_vol = 0.f;
    if (global_mp_prime_vol >= 0.f) {
        // Multi-object path: caller already computed the global maximum.
        mp_prime_vol = global_mp_prime_vol;
    } else {
        // Single-object path: compute from this object's regions.
        if (!mp_src_ce.layers().empty()) {
            for (const LayerRegion* layerm : mp_src_ce.layers().front()->regions())
                mp_prime_vol = std::max(mp_prime_vol,
                    neotko_sandwich_purge_volume(object.print()->config(), layerm->region().config()));   // s352o single owner
        }
    }

    for (const auto& layer_subs : mp_src_ce.multipass_sublayers()) {
        for (const MultiPassSubLayer& sub : layer_subs) {
            LayerTools& lt = this->tools_for_layer(sub.print_z);
            lt.is_mp_sublayer = true; // blocks wipe_tower_partitions propagation in fill_wipe_tower_partitions
            // extruders intentionally NOT populated — sublayer handler reads sub.tool_id directly.
            // Empty extruders → first_extruder() skips sublayers → correct wipe tower initial tool.
            // has_object intentionally NOT set — sublayer toolchanges bypass the wipe tower.
            // NEOTKO_MULTIPASS_TAG — record the 0-based tool so collect_extruder_statistics()
            // can inject it into m_all_printing_extruders. GCodeWriter::set_extruders() is called
            // with all_extruders(), so without this the Extruder object for this tool_id is never
            // initialized → crash in Extruder::travel_slope() / retraction_length() etc.
            // NEOTKO_SANDWICH_TAG — each sublayer is single-tool. A ColorStitch
            // lámina is emitted as N separate bucket sublayers (Fill.cpp FASE 2),
            // each at its own print_z → its own LayerTools entry, registered and
            // scheduled exactly like a MultiPass pass. No multi-tool sublayers.
            const unsigned int _sub_tool = static_cast<unsigned int>(sub.tool_id);
            // NEOTKO_MULTIPASS_PRIME_TAG — record the tool in the per-Z unique-tool set.
            // mp_prime_slots is finalized from mp_tools_set.size() after ALL
            // collect_extruders() calls complete (see finalization blocks).
            m_mp_sublayer_extruders.push_back(_sub_tool);
            if (mp_prime_vol > 0.f)
                lt.mp_tools_set.insert(_sub_tool);
            if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
                std::ostringstream _s;
                _s << "MULTIPASS\tz=" << sub.print_z << "\t+[T" << _sub_tool << " ]"
                   << (mp_prime_vol > 0.f ? " tools_at_z=" + std::to_string(lt.mp_tools_set.size()) : "");
                NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
            }
        }
    }
    // NEOTKO_MULTIPASS_TAG_END

    sort_remove_duplicates(firstLayerExtruders);
    const_cast<PrintObject&>(object).object_first_layer_wall_extruders = firstLayerExtruders;

    for (auto& layer : m_layer_tools) {
        if (layer.preserve_extruder_order)
            remove_duplicates_preserve_order(layer.extruders);
        else
            sort_remove_duplicates(layer.extruders);

        // make sure that there are some tools for each object layer (e.g. tall wiping object will result in empty extruders vector)
        if (layer.extruders.empty() && layer.has_object)
            layer.extruders.emplace_back(0); // 0="dontcare" extruder - it will be taken care of in reorder_extruders

        // Reset per-object context now that this object's collection is done.
        layer.current_object = nullptr;
    }
}

// Reorder extruders to minimize layer changes.
void ToolOrdering::reorder_extruders(unsigned int last_extruder_id)
{
    if (m_layer_tools.empty())
        return;

    if (last_extruder_id == (unsigned int)-1) {
        // The initial print extruder has not been decided yet.
        // Initialize the last_extruder_id with the first non-zero extruder id used for the print.
        last_extruder_id = 0;
        for (size_t i = 0; i < m_layer_tools.size() && last_extruder_id == 0; ++ i) {
            const LayerTools &lt = m_layer_tools[i];
            for (unsigned int extruder_id : lt.extruders)
                if (extruder_id > 0) {
                    last_extruder_id = extruder_id;
                    break;
                }
        }
        if (last_extruder_id == 0)
            // Nothing to extrude.
            return;
    } else
        // 1 based index
        ++ last_extruder_id;

    for (LayerTools &lt : m_layer_tools) {
        if (lt.extruders.empty())
            continue;
        if (lt.extruders.size() == 1 && lt.extruders.front() == 0)
            lt.extruders.front() = last_extruder_id;
        else {
            if (lt.extruders.front() == 0)
                // Pop the "don't care" extruder, the "don't care" region will be merged with the next one.
                lt.extruders.erase(lt.extruders.begin());
            if (lt.preserve_extruder_order) {
                last_extruder_id = lt.extruders.back();
                continue;
            }
            // Reorder the extruders to start with the last one.
            for (size_t i = 1; i < lt.extruders.size(); ++ i)
                if (lt.extruders[i] == last_extruder_id) {
                    // Move the last extruder to the front.
                    memmove(lt.extruders.data() + 1, lt.extruders.data(), i * sizeof(unsigned int));
                    lt.extruders.front() = last_extruder_id;
                    break;
                }

            if (lt == m_layer_tools[0]) {
                // On first layer with wipe tower, prefer a soluble extruder
                // at the beginning, so it is not wiped on the first layer.
                if (m_print_config_ptr && m_print_config_ptr->enable_prime_tower) {
                    for (size_t i = 0; i<lt.extruders.size(); ++i)
                        if (m_print_config_ptr->filament_soluble.get_at(lt.extruders[i]-1)) { // 1-based...
                            std::swap(lt.extruders[i], lt.extruders.front());
                            break;
                        }
                }

                // Then, if we specified the tool order, apply it now
                apply_first_layer_order(m_print_full_config, lt.extruders);
            }
        }
        last_extruder_id = lt.extruders.back();
    }

    // Reindex the extruders, so they are zero based, not 1 based.
    for (LayerTools &lt : m_layer_tools)
        for (unsigned int &extruder_id : lt.extruders) {
            assert(extruder_id > 0);
            -- extruder_id;
        }

    // reorder the extruders for minimum flush volume
    reorder_extruders_for_minimum_flush_volume();
}

// BBS
void ToolOrdering::reorder_extruders(std::vector<unsigned int> tool_order_layer0)
{
    if (m_layer_tools.empty())
        return;

    if (tool_order_layer0.empty())
        return;

    // Reorder the extruders of first layer
    {
        LayerTools& lt = m_layer_tools[0];
        if (!lt.preserve_extruder_order) {
            std::vector<unsigned int> layer0_extruders = lt.extruders;
            lt.extruders.clear();
            for (unsigned int extruder_id : tool_order_layer0) {
                auto iter = std::find(layer0_extruders.begin(), layer0_extruders.end(), extruder_id);
                if (iter != layer0_extruders.end()) {
                    lt.extruders.push_back(extruder_id);
                    *iter = (unsigned int)-1;
                }
            }

            for (unsigned int extruder_id : layer0_extruders) {
                if (extruder_id == 0)
                    continue;

                if (extruder_id != (unsigned int)-1)
                    lt.extruders.push_back(extruder_id);
            }

            // all extruders are zero
            if (lt.extruders.empty()) {
                lt.extruders.push_back(tool_order_layer0[0]);
            }
        }
    }

    int last_extruder_id = m_layer_tools[0].extruders.back();
    for (int i = 1; i < m_layer_tools.size(); i++) {
        LayerTools& lt = m_layer_tools[i];

        if (lt.extruders.empty())
            continue;
        if (lt.extruders.size() == 1 && lt.extruders.front() == 0)
            lt.extruders.front() = last_extruder_id;
        else {
            if (lt.extruders.front() == 0)
                // Pop the "don't care" extruder, the "don't care" region will be merged with the next one.
                lt.extruders.erase(lt.extruders.begin());
            if (lt.preserve_extruder_order) {
                last_extruder_id = lt.extruders.back();
                continue;
            }
            // Reorder the extruders to start with the last one.
            for (size_t i = 1; i < lt.extruders.size(); ++i)
                if (lt.extruders[i] == last_extruder_id) {
                    // Move the last extruder to the front.
                    memmove(lt.extruders.data() + 1, lt.extruders.data(), i * sizeof(unsigned int));
                    lt.extruders.front() = last_extruder_id;
                    break;
                }
        }
        last_extruder_id = lt.extruders.back();
    }

    // Reindex the extruders, so they are zero based, not 1 based.
    for (LayerTools& lt : m_layer_tools)
        for (unsigned int& extruder_id : lt.extruders) {
            assert(extruder_id > 0);
            --extruder_id;
        }

    // reorder the extruders for minimum flush volume
    reorder_extruders_for_minimum_flush_volume();
}

void ToolOrdering::fill_wipe_tower_partitions(const PrintConfig &config, coordf_t object_bottom_z, coordf_t max_layer_height, const char* call_context)
{
    if (m_layer_tools.empty())
        return;

    // Count the minimum number of tool changes per layer.
    size_t last_extruder = size_t(-1);
    for (LayerTools &lt : m_layer_tools) {
        lt.wipe_tower_partitions = lt.extruders.size();
        if (! lt.extruders.empty()) {
            if (last_extruder == size_t(-1) || last_extruder == lt.extruders.front())
                // The first extruder on this layer is equal to the current one, no need to do an initial tool change.
                -- lt.wipe_tower_partitions;
            last_extruder = lt.extruders.back();
        }
    }

    // NEOTKO_MULTIPASS_TAG_START — sublayer entries must not inflate wipe_tower_partitions
    // at real layers below. Their toolchanges are handled directly in the sublayer handler,
    // not by the wipe tower.
    for (LayerTools& lt : m_layer_tools)
        if (lt.is_mp_sublayer) lt.wipe_tower_partitions = 0;
    // NEOTKO_MULTIPASS_TAG_END

    // Propagate the wipe tower partitions down to support the upper partitions by the lower partitions.
    for (int i = int(m_layer_tools.size()) - 2; i >= 0; -- i)
        m_layer_tools[i].wipe_tower_partitions = std::max(m_layer_tools[i + 1].wipe_tower_partitions, m_layer_tools[i].wipe_tower_partitions);

    // NEOTKO_MULTIPASS_TAG_START — second sublayer zero-reset, AFTER backward propagation.
    // The backward pass above copies wipe_tower_partitions from subsequent real layers into
    // sublayer entries (because they were zeroed before the pass, so std::max picks the
    // non-zero value from the next real layer). This would make is_mp_sublayer layers
    // satisfy (wipe_tower_partitions > 0), giving them has_wipe_tower=true and causing
    // next_layer() to be called for them in the GCode pipeline — desynchronizing m_layer_idx
    // from the WipeTower plan (Bug: layer=136 out-of-bounds with 2 objects + MultiPass).
    // Re-zeroing here prevents backward-propagation bleed-through into sublayer entries.
    //
    // After zeroing, sublayers with mp_prime_slots > 0 receive wipe_tower_partitions =
    // mp_prime_slots so that _make_wipe_tower() includes them in the WipeTower plan.
    for (LayerTools& lt : m_layer_tools) {
        if (!lt.is_mp_sublayer) continue;
        lt.wipe_tower_partitions = (lt.mp_prime_slots > 0) ? lt.mp_prime_slots : 0;
    }
    // NEOTKO_MULTIPASS_TAG_END

    //FIXME this is a hack to get the ball rolling.
    // NEOTKO_WIPETOWER_DEBUG_TAG s303 — WT_RULE: quien enciende la torre en cada plano.
    // La formula tiene DOS clausulas y hasta ahora no sabiamos cual manda en los planos
    // fantasma (has_object=0). Separamos las dos ramas SOLO para poder nombrarlas; el
    // valor asignado es identico al original. Retirar al cerrar.
    std::vector<char> _wt_after_base;  // NEOTKO_WIPETOWER_DEBUG_TAG s303 — snapshot para WT_FINAL
    _wt_after_base.reserve(m_layer_tools.size());
    // NEOTKO 1-dic-2026 — Classic tower: a layer printed in Local-Z passes changes tools inside the layer even when
    // its nominal list has one tool (the mix area keeps the region's own filament label), so it needs the tower.
    // Without this the Classic tower stopped at the last layer with two nominal tools (riccio_1: tower to z=56.3,
    // then 96 toolchanges without purge). NeoTower plans its own tower: unchanged.
    const bool _classic_tower = !NeoTower::is_enabled(config);
    for (LayerTools &lt : m_layer_tools) {
        const bool _by_object = lt.has_object
            && (config.timelapse_type == TimelapseType::tlSmooth || lt.wipe_tower_partitions > 0
                || (_classic_tower && lt.has_local_z_subdivision));
        const bool _by_bottom = lt.print_z < object_bottom_z + EPSILON;
        lt.has_wipe_tower = _by_object || _by_bottom;
        NEOTKO_LOG(WIPETOWER, "WT_RULE z=" << lt.print_z
            << " has_obj="     << (lt.has_object ? 1 : 0)
            << " wipe_parts="  << lt.wipe_tower_partitions
            << " n_extruders=" << lt.extruders.size()
            << " lz_split=" << (lt.has_local_z_subdivision ? 1 : 0)
            << " by_object="   << (_by_object ? 1 : 0)
            << " by_bottom="   << (_by_bottom ? 1 : 0)
            << " obz="         << object_bottom_z
            << " → has_wt="    << (lt.has_wipe_tower ? 1 : 0)
            << (!lt.has_object && _by_bottom
                ? "  <<< FANTASMA ENCENDIDO POR object_bottom_z" : ""));
        _wt_after_base.push_back(lt.has_wipe_tower ? 1 : 0);
    }

    // NEOTKO_LIBRE_TAG_START — s130 port: restored from fork (dropped in s122-s129).
    // The dropped block was the ONLY functional divergence in the has_wt region and
    // is the root of the STARPAINT append_tcr crash: MP sublayers with mp_prime_slots>0
    // were left has_wipe_tower=false (the base formula misses them — has_object=false on
    // sublayers is by design), so NeoTower computed a wrong real-layer height (0.101 vs
    // 0.2) → real-layer TC absent from m_tcr_index → get_tcr MISS → append_tcr abort.
    // Classic-safe: the real-layer branch is redundant with the base formula (multi-
    // extruder layers already have wipe_tower_partitions>0), and the sublayer branch
    // only fires when MP sublayers exist (sandwich/painter scenes).
    for (LayerTools &lt : m_layer_tools) {
        if (!lt.has_wipe_tower) {
            if (lt.has_object && lt.extruders.size() > 1)
                lt.has_wipe_tower = true;
            else if (lt.is_mp_sublayer && lt.mp_prime_slots > 0)
                lt.has_wipe_tower = true;
        }
    }
    // NEOTKO_LIBRE_TAG_END

    // NEOTKO_NEOTOWER_TAG_START s79i — Bug 04: gap estructural entre objetos apilados.
    // En escenas con objetos no contiguos en Z (sandwich, cubos apilados con soporte entre
    // ellos) las capas del gap son solo-soporte: has_object=false → la fórmula base deja
    // has_wipe_tower=false aunque wipe_tower_partitions>0 (propagado desde un TC superior).
    // NeoTower saltea esas capas en su loop estructural → la torre se interrumpe en el gap.
    // WipeTower2 clásico NO tenía este bug porque iteraba por wipe_tower_partitions>0.
    // Restauramos esa semántica. Gateado por presencia de sublayers (= contexto NeoTower/
    // sandwich) → Classic 2.3.4 byte-idéntico.
    {
        const bool _s79i_has_sublayer = std::any_of(
            m_layer_tools.begin(), m_layer_tools.end(),
            [](const LayerTools& lt) { return lt.is_mp_sublayer; });
        if (_s79i_has_sublayer) {
            for (LayerTools &lt : m_layer_tools)
                if (!lt.has_wipe_tower && !lt.is_mp_sublayer && lt.wipe_tower_partitions > 0)
                    lt.has_wipe_tower = true;
        }
    }
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_WIPETOWER_DEBUG_TAG_START — per-layer wipe-tower state dump after the s79i gate.
    // Activate with ORCA_DEBUG_WIPETOWER=1 (or ORCA_DEBUG_ALL). Cross-reference with NeoTower's
    // 1a_READ to spot has_wt mutations/instance divergence on the structural bands.
    {
        // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
        // meant the console could neither pause nor switch this site. Two atomics.
        const bool _wt_dbg = NeoDebug::enabled(NeoDebug::WIPETOWER);
        if (_wt_dbg) {
            std::ofstream _wt_log(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
            _wt_log << "\n=== fill_wipe_tower_partitions() [" << (call_context ? call_context : "unknown")
                    << "] this=" << static_cast<const void*>(this)
                    << " — " << m_layer_tools.size() << " layers ===\n";
            for (size_t i = 0; i < m_layer_tools.size(); ++i) {
                const LayerTools& lt = m_layer_tools[i];
                _wt_log << "  [" << i << "]"
                        << " z="         << lt.print_z
                        << " has_obj="   << lt.has_object
                        << " is_mp_sub=" << lt.is_mp_sublayer
                        << " extruders=" << lt.extruders.size() << "(";
                for (size_t e = 0; e < lt.extruders.size(); ++e)
                    _wt_log << (e ? "," : "") << lt.extruders[e];
                _wt_log << ")"
                        << " wipe_parts=" << lt.wipe_tower_partitions
                        << " mp_slots="   << lt.mp_prime_slots
                        << " has_wt="     << lt.has_wipe_tower
                        << "\n";
            }
            _wt_log.flush();
        }
    }
    // NEOTKO_WIPETOWER_DEBUG_TAG_END

    // Test for a raft, insert additional wipe tower layer to fill in the raft separation gap.
    for (size_t i = 0; i + 1 < m_layer_tools.size(); ++ i) {
        const LayerTools &lt      = m_layer_tools[i];
        const LayerTools &lt_next = m_layer_tools[i + 1];
        if (lt.print_z < object_bottom_z + EPSILON && lt_next.print_z >= object_bottom_z + EPSILON) {
            // lt is the last raft layer. Find the 1st object layer.
            size_t j = i + 1;
            for (; j < m_layer_tools.size() && ! m_layer_tools[j].has_wipe_tower; ++ j);
            if (j < m_layer_tools.size()) {
                const LayerTools &lt_object = m_layer_tools[j];
                coordf_t gap = lt_object.print_z - lt.print_z;
                assert(gap > 0.f);
                if (gap > max_layer_height + EPSILON) {
                    // Insert one additional wipe tower layer between lh.print_z and lt_object.print_z.
                    LayerTools lt_new(0.5f * (lt.print_z + lt_object.print_z));
                    // Find the 1st layer above lt_new.
                    for (j = i + 1; j < m_layer_tools.size() && m_layer_tools[j].print_z < lt_new.print_z - EPSILON; ++ j);
                    // Upstream Snapmaker #784 (0613c52f0c): el bucle de arriba puede terminar con
                    // j == m_layer_tools.size(), asi que m_layer_tools[j] leia fuera del vector. Y la
                    // capa justo encima de la insertada puede no llevar extrusores (p.ej. al apagar los
                    // soportes tras un laminado que si los tenia: el plan del hueco del raft se queda
                    // sin extrusiones en algunas capas), con lo que lt_next.extruders.front() de mas
                    // abajo desreferencia un begin() nulo. Esto es justo el NEOTKO_WIPETOWER_DEBUG_TAG
                    // de aqui debajo: el id=8 fantasma que nunca trazaba por resolve_mixed.
                    if (j < m_layer_tools.size() && std::abs(m_layer_tools[j].print_z - lt_new.print_z) < EPSILON) {
						m_layer_tools[j].has_wipe_tower = true;
					} else if (j < m_layer_tools.size() && ! m_layer_tools[j].extruders.empty()) {
						LayerTools &lt_extra = *m_layer_tools.insert(m_layer_tools.begin() + j, lt_new);
                        //LayerTools &lt_prev  = m_layer_tools[j];
                        LayerTools &lt_next  = m_layer_tools[j + 1];
                        assert(! m_layer_tools[j - 1].extruders.empty() && ! lt_next.extruders.empty());
                        // FIXME: Following assert tripped when running combine_infill.t. I decided to comment it out for now.
                        // If it is a bug, it's likely not critical, because this code is unchanged for a long time. It might
                        // still be worth looking into it more and decide if it is a bug or an obsolete assert.
                        //assert(lt_prev.extruders.back() == lt_next.extruders.front());
                        // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
                        // The assert() above is compiled out in release builds. If lt_next.extruders
                        // is empty, .front() below is undefined behavior — this is a prime suspect
                        // for the mystery id=8 that never traces through resolve_mixed anywhere else.
                        // z=0.125 (this synthetic layer's typical value here) matches exactly.
                        if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
                            std::ostringstream _s;
                            _s << "TOOLORDER_RAFT_GAP_INSERT lt.print_z=" << lt.print_z
                               << " lt_object.print_z=" << lt_object.print_z
                               << " lt_new.print_z=" << lt_new.print_z << " j=" << j
                               << " m_layer_tools[j-1].extruders.empty()=" << m_layer_tools[j - 1].extruders.empty()
                               << " lt_next.extruders.empty()=" << lt_next.extruders.empty()
                               << " lt_next.extruders.size()=" << lt_next.extruders.size()
                               << " lt_next.print_z=" << lt_next.print_z
                               << " lt_next.has_object=" << lt_next.has_object
                               << " lt_next.has_support=" << lt_next.has_support;
                            if (!lt_next.extruders.empty()) {
                                _s << " lt_next.extruders=[";
                                for (size_t k = 0; k < lt_next.extruders.size(); ++k)
                                    _s << (k ? "," : "") << lt_next.extruders[k];
                                _s << "]";
                            }
                            NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
                        }
                        lt_extra.has_wipe_tower = true;
                        lt_extra.extruders.push_back(lt_next.extruders.empty() ? 0u : lt_next.extruders.front());
                        lt_extra.wipe_tower_partitions = lt_next.wipe_tower_partitions;
                    }
                }
            }
            break;
        }
    }

    // If the model contains empty layers (such as https://github.com/prusa3d/Slic3r/issues/1266), there might be layers
    // that were not marked as has_wipe_tower, even when they should have been. This produces a crash with soluble supports
    // and maybe other problems. We will therefore go through layer_tools and detect and fix this.
    // So, if there is a non-object layer starting with different extruder than the last one ended with (or containing more than one extruder),
    // we'll mark it with has_wipe tower.
    for (unsigned int i=0; i+1<m_layer_tools.size(); ++i) {
        LayerTools& lt = m_layer_tools[i];
        LayerTools& lt_next = m_layer_tools[i+1];
        // NEOTKO_MULTIPASS_TAG — sublayers have empty extruders by design; skip the
        // extruder-continuity check for this pair but do NOT abort (continue, not break) —
        // real layers after the first sublayer would never get has_wipe_tower=true with a
        // break here. Inert for Classic (no empty-extruder layers exist without sublayers).
        if (lt.extruders.empty() || lt_next.extruders.empty())
            continue;
        if (!lt_next.has_wipe_tower && (lt_next.extruders.front() != lt.extruders.back() || lt_next.extruders.size() > 1))
            lt_next.has_wipe_tower = true;
        // We should also check that the next wipe tower layer is no further than max_layer_height:
        unsigned int j = i+1;
        double last_wipe_tower_print_z = lt_next.print_z;
        // NEOTKO_NEOTOWER_TAG s241 — bug N7 familia B: el paso de las visitas de la torre.
        //
        // El bucle stock de abajo espacia las visitas por `max_layer_height` porque en Slic3r
        // la capa de torre ES tan gruesa como el hueco: `wipe_tower_layer_height` se calcula
        // justo debajo (~:1718) como `print_z - último_print_z`, y la torre lo honra. Bajo
        // NeoTower esa premisa ya NO se cumple: s86 dejó de honrar ese acumulado a propósito
        // (sobre-extruía 3.4× y la torre crecía como una capa de 0.68 mm), así que la torre
        // deposita `eff_layer_height`, que por §28 NUNCA agranda una altura.
        //
        // Presupuesto y depósito quedaron desparejados, y los dos valores conviven visibles
        // en la misma traza (BT-A, z=20.3053):
        //     s86/lh-trace  wt_lh=0.255695   lt_lh=0.0849837
        // Se pasa 0.32 de presupuesto, se depositan 0.085 → 0.17 mm de aire por grupo. En
        // BT-A eso son los 4 `V23 PLAN_GAP` / 0.590965 mm del tramo 20.05-20.98: simulando
        // este bucle a mano con max_layer_height=0.32 salen EXACTAMENTE las cuatro z que
        // promociona (20.3053 · 20.5588 · 20.81 · 20.9763).
        //
        // FIX: cuando manda NeoTower, el presupuesto pasa a ser la altura que la torre
        // depositará DE VERDAD en la capa que tendría que cubrir el hueco. Mismo caudal, más
        // pasadas — que es lo único que §28 permite (🚫 jamás tapar un hueco con más flujo:
        // el p99 ya está clavado en el techo volumétrico de 20.00 mm³/s).
        //
        // Gated: `:1594` es código stock compartido con WipeTower2 clásico, que sigue
        // ejecutando su rama verbatim y saliendo byte-idéntico.
        // A/B sin recompilar: `NEOTKO_NO_ZPACE_FILL=1` fuerza la rama stock.
        static const bool _zpace_off = (std::getenv("NEOTKO_NO_ZPACE_FILL") != nullptr);
        const bool _zpace = !_zpace_off && NeoTower::is_enabled(config);
        if (_zpace) {
            while (++j < m_layer_tools.size()-1 && !m_layer_tools[j].has_wipe_tower) {
                LayerTools& lt_j = m_layer_tools[j];
                // Un sublayer ya construye torre en su plano: cuenta como visita (mismo
                // criterio de "BUILT" que el bloque de continuidad de cajón, s117).
                if (lt_j.is_mp_sublayer) { last_wipe_tower_print_z = lt_j.print_z; continue; }
                const LayerTools& lt_cover = m_layer_tools[j+1];
                // Presupuesto = lo que depositará la capa que tendría que cubrir el hueco si
                // NO promocionamos ésta. `layer_height` sale de `layer->height` (:1043), o
                // sea la altura real, adaptive incluido. Queda en 0 en las entradas
                // sintéticas (raft, sublayers): ahí NO se aprieta el paso — un presupuesto 0
                // promocionaría todas las capas del print.
                double budget = max_layer_height;
                if (lt_cover.layer_height >= 0.01 && lt_cover.layer_height < budget)
                    budget = lt_cover.layer_height;
                const double _zpace_gap = lt_cover.print_z - last_wipe_tower_print_z;
                if (_zpace_gap > budget + EPSILON) {
                    // Sin extrusores no hay a qué rotar. Son las gap layers del air-gap de
                    // soportes (Bug 04), que tienen su propio camino en NeoTower (:1663) y
                    // pertenecen a la familia A: no se abren aquí. No se avanza la baseline,
                    // así que la siguiente candidata se sigue midiendo contra el mismo apoyo.
                    if (lt_j.extruders.empty())
                        continue;
                    lt_j.has_wipe_tower = true;
                    last_wipe_tower_print_z = lt_j.print_z;
                    // Canal WIPETOWER a propósito: esta línea sólo sirve cotejada contra
                    // Z_BUDGET / V23 / DRAWER_CONTINUITY, que viven en el mismo fichero.
                    NEOTKO_LOG(WIPETOWER, "ZPACE_PROMOTE z=" << lt_j.print_z
                        << " cover_z=" << lt_cover.print_z
                        << " gap=" << _zpace_gap
                        << " budget=" << budget
                        << " max_lh=" << max_layer_height
                        << " cover_lh=" << lt_cover.layer_height);
                }
            }
        } else {
            // Rama STOCK — verbatim, sin tocar. Clásico sale byte-idéntico.
            while (++j < m_layer_tools.size()-1 && !m_layer_tools[j].has_wipe_tower)
                if (m_layer_tools[j+1].print_z - last_wipe_tower_print_z > max_layer_height + EPSILON) {
                    m_layer_tools[j].has_wipe_tower = true;
                    last_wipe_tower_print_z = m_layer_tools[j].print_z;
                }
        }
    }

    // NEOTKO_NEOTOWER_TAG_START — structural gap fill before MP sublayer blocks.
    // A real layer immediately preceding a MultiPass sublayer block may have
    // has_wipe_tower=false when it is single-tool (wipe_tower_partitions=0, 1 extruder).
    // NeoTower gates on has_wipe_tower, so it skips such layers → structural gap before the
    // first sublayer prime. Fix: mark the nearest preceding real layer has_wipe_tower=true so
    // NeoTower emits a structural TCR for it (GCode sync_to_z consumes it in sync). Gated on
    // sublayer presence (WipeTower2 never generates sublayer entries → Classic untouched).
    {
        const bool has_any_sublayer = std::any_of(
            m_layer_tools.begin(), m_layer_tools.end(),
            [](const LayerTools& lt) { return lt.is_mp_sublayer; });
        if (has_any_sublayer) {
            for (size_t i = 1; i < m_layer_tools.size(); ++i) {
                if (!m_layer_tools[i].is_mp_sublayer) continue;
                for (int j = (int)i - 1; j >= 0; --j) {
                    if (m_layer_tools[j].is_mp_sublayer) continue;
                    if (!m_layer_tools[j].has_wipe_tower)
                        m_layer_tools[j].has_wipe_tower = true;
                    break; // only the nearest real layer needs correction
                }
            }
        }
    }
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_NEOTOWER_TAG_START — s238: la torre tiene que existir DESDE LA CAPA 0.
    //
    // `ToolOrdering::has_wipe_tower()` (ToolOrdering.hpp) mira **sólo la primera capa**:
    //     return !m_layer_tools.empty() && m_first_printing_extruder != -1
    //            && m_layer_tools.front().has_wipe_tower;
    // Es el supuesto de Orca de siempre: la torre arranca en la capa 1 porque en un print
    // multifilamento normal el primer cambio de herramienta cae abajo. Un sandwich pintado
    // rompe ese supuesto: el objeto es de un solo filamento hasta que aparece la pasada, que
    // puede estar al 80% de altura. Caso real: cuerpo T3, pasada Solid T0 a z=2.0 → la capa 0
    // no tiene partición → has_wipe_tower() false → `GCode.cpp` no construye `m_wipe_tower`
    // NI enlaza `m_neo_tower` → todo el dispatch de NeoTower queda inerte y los cambios de
    // herramienta salen sin purga.
    //
    // Promocionamos la primera capa cuando alguna capa POSTERIOR ya va a construir torre. No
    // fabrica torres donde no hacía falta: si nadie más la pide, esto no hace nada. Y es
    // coherente con el marco s115 (la torre es una columna bottom-up): una torre que sólo
    // existiese arriba estaría flotando en el aire.
    //
    // Va ANTES del bloque s117 a propósito: así la invariante de continuidad de cajones
    // calcula con la base ya puesta y rellena la columna desde abajo, en vez de arrancar su
    // baseline a media altura.
    //
    // NO se toca `has_wipe_tower()`: tiene 6 lectores, dos de ellos del eje 1a de NeoTower
    // (`NeoTower.cpp:408` y `:1531`). Cambiar su semántica de "capa 0" a "cualquier capa"
    // movería ese eje; marcar el dato de entrada no.
    {
        const bool has_any_sublayer = std::any_of(
            m_layer_tools.begin(), m_layer_tools.end(),
            [](const LayerTools& lt) { return lt.is_mp_sublayer; });
        if (has_any_sublayer && !m_layer_tools.empty() && !m_layer_tools.front().has_wipe_tower) {
            const bool tower_later = std::any_of(
                m_layer_tools.begin() + 1, m_layer_tools.end(),
                [](const LayerTools& lt) { return lt.has_wipe_tower || lt.is_mp_sublayer; });
            if (tower_later) {
                m_layer_tools.front().has_wipe_tower = true;
                NeoDebug::write(NeoDebug::WIPETOWER,
                    "FIRST_LAYER_TOWER_SEED print_z=" + std::to_string(m_layer_tools.front().print_z)
                    + " (promoted so ToolOrdering::has_wipe_tower() sees the tower)");
            }
        }
    }
    // NEOTKO_NEOTOWER_TAG_END

    // NEOTKO_NEOTOWER_TAG s117 — drawer-continuity invariant (FALLO 3, hueco 2.20).
    // The stock max-gap walk above seeds its baseline from the i+1 layer even when that layer
    // is has_wt=0 (a single-tool band-nominal layer left unpromoted because the entry below is
    // a sublayer block with empty extruders). That leaves a real layer unbuilt inside a
    // >max_layer_height gap while the NEXT real layer gets built → the built layer bridges TWO
    // drawers (the forbidden mega). Enforce directly and last: no two consecutive BUILT tower
    // layers (has_wipe_tower OR is_mp_sublayer) may sit > max_layer_height apart. Promotion
    // only (never demotes), bounded by max_layer_height → can only PREVENT megas. A layer within
    // SAME_PLANE_MAX_OFF of the baseline just advances it (the sublayer block already covers that
    // plane). Gated on sublayer presence → classic WipeTower2 prints untouched.
    {
        const bool _dc_has_sublayer = std::any_of(
            m_layer_tools.begin(), m_layer_tools.end(),
            [](const LayerTools& lt) { return lt.is_mp_sublayer; });
        if (_dc_has_sublayer) {
            constexpr double same_plane_off = 0.02; // == NeoTowerZ::SAME_PLANE_MAX_OFF
            // NEOTKO_NEODEBUG_CONSOLE_TAG s285 — was a static getenv latch of its own, which
            // meant the console could neither pause nor switch this site. Two atomics.
            const bool _dc_dbg = NeoDebug::enabled(NeoDebug::WIPETOWER);
            double last_built_z = -1.0;
            for (size_t i = 0; i + 1 < m_layer_tools.size(); ++i) {
                LayerTools& lt = m_layer_tools[i];
                if (lt.has_wipe_tower || lt.is_mp_sublayer) { last_built_z = lt.print_z; continue; }
                if (last_built_z < 0.0 || lt.extruders.empty()) continue; // tower not started / non-object
                if (m_layer_tools[i + 1].print_z - last_built_z > max_layer_height + EPSILON) {
                    const bool promoted = (lt.print_z - last_built_z > same_plane_off);
                    if (promoted) lt.has_wipe_tower = true;     // real layer needs its own drawer
                    if (_dc_dbg) {
                        std::ofstream _wt_logd(NeoDebug::log_path(NeoDebug::WIPETOWER), std::ios::app);
                        _wt_logd << "[NEOTOWER] DRAWER_CONTINUITY z=" << lt.print_z
                                 << (promoted ? " PROMOTE" : " same-plane(advance)")
                                 << " next=" << m_layer_tools[i + 1].print_z
                                 << " last_built=" << last_built_z
                                 << " gap=" << (m_layer_tools[i + 1].print_z - last_built_z)
                                 << " max_lh=" << max_layer_height << "\n";
                        _wt_logd.flush();
                    }
                    last_built_z = lt.print_z;                  // advance baseline (also same-plane)
                }
            }
        }
    }

    // Calculate the wipe_tower_layer_height values.
    coordf_t wipe_tower_print_z_last = 0.;
    for (LayerTools &lt : m_layer_tools)
        if (lt.has_wipe_tower) {
            lt.wipe_tower_layer_height = lt.print_z - wipe_tower_print_z_last;
            wipe_tower_print_z_last = lt.print_z;
        }

    // NEOTKO_WIPETOWER_DEBUG_TAG s303 — WT_FINAL: estado definitivo, DESPUES de todos los
    // bloques que mutan has_wipe_tower (LIBRE, s79i, ZPACE, DRAWER_CONTINUITY...). El volcado
    // de arriba se escribe justo tras s79i, asi que no veia estos. Marca los que cambiaron
    // respecto a la formula base y la altura de capa que le queda a la torre. Retirar al cerrar.
    {
        size_t _n_ghost_on = 0, _n_mutados = 0;
        for (size_t _i = 0; _i < m_layer_tools.size(); ++_i) {
            const LayerTools& lt = m_layer_tools[_i];
            const bool _base = _i < _wt_after_base.size() && _wt_after_base[_i] != 0;
            if (_base != lt.has_wipe_tower) ++_n_mutados;
            if (lt.has_wipe_tower && !lt.has_object) ++_n_ghost_on;
            NEOTKO_LOG(WIPETOWER, "WT_FINAL idx=" << _i
                << " z="        << lt.print_z
                << " has_obj="  << (lt.has_object ? 1 : 0)
                << " base="     << (_base ? 1 : 0)
                << " final="    << (lt.has_wipe_tower ? 1 : 0)
                << " wt_lh="    << lt.wipe_tower_layer_height
                << (_base != lt.has_wipe_tower ? "  <<< MUTADO tras la formula base" : "")
                << (lt.has_wipe_tower && !lt.has_object ? "  [FANTASMA CON TORRE]" : ""));
        }
        // NEOTKO_WIPETOWER_DEBUG_TAG s303 — ToolOrdering::has_wipe_tower() SOLO mira
        // m_layer_tools.front().has_wipe_tower, asi que si el fix apagara el plano 0 la torre
        // desapareceria entera. Vigilarlo explicitamente.
        if (!m_layer_tools.empty()) {
            const LayerTools& _f = m_layer_tools.front();
            NEOTKO_LOG(WIPETOWER, "WT_FRONT_GUARD z=" << _f.print_z
                << " has_obj="    << (_f.has_object ? 1 : 0)
                << " is_mp_sub="  << (_f.is_mp_sublayer ? 1 : 0)
                << " n_extruders="<< _f.extruders.size()
                << " has_wt="     << (_f.has_wipe_tower ? 1 : 0)
                << (_f.has_wipe_tower ? "" : "  <<< ALERTA: la torre entera se apaga"));
        }
        NEOTKO_LOG(WIPETOWER, "WT_FINAL_RESUMEN planos=" << m_layer_tools.size()
            << " fantasmas_con_torre=" << _n_ghost_on
            << " mutados_tras_base="   << _n_mutados
            << " object_bottom_z="     << object_bottom_z);
    }
}

void ToolOrdering::collect_extruder_statistics(bool prime_multi_material)
{
    m_first_printing_extruder = (unsigned int)-1;
    for (const auto &lt : m_layer_tools)
        if (! lt.extruders.empty()) {
            m_first_printing_extruder = lt.extruders.front();
            break;
        }

    m_last_printing_extruder = (unsigned int)-1;
    for (auto lt_it = m_layer_tools.rbegin(); lt_it != m_layer_tools.rend(); ++ lt_it)
        if (! lt_it->extruders.empty()) {
            m_last_printing_extruder = lt_it->extruders.back();
            break;
        }

    m_all_printing_extruders.clear();
    for (const auto &lt : m_layer_tools) {
        append(m_all_printing_extruders, lt.extruders);
        sort_remove_duplicates(m_all_printing_extruders);
    }

    // NEOTKO_MULTIPASS_TAG — inject MultiPass sublayer tools into m_all_printing_extruders.
    // These tools never appear in any LayerTools::extruders (intentional, to keep the wipe
    // tower unaware), but GCodeWriter::set_extruders() is initialized from all_extruders(),
    // so without this the Extruder objects for sublayer tools are never created → crash.
    for (unsigned int t : m_mp_sublayer_extruders)
        m_all_printing_extruders.push_back(t);
    sort_remove_duplicates(m_all_printing_extruders);

    if (prime_multi_material && ! m_all_printing_extruders.empty()) {
        // Reorder m_all_printing_extruders in the sequence they will be primed, the last one will be m_first_printing_extruder.
        // Then set m_first_printing_extruder to the 1st extruder primed.
        m_all_printing_extruders.erase(
            std::remove_if(m_all_printing_extruders.begin(), m_all_printing_extruders.end(),
                [ this ](const unsigned int eid) { return eid == m_first_printing_extruder; }),
            m_all_printing_extruders.end());
        m_all_printing_extruders.emplace_back(m_first_printing_extruder);
        m_first_printing_extruder = m_all_printing_extruders.front();
    }
}

void ToolOrdering::reorder_extruders_for_minimum_flush_volume()
{
    const PrintConfig *print_config = m_print_config_ptr;
    if (!print_config && m_print_object_ptr) {
        print_config = &(m_print_object_ptr->print()->config());
    }

    if (!print_config || m_layer_tools.empty())
        return;

    // Get wiping matrix to get number of extruders and convert vector<double> to vector<float>:
    std::vector<float> flush_matrix(cast<float>(print_config->flush_volumes_matrix.values));
    const unsigned int number_of_extruders = (unsigned int) (sqrt(flush_matrix.size()) + EPSILON);
    // Extract purging volumes for each extruder pair:
    std::vector<std::vector<float>> wipe_volumes;
    if ((print_config->purge_in_prime_tower && print_config->single_extruder_multi_material) || m_is_BBL_printer) {
        for (unsigned int i = 0; i < number_of_extruders; ++i)
            wipe_volumes.push_back( std::vector<float>(flush_matrix.begin() + i * number_of_extruders,
                                                       flush_matrix.begin() + (i + 1) * number_of_extruders));
    } else {
        // populate wipe_volumes with prime_volume
        for (unsigned int i = 0; i < number_of_extruders; ++i)
            wipe_volumes.push_back(std::vector<float>(number_of_extruders, print_config->prime_volume));
    }

    // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
    // wipe_volumes is sized for PHYSICAL extruders only (flush_volumes_matrix).
    // Baseline so we can confirm the physical count this run actually used.
    if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
        std::ostringstream _s;
        _s << "TOOLORDER_WIPE_VOLUMES number_of_extruders=" << number_of_extruders
           << " wipe_volumes.size()=" << wipe_volumes.size();
        NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
    }

    using uint128_t = boost::multiprecision::uint128_t;
    auto extruders_to_hash_key = [](const std::vector<unsigned int>& extruders,
        std::optional<unsigned int> initial_extruder_id) -> uint128_t {
            uint128_t hash_key = 0;
            // high 16 bit define initial extruder ,others define extruder set
            if (initial_extruder_id)
                hash_key |= (uint128_t(1) << (16 + *initial_extruder_id));
            for (auto item : extruders)
                hash_key |= (uint128_t(1) << item);
            return hash_key;
    };

    std::vector<LayerPrintSequence> other_layers_seqs;
    const ConfigOptionInts *other_layers_print_sequence_op = print_config->option<ConfigOptionInts>("other_layers_print_sequence");
    const ConfigOptionInt *other_layers_print_sequence_nums_op = print_config->option<ConfigOptionInt>("other_layers_print_sequence_nums");
    if (other_layers_print_sequence_op && other_layers_print_sequence_nums_op) {
        const std::vector<int> &print_sequence = other_layers_print_sequence_op->values;
        int sequence_nums = other_layers_print_sequence_nums_op->value;
        other_layers_seqs = get_other_layers_print_sequence(sequence_nums, print_sequence);
    }

    // other_layers_seq: the layer_idx and extruder_idx are base on 1
    auto get_custom_seq = [&other_layers_seqs](int layer_idx, std::vector<int>& out_seq) -> bool {
        for (size_t idx = other_layers_seqs.size() - 1; idx != size_t(-1); --idx) {
            const auto &other_layers_seq = other_layers_seqs[idx];
            if (layer_idx + 1 >= other_layers_seq.first.first && layer_idx + 1 <= other_layers_seq.first.second) {
                out_seq = other_layers_seq.second;
                return true;
            }
        }
        return false;
    };

    std::optional<unsigned int> current_extruder_id;
    for (int i = 0; i < m_layer_tools.size(); ++i) {
        LayerTools& lt = m_layer_tools[i];
        if (lt.extruders.empty())
            continue;
        // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
        // Unconditional, unlike the OOB_RISK check further down: this covers EVERY
        // layer including i==0 and the preserve_extruder_order/custom_seq branches
        // below, none of which go through get_extruders_order() but ALL of which do
        // `current_extruder_id = lt.extruders.back();` — so a bad id here still seeds
        // start_extruder_id for a LATER layer's solve_extruder_order() call, where
        // it gets inserted into all_extruders (see the `all_extruders.insert(...)` a
        // few lines into solve_extruder_order) and can index wipe_volumes out of
        // bounds even if that later layer's OWN lt.extruders was totally clean.
        if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
            unsigned int raw_max = 0;
            for (unsigned int id : lt.extruders)
                raw_max = std::max(raw_max, id);
            if (raw_max >= wipe_volumes.size()) {
                std::ostringstream _s;
                _s << "TOOLORDER_LAYER_RAW_OOB layer_i=" << i << " z=" << lt.print_z
                   << " wipe_volumes.size()=" << wipe_volumes.size()
                   << " preserve_extruder_order=" << lt.preserve_extruder_order
                   << " has_object=" << lt.has_object << " has_support=" << lt.has_support
                   << " is_mp_sublayer=" << lt.is_mp_sublayer
                   << " wipe_tower_partitions=" << lt.wipe_tower_partitions
                   << " lt.extruders=[";
                for (size_t k = 0; k < lt.extruders.size(); ++k)
                    _s << (k ? "," : "") << lt.extruders[k];
                _s << "] raw_max=" << raw_max << " will_become_current_extruder_id="
                   << lt.extruders.back();
                NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
            }
        }
        if (lt.preserve_extruder_order) {
            current_extruder_id = lt.extruders.back();
            continue;
        }

        std::vector<int> custom_extruder_seq;
        if (get_custom_seq(i, custom_extruder_seq) && !custom_extruder_seq.empty()) {
            std::vector<unsigned int> unsign_custom_extruder_seq;
            for (int extruder : custom_extruder_seq) {
                unsigned int unsign_extruder = static_cast<unsigned int>(extruder) - 1;
                auto it = std::find(lt.extruders.begin(), lt.extruders.end(), unsign_extruder);
                if (it != lt.extruders.end()) {
                    unsign_custom_extruder_seq.emplace_back(unsign_extruder);
                }
            }
            assert(lt.extruders.size() == unsign_custom_extruder_seq.size());
            lt.extruders = unsign_custom_extruder_seq;
            current_extruder_id = lt.extruders.back();
            continue;
        }

        // The algorithm complexity is O(n2*2^n)
        if (i != 0) {
            // NEOTKO_WIPETOWER_DEBUG_TAG — instrumentation only, no behavior change.
            // solve_extruder_order() indexes wipe_volumes[id][id2] using raw values from
            // lt.extruders. wipe_volumes only has number_of_extruders (physical) rows, so
            // any id here above that bound is an out-of-bounds read waiting to happen
            // (matches the EXC_BAD_ACCESS in solve_extruder_order at ToolOrdering.cpp:201).
            // Log BEFORE the call so the offending id + its layer survive even if it crashes
            // right after (NeoDebug::write flushes synchronously per call).
            if (NeoDebug::enabled(NeoDebug::TOOLORDER)) {
                unsigned int max_id = 0;
                for (unsigned int id : lt.extruders)
                    max_id = std::max(max_id, id);
                if (max_id >= wipe_volumes.size()) {
                    std::ostringstream _s;
                    _s << "TOOLORDER_OOB_RISK layer_i=" << i << " z=" << lt.print_z
                       << " wipe_volumes.size()=" << wipe_volumes.size()
                       << " current_extruder_id=" << (current_extruder_id ? std::to_string(*current_extruder_id) : "none")
                       << " lt.extruders=[";
                    for (size_t k = 0; k < lt.extruders.size(); ++k)
                        _s << (k ? "," : "") << lt.extruders[k];
                    _s << "] max_id=" << max_id << " (>= wipe_volumes.size() → OOB on next call)";
                    NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
                }
                // NEOTKO_WIPETOWER_DEBUG_TAG — the check above only covers lt.extruders.
                // solve_extruder_order() ALSO inserts start_extruder_id (= current_extruder_id
                // here) into all_extruders if it isn't already one of lt.extruders' values
                // (see `all_extruders.insert(all_extruders.begin(), *start_extruder_id)` near
                // the top of solve_extruder_order), and that inserted value is just as capable
                // of indexing wipe_volumes out of bounds. current_extruder_id is carried over
                // from a PREVIOUS layer's lt.extruders.back() — including layer i==0, which
                // never goes through this OOB check (see TOOLORDER_LAYER_RAW_OOB above) — so
                // this is the other half of the picture.
                if (current_extruder_id && *current_extruder_id >= wipe_volumes.size()) {
                    std::ostringstream _s;
                    _s << "TOOLORDER_START_ID_OOB layer_i=" << i << " z=" << lt.print_z
                       << " wipe_volumes.size()=" << wipe_volumes.size()
                       << " current_extruder_id=" << *current_extruder_id
                       << " (this is start_extruder_id in solve_extruder_order and gets"
                       << " inserted into all_extruders if not already present → OOB)";
                    NeoDebug::write(NeoDebug::TOOLORDER, _s.str());
                }
            }
            auto hash_key = extruders_to_hash_key(lt.extruders, current_extruder_id);
            auto iter = m_tool_order_cache.find(hash_key);
            if (iter == m_tool_order_cache.end()) {
                lt.extruders = get_extruders_order(wipe_volumes, lt.extruders, current_extruder_id);
                std::vector<uint8_t> hash_val;
                hash_val.reserve(lt.extruders.size());
                for (auto item : lt.extruders)
                    hash_val.emplace_back(static_cast<uint8_t>(item));
                m_tool_order_cache[hash_key] = hash_val;
            }
            else {
                std::vector<unsigned int>extruder_order;
                extruder_order.reserve(iter->second.size());
                for (auto item : iter->second)
                    extruder_order.emplace_back(static_cast<unsigned int>(item));
                lt.extruders = std::move(extruder_order);
            }
        }
        current_extruder_id = lt.extruders.back();
    }
}

// Layers are marked for infinite skirt aka draft shield. Not all the layers have to be printed.
void ToolOrdering::mark_skirt_layers(const PrintConfig &config, coordf_t max_layer_height)
{
    if (m_layer_tools.empty())
        return;

    if (m_layer_tools.front().extruders.empty()) {
        // Empty first layer, no skirt will be printed.
        //FIXME throw an exception?
        return;
    }

    size_t i = 0;
    for (;;) {
        m_layer_tools[i].has_skirt = true;
        size_t j = i + 1;
        for (; j < m_layer_tools.size() && ! m_layer_tools[j].has_object; ++ j);
        // i and j are two successive layers printing an object.
        if (j == m_layer_tools.size())
            // Don't print skirt above the last object layer.
            break;
        // Mark some printing intermediate layers as having skirt.
        double last_z = m_layer_tools[i].print_z;
        for (size_t k = i + 1; k < j; ++ k) {
            if (m_layer_tools[k + 1].print_z - last_z > max_layer_height + EPSILON) {
                // Layer k is the last one not violating the maximum layer height.
                // Don't extrude skirt on empty layers.
                while (m_layer_tools[k].extruders.empty())
                    -- k;
                if (m_layer_tools[k].has_skirt) {
                    // Skirt cannot be generated due to empty layers, there would be a missing layer in the skirt.
                    //FIXME throw an exception?
                    break;
                }
                m_layer_tools[k].has_skirt = true;
                last_z = m_layer_tools[k].print_z;
            }
        }
        i = j;
    }
}

// Assign a pointer to a custom G-code to the respective ToolOrdering::LayerTools.
// Ignore color changes, which are performed on a layer and for such an extruder, that the extruder will not be printing above that layer.
// If multiple events are planned over a span of a single layer, use the last one.

// BBS: replace model custom gcode with current plate custom gcode
static CustomGCode::Info custom_gcode_per_print_z;
void ToolOrdering::assign_custom_gcodes(const Print &print)
{
	// Only valid for non-sequential print.
	assert(print.config().print_sequence == PrintSequence::ByLayer);

    custom_gcode_per_print_z = print.model().get_curr_plate_custom_gcodes();
	if (custom_gcode_per_print_z.gcodes.empty())
		return;

    // BBS
	auto 						num_filaments = unsigned(print.config().filament_diameter.size());
	CustomGCode::Mode 			mode          =
		(num_filaments == 1) ? CustomGCode::SingleExtruder :
		print.object_extruders().size() == 1 ? CustomGCode::MultiAsSingle : CustomGCode::MultiExtruder;
    CustomGCode::Mode           model_mode    = print.model().get_curr_plate_custom_gcodes().mode;
	std::vector<unsigned char> 	extruder_printing_above(num_filaments, false);
	auto 						custom_gcode_it = custom_gcode_per_print_z.gcodes.rbegin();
	// Tool changes and color changes will be ignored, if the model's tool/color changes were entered in mm mode and the print is in non mm mode
	// or vice versa.
	bool 						ignore_tool_and_color_changes = (mode == CustomGCode::MultiExtruder) != (model_mode == CustomGCode::MultiExtruder);
	// If printing on a single extruder machine, make the tool changes trigger color change (M600) events.
	bool 						tool_changes_as_color_changes = mode == CustomGCode::SingleExtruder && model_mode == CustomGCode::MultiAsSingle;

	// From the last layer to the first one:
    coordf_t print_z_above = std::numeric_limits<coordf_t>::lowest();
	for (auto it_lt = m_layer_tools.rbegin(); it_lt != m_layer_tools.rend(); ++ it_lt) {
		LayerTools &lt = *it_lt;
		// Add the extruders of the current layer to the set of extruders printing at and above this print_z.
		for (unsigned int i : lt.extruders)
			extruder_printing_above[i] = true;
		// Skip all custom G-codes above this layer and skip all extruder switches.
		for (; custom_gcode_it != custom_gcode_per_print_z.gcodes.rend() && (
            (print_z_above > lt.print_z && custom_gcode_it->print_z > 0.5 * (lt.print_z + print_z_above))
            || custom_gcode_it->type == CustomGCode::ToolChange); ++ custom_gcode_it);
        print_z_above = lt.print_z;
		if (custom_gcode_it == custom_gcode_per_print_z.gcodes.rend())
			// Custom G-codes were processed.
			break;
		// Some custom G-code is configured for this layer or a layer below.
		const CustomGCode::Item &custom_gcode = *custom_gcode_it;
		// print_z of the layer below the current layer.
		coordf_t print_z_below = 0.;
		if (auto it_lt_below = it_lt; ++ it_lt_below != m_layer_tools.rend())
			print_z_below = it_lt_below->print_z;
        if (custom_gcode.print_z > 0.5 * (print_z_below + lt.print_z)) {
			// The custom G-code applies to the current layer.
			bool color_change = custom_gcode.type == CustomGCode::ColorChange;
			bool tool_change  = custom_gcode.type == CustomGCode::ToolChange;
			bool pause_or_custom_gcode = ! color_change && ! tool_change;
			bool apply_color_change = ! ignore_tool_and_color_changes &&
				// If it is color change, it will actually be useful as the exturder above will print.
                // BBS
				(color_change ? 
					mode == CustomGCode::SingleExtruder || 
						(custom_gcode.extruder <= int(num_filaments) && extruder_printing_above[unsigned(custom_gcode.extruder - 1)]) :
				 	tool_change && tool_changes_as_color_changes);
			if (pause_or_custom_gcode || apply_color_change)
        		lt.custom_gcode = &custom_gcode;
			// Consume that custom G-code event.
			++ custom_gcode_it;
		}
	}
}

const LayerTools& ToolOrdering::tools_for_layer(coordf_t print_z) const
{
    auto it_layer_tools = std::lower_bound(m_layer_tools.begin(), m_layer_tools.end(), LayerTools(print_z - EPSILON));
    assert(it_layer_tools != m_layer_tools.end());
    coordf_t dist_min = std::abs(it_layer_tools->print_z - print_z);
    for (++ it_layer_tools; it_layer_tools != m_layer_tools.end(); ++ it_layer_tools) {
        coordf_t d = std::abs(it_layer_tools->print_z - print_z);
        if (d >= dist_min)
            break;
        dist_min = d;
    }
    -- it_layer_tools;
    assert(dist_min < EPSILON);
    return *it_layer_tools;
}

// This function is called from Print::mark_wiping_extrusions and sets extruder this entity should be printed with (-1 .. as usual)
void WipingExtrusions::set_extruder_override(const ExtrusionEntity* entity, const PrintObject* object, size_t copy_id, int extruder, size_t num_of_copies)
{
    something_overridden = true;

    auto entity_map_it = (entity_map.emplace(std::make_tuple(entity, object), ExtruderPerCopy())).first; // (add and) return iterator
    ExtruderPerCopy& copies_vector = entity_map_it->second;
    copies_vector.resize(num_of_copies, -1);

    if (copies_vector[copy_id] != -1)
        std::cout << "ERROR: Entity extruder overriden multiple times!!!\n";    // A debugging message - this must never happen.

    copies_vector[copy_id] = extruder;
}

// BBS
void WipingExtrusions::set_support_extruder_override(const PrintObject* object, size_t copy_id, int extruder, size_t num_of_copies)
{
    something_overridden = true;
    support_map.emplace(object, extruder);
}

void WipingExtrusions::set_support_interface_extruder_override(const PrintObject* object, size_t copy_id, int extruder, size_t num_of_copies)
{
    something_overridden = true;
    support_intf_map.emplace(object, extruder);
}

// Finds first non-soluble extruder on the layer
int WipingExtrusions::first_nonsoluble_extruder_on_layer(const PrintConfig& print_config) const
{
    const LayerTools& lt = *m_layer_tools;
    for (auto extruders_it = lt.extruders.begin(); extruders_it != lt.extruders.end(); ++extruders_it)
        if (!print_config.filament_soluble.get_at(*extruders_it) && !print_config.filament_is_support.get_at(*extruders_it))
            return (*extruders_it);

    return (-1);
}

// Finds last non-soluble extruder on the layer
int WipingExtrusions::last_nonsoluble_extruder_on_layer(const PrintConfig& print_config) const
{
    const LayerTools& lt = *m_layer_tools;
    for (auto extruders_it = lt.extruders.rbegin(); extruders_it != lt.extruders.rend(); ++extruders_it)
        if (!print_config.filament_soluble.get_at(*extruders_it) && !print_config.filament_is_support.get_at(*extruders_it))
            return (*extruders_it);

    return (-1);
}

// Decides whether this entity could be overridden
bool WipingExtrusions::is_overriddable(const ExtrusionEntityCollection& eec, const PrintConfig& print_config, const PrintObject& object, const PrintRegion& region) const
{
    if (m_layer_tools->has_local_z_subdivision)
        return false;

    if (print_config.filament_soluble.get_at(m_layer_tools->extruder(eec, region)))
        return false;

    if (object.config().flush_into_objects)
        return true;

    if (!object.config().flush_into_infill || eec.role() != erInternalInfill)
        return false;

    return true;
}

// BBS
bool WipingExtrusions::is_support_overriddable(const ExtrusionRole role, const PrintObject& object) const
{
    if (m_layer_tools->has_local_z_subdivision)
        return false;

    if (!object.config().flush_into_support)
        return false;

    if (role == erMixed) {
        return object.config().support_filament == 0 || object.config().support_interface_filament == 0;
    }
    else if (role == erSupportMaterial || role == erSupportTransition) {
        return object.config().support_filament == 0;
    }
    else if (role == erSupportMaterialInterface) {
        return object.config().support_interface_filament == 0;
    }

    return false;
}

// Following function iterates through all extrusions on the layer, remembers those that could be used for wiping after toolchange
// and returns volume that is left to be wiped on the wipe tower.
float WipingExtrusions::mark_wiping_extrusions(const Print& print, unsigned int old_extruder, unsigned int new_extruder, float volume_to_wipe)
{
    const LayerTools& lt = *m_layer_tools;
    const float min_infill_volume = 0.f; // ignore infill with smaller volume than this

    if (! this->something_overridable || volume_to_wipe <= 0. || print.config().filament_soluble.get_at(old_extruder) || print.config().filament_soluble.get_at(new_extruder))
        return std::max(0.f, volume_to_wipe); // Soluble filament cannot be wiped in a random infill, neither the filament after it

    // BBS
    if (print.config().filament_is_support.get_at(old_extruder) || print.config().filament_is_support.get_at(new_extruder))
        return std::max(0.f, volume_to_wipe); // Support filament cannot be used to print support, infill, wipe_tower, etc.

    // we will sort objects so that dedicated for wiping are at the beginning:
    ConstPrintObjectPtrs object_list = print.objects().vector();
    // BBS: fix the exception caused by not fixed order between different objects
    std::sort(object_list.begin(), object_list.end(), [object_list](const PrintObject* a, const PrintObject* b) {
        if (a->config().flush_into_objects != b->config().flush_into_objects) {
            return a->config().flush_into_objects.getBool();
        }
        else {
            return a->id() < b->id();
        }
    });

    // We will now iterate through
    //  - first the dedicated objects to mark perimeters or infills (depending on infill_first)
    //  - second through the dedicated ones again to mark infills or perimeters (depending on infill_first)
    //  - then all the others to mark infills (in case that !infill_first, we must also check that the perimeter is finished already
    // this is controlled by the following variable:
    bool perimeters_done = false;

    for (int i=0 ; i<(int)object_list.size() + (perimeters_done ? 0 : 1); ++i) {
        if (!perimeters_done && (i==(int)object_list.size() || !object_list[i]->config().flush_into_objects)) { // we passed the last dedicated object in list
            perimeters_done = true;
            i=-1;   // let's go from the start again
            continue;
        }

        const PrintObject* object = object_list[i];

        // Finds this layer:
        const Layer* this_layer = object->get_layer_at_printz(lt.print_z, EPSILON);
        if (this_layer == nullptr)
        	continue;

        size_t num_of_copies = object->instances().size();

        // iterate through copies (aka PrintObject instances) first, so that we mark neighbouring infills to minimize travel moves
        for (unsigned int copy = 0; copy < num_of_copies; ++copy) {
            for (const LayerRegion *layerm : this_layer->regions()) {
                const auto &region = layerm->region();

                if (!object->config().flush_into_infill && !object->config().flush_into_objects && !object->config().flush_into_support)
                    continue;
                bool wipe_into_infill_only = !object->config().flush_into_objects && object->config().flush_into_infill;
                bool is_infill_first = region.config().is_infill_first;
                if (is_infill_first != perimeters_done || wipe_into_infill_only) {
                    for (const ExtrusionEntity* ee : layerm->fills.entities) {                      // iterate through all infill Collections
                        auto* fill = dynamic_cast<const ExtrusionEntityCollection*>(ee);

                        if (!is_overriddable(*fill, print.config(), *object, region))
                            continue;

                        if (wipe_into_infill_only && ! is_infill_first)
                            // In this case we must check that the original extruder is used on this layer before the one we are overridding
                            // (and the perimeters will be finished before the infill is printed):
                            if (!lt.is_extruder_order(lt.wall_filament(region), new_extruder))
                                continue;

                        if ((!is_entity_overridden(fill, object, copy) && fill->total_volume() > min_infill_volume))
                        {     // this infill will be used to wipe this extruder
                            set_extruder_override(fill, object, copy, new_extruder, num_of_copies);
                            if ((volume_to_wipe -= float(fill->total_volume())) <= 0.f)
                            	// More material was purged already than asked for.
	                            return 0.f;
                        }
                    }
                }

                // Now the same for perimeters - see comments above for explanation:
                if (object->config().flush_into_objects && is_infill_first == perimeters_done)
                {
                    for (const ExtrusionEntity* ee : layerm->perimeters.entities) {
                        auto* fill = dynamic_cast<const ExtrusionEntityCollection*>(ee);
                        if (is_overriddable(*fill, print.config(), *object, region) && !is_entity_overridden(fill, object, copy) && fill->total_volume() > min_infill_volume) {
                            set_extruder_override(fill, object, copy, new_extruder, num_of_copies);
                            if ((volume_to_wipe -= float(fill->total_volume())) <= 0.f)
                            	// More material was purged already than asked for.
	                            return 0.f;
                        }
                    }
                }
            }

            // BBS
            if (object->config().flush_into_support) {
                auto& object_config = object->config();
                const SupportLayer* this_support_layer = object->get_support_layer_at_printz(lt.print_z, EPSILON);

                do {
                    if (this_support_layer == nullptr)
                        break;

                    bool support_overriddable = object_config.support_filament == 0;
                    bool support_intf_overriddable = object_config.support_interface_filament == 0;
                    if (!support_overriddable && !support_intf_overriddable)
                        break;

                    auto &entities = this_support_layer->support_fills.entities;
                    if (support_overriddable && !is_support_overridden(object) && !(object_config.support_interface_not_for_body.value && !support_intf_overriddable &&(new_extruder==object_config.support_interface_filament-1||old_extruder==object_config.support_interface_filament-1))) {
                        set_support_extruder_override(object, copy, new_extruder, num_of_copies);
                        for (const ExtrusionEntity* ee : entities) {
                            if (ee->role() == erSupportMaterial || ee->role() == erSupportTransition)
                                volume_to_wipe -= ee->total_volume();

                            if (volume_to_wipe <= 0.f)
                                return 0.f;
                        }
                    }

                    if (support_intf_overriddable && !is_support_interface_overridden(object)) {
                        set_support_interface_extruder_override(object, copy, new_extruder, num_of_copies);
                        for (const ExtrusionEntity* ee : entities) {
                            if (ee->role() == erSupportMaterialInterface)
                                volume_to_wipe -= ee->total_volume();

                            if (volume_to_wipe <= 0.f)
                                return 0.f;
                        }
                    }
                } while (0);
            }
        }
    }
	// Some purge remains to be done on the Wipe Tower.
    assert(volume_to_wipe > 0.);
    return volume_to_wipe;
}



// Called after all toolchanges on a layer were mark_infill_overridden. There might still be overridable entities,
// that were not actually overridden. If they are part of a dedicated object, printing them with the extruder
// they were initially assigned to might mean violating the perimeter-infill order. We will therefore go through
// them again and make sure we override it.
void WipingExtrusions::ensure_perimeters_infills_order(const Print& print)
{
	if (! this->something_overridable)
		return;

    const LayerTools& lt = *m_layer_tools;
    unsigned int first_nonsoluble_extruder = first_nonsoluble_extruder_on_layer(print.config());
    unsigned int last_nonsoluble_extruder = last_nonsoluble_extruder_on_layer(print.config());

    for (const PrintObject* object : print.objects()) {
        // Finds this layer:
        const Layer* this_layer = object->get_layer_at_printz(lt.print_z, EPSILON);
        if (this_layer == nullptr)
        	continue;
        size_t num_of_copies = object->instances().size();

        for (size_t copy = 0; copy < num_of_copies; ++copy) {    // iterate through copies first, so that we mark neighbouring infills to minimize travel moves
            for (const LayerRegion *layerm : this_layer->regions()) {
                const auto &region = layerm->region();
                //BBS
                if (!object->config().flush_into_infill && !object->config().flush_into_objects)
                    continue;

                bool is_infill_first = region.config().is_infill_first;
                for (const ExtrusionEntity* ee : layerm->fills.entities) {                      // iterate through all infill Collections
                    auto* fill = dynamic_cast<const ExtrusionEntityCollection*>(ee);

                    if (!is_overriddable(*fill, print.config(), *object, region)
                     || is_entity_overridden(fill, object, copy) )
                        continue;

                    // This infill could have been overridden but was not - unless we do something, it could be
                    // printed before its perimeter, or not be printed at all (in case its original extruder has
                    // not been added to LayerTools
                    // Either way, we will now force-override it with something suitable:
                    //BBS
                    if (is_infill_first
                    //BBS
                    //|| object->config().flush_into_objects  // in this case the perimeter is overridden, so we can override by the last one safely
                    || lt.is_extruder_order(lt.wall_filament(region), last_nonsoluble_extruder    // !infill_first, but perimeter is already printed when last extruder prints
                    || ! lt.has_extruder(lt.sparse_infill_filament(region)))) // we have to force override - this could violate infill_first (FIXME)
                        set_extruder_override(fill, object, copy, (is_infill_first ? first_nonsoluble_extruder : last_nonsoluble_extruder), num_of_copies);
                    else {
                        // In this case we can (and should) leave it to be printed normally.
                        // Force overriding would mean it gets printed before its perimeter.
                    }
                }

                // Now the same for perimeters - see comments above for explanation:
                for (const ExtrusionEntity* ee : layerm->perimeters.entities) {                      // iterate through all perimeter Collections
                    auto* fill = dynamic_cast<const ExtrusionEntityCollection*>(ee);
                    if (is_overriddable(*fill, print.config(), *object, region) && ! is_entity_overridden(fill, object, copy))
                        set_extruder_override(fill, object, copy, (is_infill_first ? last_nonsoluble_extruder : first_nonsoluble_extruder), num_of_copies);
                }
            }
        }
    }
}

// Following function is called from GCode::process_layer and returns pointer to vector with information about which extruders should be used for given copy of this entity.
// If this extrusion does not have any override, nullptr is returned.
// Otherwise it modifies the vector in place and changes all -1 to correct_extruder_id (at the time the overrides were created, correct extruders were not known,
// so -1 was used as "print as usual").
// The resulting vector therefore keeps track of which extrusions are the ones that were overridden and which were not. If the extruder used is overridden,
// its number is saved as is (zero-based index). Regular extrusions are saved as -number-1 (unfortunately there is no negative zero).
const WipingExtrusions::ExtruderPerCopy* WipingExtrusions::get_extruder_overrides(const ExtrusionEntity* entity, const PrintObject* object, int correct_extruder_id, size_t num_of_copies)
{
	ExtruderPerCopy *overrides = nullptr;
    auto entity_map_it = entity_map.find(std::make_tuple(entity, object));
    if (entity_map_it != entity_map.end()) {
        overrides = &entity_map_it->second;
    	overrides->resize(num_of_copies, -1);
	    // Each -1 now means "print as usual" - we will replace it with actual extruder id (shifted it so we don't lose that information):
	    std::replace(overrides->begin(), overrides->end(), -1, -correct_extruder_id-1);
	}
    return overrides;
}

// BBS
int WipingExtrusions::get_support_extruder_overrides(const PrintObject* object)
{
    auto iter = support_map.find(object);
    if (iter != support_map.end())
        return iter->second;

    return -1;
}

int WipingExtrusions::get_support_interface_extruder_overrides(const PrintObject* object)
{
    auto iter = support_intf_map.find(object);
    if (iter != support_intf_map.end())
        return iter->second;

    return -1;
}

// Resolve a 1-based filament ID through the mixed-filament manager.
unsigned int ToolOrdering::resolve_mixed(unsigned int filament_id_1based,
                                         int          layer_index,
                                         float        layer_print_z,
                                         float        layer_height,
                                         const PrintObject* current_object) const
{
    return resolve_mixed_with_layer_heights(m_mixed_mgr,
                                            m_num_physical,
                                            filament_id_1based,
                                            layer_index,
                                            layer_print_z,
                                            layer_height,
                                            m_mixed_layer_height_a,
                                            m_mixed_layer_height_b,
                                            m_mixed_base_layer_height,
                                            current_object);
}

} // namespace Slic3r
