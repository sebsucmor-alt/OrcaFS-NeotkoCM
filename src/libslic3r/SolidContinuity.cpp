// NEOTKO_SOLID_CONTINUITY_TAG — see SolidContinuity.hpp.
#include "SolidContinuity.hpp"

#include "ClipperUtils.hpp"
#include "ColorStitch.hpp"
#include "Layer.hpp"
#include "Model.hpp"
#include "NeoDebug.hpp"
#include "Print.hpp"
#include "Surface.hpp"
#include "Utils.hpp"

#include <algorithm>

namespace Slic3r {
namespace SolidContinuity {

static bool listed(const PrintRegionConfig &region_config, size_t layer_idx)
{
    return !region_config.extra_solid_infills.value.empty() &&
           check_layer_id_pattern(region_config.extra_solid_infills.value, int(layer_idx));
}

// Top surfaces that carry an effect, or are not solid, must not grow over the covered area by themselves.
// (In listed layers the user asked for it.)
static bool plain_solid_top(const PrintObjectConfig &object_config, const PrintRegionConfig &region_config)
{
    return !region_config.multipass_enabled.value && !region_config.interlayer_colormix_enabled.value &&
           !region_config.interlayer_neoweave_enabled.value && !object_config.mixed_filament_sandwich_mode.value &&
           region_config.top_surface_density.value > 99.9;
}

bool enabled(const PrintObjectConfig &object_config, const PrintRegionConfig &region_config)
{
    return object_config.neotko_libre_mode.value && region_config.neotko_force_solid_continuity.value;
}

WallMode wall_mode(const PrintObjectConfig &object_config, const PrintRegionConfig &region_config, size_t layer_idx)
{
    if (!enabled(object_config, region_config))
        return WallMode::Stock;
    return listed(region_config, layer_idx) ? WallMode::Listed : WallMode::NormalWalls;
}

ExPolygons blockers(const PrintObject &object, size_t layer_idx, bool with_mixed_depth)
{
    ExPolygons         out;
    const ModelObject *mo = object.model_object();
    if (mo == nullptr || layer_idx >= object.layers().size())
        return out;
    const Layer &layer = *object.layers()[layer_idx];
    // Same Z band Fill.cpp uses to look for the recipe of a top surface: it reaches one layer up, so a
    // top surface created right under a sticker / painted face would print the recipe a second time.
    const double z_lo = layer.print_z - layer.height;
    const double z_hi = layer.print_z + layer.height;

    if (ColorStitch::object_has_any_colorstitch_paint(mo))
        for (int slot : ColorStitch::enumerate_painted_slots_in_z_range(&object, z_lo, z_hi, false))
            expolygons_append(out, ColorStitch::painted_footprint_in_z_range(&object, slot, z_lo, z_hi, false));

    if (!mo->colorstitch_stickers.empty()) {
        const std::vector<size_t> stickers_here = ColorStitch::enumerate_stickers_in_z_range(&object, z_lo, z_hi, false);
        for (size_t i = 0; i < mo->colorstitch_stickers.size(); ++i) {
            const ColorStitchSticker &st = mo->colorstitch_stickers[i];
            if (st.hidden || st.svg_data.empty())
                continue;
            bool uses_layer = std::find(stickers_here.begin(), stickers_here.end(), i) != stickers_here.end();
            // Depth recipe: every layer it reaches (it only cuts internal solid infill, never top surface).
            if (st.depth_mode && !uses_layer) {
                const int n = int(st.colors.size());
                for (int c = n == 0 ? -1 : 0; c < std::max(n, 0) && !uses_layer; ++c)
                    uses_layer = optional_depth_tool_at(object, st, c, layer.print_z, layer.height) >= 0;
            }
            if (uses_layer)
                for (ColorStitch::StickerColorMask &m : ColorStitch::sticker_color_masks_slice_frame(st, &object))
                    expolygons_append(out, std::move(m.mask));
        }
    }

    if (with_mixed_depth && layer_idx < object.mixed_depth_zones().size())
        for (const PrintObject::MixedDepthZone &z : object.mixed_depth_zones()[layer_idx])
            expolygons_append(out, z.area);

    return out.size() > 1 ? union_ex(out) : out;
}

bool touches(const ExPolygon &zone, const ExPolygons &blockers)
{
    if (blockers.empty() || !get_extents(blockers).overlap(get_extents(zone)))
        return false;
    // Contact along an edge does not count.
    return area(intersection_ex(ExPolygons{ zone }, blockers)) > scale_(0.1) * scale_(0.1);
}

void merge(PrintObject &object, const std::function<void()> &throw_if_canceled)
{
    const PrintObjectConfig &object_config = object.config();
    if (!object_config.neotko_libre_mode.value)
        return;
    for (size_t region_id = 0; region_id < object.num_printing_regions(); ++region_id) {
        const PrintRegionConfig &rc = object.printing_region(region_id).config();
        if (!enabled(object_config, rc))
            continue;
        const bool plain_top = plain_solid_top(object_config, rc);
        for (size_t i = 0; i < object.layers().size(); ++i) {
            throw_if_canceled();
            const bool is_listed = listed(rc, i);
            if (!is_listed && !plain_top)
                continue;
            LayerRegion *layerm   = object.layers()[i]->regions()[region_id];
            Surfaces    &surfaces = layerm->fill_surfaces.surfaces;
            const Surface *top_tpl = nullptr;
            bool           has_covered = false;
            for (const Surface &s : surfaces) {
                if (s.surface_type == stTop && top_tpl == nullptr)
                    top_tpl = &s;
                has_covered |= s.surface_type == stInternalSolid;
            }
            if (top_tpl == nullptr || !has_covered)
                continue; // already a single solid
            const Surface tpl = *top_tpl;

            // Closed zones: surfaces that touch each other. Grown by the safety offset, so the points of
            // every surface lie strictly inside its zone.
            ExPolygons all;
            for (const Surface &s : surfaces)
                all.push_back(s.expolygon);
            struct Zone { bool top = false, covered = false, hollow = false, merge = false; ExPolygons solid; };
            const ExPolygons  zone_polys = union_safety_offset_ex(all);
            std::vector<Zone> zones(zone_polys.size());
            std::vector<int>  zone_of(surfaces.size(), -1);
            const float       half_line = 0.5f * float(layerm->flow(frSolidInfill).scaled_width());
            for (size_t k = 0; k < surfaces.size(); ++k) {
                const Surface &s = surfaces[k];
                if (s.expolygon.contour.points.empty())
                    continue;
                for (size_t z = 0; z < zone_polys.size(); ++z)
                    if (zone_polys[z].contains(s.expolygon.contour.points.front())) { zone_of[k] = int(z); break; }
                if (zone_of[k] < 0)
                    continue;
                Zone &zone = zones[zone_of[k]];
                zone.top     |= s.surface_type == stTop;
                zone.covered |= s.surface_type == stInternalSolid;
                // A sliver no line fits in does not make a zone hollow.
                if (!zone.hollow && (s.surface_type == stInternal || s.surface_type == stInternalVoid))
                    zone.hollow = !offset_ex(s.expolygon, -half_line).empty();
            }

            ExPolygons blocked;
            bool       blocked_known = false;
            size_t     n_merged = 0, n_blocked = 0;
            for (size_t z = 0; z < zones.size(); ++z) {
                Zone &zone = zones[z];
                // Listed layers: solid by request, every covered zone joins the top surface.
                if (!zone.covered || !(is_listed || (zone.top && !zone.hollow)))
                    continue;
                if (!blocked_known) {
                    blocked       = blockers(object, i, true);
                    blocked_known = true;
                }
                if (touches(zone_polys[z], blocked)) { ++n_blocked; continue; }
                zone.merge = true;
                ++n_merged;
            }
            if (n_merged > 0) {
                Surfaces kept;
                for (size_t k = 0; k < surfaces.size(); ++k) {
                    Surface &s = surfaces[k];
                    if (zone_of[k] >= 0 && zones[zone_of[k]].merge && (s.surface_type == stTop || s.surface_type == stInternalSolid))
                        zones[zone_of[k]].solid.emplace_back(std::move(s.expolygon));
                    else
                        kept.emplace_back(std::move(s));
                }
                surfaces = std::move(kept);
                for (Zone &zone : zones)
                    if (zone.merge)
                        layerm->fill_surfaces.append(union_safety_offset_ex(zone.solid), tpl);
            }
            if (n_merged + n_blocked > 0)
                NEOTKO_LOG(PROFILE, "SOLID_CONTINUITY layer=" << i << " region=" << region_id
                    << (is_listed ? " listed" : " auto") << " zones=" << zones.size()
                    << " merged=" << n_merged << " blocked=" << n_blocked);
        }
    }
}

} // namespace SolidContinuity
} // namespace Slic3r
