// NEOTKO 13-nov-2026 — Painting with a grouped-pattern MixedFilament. See MixedPatternPaint.hpp.
#include "MixedPatternPaint.hpp"
#include "MixedFilament.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace Slic3r {
namespace mixed_pattern_paint {

bool is_grouped_pattern_state(const MixedFilamentManager &mixed_mgr, unsigned int state, size_t num_physical)
{
    if (state <= num_physical)
        return false;
    const MixedFilament *row = mixed_mgr.mixed_filament_from_id(state, num_physical);
    if (row == nullptr || row->manual_pattern.empty())
        return false;
    // Same test the slicer uses to keep the mix id instead of collapsing it
    // (MixedFilamentManager::effective_painted_region_filament_id).
    return MixedFilamentManager::normalize_manual_pattern(row->manual_pattern).find(',') != std::string::npos;
}

int extra_walls_for_state(unsigned int state, int scalar_extra_walls, const std::vector<int> &per_color_extra_walls)
{
    if (state < per_color_extra_walls.size() && per_color_extra_walls[state] > 0)
        return std::min(per_color_extra_walls[state], 8);
    return std::max(0, scalar_extra_walls);
}

unsigned int fill_filament(const MixedFilamentManager &mixed_mgr, unsigned int mixed_id, size_t num_physical,
                           int layer_index, bool cap)
{
    if (!is_grouped_pattern_state(mixed_mgr, mixed_id, num_physical))
        return 0;
    const MixedFilament *row = mixed_mgr.mixed_filament_from_id(mixed_id, num_physical);
    std::string group = cap ? row->cap_group : row->infill_group;
    if (group.empty() && cap && row->plus) {
        const std::vector<std::string> groups =
            MixedFilamentManager::split_pattern_groups(MixedFilamentManager::normalize_manual_pattern(row->manual_pattern));
        if (!groups.empty())
            group = groups.front();   // the caps are seen from outside: they take the outer wall's colour
    }
    if (group.empty())
        return 0;
    const std::vector<std::string> tokens = MixedFilamentManager::split_pattern_group_to_tokens(group, num_physical);
    if (tokens.empty())
        return 0;
    const int n   = int(tokens.size());
    const int pos = ((layer_index % n) + n) % n;
    const unsigned int id = MixedFilamentManager::physical_filament_from_token(tokens[size_t(pos)], *row, num_physical);
    return (id >= 1 && id <= num_physical) ? id : 0;
}

} // namespace mixed_pattern_paint
} // namespace Slic3r
