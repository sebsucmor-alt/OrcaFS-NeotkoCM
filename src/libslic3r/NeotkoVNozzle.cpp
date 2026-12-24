// NEOTKO_VNOZZLE_TAG — width rule of «Virtual nozzles», in its own light .cpp on purpose: Flow.cpp
// (support flows) calls it and the profile validator links Flow.cpp, so it must not pull in
// PrintRegion.cpp / MixedFilament.cpp (that broke the validator link, nanosvg). Declared in Print.hpp.
#include "PrintConfig.hpp"
#include "Flow.hpp"
#include "NeoDebug.hpp"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <sstream>
#include <string>

namespace Slic3r {

double neotko_vnozzle_ref_width(const PrintConfig& cfg, size_t tool, FlowRole role)
{
    // 6 per tool: outer wall, inner wall, sparse infill, solid infill, top surface, support.
    size_t k = 1;
    switch (role) {
    case frExternalPerimeter:        k = 0; break;
    case frPerimeter:                k = 1; break;
    case frInfill:                   k = 2; break;
    case frSolidInfill:              k = 3; break;
    case frTopSolidInfill:           k = 4; break;
    case frSupportMaterial:
    case frSupportMaterialInterface:
    case frSupportTransition:        k = 5; break;
    default:                         k = 1; break;
    }
    const auto& ref = cfg.neotko_vnozzle_ref_width.values;
    const size_t at = tool * 6 + k;
    return at < ref.size() && ref[at] > 0. ? ref[at] : 0.;
}

double neotko_vnozzle_width(const PrintConfig& cfg, size_t tool, FlowRole role, double width_mm, double layer_height, const char* where)
{
    if (!cfg.neotko_vnozzle_enabled.value || cfg.nozzle_diameter.values.empty()) return 0.;
    tool = std::min(tool, cfg.nozzle_diameter.size() - 1);
    const double phys = cfg.nozzle_diameter.get_at(tool);
    double out = 0.;
    double pct = 100.;
    if (cfg.neotko_vnozzle_auto.value) {
        // Automatic: Orca's auto width for the physical nozzle x the tool's %.
        const auto& pcts = cfg.neotko_vnozzle_width_pct.values;
        pct = (tool < pcts.size() && pcts[tool] > 0.) ? pcts[tool] : 100.;
        // The 100 %: the width of the tool's «Base» process preset for this role when one is chosen,
        // else Orca's automatic width for the physical nozzle.
        double base = neotko_vnozzle_ref_width(cfg, tool, role);
        if (base <= 0.) base = Flow::auto_extrusion_width(role, float(phys));
        out = std::max(base * pct / 100., 1.05 * layer_height);
    } else {
        // Manual: the set width rules; only a width in mm clearly meant for the DECLARED nozzle (more
        // than 1.3x the physical one) is scaled by physical/declared, as a safety net.
        const auto& dec      = cfg.neotko_vnozzle_declared.values;
        const double declared = dec.empty() ? phys : dec[std::min(tool, dec.size() - 1)];
        if (width_mm > 1.3 * phys && declared > 0. && std::abs(declared - phys) > 1e-6)
            out = std::max(width_mm * phys / declared, std::min(width_mm, 1.05 * layer_height));
    }
    if (out > 0. && NeoDebug::enabled(NeoDebug::VNOZZLE)) {
        // One line per distinct (caller, tool, role, height): flow() runs per layer and region.
        static std::mutex mtx; static std::set<std::string> seen;
        std::ostringstream k; k << where << " T" << tool << " role=" << int(role) << " h=" << layer_height
                                << (cfg.neotko_vnozzle_auto.value ? " auto" : " manual");
        std::lock_guard<std::mutex> lk(mtx);
        if (seen.insert(k.str()).second)
            NeoDebug::write(NeoDebug::VNOZZLE, "[VN] " + k.str() + " phys=" + std::to_string(phys) +
                                                " pct=" + std::to_string(pct) + " -> " + std::to_string(out));
    }
    return out;
}

Flow neotko_vnozzle_pass_flow(const PrintConfig& cfg, const Flow& flow, FlowRole role, size_t tool)
{
    if (!cfg.neotko_vnozzle_enabled.value || tool >= cfg.nozzle_diameter.size()) return flow;
    const float d_to = float(cfg.nozzle_diameter.get_at(tool));
    if (flow.bridge()) {   // a bridge is sized by the nozzle, not by a width setting
        const float d_from = flow.nozzle_diameter();
        return (d_from <= 0.f || std::abs(d_from - d_to) < 1e-6f) ? flow : Flow::bridging_flow(flow.width() * d_to / d_from, d_to);
    }
    const double pass = cfg.neotko_vnozzle_pass_pct.value > 0. ? cfg.neotko_vnozzle_pass_pct.value : 100.;
    // Automatic: the tool's own automatic width. Manual: the region's line moved to the tool's nozzle.
    double base = neotko_vnozzle_width(cfg, tool, role, 0., flow.height(), "pass");
    if (!cfg.neotko_vnozzle_auto.value || base <= 0.)
        base = flow.nozzle_diameter() > 0.f ? flow.width() * d_to / flow.nozzle_diameter() : flow.width();
    const float  w    = float(std::max(base * pass / 100., 1.05 * flow.height()));
    if (std::abs(w - flow.width()) < 1e-4f && std::abs(d_to - flow.nozzle_diameter()) < 1e-6f) return flow;
    return Flow(w, flow.height(), d_to);
}

} // namespace Slic3r
